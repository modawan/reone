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

#include "reone/game/gui/chargen/levelup.h"

#include <cassert>

#include "reone/game/d20/class.h"
#include "reone/game/d20/feats.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "BTN_BACK", "BTN_CANCEL", "BTN_STEPNAME1", "BTN_STEPNAME2", "BTN_STEPNAME3", "BTN_STEPNAME4",
    "BTN_STEPNAME5", "LBL_1", "LBL_2", "LBL_3", "LBL_4", "LBL_5",
    "LBL_NUM1", "LBL_NUM2", "LBL_NUM3", "LBL_NUM4", "LBL_NUM5"};
/** The controls the panel also shows in KotOR. */
static const std::unordered_set<std::string> kK1PanelControls {"LBL_BG"};

void LevelUpMenu::onGUILoaded() {
    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kNoTitleControls : kK1PanelControls);
    // The panel is drawn inside its own extent, which KotOR's art overhangs.
    _gui->setClipToRoot(true);
    // The steps' art pulses its hilight's fill.
    for (auto &label : {_controls.LBL_1, _controls.LBL_2, _controls.LBL_3, _controls.LBL_4, _controls.LBL_5}) {
        label->setHilightPulsing(false, true);
    }

    _controls.BTN_BACK->setOnClick([this]() {
        goToPreviousStep();
    });
    // Cancel, in a layout that has one, leaves the level-up, whichever steps
    // it shows; the levelled copy and its choices go with it. Neither
    // title's layout has one, so a level-up is left by Back at its first
    // step.
    if (_controls.BTN_CANCEL) {
        _controls.BTN_CANCEL->setOnClick([this]() {
            _charGen.cancel();
        });
    }
    _controls.BTN_STEPNAME1->setOnClick([this]() {
        _charGen.openAbilities();
    });
    _controls.BTN_STEPNAME2->setOnClick([this]() {
        _charGen.openSkills();
    });
    _controls.BTN_STEPNAME3->setOnClick([this]() {
        _charGen.openFeats();
    });
    _controls.BTN_STEPNAME4->setOnClick([this]() {
        _charGen.openPowers();
    });
    _controls.BTN_STEPNAME5->setOnClick([this]() {
        _charGen.finish();
    });
    // The current step's name holds the keyboard and keeps its hilight; Back
    // and Cancel never take the keyboard.
    followKeyboard(*_gui, {"BTN_BACK", "BTN_CANCEL"});
}

void LevelUpMenu::start(bool canCancel) {
    _steps = LevelUpSteps(gainsAbilityPoint(_charGen.levelledTotalLevel()), hasFeatChoices(), hasPowerChoices());
    _canCancel = canCancel;
    if (_controls.BTN_CANCEL) {
        _controls.BTN_CANCEL->setVisible(canCancel);
    }

    for (int index = 0; index < kStepCount; ++index) {
        auto step = static_cast<LevelUpStep>(index);
        auto controls = stepControls(step);
        bool shown = _steps.isShown(step);
        controls.image.setVisible(shown);
        controls.number.setVisible(shown);
        controls.name.setVisible(shown);
        if (shown) {
            controls.number.setTextMessage(std::to_string(_steps.number(step)));
        }
    }

    enterStep(_steps.first());
}

void LevelUpMenu::goToNextStep() {
    _step = _steps.next(_step);
}

void LevelUpMenu::refreshStep() {
    enterStep(_step);
}

void LevelUpMenu::goToPreviousStep() {
    if (auto previous = _steps.previous(_step)) {
        enterStep(*previous);
    } else {
        _charGen.cancel();
    }
}

void LevelUpMenu::enterStep(LevelUpStep step) {
    // Entering a step takes back the choices made in it.
    _charGen.clearLevelUpStep(step);
    doSetStep(step);
}

void LevelUpMenu::doSetStep(LevelUpStep step) {
    _step = step;
    for (int index = 0; index < kStepCount; ++index) {
        const auto shown = static_cast<LevelUpStep>(index);
        stepControls(shown).light(shown == step, _game.isTSL());
    }
    _gui->setActiveControl(stepControls(step).name);

    refreshBackButton();
}

void LevelUpMenu::refreshBackButton() {
    showCharGenBackButton(*_controls.BTN_BACK, _game.isTSL(), _step != _steps.first() || _canCancel, false);
}

CharGenStepControls LevelUpMenu::stepControls(LevelUpStep step) const {
    switch (step) {
    case LevelUpStep::Abilities:
        return {*_controls.LBL_1, *_controls.LBL_NUM1, *_controls.BTN_STEPNAME1};
    case LevelUpStep::Skills:
        return {*_controls.LBL_2, *_controls.LBL_NUM2, *_controls.BTN_STEPNAME2};
    case LevelUpStep::Feats:
        return {*_controls.LBL_3, *_controls.LBL_NUM3, *_controls.BTN_STEPNAME3};
    case LevelUpStep::Powers:
        return {*_controls.LBL_4, *_controls.LBL_NUM4, *_controls.BTN_STEPNAME4};
    default:
        return {*_controls.LBL_5, *_controls.LBL_NUM5, *_controls.BTN_STEPNAME5};
    }
}

bool LevelUpMenu::hasFeatChoices() const {
    // Both the normal and the bonus feats of the new class level are chosen.
    return _services.game.feats.getLevelUpChoiceCount(_charGen.character().attributes, *_charGen.levelledClass().first) > 0;
}

bool LevelUpMenu::hasPowerChoices() const {
    // A level offers powers when the newest class is a Jedi class that gains
    // powers at its new level, whether or not any power can be shown.
    const auto [clazz, classLevel] = _charGen.levelledClass();
    return clazz->getPowerGain(classLevel) > 0;
}

bool LevelUpSteps::isShown(LevelUpStep step) const {
    switch (step) {
    case LevelUpStep::Abilities:
        return _abilities;
    case LevelUpStep::Feats:
        return _feats;
    case LevelUpStep::Powers:
        return _powers;
    default:
        return true;
    }
}

LevelUpStep LevelUpSteps::first() const {
    return _abilities ? LevelUpStep::Abilities : LevelUpStep::Skills;
}

LevelUpStep LevelUpSteps::next(LevelUpStep step) const {
    for (int index = static_cast<int>(step) + 1; index <= static_cast<int>(LevelUpStep::Accept); ++index) {
        if (isShown(static_cast<LevelUpStep>(index))) {
            return static_cast<LevelUpStep>(index);
        }
    }
    return LevelUpStep::Accept;
}

std::optional<LevelUpStep> LevelUpSteps::previous(LevelUpStep step) const {
    for (int index = static_cast<int>(step) - 1; index >= 0; --index) {
        if (isShown(static_cast<LevelUpStep>(index))) {
            return static_cast<LevelUpStep>(index);
        }
    }
    return std::nullopt;
}

int LevelUpSteps::number(LevelUpStep step) const {
    assert(isShown(step));
    int result = 0;
    for (int index = 0; index <= static_cast<int>(step); ++index) {
        if (isShown(static_cast<LevelUpStep>(index))) {
            ++result;
        }
    }
    return result;
}

} // namespace game

} // namespace reone
