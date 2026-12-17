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

#pragma once

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/togglebutton.h"

#include "../gui.h"
#include "../party.h"

namespace reone {

namespace scene {

class ISceneGraph;

} // namespace scene

namespace game {

class Creature;

class PartySelection : public GameGUI {
public:
    PartySelection(Game &game, ServicesView &services);

    /**
     * Open the screen on the party as it stands, with the companions \p ctx
     * forces in. In KotOR the screen first hands the lead to the player
     * character, quietly, and Accept takes the keyboard.
     */
    void prepare(const PartySelectionContext &ctx);

    /**
     * The screen comes up: it hovers what is under the pointer, then TSL's
     * first member button takes the keyboard.
     */
    void hoverOnOpening(glm::ivec2 pointer) override;

    /** Called whenever the screen is left, however it is left. */
    void clearSelection() override;
    /** Escape does what Back does. */
    bool handle(const input::Event &event) override;

    /** Whether the exit script a script gave is running. */
    bool isRunningExitScript() const { return _runningExitScript; }

private:
    friend class PartySelectionTestAccess;

    struct Controls {
        std::shared_ptr<gui::Button> BTN_ACCEPT;
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DONE;
        std::shared_ptr<gui::ToggleButton> BTN_NPC0;
        std::shared_ptr<gui::ToggleButton> BTN_NPC1;
        std::shared_ptr<gui::ToggleButton> BTN_NPC10;
        std::shared_ptr<gui::ToggleButton> BTN_NPC11;
        std::shared_ptr<gui::ToggleButton> BTN_NPC2;
        std::shared_ptr<gui::ToggleButton> BTN_NPC3;
        std::shared_ptr<gui::ToggleButton> BTN_NPC4;
        std::shared_ptr<gui::ToggleButton> BTN_NPC5;
        std::shared_ptr<gui::ToggleButton> BTN_NPC6;
        std::shared_ptr<gui::ToggleButton> BTN_NPC7;
        std::shared_ptr<gui::ToggleButton> BTN_NPC8;
        std::shared_ptr<gui::ToggleButton> BTN_NPC9;
        std::shared_ptr<gui::Label> LBL_3D;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_BAR3;
        std::shared_ptr<gui::Label> LBL_BAR4;
        std::shared_ptr<gui::Label> LBL_BAR5;
        std::shared_ptr<gui::Label> LBL_AVAILABLE;
        std::shared_ptr<gui::Label> LBL_BEVEL_L;
        std::shared_ptr<gui::Label> LBL_BEVEL_M;
        std::shared_ptr<gui::Label> LBL_BEVEL_R;
        std::shared_ptr<gui::Label> LBL_CHAR0;
        std::shared_ptr<gui::Label> LBL_CHAR1;
        std::shared_ptr<gui::Label> LBL_CHAR10;
        std::shared_ptr<gui::Label> LBL_CHAR11;
        std::shared_ptr<gui::Label> LBL_CHAR2;
        std::shared_ptr<gui::Label> LBL_CHAR3;
        std::shared_ptr<gui::Label> LBL_CHAR4;
        std::shared_ptr<gui::Label> LBL_CHAR5;
        std::shared_ptr<gui::Label> LBL_CHAR6;
        std::shared_ptr<gui::Label> LBL_CHAR7;
        std::shared_ptr<gui::Label> LBL_CHAR8;
        std::shared_ptr<gui::Label> LBL_CHAR9;
        std::shared_ptr<gui::Label> LBL_COUNT;
        std::shared_ptr<gui::Label> LBL_NA0;
        std::shared_ptr<gui::Label> LBL_NA1;
        std::shared_ptr<gui::Label> LBL_NA10;
        std::shared_ptr<gui::Label> LBL_NA11;
        std::shared_ptr<gui::Label> LBL_NA2;
        std::shared_ptr<gui::Label> LBL_NA3;
        std::shared_ptr<gui::Label> LBL_NA4;
        std::shared_ptr<gui::Label> LBL_NA5;
        std::shared_ptr<gui::Label> LBL_NA6;
        std::shared_ptr<gui::Label> LBL_NA7;
        std::shared_ptr<gui::Label> LBL_NA8;
        std::shared_ptr<gui::Label> LBL_NA9;
        std::shared_ptr<gui::Label> LBL_NAMEBACK;
        std::shared_ptr<gui::Label> LBL_NPC_LEVEL;
        std::shared_ptr<gui::Label> LBL_NPC_NAME;
        std::shared_ptr<gui::Label> LBL_TITLE;
    };

