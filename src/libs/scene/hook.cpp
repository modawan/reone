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

#include "reone/scene/hook.h"

#include <cassert>
#include <utility>

#include "reone/scene/node/model.h"

namespace reone {

namespace scene {

Hook::Hook(std::weak_ptr<ModelSceneNode> owner, std::weak_ptr<const graphics::Model> model, uint32_t index) :
    _owner(std::move(owner)),
    _model(std::move(model)),
    _index(index) {
}

ModelNodeSceneNode *Hook::node() const {
    auto owner = _owner.lock();
    return owner && _model.lock().get() == &owner->model() ? owner->getNodeByIndex(_index) : nullptr;
}

glm::vec3 Hook::origin() const {
    return glm::vec3(transform()[3]);
}

glm::mat4 Hook::transform() const {
    const auto *hook = node();
    assert(hook && "a hook that is gone has no place");
    return hook->absoluteTransform();
}

} // namespace scene

} // namespace reone
