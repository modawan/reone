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

#include "reone/gui/control.h"
#include "reone/input/event.h"
#include "reone/script/types.h"

#include "actionslot.h"

namespace reone {

namespace gui {
class Button;
class Label;
} // namespace gui

namespace game {

struct ServicesView;
struct Spell;
class Creature;
class Game;
class Item;

class ActionBar {
public:
    ActionBar(Game &game, ServicesView &services) :
        _game(game), _services(services) {}

    void addDescription(std::shared_ptr<gui::Label> desc,
                        std::shared_ptr<gui::Label> background);
    /**
     * TSL: the box the bar's form, implant-mode and behaviour selections
     * announce themselves in, and that prompts for the party member to use a
     * healing item on. A click on the prompt ends the choice.
     */
    void addNotice(std::shared_ptr<gui::Button> notice);

    void addSlot(std::shared_ptr<gui::Button> button,
                 std::shared_ptr<gui::Button> action,
                 std::shared_ptr<gui::Button> up,
                 std::shared_ptr<gui::Button> down);

    void update(float dt);

    size_t slotCount() const { return _slots.size(); }
    /** Slot \p index has an entry to take. */
    bool offersEntry(size_t index) const { return index < _slots.size() && !_slots[index].slot.actions.empty(); }
    /**
     * The slot chosen with a controller, which shows as one pointed at does.
     * It is dropped once it has no entries or another creature leads.
     */
    std::optional<size_t> chosenSlot() const { return _chosenSlot; }
    void setChosenSlot(std::optional<size_t> index) { _chosenSlot = index; }
    /** What slot \p index offers. */
    const ActionSlot &slotActions(size_t index) const { return _slots[index].slot; }
    /** Sets slot \p index to its entry at \p entry, silently. */
    void selectEntry(size_t index, size_t entry);
    /** What the description says while no slot is described: an entry chosen elsewhere; none for nothing. */
    void setGivenDescription(std::optional<std::string> description) { _givenDescription = std::move(description); }
    /**
     * Has the description's background be a box that shows without a text too.
     * It keeps the layout's distance above and beside the text, and reaches
     * down to the box \p below.
     */
    void setDescriptionBox(std::shared_ptr<gui::Control> below) { _boxBelowDescription = std::move(below); }
    /** The party member pointed at while the bar waits for one. */
    std::optional<int> pointedPartyMember() const { return _pointedMember; }

    /** The slot whose frame, around its icon and arrows, lies under the screen point; none elsewhere. */
    std::optional<size_t> slotAt(int x, int y) const;
    /**
     * The slot the pointer is on through its frame, which hilights the frame
     * and shows the description as the icon does; none once it leaves.
     */
    void setPointedSlot(std::optional<size_t> index) {
        _pointedSlot = index;
        _pointerLost = false;
    }
    /**
     * The pointer is on nothing, a box having taken it or the mouse turning
     * the camera. Until it moves here again the slots keep the entries they
     * were set to, unless the leader's current one changes.
     */
    void losePointer() {
        _pointedSlot.reset();
        _pointerLost = true;
    }
    /**
     * The wheel turned with the pointer on a slot's frame around its icon and
     * arrows, which the GUI leaves: it scrolls the slot as over its arrows.
     * Whether the pointer was on one.
     */
    bool handleFrameWheel(const input::MouseWheelEvent &event);
    /** \p tag names the action button or a scroll arrow of one of the bar's slots, which sound for themselves. */
    bool ownsActionControl(const std::string &tag) const;
    void render();
    /** Take the rejection message off the bar's description. */
    void clearRejection() { _feedback.clearRejection(); }
    /** What clears all the leader's actions, which an entry clicked with the alternate actions key held does first. */
    void setOnClearAll(std::function<void()> clearAll) { _clearAll = std::move(clearAll); }
    /**
     * Take the entry slot \p index shows, as a click on its icon does, or in
     * place of all the leader was to do (Game::replaceOrders).
     *
     * @return whether the entry was taken, rather than missing or refused
     */
    bool useSlot(size_t index, bool replacesOrders = false);
    /**
     * The wheel or an arrow on slot \p index: steps it to an earlier entry
     * for each of a positive \p steps, otherwise to a later one, then
     * autopauses if the options ask and brings the action menu's tutorial,
     * whether or not it stepped. No steps do nothing.
     */
    void scrollSlot(size_t index, int steps);
    /**
     * Step slot \p index to its next entry, as its down arrow does but for
     * the autopause, the tutorial and the end of the choice of a party
     * member to use an item on.
     */
    void stepSlot(size_t index);

