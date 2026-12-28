/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "reone/game/gui/computercam.h"

#include "reone/game/game.h"
#include "reone/gui/control/label.h"

namespace reone {

namespace game {

// Both games author the camera overlay on a canvas this size.
static constexpr int kCanvasWidth = 640;
static constexpr int kCanvasHeight = 480;
// TSL's return prompt sits this far above the bottom.
static constexpr int kReturnBottomOffset = 75;

ComputerCamGUI::ComputerCamGUI(Game &game, ServicesView &services) :
    GameGUI(game, services) {
    _resRef = game.isTSL() ? guiResRef("computercam") : "computercamera";
}

void ComputerCamGUI::preload(gui::IGUI &gui) {
    GameGUI::preload(gui);
    // Both games author the camera overlay on a 640x480 canvas.
    gui.setResolution(kCanvasWidth, kCanvasHeight);
}

void ComputerCamGUI::onGUILoaded() {
    _gui->setHilightFollowsKeyboard(true);
    _returnLabel = findControl<gui::Label>("LBL_RETURN");
    _returnLabel->setTextOutlined(true);
    // TSL centres the return prompt across the screen, a set offset above
    // the bottom.
    if (_game.isTSL()) {
        auto extent = _returnLabel->authoredExtent();
        extent.left = (kCanvasWidth - extent.width) / 2;
        extent.top = kCanvasHeight - kReturnBottomOffset;
        _returnLabel->setAuthoredExtent(std::move(extent));
        _gui->refreshLayout();
    }
}

void ComputerCamGUI::setReturnLabelVisible(bool visible) {
    _returnLabel->setVisible(visible);
}

} // namespace game

} // namespace reone
