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

#include "reone/scene/shownmodel.h"

#include <cassert>
#include <utility>

#include "reone/scene/graph.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/model.h"

namespace reone {

namespace scene {

ShownModel::ShownModel(std::shared_ptr<graphics::Model> model, const Hook &hook) {
    if (!model || !hook) {
        return;
    }
    _node = hook.node()->graph().newModel(std::move(model), ModelUsage::Projectile);
    hangOn(hook);
}

ShownModel::ShownModel(std::shared_ptr<graphics::Model> model, ISceneGraph &scene, const glm::mat4 &transform) {
    if (!model) {
        return;
    }
    _node = scene.newModel(std::move(model), ModelUsage::Projectile);
    standAt(transform);
}

ShownModel::ShownModel(std::shared_ptr<ModelSceneNode> standing) :
    _node(std::move(standing)) {
}

ShownModel &ShownModel::operator=(ShownModel &&other) noexcept {
    if (this != &other) {
        takeOff();
        _node = std::move(other._node);
    }
    return *this;
}

bool ShownModel::isHanging() const {
    return _node && _node->isHanging();
}

void ShownModel::hangOn(const Hook &hook) {
    assert(_node && "there is no model to hang");
    takeOff();
    if (auto *node = hook.node()) {
        hook._owner.lock()->hang(*node, _node);
    }
}

void ShownModel::standAt(glm::mat4 transform) {
    assert(_node && "there is no model to stand");
    takeOff();
    _node->setLocalTransform(transform);
    _node->graph().addRoot(_node);
}

void ShownModel::takeOff() {
    if (!_node) {
        return;
    }
    if (auto *holder = _node->holder()) {
        holder->detach(*_node);
    } else {
        _node->graph().removeRoot(*_node);
    }
}

} // namespace scene

} // namespace reone
