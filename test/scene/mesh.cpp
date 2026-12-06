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

#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"

#include "../fixtures/audio.h"
#include "../fixtures/graphics.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

using testing::_;
using testing::Return;

namespace {

// Minimal creature-usage model with an arbitrary number of mesh nodes, built
// through the production scene graph so that MeshSceneNode::init and the
// setMainTexture propagation path are the real ones.
struct MeshFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelNode> rootNode;
    std::vector<std::shared_ptr<ModelNode::TriangleMesh>> meshes;
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;
    std::shared_ptr<Texture> texture;

    MeshFixture() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());
        rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f),
                                               glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        texture = std::make_shared<Texture>("some_texture", TextureType::TwoDim, Texture::Properties());
        EXPECT_CALL(resourceModule.textures(), get(_, _)).WillRepeatedly(Return(texture));
    }

    // Appends a mesh node to the model root. An empty diffuseMap models the K2
    // creature bodies that defer their skin to appearance.2da.
    std::shared_ptr<ModelNode::TriangleMesh> addMesh(int number,
                                                     const std::string &name,
                                                     const std::string &diffuseMap,
                                                     bool render = true) {
        auto mesh = std::make_shared<ModelNode::TriangleMesh>();
        mesh->render = render;
        mesh->diffuseMap = diffuseMap;
        auto meshNode = std::make_shared<ModelNode>(number, name, glm::vec3(0.0f),
                                                    glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
        meshNode->setMesh(mesh);
        rootNode->addChild(meshNode);
        meshes.push_back(mesh);
        return mesh;
    }

    void build() {
        model = std::make_shared<Model>("some_model", 0, rootNode,
                                        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        node = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, *scene,
                                                graphicsModule.services(),
                                                audioModule.services(),
                                                resourceModule.services());
        node->init();
    }

    MeshSceneNode &meshNode(const std::string &name) {
        auto sceneNode = node->getNodeByName(name);
        return *static_cast<MeshSceneNode *>(sceneNode);
    }
};

} // namespace

TEST(MeshSceneNode, should_render_mesh_with_embedded_diffuse_texture) {
    // given
    MeshFixture fixture;
    fixture.addMesh(1, "body_g", "c_mk1_drd");
    fixture.build();

    // when
    auto &mesh = fixture.meshNode("body_g");

    // then
    EXPECT_TRUE(mesh.shouldRender());
}

TEST(MeshSceneNode, should_cull_mesh_without_any_diffuse_texture) {
    // given
    MeshFixture fixture;
    fixture.addMesh(1, "body_g", "");
    fixture.build();

    // when
    auto &mesh = fixture.meshNode("body_g");

    // then
    EXPECT_FALSE(mesh.shouldRender());
}

TEST(MeshSceneNode, should_render_mesh_whose_diffuse_texture_is_supplied_at_runtime) {
    // given
    MeshFixture fixture;
    fixture.addMesh(1, "body_g", "");
    fixture.build();
    auto &mesh = fixture.meshNode("body_g");
    ASSERT_FALSE(mesh.shouldRender());

    // when
    fixture.node->setMainTexture(fixture.texture);

    // then
    EXPECT_TRUE(mesh.shouldRender());
}

TEST(MeshSceneNode, should_cull_mesh_with_render_flag_off_despite_runtime_texture) {
    // given
    MeshFixture fixture;
    fixture.addMesh(1, "body_g", "", false);
    fixture.build();

    // when
    fixture.node->setMainTexture(fixture.texture);

    // then
    EXPECT_FALSE(fixture.meshNode("body_g").shouldRender());
}

TEST(MeshSceneNode, should_cull_aabb_mesh_despite_runtime_texture) {
    // given
    MeshFixture fixture;
    auto mesh = fixture.addMesh(1, "walkmesh_g", "");
    mesh->aabbTree = std::make_shared<ModelNode::AABBTree>();
    fixture.build();

    // when
    fixture.node->setMainTexture(fixture.texture);

    // then
    EXPECT_FALSE(fixture.meshNode("walkmesh_g").shouldRender());
}

