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

#include "reone/graphics/modelnode.h"

#include "../types.h"

namespace reone {

namespace audio {

struct AudioServices;

}

namespace graphics {

struct GraphicsServices;

}

namespace resource {

struct ResourceServices;

}

namespace scene {

class ISceneGraph;
class ModelSceneNode;

/** A part of a model at one of its nodes. It has no place of its own: it is where its model has the node. */
class ModelNodeSceneNode : boost::noncopyable {
public:
    virtual ~ModelNodeSceneNode() = default;

    virtual void update(float dt) {}

    SceneNodeType type() const { return _type; }
    ModelSceneNode &model() { return _model; }
    const ModelSceneNode &model() const { return _model; }
    const graphics::ModelNode &modelNode() const { return _modelNode; }

    /** Whether it is drawn and shines while its model shows; see ModelSceneNode::showNodes too. */
    bool isEnabled() const { return _enabled; }
    void setEnabled(bool enabled) { _enabled = enabled; }

    /** Whether it is part of a room that doesn't move, which is lit apart. */
    bool isStatic() const { return _static; }
    void setStatic(bool stat) { _static = stat; }

    /** Where it is in the world, by where its model is and how that is posed now. */
    glm::mat4 absoluteTransform() const;
    glm::mat4 absoluteTransformInverse() const;
    glm::vec3 origin() const;

protected:
    ModelSceneNode &_model;
    graphics::ModelNode &_modelNode;
    ISceneGraph &_sceneGraph;
    graphics::GraphicsServices &_graphicsSvc;
    audio::AudioServices &_audioSvc;
    resource::ResourceServices &_resourceSvc;

    ModelNodeSceneNode(
        ModelSceneNode &model,
        graphics::ModelNode &modelNode,
        SceneNodeType type,
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        _model(model),
        _modelNode(modelNode),
        _sceneGraph(sceneGraph),
        _graphicsSvc(graphicsSvc),
        _audioSvc(audioSvc),
        _resourceSvc(resourceSvc),
        _type(type) {
    }

private:
    SceneNodeType _type;
    bool _enabled {true};
    bool _static {false};
};

} // namespace scene

} // namespace reone
