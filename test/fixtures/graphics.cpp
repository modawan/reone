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

#include "graphics.h"

namespace reone {

namespace graphics {

MockContext::MockContext() {
    ON_CALL(*this, viewport()).WillByDefault(::testing::ReturnRef(_viewport));
}
MockContext::~MockContext() = default;

MockMeshRegistry::MockMeshRegistry() = default;
MockMeshRegistry::~MockMeshRegistry() = default;

MockPBRTextures::MockPBRTextures() = default;
MockPBRTextures::~MockPBRTextures() = default;

MockShaderRegistry::MockShaderRegistry() = default;
MockShaderRegistry::~MockShaderRegistry() = default;

MockStatistic::MockStatistic() = default;
MockStatistic::~MockStatistic() = default;

MockTextureRegistry::MockTextureRegistry() = default;
MockTextureRegistry::~MockTextureRegistry() = default;

MockUniforms::MockUniforms() = default;
MockUniforms::~MockUniforms() = default;

std::shared_ptr<Texture> makeTexture(int width, int height, PixelFormat format, ByteBuffer pixels) {
    auto texture = std::make_shared<Texture>("texture", TextureType::TwoDim, Texture::Properties());
    texture->setPixels(width, height, format, Texture::Layer {.pixels = std::make_shared<ByteBuffer>(std::move(pixels))});
    return texture;
}

std::shared_ptr<ModelNode> makeNode(uint16_t number, const std::string &name, bool animated, ModelNode *parent) {
    auto node = std::make_shared<ModelNode>(number, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), animated, parent);
    if (parent) {
        parent->addChild(node);
    }
    return node;
}

static void addNodes(AnimationTree &tree, const ModelNode &node) {
    const uint32_t index = tree.addNode(node.number());
    const auto addTracks = [&tree](const auto &tracks) {
        for (const auto &[controller, track] : tracks) {
            tree.addTrack(controller, track.view());
        }
    };
    addTracks(node.floatTracks());
    addTracks(node.vectorTracks());
    addTracks(node.quaternionTracks());
    for (const auto &child : node.children()) {
        addNodes(tree, *child);
    }
    tree.endBranch(index);
}

std::shared_ptr<Animation> newClip(std::string name,
                                   float length,
                                   float transitionTime,
                                   std::string root,
                                   const std::shared_ptr<ModelNode> &rootNode,
                                   std::vector<Animation::Event> events) {
    AnimationTree tree;
    if (rootNode) {
        addNodes(tree, *rootNode);
    }
    return std::make_shared<Animation>(std::move(name), length, transitionTime, std::move(root), tree, std::move(events));
}

std::shared_ptr<Model> newScaledModel(const std::string &name,
                                      std::vector<std::shared_ptr<Animation>> clips,
                                      float scale,
                                      std::shared_ptr<Model> super) {
    auto model = std::make_shared<Model>(name, 0, makeNode(0, "root_node", true, nullptr), std::move(clips), super ? super->name() : "", scale);
    model->setSuperModel(std::move(super));
    return model;
}

} // namespace graphics

} // namespace reone
