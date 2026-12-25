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

void SceneNode::addChild(SceneNode &node) {
    node._parent = this;
    node.computeAbsoluteTransforms();
    _children.push_back(&node);
}

void SceneNode::computeAbsoluteTransforms() {
    if (_parent) {
        _absTransform = _parent->_absTransform * _localTransform;
    } else {
        _absTransform = _localTransform;
    }
    _absTransform[3] += glm::vec4(_worldOffset, 0.0f);
    _absTransformInvStale = true;

    for (auto &child : _children) {
        child->computeAbsoluteTransforms();
    }

    onAbsoluteTransformChanged();
}

void SceneNode::removeChild(SceneNode &node) {
    auto maybeChild = std::find(_children.begin(), _children.end(), &node);
    if (maybeChild == _children.end()) {
        return;
    }
    auto child = *maybeChild;
    child->_parent = nullptr;
    child->computeAbsoluteTransforms();
    _children.erase(maybeChild);
}

bool SceneNode::isAtOrBelow(const SceneNode &node) const {
    const SceneNode *at = this;
    while (at && at != &node) {
        at = at->_holder ? at->_holder : at->_parent;
    }
    return at != nullptr;
}

void SceneNode::forEachBelow(FunctionRef<void(SceneNode &)> visit) {
    for (auto *child : _children) {
        visit(*child);
        child->forEachBelow(visit);
    }
}

void SceneNode::forEachBelow(FunctionRef<void(const SceneNode &)> visit) const {
    for (const SceneNode *child : _children) {
        visit(*child);
        child->forEachBelow(visit);
    }
}

void SceneNode::update(float dt) {
    for (auto &child : _children) {
        child->update(dt);
    }
}

glm::vec3 SceneNode::origin() const {
    return glm::vec3(_absTransform[3]);
}

glm::vec2 SceneNode::origin2D() const {
    return glm::vec2(_absTransform[3]);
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

float SceneNode::getSquareDistanceTo2D(const glm::vec2 &point) const {
    return glm::distance2(origin2D(), point);
}

glm::vec3 SceneNode::getWorldCenterOfAABB() const {
    return _absTransform * glm::vec4(0.5f * (_aabb.min() + _aabb.max()), 1.0f);
}

void SceneNode::setLocalTransform(glm::mat4 transform) {
    _localTransform = std::move(transform);
    computeAbsoluteTransforms();
}

void SceneNode::setWorldOffset(glm::vec3 offset) {
    _worldOffset = std::move(offset);
    computeAbsoluteTransforms();
}

} // namespace scene

} // namespace reone
