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

struct AnimationProperties {
    int flags {0};
    float speed {1.0f};
    /**
     * None for the playing model's scale for the animation
     * (graphics::Model::animationScaleFor). A clip of another model carries
     * the scale of the chain it was taken from, which the playing model
     * cannot give.
     */
    std::optional<float> scale;
    float duration {-1.0f}; /**< -1.0 is infinity */
    float startTime {0.0f}; /**< where a new channel starts; one already playing goes on from where it is */

    bool operator==(const AnimationProperties &other) const {
        return flags == other.flags &&
               speed == other.speed &&
               scale == other.scale;
    }

    static AnimationProperties fromFlags(int flags) {
        AnimationProperties properties;
        properties.flags = flags;
        return properties;
    }
};

} // namespace scene

} // namespace reone
