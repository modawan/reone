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

class CustomCharacterGeneration : public CharGenStepPanel {
public:
    /** The steps, in order. */
    static constexpr int kPortraitStep = 0;
    static constexpr int kAbilitiesStep = 1;
    static constexpr int kSkillsStep = 2;
    static constexpr int kFeatsStep = 3;
    static constexpr int kNameStep = 4;
    static constexpr int kPlayStep = 5;

    CustomCharacterGeneration(
        CharacterGeneration &charGen,
        Game &game,
        ServicesView &services) :
        CharGenStepPanel(charGen, game, services, true) {
        _resRef = guiResRef("custpnl");
    }

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_STEPNAME1;
        std::shared_ptr<gui::Button> BTN_STEPNAME2;
        std::shared_ptr<gui::Button> BTN_STEPNAME3;
        std::shared_ptr<gui::Button> BTN_STEPNAME4;
        std::shared_ptr<gui::Button> BTN_STEPNAME5;
        std::shared_ptr<gui::Button> BTN_STEPNAME6;
        std::shared_ptr<gui::ImageButton> LBL_1;
        std::shared_ptr<gui::ImageButton> LBL_2;
        std::shared_ptr<gui::ImageButton> LBL_3;
        std::shared_ptr<gui::ImageButton> LBL_4;
        std::shared_ptr<gui::ImageButton> LBL_5;
        std::shared_ptr<gui::ImageButton> LBL_6;
        std::shared_ptr<gui::Label> LBL_BG;
        std::shared_ptr<gui::Label> LBL_NUM1;
        std::shared_ptr<gui::Label> LBL_NUM2;
        std::shared_ptr<gui::Label> LBL_NUM3;
        std::shared_ptr<gui::Label> LBL_NUM4;
        std::shared_ptr<gui::Label> LBL_NUM5;
        std::shared_ptr<gui::Label> LBL_NUM6;
    };

    Controls _controls;

    void onGUILoaded() override;

    void bindControls() {
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_CANCEL = findControl<gui::Button>("BTN_CANCEL");
        _controls.BTN_STEPNAME1 = findControl<gui::Button>("BTN_STEPNAME1");
        _controls.BTN_STEPNAME2 = findControl<gui::Button>("BTN_STEPNAME2");
        _controls.BTN_STEPNAME3 = findControl<gui::Button>("BTN_STEPNAME3");
        _controls.BTN_STEPNAME4 = findControl<gui::Button>("BTN_STEPNAME4");
        _controls.BTN_STEPNAME5 = findControl<gui::Button>("BTN_STEPNAME5");
        _controls.BTN_STEPNAME6 = findControl<gui::Button>("BTN_STEPNAME6");
        _controls.LBL_1 = findControl<gui::ImageButton>("LBL_1");
        _controls.LBL_2 = findControl<gui::ImageButton>("LBL_2");
        _controls.LBL_3 = findControl<gui::ImageButton>("LBL_3");
        _controls.LBL_4 = findControl<gui::ImageButton>("LBL_4");
        _controls.LBL_5 = findControl<gui::ImageButton>("LBL_5");
        _controls.LBL_6 = findControl<gui::ImageButton>("LBL_6");
        _controls.LBL_BG = findControl<gui::Label>("LBL_BG");
        _controls.LBL_NUM1 = findControl<gui::Label>("LBL_NUM1");
        _controls.LBL_NUM2 = findControl<gui::Label>("LBL_NUM2");
        _controls.LBL_NUM3 = findControl<gui::Label>("LBL_NUM3");
        _controls.LBL_NUM4 = findControl<gui::Label>("LBL_NUM4");
        _controls.LBL_NUM5 = findControl<gui::Label>("LBL_NUM5");
        _controls.LBL_NUM6 = findControl<gui::Label>("LBL_NUM6");
    }

    /**
     * Going back to the abilities step takes back the character's choices.
     * In TSL, going back to the skills step takes away its feats, so no
     * chosen feat makes a skill a class skill there.
     */
    void onSteppedBack() override;
};

} // namespace game

} // namespace reone
