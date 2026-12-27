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

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "reone/game/gamepads.h"
#include "reone/input/event.h"

using namespace reone;
using namespace reone::game;

namespace {

constexpr float kTolerance = 0.001f;

using Changes = std::vector<std::pair<input::KeyCode, bool>>;

Changes changesOf(Gamepads &gamepads, const input::Event &event) {
    Changes changes;
    for (const auto &change : gamepads.handle(event)) {
        changes.emplace_back(change.key, change.pressed);
    }
    return changes;
}

// An axis of a controller moved to \p value, from -1 to 1.
Changes move(Gamepads &gamepads, input::GamepadAxis axis, float value, uint32_t which = 1) {
    return changesOf(gamepads, input::Event::newGamepadAxisMotion(input::GamepadAxisMotionEvent {which, static_cast<int16_t>(std::lround(value * 32767.0f)), axis}));
}

Changes press(Gamepads &gamepads, input::GamepadButton button, uint32_t which = 1) {
    return changesOf(gamepads, input::Event::newGamepadButtonDown(input::GamepadButtonEvent {which, true, button}));
}

Changes release(Gamepads &gamepads, input::GamepadButton button, uint32_t which = 1) {
    return changesOf(gamepads, input::Event::newGamepadButtonUp(input::GamepadButtonEvent {which, false, button}));
}

} // namespace

TEST(Gamepads, a_stick_is_at_rest_inside_a_circle_and_runs_from_nothing_to_full_past_it) {
    Gamepads gamepads;

    move(gamepads, input::GamepadAxis::LeftX, 0.23f);
    EXPECT_EQ(glm::vec2(0.0f), gamepads.leftStick());

    // Neither way is past the dead zone by itself, but the tilt is.
    move(gamepads, input::GamepadAxis::LeftX, 0.2f);
    move(gamepads, input::GamepadAxis::LeftY, 0.2f);
    EXPECT_GT(gamepads.leftStick().x, 0.0f);
    EXPECT_LT(gamepads.leftStick().y, 0.0f) << "a controller's down is back";

    move(gamepads, input::GamepadAxis::LeftY, 0.0f);
    move(gamepads, input::GamepadAxis::LeftX, 0.62f);
    EXPECT_NEAR(0.5f, gamepads.leftStick().x, kTolerance);
    move(gamepads, input::GamepadAxis::LeftX, 1.0f);
    EXPECT_NEAR(1.0f, gamepads.leftStick().x, kTolerance);
    EXPECT_EQ(glm::vec2(0.0f), gamepads.rightStick());
}

TEST(Gamepads, the_sticks_of_several_controllers_add_up_to_no_more_than_full) {
    Gamepads gamepads;

    move(gamepads, input::GamepadAxis::LeftX, 1.0f, 1);
    move(gamepads, input::GamepadAxis::LeftX, 1.0f, 2);
    EXPECT_NEAR(1.0f, gamepads.leftStick().x, kTolerance);

    move(gamepads, input::GamepadAxis::LeftX, -1.0f, 2);
    EXPECT_NEAR(0.0f, gamepads.leftStick().x, kTolerance);
}

TEST(Gamepads, a_trigger_presses_past_half_way_and_lets_go_well_back) {
    Gamepads gamepads;
    const Changes pressed {{input::KeyCode::GamepadRightTrigger, true}};
    const Changes released {{input::KeyCode::GamepadRightTrigger, false}};

    EXPECT_EQ(Changes(), move(gamepads, input::GamepadAxis::RightTrigger, 0.55f));
    EXPECT_EQ(pressed, move(gamepads, input::GamepadAxis::RightTrigger, 0.65f));
    EXPECT_EQ(Changes(), move(gamepads, input::GamepadAxis::RightTrigger, 0.45f));
    EXPECT_EQ(released, move(gamepads, input::GamepadAxis::RightTrigger, 0.35f));
    EXPECT_EQ(Changes(), move(gamepads, input::GamepadAxis::RightTrigger, 0.55f));
}

TEST(Gamepads, a_stick_flung_over_lets_one_key_go_and_presses_the_other) {
    Gamepads gamepads;
    const Changes left {{input::KeyCode::GamepadLeftStickLeft, true}};
    const Changes right {{input::KeyCode::GamepadLeftStickLeft, false}, {input::KeyCode::GamepadLeftStickRight, true}};

    EXPECT_EQ(left, move(gamepads, input::GamepadAxis::LeftX, -1.0f));
    EXPECT_EQ(right, move(gamepads, input::GamepadAxis::LeftX, 1.0f));
}

TEST(Gamepads, a_button_held_on_two_controllers_is_let_go_with_the_last) {
    Gamepads gamepads;
    const Changes pressed {{input::KeyCode::GamepadSouth, true}};
    const Changes released {{input::KeyCode::GamepadSouth, false}};

    EXPECT_EQ(pressed, press(gamepads, input::GamepadButton::South, 1));
    EXPECT_EQ(Changes(), press(gamepads, input::GamepadButton::South, 2));
    EXPECT_EQ(Changes(), release(gamepads, input::GamepadButton::South, 1));
    EXPECT_EQ(released, release(gamepads, input::GamepadButton::South, 2));
}
