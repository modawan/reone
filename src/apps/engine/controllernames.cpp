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

#include "controllernames.h"

namespace reone {

namespace {

/** The names of the buttons that carry no letter or shape. */
struct MakerNames {
    const char *back;
    const char *start;
    const char *leftStick;
    const char *rightStick;
    const char *leftShoulder;
    const char *rightShoulder;
    const char *leftTrigger;
    const char *rightTrigger;
};

} // namespace

static MakerNames makerNames(SDL_GamepadType type) {
    switch (type) {
    case SDL_GAMEPAD_TYPE_XBOXONE:
        return {"View", "Menu", "LS", "RS", "LB", "RB", "LT", "RT"};
    case SDL_GAMEPAD_TYPE_PS3:
        return {"Select", "Start", "L3", "R3", "L1", "R1", "L2", "R2"};
    case SDL_GAMEPAD_TYPE_PS4:
        return {"Share", "Options", "L3", "R3", "L1", "R1", "L2", "R2"};
    case SDL_GAMEPAD_TYPE_PS5:
        return {"Create", "Options", "L3", "R3", "L1", "R1", "L2", "R2"};
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return {"-", "+", "LS", "RS", "L", "R", "ZL", "ZR"};
    default:
        return {"Back", "Start", "LS", "RS", "LB", "RB", "LT", "RT"};
    }
}

// A button whose label SDL does not know is called as it is on most.
static const char *faceName(SDL_Gamepad &gamepad, SDL_GamepadButton button, const char *otherwise) {
    switch (SDL_GetGamepadButtonLabel(&gamepad, button)) {
    case SDL_GAMEPAD_BUTTON_LABEL_A:
        return "A";
    case SDL_GAMEPAD_BUTTON_LABEL_B:
        return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X:
        return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y:
        return "Y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
        return "Cross";
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
        return "Circle";
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:
        return "Square";
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
        return "Triangle";
    default:
        return otherwise;
    }
}

std::map<input::KeyCode, std::string> controllerButtonNames(SDL_Gamepad &gamepad) {
    const MakerNames names = makerNames(SDL_GetGamepadType(&gamepad));
    return {
        {input::KeyCode::GamepadSouth, faceName(gamepad, SDL_GAMEPAD_BUTTON_SOUTH, "A")},
        {input::KeyCode::GamepadEast, faceName(gamepad, SDL_GAMEPAD_BUTTON_EAST, "B")},
        {input::KeyCode::GamepadWest, faceName(gamepad, SDL_GAMEPAD_BUTTON_WEST, "X")},
        {input::KeyCode::GamepadNorth, faceName(gamepad, SDL_GAMEPAD_BUTTON_NORTH, "Y")},
        {input::KeyCode::GamepadBack, names.back},
        {input::KeyCode::GamepadStart, names.start},
        {input::KeyCode::GamepadLeftStick, names.leftStick},
        {input::KeyCode::GamepadRightStick, names.rightStick},
        {input::KeyCode::GamepadLeftShoulder, names.leftShoulder},
        {input::KeyCode::GamepadRightShoulder, names.rightShoulder},
        {input::KeyCode::GamepadDPadUp, "D-Pad Up"},
        {input::KeyCode::GamepadDPadDown, "D-Pad Down"},
        {input::KeyCode::GamepadDPadLeft, "D-Pad Left"},
        {input::KeyCode::GamepadDPadRight, "D-Pad Right"},
        {input::KeyCode::GamepadLeftTrigger, names.leftTrigger},
        {input::KeyCode::GamepadRightTrigger, names.rightTrigger}};
}

} // namespace reone
