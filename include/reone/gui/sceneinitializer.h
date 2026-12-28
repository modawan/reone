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

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "reone/graphics/options.h"

namespace reone {

namespace graphics {

class Context;
class MeshRegistry;
class ShaderRegistry;
class Textures;

} // namespace graphics

namespace resource {

class IModels;

} // namespace resource

namespace scene {

class ModelSceneNode;
class ISceneGraph;

} // namespace scene

namespace gui {

/** A 3D GUI view sees this many degrees between these clip planes. */
constexpr float kGUIViewAngle = 22.726f;
constexpr float kGUIViewClipNear = 0.1f;
constexpr float kGUIViewClipFar = 10000.0f;

/**
 * A new node of the room a 3D GUI view's model stands in, for
 * SceneInitializer::room; none when the room does not load.
 */
std::shared_ptr<scene::ModelSceneNode> newGUIRoom(scene::ISceneGraph &sceneGraph, resource::IModels &models);

class SceneInitializer {
public:
    SceneInitializer(scene::ISceneGraph &sceneGraph) :
        _sceneGraph(sceneGraph) {
    }

    void invoke();

    SceneInitializer &aspect(float aspect);
    SceneInitializer &depth(float zNear, float zFar);
    SceneInitializer &perspective(float verticalFov);
    SceneInitializer &prewarmEmitters();
    SceneInitializer &modelSupplier(const std::function<std::shared_ptr<scene::ModelSceneNode>(scene::ISceneGraph &)> &supplier);
    /** A room the model stands in, shown with it in the scene turned half round about the up axis. */
    SceneInitializer &room(std::shared_ptr<scene::ModelSceneNode> room);
    SceneInitializer &modelScale(float scale);
    SceneInitializer &modelOffset(glm::vec2 offset);
    SceneInitializer &cameraTransform(glm::mat4 transform);
    SceneInitializer &cameraFromModelNode(std::string nodeName);
    /**
     * Moves the camera by \p offset along the world axes from where its
     * node and transform place it, keeping their orientation, every time
     * they move.
     */
    SceneInitializer &cameraWorldOffset(glm::vec3 offset);
    SceneInitializer &ambientLightColor(glm::vec3 color);

private:
    scene::ISceneGraph &_sceneGraph;

    float _aspect {1.0f};
    float _zNear {graphics::kDefaultClipPlaneNear};
    float _zFar {graphics::kDefaultClipPlaneFar};
    std::optional<float> _perspectiveVerticalFov;
    bool _prewarmEmitters {false};
    std::function<std::shared_ptr<scene::ModelSceneNode>(scene::ISceneGraph &)> _modelSupplier;
    /** The room the model stands in; none unless one is given. */
    std::shared_ptr<scene::ModelSceneNode> _room;
    float _modelScale {1.0f};
    glm::vec2 _modelOffset {0.0f};
    glm::mat4 _cameraTransform {1.0f};
    std::string _cameraNodeName;
    glm::vec3 _cameraWorldOffset {0.0f};
    glm::vec3 _ambientLightColor {0.0f};
};

} // namespace gui

} // namespace reone
