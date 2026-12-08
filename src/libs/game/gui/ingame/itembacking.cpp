/*
 * Copyright (c) 2020-2026 The reone project contributors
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

#include "reone/game/gui/ingame/itembacking.h"

#include <array>

#include "reone/game/action/attackobject.h"
#include "reone/game/attack.h"
#include "reone/game/castspell.h"
#include "reone/game/combat.h"
#include "reone/game/di/services.h"
#include "reone/game/equipmentoperation.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/helditems.h"
#include "reone/game/itemdescription.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/rosterbrowse.h"
#include "reone/game/runtimeref.h"

using namespace reone::resource;
namespace reone::game {
namespace {

// Why the equipment screen will not open a slot or equip an item.
static constexpr int kRestrictModeSlotStrRef = 42346;
static constexpr int kLockedSlotStrRef = 125554;
static constexpr int kArmorInCombatSlotStrRef = 1506;
static constexpr int kOffHandUnderLargeWeaponStrRef = 42344;
static constexpr int kNoItemsForSlotStrRef = 42345;
static constexpr int kCannotEquipStrRef = 38450;
static constexpr int kWieldMismatchStrRef = 42271;
static constexpr int kLargeWeaponWithLockedOffHandStrRef = 125569;

// What the inventory tells the player about an item the leader cannot use now.
static constexpr int kNotUsableEquipmentStrRef = 42485;
static constexpr int kNotUsableStrRef = 42486;
static constexpr int kFullHealthStrRef = 42499;
// An antidote kit for a wounded creature that is not poisoned, which it
// would not heal.
static constexpr int kAntidoteNotNeededStrRef = 1434;
static constexpr int kSquadFullHealthStrRef = 48494;
static constexpr int kTSLSquadFullHealthStrRef = 48731;
static constexpr int kItemUseTooSoonStrRef = 42409;
static constexpr int kNotUsableWhileBrowsingStrRef = 49145;

// The roster places a TSL companion can take, browsed after the player, and
// the browse index of the player, before the first companion.
static constexpr int kRosterSize = static_cast<int>(Party::kK2NpcCount);
static constexpr int kPlayerBrowseIndex = RosterBrowse::kPlayer;

// Activating an entry uses the item, or explains why not: equipment and
// anything else the leader cannot use, or a healing item no one needs.
static void describeActivation(Game &game, const Creature &leader, const Item &item, MenuItemView &view) {
    auto message = [&view](int strRef) {
        view.activation = InventoryActivation::Message;
        view.messageStrRef = strRef;
    };
    // The leader is the one an item is used on here, so in TSL too it has to
    // be of the race the item is for.
    if (!isLeaderUsableItem(leader, item) || !canTakeItem(leader, item)) {
        message(item.isEquippable() ? kNotUsableEquipmentStrRef : kNotUsableStrRef);
        return;
    }
    if (!needsTreatment(leader, item)) {
        if (item.itemType() == Item::kSquadRecoveryItemType) {
            message(game.isTSL() ? kTSLSquadFullHealthStrRef : kSquadFullHealthStrRef);
        } else {
            message(isAntidote(item) && isHurt(leader) ? kAntidoteNotNeededStrRef : kFullHealthStrRef);
        }
        return;
    }
    view.activation = InventoryActivation::Use;
}

// TSL appearances can lock slots; a locked hand also locks its alternate.
static bool isEquipmentSlotLocked(const Creature &creature, int slot) {
    const uint32_t locked = creature.equipSlotsLocked();
    if (slot == InventorySlots::leftWeapon2) {
        slot = InventorySlots::leftWeapon;
    }
    if (slot == InventorySlots::rightWeapon2) {
        slot = InventorySlots::rightWeapon;
    }
    return (locked & equipmentSlotMask(slot)) != 0;
}

// The inventory lists what is worn in these slots, and in TSL in the other weapon set's.
static bool isInventoryListedEquipmentSlot(int slot, bool tsl) {
    switch (slot) {
    case InventorySlots::head:
    case InventorySlots::body:
    case InventorySlots::hands:
    case InventorySlots::rightWeapon:
    case InventorySlots::leftWeapon:
    case InventorySlots::leftArm:
    case InventorySlots::rightArm:
    case InventorySlots::implant:
    case InventorySlots::belt:
        return true;
    case InventorySlots::rightWeapon2:
    case InventorySlots::leftWeapon2:
        return tsl;
    default:
        return false;
    }
}

// The base items TSL counts as useable.
static constexpr int kFirstUseableBaseItem = 53;
static constexpr int kLastUseableBaseItem = 56;

// A weapon a droid wears on an arm.
static bool isDroidArmWeapon(const Item &item) {
    return (item.isEquippable(InventorySlots::leftArm) || item.isEquippable(InventorySlots::rightArm)) &&
           item.droidOrHuman() == Item::DroidOrHuman::DroidOnly;
}

// In direct combat, an item used too recently holds back the next.
static bool isItemUseHeldBack(const Creature &user) {
    return user.isInCombat() && user.combatActivationType() == CombatActivation::Direct &&
           user.isItemUseCoolingDown();
}

static bool isUseableBaseItem(const Item &item) {
    return item.baseItemType() >= kFirstUseableBaseItem && item.baseItemType() <= kLastUseableBaseItem;
}

// KotOR's filters: new, plot, equippable, neither plot nor equippable, and
// what the inventory's subject can use. TSL's: datapads; weapons, a droid's
// arm weapons among them; the rest of what is worn; its useable base items;
// plot; and what is neither worn, a datapad nor useable.
static bool itemMatchesFilter(const Item &item, const std::shared_ptr<Creature> &subject, InventoryFilter filter, bool tsl) {
    switch (filter) {
    case InventoryFilter::All:
        return true;
    case InventoryFilter::New:
        return item.isNewlyAcquired();
    case InventoryFilter::Quest:
        return item.plotFlag();
    case InventoryFilter::Equippable:
        return item.isEquippable();
    case InventoryFilter::Utility:
        return !item.plotFlag() && !item.isEquippable();
    case InventoryFilter::Useable:
        if (tsl) {
            return isUseableBaseItem(item);
        }
        return subject && isLeaderUsableItem(*subject, item);
    case InventoryFilter::Datapad:
        return item.itemType() == Item::kDatapadItemType;
    case InventoryFilter::Weapon:
        return item.isEquippable(InventorySlots::rightWeapon) || item.isEquippable(InventorySlots::leftWeapon) ||
               isDroidArmWeapon(item);
    case InventoryFilter::Armor:
        return item.isWornOnBody() && !isDroidArmWeapon(item);
    case InventoryFilter::Misc:
        return !item.isEquippable() && item.itemType() != Item::kDatapadItemType && !isUseableBaseItem(item);
    default:
        return true;
    }
}

// The weapons the screen pairs in two hands: two swords, or two pistols.
static bool weaponsPair(const Item &weapon, const Item &other) {
    return weapon.weaponWield() == other.weaponWield() &&
           (weapon.weaponWield() == WeaponWield::SingleSword || weapon.weaponWield() == WeaponWield::BlasterPistol);
}

// Whether the off hand keeps its weapon as the main hand takes another: one
// that is not large and pairs with it.
static bool leavesOffHand(const Item &weapon, const Item &offHand) {
    return weapon.weaponSize() != CreatureSize::Large && weaponsPair(weapon, offHand);
}

class ItemMenuBacking final : public IInventoryMenuBacking, public IEquipmentMenuBacking {
public:
    ItemMenuBacking(Game &game, ServicesView &services) :
        _game(game), _services(services) {}

    void beginEquipment() override {
        _browseIndex = kPlayerBrowseIndex;
        if (_game.isTSL()) {
            _browseRoster = _game.party().isRosterPaged();
            _browseSubject = _browseRoster ? _game.party().player() : nullptr;
            return;
        }
        startRosterBrowse();
    }

    // KotOR's inventory browses the roster where its equipment screen does.
    void openInventory() override {
        _browseIndex = kPlayerBrowseIndex;
        _browseSubject.reset();
        startRosterBrowse();
    }

    void endEquipment() override {
        _browseRoster = false;
        _browseIndex = kPlayerBrowseIndex;
        _browseSubject.reset();
    }

    std::shared_ptr<Creature> browsedCharacter() const override {
        return _browseRoster ? browsedSubject() : nullptr;
    }
    int browsedRosterIndex() const override {
        if (!_browseRoster) {
            return kPlayerBrowseIndex;
        }
        return _game.isTSL() ? _browseIndex : _rosterBrowse.shown();
    }

    // TSL's pager goes, either way round, from the player through each
    // available companion standing aboard, which the party takes as that
    // companion's creature, or held by the party, and back to the player.
    void nextCharacter() override {
        if (!_browseRoster) {
            return;
        }
        // KotOR shows the next companion that can be shown, or the leader
        // after the last.
        if (!_game.isTSL()) {
            _rosterBrowse.showNext(rosterBrowseShowable(_game.party()));
            fillRosterButtons(_game.party(), _rosterBrowse);
            return;
        }
        int index = _browseIndex;
        for (int attempts = 0; attempts < kRosterSize; ++attempts) {
            if (++index == kRosterSize) {
                selectCharacter(kPlayerBrowseIndex, _game.party().player());
                return;
            }
            if (auto creature = pagedCompanion(index)) {
                selectCharacter(index, creature);
                return;
            }
        }
    }

    bool changeCharacter(int count) override {
        return _game.party().changeToNextLivingMember(count, false);
    }

    bool changeToMember(int place) override {
        return _game.party().changeToMember(place, false);
    }

    void showPortraitCharacter(int count) override {
        if (!_browseRoster || _game.isTSL()) {
            return;
        }
        _rosterBrowse.choose(count - 1, rosterBrowseShowable(_game.party()));
        fillRosterButtons(_game.party(), _rosterBrowse);
    }

    void pagePortraits(bool right) override {
        // The arrows page the roster only while it is browsed.
        if (!_browseRoster || _game.isTSL()) {
            return;
        }
        _rosterBrowse.page(right, rosterBrowseShowable(_game.party()));
    }

    void previousCharacter() override {
        if (!_browseRoster) {
            return;
        }
        int index = _browseIndex;
        for (int attempts = 0; attempts < kRosterSize; ++attempts) {
            if (--index == kPlayerBrowseIndex) {
                selectCharacter(kPlayerBrowseIndex, _game.party().player());
                return;
            }
            // Before the player comes the last companion.
            if (index < kPlayerBrowseIndex) {
                index = kRosterSize - 1;
            }
            if (auto creature = pagedCompanion(index)) {
                selectCharacter(index, creature);
                return;
            }
        }
    }

    InventoryView readInventory(InventoryFilter filter) override {
        bindSubject();
        _condition = condition();
        InventoryView view;
        view.subject = subjectView();
        auto owner = _owner.resolve();
        auto subject = _subject.resolve();
        if (!owner) {
            return view;
        }
        const bool tsl = _game.isTSL();
        // The inventory's subject is the leader, who uses its items. While
        // KotOR's browse shows a companion, no item is used.
        const bool companionBrowsed =
            _browseRoster && !tsl && _rosterBrowse.shown() != RosterBrowse::kPlayer;
        auto describeForUse = [&](const std::shared_ptr<Item> &item, bool equipped) {
            auto entry = describe(item, equipped);
            if (companionBrowsed) {
                entry.activation = InventoryActivation::Message;
                entry.messageStrRef = kNotUsableWhileBrowsingStrRef;
            } else if (subject) {
                describeActivation(_game, *subject, *item, entry);
            }
            return entry;
        };
        if (subject) {
            view.itemUseHeldBack = isItemUseHeldBack(*subject);
            for (const auto &[slot, item] : subject->equipment()) {
                if (isInventoryListedEquipmentSlot(slot, tsl) && listable(item) &&
                    itemMatchesFilter(*item, subject, filter, tsl)) {
                    view.items.push_back(describeForUse(item, true));
                }
            }
        }
        for (const auto &item : owner->items()) {
            if (listable(item) && itemMatchesFilter(*item, subject, filter, tsl)) {
                view.items.push_back(describeForUse(item, false));
            }
        }
        return view;
    }

    std::string interfaceText(int strRef) const override { return _game.getInterfaceText(strRef); }

    std::optional<int> useItem(uint64_t handle) override {
        auto item = listedItem(handle);
        auto leader = _subject.resolve();
        if (!item || !leader || leader != _game.party().getLeader()) {
            return std::nullopt;
        }
        MenuItemView now;
        describeActivation(_game, *leader, *item, now);
        if (now.activation == InventoryActivation::Message) {
            return now.messageStrRef;
        }
        if (isItemUseHeldBack(*leader)) {
            return kItemUseTooSoonStrRef;
        }
        useItemAtOnce(_game, *leader, item);
        return std::nullopt;
    }

    void enterItem(uint64_t handle) override {
        auto item = listedItem(handle);
        if (!item || !item->isNewlyAcquired()) {
            return;
        }
        for (const auto &seen : _seenNewItems) {
            if (seen.resolve() == item) {
                return;
            }
        }
        _seenNewItems.emplace_back(item);
    }

    bool leaveItem(uint64_t handle) override {
        auto item = listedItem(handle);
        if (!_game.isTSL() || !item || !item->isNewlyAcquired()) {
            return false;
        }
        item->setNewlyAcquired(false);
        return true;
    }

    InventoryFilter filter() const override { return _game.inventoryFilter(); }

    void setFilter(InventoryFilter filter) override { _game.setInventoryFilter(filter); }

    bool itemUseHeldBack() const override {
        auto subject = _subject.resolve();
        return subject && isItemUseHeldBack(*subject);
    }

    void closeInventory() override {
        for (const auto &seen : _seenNewItems) {
            if (auto item = seen.resolve()) {
                item->setNewlyAcquired(false);
            }
        }
        _seenNewItems.clear();
    }

    EquipmentView readEquipmentOverview() override {
        bindSubject();
        _slot = -1;
        _changedSlot = -1;
        EquipmentView view = describeEquipment();
        view.revision = _revision;
        return view;
    }

    EquipmentView readEquipmentStats() override { return describeEquipment(); }

    EquipmentView readEquipment(int slot) override {
        EquipmentView view = readEquipmentOverview();
        _slot = slot;
        _changedSlot = slot;
        auto owner = _owner.resolve();
        auto subject = _subject.resolve();
        if (!owner || !subject || slot < 0) {
            return view;
        }
        auto equipped = subject->getEquippedItem(slot);
        if (live(equipped)) {
            view.items.push_back(describe(equipped, true));
        }
        if (isOffHandWeaponSlot(slot) && !equipped && !subject->getEquippedItem(getPairedMainHandSlot(slot))) {
            _changedSlot = getPairedMainHandSlot(slot);
        }
        // A slot that will not open lists its items too, but nothing goes in an
        // off hand under a large weapon.
        if (evaluateEquipmentSlotActivation(*subject, slot).available) {
            listCandidates(*subject, *owner, slot, view);
        }
        view.slotRefusalStrRef = slotRefusal(*subject, slot, view.items.empty());
        view.slotAvailable = view.slotRefusalStrRef == 0;
        return view;
    }

    // The vitality follows its maximum, as it does once the item is on.
    EquipmentView previewEquipment(uint64_t handle) override {
        auto subject = _subject.resolve();
        auto item = handle != 0 ? listedItem(handle) : nullptr;
        if (!subject || _changedSlot < 0 || (handle != 0 && !item)) {
            return describeEquipment();
        }
        const int maximum = subject->maxHitPoints();
        EquipmentView view;
        subject->evaluateWithEquipment(equipmentWith(*subject, item), [&]() {
            view = describeEquipment();
        });
        view.subject.currentHitPoints += view.subject.maxHitPoints - maximum;
        return view;
    }

    // A request made on a list since closed, or on a character or items
    // since changed, changes nothing.
    void equip(uint64_t revision, uint64_t handle, int slot) override {
        auto subject = _subject.resolve();
        auto owner = _owner.resolve();
        auto item = handle != 0 ? listedItem(handle) : nullptr;
        if (revision != _revision || slot != _slot || slot < 0 || !subject || !owner || (handle != 0 && !item) ||
            viewChanged()) {
            _result = EquipmentRequestResult {revision, EquipmentRequestOutcome::Stale};
            return;
        }
        // Selections made before the request do not survive it.
        ++_revision;
        _result = EquipmentRequestResult {revision, requestOutcome(changeOpenSlot(*subject, *owner, item))};
    }

    std::optional<EquipmentRequestResult> equipmentResult() const override { return _result; }

    bool viewChanged() const override {
        return wornChanged() || carriedChanged();
    }

    bool conditionChanged() const override { return !(condition() == _condition); }

    // The controlled character swaps its weapon sets; nothing is swapped
    // while the roster is browsed.
    void switchWeapons() override {
        if (_browseRoster) {
            return;
        }
        if (auto leader = _game.party().getLeader()) {
            leader->requestSwitchWeapons(true);
        }
    }

    bool weaponSwapCoolingDown() const override {
        auto leader = _game.party().getLeader();
        return leader && leader->isSwitchWeaponsCoolingDown();
    }

private:
    /**
     * What the inventory shows of the character beside its items, and what
     * decides whether a healing item is needed.
     */
    struct Condition {
        int hitPoints {0};
        int maxHitPoints {0};
        int defense {0};
        bool poisoned {false};
        /** Which of the first three party members are hurt. */
        std::array<bool, 3> membersHurt {};

        bool operator==(const Condition &other) const {
            return hitPoints == other.hitPoints && maxHitPoints == other.maxHitPoints && defense == other.defense &&
                   poisoned == other.poisoned && membersHurt == other.membersHurt;
        }
    };

    Game &_game;
    ServicesView &_services;
    RuntimeObjectRef<Creature> _subject;
    /** The character TSL's roster pager shows. */
    RuntimeObjectRef<Creature> _browseSubject;
    bool _browseRoster {false};
    /** KotOR's roster browse on the backing's screen: the roster place it shows, and its buttons. */
    RosterBrowse _rosterBrowse;
    /** The roster place TSL's roster pager shows, or kPlayerBrowseIndex. */
    int _browseIndex {kPlayerBrowseIndex};
    RuntimeObjectRef<Creature> _owner;
    uint64_t _revision {0};
    uint64_t _nextHandle {1};
    int _slot {-1};
    /**
     * The slot the open list changes: the open slot, or for an off hand
     * opened with both hands empty its main hand, which has to be filled
     * first.
     */
    int _changedSlot {-1};
    std::unordered_map<uint64_t, RuntimeObjectRef<Item>> _items;
    std::map<int, RuntimeObjectRef<Item>> _equipment;
    /** The party's carried items when the screen last read them. */
    HeldItems _carried;
    /** The shown character's condition when the inventory was last read. */
    Condition _condition;
    std::optional<EquipmentRequestResult> _result;
    /** The new items selected in the inventory since it last closed. */
    std::vector<RuntimeObjectRef<Item>> _seenNewItems;

    bool live(const std::shared_ptr<Item> &item) const {
        return item && item->isRuntimeLive() && _game.getObjectById(item->id()) == item;
    }
    // The item a listed row shows, while it exists.
    std::shared_ptr<Item> listedItem(uint64_t handle) const {
        auto entry = _items.find(handle);
        auto item = entry != _items.end() ? entry->second.resolve() : nullptr;
        return live(item) ? item : nullptr;
    }
    // A spent item leaves the inventory list at once, before it is destroyed.
    bool listable(const std::shared_ptr<Item> &item) const {
        return live(item) && item->stackSize() > 0;
    }
    // KotOR's browse starts on the leader, its portrait buttons filled from
    // the roster.
    void startRosterBrowse() {
        _browseRoster = _game.party().isRosterBrowsed();
        _rosterBrowse.reset();
        if (_browseRoster) {
            fillRosterButtons(_game.party(), _rosterBrowse);
        }
    }
    // An available companion's creature standing in the area, else the one
    // the party holds for it while it is still live, or null.
    std::shared_ptr<Creature> pagedCompanion(int index) {
        if (!_game.party().isMemberAvailable(index)) {
            return nullptr;
        }
        if (auto placed = _game.party().bindPlacedCompanion(index, *_game.module()->area())) {
            return placed;
        }
        return rosterBrowseCreature(_game.party(), index);
    }
    // TSL's roster pager shows the companion at roster place npc.
    void selectCharacter(int npc, const std::shared_ptr<Creature> &creature) {
        _browseIndex = npc;
        _browseSubject = creature;
    }
    // The character shown while the roster is browsed: the creature of the
    // roster place KotOR's browse shows, or the one TSL's pager shows.
    std::shared_ptr<Creature> browsedSubject() const {
        return _game.isTSL() ? _browseSubject.resolve() : rosterBrowseCreature(_game.party(), _rosterBrowse.shown());
    }
    std::shared_ptr<Creature> selectedSubject() const {
        return _browseRoster ? browsedSubject() : _game.party().getLeader();
    }
    // The shown character's equipped items and values as they are now.
    EquipmentView describeEquipment() {
        EquipmentView view;
        view.subject = subjectView();
        auto owner = _owner.resolve();
        auto subject = _subject.resolve();
        if (!owner || !subject) {
            return view;
        }
        view.droid = subject->racialType() == RacialType::Droid;
        for (const auto &[equippedSlot, item] : subject->equipment()) {
            if (live(item)) {
                view.equipment[equippedSlot] = item->icon();
            }
        }
        // A large or double-bladed weapon shows in the other hand's slot too.
        for (int mainSlot : {InventorySlots::rightWeapon, InventorySlots::rightWeapon2}) {
            const auto weapon = subject->getEquippedItem(mainSlot);
            if (live(weapon) &&
                (weapon->weaponSize() == CreatureSize::Large || weapon->weaponWield() == WeaponWield::DoubleBladedSword)) {
                const int offSlot = getPairedOffHandSlot(mainSlot);
                view.equipment[offSlot] = weapon->icon();
                view.sharedSlots.insert(offSlot);
            }
        }
        // The slots the screen shows that TSL's appearance locks.
        if (_game.isTSL()) {
            for (int slot = 0; slot < InventorySlots::count; ++slot) {
                if (isInventoryListedEquipmentSlot(slot, true) && isEquipmentSlotLocked(*subject, slot)) {
                    view.lockedSlots.insert(slot);
                }
            }
        }
        // The main hand shows the right-hand weapon, or an unarmed hit. The
        // off hand shows a double-bladed right-hand weapon, else the left-hand
        // weapon, and stays blank without either. A weapon's value counts as
        // raised when the item and effect modifiers lift a damage bound, or
        // when the attack exceeds the base attack bonus; an unarmed hit's never
        // does.
        auto describeHand = [&subject](const std::shared_ptr<Item> &weapon, bool offHand, std::string &damage, bool &damageRaised,
                                       std::string &attack, bool &attackRaised) {
            int minimum, maximum, baseMinimum, baseMaximum;
            subject->getDamageRange(weapon, offHand, true, minimum, maximum);
            subject->getDamageRange(weapon, offHand, false, baseMinimum, baseMaximum);
            damage = str(boost::format("%d-%d") % minimum % maximum);
            damageRaised = minimum > baseMinimum || maximum > baseMaximum;
            const auto breakdown = subject->getShownAttackBonus(weapon, offHand);
            const int bonus = breakdown.total();
            attack = (bonus > 0 ? "+" : "") + std::to_string(bonus);
            attackRaised = bonus > breakdown.baseAttackBonus;
        };
        auto right = subject->getEquippedItem(InventorySlots::rightWeapon);
        describeHand(right, false, view.mainDamage, view.mainDamageRaised, view.mainAttack, view.mainAttackRaised);
        if (!right) {
            view.mainDamageRaised = false;
            view.mainAttackRaised = false;
        }
        auto off = subject->getEquippedOffhandWeapon();
        if (off) {
            describeHand(off, true, view.offDamage, view.offDamageRaised, view.offAttack, view.offAttackRaised);
        }
        // TSL also shows the other weapon set as it will be when switched to.
        if (_game.isTSL()) {
            auto equipment = subject->equipment();
            std::swap(equipment[InventorySlots::rightWeapon], equipment[InventorySlots::rightWeapon2]);
            std::swap(equipment[InventorySlots::leftWeapon], equipment[InventorySlots::leftWeapon2]);
            subject->evaluateWithEquipment(std::move(equipment), [&]() {
                // TSL does not colour these values.
                bool raised = false;
                describeHand(subject->getEquippedItem(InventorySlots::rightWeapon), false,
                             view.mainDamage2, raised, view.mainAttack2, raised);
                if (auto off = subject->getEquippedOffhandWeapon()) {
                    describeHand(off, true, view.offDamage2, raised, view.offAttack2, raised);
                }
            });
        }
        return view;
    }

    // What the character would wear with the item in the slot the open list
    // changes, or with none it is cleared: a main hand takes its off hand with
    // it unless that leaves it be.
    std::map<int, std::shared_ptr<Item>> equipmentWith(const Creature &subject, const std::shared_ptr<Item> &item) const {
        auto equipment = subject.equipment();
        if (item && item == subject.getEquippedItem(_changedSlot)) {
            return equipment;
        }
        if (clearsOffHand(subject, item)) {
            equipment.erase(getPairedOffHandSlot(_changedSlot));
        }
        if (item) {
            equipment[_changedSlot] = item;
        } else {
            equipment.erase(_changedSlot);
        }
        return equipment;
    }
    // Whether the item, or none, put in the slot the open list changes puts
    // away what the off hand holds.
    bool clearsOffHand(const Creature &subject, const std::shared_ptr<Item> &item) const {
        if (!isMainHandWeaponSlot(_changedSlot)) {
            return false;
        }
        const auto offHand = subject.getEquippedItem(getPairedOffHandSlot(_changedSlot));
        return offHand && !(item && leavesOffHand(*item, *offHand));
    }
    // Lists the party's carried items that go in the slot, and whether and why
    // each is refused.
    void listCandidates(const Creature &subject, const Object &owner, int slot, EquipmentView &view) {
        const bool hideUnequippable = _game.feedbackOptions().hideUnequippable;
        for (const auto &item : owner.items()) {
            if (!live(item) || !evaluateEquipmentCandidate(subject, slot, item.get()).visible) {
                continue;
            }
            // Items only droids or only humans wear are not listed for the others.
            if ((item->droidOrHuman() == Item::DroidOrHuman::HumanOnly && subject.racialType() != RacialType::Human) ||
                (item->droidOrHuman() == Item::DroidOrHuman::DroidOnly && subject.racialType() != RacialType::Droid)) {
                continue;
            }
            if (hideUnequippable && !(hasEquipmentProficiency(subject, *item) && admitsItem(subject, *item))) {
                continue;
            }
            auto entry = describe(item, false);
            entry.refusal = refusalOf(subject, *item);
            view.items.push_back(std::move(entry));
        }
    }
    // Why the slot will not open, or 0: the area restricts play, the slot is
    // locked, it is the armour slot in direct combat, it is the off hand under
    // a large weapon, or nothing can go in it.
    int slotRefusal(const Creature &subject, int slot, bool empty) const {
        if (_game.module()->area()->playerRestrictMode()) {
            return kRestrictModeSlotStrRef;
        }
        if (_game.isTSL() && isEquipmentSlotLocked(subject, slot)) {
            return kLockedSlotStrRef;
        }
        if (slot == InventorySlots::body && isArmorChangeRefused(subject)) {
            return kArmorInCombatSlotStrRef;
        }
        if (!evaluateEquipmentSlotActivation(subject, slot).available) {
            return kOffHandUnderLargeWeaponStrRef;
        }
        return empty ? kNoItemsForSlotStrRef : 0;
    }
    // Whether the character may put the item in the slot the open list
    // changes. A main hand takes whatever the character can use, and TSL's
    // other weapon set goes by that alone too, its hands paired as the first
    // set's are.
    bool admitsItem(const Creature &subject, const Item &item) const {
        if (!reachesItemLevel(subject, item)) {
            return false;
        }
        if (isMainHandWeaponSlot(_changedSlot) || _changedSlot == InventorySlots::leftWeapon2) {
            return evaluateEquipmentAdmission(subject, item) == EquipmentCandidateReason::None;
        }
        return evaluateEquipmentCandidate(subject, _changedSlot, &item).valid;
    }
    // Why the open list will not put the item on. A large weapon refused only
    // for the locked off hand is listed as usable, and says why once chosen.
    ItemRefusal refusalOf(const Creature &subject, const Item &item) const {
        if (isMainHandWeaponSlot(_changedSlot) && item.weaponSize() == CreatureSize::Large && _game.isTSL() &&
            isEquipmentSlotLocked(subject, getPairedOffHandSlot(_changedSlot))) {
            return {kLargeWeaponWithLockedOffHandStrRef, !admitsItem(subject, item)};
        }
        // Beside a main hand's weapon an off hand takes only a matching sword
        // or pistol; a main hand puts away an off hand that does not match.
        if (isOffHandWeaponSlot(_changedSlot)) {
            auto mainHand = subject.getEquippedItem(getPairedMainHandSlot(_changedSlot));
            if (mainHand && !weaponsPair(item, *mainHand)) {
                return {kWieldMismatchStrRef, true};
            }
        }
        if (!admitsItem(subject, item)) {
            return {kCannotEquipStrRef, true};
        }
        return {};
    }
    // A change made on the screen replaces whatever the character was doing.
    void replaceActions(Creature &subject) {
        subject.clearAllActions(true);
        _game.combat().discardEquipment(subject);
    }
    // One that is fighting takes up its round's target again after each
    // change: in TSL with an attack of its own behind the change, which waits
    // for no round's end; in KotOR through its round.
    void resumeAttack(Creature &subject) {
        auto target = subject.isInCombat() ? subject.getRoundTarget() : nullptr;
        if (!target) {
            return;
        }
        if (_game.isTSL()) {
            subject.addAction(_game.newAction<AttackObjectAction>(target));
        } else {
            _game.combat().scheduleAttack(subject, target);
        }
    }
    // Puts the item, or none, in the slot the open list changes. Choosing what
    // the slot holds, or an item that would stack with it, changes nothing: the
    // held one stays lit and the character's actions go on. What goes is put
    // out at once, an off hand first.
    EquipmentOperationOutcome changeOpenSlot(Creature &subject, Object &owner, const std::shared_ptr<Item> &item) {
        const auto occupant = subject.getEquippedItem(_changedSlot);
        if (item == occupant || (item && occupant && occupant->isStackCompatibleWith(*item))) {
            return EquipmentOperationOutcome::Unchanged;
        }
        if (item && refusalOf(subject, *item).refused()) {
            return EquipmentOperationOutcome::Rejected;
        }
        std::shared_ptr<Item> offHand;
        if (clearsOffHand(subject, item)) {
            const int offHandSlot = getPairedOffHandSlot(_changedSlot);
            offHand = subject.getEquippedItem(offHandSlot);
            subject.putOutItemLeavingSlot(offHandSlot);
        }
        subject.putOutItemLeavingSlot(_changedSlot);
        replaceActions(subject);
        // Clearing the main hand clears the off hand with it. The hand is
        // drawn once, as the main hand takes its item.
        if (item && offHand) {
            runUnequip(_game, subject, offHand, nullptr, ItemStacking::Join, !_game.isTSL(), false);
        }
        const auto outcome = applyEquipmentOperation(_game, subject, owner, item, _changedSlot);
        resumeAttack(subject);
        return outcome;
    }
    static EquipmentRequestOutcome requestOutcome(EquipmentOperationOutcome outcome) {
        switch (outcome) {
        case EquipmentOperationOutcome::Applied:
            return EquipmentRequestOutcome::Applied;
        case EquipmentOperationOutcome::Unchanged:
            return EquipmentRequestOutcome::Unchanged;
        case EquipmentOperationOutcome::Rejected:
            return EquipmentRequestOutcome::Rejected;
        default:
            return EquipmentRequestOutcome::Failed;
        }
    }
    void bindSubject() {
        ++_revision;
        _items.clear();
        _subject = selectedSubject();
        // The party's carried items are held by the actual player.
        _owner = _game.party().actualPlayer();
        if (auto subject = _subject.resolve()) {
            bindWorn(*subject);
        } else {
            _equipment.clear();
        }
        auto owner = _owner.resolve();
        _carried = owner ? HeldItems(*owner) : HeldItems();
    }
    void bindWorn(const Creature &subject) {
        _equipment.clear();
        for (const auto &[slot, item] : subject.equipment()) {
            _equipment.emplace(slot, RuntimeObjectRef<Item>(item));
        }
    }
    Condition condition() const {
        Condition result;
        if (auto subject = _subject.resolve()) {
            result.hitPoints = subject->currentHitPoints();
            result.maxHitPoints = subject->maxHitPoints();
            result.defense = subject->getDefense();
            result.poisoned = subject->isPoisoned();
        }
        for (size_t i = 0; i < result.membersHurt.size(); ++i) {
            const auto member = _game.party().getMember(static_cast<int>(i));
            result.membersHurt[i] = member && isHurt(*member);
        }
        return result;
    }
    // Whether the shown character, or what it wears, changed since it was bound.
    bool wornChanged() const {
        auto subject = _subject.resolve();
        if (subject != selectedSubject()) {
            return true;
        }
        if (!subject) {
            return false;
        }
        const auto &equipment = subject->equipment();
        if (equipment.size() != _equipment.size()) {
            return true;
        }
        for (const auto &[slot, item] : equipment) {
            auto bound = _equipment.find(slot);
            if (bound == _equipment.end() || bound->second.resolve() != item) {
                return true;
            }
        }
        return false;
    }
    // Whether the party's carried items, or their stacks, changed since they were bound.
    bool carriedChanged() const {
        auto owner = _owner.resolve();
        if (owner != _game.party().actualPlayer()) {
            return true;
        }
        return owner ? !_carried.matches(*owner) : !_carried.empty();
    }
    MenuSubjectView subjectView() const {
        MenuSubjectView view;
        view.credits = std::to_string(_game.party().gold());
        auto subject = _subject.resolve();
        if (!subject) {
            return view;
        }
        view.present = true;
        view.portrait = subject->portraitResRefForGoodEvil();
        view.rosterBrowse = _browseRoster;
        if (!_game.isTSL()) {
            view.portraitButtons = _browseRoster ? rosterButtons(_game.party(), _rosterBrowse)
                                                 : memberButtons(_game.party());
        }
        view.currentHitPoints = subject->currentHitPoints();
        view.maxHitPoints = subject->maxHitPoints();
        view.defense = std::to_string(subject->getDefense());
        return view;
    }
    MenuItemView describe(const std::shared_ptr<Item> &item, bool equipped) {
        MenuItemView view;
        view.handle = _nextHandle++;
        view.identity = item->runtimeIncarnation();
        _items.emplace(view.handle, RuntimeObjectRef<Item>(item));
        view.name = listedItemName(*item, _game);
        view.description = buildItemDescription(*item, _game, _services);
        // TSL resolves a description's tokens and hides its <StartAction>
        // and <StartCheck> sections.
        if (_game.isTSL()) {
            view.description = _game.substituteLogTokens(std::move(view.description));
        }
        view.icon = item->icon();
        view.stackSize = item->stackSize();
        view.equipped = equipped;
        view.newlyAcquired = item->isNewlyAcquired();
        return view;
    }
};
} // namespace

std::shared_ptr<IInventoryMenuBacking> newInventoryMenuBacking(Game &game, ServicesView &services) {
    return std::make_shared<ItemMenuBacking>(game, services);
}
std::shared_ptr<IEquipmentMenuBacking> newEquipmentMenuBacking(Game &game, ServicesView &services) {
    return std::make_shared<ItemMenuBacking>(game, services);
}
} // namespace reone::game
