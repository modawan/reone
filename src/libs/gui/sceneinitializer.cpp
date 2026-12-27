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

#include "reone/gui/sceneinitializer.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "reone/resource/provider/models.h"
#include "reone/scene/graph.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"

using namespace reone::graphics;
using namespace reone::scene;

namespace reone {

namespace gui {

static constexpr char kGUIRoomModel[] = "gui3d_room";

std::shared_ptr<ModelSceneNode> newGUIRoom(ISceneGraph &sceneGraph, resource::IModels &models) {
    auto room = models.get(kGUIRoomModel);
    return room ? sceneGraph.newModel(room, ModelUsage::Room) : nullptr;
}

void SceneInitializer::invoke() {
    std::shared_ptr<ModelSceneNode> model(_modelSupplier(_sceneGraph));
    if (!model) {
        return;
    }

    _sceneGraph.clear();
    if (_room) {
        // The room stands turned half round about the up axis.
        _room->setLocalTransform(glm::rotate(glm::mat4 {1.0f}, glm::pi<float>(), glm::vec3 {0.0f, 0.0f, 1.0f}));
        _sceneGraph.addRoot(_room);
    }
    _sceneGraph.addRoot(model);
    _sceneGraph.setAmbientLightColor(_ambientLightColor);
    if (_prewarmEmitters) {
        model->prewarmEmitters();
    }

    std::shared_ptr<CameraSceneNode> cameraNode(_sceneGraph.newCamera());
    if (!cameraNode) {
        return;
    }
    if (_perspectiveVerticalFov) {
        cameraNode->setPerspectiveProjection(*_perspectiveVerticalFov, _aspect, _zNear, _zFar);
    } else {
        cameraNode->setOrthographicProjection(
            -_aspect * _modelScale + _modelOffset.x,
            _aspect * _modelScale + _modelOffset.x,
            -_modelScale + _modelOffset.y,
            _modelScale + _modelOffset.y,
            _zNear, _zFar);
    }

    if (_cameraNodeName.empty()) {
        cameraNode->setLocalTransform(_cameraTransform);
    } else if (model->findHook(_cameraNodeName)) {
        model->hang(_cameraNodeName, cameraNode);
        cameraNode->setLocalTransform(_cameraTransform);
    }
    cameraNode->setWorldOffset(_cameraWorldOffset);
    _sceneGraph.setActiveCamera(std::move(cameraNode));
}

SceneInitializer &SceneInitializer::aspect(float aspect) {
    _aspect = aspect;
    return *this;
}

SceneInitializer &SceneInitializer::depth(float zNear, float zFar) {
    _zNear = zNear;
    _zFar = zFar;
    return *this;
}

SceneInitializer &SceneInitializer::perspective(float verticalFov) {
    _perspectiveVerticalFov = verticalFov;
    return *this;
}

SceneInitializer &SceneInitializer::prewarmEmitters() {
    _prewarmEmitters = true;
    return *this;
}

SceneInitializer &SceneInitializer::modelSupplier(const std::function<std::shared_ptr<ModelSceneNode>(ISceneGraph &)> &supplier) {
    _modelSupplier = supplier;
    return *this;
}

SceneInitializer &SceneInitializer::room(std::shared_ptr<ModelSceneNode> room) {
    _room = std::move(room);
    return *this;
}

SceneInitializer &SceneInitializer::modelScale(float scale) {
    _modelScale = scale;
    return *this;
}

SceneInitializer &SceneInitializer::modelOffset(glm::vec2 offset) {
    _modelOffset = std::move(offset);
    return *this;
}

SceneInitializer &SceneInitializer::cameraTransform(glm::mat4 transform) {
    _cameraTransform = std::move(transform);
    return *this;
}

SceneInitializer &SceneInitializer::cameraFromModelNode(std::string nodeName) {
    _cameraNodeName = std::move(nodeName);
    return *this;
}

SceneInitializer &SceneInitializer::cameraWorldOffset(glm::vec3 offset) {
    _cameraWorldOffset = std::move(offset);
    return *this;
}

SceneInitializer &SceneInitializer::ambientLightColor(glm::vec3 color) {
    _ambientLightColor = std::move(color);
    return *this;
}

} // namespace gui

} // namespace reone
