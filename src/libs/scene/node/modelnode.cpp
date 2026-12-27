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

#include "reone/scene/node/modelnode.h"

#include "reone/scene/node/model.h"

using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace scene {

glm::mat4 ModelNodeSceneNode::absoluteTransform() const {
    return _model.nodeTransform(_modelNode.index());
}

glm::mat4 ModelNodeSceneNode::absoluteTransformInverse() const {
    return _model.nodeTransformInverse(_modelNode.index());
}

glm::vec3 ModelNodeSceneNode::origin() const {
    return glm::vec3(absoluteTransform()[3]);
}

ISceneGraph &ModelNodeSceneNode::graph() const {
    return _model.graph();
}

GraphicsServices &ModelNodeSceneNode::graphicsServices() const {
    return _model._graphicsSvc;
}

ResourceServices &ModelNodeSceneNode::resourceServices() const {
    return _model._resourceSvc;
}

} // namespace scene

} // namespace reone
