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

#include "reone/scene/node/modelnode.h"
#include "reone/system/framerate.h"
#include "reone/system/randomutil.h"

namespace reone {

namespace scene {

MockSceneGraph::MockSceneGraph() {
    // The seed is arbitrary.
    ON_CALL(*this, newRandom()).WillByDefault(testing::Return(graphics::VisualRandom {1}));
    // It has no rooms, so a walk starts off them.
    ON_CALL(*this, walkRooms).WillByDefault(testing::Return(RoomWalkEnd::OffRooms));
    ON_CALL(*this, testRoomWalk).WillByDefault(testing::Return(true));
}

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

std::shared_ptr<graphics::ModelNode> addSquareNode(graphics::ModelNode &parent, uint16_t number, const std::string &name) {
    auto mesh = std::make_shared<graphics::ModelNode::TriangleMesh>();
    graphics::Mesh::VertexLayout layout;
    layout.stride = 3 * sizeof(float);
    layout.offPosition = 0;
    std::vector<graphics::Mesh::Vertex> vertices(4);
    vertices[0].position = glm::vec3(0.0f, -0.5f, -0.5f);
    vertices[1].position = glm::vec3(0.0f, 0.5f, -0.5f);
    vertices[2].position = glm::vec3(0.0f, 0.5f, 0.5f);
    vertices[3].position = glm::vec3(0.0f, -0.5f, 0.5f);
    std::vector<graphics::Mesh::Face> faces {graphics::Mesh::Face({0, 2, 1}), graphics::Mesh::Face({0, 3, 2})};
    for (auto &face : faces) {
        face.normal = glm::vec3(-1.0f, 0.0f, 0.0f);
    }
    mesh->mesh = std::make_shared<graphics::Mesh>(std::move(vertices), layout, std::move(faces));
    auto node = std::make_shared<graphics::ModelNode>(number, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, &parent);
    node->setMesh(mesh);
    parent.addChild(node);
    return node;
}

std::shared_ptr<graphics::Animation> makeStanceClip(const std::string &name, const std::vector<std::pair<const graphics::ModelNode *, Stance>> &chain) {
    auto root = graphics::makeNode(0, "root", false, nullptr);
    auto *above = root.get();
    for (const auto &[node, stance] : chain) {
        auto held = graphics::makeNode(node->number(), node->name(), false, above);
        // A clip keys how far a node is from where the model has it.
        held->vectorTracks()[graphics::ControllerTypes::position].add(0.0f, stance.place - node->restPosition());
        held->quaternionTracks()[graphics::ControllerTypes::orientation].add(0.0f, stance.turn);
        held->floatTracks()[graphics::ControllerTypes::scale].add(0.0f, stance.size);
        above = held.get();
    }
    return graphics::newClip(name, 1.0f, 0.0f, "root", root, std::vector<graphics::Animation::Event>());
}

float degreesFaced(const glm::mat4 &transform) {
    const glm::vec3 ahead {transform[1]};
    return glm::degrees(std::atan2(-ahead.x, ahead.y));
}

void expectAt(const glm::mat4 &expected, const glm::mat4 &actual, const std::string &what) {
    // Float rounding over a few matrix products.
    const float tolerance = 1e-5f;
    for (int column = 0; column < 4; ++column) {
        EXPECT_LT(glm::distance(expected[column], actual[column]), tolerance) << what << ", column " << column;
    }
}

void holdNode(ModelSceneNode &model, const std::string &name, const Stance &stance) {
    const auto node = model.model().getNodeByName(name);
    std::vector<std::pair<const graphics::ModelNode *, Stance>> chain {{node.get(), stance}};
    for (auto *above = node->parent(); above->parent(); above = above->parent()) {
        chain.insert(chain.begin(), {above, Stance {.place = above->restPosition(), .turn = above->restOrientation()}});
    }
    auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
    // The clip is of no model, so none has a scale for it.
    properties.scale = 1.0f;
    model.playAnimation(makeStanceClip("hold", chain), nullptr, properties);
    model.update(kReferenceFrameTime);
}

bool NamedNode::isShown() const {
    return std::ranges::any_of(_model.below(), [this](const auto &below) { return below.part && &below.part->modelNode() == _node.get() && !below.hidden; });
}

std::vector<const ModelSceneNode *> hungModels(const ModelSceneNode &model) {
    std::vector<const ModelSceneNode *> models;
    for (const auto &below : model.below()) {
        if (const auto *hung = below.model()) {
            models.push_back(hung);
        }
    }
    return models;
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
