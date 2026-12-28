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
#include "reone/gui/control/label.h"
#include "reone/resource/types.h"
#include "reone/scene/graph.h"

#include "../../character.h"
#include "../../gui.h"
#include "../../portrait.h"
#include "../../types.h"
#include "../idlecycle.h"

namespace reone {

namespace resource {

class ITwoDAs;

} // namespace resource

namespace gui {

class Button;
class Label;

} // namespace gui

namespace game {

class CharacterGeneration;

/**
 * The voice of a new character: the player soundset.2da row of its gender, or
 * none when the table has no such row.
 */
std::optional<int> playerSoundSet(Gender gender, resource::ITwoDAs &twoDas);

class ClassSelection : public GameGUI {
public:
    ClassSelection(
        CharacterGeneration &charGen,
        Game &game,
        ServicesView &services) :
        GameGUI(game, services),
        _charGen(charGen) {
        _resRef = guiResRef("classsel");
    }

    /**
     * Gives each class button a new character of its class and gender, as
     * each new character creation does, each with a random portrait no other
     * button of its gender shows.
     */
    void setupClassButtons();

    /**
     * Lights the button last chosen again and gives it the keyboard, as the
     * selection comes back from the panel the button opened.
     */
    void relightChosenClass();

    /**
     * Keep the portrait, body and voice chosen for the character of the
     * button last chosen; the rest of that button's character stays as the
     * class starts it.
     */
    void keepCharacter(const Character &character);

    /**
     * Drops the class buttons' view scenes, as character creation ends; the
     * next new character builds them again.
     */
    void releaseViews();

    /**
     * Grows the button the keyboard or pointer is on, and shrinks the
     * others, over a quarter of a second, and lets each button's character
     * idle.
     */
    void update(float dt) override;

private:
    static constexpr int kClassButtonCount = 6;

    struct ClassButton {
        gui::Control *control {nullptr};
        glm::ivec2 center {0};
        /** The button's 3D view, sized with the button about its own centre. */
        gui::Control *view {nullptr};
        glm::ivec2 viewCenter {0};
        /** How far the button and its view are enlarged, from 0 to 1. */
        float enlargement {0.0f};
        Character character;
        /**
         * The creature the view shows, kept while the view shows its model,
         * which tells it of its animations' events.
         */
        std::shared_ptr<Creature> creature;
        IdleCycle idle {newCharacterIdle()};
    };

    struct Controls {
        std::shared_ptr<gui::Label> THREE_D_MODEL1;
        std::shared_ptr<gui::Label> THREE_D_MODEL2;
        std::shared_ptr<gui::Label> THREE_D_MODEL3;
        std::shared_ptr<gui::Label> THREE_D_MODEL4;
        std::shared_ptr<gui::Label> THREE_D_MODEL5;
        std::shared_ptr<gui::Label> THREE_D_MODEL6;
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_SEL1;
        std::shared_ptr<gui::Button> BTN_SEL2;
        std::shared_ptr<gui::Button> BTN_SEL3;
        std::shared_ptr<gui::Button> BTN_SEL4;
        std::shared_ptr<gui::Button> BTN_SEL5;
        std::shared_ptr<gui::Button> BTN_SEL6;
        std::shared_ptr<gui::Label> LBL_CHAR_GEN;
        std::shared_ptr<gui::Label> LBL_CLASS;
        std::shared_ptr<gui::Label> LBL_DESC;
        std::shared_ptr<gui::Label> LBL_INSTRUCTION;
    };

    Controls _controls;

    CharacterGeneration &_charGen;

    glm::ivec2 _defaultButtonSize {0};
    glm::ivec2 _enlargedButtonSize {0};
    glm::ivec2 _defaultViewSize {0};
    glm::ivec2 _enlargedViewSize {0};
    std::array<ClassButton, kClassButtonCount> _classButtons;
    /** The button last chosen since the buttons were given new characters. */
    std::optional<int> _selectedButton;

    void onGUILoaded() override;

    void bindControls() {
        _controls.THREE_D_MODEL1 = findControl<gui::Label>("3D_MODEL1");
        _controls.THREE_D_MODEL2 = findControl<gui::Label>("3D_MODEL2");
        _controls.THREE_D_MODEL3 = findControl<gui::Label>("3D_MODEL3");
        _controls.THREE_D_MODEL4 = findControl<gui::Label>("3D_MODEL4");
        _controls.THREE_D_MODEL5 = findControl<gui::Label>("3D_MODEL5");
        _controls.THREE_D_MODEL6 = findControl<gui::Label>("3D_MODEL6");
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_SEL1 = findControl<gui::Button>("BTN_SEL1");
        _controls.BTN_SEL2 = findControl<gui::Button>("BTN_SEL2");
        _controls.BTN_SEL3 = findControl<gui::Button>("BTN_SEL3");
        _controls.BTN_SEL4 = findControl<gui::Button>("BTN_SEL4");
        _controls.BTN_SEL5 = findControl<gui::Button>("BTN_SEL5");
        _controls.BTN_SEL6 = findControl<gui::Button>("BTN_SEL6");
        _controls.LBL_CHAR_GEN = findControl<gui::Label>("LBL_CHAR_GEN");
        _controls.LBL_CLASS = findControl<gui::Label>("LBL_CLASS");
        _controls.LBL_DESC = findControl<gui::Label>("LBL_DESC");
        _controls.LBL_INSTRUCTION = findControl<gui::Label>("LBL_INSTRUCTION");
    }

    void setupClassButton(int index, gui::Button &selButton, gui::Control &view);
    /**
     * Places the class buttons and their 3D views for the layout, as it is
     * laid out now and whenever it is laid out again.
     */
    void placeClassButtons();
    /** Shows the button's character in its 3D view, hung from the class views' light model. */
    void loadClassButtonModel(int index);
    /** The scene of the 3D view of class button \p index. */
    static std::string classViewSceneName(int index);

    void setButtonColors(gui::Control &control);
    /**
     * Sizes the button and its 3D view, each about its own centre, as far
     * from the default size to the enlarged one as the button is enlarged.
     */
    void sizeClassButton(int index);

    void onClassButtonSelectionChanged(int index, bool selected);
};

} // namespace game

} // namespace reone