    template <class T>
    using PerNpc = std::array<T, Party::kMaxNpcCount>;

    Controls _controls;
    /** Each member's button, portrait and not-available overlay, by roster place; KotOR's last three are null. */
    PerNpc<std::shared_ptr<gui::ToggleButton>> _npcButtons {};
    PerNpc<std::shared_ptr<gui::Label>> _charLabels {};
    PerNpc<std::shared_ptr<gui::Label>> _naLabels {};

    PartySelectionContext _context;
    /** The member last pressed or keyed onto, whom Accept adds or removes; -1 for none. */
    int _activeNpc {-1};
    /**
     * The clicks the mouse release being handled ends, as the engine pairs
     * them: 1 for a single click, 2 for one that ends a double click. 0 for a
     * click no release gives, as Return's.
     */
    int _releaseClicks {0};
    PerNpc<bool> _added {};
    /**
     * Whether a member can be added or removed on this opening: an available
     * member the party table lets be selected and who isn't forced.
     */
    PerNpc<bool> _selectable {};
    /** Whether TSL lets the party change on this opening. */
    bool _changesAllowed {true};
    /** The message a refused change shows. */
    int _changesRefusedStrRef {0};
    /** Companions this opening of the screen brought into being to show them. */
    PerNpc<bool> _materialized {};
    int _availableCount {0};
    bool _runningExitScript {false};

    void onGUILoaded() override;

