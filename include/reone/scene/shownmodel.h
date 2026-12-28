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

#include <memory>

#include <glm/mat4x4.hpp>

namespace reone {

namespace graphics {

class Model;

}

namespace scene {

class Hook;
class ISceneGraph;
class ModelSceneNode;

/**
 * A model that code shows in a scene for as long as it keeps this: an effect
 * on a body, say, or a bolt in flight. It hangs on a hook, and goes and turns
 * with it, or it stands on its own. It leaves the scene when this goes, which
 * has to be before the scene does.
 */
class ShownModel {
public:
    /** Shows nothing. */
    ShownModel() = default;
    /** Hangs \p model on \p hook. It shows nothing without a model, or when the hook is gone. */
    ShownModel(std::shared_ptr<graphics::Model> model, const Hook &hook);
    /** Stands \p model in \p scene. It shows nothing without a model. */
    ShownModel(std::shared_ptr<graphics::Model> model, ISceneGraph &scene, const glm::mat4 &transform);
    /** Takes over a model that already stands in its scene. */
    explicit ShownModel(std::shared_ptr<ModelSceneNode> standing);
    ~ShownModel() { takeOff(); }

    ShownModel(ShownModel &&other) noexcept = default;
    ShownModel &operator=(ShownModel &&other) noexcept;

    explicit operator bool() const { return _node != nullptr; }
    ModelSceneNode *operator->() const { return _node.get(); }
    ModelSceneNode &operator*() const { return *_node; }

    /** Whether it hangs on a hook. */
    bool isHanging() const;

    /**
     * Hangs the model, which there must be, on \p hook, placed on it by its
     * own transform. When the hook is gone it is only taken off.
     */
    void hangOn(const Hook &hook);
    /** Stands the model, which there must be, at \p transform. One that stands already is moved by setting its transform. */
    void standAt(glm::mat4 transform);
    /** Takes it out of the scene. Its clip stops where it is, and goes on once it is shown again. */
    void takeOff();

private:
    std::shared_ptr<ModelSceneNode> _node;
};

} // namespace scene

} // namespace reone
