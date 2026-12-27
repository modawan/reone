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

#include "reone/game/gamepads.h"

#include <algorithm>

#include <glm/geometric.hpp>

namespace reone {

namespace game {

// A stick tilted no more than this share of the way counts as at rest. The
// dead zone is a circle, so that a stick acts alike every way.
static constexpr float kStickDeadZone = 0.24f;

// A stick's tilt past its dead zone, its second axis turned to point up.
static glm::vec2 tiltPastDeadZone(const glm::vec2 &stick) {
    const float tilt = glm::length(stick);
    if (tilt <= kStickDeadZone) {
        return glm::vec2(0.0f);
    }
    const float share = (std::min(tilt, 1.0f) - kStickDeadZone) / (1.0f - kStickDeadZone);
    return glm::vec2(stick.x, -stick.y) * (share / tilt);
}

static glm::vec2 noLongerThanFull(const glm::vec2 &tilt) {
    const float length = glm::length(tilt);
    return length > 1.0f ? tilt / length : tilt;
}

// A trigger, or a stick to one side, makes its key once it is pushed more than
// half of the way, and lets it go only once it is well back, so that one held
// about there does not flicker.
static constexpr float kPushPress = 0.6f;
static constexpr float kPushRelease = 0.4f;

bool Gamepads::isHeld(input::KeyCode key) const {
    return std::any_of(_pads.begin(), _pads.end(), [key](const auto &pad) { return pad.second.held.count(key) > 0; });
}

void Gamepads::setHeld(Pad &pad, input::KeyCode key, bool held, std::vector<KeyChange> &changes) {
    const bool before = isHeld(key);
    if (held) {
        pad.held.insert(key);
    } else {
        pad.held.erase(key);
    }
    if (isHeld(key) != before) {
        changes.push_back({key, held});
    }
}

void Gamepads::setPushed(Pad &pad, input::KeyCode key, float amount, std::vector<KeyChange> &changes) {
    const bool held = pad.held.count(key) > 0;
    setHeld(pad, key, held ? amount > kPushRelease : amount > kPushPress, changes);
}

void Gamepads::moveAxis(Pad &pad, const input::GamepadAxisMotionEvent &event, std::vector<KeyChange> &changes) {
    switch (event.axis) {
    case input::GamepadAxis::LeftX:
        pad.left.x = event.value;
        setPushed(pad, input::KeyCode::GamepadLeftStickLeft, -event.value, changes);
        setPushed(pad, input::KeyCode::GamepadLeftStickRight, event.value, changes);
        break;
    case input::GamepadAxis::LeftY:
        pad.left.y = event.value;
        setPushed(pad, input::KeyCode::GamepadLeftStickUp, -event.value, changes);
        setPushed(pad, input::KeyCode::GamepadLeftStickDown, event.value, changes);
        break;
    case input::GamepadAxis::RightX:
        pad.right.x = event.value;
        break;
    case input::GamepadAxis::RightY:
        pad.right.y = event.value;
        setPushed(pad, input::KeyCode::GamepadRightStickUp, -event.value, changes);
        setPushed(pad, input::KeyCode::GamepadRightStickDown, event.value, changes);
        break;
    case input::GamepadAxis::LeftTrigger:
        setPushed(pad, input::KeyCode::GamepadLeftTrigger, event.value, changes);
        break;
    case input::GamepadAxis::RightTrigger:
        setPushed(pad, input::KeyCode::GamepadRightTrigger, event.value, changes);
        break;
    default:
        break;
    }
}

std::vector<Gamepads::KeyChange> Gamepads::handle(const input::Event &event) {
    std::vector<KeyChange> changes;
    switch (event.type) {
    case input::EventType::GamepadAxisMotion:
        moveAxis(_pads[event.gamepadAxisMotion.which], event.gamepadAxisMotion, changes);
        break;
    case input::EventType::GamepadButtonDown:
    case input::EventType::GamepadButtonUp: {
        const auto button = event.gamepadButton.button;
        if (button >= input::GamepadButton::South && button <= input::GamepadButton::DPadRight) {
            const auto key = static_cast<input::KeyCode>(static_cast<int>(input::KeyCode::GamepadSouth) + static_cast<int>(button));
            setHeld(_pads[event.gamepadButton.which], key, event.type == input::EventType::GamepadButtonDown, changes);
        }
        break;
    }
    default:
        break;
    }
    return changes;
}

glm::vec2 Gamepads::tiltOf(glm::vec2 Pad::*stick) const {
    glm::vec2 tilt(0.0f);
    for (const auto &[id, pad] : _pads) {
        tilt += tiltPastDeadZone(pad.*stick);
    }
    return noLongerThanFull(tilt);
}

glm::vec2 Gamepads::leftStick() const {
    return tiltOf(&Pad::left);
}

glm::vec2 Gamepads::rightStick() const {
    return tiltOf(&Pad::right);
}

} // namespace game

} // namespace reone