    void bindEventHandlers();
    /**
     * Done: the chosen members make the party, after a confirmation when a
     * script opened the screen and a member could be chosen.
     */
    void done();
    /** The chosen members make the party and the screen closes, its exit script run. */
    void acceptParty();
    /**
     * Back: the party stays as it was and the screen closes, its exit script
     * run. A screen with a forced member, or opened by a script, refuses
     * instead, unless a TSL script allowed cancelling.
     */
    void back();
    /**
     * Runs the screen's exit script, if it has one. In TSL the script
     * variable is first set to 1 when \p scriptOpenedAccepted, a screen a
     * script opened having been accepted, else 0.
     */
    void runExitScript(bool scriptOpenedAccepted);
    /** Closing a selection a script opened lifts the player's pause and plays the party-accepted sound. */
    void endScriptOpened();
    /** Leaving the screen destroys each companion it brought into being that did not join the party. */
    void releaseMaterialized();
    void bindControls() {
        _controls.BTN_ACCEPT = findControl<gui::Button>("BTN_ACCEPT");
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_DONE = findControl<gui::Button>("BTN_DONE");
        _controls.BTN_NPC0 = findControl<gui::ToggleButton>("BTN_NPC0");
        _controls.BTN_NPC1 = findControl<gui::ToggleButton>("BTN_NPC1");
        _controls.BTN_NPC10 = findControl<gui::ToggleButton>("BTN_NPC10");
        _controls.BTN_NPC11 = findControl<gui::ToggleButton>("BTN_NPC11");
        _controls.BTN_NPC2 = findControl<gui::ToggleButton>("BTN_NPC2");
        _controls.BTN_NPC3 = findControl<gui::ToggleButton>("BTN_NPC3");
        _controls.BTN_NPC4 = findControl<gui::ToggleButton>("BTN_NPC4");
        _controls.BTN_NPC5 = findControl<gui::ToggleButton>("BTN_NPC5");
        _controls.BTN_NPC6 = findControl<gui::ToggleButton>("BTN_NPC6");
        _controls.BTN_NPC7 = findControl<gui::ToggleButton>("BTN_NPC7");
        _controls.BTN_NPC8 = findControl<gui::ToggleButton>("BTN_NPC8");
        _controls.BTN_NPC9 = findControl<gui::ToggleButton>("BTN_NPC9");
        _controls.LBL_3D = findControl<gui::Label>("LBL_3D");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_BAR3 = findControl<gui::Label>("LBL_BAR3");
        _controls.LBL_BAR4 = findControl<gui::Label>("LBL_BAR4");
        _controls.LBL_BAR5 = findControl<gui::Label>("LBL_BAR5");
        _controls.LBL_AVAILABLE = findControl<gui::Label>("LBL_AVAILABLE");
        _controls.LBL_BEVEL_L = findControl<gui::Label>("LBL_BEVEL_L");
        _controls.LBL_BEVEL_M = findControl<gui::Label>("LBL_BEVEL_M");
        _controls.LBL_BEVEL_R = findControl<gui::Label>("LBL_BEVEL_R");
        _controls.LBL_CHAR0 = findControl<gui::Label>("LBL_CHAR0");
        _controls.LBL_CHAR1 = findControl<gui::Label>("LBL_CHAR1");
        _controls.LBL_CHAR10 = findControl<gui::Label>("LBL_CHAR10");
        _controls.LBL_CHAR11 = findControl<gui::Label>("LBL_CHAR11");
        _controls.LBL_CHAR2 = findControl<gui::Label>("LBL_CHAR2");
        _controls.LBL_CHAR3 = findControl<gui::Label>("LBL_CHAR3");
        _controls.LBL_CHAR4 = findControl<gui::Label>("LBL_CHAR4");
        _controls.LBL_CHAR5 = findControl<gui::Label>("LBL_CHAR5");
        _controls.LBL_CHAR6 = findControl<gui::Label>("LBL_CHAR6");
        _controls.LBL_CHAR7 = findControl<gui::Label>("LBL_CHAR7");
        _controls.LBL_CHAR8 = findControl<gui::Label>("LBL_CHAR8");
        _controls.LBL_CHAR9 = findControl<gui::Label>("LBL_CHAR9");
        _controls.LBL_COUNT = findControl<gui::Label>("LBL_COUNT");
        _controls.LBL_NA0 = findControl<gui::Label>("LBL_NA0");
        _controls.LBL_NA1 = findControl<gui::Label>("LBL_NA1");
        _controls.LBL_NA10 = findControl<gui::Label>("LBL_NA10");
        _controls.LBL_NA11 = findControl<gui::Label>("LBL_NA11");
        _controls.LBL_NA2 = findControl<gui::Label>("LBL_NA2");
        _controls.LBL_NA3 = findControl<gui::Label>("LBL_NA3");
        _controls.LBL_NA4 = findControl<gui::Label>("LBL_NA4");
        _controls.LBL_NA5 = findControl<gui::Label>("LBL_NA5");
        _controls.LBL_NA6 = findControl<gui::Label>("LBL_NA6");
        _controls.LBL_NA7 = findControl<gui::Label>("LBL_NA7");
        _controls.LBL_NA8 = findControl<gui::Label>("LBL_NA8");
        _controls.LBL_NA9 = findControl<gui::Label>("LBL_NA9");
        _controls.LBL_NAMEBACK = findControl<gui::Label>("LBL_NAMEBACK");
        _controls.LBL_NPC_LEVEL = findControl<gui::Label>("LBL_NPC_LEVEL");
        _controls.LBL_NPC_NAME = findControl<gui::Label>("LBL_NPC_NAME");
        _controls.LBL_TITLE = findControl<gui::Label>("LBL_TITLE");
        _npcButtons = {_controls.BTN_NPC0, _controls.BTN_NPC1, _controls.BTN_NPC2,
                       _controls.BTN_NPC3, _controls.BTN_NPC4, _controls.BTN_NPC5,
                       _controls.BTN_NPC6, _controls.BTN_NPC7, _controls.BTN_NPC8,
                       _controls.BTN_NPC9, _controls.BTN_NPC10, _controls.BTN_NPC11};
        _charLabels = {_controls.LBL_CHAR0, _controls.LBL_CHAR1, _controls.LBL_CHAR2,
                       _controls.LBL_CHAR3, _controls.LBL_CHAR4, _controls.LBL_CHAR5,
                       _controls.LBL_CHAR6, _controls.LBL_CHAR7, _controls.LBL_CHAR8,
                       _controls.LBL_CHAR9, _controls.LBL_CHAR10, _controls.LBL_CHAR11};
        _naLabels = {_controls.LBL_NA0, _controls.LBL_NA1, _controls.LBL_NA2,
                     _controls.LBL_NA3, _controls.LBL_NA4, _controls.LBL_NA5,
                     _controls.LBL_NA6, _controls.LBL_NA7, _controls.LBL_NA8,
                     _controls.LBL_NA9, _controls.LBL_NA10, _controls.LBL_NA11};
    }

