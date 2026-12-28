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
#include <memory>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace reone {

namespace graphics {

class Model;

}

namespace scene {

class ModelSceneNode;

/**
 * A node of a shown model that code can keep, to read where it is as the model
 * moves: the hand of a body, say. It comes from ModelSceneNode::findHook. It is
 * gone once the model is, or once the model shows another
 * (ModelSceneNode::setModel), and then has to be found again.
 */
class Hook {
public:
    /** A hook that is gone. */
    Hook() = default;

    /** Whether the hook is there. Its place may only be read if it is. */
    explicit operator bool() const { return owner() != nullptr; }

    /** Where it is in the world. */
    glm::vec3 origin() const;
    /** Its place, turn and size in the world. */
    glm::mat4 transform() const;

private:
    friend class ModelSceneNode;
    friend class ShownModel;

    std::weak_ptr<ModelSceneNode> _owner;
    std::weak_ptr<const graphics::Model> _model; /**< what the owner showed when the hook was found */
    uint32_t _index {0};                         /**< the node's (ModelNode::index) */

    Hook(std::weak_ptr<ModelSceneNode> owner, std::weak_ptr<const graphics::Model> model, uint32_t index);

    /** The model it is a hook of, or null when the hook is gone. */
    std::shared_ptr<ModelSceneNode> owner() const;
};

} // namespace scene

} // namespace reone
