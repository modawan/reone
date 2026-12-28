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
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "reone/game/rosterbrowse.h"

namespace reone::graphics {
class Texture;
}
namespace reone::game {

class Creature;

enum class InventoryFilter {
    All,
    New,
    Quest,
    Equippable,
    Utility,
    Useable,
    Datapad,
    Weapon,
    Armor,
    Misc
};

/** What activating an inventory entry does. */
enum class InventoryActivation {
    None,
    Use,
    Message
};

/** Why the equipment screen will not equip a listed item. */
struct ItemRefusal {
    /** The message that says why, or 0 when the item is not refused. */
    int strRef {0};
    /** The item's row is framed as one the character cannot use. */
    bool framed {false};

    bool refused() const { return strRef != 0; }
};

/** Values copied from the selected backing. Handles have meaning only there. */
struct MenuItemView {
    uint64_t handle {0};
    /** The item, the same number each time it is read, where its handle is new; 0 for none. */
    uint64_t identity {0};
    std::string name;
    std::string description;
    std::shared_ptr<graphics::Texture> icon;
    int stackSize {1};
    bool equipped {false};
    /** The party took the item in and the player has not looked at it yet. */
    bool newlyAcquired {false};
    /** On the equipment screen, whether and why the item is refused. */
    ItemRefusal refusal;
    /** In the inventory: use the item, show messageStrRef, or nothing. */
    InventoryActivation activation {InventoryActivation::None};
    /** The message activating the entry shows, when it shows one. */
    int messageStrRef {0};
};

struct MenuSubjectView {
    bool present {false};
    /** The subject's portrait, by name; empty for none. */
    std::string portrait;
    /**
     * The roster is browsed here (Party::isRosterBrowsed, and on TSL's
     * equipment screen Party::isRosterPaged): KotOR's portrait buttons on the
     * equipment and inventory screens show the roster companions, the
     * equipment screen's party key and TSL's roster buttons show the next
     * companion, and the inventory's party key still passes control on.
     */
    bool rosterBrowse {false};
    /**
     * KotOR's portrait buttons and arrows: the browsed roster's while the
     * screen browses it, otherwise the members after the leader.
     */
    MenuPortraitButtons portraitButtons;
    /** The subject's vitality now. */
    int currentHitPoints {0};
    /** The subject's vitality at most. */
    int maxHitPoints {0};
    std::string defense;
    std::string credits;
};

struct InventoryView {
    MenuSubjectView subject;
    std::vector<MenuItemView> items;
    /** In direct combat, the leader used an item too recently to use another. */
    bool itemUseHeldBack {false};
};

struct EquipmentView {
    uint64_t revision {0};
    MenuSubjectView subject;
    /** The shown character is a droid, whose slots have their own names. */
    bool droid {false};
    bool slotAvailable {false};
    /** Why the slot cannot be opened, or 0. */
    int slotRefusalStrRef {0};
    /** What the slot holds, then the party's items that go in it, whether or not it opens. */
    std::vector<MenuItemView> items;
    std::unordered_map<int, std::shared_ptr<graphics::Texture>> equipment;
    /** The off-hand slots that show the main hand's weapon, which takes both hands. */
    std::set<int> sharedSlots;
    /** The slots locked by the character's appearance, in TSL. */
    std::unordered_set<int> lockedSlots;
    std::string mainDamage;
    std::string offDamage;
    std::string mainAttack;
    std::string offAttack;
    /** Item and effect modifiers raise the damage range. */
    bool mainDamageRaised {false};
    bool offDamageRaised {false};
    /** The attack exceeds the base attack bonus. */
    bool mainAttackRaised {false};
    bool offAttackRaised {false};
    /** TSL's other weapon set. */
    std::string mainDamage2;
    std::string offDamage2;
    std::string mainAttack2;
    std::string offAttack2;
};

enum class EquipmentRequestOutcome {
    Applied,
    Unchanged,
    Rejected,
    Failed,
    /** Made on a list since closed, or on a character or items since changed; nothing changed. */
    Stale
};
struct EquipmentRequestResult {
    uint64_t revision;
    EquipmentRequestOutcome outcome;
};

/** What the inventory and equipment screens' backings share. */
class IItemMenuBacking {
public:
    virtual ~IItemMenuBacking() = default;
    /** The interface string of strRef, its tokens resolved. */
    virtual std::string interfaceText(int strRef) const = 0;
    /**
     * Control passes \p count living members on, or back for a negative
     * count, as the in-game menus change character. False when it stays.
     */
    virtual bool changeCharacter(int count) = 0;
    /**
     * Control goes to the member at party place \p place (1 or 2), which a
     * portrait button shows, when it can take it. False when it stays.
     */
    virtual bool changeToMember(int place) = 0;
    /**
     * Whether the shown character, what it wears or the party's items changed
     * since the screen last read them: objects run their actions, a weapon
     * swap among them, under the open menu too.
     */
    virtual bool viewChanged() const = 0;
    /**
     * A listed item that was selected is left; in TSL a new one stops being
     * new at once.
     * @return whether the item stopped being new
     */
    virtual bool leaveItem(uint64_t handle) = 0;
    /**
     * While KotOR's roster is browsed, the screen shows the companion of
     * portrait button \p count (1 or 2), passing no control on.
     */
    virtual void showPortraitCharacter(int count) = 0;
    /** While KotOR's roster is browsed, the arrows page the portrait buttons left or right. */
    virtual void pagePortraits(bool right) = 0;
};

class IInventoryMenuBacking : public virtual IItemMenuBacking {
public:
    /**
     * The inventory opens: in KotOR's roster-browsing modules it browses the
     * roster from the leader, as the equipment screen does.
     */
    virtual void openInventory() = 0;
    virtual InventoryView readInventory(InventoryFilter filter) = 0;
    /**
     * Whether the shown character's vitality, defense or poisoning, or which
     * of the first three party members are hurt, changed since the inventory
     * was last read: what an item does takes effect under the open menu,
     * after its use.
     */
    virtual bool conditionChanged() const = 0;
    /**
     * The leader uses a listed item at once. Returns the message shown instead
     * when the use is refused, as things are now rather than as they were when
     * the item was listed.
     */
    virtual std::optional<int> useItem(uint64_t handle) = 0;
    /**
     * A listed item is selected: a new one is noted as seen, and
     * stops being new when the inventory closes.
     */
    virtual void enterItem(uint64_t handle) = 0;
    /** The inventory closes: the new items seen in it stop being new. */
    virtual void closeInventory() = 0;
    /** The filter the inventory shows, kept from one session to the next. */
    virtual InventoryFilter filter() const = 0;
    virtual void setFilter(InventoryFilter filter) = 0;
    /** Whether, in direct combat, the subject's last item use holds back the next. */
    virtual bool itemUseHeldBack() const = 0;
};

class IEquipmentMenuBacking : public virtual IItemMenuBacking {
public:
    /**
     * The equipment screen opens: it shows the leader, or in TSL's
     * roster-browsing module the player.
     */
    virtual void beginEquipment() = 0;
    /** The equipment screen closes. */
    virtual void endEquipment() = 0;
    /** While browsing the roster, show the next character in it: in KotOR the next companion that can be shown, or the leader. */
    virtual void nextCharacter() = 0;
    /** While browsing the roster, show the previous character in it. */
    virtual void previousCharacter() = 0;
    /** While the roster is browsed, the character shown, if it still exists. */
    virtual std::shared_ptr<Creature> browsedCharacter() const = 0;
    /**
     * While the roster is browsed, the roster index of the companion shown;
     * -1 for the player character or when the roster is not browsed.
     */
    virtual int browsedRosterIndex() const = 0;
    /**
     * What the screen shows with no slot open: the character, the equipped
     * items' icons and the hands' damage and attack, with no item list.
     */
    virtual EquipmentView readEquipmentOverview() = 0;
    /** The shown character with a slot's list opened; a negative slot lists nothing. */
    virtual EquipmentView readEquipment(int slot) = 0;
    /**
     * The shown character's equipped items and values as they are now,
     * leaving an open list and its rows as they are.
     */
    virtual EquipmentView readEquipmentStats() = 0;
    /**
     * The shown character's equipped items and values as they would be with
     * the row's item in the open slot, or with handle zero the slot cleared.
     * Nothing is put on or taken off.
     */
    virtual EquipmentView previewEquipment(uint64_t handle) = 0;
    /**
     * Asks for the row's item to be put in the slot; handle zero clears the
     * slot. Delivery does not imply completion: the result is read separately.
     * The slot's list is read again before another request. An off hand that
     * does not pair with its main hand's new weapon is put away. With both
     * hands empty an off hand's list fills the main hand.
     */
    virtual void equip(uint64_t revision, uint64_t handle, int slot) = 0;
    /** The result of the last equip request, if one was made. */
    virtual std::optional<EquipmentRequestResult> equipmentResult() const = 0;
    /**
     * Asks for the controlled character's weapon sets to be swapped; nothing
     * is swapped while the roster is browsed. The slots show the swap once it
     * is made.
     */
    virtual void switchWeapons() = 0;
    /** Whether the controlled character swapped its weapon sets too recently to swap again. */
    virtual bool weaponSwapCoolingDown() const = 0;
};

} // namespace reone::game
