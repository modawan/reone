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

#include "reone/game/gui/chargen/quickorcustom.h"

#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/resource/strings.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kStrRefQuickHelpText = 241;
static constexpr int kStrRefCustomHelpText = 242;

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {"BTN_BACK", "CUST_CHAR_BTN", "LBL_RANALOG", "LB_DESC", "QUICK_CHAR_BTN"};
/** The controls the panel also shows in KotOR. */
static const std::unordered_set<std::string> kK1PanelControls {"LBL_DECORATION", "LBL_RBG"};

void QuickOrCustom::onGUILoaded() {
    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kNoTitleControls : kK1PanelControls);
    // The panel is drawn inside its own extent, which KotOR's art overhangs.
    _gui->setClipToRoot(true);

    _controls.LB_DESC->setProtoMatchContent(true);
    _controls.LB_DESC->setOwnSound(true);
    // Both buttons pulse their hilight frame.
    _controls.QUICK_CHAR_BTN->setHilightPulsing(true, false);
    _controls.CUST_CHAR_BTN->setHilightPulsing(true, false);

    _controls.BTN_BACK->setOnClick([this]() {
        _charGen.openClassSelection();
    });

    // A button the pointer or keyboard comes onto is described.
    _controls.QUICK_CHAR_BTN->setOnSelectionChanged([this](bool selected) {
        if (selected) {
            describe(kStrRefQuickHelpText);
        }
    });
    _controls.QUICK_CHAR_BTN->setOnClick([this]() {
        _charGen.startQuick();
    });
    _controls.CUST_CHAR_BTN->setOnSelectionChanged([this](bool selected) {
        if (selected) {
            describe(kStrRefCustomHelpText);
        }
    });
    _controls.CUST_CHAR_BTN->setOnClick([this]() {
        _charGen.startCustom();
    });

    // Back never takes the keyboard; Quick holds it first.
    followKeyboard(*_gui, {"BTN_BACK"});
    _gui->selectActiveControl(*_controls.QUICK_CHAR_BTN);
}

void QuickOrCustom::open(bool afresh) {
    auto active = _gui->activeControl();
    gui::Control &holder = afresh || !active ? *_controls.QUICK_CHAR_BTN : active->get();
    _gui->clearActiveControl();
    _gui->selectActiveControl(holder);
}

void QuickOrCustom::describe(int strRef) {
    _controls.LB_DESC->clearItems();
    _controls.LB_DESC->addTextLinesAsItems(_services.resource.strings.getText(strRef));
}

} // namespace game

} // namespace reone
