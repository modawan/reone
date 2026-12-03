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

#include "reone/game/gui/chargen/custom.h"

#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"

using namespace reone::audio;
using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "BTN_BACK", "BTN_CANCEL", "BTN_STEPNAME1", "BTN_STEPNAME2", "BTN_STEPNAME3", "BTN_STEPNAME4",
    "BTN_STEPNAME5", "BTN_STEPNAME6", "LBL_1", "LBL_2", "LBL_3", "LBL_4",
    "LBL_5", "LBL_6", "LBL_NUM1", "LBL_NUM2", "LBL_NUM3", "LBL_NUM4",
    "LBL_NUM5", "LBL_NUM6"};
/** The controls the panel also shows in KotOR. */
static const std::unordered_set<std::string> kK1PanelControls {"LBL_BG"};

void CustomCharacterGeneration::onGUILoaded() {
    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kNoTitleControls : kK1PanelControls);
    // The panel is drawn inside its own extent, which KotOR's art overhangs.
    _gui->setClipToRoot(true);
    // TSL stretches the steps' art over their labels, hilighted or not.
    if (_game.isTSL()) {
        for (auto &label : {_controls.LBL_1, _controls.LBL_2, _controls.LBL_3, _controls.LBL_4, _controls.LBL_5, _controls.LBL_6}) {
            label->setBorderFillStyle(Control::Border::FillStyle::Stretch);
            label->setHilightFillStyle(Control::Border::FillStyle::Stretch);
        }
    }

    initSteps(
        {_controls.LBL_1.get(), _controls.LBL_2.get(), _controls.LBL_3.get(), _controls.LBL_4.get(), _controls.LBL_5.get(), _controls.LBL_6.get()},
        {_controls.LBL_NUM1.get(), _controls.LBL_NUM2.get(), _controls.LBL_NUM3.get(), _controls.LBL_NUM4.get(), _controls.LBL_NUM5.get(), _controls.LBL_NUM6.get()},
        {_controls.BTN_STEPNAME1.get(), _controls.BTN_STEPNAME2.get(), _controls.BTN_STEPNAME3.get(), _controls.BTN_STEPNAME4.get(), _controls.BTN_STEPNAME5.get(), _controls.BTN_STEPNAME6.get()},
        *_controls.BTN_BACK,
        *_controls.BTN_CANCEL);

    _controls.BTN_STEPNAME1->setOnClick([this]() {
        _charGen.openPortraitSelection();
    });
    _controls.BTN_STEPNAME2->setOnClick([this]() {
        _charGen.openAbilities();
    });
    _controls.BTN_STEPNAME3->setOnClick([this]() {
        _charGen.openSkills();
    });
    _controls.BTN_STEPNAME4->setOnClick([this]() {
        _charGen.openFeats();
    });
    _controls.BTN_STEPNAME5->setOnClick([this]() {
        _charGen.openNameEntry();
    });
    _controls.BTN_STEPNAME6->setOnClick([this]() {
        _charGen.finish();
    });
}

void CustomCharacterGeneration::onSteppedBack() {
    if (step() == kAbilitiesStep) {
        _charGen.clearPackage();
    } else if (_game.isTSL() && step() == kSkillsStep) {
        _charGen.clearFeats();
    }
}

} // namespace game

} // namespace reone