TEST(MeshSceneNode, should_propagate_runtime_texture_to_every_mesh_of_a_model) {
    // given
    MeshFixture fixture;
    fixture.addMesh(1, "torso_g", "n_rodian01");
    fixture.addMesh(2, "head_g", "");
    fixture.build();
    ASSERT_TRUE(fixture.meshNode("torso_g").shouldRender());
    ASSERT_FALSE(fixture.meshNode("head_g").shouldRender());

    // when
    fixture.node->setMainTexture(fixture.texture);

    // then
    EXPECT_TRUE(fixture.meshNode("torso_g").shouldRender());
    EXPECT_TRUE(fixture.meshNode("head_g").shouldRender());
}

namespace {

// Runs a mesh with the given texture scroll direction through the given
// updates and returns where its texture ended up.
glm::vec2 scrollMesh(const glm::vec2 &dir, int updates, float dt) {
    MeshFixture fixture;
    auto mesh = fixture.addMesh(1, "scroll_g", "some_texture");
    mesh->uvAnimation.dir = dir;
    fixture.build();
    auto &meshNode = fixture.meshNode("scroll_g");
    for (int i = 0; i < updates; ++i) {
        meshNode.update(dt);
    }
    return meshNode.uvOffset();
}

constexpr float kSixtieth = 1.0f / 60.0f;

} // namespace

TEST(MeshSceneNode, should_scroll_texture_by_direction_per_sixtieth_of_a_second) {
    auto offset = scrollMesh(glm::vec2(0.01f, 0.0f), 1, kSixtieth);

    EXPECT_NEAR(0.01f, offset.x, 1e-6f);
    EXPECT_NEAR(0.0f, offset.y, 1e-6f);
}

TEST(MeshSceneNode, should_scroll_texture_by_sixty_directions_per_second) {
    auto offset = scrollMesh(glm::vec2(0.01f, 0.0f), 60, kSixtieth);

    EXPECT_NEAR(0.6f, offset.x, 1e-4f);
}

TEST(MeshSceneNode, should_scroll_texture_by_same_amount_in_one_long_update) {
    auto offset = scrollMesh(glm::vec2(0.01f, 0.0f), 1, 1.0f);

    EXPECT_NEAR(0.6f, offset.x, 1e-4f);
}

TEST(MeshSceneNode, should_repeat_texture_scroll_every_hundred_sixtieths_of_a_second) {
    auto offset = scrollMesh(glm::vec2(0.01f, 0.0f), 100, kSixtieth);

    // near 1 is the same place as near 0
    EXPECT_NEAR(0.0f, glm::min(offset.x, 1.0f - offset.x), 1e-4f);
}

TEST(MeshSceneNode, should_scroll_slow_texture_in_both_axes) {
    auto offset = scrollMesh(glm::vec2(0.0007f, 0.0008f), 1, 1.0f);

    EXPECT_NEAR(0.042f, offset.x, 1e-4f);
    EXPECT_NEAR(0.048f, offset.y, 1e-4f);
}

TEST(MeshSceneNode, should_scroll_texture_over_half_a_second) {
    auto offset = scrollMesh(glm::vec2(0.02f, 0.01f), 1, 0.5f);

    EXPECT_NEAR(0.6f, offset.x, 1e-4f);
    EXPECT_NEAR(0.3f, offset.y, 1e-4f);
}

TEST(MeshSceneNode, should_not_scroll_texture_when_no_time_passes) {
    auto offset = scrollMesh(glm::vec2(0.01f, 0.02f), 10, 0.0f);

    EXPECT_EQ(0.0f, offset.x);
    EXPECT_EQ(0.0f, offset.y);
}

TEST(MeshSceneNode, should_not_scroll_texture_without_direction) {
    auto offset = scrollMesh(glm::vec2(0.0f), 500, kSixtieth);

    EXPECT_EQ(0.0f, offset.x);
    EXPECT_EQ(0.0f, offset.y);
}

TEST(MeshSceneNode, should_wrap_negative_texture_scroll_into_range) {
    auto offset = scrollMesh(glm::vec2(-0.1f, 0.0f), 1, kSixtieth);

    EXPECT_NEAR(0.9f, offset.x, 1e-4f);
}
