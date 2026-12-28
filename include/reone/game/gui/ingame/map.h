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

#include "../../gui.h"

namespace reone {

namespace gui {

class Button;
class Label;

} // namespace gui

namespace game {

class Creature;
class Waypoint;

class MapMenu : public GameGUI {
public:
    MapMenu(Game &game, ServicesView &services) :
        GameGUI(game, services) {
        _resRef = guiResRef("map");
    }

    void render() override;
    /**
     * A note's marker is lit under the pointer, sounding as the pointer
     * reaches it. A press and release on one note's marker selects it,
     * sounding once when it is another note. The Up and Down arrows step
     * the notes as the arrow buttons do; Return opens the party selection
     * or says why it can't.
     */
    bool handle(const input::Event &event) override;

    void refreshControls();

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_DOWN;
        std::shared_ptr<gui::Button> BTN_EXIT;
        std::shared_ptr<gui::Button> BTN_PRTYSLCT;
        std::shared_ptr<gui::Button> BTN_RETURN;
        std::shared_ptr<gui::Button> BTN_UP;
        std::shared_ptr<gui::Label> LBL_Area;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_BAR3;
        std::shared_ptr<gui::Label> LBL_BAR4;
        std::shared_ptr<gui::Label> LBL_BAR5;
        std::shared_ptr<gui::Label> LBL_COMPASS;
        std::shared_ptr<gui::Label> LBL_Map;
        std::shared_ptr<gui::Label> LBL_MapNote;
        std::shared_ptr<gui::Label> LBL_TITLE;
    };

    Controls _controls;

    /** Every map note the area places, in order of world X. */
    std::vector<std::shared_ptr<Waypoint>> _notes;
    /** The selected note, or -1 when the map opened showing none. */
    int _selectedNoteIdx {-1};
    /** The note whose marker the left button was pressed on, if any. */
    std::shared_ptr<Waypoint> _pressedNote;
    /** As the map opened: why travel is refused, or 0 while it is open. */
    int _travelRefusal {0};
    /** KotOR, as the map opened: travel is open and the return offered. */
    bool _returnOpen {false};
    /** The map image's fill and fill style as authored, which the static replaces while the party's map is disabled. */
    std::shared_ptr<graphics::Texture> _mapFill;
    gui::Control::Border::FillStyle _mapFillStyle {gui::Control::Border::FillStyle::Stretch};

    void onGUILoaded() override;

    /** KotOR: decides the return, and colours the travel and return buttons by it. */
    void refreshTravel();
    /** Why travel is refused, or 0 while it is open. */
    int travelRefusal() const;
    /** Asks whether to return to base, or says why it can't. */
    void offerReturn();
    /** Opens the party selection while travel is open, or says why it can't. */
    void offerPartySelection();

    void bindControls() {
        _controls.BTN_DOWN = findControl<gui::Button>("BTN_DOWN");
        _controls.BTN_EXIT = findControl<gui::Button>("BTN_EXIT");
        _controls.BTN_PRTYSLCT = findControl<gui::Button>("BTN_PRTYSLCT");
        _controls.BTN_RETURN = findControl<gui::Button>("BTN_RETURN");
        _controls.BTN_UP = findControl<gui::Button>("BTN_UP");
        _controls.LBL_Area = findControl<gui::Label>("LBL_Area");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_BAR3 = findControl<gui::Label>("LBL_BAR3");
        _controls.LBL_BAR4 = findControl<gui::Label>("LBL_BAR4");
        _controls.LBL_BAR5 = findControl<gui::Label>("LBL_BAR5");
        _controls.LBL_COMPASS = findControl<gui::Label>("LBL_COMPASS");
        _controls.LBL_Map = findControl<gui::Label>("LBL_Map");
        _controls.LBL_MapNote = findControl<gui::Label>("LBL_MapNote");
        _controls.LBL_TITLE = findControl<gui::Label>("LBL_TITLE");
    }

    /** The rect the map control gives the map, in screen coordinates. */
    glm::vec4 mapBounds() const;

    /** The note whose marker lies under the screen point, if any; the selected note's where markers overlap. */
    std::shared_ptr<Waypoint> noteAt(int x, int y) const;
    /** The selected note, if any. */
    std::shared_ptr<Waypoint> selectedNote() const;
    /** Selects the next note the map shows, \p step notes along. */
    void selectAdjacentNote(int step);
    void selectNote(const std::shared_ptr<Waypoint> &waypoint);
    void refreshSelectedNote();
};

} // namespace game

} // namespace reone
