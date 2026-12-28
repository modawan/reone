/*
 * Copyright (c) 2020-2023 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "reone/game/object/item.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <limits>

#include <boost/algorithm/string/case_conv.hpp>

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/combattables.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/twodautil.h"
#include "reone/graphics/di/services.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/resource/resref.h"
#include "reone/resource/strings.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

// The bit of a Force power's item masks that stands for every lightsaber.
static constexpr uint32_t kLightsaberForceItemMask = uint32_t {1} << 6;

// The On Hit save DC of a cost value outside iprp_onhitdc.
static constexpr int kDefaultOnHitDifficultyClass = 20;

// The last letter that names a base item's body variation, KotOR's and TSL's.
static constexpr char kK1LastBodyVariation = 'J';
static constexpr char kTSLLastBodyVariation = 'Z';

// The seconds an On Hit state lasts per iprp_onhitdur round: KotOR, then TSL.
static constexpr float kOnHitStateSecondsPerRoundK1 = 6.0f;
static constexpr float kOnHitStateSecondsPerRoundTSL = 3.0f;

// The iprp_onhit parameter table that gives a chance and duration.
static constexpr int kOnHitDurationParameterTable = 1;

// The charges a new item holds.
static constexpr int kNewItemCharges = 50;

int Item::cost() const {
    if (plotFlag()) {
        return 0;
    }
    // The cost is multiplied in double precision.
    const double scaled = static_cast<double>(static_cast<int32_t>(_addCost)) * _game.party().itemCostMultiplier(*this);
    // KotOR raises a negative cost to 0; TSL keeps it.
    const double kept = _game.isTSL() ? scaled : std::max(scaled, 0.0);
    const auto value = static_cast<int>(std::clamp<double>(
        kept,
        std::numeric_limits<int>::min(),
        std::numeric_limits<int>::max()));
    return value == 0 || value == 1 ? 1 : value;
}

int Item::componentValue() const {
    static constexpr int kCostPerComponent = 20;
    const int value = cost();
    return value < kCostPerComponent ? 1 : value / kCostPerComponent;
}

int Item::chemicalValue() const {
    static constexpr int kCostPerChemical = 2;
    const int value = cost();
    return value < kCostPerChemical ? 1 : value / kCostPerChemical;
}

void Item::addUpgrade(const Item &upgrade, int slot) {
    for (const auto &property : upgrade._properties) {
        if (isUseProperty(property.propertyName)) {
            continue;
        }
        auto added = property;
        added.upgradeMark = PropertyEntry::markOfSlot(slot);
        _properties.push_back(added);
    }
}

// Only what the slot's upgrade added goes, however many properties the
// upgrade taken out carries: the item's own properties all stay.
void Item::removeUpgrade(int slot) {
    _properties.erase(std::remove_if(_properties.begin(), _properties.end(), [slot](const PropertyEntry &property) {
                          return !isUseProperty(property.propertyName) && property.addedBySlot(slot);
                      }),
                      _properties.end());
}

void Item::setUpgradeInstalled(int row, bool installed) {
    if (row >= 0 && row < kUpgradeRowCount) {
        _upgrades.set(static_cast<size_t>(row), installed);
    }
}

std::string Item::modelResRef(std::optional<char> genderLetter) const {
    auto resRef = boost::to_lower_copy(_itemClass);
    if (_genderSpecific && genderLetter) {
        resRef += '_';
        resRef += *genderLetter;
    }
    auto modelName = ResRef {resRef + str(boost::format("_%03d") % static_cast<int>(_modelVariation))}.value();
    if (!_defaultModel.empty() && !_services.resource.models.get(modelName)) {
        return _defaultModel;
    }
    return modelName;
}

bool Item::hasInstalledUpgrade() const {
    return std::any_of(_upgradeSlots.begin(), _upgradeSlots.end(), [](const std::optional<int> &slot) { return slot.has_value(); });
}

bool Item::loadFromBlueprint(const std::string &resRef) {
    std::shared_ptr<Gff> uti(_services.resource.gffs.get(resRef, ResType::Uti));
    if (!uti) {
        return false;
    }
    deserialize(*uti, SerializedIdentityContext::templateResource(resRef));
    return true;
}

void Item::loadBlank() {
    static constexpr int kBlankBaseItem = 30;
    _baseItem = kBlankBaseItem;
    _modelVariation = 1;
    _charges = kNewItemCharges;
    loadBaseItem();
    loadIcon();
}

std::optional<std::string> Item::entryTemplate(const resource::Gff &entry) {
    std::string resRef;
    if (entry.readResRef(resRef, "EquippedRes") || entry.readResRef(resRef, "InventoryRes")) {
        return resRef;
    }
    return std::nullopt;
}

bool Item::namesMissingTemplate(const resource::Gff &entry, resource::IGffs &gffs) {
    const auto resRef = entryTemplate(entry);
    return resRef && !gffs.get(*resRef, ResType::Uti);
}

// A saved item is its own record. Any other entry that names a template is
// that template with the entry's Dropable and Pickpocketable flags, when it
// has them; an entry naming none is a whole item record.
void Item::deserialize(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    if (!identityContext.isSerializedState()) {
        if (auto resRef = entryTemplate(gff)) {
            if (auto uti = _services.resource.gffs.get(*resRef, ResType::Uti)) {
                deserializeAll(*uti, SerializedIdentityContext::templateResource(*resRef), true);
            }
            gff.readBool(_dropable, "Dropable");
            gff.readBool(_pickpocketable, "Pickpocketable");
            return;
        }
    }
    deserializeAll(gff, identityContext, true);
}

void Item::deserializeAll(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    bool completeRecord) {
    Object::deserialize(gff, identityContext);

    gff.readLocString(_localizedName, "LocalizedName", _services.resource.strings);
    // A record whose identified description is missing or blank shows its
    // description; a record with neither keeps what the item had.
    const bool describes = gff.readLocString(_description, "Description", _services.resource.strings);
    const bool identifies = gff.readLocString(_descIdentified, "DescIdentified", _services.resource.strings);
    if (describes && (!identifies || _descIdentified.str().empty())) {
        _descIdentified = _description;
    }

    // A complete record without charges holds fifty; a record with charges but
    // no maximum holds as many charges as it has.
    const bool charged = gff.readByte(_charges, "Charges");
    if (!charged && completeRecord) {
        _charges = kNewItemCharges;
    }
    uint8_t maxCharges = 0;
    if (gff.readByte(maxCharges, "MaxCharges")) {
        _maxCharges = maxCharges;
    } else if (charged || completeRecord) {
        _maxCharges = _charges;
    }
    gff.readDword(_cost, "Cost");
    gff.readDword(_addCost, "AddCost");
    gff.readBool(_stolen, "Stolen");
    gff.readWord(_stackSize, "StackSize");
    // Upgrades holds rows 0 to 31, a bit each, and UpgradeRows any row past
    // them; each replaces what it holds when the record has it.
    uint32_t recorded = 0;
    if (gff.readDword(recorded, "Upgrades")) {
        for (int row = 0; row < kRecordedUpgradeBits; ++row) {
            _upgrades.set(static_cast<size_t>(row), (recorded >> row) & 1u);
        }
    }
    if (gff.has("UpgradeRows")) {
        for (int row = kRecordedUpgradeBits; row < kUpgradeRowCount; ++row) {
            _upgrades.reset(static_cast<size_t>(row));
        }
        for (const auto &entry : gff.getList("UpgradeRows")) {
            setUpgradeInstalled(entry->getInt("Row", -1), true);
        }
    }
    if (_game.isTSL()) {
        // A record without an upgrade level keeps the level the item has.
        auto level = static_cast<uint8_t>(_upgradeLevel);
        gff.readByte(level, "UpgradeLevel");
        _upgradeLevel = level;
        // A slot the record leaves out, or gives a negative row, is empty, even
        // when an earlier read filled it.
        for (size_t slot = 0; slot < _upgradeSlots.size(); ++slot) {
            int32_t row = kSavedEmptyUpgradeSlot;
            gff.readInt(row, "UpgradeSlot" + std::to_string(slot));
            _upgradeSlots[slot] = row >= 0 ? std::optional<int> {row} : std::nullopt;
        }
    }

    gff.readBool(_identified, "Identified");
    // A record without a model variation gives its first model part, and
    // with neither the item keeps the variation it had; a variation so taken
    // that is 0 is 1.
    if (!gff.readByte(_modelVariation, "ModelVariation")) {
        gff.readByte(_modelVariation, "ModelPart1");
        if (_modelVariation == 0) {
            _modelVariation = 1;
        }
    }
    // A record without either flag has it unset.
    _dropable = false;
    gff.readBool(_dropable, "Dropable");
    _pickpocketable = false;
    gff.readBool(_pickpocketable, "Pickpocketable");
    gff.readBool(_nonEquippable, "NonEquippable");
    gff.readBool(_newlyAcquired, "NewItem");

    deserializeProperties(gff);
    deserializeBase(gff);

    // An item recorded with an empty stack is still one item. Credits are as
    // many as recorded.
    if (_stackSize == 0 && !isCredits()) {
        _stackSize = 1;
    }

    loadAmmunitionType();
    updateTransform();
}

void Item::deserializeProperties(const resource::Gff &gff) {
    if (gff.has("PropertiesList")) {
        _properties.clear();
        _activateSpell.reset();
        _disguiseAppearance = -1;
    }
    for (const auto &prop : gff.getList("PropertiesList")) {
        PropertyEntry entry;
        prop->readByte(entry.chanceAppear, "ChanceAppear");
        prop->readByte(entry.costTable, "CostTable");
        prop->readWord(entry.costValue, "CostValue");
        prop->readByte(entry.paramTable, "Param1");
        prop->readByte(entry.paramValue, "Param1Value");
        prop->readWord(entry.subtype, "Subtype");
        prop->readByte(entry.upgradeType, "UpgradeType");
        uint8_t usesPerDay = PropertyEntry::kUnrecordedUsesPerDay;
        prop->readByte(usesPerDay, "UsesPerDay");
        if (usesPerDay != PropertyEntry::kUnrecordedUsesPerDay) {
            entry.usesPerDay = usesPerDay;
        }
        if (_game.isTSL()) {
            prop->readWord(entry.upgradeMark, "PropUpgrade");
        }
        prop->readBool(entry.usable, "Useable");
        prop->readDword(entry.usedDay, "UsedDay");
        prop->readDword(entry.usedTime, "UsedTime");

        if (prop->readWord(entry.propertyName, "PropertyName")) {
            switch (entry.type()) {
            case ItemProperty::ActivateItem: {
                _activateSpell = static_cast<SpellType>(entry.subtype);

                // A property without a record of its uses is usable, and one
                // used so many times a day has them all.
                if (!entry.usesPerDay) {
                    entry.usable = true;
                    if (isDailyUse(entry.costValue)) {
                        entry.usesPerDay = entry.costValue - kOneUsePerDay + 1;
                    }
                }
                break;
            }
            case ItemProperty::Disguise:
                _disguiseAppearance = entry.subtype;
                break;
            default:
                break;
            }
        }

        _properties.push_back(entry);
    }
}

void Item::deserializeBase(const resource::Gff &gff) {
    if (!gff.readInt(_baseItem, "BaseItem")) {
        return;
    }
    loadBaseItem();
    // Only an item drawn as its wearer's body model reads its texture
    // variation, 1 when the record has none.
    if (isBodyModel()) {
        _textureVariation = 1;
        gff.readByte(_textureVariation, "TextureVar");
    }
    // An item drawn as its wearer's body model takes its base item's body
    // variation, counted from 1; any other item has none.
    _bodyVariation = isBodyModel() ? _baseBodyVariation + 1 : 0;
    loadIcon();
}

void Item::loadBaseItem() {
    auto baseItems = getRequiredTwoDA(_services.resource.twoDas, "baseitems");
    _itemType = baseItems->getInt(_baseItem, "itemtype", 0);
    _storePanelSort = baseItems->getInt(_baseItem, "storepanelsort", 0);
    _attackRange = baseItems->getFloat(_baseItem, "maxattackrange", 0.0f);
    _baseDefense = baseItems->getInt(_baseItem, "baseac", 0);
    _modelType = baseItems->getInt(_baseItem, "modeltype", 0);
    _criticalHitMultiplier = baseItems->getInt(_baseItem, "crithitmult", 0);
    _criticalThreat = baseItems->getInt(_baseItem, "critthreat", 0);
    _damageFlags = baseItems->getInt(_baseItem, "damageflags", 0);
    if (_damageFlags == 0) {
        _damageFlags = static_cast<int>(_game.isTSL() ? DamageType::Bludgeoning : DamageType::Universal);
    }
    _weaponMaterialType = baseItems->getInt(_baseItem, "weaponmattype", 0);
    _armorType = boost::to_lower_copy(baseItems->getString(_baseItem, "armortype"));
    _dieToRoll = baseItems->getInt(_baseItem, "dietoroll", 0);
    _maxDexterityBonus = baseItems->getInt(_baseItem, "dexbonus", -1);
    _equipableSlots = static_cast<uint32_t>(
        baseItems->getInt(_baseItem, "equipableslots", 0));
    _itemClass = boost::to_lower_copy(
        baseItems->getString(_baseItem, "itemclass"));
    _defaultModel = ResRef {baseItems->getString(_baseItem, "defaultmodel")}.value();
    _defaultIcon = ResRef {baseItems->getString(_baseItem, "defaulticon")}.value();
    _numDice = baseItems->getInt(_baseItem, "numdice", 0);
    _acBonusType = static_cast<ACBonus>(baseItems->getInt(
        _baseItem,
        "ac_enchant",
        static_cast<int>(ACBonus::Invalid)));
    // The weapon type, wield and size are bytes: a cell is taken modulo 256.
    _weaponType = static_cast<WeaponType>(static_cast<uint8_t>(
        baseItems->getInt(_baseItem, "weapontype", 0)));
    _rangedWeapon = baseItems->getInt(_baseItem, "rangedweapon", 0) != 0;
    _weaponWield = static_cast<WeaponWield>(static_cast<uint8_t>(
        baseItems->getInt(_baseItem, "weaponwield", 0)));
    _weaponSize = static_cast<CreatureSize>(static_cast<uint8_t>(
        baseItems->getInt(_baseItem, "weaponsize", 0)));
    _weaponFocusFeat = static_cast<FeatType>(
        baseItems->getInt(_baseItem, "focfeat", 0));
    _weaponSpecializationFeat = static_cast<FeatType>(
        baseItems->getInt(_baseItem, "specfeat", 0));
    // The non-blank required feats, packed in column order.
    static constexpr int kRequiredFeatColumns = 5;
    _requiredFeats.clear();
    for (int i = 0; i < kRequiredFeatColumns; ++i) {
        auto feat = baseItems->getIntOpt(_baseItem, "reqfeat" + std::to_string(i));
        if (feat) {
            _requiredFeats.push_back(static_cast<FeatType>(*feat));
        }
    }
    _droidOrHuman = static_cast<DroidOrHuman>(baseItems->getInt(_baseItem, "droidorhuman", 0));
    _deniedSubraces = static_cast<uint32_t>(baseItems->getInt(_baseItem, "denysubrace", 0));
    _container = baseItems->getInt(_baseItem, "container", 0) != 0;
    _maxStackSize = static_cast<uint16_t>(std::clamp(
        baseItems->getInt(
            _baseItem,
            "stacking",
            std::numeric_limits<uint16_t>::max()),
        1,
        static_cast<int>(std::numeric_limits<uint16_t>::max())));

    _poweredItem = baseItems->getInt(_baseItem, "powereditem") != 0;
    // The whole cell counts, and a blank one is 0: it takes no other column's
    // value.
    _genderSpecific = baseItems->getInt(_baseItem, "genderspecific") != 0;
    if (_poweredItem) {
        auto loadSound = [this, &baseItems](const char *column) {
            auto resRef = boost::to_lower_copy(baseItems->getString(_baseItem, column));
            return resRef.empty() ? nullptr : _services.resource.audioClips.get(resRef);
        };
        _powerUpSound = loadSound("powerupsnd");
        _powerDownSound = loadSound("powerdownsnd");
        _poweredSound = loadSound("poweredsnd");
    }

    const auto bodyVariation = baseItems->getString(_baseItem, "bodyvar");
    const char lastBodyVariation = _game.isTSL() ? kTSLLastBodyVariation : kK1LastBodyVariation;
    const bool named = bodyVariation.size() == 1 && bodyVariation[0] >= 'A' && bodyVariation[0] <= lastBodyVariation;
    _baseBodyVariation = named ? bodyVariation[0] - 'A' : 0;
}

void Item::loadIcon() {
    const int variation = _modelType != 0 ? _textureVariation : _modelVariation;
    // A gender-specific base item names its icon for the male model.
    const auto iconResRef = _genderSpecific
                                ? str(boost::format("i%s_m_%03d") % _itemClass % variation)
                                : str(boost::format("i%s_%03d") % _itemClass % variation);
    _icon = _services.resource.textures.get(iconResRef, TextureUsage::GUI);
    if (!_icon && !_defaultIcon.empty()) {
        _icon = _services.resource.textures.get(_defaultIcon, TextureUsage::GUI);
    }
}

void Item::loadAmmunitionType() {
    auto baseItems = getRequiredTwoDA(_services.resource.twoDas, "baseitems");

    int ammunitionIdx = baseItems->getInt(_baseItem, "ammunitiontype", 0);
    if (ammunitionIdx < 1) {
        return;
    }

    auto twoDa = getRequiredTwoDA(_services.resource.twoDas, "ammunitiontypes");
    _ammunitionType = std::make_shared<Item::AmmunitionType>();
    _ammunitionType->shieldHit = twoDa->getInt(ammunitionIdx, "shieldhit", 0) != 0;
    _ammunitionType->model = _services.resource.models.get(boost::to_lower_copy(twoDa->getString(ammunitionIdx, "model")));
    _ammunitionType->muzzleFlash = _services.resource.models.get(boost::to_lower_copy(twoDa->getString(ammunitionIdx, "muzzleflash")));
    _ammunitionType->shotSound1 = _services.resource.audioClips.get(boost::to_lower_copy(twoDa->getString(ammunitionIdx, "shotsound0")));
    _ammunitionType->shotSound2 = _services.resource.audioClips.get(boost::to_lower_copy(twoDa->getString(ammunitionIdx, "shotsound1")));
    _ammunitionType->impactSound1 = _services.resource.audioClips.get(boost::to_lower_copy(twoDa->getString(ammunitionIdx, "impactsound0")));
    _ammunitionType->impactSound2 = _services.resource.audioClips.get(boost::to_lower_copy(twoDa->getString(ammunitionIdx, "impactsound1")));
}

int Item::maxDexterityBonusAdjustment() const {
    if (!_game.isTSL()) {
        return 0;
    }

    int result = 0;
    for (const auto &property : _properties) {
        if (property.type() == ItemProperty::MaxDexterityBonus && isPropertyActive(property)) {
            result += property.costValue;
        }
    }
    return result;
}

void Item::clone(const Item &from) {
    // Object
    _tag = from._tag;
    _name = from._name;
    // END Object

    // Serializable
    _baseItem = from._baseItem;
    _localizedName = from._localizedName;
    _description = from._description;
    _descIdentified = from._descIdentified;
    _charges = from._charges;
    _maxCharges = from._maxCharges;
    _cost = from._cost;
    _addCost = from._addCost;
    // A copy is never stolen, and is infinite as the original is.
    _stolen = false;
    _infinite = from._infinite;
    _stackSize = from._stackSize;
    _upgrades = from._upgrades;
    _upgradeLevel = from._upgradeLevel;
    _upgradeSlots = from._upgradeSlots;
    _identified = from._identified;
    _modelVariation = from._modelVariation;
    _bodyVariation = from._bodyVariation;
    _textureVariation = from._textureVariation;
    // A copy starts dropable and pickpocketable, whatever the original.
    _dropable = true;
    _pickpocketable = true;
    _nonEquippable = from._nonEquippable;
    _newlyAcquired = from._newlyAcquired;
    // END Serializable

    _requiredFeats = from._requiredFeats;
    _droidOrHuman = from._droidOrHuman;
    _deniedSubraces = from._deniedSubraces;

    _baseBodyVariation = from._baseBodyVariation;
    _itemClass = from._itemClass;
    _defaultModel = from._defaultModel;
    _defaultIcon = from._defaultIcon;
    _maxStackSize = from._maxStackSize;

    _icon = from._icon;
    _equipableSlots = from._equipableSlots;
    _attackRange = from._attackRange;
    _numDice = from._numDice;
    _dieToRoll = from._dieToRoll;
    _damageFlags = from._damageFlags;
    _weaponMaterialType = from._weaponMaterialType;
    _armorType = from._armorType;
    _weaponType = from._weaponType;
    _rangedWeapon = from._rangedWeapon;
    _weaponWield = from._weaponWield;
    _weaponSize = from._weaponSize;

    _equipped = from._equipped;
    _ammunitionType = from._ammunitionType;
    _poweredItem = from._poweredItem;
    _genderSpecific = from._genderSpecific;
    _isPowered = from._isPowered;
    _powerUpSound = from._powerUpSound;
    _powerDownSound = from._powerDownSound;
    _poweredSound = from._poweredSound;
    _poweredAudioSource = from._poweredAudioSource;

    _criticalThreat = from._criticalThreat;
    _criticalHitMultiplier = from._criticalHitMultiplier;
    _weaponFocusFeat = from._weaponFocusFeat;
    _weaponSpecializationFeat = from._weaponSpecializationFeat;
    _baseDefense = from._baseDefense;
    _modelType = from._modelType;
    _maxDexterityBonus = from._maxDexterityBonus;
    _acBonusType = from._acBonusType;

    _activateSpell = from._activateSpell;
    _itemType = from._itemType;
    _storePanelSort = from._storePanelSort;
    _disguiseAppearance = from._disguiseAppearance;
    _properties = from._properties;

    _audioSource = from._audioSource;
}

uint32_t Item::forceItemMask() const {
    if (_itemType >= kArmorClass4ItemType && _itemType <= kArmorClass9ItemType) {
        return uint32_t {1} << (_itemType - kArmorClass4ItemType);
    }
    return _itemType >= kDoubleLightsaberItemType && _itemType <= kLightsaberItemType ? kLightsaberForceItemMask : 0;
}

std::optional<size_t> Item::spellProperty(SpellType spell) const {
    for (size_t i = 0; i < _properties.size(); ++i) {
        const auto &property = _properties[i];
        if (property.type() == ItemProperty::ActivateItem &&
            static_cast<SpellType>(property.subtype) == spell && canUseSpell(i))
            return i;
    }
    return std::nullopt;
}

bool Item::isUseProperty(uint16_t propertyName) {
    switch (static_cast<ItemProperty>(propertyName)) {
    case ItemProperty::ActivateItem:
    case ItemProperty::SecuritySpike:
    case ItemProperty::Trap:
    case ItemProperty::ComputerSpike:
        return true;
    default:
        return false;
    }
}

std::optional<size_t> Item::firstUseProperty() const {
    for (size_t i = 0; i < _properties.size(); ++i) {
        if (isUseProperty(_properties[i].propertyName)) {
            return i;
        }
    }
    return std::nullopt;
}

size_t Item::usePropertyPlace(size_t property) const {
    size_t place = 0;
    for (size_t i = 0; i < property && i < _properties.size(); ++i) {
        if (isUseProperty(_properties[i].propertyName)) {
            ++place;
        }
    }
    return place;
}

std::optional<size_t> Item::usePropertyAt(size_t place) const {
    for (size_t i = 0; i < _properties.size(); ++i) {
        if (!isUseProperty(_properties[i].propertyName)) {
            continue;
        }
        if (place == 0) {
            return i;
        }
        --place;
    }
    return std::nullopt;
}

int Item::armorValue(bool installedUpgradesOnly) const {
    // Only armour worn as the body model counts its base armour class, so
    // droid plating starts from nothing.
    int value = isBodyModel() ? _baseDefense : 0;
    for (const auto &property : _properties) {
        if (property.type() == ItemProperty::AcBonus && (!installedUpgradesOnly || isPropertyActive(property))) {
            value += property.costValue;
        }
    }
    return value;
}

bool Item::canUseSpell(size_t index) const {
    return hasSpellUse(index) && isPropertyActive(_properties[index]);
}

bool Item::hasSpellUse(size_t index) const {
    if (index >= _properties.size() || _stackSize == 0) {
        return false;
    }
    const auto &property = _properties[index];
    if (property.type() != ItemProperty::ActivateItem) {
        return false;
    }
    const int mode = property.costValue;
    if (isTimedUse(mode)) {
        return property.usable || isUseIntervalOver(property);
    }
    if (!property.usable) {
        return false;
    }
    if (mode == kSingleUse) {
        return _stackSize > 0;
    }
    if (isChargedUse(mode)) {
        return _charges >= chargesPerUse(mode);
    }
    if (isDailyUse(mode)) {
        return property.usesPerDay > 0;
    }
    return mode == kNoChargesPerUse || mode == kUnlimitedUse;
}

bool Item::consumeSpellUse(size_t index) {
    if (!hasSpellUse(index)) {
        return false;
    }
    auto &property = _properties[index];
    const int mode = property.costValue;
    if (mode == kSingleUse) {
        if (_stackSize > 0) {
            --_stackSize;
        }
        return _stackSize == 0;
    }
    if (isChargedUse(mode)) {
        auto isChargeUse = [](const PropertyEntry &entry) {
            return entry.type() == ItemProperty::ActivateItem && isChargedUse(entry.costValue);
        };
        _charges -= chargesPerUse(mode);
        // Every charged use the remaining charges no longer cover stops being usable.
        for (auto &other : _properties) {
            if (isChargeUse(other) && _charges < chargesPerUse(other.costValue)) {
                other.usable = false;
            }
        }
        // The item is spent once its charges cover none of its uses, unless it
        // has a use that takes no charges.
        const bool exhausted = std::none_of(_properties.begin(), _properties.end(), [&](const PropertyEntry &entry) {
            return isUseProperty(entry.propertyName) && (entry.usable || !isChargeUse(entry));
        });
        if (exhausted) {
            _stackSize = 0;
        }
        return exhausted;
    }
    if (isDailyUse(mode)) {
        // hasSpellUse admitted the use, so a use is left.
        property.usesPerDay = *property.usesPerDay - 1;
        property.usable = *property.usesPerDay != 0;
    } else if (isTimedUse(mode)) {
        property.usable = false;
        property.usedDay = _game.worldTimeDay();
        property.usedTime = _game.worldTimeOfDay();
    }
    return false;
}

// A use still ahead has no interval.
bool Item::isUseIntervalOver(const PropertyEntry &property) const {
    const int minutes = property.costValue - kOneUsePerMinute + 1;
    return _game.worldTimeSince(property.usedDay, property.usedTime) >=
           static_cast<uint64_t>(std::max(minutes, 0)) * kMillisecondsInMinute;
}

void Item::refreshSpellReadiness() {
    const uint64_t now = _game.worldTimeMilliseconds();
    for (auto &property : _properties) {
        if (property.type() != ItemProperty::ActivateItem || !isTimedUse(property.costValue) || property.usable) {
            continue;
        }
        // A use ahead of now counts as made now.
        _game.clampStamp(property.usedDay, property.usedTime, now);
        if (isUseIntervalOver(property)) {
            property.usable = true;
        }
    }
}

void Item::update(float dt) {
    refreshSpellReadiness();
}

// A shot is a combat sound; its impact where the bolt ends is a projectile's.
void Item::playShotSound(int variant, glm::vec3 position) {
    if (!_ammunitionType) {
        return;
    }
    auto clip = variant == 1 ? _ammunitionType->shotSound2 : _ammunitionType->shotSound1;
    if (clip) {
        _audioSource = _services.audio.mixer.play(
            std::move(clip),
            AudioType::Sound,
            kCombatSoundGroup,
            1.0f,
            false,
            std::move(position));
    }
}

void Item::playImpactSound(int variant, glm::vec3 position) {
    if (!_ammunitionType) {
        return;
    }
    auto clip = variant == 1 ? _ammunitionType->impactSound2 : _ammunitionType->impactSound1;
    if (clip) {
        _services.audio.mixer.play(
            std::move(clip),
            AudioType::Sound,
            kProjectileSoundGroup,
            1.0f,
            false,
            std::move(position));
    }
}

// The power sounds and the hum are one-shot global sounds by group, though
// they play where the item is.
void Item::powerUp(glm::vec3 position, bool transition, bool audible) {
    if (!_poweredItem || _isPowered) {
        return;
    }
    _isPowered = true;
    if (!audible) {
        return;
    }
    if (transition && _powerUpSound) {
        _services.audio.mixer.play(_powerUpSound, AudioType::Sound, kSingleShotGlobalSoundGroup, 1.0f, false, position);
    }
    stopPoweredSound();
    startPoweredSound(position);
}

void Item::powerDown(glm::vec3 position, bool transition, bool audible) {
    if (!_poweredItem || !_isPowered) {
        return;
    }
    _isPowered = false;
    stopPoweredSound();
    if (audible && transition && _powerDownSound) {
        _services.audio.mixer.play(_powerDownSound, AudioType::Sound, kSingleShotGlobalSoundGroup, 1.0f, false, position);
    }
}

void Item::startPoweredSound(glm::vec3 position) {
    if (_isPowered && _poweredSound && !_poweredAudioSource) {
        _poweredAudioSource = _services.audio.mixer.play(_poweredSound, AudioType::Sound, kSingleShotGlobalSoundGroup, 1.0f, true, position);
    }
}

void Item::stopPoweredSound() {
    if (_poweredAudioSource) {
        _poweredAudioSource->stop();
        _poweredAudioSource.reset();
    }
}

void Item::updatePoweredSoundPosition(glm::vec3 position) {
    if (_poweredAudioSource) {
        _poweredAudioSource->setPosition(position);
    }
}

bool Item::isEquippable() const {
    return _equipableSlots != 0;
}

bool Item::isEquippable(int slot) const {
    return (_equipableSlots >> slot) & 1;
}

bool Item::isWornOnBody() const {
    for (int slot : {InventorySlots::head, InventorySlots::body, InventorySlots::hands, InventorySlots::leftArm,
                     InventorySlots::rightArm, InventorySlots::implant, InventorySlots::belt}) {
        if (isEquippable(slot)) {
            return true;
        }
    }
    return false;
}

bool Item::isStackCompatibleWith(const Item &other) const {
    return _maxStackSize > 1 && isIdenticalTo(other);
}

bool Item::isIdenticalTo(const Item &other) const {
    auto sameProperty = [](const PropertyEntry &lhs, const PropertyEntry &rhs) {
        return lhs.costTable == rhs.costTable &&
               lhs.costValue == rhs.costValue &&
               lhs.paramTable == rhs.paramTable &&
               lhs.paramValue == rhs.paramValue &&
               lhs.propertyName == rhs.propertyName &&
               lhs.subtype == rhs.subtype &&
               lhs.upgradeType == rhs.upgradeType &&
               lhs.usesPerDay == rhs.usesPerDay;
    };
    // Use properties and the other properties are compared as two lists, each
    // in order; how the two kinds interleave plays no part.
    const auto samePropertiesOfKind = [&](bool use) {
        const auto nextOfKind = [use](auto it, auto end) {
            return std::find_if(it, end, [use](const PropertyEntry &property) {
                return isUseProperty(property.propertyName) == use;
            });
        };
        auto lhs = nextOfKind(_properties.begin(), _properties.end());
        auto rhs = nextOfKind(other._properties.begin(), other._properties.end());
        while (lhs != _properties.end() && rhs != other._properties.end()) {
            if (!sameProperty(*lhs, *rhs)) {
                return false;
            }
            lhs = nextOfKind(std::next(lhs), _properties.end());
            rhs = nextOfKind(std::next(rhs), other._properties.end());
        }
        return lhs == _properties.end() && rhs == other._properties.end();
    };
    return _baseItem == other._baseItem &&
           _plot == other._plot &&
           _charges == other._charges &&
           _upgrades == other._upgrades &&
           _stolen == other._stolen &&
           _modelVariation == other._modelVariation &&
           _bodyVariation == other._bodyVariation &&
           _textureVariation == other._textureVariation &&
           _tag == other._tag &&
           _localizedName.id() == other._localizedName.id() &&
           _localizedName.str() == other._localizedName.str() &&
           samePropertiesOfKind(true) &&
           samePropertiesOfKind(false);
}

bool Item::mergeStackFrom(Item &other) {
    if (&other == this || !isStackCompatibleWith(other) ||
        _stackSize >= _maxStackSize || other._stackSize == 0) {
        return false;
    }
    const int moved = std::min<int>(
        _maxStackSize - _stackSize, other._stackSize);
    _stackSize += moved;
    other._stackSize -= moved;
    return other._stackSize == 0;
}

void Item::setDropable(bool dropable) {
    _dropable = dropable;
}

void Item::setStackSize(int stackSize) {
    _stackSize = stackSize;
}

void Item::setIdentified(bool value) {
    _identified = value;
}

void Item::setEquipped(bool equipped) {
    _equipped = equipped;
}

static constexpr int kItemAcquiredEvent = static_cast<int>(SavedSignalEventType::ItemAcquired);
static constexpr int kInventoryDisturbedEvent = static_cast<int>(SavedSignalEventType::InventoryDisturbed);
static constexpr int kItemLostEvent = static_cast<int>(SavedSignalEventType::ItemLost);
static constexpr int kItemGainedStrRef = 1449;
static constexpr int kItemLostStrRef = 1450;

// The creature at the top of a possessor: the possessor itself, or the one
// possessing the item that is the possessor; none for anything else.
static std::shared_ptr<Creature> topCreatureOf(const Game &game, uint32_t possessor) {
    if (const auto container = game.getObjectById<Item>(possessor)) {
        return game.getObjectById<Creature>(container->possessorId());
    }
    return game.getObjectById<Creature>(possessor);
}

uint32_t Item::possessorId() const {
    return isHeld() && _sharedPossessorId != script::kObjectInvalid ? _sharedPossessorId : _ownerId;
}

std::shared_ptr<Object> Item::possessor() const {
    return _game.getObjectById(possessorId());
}

void Item::setOwner(const Object &holder) {
    // The one possessing the item before: its possessor while held, else the
    // one possessing it when it last left a holder.
    uint32_t previousPossessor = possessorId();
    if (!isHeld()) {
        previousPossessor = _sharedPossessorId != script::kObjectInvalid ? _sharedPossessorId : _releasedFrom;
    }
    const auto previousTop = topCreatureOf(_game, previousPossessor);
    restoreOwner(holder);
    markForTop(holder, previousTop);
}

void Item::restoreOwner(const Object &holder) {
    _ownerId = holder.id();
    _releasedFrom = script::kObjectInvalid;
    // The party's shared inventory is kept on the player character; the
    // creature in control possesses what comes to it.
    const auto &party = _game.party();
    const auto controlled = party.player();
    const bool shared = controlled && !_equipped && holder.id() == party.actualPlayer()->id();
    _sharedPossessorId = shared ? controlled->id() : script::kObjectInvalid;
}

void Item::retakeForTop(const std::shared_ptr<Creature> &previousTop) {
    const auto controlled = _game.party().player();
    const auto holder = _game.getObjectById(_ownerId);
    if (!controlled || !holder) {
        return;
    }
    // What a creature wears stays possessed by it.
    if (!_equipped) {
        _sharedPossessorId = controlled->id();
    }
    markForTop(*holder, previousTop);
}

// An item coming to a player character becomes dropable and pickpocketable.
void Item::markForTop(const Object &holder, const std::shared_ptr<Creature> &previousTop) {
    std::shared_ptr<Creature> possessor;
    const Creature *top;
    if (const auto *container = dyn_cast<const Item>(&holder)) {
        possessor = _game.getObjectById<Creature>(container->possessorId());
        top = possessor.get();
    } else if (_sharedPossessorId != script::kObjectInvalid && _sharedPossessorId != holder.id()) {
        possessor = _game.getObjectById<Creature>(_sharedPossessorId);
        top = possessor.get();
    } else {
        top = dyn_cast<const Creature>(&holder);
    }
    if (top && top->isPC() && top != previousTop.get()) {
        _dropable = true;
        _pickpocketable = true;
    }
}

// With no module, as in character generation, there is none to tell.
void Item::announceKept() {
    if (!_game.module()) {
        return;
    }
    _game.queueScriptEvent(*_game.module(), *this, Event(kItemAcquiredEvent, {}, {}, {}, {_game.getObjectById(_id), possessor()}));
}

void Item::passTo(const Object &possessor, bool events, bool feedback) {
    if (possessorId() == possessor.id()) {
        if (events) {
            announceKept();
        }
        return;
    }
    const auto previousTop = topCreatureOf(_game, possessorId());
    if (previousTop != topCreatureOf(_game, possessor.id())) {
        reportLoss(previousTop, events, feedback);
    }
    announceAcquisition(possessorId(), possessor, events, feedback);
}

void Item::announceLoss(bool feedback) {
    const uint32_t previousPossessor = _sharedPossessorId != script::kObjectInvalid ? _sharedPossessorId : _releasedFrom;
    _sharedPossessorId = script::kObjectInvalid;
    _releasedFrom = script::kObjectInvalid;
    reportLoss(topCreatureOf(_game, previousPossessor), true, feedback);
}

void Item::announceSplitLoss(const Item &stack, bool feedback) {
    _sharedPossessorId = script::kObjectInvalid;
    _releasedFrom = stack.possessorId();
    announceLoss(feedback);
}

// The lost event names the item, and its caller is the creature that lost
// it. With no module, as in character generation, there is none to tell.
void Item::reportLoss(const std::shared_ptr<Creature> &previousTop, bool events, bool feedback) {
    if (!previousTop) {
        return;
    }
    if (events && _game.module()) {
        _game.queueScriptEvent(*_game.module(), *previousTop, Event(kItemLostEvent, {}, {}, {}, {_game.getObjectById(_id)}));
    }
    if (feedback && previousTop == _game.party().getLeader()) {
        _game.addFeedbackMessage(kItemLostStrRef, {{0, localizedName()}});
    }
}

void Item::announceAcquisition(uint32_t previousPossessor, const Object &possessor, bool events, bool feedback) {
    // With no module, as in character generation, there are no events.
    events = events && _game.module();
    const auto self = _game.getObjectById(_id);
    const auto previousTop = topCreatureOf(_game, previousPossessor);
    // A creature comes to possess an item in the shared inventory.
    if (isHeld() && _sharedPossessorId != script::kObjectInvalid && possessor.type() == ObjectType::Creature) {
        _sharedPossessorId = possessor.id();
        markForTop(*_game.getObjectById(_ownerId), previousTop);
    }
    const auto top = topCreatureOf(_game, possessor.id());
    if (top) {
        if (feedback && top != previousTop && top == _game.party().getLeader()) {
            _game.addFeedbackMessage(kItemGainedStrRef, {{0, localizedName()}});
        }
        if (events) {
            _game.queueScriptEvent(*_game.module(), *this, Event(kItemAcquiredEvent, {}, {}, {}, {self, top}));
        }
    }
    if (!events) {
        return;
    }
    // A placeable the item leaves, and one it comes to, is disturbed unless it
    // is destroyed once empty: the one left by the creature now at the item's
    // top, or else by the placeable it comes to; the one it comes to by the
    // creature at the item's top before, or else by the placeable it left.
    const auto left = _game.getObjectById<Placeable>(previousPossessor);
    const auto reached = _game.getObjectById<Placeable>(possessor.id());
    const auto disturb = [&](Placeable &placeable, const std::shared_ptr<Object> &disturber, InventoryDisturbType type) {
        if (placeable.dieWhenEmpty() || !disturber) {
            return;
        }
        _game.queueScriptEvent(placeable, *disturber, Event(kInventoryDisturbedEvent, {static_cast<int32_t>(type)}, {}, {}, {self}));
    };
    if (left) {
        disturb(*left, top ? std::static_pointer_cast<Object>(top) : std::static_pointer_cast<Object>(reached), InventoryDisturbType::Removed);
    }
    if (reached) {
        disturb(*reached, previousTop ? std::static_pointer_cast<Object>(previousTop) : std::static_pointer_cast<Object>(left), InventoryDisturbType::Added);
    }
}

void Item::keepMarksOf(const Item &stack) {
    _plot = stack._plot;
    _stolen = stack._stolen;
    _dropable = stack._dropable;
    _pickpocketable = stack._pickpocketable;
}

// Armour takes its row too: the game's armour material class is never set.
void Item::playDropSound() const {
    auto baseItems = _services.resource.twoDas.get("baseitems");
    auto sounds = _services.resource.twoDas.get("inventorysnds");
    if (!baseItems || !sounds) {
        return;
    }
    const int row = baseItems->getInt(_baseItem, "invsoundtype", -1);
    if (row < 0 || row >= sounds->getRowCount()) {
        return;
    }
    const std::string resRef = boost::to_lower_copy(sounds->getString(row, "inventorysound"));
    if (!resRef.empty()) {
        _services.audio.mixer.play(_services.resource.audioClips.get(resRef), audio::AudioType::Sound, kGuiSoundGroup);
    }
}

bool Item::isMineKit() const {
    if (_itemType != kTrapKitItemType) {
        return false;
    }
    return std::any_of(_properties.begin(), _properties.end(), [](const PropertyEntry &property) {
        return property.type() == ItemProperty::Trap && property.usable;
    });
}

std::pair<int, int> Item::monsterDamageDice() const {
    for (const auto &property : _properties) {
        if (!isPropertyActive(property) || property.type() != ItemProperty::MonsterDamage) {
            continue;
        }
        if (property.costValue == 0) {
            return {0, 0};
        }
        const auto cost = _services.game.combatTables.monsterDamageCost(property.costValue);
        return {cost.numDice, cost.die};
    }
    return {0, 0};
}

bool Item::isPropertyActive(const PropertyEntry &property) const {
    return property.upgradeType == PropertyEntry::kNoUpgrade || isUpgradeInstalled(property.upgradeType);
}

bool Item::hasActivePropertyTSL(ItemProperty type) const {
    return _game.isTSL() && hasActiveProperty(type);
}

bool Item::hasActiveProperty(ItemProperty type) const {
    for (const PropertyEntry &property : _properties) {
        if (property.type() == type && isPropertyActive(property)) {
            return true;
        }
    }
    return false;
}

std::vector<int> Item::massiveCriticalCosts() const {
    std::vector<int> costs;
    for (const PropertyEntry &property : _properties) {
        if (property.type() == ItemProperty::MassiveCriticals && isPropertyActive(property)) {
            costs.push_back(property.costValue);
        }
    }
    if (_game.isTSL() || costs.empty()) {
        return costs;
    }
    const auto &tables = _services.game.combatTables;
    return {*std::max_element(costs.begin(), costs.end(), [&tables](int left, int right) {
        return tables.damageCost(left).rank < tables.damageCost(right).rank;
    })};
}

static SavingThrow getItemOnHitSavingThrow(ItemOnHitSubtype subtype) {
    switch (subtype) {
    case ItemOnHitSubtype::Sleep:
    case ItemOnHitSubtype::Stun:
    case ItemOnHitSubtype::Confusion:
    case ItemOnHitSubtype::Fear:
    case ItemOnHitSubtype::Slow:
        return SavingThrow::Will;
    case ItemOnHitSubtype::Paralyze:
    case ItemOnHitSubtype::SlayRG:
    case ItemOnHitSubtype::SlayAG:
    case ItemOnHitSubtype::Knockdown:
        return SavingThrow::Fortitude;
    case ItemOnHitSubtype::AbilityDrain:
        return SavingThrow::Reflex;
    case ItemOnHitSubtype::ItemPoison:
    case ItemOnHitSubtype::InstantDeath:
        return SavingThrow::None;
    }
    assert(false && "unsupported item on-hit subtype");
    return SavingThrow::None;
}

static SavingThrowType getItemOnHitSavingThrowType(ItemOnHitSubtype subtype) {
    switch (subtype) {
    case ItemOnHitSubtype::Sleep:
    case ItemOnHitSubtype::Stun:
    case ItemOnHitSubtype::Confusion:
        return SavingThrowType::MindAffecting;
    case ItemOnHitSubtype::Fear:
        return SavingThrowType::Fear;
    case ItemOnHitSubtype::Paralyze:
        return SavingThrowType::Paralysis;
    case ItemOnHitSubtype::SlayRG:
    case ItemOnHitSubtype::SlayAG:
        return SavingThrowType::Death;
    case ItemOnHitSubtype::Slow:
    case ItemOnHitSubtype::AbilityDrain:
    case ItemOnHitSubtype::ItemPoison:
    case ItemOnHitSubtype::InstantDeath:
    case ItemOnHitSubtype::Knockdown:
        return SavingThrowType::All;
    }
    assert(false && "unsupported item on-hit subtype");
    return SavingThrowType::All;
}

std::vector<ItemOnHitProperty> Item::itemOnHitProperties() const {
    static constexpr char kOnHitDifficultyClassTable[] = "iprp_onhitdc";

    const auto &tables = _services.game.combatTables;
    std::vector<ItemOnHitProperty> result;
    ItemOnHitSelectionState selection;

    for (const PropertyEntry &property : _properties) {
        // KotOR has no Knockdown subtype.
        const auto lastSubtype = _game.isTSL() ? ItemOnHitSubtype::Knockdown : ItemOnHitSubtype::InstantDeath;
        if (!isPropertyActive(property) || property.type() != ItemProperty::OnHitProperties ||
            property.subtype > static_cast<int>(lastSubtype)) {
            continue;
        }

        const int parameterTable = tables.onHitParameterTable(property.subtype);

        ItemOnHitProperty value;
        value.subtype = static_cast<ItemOnHitSubtype>(property.subtype);
        value.savingThrow = getItemOnHitSavingThrow(value.subtype);
        value.savingThrowType = getItemOnHitSavingThrowType(value.subtype);
        value.parameter = property.paramValue;

        selection.select(value.subtype);
        value.appliesStateForDuration = appliesItemOnHitStateForDuration(value.subtype);
        if (parameterTable == kOnHitDurationParameterTable) {
            const auto duration = tables.onHitDuration(property.paramValue);
            selection.chance = duration.chance;
            selection.rounds = duration.rounds;
        }
        value.chance = selection.chance;
        value.duration = selection.rounds * (_game.isTSL() ? kOnHitStateSecondsPerRoundTSL : kOnHitStateSecondsPerRoundK1);

        value.difficultyClass = tables.costTable(kOnHitDifficultyClassTable)
                                    .row(property.costValue)
                                    .value.value_or(kDefaultOnHitDifficultyClass);
        result.push_back(value);
    }
    return result;
}

} // namespace game

} // namespace reone
