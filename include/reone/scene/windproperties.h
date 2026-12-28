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

namespace reone {

namespace scene {

/** The wind differs over squares of a metre, and repeats after this many each way. */
constexpr int kNumWindCells = 4;

/** The square of the wind that a coordinate falls in. */
inline int windCell(float coordinate) {
    return glm::abs(static_cast<int>(coordinate)) % kNumWindCells;
}

struct WindProperties {
    glm::vec3 velocity {0.0f};
    /** How far, in radians, gusts turn the wind either way round the vertical. */
    float yawDeviation {0.0f};
    /** How far, in radians, gusts tilt the wind either way. */
    float pitchDeviation {0.0f};
};

} // namespace scene

} // namespace reone
