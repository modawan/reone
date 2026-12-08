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

#pragma once

#include <cstdint>
#include <memory>
#include <optional>

#include "types.h"

namespace reone {

namespace game {

class Creature;
class Game;
class Item;
class Object;

/** The bit of an inventory slot in a slot mask; none for a slot that does not exist. */
constexpr uint32_t equipmentSlotMask(int slot) {
    return slot >= 0 && slot < InventorySlots::count ? uint32_t {1} << slot : 0;
}

/** The inventory slot a slot mask names, or none unless it names exactly one slot. */
constexpr std::optional<int> equipmentSlotFromMask(uint32_t mask) {
    if (!mask || (mask & (mask - 1)) || mask > equipmentSlotMask(InventorySlots::count - 1)) {
        return std::nullopt;
    }
    int slot = 0;
    while ((mask >>= 1) != 0) {
        ++slot;
    }
    return slot;
}

/** What equipping a candidate in a slot does. */
enum class EquipmentCandidateAction {
    None,
    /** Place the candidate in the empty actual slot. */
    Equip,
    /** Return the occupant of the actual slot to the inventory, then equip. */
    Replace,
    /** Return the main hand, then the off hand of the actual pair, then equip in the main hand. */
    ClearPairAndEquip,
    /** Return the occupant of the requested slot to the inventory. */
    ClearSlot,
    /** Return the main hand and the off hand of its pair to the inventory. */
    ClearMainHandAndOffHand,
    Reject
};

/** Why a candidate is refused. */
enum class EquipmentCandidateReason {
    None,
    NotEquippableInActualSlot,
    OffHandWithoutMainHand,
    /** Item admission, in the order it is checked. */
    NonEquippable,
    Proficiency,
    Alignment,
    Class,
    Race,
    Feat,
    Gender,
    PlayerCharacter,
    Attribute,
    ExcludedForCreature,
    MinimumLevel
};

/**
 * The feedback line for an admission refusal, or none when the refusal is
 * silent.
 */
std::optional<int> equipmentRefusalFeedback(EquipmentCandidateReason reason);

/** Whether an item's own limitations let a creature equip it, whatever the slot. */
EquipmentCandidateReason evaluateEquipmentAdmission(const Creature &creature, const Item &item);

/** Base-item proficiency alone: equipable somewhere, and every required feat held. */
bool hasEquipmentProficiency(const Creature &creature, const Item &item);
/** The player character must reach the level an item asks for: its itemvalue row by cost, counted from 1. */
bool reachesItemLevel(const Creature &creature, const Item &item);

/**
 * Whether a creature may use an item: its alignment, class, race and feat
 * limits (TSL: also gender, player character, attribute and the Bao-Dur
 * exclusions), the player character's minimum level, a weapon no more than
 * one size above its user, and proficiency for anything equippable. The
 * menus check strictly; the use itself is lenient, and in TSL lets a droid-
 * or human-only item past every race limit.
 */
bool canUseItem(const Creature &creature, const Item &item, bool menuCheck);

/** Whether an item is an antidote kit, which cures poison and heals nothing. */
bool isAntidote(const Item &item);

/** Whether a creature is wounded: temporary vitality does not make up for a wound. */
bool isHurt(const Creature &creature);

/**
 * Whether a healing item or stim would do a creature any good: an antidote
 * kit needs it poisoned, any other medical or repair kit needs it wounded, and
 * neither they nor stims work on one that is dead or down. A squad recovery
 * kit, which also revives, needs someone in the party wounded or down.
 * Temporary vitality does not make up for a wound. Any other item is always
 * of use.
 */
bool needsTreatment(const Creature &creature, const Item &item);

/**
 * Whether an item can be used on a creature: one that may use it, as the menus
 * check. A squad recovery kit treats the party, so its user is checked no more
 * strictly than the use itself does, which in TSL allows any race.
 */
bool canTakeItem(const Creature &creature, const Item &item);

/** Whether an item can be used on a creature and would do it good (canTakeItem, needsTreatment). */
bool canTreatMember(const Creature &creature, const Item &item);

/** Which usable items a leader-usable test admits: the menus ask for one kind each. */
struct LeaderUsableFlags {
    static constexpr int healing = 1; /**< healing and repair kits; TSL stims too */
    static constexpr int mines = 2;   /**< mine kits */
    static constexpr int self = 4;    /**< self-targeted item spells; KotOR stims too */
    static constexpr int all = healing | mines | self;
};

/**
 * Whether the party leader can use an item from the inventory, as one of the
 * kinds in \p flags. Outside restrict mode (plot items ignore it), a mine kit
 * needs a usable trap and the Demolitions skill; stims and healing kits need a
 * usable charge and, in TSL, someone in the party of the right race; anything
 * else needs a usable self-targeted spell, worn when it is a droid utility,
 * droid shield or forearm band. Each also passes canUseItem, except TSL's
 * stims and kits.
 */
bool isLeaderUsableItem(const Creature &leader, const Item &item, int flags = LeaderUsableFlags::all);

/** Where and how a candidate enters a requested slot. */
struct EquipmentCandidateDecision {
    /** Whether the screens list the candidate for the requested slot. */
    bool visible {false};
    bool valid {false};
    int requestedSlot {-1};
    /** The slot the candidate enters, which a weapon pair may move. */
    int actualSlot {-1};
    /** The other hand of the pair, when the action clears it. */
    int pairedSlot {-1};
    EquipmentCandidateAction action {EquipmentCandidateAction::None};
    EquipmentCandidateReason reason {EquipmentCandidateReason::None};
    /**
     * The requested slot is outside the hands and already held, found once
     * the item's own limitations pass and before the slot is tested.
     */
    bool slotOccupied {false};
};

/** Why an equipment slot cannot be selected. */
enum class EquipmentSlotActivationReason {
    None,
    OffHandBlockedByLargeMainHandWeapon
};

struct EquipmentSlotActivationDecision {
    bool available {true};
    int requestedSlot {-1};
    int pairedSlot {-1};
    EquipmentSlotActivationReason reason {EquipmentSlotActivationReason::None};
};

bool isMainHandWeaponSlot(int slot);
bool isOffHandWeaponSlot(int slot);
int getPairedMainHandSlot(int offHandSlot);
int getPairedOffHandSlot(int mainHandSlot);

bool isOneHandedWeapon(const Item &item);
bool isTwoHandedWeapon(const Item &item);

/**
 * Decide where and how an item enters a requested slot. The item's own
 * limitations come first (see evaluateEquipmentAdmission). Weapon hands follow
 * the pair rules: an empty pair takes the item in its main hand; a two-handed
 * candidate, or one whose ranged kind differs from the main hand, displaces
 * the main hand (and, when both hands are held, the whole pair); a one-handed
 * main hand accepts a matching off-hand. The resulting slot must be listed in
 * the item's equipable slots. A null item requests clearing the slot.
 */
EquipmentCandidateDecision evaluateEquipmentCandidate(
    const Creature &creature,
    int requestedSlot,
    const Item *item);

/** An off hand's selection, in either weapon set, is closed while its main hand holds a large weapon. */
EquipmentSlotActivationDecision evaluateEquipmentSlotActivation(
    const Creature &creature,
    int requestedSlot);

std::shared_ptr<Item> takeEquipmentCandidate(
    Game &game,
    Object &inventory,
    const std::shared_ptr<Item> &item);

/** True only when the exact Item is owned by the active Area graph. */
bool isActiveAreaOwnedItem(
    Game &game,
    const std::shared_ptr<Item> &item);

/** End exact active-Area ownership without retiring the runtime Item. */
bool releaseAreaOwnedItem(
    Game &game,
    const std::shared_ptr<Item> &item);

/** The outcome of moving an Item to a receiver. */
struct ItemTransfer {
    /** Whether the Item moved, or was the receiver's already. */
    bool moved {false};
    /**
     * The receiver's stack that holds the Item: the Item itself, or the stack
     * it merged into; none when a creature took it as a counted item.
     */
    std::shared_ptr<Item> held;