    /** The leader is dead or temporarily dead, which greys every action menu. */
    bool isLeaderDown() const { return _leaderDown; }
    /** TSL: the bar waits for the party member to use a healing item on. */
    bool isChoosingPartyItemTarget() const { return _partyItemTarget.has_value(); }
    /** Sets each slot to the entry that of \p other is set to. */
    void continueFrom(const ActionBar &other);
    /**
     * Use the item the bar waits to place on the party member at
     * \p memberIndex, if that member can use it and needs it, and stop
     * waiting. The member takes an antidote or a stim itself, and the leader
     * uses any other kit on it.
     */
    void usePartyItemOn(int memberIndex);
    /**
     * The pointer comes onto the party member at \p memberIndex, or leaves it,
     * while the bar waits for one. The next member may be come onto before the
     * last is left.
     */
    void pointAtPartyItemTarget(std::optional<int> memberIndex, bool pointed);
    /**
     * Point at the party member before or after the one pointed at, wrapping,
     * while the bar waits for one; at the first or last when at none.
     */
    void stepPartyItemTarget(bool previous);
    /** Use the item on the party member pointed at, or point at the first when at none. */
    void usePointedPartyItemTarget();
    /** Stop waiting for the party member to use a healing item on. */
    void cancelPartyItemTarget();

private:
    friend class ActionBarTestAccess;

    /** A slot's position on the bar: the powers, the healing items, the items used on oneself, the mines. */
    static constexpr size_t kHealingSlot = 1;
    static constexpr size_t kSelfItemSlot = 2;
    static constexpr size_t kMinesSlot = 3;

    struct Slot {
        ActionSlot slot;
        std::shared_ptr<gui::Button> button;
        std::shared_ptr<gui::Button> action;
        std::shared_ptr<gui::Button> up;
        std::shared_ptr<gui::Button> down;
        /** The arrows' borders and hilights as loaded, whose fills show while the slot offers more than one entry. */
        gui::Control::Border upBorder;
        gui::Control::Border upHilight;
        gui::Control::Border downBorder;
        gui::Control::Border downHilight;
        /** The entry the slot is set to; while the slot no longer offers it, the slot shows its first entry. */
        std::optional<ContextAction> selection;
        /** The leader's current form, implant mode or behaviour among the entries, as last seen. */
        std::optional<ContextAction> current;
        ActionIconBlink blink;
    };

    /** An item the leader can draw on, and whether the leader wears it. */
    struct CarriedItem {
        std::shared_ptr<Item> item;
        bool worn {false};
    };

    /** A healing item the bar waits to use on the party member the player picks. */
    struct PartyItemTarget {
        std::shared_ptr<Item> item;
        std::shared_ptr<Spell> spell;
        /** The party as it stood when the wait began; any of them leaving ends it. */
        std::vector<uint32_t> members;
        /** The item is used in place of all its user was to do. */
        bool replacesOrders {false};
    };

    Game &_game;
    ServicesView &_services;

    std::shared_ptr<gui::Label> _desc;
    std::shared_ptr<gui::Label> _descBg;
    /** Where the layout places the description, whose bottom the description and its background keep. */
    gui::Control::Extent _descExtent;
    gui::Control::Extent _descBgExtent;
    std::shared_ptr<gui::Button> _notice;

    std::vector<Slot> _slots;
    ActionMenuFeedback _feedback;
    /** The leader the slots were last filled for. */
    uint32_t _leaderId {script::kObjectInvalid};
    /** The leader is down, which greys every slot and the target menu. */
    bool _leaderDown {false};
    /** The items the leader can draw on, gathered anew each frame: what it wears on its arms and belt, then the party's inventory. */
    std::vector<CarriedItem> _carried;
    std::optional<PartyItemTarget> _partyItemTarget;
    /** The party member pointed at while the bar waits for one. */
    std::optional<int> _pointedMember;
    std::function<void()> _clearAll;
    /** The wheel's turns over a slot's frame, gathered into whole steps. */
    input::WheelSteps _frameWheelSteps;
    /** The slot whose frame the wheel's turns were gathered over. */
    std::optional<size_t> _frameWheelSlot;
    /** The slot the pointer is on through its frame (setPointedSlot). */
    std::optional<size_t> _pointedSlot;
    /** The pointer was taken from the bar and has not moved here since (losePointer). */
    bool _pointerLost {false};
    std::optional<size_t> _chosenSlot;
    std::optional<std::string> _givenDescription;
    /** See setDescriptionBox; none while the background is as large as the description. */
    std::shared_ptr<gui::Control> _boxBelowDescription;

    /**
     * Gives the description and its background the description's width and
     * the height its lines want, ending at the description's layout bottom.
     */
    void fitDescription();
    /** Takes the entry the slot shows; see useSlot. */
    bool takeEntry(size_t slotIndex, bool replacesOrders);
    /** The entry of \p slot that is the leader's current form, implant mode or behaviour, if it offers one. */
    static std::optional<size_t> currentEntry(const ActionSlot &slot, const Creature &leader);
    /** Move \p guiSlot to its previous entry if \p previous, otherwise to its next, wrapping, when it has two or more. */
    void stepEntry(Slot &guiSlot, bool previous);
    /**
     * TSL: a healing item from its slot goes to a party member the player
     * picks. A leader alone in the party uses it at once, if able to and in
     * need of it; so does a leader of any race a squad recovery kit, while
     * one it treats is hurt.
     */
    void selectPartyItemTarget(const std::shared_ptr<Creature> &leader, const std::shared_ptr<Item> &item,
                               const std::shared_ptr<Spell> &spell, bool replacesOrders);
    /** The prompt of the choice of a party member, naming the one pointed at. */
    std::string partyItemTargetPrompt() const;
    /** Show the prompt, or else a selection's announcement, in the notice box. */
    void updateNotice();
};

} // namespace game
} // namespace reone
