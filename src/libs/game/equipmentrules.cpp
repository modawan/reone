/*
 * Copyright (c) 2026 The reone project contributors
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

#include "reone/game/equipmentrules.h"

#include <algorithm>
#include <functional>
#include <iterator>

#include <boost/algorithm/string.hpp>

#include "reone/game/combattables.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/skills.h"
#include "reone/game/d20/spell.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/equipmentoperation.h"
#include "reone/game/game.h"
#include "reone/game/object.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/types.h"

namespace reone {

namespace game {

bool isMainHandWeaponSlot(int slot) {
    return slot == InventorySlots::rightWeapon || slot == InventorySlots::rightWeapon2;
}

bool isOffHandWeaponSlot(int slot) {
    return slot == InventorySlots::leftWeapon || slot == InventorySlots::leftWeapon2;
}

int getPairedMainHandSlot(int offHandSlot) {
    return offHandSlot == InventorySlots::leftWeapon2 ? InventorySlots::rightWeapon2 : InventorySlots::rightWeapon;
}

int getPairedOffHandSlot(int mainHandSlot) {
    return mainHandSlot == InventorySlots::rightWeapon2 ? InventorySlots::leftWeapon2 : InventorySlots::leftWeapon;
}

bool isOneHandedWeapon(const Item &item) {
    switch (item.weaponWield()) {
    case WeaponWield::StunBaton:
    case WeaponWield::SingleSword:
    case WeaponWield::BlasterPistol:
        return true;
    default:
        return false;
    }
}

bool isTwoHandedWeapon(const Item &item) {
    switch (item.weaponWield()) {
    case WeaponWield::DoubleBladedSword:
    case WeaponWield::BlasterRifle:
    case WeaponWield::HeavyWeapon:
        return true;
    default:
        return false;
    }
}

// Alternate hands share the equipable-slot entries of the primary hands.
static int getCandidateEquipSlot(int slot) {
    switch (slot) {
    case InventorySlots::rightWeapon2:
        return InventorySlots::rightWeapon;
    case InventorySlots::leftWeapon2:
        return InventorySlots::leftWeapon;
    default:
        return slot;
    }
}

// A cast-spell property of this spell lets anyone use a droid- or human-only item.
static constexpr int kRaceExemptCastSpell = 129;
// The spell of an antidote kit, which cures poison and heals nothing.
static constexpr int kRemovePoisonSpell = 67;
// The party members a squad recovery kit treats.
static constexpr int kSquadRecoveryMembers = 3;
// The iprp_costtable row of the minimum ability scores of Limit Use By Attribute.
static constexpr int kAttributeLimitCostTable = 26;

// The feedback lines of refused equipment.
static constexpr int kAlignmentRefusalStrRef = 1512;
static constexpr int kClassRefusalStrRef = 1513;
static constexpr int kRaceRefusalStrRef = 1514;
static constexpr int kFeatRefusalStrRef = 1475;
static constexpr int kGenderRefusalStrRef = 47993;
static constexpr int kAttributeRefusalStrRef = 117590;
static constexpr int kExcludedForCreatureRefusalStrRef = 130591;
static constexpr int kMinimumLevelRefusalStrRef = 1470;

std::optional<int> equipmentRefusalFeedback(EquipmentCandidateReason reason) {
    switch (reason) {
    case EquipmentCandidateReason::Alignment:
        return kAlignmentRefusalStrRef;
    case EquipmentCandidateReason::Class:
        return kClassRefusalStrRef;
    case EquipmentCandidateReason::Race:
        return kRaceRefusalStrRef;
    case EquipmentCandidateReason::Feat:
        return kFeatRefusalStrRef;
    case EquipmentCandidateReason::Gender:
        return kGenderRefusalStrRef;
    case EquipmentCandidateReason::Attribute:
        return kAttributeRefusalStrRef;
    case EquipmentCandidateReason::ExcludedForCreature:
        return kExcludedForCreatureRefusalStrRef;
    case EquipmentCandidateReason::MinimumLevel:
        return kMinimumLevelRefusalStrRef;
    default:
        return std::nullopt;
    }
}

bool reachesItemLevel(const Creature &creature, const Item &item) {
    if (!creature.isPC()) {
        return true;
    }
    const int cost = item.cost();
    const auto &limits = creature.services().game.combatTables.itemValueLimits();
    const int rows = static_cast<int>(limits.size());
    int row = 0;
    while (row < rows && cost > limits[row]) {
        ++row;
    }
    return creature.attributes().getAggregateLevel() >= row + 1;
}

bool hasEquipmentProficiency(const Creature &creature, const Item &item) {
    if (!item.isEquippable()) {
        return false;
    }
    if (creature.hasEffectiveFeat(FeatType::ProficiencyAll)) {
        return true;
    }
    return std::all_of(item.requiredFeats().begin(), item.requiredFeats().end(), [&creature](FeatType feat) {
        return creature.hasEffectiveFeat(feat);
    });
}

template <class Pred>
static bool anyActiveProperty(const Item &item, ItemProperty type, Pred pred) {
    return std::any_of(item.properties().begin(), item.properties().end(), [&](const Item::PropertyEntry &property) {
        return property.type() == type && item.isPropertyActive(property) && pred(property);
    });
}

template <class Pred>
static bool allActiveProperties(const Item &item, ItemProperty type, Pred pred) {
    return std::all_of(item.properties().begin(), item.properties().end(), [&](const Item::PropertyEntry &property) {
        return property.type() != type || !item.isPropertyActive(property) || pred(property);
    });
}

// Whether the item has a property of the type that its upgrades leave in force.
static bool hasProperty(const Item &item, ItemProperty type) {
    return item.hasActiveProperty(type);
}

// Limited to alignment groups, of which the creature needs to be in one.
static bool meetsAlignmentLimits(const Creature &creature, const Item &item) {
    if (!hasProperty(item, ItemProperty::UseLimitationAlignmentGroup) || creature.hasEffectiveFeat(FeatType::ProficiencyAll)) {
        return true;
    }
    return anyActiveProperty(item, ItemProperty::UseLimitationAlignmentGroup, [&creature](const Item::PropertyEntry &property) {
        return creature.isInAlignmentGroup(property.subtype);
    });
}

static bool meetsClassLimits(const Creature &creature, const Item &item) {
    if (!hasProperty(item, ItemProperty::UseLimitationClass) || creature.hasEffectiveFeat(FeatType::ProficiencyAll)) {
        return true;
    }
    const auto &classes = creature.attributes().classLevels();
    return anyActiveProperty(item, ItemProperty::UseLimitationClass, [&classes](const Item::PropertyEntry &property) {
        return std::any_of(classes.begin(), classes.end(), [&property](const auto &entry) {
            return entry.first && static_cast<int>(entry.first->type()) == property.subtype;
        });
    });
}

// A droid- or human-only base item refuses anyone else outright, except that
// in TSL a lenient check lets the wrong race through every race limit.
static bool meetsRaceLimits(const Creature &creature, const Item &item, bool tsl, bool strict) {
    const int race = static_cast<int>(creature.racialType());
    const int subrace = static_cast<int>(creature.subrace());
    const bool exempt = anyActiveProperty(item, ItemProperty::ActivateItem, [](const Item::PropertyEntry &property) {
        return property.subtype == kRaceExemptCastSpell;
    });
    if (item.droidOrHuman() != Item::DroidOrHuman::Anyone && !exempt) {
        bool matches = false;
        if (item.droidOrHuman() == Item::DroidOrHuman::DroidOnly) {
            matches = creature.racialType() == RacialType::Droid;
        } else if (item.droidOrHuman() == Item::DroidOrHuman::HumanOnly) {
            matches = creature.racialType() == RacialType::Human;
        } else {
            return false;
        }
        if (!matches) {
            return tsl && !strict;
        }
    }
    if (subrace >= 0 && subrace < 32 && (item.deniedSubraces() & (1u << subrace)) != 0) {
        return false;
    }
    const bool subraceLimits = tsl && hasProperty(item, ItemProperty::LimitUseBySubrace);
    if (!hasProperty(item, ItemProperty::UseLimitationRacialType) && !subraceLimits) {
        return true;
    }
    return std::any_of(item.properties().begin(), item.properties().end(), [&](const Item::PropertyEntry &property) {
        if (!item.isPropertyActive(property)) {
            return false;
        }
        if (property.type() == ItemProperty::UseLimitationRacialType) {
            return race == property.subtype;
        }
        return tsl && property.type() == ItemProperty::LimitUseBySubrace &&
               creature.racialType() != RacialType::Droid && subrace == property.subtype;
    });
}

static bool meetsFeatLimits(const Creature &creature, const Item &item) {
    if (!hasProperty(item, ItemProperty::UseLimitationFeat) || creature.hasEffectiveFeat(FeatType::ProficiencyAll)) {
        return true;
    }
    return allActiveProperties(item, ItemProperty::UseLimitationFeat, [&creature](const Item::PropertyEntry &property) {
        return creature.featRemainingUses(static_cast<FeatType>(property.subtype)) != 0;
    });
}

static bool meetsGenderLimits(const Creature &creature, const Item &item) {
    const int gender = static_cast<int>(creature.gender());
    return allActiveProperties(item, ItemProperty::LimitUseByGender, [gender](const Item::PropertyEntry &property) {
        return property.subtype == gender ||
               (property.subtype <= static_cast<int>(Gender::Female) && gender == static_cast<int>(Gender::Both));
    });
}

// Limited to named characters by tag (iprp_pc), or, by the first row, to the
// player's own character.
static bool meetsPlayerCharacterLimits(const Creature &creature, const Item &item) {
    static constexpr int kPlayerCreatedRow = 0;
    if (!hasProperty(item, ItemProperty::LimitUseByPc)) {
        return true;
    }
    const auto &tables = creature.services().game.combatTables;
    return anyActiveProperty(item, ItemProperty::LimitUseByPc, [&](const Item::PropertyEntry &property) {
        if (property.subtype == kPlayerCreatedRow) {
            return creature.isPlayerCreated();
        }
        return boost::iequals(tables.playerCharacterLimitTag(property.subtype), creature.tag());
    });
}

// Each limit names an ability and a minimum base score; a blank score, or one
// outside the table, is zero.
static bool meetsAttributeLimits(const Creature &creature, const Item &item) {
    if (!hasProperty(item, ItemProperty::LimitUseByAttribute)) {
        return true;
    }
    const auto &values = creature.services().game.combatTables.costTableAt(kAttributeLimitCostTable);
    return allActiveProperties(item, ItemProperty::LimitUseByAttribute, [&](const Item::PropertyEntry &property) {
        if (property.subtype > static_cast<int>(Ability::Charisma)) {
            return true;
        }
        const int required = values.row(property.costValue).value.value_or(0);
        return creature.attributes().getAbilityScore(static_cast<Ability>(property.subtype)) >= required;
    });
}

// The body wear Bao-Dur cannot put on (baseitems.2da rows).
static bool isExcludedForCreature(const Creature &creature, const Item &item) {
    static constexpr int kExcludedBodyWear[] = {35, 36, 37, 98, 99, 100, 102};
    if (!boost::iequals(creature.tag(), "baodur")) {
        return false;
    }
    return std::find(std::begin(kExcludedBodyWear), std::end(kExcludedBodyWear), item.baseItemType()) !=
           std::end(kExcludedBodyWear);
}

bool canUseItem(const Creature &creature, const Item &item, bool menuCheck) {
    const bool tsl = creature.game().isTSL();
    if (!meetsAlignmentLimits(creature, item) || !meetsClassLimits(creature, item) ||
        !meetsRaceLimits(creature, item, tsl, menuCheck))
        return false;
    if (!meetsFeatLimits(creature, item)) {
        return false;
    }
    if (tsl && (!meetsGenderLimits(creature, item) || !meetsPlayerCharacterLimits(creature, item) ||
                !meetsAttributeLimits(creature, item) || isExcludedForCreature(creature, item)))
        return false;
    if (!reachesItemLevel(creature, item)) {
        return false;
    }
    // A weapon may be at most one size larger than its user, unless it may be
    // wielded at any size.
    if (item.weaponType() != WeaponType::None && item.weaponWield() != WeaponWield::AnySize &&
        static_cast<int>(item.weaponSize()) - static_cast<int>(creature.size()) >= 2)
        return false;
    return !item.isEquippable() || hasEquipmentProficiency(creature, item);
}

bool isHurt(const Creature &creature) {
    return creature.currentHitPointsWithoutTemporary() < creature.maxHitPoints();
}

bool isAntidote(const Item &item) {
    return anyActiveProperty(item, ItemProperty::ActivateItem, [](const Item::PropertyEntry &property) {
        return property.subtype == kRemovePoisonSpell;
    });
}

bool needsTreatment(const Creature &creature, const Item &item) {
    const bool down = creature.isDead() || creature.isTemporarilyDead();
    switch (item.itemType()) {
    case Item::kStimItemType:
        return !down;
    case Item::kMedicalItemType:
    case Item::kDroidRepairItemType:
        if (down) {
            return false;
        }
        return isAntidote(item) ? creature.isPoisoned() : isHurt(creature);
    case Item::kSquadRecoveryItemType:
        for (int i = 0; i < kSquadRecoveryMembers; ++i) {
            const auto member = creature.game().party().getMember(i);
            if (member && isHurt(*member)) {
                return true;
            }
        }
        return false;
    default:
        return true;
    }
}

bool canTakeItem(const Creature &creature, const Item &item) {
    const bool menuCheck = item.itemType() != Item::kSquadRecoveryItemType;
    return canUseItem(creature, item, menuCheck);
}

bool canTreatMember(const Creature &creature, const Item &item) {
    return canTakeItem(creature, item) && needsTreatment(creature, item);
}

// The first property of a type that the item's upgrades leave in force.
static std::optional<std::reference_wrapper<const Item::PropertyEntry>> firstActiveProperty(const Item &item, ItemProperty type) {
    for (const auto &property : item.properties()) {
        if (property.type() == type && item.isPropertyActive(property)) {
            return std::cref(property);
        }
    }
    return std::nullopt;
}

static bool partyHasRace(Game &game, RacialType race) {
    return std::any_of(game.party().members().begin(), game.party().members().end(), [race](const auto &member) {
        return member.creature && member.creature->racialType() == race;
    });
}

static bool isEquippedBy(const Creature &creature, const Item &item) {
    return std::any_of(creature.equipment().begin(), creature.equipment().end(), [&item](const auto &entry) {
        return entry.second.get() == &item;
    });
}

bool isLeaderUsableItem(const Creature &leader, const Item &item, int flags) {
    Game &game = leader.game();
    const bool tsl = game.isTSL();
    const bool mineKit = (flags & LeaderUsableFlags::mines) && item.itemType() == Item::kTrapKitItemType;
    // A mine kit asks for a usable trap and a leader who can use the
    // Demolitions skill.
    auto trapUsable = [&]() {
        const auto trap = firstActiveProperty(item, ItemProperty::Trap);
        if (!trap) {
            return canUseItem(leader, item, true);
        }
        return trap->get().usable && leader.canUseSkill(SkillType::Demolitions) && canUseItem(leader, item, true);
    };
    const auto castSpell = firstActiveProperty(item, ItemProperty::ActivateItem);
    if (item.plotFlag()) {
        if (mineKit) {
            return trapUsable();
        }
        if (!castSpell) {
            return false;
        }
    } else {
        if (game.module()->area()->playerRestrictMode()) {
            return false;
        }
        const int type = item.itemType();
        const bool kit = type == Item::kMedicalItemType || type == Item::kSquadRecoveryItemType || type == Item::kDroidRepairItemType;
        if (tsl) {
            if (mineKit) {
                return trapUsable();
            }
            // TSL offers stims and healing kits whenever someone in the party
            // can take them: droids for repair kits, humans for the rest.
            if ((flags & LeaderUsableFlags::healing) && (kit || type == Item::kStimItemType)) {
                if (castSpell && !castSpell->get().usable) {
                    return false;
                }
                return partyHasRace(game, type == Item::kDroidRepairItemType ? RacialType::Droid : RacialType::Human);
            }
        } else {
            if ((flags & LeaderUsableFlags::healing) && kit) {
                return castSpell ? castSpell->get().usable && canUseItem(leader, item, true) : canUseItem(leader, item, true);
            }
            if ((flags & LeaderUsableFlags::self) && type == Item::kStimItemType) {
                if (castSpell && !castSpell->get().usable) {
                    return false;
                }
                return canUseItem(leader, item, true);
            }
            if (mineKit) {
                return trapUsable();
            }
        }
        if (!castSpell || !castSpell->get().usable) {
            return false;
        }
    }
    // Droid utilities and shields and forearm bands work only while worn.
    switch (item.itemType()) {
    case Item::kDroidUtilityItemType:
    case Item::kDroidShieldItemType:
    case Item::kForearmBandsItemType:
        if (!isEquippedBy(leader, item)) {
            return false;
        }
        break;
    default:
        break;
    }
    // Only a spell aimed at its user can be used from the inventory.
    static constexpr int kSelfItemTargeting = 1;
    if (!(flags & LeaderUsableFlags::self)) {
        return false;
    }
    auto spell = leader.services().game.spells.get(static_cast<SpellType>(castSpell->get().subtype));
    return spell && spell->itemTargeting == kSelfItemTargeting && canUseItem(leader, item, true);
}

EquipmentCandidateReason evaluateEquipmentAdmission(const Creature &creature, const Item &item) {
    const bool tsl = creature.game().isTSL();
    if (item.isNonEquippable()) {
        return EquipmentCandidateReason::NonEquippable;
    }
    if (!hasEquipmentProficiency(creature, item)) {
        return EquipmentCandidateReason::Proficiency;
    }
    if (!meetsAlignmentLimits(creature, item)) {
        return EquipmentCandidateReason::Alignment;
    }
    if (!meetsClassLimits(creature, item)) {
        return EquipmentCandidateReason::Class;
    }
    if (!meetsRaceLimits(creature, item, tsl, true)) {
        return EquipmentCandidateReason::Race;
    }
    if (!meetsFeatLimits(creature, item)) {
        return EquipmentCandidateReason::Feat;
    }
    if (tsl) {
        if (!meetsGenderLimits(creature, item)) {
            return EquipmentCandidateReason::Gender;
        }
        if (!meetsPlayerCharacterLimits(creature, item)) {
            return EquipmentCandidateReason::PlayerCharacter;
        }
        if (!meetsAttributeLimits(creature, item)) {
            return EquipmentCandidateReason::Attribute;
        }
        if (isExcludedForCreature(creature, item)) {
            return EquipmentCandidateReason::ExcludedForCreature;
        }
    }
    return EquipmentCandidateReason::None;
}

EquipmentSlotActivationDecision evaluateEquipmentSlotActivation(
    const Creature &creature,
    int requestedSlot) {

    EquipmentSlotActivationDecision result;
    result.requestedSlot = requestedSlot;

    if (!isOffHandWeaponSlot(requestedSlot)) {
        return result;
    }

    result.pairedSlot = getPairedMainHandSlot(requestedSlot);
    auto mainHand = creature.getEquippedItem(result.pairedSlot);
    if (mainHand && mainHand->weaponSize() == CreatureSize::Large) {
        result.available = false;
        result.reason = EquipmentSlotActivationReason::OffHandBlockedByLargeMainHandWeapon;
    }

    return result;
}

static void decideWeaponPair(
    const Creature &creature,
    const Item &item,
    EquipmentCandidateDecision &result) {

    const int requested = result.requestedSlot;
    const int mainSlot = isMainHandWeaponSlot(requested) ? requested : getPairedMainHandSlot(requested);
    const int offSlot = getPairedOffHandSlot(mainSlot);
    const auto mainHand = creature.getEquippedItem(mainSlot);
    const auto offHand = creature.getEquippedItem(offSlot);

    if (!mainHand && !offHand) {
        result.actualSlot = mainSlot;
        result.action = EquipmentCandidateAction::Equip;
        return;
    }
    if (!mainHand) {
        result.action = EquipmentCandidateAction::Reject;
        result.reason = EquipmentCandidateReason::OffHandWithoutMainHand;
        return;
    }
    const bool rangedChange = mainHand->isRanged() != item.isRanged();
    if (isTwoHandedWeapon(item) || (offHand && rangedChange)) {
        result.actualSlot = mainSlot;
        result.pairedSlot = offSlot;
        result.action = EquipmentCandidateAction::ClearPairAndEquip;
        return;
    }
    if (offHand) {
        result.action = EquipmentCandidateAction::Replace;
        return;
    }
    if (!rangedChange && isOneHandedWeapon(*mainHand) && requested == offSlot) {
        result.action = EquipmentCandidateAction::Equip;
        return;
    }
    result.actualSlot = mainSlot;
    result.action = EquipmentCandidateAction::Replace;
}

EquipmentCandidateDecision evaluateEquipmentCandidate(
    const Creature &creature,
    int requestedSlot,
    const Item *item) {

    EquipmentCandidateDecision result;
    result.requestedSlot = requestedSlot;
    result.actualSlot = requestedSlot;

    if (!item) {
        result.visible = true;
        result.valid = true;
        if (isMainHandWeaponSlot(requestedSlot)) {
            result.pairedSlot = getPairedOffHandSlot(requestedSlot);
            result.action = EquipmentCandidateAction::ClearMainHandAndOffHand;
        } else {
            result.action = EquipmentCandidateAction::ClearSlot;
        }
        return result;
    }

    // Screens list the items whose equipable slots include the requested slot.
    result.visible = item->isEquippable(getCandidateEquipSlot(requestedSlot));
    result.reason = evaluateEquipmentAdmission(creature, *item);
    if (result.reason != EquipmentCandidateReason::None) {
        result.action = EquipmentCandidateAction::Reject;
        return result;
    }
    if (isMainHandWeaponSlot(requestedSlot) || isOffHandWeaponSlot(requestedSlot)) {
        decideWeaponPair(creature, *item, result);
    } else {
        result.slotOccupied = static_cast<bool>(creature.getEquippedItem(requestedSlot));
        result.action = result.slotOccupied
                            ? EquipmentCandidateAction::Replace
                            : EquipmentCandidateAction::Equip;
    }
    if (result.action == EquipmentCandidateAction::Reject) {
        return result;
    }

    if (!item->isEquippable(getCandidateEquipSlot(result.actualSlot))) {
        result.action = EquipmentCandidateAction::Reject;
        result.reason = EquipmentCandidateReason::NotEquippableInActualSlot;
        return result;
    }
    result.valid = true;
    return result;
}

std::shared_ptr<Item> takeEquipmentCandidate(
    Game &game,
    Object &inventory,
    const std::shared_ptr<Item> &item) {

    bool last = false;
    if (!inventory.removeItem(item, last)) {
        return nullptr;
    }
    if (last) {
        return item;
    }

    auto split = game.newItemClone(*item);
    split->setStackSize(1);
    split->keepMarksOf(*item);
    // One taken out is no longer new, as the last of a stack is not.
    split->setNewlyAcquired(false);
    return split;
}

static std::shared_ptr<Area> activeAreaOwningItem(
    Game &game,
    const std::shared_ptr<Item> &item) {
    if (!item) return nullptr;
    auto module = game.module();
    auto area = module ? module->area() : nullptr;
    if (!area) return nullptr;
    auto owned = std::find_if(
        area->objects().begin(), area->objects().end(),
        [&item](const auto &candidate) {
            return candidate.get() == item.get();
        });
    return owned == area->objects().end() ? nullptr : area;
}

bool isActiveAreaOwnedItem(
    Game &game,
    const std::shared_ptr<Item> &item) {
    return static_cast<bool>(activeAreaOwningItem(game, item));
}

bool releaseAreaOwnedItem(
    Game &game,
    const std::shared_ptr<Item> &item) {
    if (!item || !item->isRuntimeLive() || item->isPresentationOnly() ||
        item->isEquipped() ||
        item->isHeld()) {
        return false;
    }
    auto area = activeAreaOwningItem(game, item);
    return area && area->releaseObject(item);
}

std::shared_ptr<Item> releaseHeldItem(
    Game &game,
    const std::shared_ptr<Item> &item) {
    auto owner = game.getObjectById(item->owner());
    if (!owner) {
        return nullptr;
    }
    auto leaving = item;
    if (auto creature = std::dynamic_pointer_cast<Creature>(owner);
        creature && item->isEquipped()) {
        leaving = runUnequip(game, *creature, item, nullptr, ItemStacking::Own, false);
        if (!leaving) {
            return nullptr;
        }
        owner = game.getObjectById(leaving->owner());
        if (!owner) {
            return nullptr;
        }
    }
    return owner->removeItemStack(leaving) ? leaving : nullptr;
}

ItemTransfer transferItemTo(
    Game &game,
    const std::shared_ptr<Item> &item,
    Object &receiver,
    ItemLossNotice loss) {
    if (!item || (!item->isRuntimeLive() && !item->isPresentationOnly()) ||
        (!receiver.isRuntimeLive() && !receiver.isPresentationOnly()) ||
        (item->isPresentationOnly() != receiver.isPresentationOnly()) ||
        item.get() == &receiver) {
        return {};
    }

    uint32_t ownerId = item->owner();
    if (ownerId == receiver.id() && !item->isEquipped()) {
        // A placeable takes back an item it holds: the item leaves its list
        // and is added again, as its newest item or joining a stack there.
        if (receiver.type() == ObjectType::Placeable) {
            receiver.removeItemStack(item);
            return {true, receiver.addItem(item)};
        }
        return {true, item};
    }

    if (!item->isHeld()) {
        // owner() describes nested inventory/equipment ownership; it does not
        // encode Area residency. Only an exact active-Area ownership edge makes
        // an unheld Item transferable. Everything else fails closed rather
        // than treating an unheld Item as freely claimable.
        if (item->isPresentationOnly() || item->isEquipped() ||
            std::find(receiver.items().begin(), receiver.items().end(), item) !=
                receiver.items().end()) {
            return {};
        }
        if (!releaseAreaOwnedItem(game, item)) {
            return {};
        }
        game.party().noteItemReceived(*item, receiver, nullptr);
        return {true, receiver.addItem(item)};
    }

    auto giver = game.getObjectById(ownerId);
    if (!giver)
        return {};

    auto moving = releaseHeldItem(game, item);
    if (!moving)
        return {};

    if (loss != ItemLossNotice::None) {
        moving->announceLoss(loss == ItemLossNotice::Told);
    }

    game.party().noteItemReceived(*moving, receiver, giver.get());
    return {true, receiver.addItem(moving)};
}

void announceAcquiredBy(
    const std::shared_ptr<Item> &item,
    const std::shared_ptr<Item> &held,
    const Object &creature,
    bool feedback) {
    if (!held) {
        return;
    }
    bool announced = true;
    if (held != item) {
        held->announceKept();
    } else if (const auto possessor = held->inSharedInventory() ? held->possessor() : nullptr) {
        held->announceAcquisition(script::kObjectInvalid, *possessor, feedback, feedback);
    } else {
        announced = false;
    }
    // Announced once, it is not announced again to the creature possessing it.
    if (!announced || held->possessorId() != creature.id()) {
        held->passTo(creature, true, feedback);
    }
}

void announceStoredFor(
    const std::shared_ptr<Item> &item,
    const std::shared_ptr<Item> &held,
    uint32_t previousPossessor,
    const Object &creature) {
    if (!held) {
        return;
    }
    if (held != item) {
        held->announceKept();
    } else if (const auto possessor = held->possessor()) {
        held->announceAcquisition(previousPossessor, *possessor, true, true);
    }
    if (held->possessorId() != creature.id()) {
        held->passTo(creature, true, true);
    }
}

ItemTransfer giveItemToCreature(
    Game &game,
    const std::shared_ptr<Item> &item,
    Object &receiver,
    const Object &creature,
    bool feedback) {
    const bool heldAlready = item->owner() == receiver.id() && !item->isEquipped();
    auto transfer = transferItemTo(game, item, receiver);
    if (!transfer) {
        return transfer;
    }
    if (heldAlready) {
        // An item the receiver holds already stays where it is and passes to
        // the creature: kept when it possesses it, else lost by the one that
        // did and acquired by the creature.
        item->passTo(creature, true, feedback);
    } else {
        announceAcquiredBy(item, transfer.held, creature, feedback);
    }
    return transfer;
}

} // namespace game

} // namespace reone
