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

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../gui.h"
#include "../types.h"

namespace reone {

namespace game {

/**
 * A box naming feats or powers, each with its icon and name, under a title.
 * It is closed with OK or Return; in KotOR also with Escape.
 */
class SkillInfoBox : public GameGUI {
public:
    SkillInfoBox(Game &game, ServicesView &services) :
        GameGUI(game, services) {
        _resRef = guiResRef("skillinfo");
    }

    /** Return, and KotOR's Escape, close the box as OK does; other input goes to its controls. */
    bool handle(const input::Event &event) override;

    /** Names the feats under the title; onClosed runs once the box is closed. */
    void showFeats(int titleStrRef, const std::vector<FeatType> &feats, std::function<void()> onClosed = {});
    /** Names the powers under the title; onClosed runs once the box is closed. */
    void showPowers(int titleStrRef, const std::vector<SpellType> &powers, std::function<void()> onClosed = {});
    /** Takes the box down without running what waits on it. */
    void hide();

    /** Whether the box is up, from a show until it is closed or hidden. */
    bool isVisible() const { return _visible; }

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_OK;
        std::shared_ptr<gui::Label> LBL_MESSAGE;
        std::shared_ptr<gui::ListBox> LB_SKILLS;
    };

    Controls _controls;
    /** Whether the box is up. */
    bool _visible {false};
    /** What waits on the box, run once it is closed. */
    std::function<void()> _onClosed;

    void preload(gui::IGUI &gui) override;
    void onGUILoaded() override;

    void bindControls() {
        _controls.BTN_OK = findControl<gui::Button>("BTN_OK");
        _controls.LBL_MESSAGE = findControl<gui::Label>("LBL_MESSAGE");
        _controls.LB_SKILLS = findControl<gui::ListBox>("LB_SKILLS");
    }

    /**
     * The box's items for the feats or powers, each found in its table by
     * \p lookup, which gives none for a feat or power without a row. Each
     * item's icon sits on the plain slot frame, and the frame and the
     * item's border are KotOR's blue or TSL's green.
     */
    template <class Type, class Lookup>
    std::vector<gui::ListBox::Item> listItems(const std::vector<Type> &types, Lookup lookup) const;
    /** Puts the box up with the items under the title. */
    void show(int titleStrRef, std::vector<gui::ListBox::Item> items, std::function<void()> onClosed);
    /** Takes the box down and runs what waits on it. */
    void close();
};

} // namespace game

} // namespace reone
