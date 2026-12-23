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

#include "scene.h"

#include "reone/system/randomutil.h"

namespace reone {

namespace scene {

MockSceneGraph::MockSceneGraph() = default;
MockSceneGraph::~MockSceneGraph() = default;

MockSceneGraphs::MockSceneGraphs() = default;
MockSceneGraphs::~MockSceneGraphs() = default;

MockRenderPipeline::MockRenderPipeline() = default;
MockRenderPipeline::~MockRenderPipeline() = default;

MockRenderPipelineFactory::MockRenderPipelineFactory() = default;
MockRenderPipelineFactory::~MockRenderPipelineFactory() = default;

std::shared_ptr<graphics::ModelNode> addEmitterNode(graphics::ModelNode &parent,
                                                    uint16_t number,
                                                    const std::string &name,
                                                    graphics::ModelNode::Emitter::UpdateMode updateMode,
                                                    float lifeExpectancy,
                                                    const glm::vec3 &position,
                                                    const glm::quat &orientation) {
    auto emitter = std::make_shared<graphics::ModelNode::Emitter>();
    emitter->updateMode = updateMode;
    emitter->renderMode = graphics::ModelNode::Emitter::RenderMode::Normal;
    auto node = std::make_shared<graphics::ModelNode>(number, name, position, orientation, true, &parent);
    node->setEmitter(std::move(emitter));
    node->floatTracks()[graphics::ControllerTypes::lifeExp].add(0.0f, lifeExpectancy);
    parent.addChild(node);
    return node;
}

bool leavesDiceAlone(const std::function<void()> &block) {
    // The seed is arbitrary.
    setRandomSeed(2);
    const float next = randomFloat(0.0f, 1.0f);
    setRandomSeed(2);
    block();
    return randomFloat(0.0f, 1.0f) == next;
}

} // namespace scene

} // namespace reone