    explicit operator bool() const { return moved; }
};

/** How an Item that leaves its holder is announced lost. */
enum class ItemLossNotice {
    /** Not at all. */
    None,
    /** The module's lost event. */
    Event,
    /** The lost event, and the leader told it lost the Item. */
    Told
};

/**
 * A held Item leaves its holder, as a stack of its own. An equipped one first
 * comes off as an unequip that is not instant does, into the wearer's
 * inventory, drawing the hand it leaves.
 *
 * @return the Item that left; none when it could not leave
 */
std::shared_ptr<Item> releaseHeldItem(
    Game &game,
    const std::shared_ptr<Item> &item);

/**
 * Move one complete runtime Item from its current nested or Area ownership
 * edge to receiver. An ownerless nonresident Item is not transferable. A
 * placeable receiving an Item it holds takes it back: the Item leaves its
 * list and is added to it again, as its newest item or joining a stack there.
 * An equipped Item is unequipped first, drawing the hand it leaves, and moves
 * as a stack of its own. An Item that leaves its holder is announced lost as
 * \p loss asks, before the receiver takes it.
 *
 * @return whether it moved, and the receiver's stack that holds it
 */
ItemTransfer transferItemTo(
    Game &game,
    const std::shared_ptr<Item> &item,
    Object &receiver,
    ItemLossNotice loss = ItemLossNotice::Told);

/**
 * Announces an Item a creature has acquired, held in \p held: in the party's
 * shared inventory the creature in control first comes to possess a new
 * Item, and a stack the Item joined is kept by its possessor; the Item then
 * passes to \p creature, with the events, unless it was announced already
 * and \p creature possesses it. A counted Item, held nowhere, is not
 * announced.
 *
 * @param feedback whether the creatures' losses and gains are told
 */
void announceAcquiredBy(
    const std::shared_ptr<Item> &item,
    const std::shared_ptr<Item> &held,
    const Object &creature,
    bool feedback);

/**
 * Announces an Item stored for a creature, held in \p held: a new Item is
 * acquired by the one possessing it as it is stored, whoever that is, and a
 * stack the Item joined is kept by its possessor; the Item then passes to
 * \p creature, unless the creature possesses it already. Unlike
 * announceAcquiredBy, an Item outside the shared inventory is acquired by its
 * possessor too. The losses and gains are told.
 *
 * @param previousPossessor the one the acquisition names as possessing the Item before, invalid for none
 */
void announceStoredFor(
    const std::shared_ptr<Item> &item,
    const std::shared_ptr<Item> &held,
    uint32_t previousPossessor,
    const Object &creature);

/**
 * A creature acquires an Item: it moves to \p receiver, the creature or the
 * inventory it draws on, announced lost by its holder, told, and announced
 * acquired by the creature. An Item the receiver holds already stays where
 * it is and passes to the creature: announced kept when the creature
 * possesses it, else lost by the creature that did and acquired by this one.
 *
 * @param feedback whether the creatures' losses and gains on the way in are told
 */
ItemTransfer giveItemToCreature(
    Game &game,
    const std::shared_ptr<Item> &item,
    Object &receiver,
    const Object &creature,
    bool feedback);

} // namespace game

} // namespace reone
