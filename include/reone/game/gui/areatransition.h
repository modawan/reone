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

#include "../gui.h"

#include "reone/gui/control/label.h"

namespace reone {

namespace game {

/**
 * Top-centre module transition banner: destination text over the banner
 * background, with the running-person icon beneath. Purely presentational -
 * accepts a destination string, never a live object, so it cannot hold stale
 * state across module unloads. While travel is refused, the banner is drawn
 * dimmed.
 */
class AreaTransition : public GameGUI {
public:
    AreaTransition(Game &game, ServicesView &services);

    /**
     * Show the banner and icon for a transition with the given destination,
     * dimmed unless travel is open.
     */
    void show(const std::string &destination, bool travelOpen);
    void hide();
    /** Puts the banner's top at \p screenTop on screen, as under a bark; none puts it where the layout has it. */
    void setTop(std::optional<int> screenTop);

    bool isVisible() const { return _visible; }

protected:
    void preload(gui::IGUI &gui) override;

private:
    struct Controls {
        std::shared_ptr<gui::Label> LBL_DESCRIPTION;
        std::shared_ptr<gui::Label> LBL_ICON;
        std::shared_ptr<gui::Label> LBL_TEXTBG;
    };

    Controls _controls;
    bool _visible {false};
    std::string _destination;

    /** Whether the banner is coloured for open travel rather than dimmed. */
    bool _travelOpen {true};
    /** The destination's colour while travel is open. */
    glm::vec3 _travelOpenTextColor {1.0f};
    /** The destination's colour while travel is refused. */
    glm::vec3 _travelRefusedTextColor {1.0f};
    /** Where the layout puts the banner's top, in the GUI's coordinates. */
    int _laidOutTop {0};

    void onGUILoaded() override;

    /** Colour the banner for open travel, or dim it while travel is refused. */
    void setTravelOpen(bool open);

    void bindControls() {
        _controls.LBL_DESCRIPTION = findControl<gui::Label>("LBL_DESCRIPTION");
        _controls.LBL_ICON = findControl<gui::Label>("LBL_ICON");
        _controls.LBL_TEXTBG = findControl<gui::Label>("LBL_TEXTBG");
    }
};

} // namespace game

} // namespace reone
