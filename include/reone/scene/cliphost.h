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

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "reone/graphics/types.h"

namespace reone {

namespace scene {

/** The clip event that bursts a model's explosion emitters. */
inline constexpr std::string_view kDetonateEvent {"detonate"};

/** The values that clips key on a part of a model besides its transform, by their controllers. */
struct AnimatedKeys {
    std::span<const graphics::ControllerType> floats;
    std::span<const graphics::ControllerType> vectors;
};

/** The model that a ClipPlayer plays its clips on. It hears what the clips reach, and has the parts whose values they key. A part goes by the index of its node (ModelNode::index). */
class IClipHost {
public:
    virtual ~IClipHost() = default;

    /** Hears that a clip has passed an event. */
    virtual void onClipEvent(const std::string &name) = 0;
    /** Hears that a clip has begun its next round. It is of the node called \p root and of those below it. */
    virtual void onClipLooped(const std::string &root) = 0;

    /** What clips key at a node: nothing at one without a part. */
    virtual AnimatedKeys animatedKeys(uint32_t node) const = 0;
    /** The value of a part, a single number in the first of the three. */
    virtual glm::vec3 animatedValue(uint32_t node, graphics::ControllerType type) const = 0;
    virtual void setAnimatedValue(uint32_t node, graphics::ControllerType type, const glm::vec3 &value) = 0;
};

} // namespace scene

} // namespace reone
