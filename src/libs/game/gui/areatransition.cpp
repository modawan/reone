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

#include "reone/game/gui/areatransition.h"

#include "reone/game/game.h"
#include "reone/game/transitioncandidate.h"

using namespace reone::gui;

namespace reone {

namespace game {

AreaTransition::AreaTransition(Game &game, ServicesView &services) :
    GameGUI(game, services) {
    // The dedicated transition banner GUI is named differently per game.
    _resRef = game.isTSL() ? guiResRef("areatrans") : "areatransition";
}

void AreaTransition::preload(IGUI &gui) {
    GameGUI::preload(gui);

    // Laid out on the HUD's canvas, so the banner keeps its size against the
    // HUD, every axis scaled by the same limiting-axis factor and the
    // authored top kept.
    gui.setResolution(kHUDCanvasWidth, kHUDCanvasHeight);
    gui.setScaling(GUI::ScalingMode::ScaledTopCenter);
}

void AreaTransition::onGUILoaded() {
    bindControls();
    // The banner is centred across the screen at its authored top.
    auto &root = _gui->rootControl();
    auto panel = root.authoredExtent();
    const int canvasWidth = _gui->controllerCanvas() ? _gui->controllerCanvas()->x : kHUDCanvasWidth;
    panel.left = (canvasWidth - panel.width) / 2;
    root.setAuthoredExtent(panel);
    _gui->refreshLayout();
    // The banner's colour tints its images as well as their frames. A dimmed
    // banner draws both in the refused colour.
    _controls.LBL_TEXTBG->setBorderColorOverride(kColorDisabledIcon);
    _controls.LBL_ICON->setBorderColorOverride(kColorDisabledIcon);
    if (_game.isTSL()) {
        _travelRefusedTextColor = kTSLColorDisabledText;
    } else {
        // KotOR's open banner is white with blue text.
        _controls.LBL_TEXTBG->setBorderColor(kColorWhite);
        _controls.LBL_ICON->setBorderColor(kColorWhite);
        _controls.LBL_DESCRIPTION->setTextColor(kK1ColorBlue);
        _travelRefusedTextColor = kK1ColorDisabledText;
    }
    _travelOpenTextColor = _controls.LBL_DESCRIPTION->text().color;
    _travelOpen = true;
    _laidOutTop = root.extent().top;
    hide();
}

// The banner and its pieces move together. The banner is drawn at its
// extent from the root offset, and its pieces from the offset of its laid-out
// top, so each moves by the same amount.
void AreaTransition::setTop(std::optional<int> screenTop) {
    auto &root = _gui->rootControl();
    const int top = screenTop ? *screenTop - _gui->rootOffset().y : _laidOutTop;
    const int shift = top - root.extent().top;
    if (shift == 0) {
        return;
    }
    for (gui::Control *control : {&root,
                                  static_cast<gui::Control *>(_controls.LBL_TEXTBG.get()),
                                  static_cast<gui::Control *>(_controls.LBL_ICON.get()),
                                  static_cast<gui::Control *>(_controls.LBL_DESCRIPTION.get())}) {
        if (!control) {
            continue;
        }
        auto extent = control->extent();
        extent.top += shift;
        control->setExtent(extent);
    }
}

void AreaTransition::show(const std::string &destination, bool travelOpen) {
    if (destination.empty()) {
        hide();
        return;
    }
    setTravelOpen(travelOpen);
    std::string displayName(transitionDestinationDisplayName(destination));
    if (_visible && displayName == _destination) {
        return;
    }
    _destination = std::move(displayName);
    if (_controls.LBL_DESCRIPTION) {
        _controls.LBL_DESCRIPTION->setTextMessage(_destination);
        _controls.LBL_DESCRIPTION->setVisible(true);
    }
    if (_controls.LBL_TEXTBG) {
        _controls.LBL_TEXTBG->setVisible(true);
    }
    if (_controls.LBL_ICON) {
        _controls.LBL_ICON->setVisible(true);
    }
    _visible = true;
}

void AreaTransition::hide() {
    _destination.clear();
    if (_controls.LBL_DESCRIPTION) {
        _controls.LBL_DESCRIPTION->setTextMessage("");
        _controls.LBL_DESCRIPTION->setVisible(false);
    }
    if (_controls.LBL_TEXTBG) {
        _controls.LBL_TEXTBG->setVisible(false);
    }
    if (_controls.LBL_ICON) {
        _controls.LBL_ICON->setVisible(false);
    }
    _visible = false;
}

void AreaTransition::setTravelOpen(bool open) {
    if (open == _travelOpen) {
        return;
    }
    _travelOpen = open;
    if (_controls.LBL_DESCRIPTION) {
        _controls.LBL_DESCRIPTION->setTextColor(open ? _travelOpenTextColor : _travelRefusedTextColor);
    }
    if (_controls.LBL_TEXTBG) {
        _controls.LBL_TEXTBG->setUseBorderColorOverride(!open);
    }
    if (_controls.LBL_ICON) {
        _controls.LBL_ICON->setUseBorderColorOverride(!open);
    }
}

} // namespace game

} // namespace reone