    void addNpc(int npc);
    /**
     * Accept names what it does to the active member: \p add, or remove. It
     * looks disabled when it would add while two members are chosen, and
     * while TSL refuses party changes.
     */
    void refreshAcceptButton(bool add);
    /** Back looks disabled when it would be refused. */
    void refreshBackButton();
    /** A button of the screen shows whether it is \p disabled, in its text and border colours. */
    void refreshButtonLook(gui::Button &button, bool disabled);
    /**
     * TSL lets the party change when a script opened the screen, or in an
     * area that can be left, while the first player character is the one the
     * player created and the party is healthy and out of combat.
     */
    void refreshChangesAllowed();
    /**
     * With party changes refused, says why.
     * @return whether changes are refused
     */
    bool refuseChanges();
    /** Whether \p npc is one of the members the opening forces into the party. */
    bool isForced(int npc) const;
    /** Whether the opening forces any member into the party. */
    bool hasForcedMembers() const;
    /**
     * Whether Back is refused: with a forced member, or on a screen a script
     * opened, unless a TSL script allowed cancelling.
     */
    bool backRefused() const;
    void refreshAvailableCount();
    /** A member's button shows whether the member is chosen. */
    void refreshNpcButton(int npc);
    void removeNpc(int npc);

    /** A single click on a member's button makes no sound. */
    void onClick(const std::string &control) override;

    /** The roster place of a member button's tag, if it is one. */
    std::optional<int> npcOfButton(const std::string &tag) const;
    /** The roster place of the member button the pointer is on, if any. */
    std::optional<int> pointedNpc() const;
    /** The roster place of the member button holding the keyboard, if one does. */
    std::optional<int> keyboardNpc() const;
    /**
     * The member \p npc becomes the active one and is shown: an available
     * member's name, level and class, with KotOR's picture or TSL's model;
     * nothing for a member not available.
     */
    void enterNpc(int npc);
    /** No member is active: no details show, and Accept looks disabled. */
    void enterNoOne();
    /** KotOR's picture of a member: its portrait's "3" image, dark at low good/evil when there is one. */
    std::string memberPicture(const Creature &member) const;
    /** TSL's view of a member: its creature view, in the clothing body, posed for its good/evil. */
    void showMemberModel(const Creature &member);
    /** The creature the member's view shows: the member's appearance in the clothing body, at its good/evil. */
    std::shared_ptr<Creature> memberCreature(scene::ISceneGraph &sceneGraph, const Creature &member) const;
    /** TSL's member view lets go of its scene. */
    void releaseMemberModel();
    /**
     * Adds a member not chosen, while fewer than two are, or removes a chosen
     * one. A change TSL refuses, or one to a member not selectable, is
     * refused with a message.
     */
    void toggleNpc(int npc);
    /**
     * Whether the click being given is a single click's release, rather than
     * one that ends a double click or one Return gives.
     */
    bool isSingleClick() const { return _releaseClicks == 1; }

    /**
     * A member slot the layout authors on another's place, as TSL's does for
     * the Handmaiden and the Disciple, and for Mira and Hanharr, moves to a
     * free place beside it, so that every member shows (see spreadSlot).
     */
    void spreadSharedSlots();
    /**
     * The place \p slot moves to: the free one of the places a step along
     * its row (\p stepX) or half a step along and a row (\p stepY) up or
     * down, inside \p bounds and clear of \p taken, whose middle is nearest
     * \p middle; none when all are taken.
     */
    static std::optional<gui::Control::Extent> spreadSlot(const gui::Control::Extent &slot, int stepX, int stepY,
                                                          const glm::vec2 &middle, const gui::Control::Extent &bounds,
                                                          const std::vector<gui::Control::Extent> &taken);
    /**
     * The arrow links of a moved slot \p npc: along its row it sits between
     * the slots beside it, which link to it, round the row's ends; up and
     * down go to the slot of the nearest row there whose middle is nearest,
     * round the top and bottom rows.
     */
    void linkMovedSlot(int npc, const std::vector<gui::Control::Extent> &slots);
    /** The free slots count: TSL follows it with \p label. */
    static std::string availableCountText(int count, bool tsl, const std::string &label);

    gui::ToggleButton &getNpcButton(int npc) { return *_npcButtons[npc]; }
    bool isSupportedNpc(int npc) const;
    int npcCount() const;
    void onAcceptButtonClick();
};

} // namespace game

} // namespace reone
