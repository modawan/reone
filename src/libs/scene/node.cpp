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

#include "reone/scene/node.h"

#include "reone/scene/node/model.h"

namespace reone {

namespace scene {

glm::mat4 SceneNode::absoluteTransform() const {
    if (_leftAt) {
        return *_leftAt;
    }
    glm::mat4 transform {_localTransform};
    if (_holder) {
        transform = (_heldAt ? _holder->nodeTransform(*_heldAt) : _holder->absoluteTransform()) * transform;
    }
    transform[3] += glm::vec4(_worldOffset, 0.0f);
    return transform;
}

glm::mat4 SceneNode::absoluteTransformInverse() const {
    // What it hangs from can move without telling it, so this one is not kept.
    if (_holder) {
        return glm::affineInverse(absoluteTransform());
    }
    if (!_standingInverse) {
        _standingInverse = glm::affineInverse(absoluteTransform());
    }
    return *_standingInverse;
}

bool SceneNode::isAtOrBelow(const SceneNode &node) const {
    const SceneNode *at = this;
    while (at && at != &node) {
        at = at->_holder;
    }
    return at != nullptr;
}

glm::vec3 SceneNode::origin() const {
    return glm::vec3(absoluteTransform()[3]);
}

float SceneNode::getDistanceTo(const glm::vec3 &point) const {
    return glm::distance(origin(), point);
}

float SceneNode::getDistanceTo(const SceneNode &other) const {
    return glm::distance(origin(), other.origin());
}

float SceneNode::getSquareDistanceTo(const glm::vec3 &point) const {
    return glm::distance2(origin(), point);
}

float SceneNode::getSquareDistanceTo(const SceneNode &other) const {
    return glm::distance2(origin(), other.origin());
}

glm::vec3 SceneNode::getWorldCenterOfAABB() const {
    return absoluteTransform() * glm::vec4(_aabb.centre(), 1.0f);
}

void SceneNode::setLocalTransform(glm::mat4 transform) {
    _localTransform = std::move(transform);
    placeChanged();
}

void SceneNode::setWorldOffset(glm::vec3 offset) {
    _worldOffset = std::move(offset);
    placeChanged();
}

} // namespace scene

} // namespace reone
