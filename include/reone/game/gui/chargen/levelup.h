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

#include <optional>

#include "reone/gui/control/button.h"
#include "reone/gui/control/imagebutton.h"
#include "reone/gui/control/label.h"

#include "../../gui.h"

#include "panel.h"

namespace reone {

namespace gui {

class Button;
class Label;

} // namespace gui

namespace game {

class CharacterGeneration;

/** The steps of a level-up, in the order they are taken. */
enum class LevelUpStep {
    Abilities,
    Skills,
    Feats,
    Powers,
    Accept
};

/**
 * Which level-up steps are shown, and how the player moves between them.
 * Skills and Accept are always shown.
 */
class LevelUpSteps {
public:
    /** Steps with only Skills and Accept shown. */
    LevelUpSteps() = default;
    /** Steps with Abilities, Feats and Powers shown as asked. */
    LevelUpSteps(bool abilities, bool feats, bool powers) :
        _abilities(abilities), _feats(feats), _powers(powers) {
    }

    /** Whether the level-up shows the step. */
    bool isShown(LevelUpStep step) const;
    /** The first shown step: Abilities when shown, otherwise Skills. */
    LevelUpStep first() const;
    /** The next shown step; Accept stays at Accept. */
    LevelUpStep next(LevelUpStep step) const;
    /** The previous shown step, or none at the first. */
    std::optional<LevelUpStep> previous(LevelUpStep step) const;
    /** The number a shown step is labelled with: shown steps count from 1. */
    int number(LevelUpStep step) const;

private:
    bool _abilities {false};
    bool _feats {false};
    bool _powers {false};
};

/** The level-up panel: the steps of a level-up, taken in order. */
class LevelUpMenu : public GameGUI {
public:
    LevelUpMenu(
        CharacterGeneration &charGen,
        Game &game,
        ServicesView &services) :
        GameGUI(game, services),
        _charGen(charGen) {
        _resRef = guiResRef("leveluppnl");
    }

    /**
     * Start the level-up at its first shown step. A level-up that cannot be
     * cancelled keeps Back disabled at its first step, and hides Cancel in a
     * layout that has one.
     */
    void start(bool canCancel);

    /**
     * Make the next shown step current; the panel enters it, taking back any
     * choices made in it, as it is shown again (refreshStep).
     */
    void goToNextStep();

    /**
     * Enter the current step again, as the panel does when it comes back
     * from a step's screen: the step's choices are taken back and it is lit
     * as the current step, its number and name pulsing.
     */
    void refreshStep();

    /** Whether the level-up can be cancelled: Back at the first step leaves it, as Cancel does where shown. */
    bool canCancel() const { return _canCancel; }

    /** Whether the coming level offers a choice of feats, normal or bonus. */
    bool hasFeatChoices() const;
    /** Whether the coming level is a Jedi class level that gains powers. */
    bool hasPowerChoices() const;

private:
    /** The number of steps, shown or not. */
    static constexpr int kStepCount = static_cast<int>(LevelUpStep::Accept) + 1;

    struct Controls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_STEPNAME1;
        std::shared_ptr<gui::Button> BTN_STEPNAME2;
        std::shared_ptr<gui::Button> BTN_STEPNAME3;
        std::shared_ptr<gui::Button> BTN_STEPNAME4;
        std::shared_ptr<gui::Button> BTN_STEPNAME5;
        std::shared_ptr<gui::ImageButton> LBL_1;
        std::shared_ptr<gui::ImageButton> LBL_2;
        std::shared_ptr<gui::ImageButton> LBL_3;
        std::shared_ptr<gui::ImageButton> LBL_4;
        std::shared_ptr<gui::ImageButton> LBL_5;
        std::shared_ptr<gui::Label> LBL_BG;
        std::shared_ptr<gui::Label> LBL_NUM1;
        std::shared_ptr<gui::Label> LBL_NUM2;
        std::shared_ptr<gui::Label> LBL_NUM3;
        std::shared_ptr<gui::Label> LBL_NUM4;
        std::shared_ptr<gui::Label> LBL_NUM5;
    };

    Controls _controls;

    CharacterGeneration &_charGen;
    LevelUpSteps _steps;
    LevelUpStep _step {LevelUpStep::Skills};
    bool _canCancel {true};

    void onGUILoaded() override;

    void bindControls() {
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_CANCEL = findControl<gui::Button>("BTN_CANCEL");
        _controls.BTN_STEPNAME1 = findControl<gui::Button>("BTN_STEPNAME1");
        _controls.BTN_STEPNAME2 = findControl<gui::Button>("BTN_STEPNAME2");
        _controls.BTN_STEPNAME3 = findControl<gui::Button>("BTN_STEPNAME3");
        _controls.BTN_STEPNAME4 = findControl<gui::Button>("BTN_STEPNAME4");
        _controls.BTN_STEPNAME5 = findControl<gui::Button>("BTN_STEPNAME5");
        _controls.LBL_1 = findControl<gui::ImageButton>("LBL_1");
        _controls.LBL_2 = findControl<gui::ImageButton>("LBL_2");
        _controls.LBL_3 = findControl<gui::ImageButton>("LBL_3");
        _controls.LBL_4 = findControl<gui::ImageButton>("LBL_4");
        _controls.LBL_5 = findControl<gui::ImageButton>("LBL_5");
        _controls.LBL_BG = findControl<gui::Label>("LBL_BG");
        _controls.LBL_NUM1 = findControl<gui::Label>("LBL_NUM1");
        _controls.LBL_NUM2 = findControl<gui::Label>("LBL_NUM2");
        _controls.LBL_NUM3 = findControl<gui::Label>("LBL_NUM3");
        _controls.LBL_NUM4 = findControl<gui::Label>("LBL_NUM4");
        _controls.LBL_NUM5 = findControl<gui::Label>("LBL_NUM5");
    }

    /** The image, number and name of \p step. */
    CharGenStepControls stepControls(LevelUpStep step) const;

    /**
     * Go back to the previous shown step, taking back the choices made in it.
     * At the first step this cancels the level-up when it can be cancelled.
     */
    void goToPreviousStep();
    /** Enter \p step: take back the choices made in it and make it current. */
    void enterStep(LevelUpStep step);
    /**
     * Make \p step the current step and light it
     * (CharGenStepControls::light); its name takes the keyboard.
     */
    void doSetStep(LevelUpStep step);
    /**
     * Enable Back unless the panel is at the first step of a level-up that
     * cannot be cancelled (showCharGenBackButton).
     */
    void refreshBackButton();
};

} // namespace game

} // namespace reone
