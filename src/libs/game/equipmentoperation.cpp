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

#include "reone/game/equipmentoperation.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <vector>

#include "reone/game/action/equipitem.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/party.h"

namespace reone::game {

static bool isLiveObject(Game &game, const Object &object) {
    return object.isRuntimeLive() && game.getObjectById(object.id()).get() == &object;
}

// A party member, or a companion on the party's roster.
static bool isPartyOrRosterCreature(Game &game, const Object &object) {
    if (game.party().isMember(object)) {
        return true;
    }
    auto *creature = dyn_cast<Creature>(&object);
    auto identity = creature ? game.party().rosterIdentity(*creature) : std::nullopt;
    return identity && identity->kind == RosterKind::Npc;
}

static std::shared_ptr<Object> inventoryOwnerOf(Game &game, Creature &subject) {
    return game.party().sharedInventoryReceiver(game.getObjectById(subject.id()));
}

static constexpr int kSlotOccupiedStrRef = 1478;
static constexpr int kArmorChangeInCombatStrRef = 1506;
static constexpr int kArmorRemovalInCombatStrRef = 1507;

bool isArmorChangeRefused(const Creature &subject) {
    return subject.isInCombat() && subject.combatActivationType() == CombatActivation::Direct;
}

void reportArmorChangeRefused(Game &game, const Creature &subject, bool removal) {
    if (game.party().getLeader().get() != &subject) {
        return;
    }
    game.addFeedbackMessage(removal ? kArmorRemovalInCombatStrRef : kArmorChangeInCombatStrRef);
}

bool canRunEquipmentCommand(Game &game, const Creature &subject) {
    return !subject.isDead() && (!game.party().isMember(subject) || subject.currentHitPoints() > 0);
}

// What is put in a primary hand lights as Creature::lightItemPutInHand rules,
// and the hand, filled or emptied, is drawn. An instant change shows neither
// the lighting nor the draw.
static void presentHandChange(Creature &subject, int slot, bool instant, bool drawn = true) {
    if (slot != InventorySlots::rightWeapon && slot != InventorySlots::leftWeapon) {
        return;
    }
    subject.lightItemPutInHand(slot, !instant);
    if (!instant && drawn) {
        subject.playWeaponDraw();
    }
}

// One ordered transaction serves queued commands, round dispatch and screens.
// Occupants leave for the inventory before the candidate is taken, main hand
// before its pair.
static EquipmentOperationOutcome equipFrom(
    Game &game, Creature &subject, Object &repository, Object &inventory,
    const std::shared_ptr<Item> &item, int requestedSlot, bool instant) {
    // Refusals and replacements are reported to the controlled creature only.
    const bool controlled = game.party().getLeader().get() == &subject;
    // The player character must reach the item's level before anything else.
    if (!reachesItemLevel(subject, *item)) {
        if (controlled) {
            game.addFeedbackMessage(*equipmentRefusalFeedback(EquipmentCandidateReason::MinimumLevel));
        }
        return EquipmentOperationOutcome::Rejected;
    }
    auto decision = evaluateEquipmentCandidate(subject, requestedSlot, item.get());
    if (!decision.valid) {
        if (auto strref = equipmentRefusalFeedback(decision.reason); strref && controlled) {
            game.addFeedbackMessage(*strref);
        }
        // A held slot outside the hands is reported even when it cannot take the item.
        if (decision.slotOccupied && controlled) {
            game.addFeedbackMessage(kSlotOccupiedStrRef);
        }
        return EquipmentOperationOutcome::Rejected;
    }
    auto occupant = subject.getEquippedItem(decision.actualSlot);
    if (occupant == item) {
        return EquipmentOperationOutcome::Unchanged;
    }
    if (item->isEquipped() ||
        std::find(repository.items().begin(), repository.items().end(), item) == repository.items().end())
        return EquipmentOperationOutcome::Rejected;
    std::shared_ptr<Item> paired;
    switch (decision.action) {
    case EquipmentCandidateAction::Equip:
        break;
    case EquipmentCandidateAction::Replace:
        if (controlled && decision.slotOccupied) {
            game.addFeedbackMessage(kSlotOccupiedStrRef);
        }
        // An occupant the candidate would stack with is not exchanged for it.
        if (occupant->isStackCompatibleWith(*item)) {
            return EquipmentOperationOutcome::Rejected;
        }
        break;
    case EquipmentCandidateAction::ClearPairAndEquip:
        paired = subject.getEquippedItem(decision.pairedSlot);
        break;
    default:
        return EquipmentOperationOutcome::Rejected;
    }
    if ((occupant && !isLiveObject(game, *occupant)) || (paired && !isLiveObject(game, *paired))) {
        return EquipmentOperationOutcome::Rejected;
    }
    if (occupant && !subject.moveEquippedItemTo(occupant, inventory, ItemStacking::Join, instant)) {
        return EquipmentOperationOutcome::Failed;
    }
    if (occupant && decision.actualSlot == InventorySlots::body) {
        subject.updateArmourAppearance(nullptr);
    }
    if (paired && !subject.moveEquippedItemTo(paired, inventory, ItemStacking::Join, instant)) {
        return EquipmentOperationOutcome::Failed;
    }
    auto candidate = takeEquipmentCandidate(game, repository, item);
    if (!candidate) {
        return EquipmentOperationOutcome::Failed;
    }
    if (!subject.equip(decision.actualSlot, candidate)) {
        repository.addItem(candidate);
        return EquipmentOperationOutcome::Failed;
    }
    presentHandChange(subject, decision.actualSlot, instant);
    // Only an equip into an empty slot passes its instant flag on; a
    // replacement readies the wearer for combat whatever its flag.
    game.finishEquip(subject, decision.actualSlot, candidate,
                     instant && decision.action == EquipmentCandidateAction::Equip);
    return EquipmentOperationOutcome::Applied;
}

// Removing a main-hand item promotes a weapon held in the paired off-hand slot.
// A hand left with another weapon, or with none, is drawn anew unless the
// unequip is instant or not to be drawn. The item joins its stacks in the
// repository, or not, as Object::addItem does.
static std::shared_ptr<Item> unequipInto(
    Game &game, Creature &subject, const std::shared_ptr<Item> &item, Object &repository, ItemStacking stacking,
    bool instant, bool drawn = true) {
    if (!item->isEquipped() || item->owner() != subject.id()) {
        return nullptr;
    }
    int slot = -1;
    for (const auto &[equippedSlot, equipped] : subject.equipment())
        if (equipped == item) {
            slot = equippedSlot;
        }
    int promotedFrom = -1;
    if (slot == InventorySlots::rightWeapon) {
        promotedFrom = InventorySlots::leftWeapon;
    } else if (slot == InventorySlots::rightWeapon2 && game.isTSL()) {
        promotedFrom = InventorySlots::leftWeapon2;
    }
    auto promoted = promotedFrom >= 0 ? subject.getEquippedItem(promotedFrom) : nullptr;
    if (promoted && promoted->weaponType() == WeaponType::None) {
        promoted = nullptr;
    }

    auto lying = subject.moveEquippedItemTo(item, repository, stacking, instant);
    if (!lying) {
        return nullptr;
    }
    if (slot == InventorySlots::body) {
        subject.updateArmourAppearance(nullptr);
    }
    // The promoted weapon counts as newly equipped in the main hand.
    if (auto moved = promoted ? subject.takeEquippedItem(promoted, true, instant) : nullptr) {
        subject.putInSlot(slot, moved);
        game.finishEquip(subject, slot, moved, false);
    }
    presentHandChange(subject, slot, instant, drawn);
    return lying;
}

EquipmentOperationOutcome runEquip(
    Game &game,
    Creature &subject,
    const std::shared_ptr<Item> &item,
    int requestedSlot,
    bool instant) {
    if (!isLiveObject(game, subject) || !item || !isLiveObject(game, *item)) {
        return EquipmentOperationOutcome::Rejected;
    }
    auto inventoryOwner = inventoryOwnerOf(game, subject);
    if (!inventoryOwner) {
        return EquipmentOperationOutcome::Rejected;
    }
    // The candidate comes from the subject's own inventory, the shared inventory
    // it draws from, or a container the subject owns. A party or roster
    // character also takes what another one carries.
    std::shared_ptr<Object> repository;
    const uint32_t ownerId = item->owner();
    auto holder = game.getObjectById(ownerId);
    if (ownerId == subject.id() || ownerId == inventoryOwner->id()) {
        repository = holder;
    } else if (auto container = std::dynamic_pointer_cast<Item>(holder);
               container && container->owner() == subject.id()) {
        repository = container;
    } else if (holder && isPartyOrRosterCreature(game, subject) && isPartyOrRosterCreature(game, *holder)) {
        repository = holder;
    }
    if (!repository) {
        return EquipmentOperationOutcome::Rejected;
    }
    return equipFrom(game, subject, *repository, *inventoryOwner, item, requestedSlot, instant);
}

std::shared_ptr<Item> runUnequip(
    Game &game,
    Creature &subject,
    const std::shared_ptr<Item> &item,
    const std::shared_ptr<Item> &container,
    ItemStacking stacking,
    bool instant,
    bool drawn) {
    if (!isLiveObject(game, subject) || !item) {
        return nullptr;
    }
    std::shared_ptr<Object> repository;
    if (container) {
        if (!isLiveObject(game, *container) || container->owner() != subject.id() || container == item) {
            return nullptr;
        }
        repository = container;
    } else {
        repository = inventoryOwnerOf(game, subject);
    }
    if (!repository) {
        return nullptr;
    }
    // A party member's item taken off but not at once sounds as it goes.
    auto lying = unequipInto(game, subject, item, *repository, stacking, instant, drawn);
    if (lying && !instant && game.party().isMember(subject)) {
        item->playDropSound();
    }
    return lying;
}

// The weapons of the inventory, then the one in a hand, which so comes last
// among equals.
static std::vector<std::shared_ptr<Item>> weaponCandidates(const Object &inventory, const std::shared_ptr<Item> &held) {
    std::vector<std::shared_ptr<Item>> result;
    for (const auto &item : inventory.items())
        if (item->weaponType() != WeaponType::None) {
            result.push_back(item);
        }
    if (held && held->weaponType() != WeaponType::None) {
        result.push_back(held);
    }
    return result;
}

// A candidate is admitted and measured against the given equipment, standing
// for the hands as they are while the choice is made. The chosen weapon is
// equipped through the ordinary queued equip, which clears the hands it needs,
// so one refused by then leaves them as they were.
static std::optional<EquipmentCandidateDecision> admitWeaponCandidate(
    Creature &subject, const std::map<int, std::shared_ptr<Item>> &equipment,
    int slot, const std::shared_ptr<Item> &candidate) {
    if (!reachesItemLevel(subject, *candidate)) {
        return std::nullopt;
    }
    EquipmentCandidateDecision decision;
    subject.evaluateWithEquipment(equipment, [&]() {
        decision = evaluateEquipmentCandidate(subject, slot, candidate.get());
    });
    if (!decision.valid) {
        return std::nullopt;
    }
    return decision;
}

// The most damage the creature deals to the target, if any, with a candidate in
// the slot, the candidate's own damage bonuses included. Those of other than
// physical types count as the target takes them, against a creature that is not
// plot.
static int damageWithWeapon(
    Creature &subject, std::map<int, std::shared_ptr<Item>> equipment,
    int slot, const std::shared_ptr<Item> &candidate, const std::shared_ptr<Object> &versus, bool offHand) {
    equipment[slot] = candidate;
    int result = 0;
    subject.evaluateWithEquipment(std::move(equipment), [&]() {
        const auto target = versus ? std::make_optional(std::ref(*versus)) : std::nullopt;
        const bool elementalApart = versus && isa<Creature>(versus) && !versus->plotFlag();
        result = subject.getMaximumWeaponDamage(target, offHand) +
                 subject.getMaximumHandDamageBonus(candidate, offHand, target, elementalApart);
        if (elementalApart) {
            result += subject.getMaximumElementalDamageBonus(*versus, offHand);
        }
    });
    return result;
}

static void chooseMeleeWeapon(
    Game &game, Creature &subject, const std::shared_ptr<Object> &versus, bool offHand, bool retry) {
    auto inventory = inventoryOwnerOf(game, subject);
    if (!inventory) {
        return;
    }
    // The main-hand choice of a creature fighting with creature weapons is for
    // its left creature weapon.
    int slot = InventorySlots::leftWeapon;
    if (!offHand) {
        const bool handsEmpty = !subject.getEquippedItem(InventorySlots::rightWeapon) &&
                                !subject.getEquippedItem(InventorySlots::leftWeapon);
        slot = handsEmpty && subject.getEquippedItem(InventorySlots::cWeaponL)
                   ? InventorySlots::cWeaponL
                   : InventorySlots::rightWeapon;
    }
    auto held = subject.getEquippedItem(slot);
    auto equipment = subject.equipment();
    // A ranged weapon makes way for the choice, and stays in hand when there is
    // none.
    if (held && held->isRanged()) {
        equipment.erase(slot);
        held.reset();
    }
    // Beside a double-bladed weapon the off-hand choice is made for the main hand.
    if (offHand && !held) {
        auto mainHand = subject.getEquippedItem(InventorySlots::rightWeapon);
        if (mainHand && mainHand->weaponWield() == WeaponWield::DoubleBladedSword) {
            held = mainHand;
            slot = InventorySlots::rightWeapon;
        }
    }
    if (held) {
        equipment.erase(slot);
    }
    // Nothing goes in an empty main hand beside a filled off hand, so a weapon
    // for the main hand is admitted as alone in the hands. What the off hand
    // holds beside a melee weapon stays with a one-handed choice, and counts
    // in its damage.
    std::shared_ptr<Item> keptOffHand;
    if (slot == InventorySlots::rightWeapon) {
        if (held) {
            keptOffHand = subject.getEquippedItem(InventorySlots::leftWeapon);
        }
        equipment.erase(InventorySlots::leftWeapon);
    }

    std::shared_ptr<Item> choice;
    int best = 0;
    for (const auto &candidate : weaponCandidates(*inventory, held)) {
        const auto decision = admitWeaponCandidate(subject, equipment, slot, candidate);
        if (!decision || candidate->isRanged()) {
            continue;
        }
        // The off hand takes only an empty-slot equip of a weapon no larger
        // than the creature and at most two sizes smaller.
        if (offHand) {
            const auto relativeSize = subject.getRelativeWeaponSize(*candidate);
            if (decision->action != EquipmentCandidateAction::Equip || !relativeSize || *relativeSize > 0) {
                continue;
            }
        }
        auto worn = equipment;
        if (keptOffHand && !isTwoHandedWeapon(*candidate)) {
            worn[InventorySlots::leftWeapon] = keptOffHand;
        }
        // An off-hand choice can go in the main hand.
        const int damage = damageWithWeapon(subject, std::move(worn), decision->actualSlot, candidate, versus,
                                            offHand && decision->actualSlot == InventorySlots::leftWeapon);
        if (damage >= best) {
            best = damage;
            choice = candidate;
        }
    }
    if (choice) {
        if (choice != held) {
            subject.addAction(game.newAction<EquipItemAction>(choice, slot, 0));
        }
        return;
    }
    // When nothing held is worth using against the target, the choice is made
    // once more without one.
    if (held && versus && !retry) {
        chooseMeleeWeapon(game, subject, nullptr, offHand, true);
    }
}

void equipMostDamagingMeleeWeapon(
    Game &game,
    Creature &subject,
    const std::shared_ptr<Object> &versus,
    bool offHand) {
    chooseMeleeWeapon(game, subject, versus, offHand, false);
}

bool equipMostDamagingRangedWeapon(
    Game &game,
    Creature &subject,
    const std::shared_ptr<Object> &versus) {
    auto inventory = inventoryOwnerOf(game, subject);
    if (!inventory) {
        return false;
    }
    auto held = subject.getEquippedItem(InventorySlots::rightWeapon);
    // Every weapon is measured alone in the hands. One in the off hand stays
    // there: moved to the main hand it would leave the other hand empty.
    auto equipment = subject.equipment();
    equipment.erase(InventorySlots::rightWeapon);
    if (held) {
        equipment.erase(InventorySlots::leftWeapon);
    }
    std::shared_ptr<Item> choice;
    int best = 0;
    // A held ranged weapon is kept, with what is in the off hand, unless
    // another deals more damage.
    if (held && held->isRanged()) {
        best = damageWithWeapon(subject, equipment, InventorySlots::rightWeapon, held, versus, false);
        choice = held;
    }
    for (const auto &candidate : weaponCandidates(*inventory, nullptr)) {
        if (!candidate->isRanged()) {
            continue;
        }
        const auto decision = admitWeaponCandidate(subject, equipment, InventorySlots::rightWeapon, candidate);
        if (!decision) {
            continue;
        }
        const int damage = damageWithWeapon(subject, equipment, decision->actualSlot, candidate, versus, false);
        if (!choice || damage > best) {
            best = damage;
            choice = candidate;
        }
    }
    if (!choice || choice == held) {
        return choice != nullptr;
    }
    subject.addAction(game.newAction<EquipItemAction>(choice, InventorySlots::rightWeapon, 0));
    return true;
}

void equipMostEffectiveArmor(Game &game, Creature &subject) {
    // An armour class bonus counts only when its upgrade is installed.
    auto worn = subject.getEquippedItem(InventorySlots::body);
    std::shared_ptr<Item> choice = worn;
    int best = worn ? worn->armorValue(true) : 0;
    // A party member's own items live in the shared inventory, which is not
    // searched.
    if (!game.party().isMember(subject)) {
        for (const auto &candidate : subject.items()) {
            // Armour, robes and clothing.
            const int type = candidate->itemType();
            if (type < Item::kArmorClass4ItemType || type > Item::kLastBodyItemType) {
                continue;
            }
            if (!evaluateEquipmentCandidate(subject, InventorySlots::body, candidate.get()).valid) {
                continue;
            }
            const int value = candidate->armorValue(true);
            if (value > best) {
                best = value;
                choice = candidate;
            }
        }
    }
    if (!choice || choice == worn) {
        return;
    }
    subject.addAction(game.newAction<EquipItemAction>(choice, InventorySlots::body, 0));
}

EquipmentOperationOutcome applyEquipmentOperation(
    Game &game,
    Creature &subject,
    Object &sourceInventory,
    const std::shared_ptr<Item> &item,
    int requestedSlot) {
    if (!isLiveObject(game, subject) || !isLiveObject(game, sourceInventory)) {
        return EquipmentOperationOutcome::Rejected;
    }

    // Accept only the slots exposed by the ordinary equipment screen.
    switch (requestedSlot) {
    case InventorySlots::implant:
    case InventorySlots::head:
    case InventorySlots::hands:
    case InventorySlots::leftArm:
    case InventorySlots::body:
    case InventorySlots::rightArm:
    case InventorySlots::leftWeapon:
    case InventorySlots::belt:
    case InventorySlots::rightWeapon:
    case InventorySlots::leftWeapon2:
    case InventorySlots::rightWeapon2:
        break;
    default:
        return EquipmentOperationOutcome::Rejected;
    }
    if (item) {
        if (!isLiveObject(game, *item) || item->isEquipped() || item->owner() != sourceInventory.id() ||
            std::find(sourceInventory.items().begin(), sourceInventory.items().end(), item) == sourceInventory.items().end())
            return EquipmentOperationOutcome::Rejected;
        if (requestedSlot == InventorySlots::body && isArmorChangeRefused(subject)) {
            reportArmorChangeRefused(game, subject, false);
            return EquipmentOperationOutcome::Rejected;
        }
        // KotOR's screen equips are instant, TSL's are not.
        return equipFrom(game, subject, sourceInventory, sourceInventory, item, requestedSlot, !game.isTSL());
    }

    auto decision = evaluateEquipmentCandidate(subject, requestedSlot, nullptr);
    auto equipped = subject.getEquippedItem(decision.actualSlot);
    if (equipped && requestedSlot == InventorySlots::body && isArmorChangeRefused(subject)) {
        reportArmorChangeRefused(game, subject, true);
        return EquipmentOperationOutcome::Rejected;
    }
    auto paired = decision.action == EquipmentCandidateAction::ClearMainHandAndOffHand
                      ? subject.getEquippedItem(decision.pairedSlot)
                      : nullptr;
    if (!equipped && !paired) {
        return EquipmentOperationOutcome::Unchanged;
    }
    if ((equipped && !isLiveObject(game, *equipped)) || (paired && !isLiveObject(game, *paired))) {
        return EquipmentOperationOutcome::Rejected;
    }
    // Clearing both hands: KotOR releases the off hand first, so it is not
    // promoted; TSL releases the main hand first, promoting the off-hand
    // weapon, which then leaves the main hand. What KotOR's screen takes off
    // joins a matching stack and goes undrawn; what TSL's takes off keeps a
    // stack of its own.
    const auto order = game.isTSL() ? std::array<std::shared_ptr<Item>, 2> {equipped, paired}
                                    : std::array<std::shared_ptr<Item>, 2> {paired, equipped};
    const auto stacking = game.isTSL() ? ItemStacking::Own : ItemStacking::Join;
    for (const auto &clear : order) {
        if (!clear) {
            continue;
        }
        if (!unequipInto(game, subject, clear, sourceInventory, stacking, !game.isTSL())) {
            return EquipmentOperationOutcome::Failed;
        }
        // TSL's screen takes the item off not at once, so it sounds; KotOR's at once.
        if (game.isTSL()) {
            clear->playDropSound();
        }
    }
    return EquipmentOperationOutcome::Applied;
}

} // namespace reone::game
