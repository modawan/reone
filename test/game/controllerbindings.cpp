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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "reone/game/game.h"
#include "reone/game/types.h"
#include "reone/input/event.h"
#include "reone/resource/2da.h"

#include "../fixtures/engine.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

using testing::Return;

void reone::game::TestGameModule::initInputEvents(Game &game) {
    game.initInputEvents();
}

namespace {

// A button's number in the configuration, from 1 for South.
int numberOf(input::KeyCode button) {
    return static_cast<int>(button) - static_cast<int>(input::KeyCode::GamepadSouth) + 1;
}

// The rows of the default action, the pause, and firing and pausing in the
// minigames, and one that is not the player's to change.
struct ControllerBindings : testing::Test {
    TestEngine engine;
    StubConsole console;
    std::unique_ptr<Game> game;

    void SetUp() override {
        engine.init();
        std::shared_ptr<TwoDA> keymap(
            TwoDA::Builder()
                .columns({"icpc", "icminigame", "forcedisplay"})
                .row("action206", {"1", "0", "1"})
                .row("action217", {"0", "1", "0"})
                .row("action239", {"1", "0", "0"})
                .row("action241", {"1", "0", "0"})
                .row("action253", {"0", "1", "0"})
                .build());
        std::shared_ptr<TwoDA> keys(TwoDA::Builder().columns({"keyname"}).build());
        EXPECT_CALL(engine.resourceModule().twoDas(), get(testing::_)).Times(testing::AnyNumber());
        EXPECT_CALL(engine.resourceModule().twoDas(), get(std::string("keymap"))).WillRepeatedly(Return(keymap));
        EXPECT_CALL(engine.resourceModule().twoDas(), get(std::string("bindablekeys"))).WillRepeatedly(Return(keys));
        EXPECT_CALL(engine.resourceModule().strings(), language()).WillRepeatedly(Return(Language::English));
        game = std::make_unique<Game>(GameID::KotOR, "", engine.options(), engine.services(), console);
    }

    void bind(const std::string &row, int number) {
        engine.options().game.controllerMapping.keys[row] = number;
        TestGameModule::initInputEvents(*game);
    }
};

} // namespace

TEST_F(ControllerBindings, a_row_has_its_own_button_until_the_player_gives_it_another) {
    TestGameModule::initInputEvents(*game);
    EXPECT_EQ(input::KeyCode::GamepadSouth, game->keymapRowButton("action239"));
    EXPECT_EQ(input::KeyCode::GamepadLeftShoulder, game->keymapRowButton("action241"));

    bind("action241", numberOf(input::KeyCode::GamepadRightStick));
    EXPECT_EQ(input::KeyCode::GamepadRightStick, game->keymapRowButton("action241"));
    EXPECT_EQ(input::KeyCode::GamepadRightStick, game->controllerButtonOf(InputEvents::pause));
    EXPECT_EQ(input::KeyCode::GamepadSouth, game->keymapRowButton("action239"));

    bind("action241", 0);
    EXPECT_FALSE(game->keymapRowButton("action241"));
    EXPECT_FALSE(game->controllerButtonOf(InputEvents::pause));
}

TEST_F(ControllerBindings, a_row_keeps_its_button_when_the_configuration_names_one_it_cannot_take) {
    for (int number : {-1, 1000, numberOf(input::KeyCode::GamepadStart)}) {
        bind("action241", number);
        EXPECT_EQ(input::KeyCode::GamepadLeftShoulder, game->keymapRowButton("action241")) << number;
    }
    // This row always shows its own.
    bind("action206", numberOf(input::KeyCode::GamepadBack));
    EXPECT_EQ(input::KeyCode::GamepadRightShoulder, game->keymapRowButton("action206"));
}

TEST(ControllerButtons, start_opens_the_menu_alone_and_the_pad_keeps_to_the_menus_there) {
    const int play = 1;
    const int minigames = 2;
    const int menus = 4;

    EXPECT_FALSE(Game::isBindableButton(input::KeyCode::GamepadStart, play | minigames | menus));
    EXPECT_TRUE(Game::isBindableButton(input::KeyCode::GamepadSouth, play));
    EXPECT_FALSE(Game::isBindableButton(input::KeyCode::GamepadSouth, menus));
    EXPECT_TRUE(Game::isBindableButton(input::KeyCode::GamepadLeftTrigger, menus));
    EXPECT_FALSE(Game::isBindableButton(input::KeyCode::GamepadBack, minigames)) << "it gives up a race";
}
