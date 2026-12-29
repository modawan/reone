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

#include <optional>

namespace reone {

namespace scene {

struct NodePose;

/** A bone turned toward a point in the world, or on its way back from one. ModelSceneNode::beginLookAt says how it goes. */
class LookAt {
public:
    static constexpr float kSeconds {0.25f}; /**< the time constant of a turn, unless another is asked for */

    /**
     * Starts from \p rotation, the turn the bone has on its parent, and turns
     * with a time constant of \p seconds. The arcs are in degrees.
     */
    LookAt(float arcH, float arcV, bool returnViaRest, float seconds, const glm::quat &rotation, const glm::vec3 &point);

    bool isReturning() const { return _returning; }
    /** Whether the bone has been let go of. */
    bool isOver() const { return _over; }

    /** Moves the point, unless the bone is on its way back. */
    void aim(const glm::vec3 &point);
    /** Has the bone go back. */
    void release();

    /**
     * Turns the bone on by \p dt seconds. \p shown is how the clips have it on
     * its parent, which stands at \p parent in the world. Gives how the bone is
     * posed with the look.
     */
    NodePose turn(float dt, const NodePose &shown, const glm::mat4 &parent);
    /** How the bone is posed as it was last turned. */
    NodePose held(const NodePose &shown) const;

private:
    float _arcH;
    float _arcV;
    bool _returnViaRest;
    float _seconds;
    glm::quat _rotation;
    glm::vec3 _point;
    bool _returning {false};
    bool _over {false};
    float _returnTime {0.0f};
    glm::quat _returnFrom {1.0f, 0.0f, 0.0f, 0.0f};
    std::optional<glm::mat4> _hungAt; /**< where the parent stood as the bone was last turned */

    /** The turn that has the bone on the point, and how far to the side of its arc the point is, in degrees. */
    struct Aim {
        glm::quat rotation;
        float beyond;
    };
    std::optional<Aim> aimFrom(const glm::mat4 &parent, const NodePose &shown) const;
};

} // namespace scene

} // namespace reone
