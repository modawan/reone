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

#pragma once

#include <cstdint>
#include <map>

#include <boost/noncopyable.hpp>
#include <glm/vec2.hpp>

#include "reone/input/event.h"

namespace reone {

namespace game {

/**
 * Where the controllers' sticks stand. It is told of every move of theirs,
 * whatever screen takes the input, so that a stick let go in a menu is at rest
 * on the way out. The sticks of several controllers add up.
 */
class Gamepads : boost::noncopyable {
public:
    void handleAxisMotion(const input::GamepadAxisMotionEvent &event);

    /**
     * The left sticks' tilt: across, then ahead, no longer than 1. A stick
     * tilted less than about a quarter of the way is at rest, and from there on
     * its tilt runs from nothing to full.
     */
    glm::vec2 leftStick() const;
    /** The right sticks' tilt: across, then up; see leftStick. */
    glm::vec2 rightStick() const;

private:
    struct Pad {
        /** As the controller gives them: across, then down, each from -1 to 1. */
        glm::vec2 left {0.0f};
        glm::vec2 right {0.0f};
    };

    /** By the controllers' ids. */
    std::map<uint32_t, Pad> _pads;

    glm::vec2 tiltOf(glm::vec2 Pad::*stick) const;
};

} // namespace game

} // namespace reone
