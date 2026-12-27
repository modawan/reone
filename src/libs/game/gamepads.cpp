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

void Gamepads::handleAxisMotion(const input::GamepadAxisMotionEvent &event) {
    Pad &pad = _pads[event.which];
    switch (event.axis) {
    case input::GamepadAxis::LeftX:
        pad.left.x = event.value;
        break;
    case input::GamepadAxis::LeftY:
        pad.left.y = event.value;
        break;
    case input::GamepadAxis::RightX:
        pad.right.x = event.value;
        break;
    case input::GamepadAxis::RightY:
        pad.right.y = event.value;
        break;
    default:
        break;
    }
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
