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

#include "reone/game/game.h"
#include "reone/game/options.h"
#include "reone/input/event.h"

#include "../fixtures/engine.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

void reone::game::TestGameModule::followDeviceUse(Game &game, const input::Event &event) {
    game.followDeviceUse(event);
}

namespace {

struct DeviceUse : testing::Test {
    TestEngine engine;
    StubConsole console;
    std::unique_ptr<Game> game;

    void SetUp() override {
        engine.init();
        game = std::make_unique<Game>(GameID::KotOR, "", engine.options(), engine.services(), console);
        game->setControllerConnected(true);
    }

    void pressButton() {
        TestGameModule::followDeviceUse(*game, input::Event::newGamepadButtonDown(input::GamepadButtonEvent {1, true, input::GamepadButton::South}));
    }

    void tiltStick(int16_t value) {
        TestGameModule::followDeviceUse(*game, input::Event::newGamepadAxisMotion(input::GamepadAxisMotionEvent {1, value, input::GamepadAxis::LeftX}));
    }

    void pressKey(input::KeyCode key = input::KeyCode::W) {
        TestGameModule::followDeviceUse(*game, input::Event::newKeyDown(input::KeyEvent {true, key, 0, false}));
    }

    // The mouse is now \p x to the right of where the pointer started.
    void moveMouse(int x) {
        const auto start = game->pointerPosition();
        TestGameModule::followDeviceUse(*game, input::Event::newMouseMotion(input::MouseMotionEvent {start.x + x, start.y, 0.0f, 0.0f}));
    }
};

} // namespace

TEST_F(DeviceUse, a_controller_is_in_use_from_its_first_press_until_the_mouse_or_a_key_is) {
    EXPECT_FALSE(game->isControllerInUse()) << "one that is only connected";

    pressButton();
    EXPECT_TRUE(game->isControllerInUse());
    EXPECT_TRUE(game->isPointerIdle());
    moveMouse(10);
    EXPECT_FALSE(game->isControllerInUse());
    EXPECT_FALSE(game->isPointerIdle());

    tiltStick(4000);
    EXPECT_FALSE(game->isControllerInUse()) << "a worn stick";
    tiltStick(20000);
    EXPECT_TRUE(game->isControllerInUse());
    pressKey(input::KeyCode::PrintScreen);
    EXPECT_TRUE(game->isControllerInUse()) << "a key for the system";
    pressKey();
    EXPECT_FALSE(game->isControllerInUse());

    pressButton();
    game->setControllerConnected(false);
    EXPECT_FALSE(game->isControllerInUse());
}

TEST_F(DeviceUse, a_mouse_that_creeps_does_not_take_over_while_the_controller_is_used) {
    for (int x = 2; x <= 10; x += 2) {
        pressButton();
        moveMouse(x);
        EXPECT_TRUE(game->isControllerInUse()) << x;
    }
}

TEST_F(DeviceUse, the_screens_follow_the_device_unless_the_option_sets_them) {
    EXPECT_FALSE(game->usesControllerScreens());
    pressButton();
    EXPECT_TRUE(game->usesControllerScreens());

    engine.options().game.controllerScreens = ControllerScreens::Never;
    EXPECT_FALSE(game->usesControllerScreens());

    engine.options().game.controllerScreens = ControllerScreens::Always;
    pressKey();
    EXPECT_TRUE(game->usesControllerScreens());
}
