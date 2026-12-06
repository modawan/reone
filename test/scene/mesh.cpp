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
#include "reone/graphics/material.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/scene/render/pass.h"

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

// Records whether each draw is transparent and which environment map it binds.
class RecordingRenderPass : public IRenderPass {
public:
    struct Draw {
        bool transparent;
        Texture *envMap;
        Texture *envMapCube;
    };

    void draw(Mesh &, Material &material, const glm::mat4 &, const glm::mat4 &) override {
        auto bound = [&material](Material::TextureUnit unit) -> Texture * {
            auto it = material.textures.find(unit);
            return it != material.textures.end() ? &it->second.get() : nullptr;
        };
        draws.push_back({material.type == MaterialType::TransparentModel,
                         bound(TextureUnits::envMap),
                         bound(TextureUnits::envMapCube)});
    }
    void drawSkinned(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::mat4> &) override {}
    void drawDangly(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::vec4> &) override {}
    void drawSaber(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawBillboard(Texture &, const glm::vec4 &, const glm::mat4 &, const glm::mat4 &, std::optional<float>) override {}
    void drawParticles(Texture &, FaceCullMode, bool, const glm::ivec2 &, const std::vector<ParticleInstance> &) override {}
    void drawProjectedBeam(Mesh &, const glm::mat4 &, const glm::mat4 &, const glm::vec4 &) override {}
    void drawGrass(float, float, Texture &, std::optional<std::reference_wrapper<Texture>> &, const std::vector<GrassInstance> &) override {}
    void drawAABB(const std::vector<glm::vec4> &) override {}
    void drawImage(Texture &, const glm::ivec2 &, const glm::ivec2 &, glm::vec4, glm::mat3x4, ImageAlphaMode, int) override {}
    void drawQuad(const glm::ivec2 &, const glm::ivec2 &, glm::vec4) override {}
    void drawImages(Texture *, const std::vector<ImageQuad> &, glm::vec4, ImageAlphaMode, int) override {}

    std::vector<Draw> draws;
};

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
        // A point of geometry, so that the node has something to draw.
        Mesh::VertexLayout layout;
        layout.stride = 3 * sizeof(float);
        layout.offPosition = 0;
        mesh->mesh = std::make_shared<Mesh>(std::vector<float> {0.0f, 0.0f, 0.0f}, layout, std::vector<Mesh::Face>());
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

// HD head textures from popular mods (N_TraskH, P_CarthH01, PMHC01) are DXT5
// with alpha 191-255 and no TXI, on head meshes whose transparency hint is 0.
// Retail draws them opaque: the creature's appearance.2da envmap makes the
// alpha a reflection mask, on the head as on the body.
TEST(MeshSceneNode, should_draw_head_texture_alpha_as_a_mask_under_the_creature_envmap) {
    // given
    MeshFixture fixture;
    fixture.texture->setPixelFormat(PixelFormat::DXT5);
    fixture.addMesh(1, "head_g", "n_traskh");
    fixture.build();
    auto &mesh = fixture.meshNode("head_g");
    ASSERT_TRUE(mesh.isTransparent()) << "alpha with no envmap is transparency";

    // when
    auto envmap = std::make_shared<Texture>("cm_default", TextureType::CubeMap, Texture::Properties());
    fixture.node->setEnvironmentMap(envmap);

    // then
    EXPECT_FALSE(mesh.isTransparent());
    RecordingRenderPass pass;
    mesh.render(pass);
    ASSERT_EQ(1ull, pass.draws.size());
    EXPECT_FALSE(pass.draws[0].transparent);
    EXPECT_EQ(envmap.get(), pass.draws[0].envMapCube);
}

// A head such as n_darthmalakh01 names its own envmap in the TXI, which wins
// over the creature's, as it does on a body whose texture is set after the
// envmap.
TEST(MeshSceneNode, should_keep_the_txi_envmap_over_an_envmap_set_after_the_texture) {
    // given
    MeshFixture fixture;
    fixture.texture->setPixelFormat(PixelFormat::DXT5);
    Texture::Features features;
    features.envmapTexture = "cm_baremetal";
    fixture.texture->setFeatures(features);
    fixture.addMesh(1, "head_g", "n_darthmalakh01");
    fixture.build();
    auto &mesh = fixture.meshNode("head_g");

    // when
    fixture.node->setEnvironmentMap(std::make_shared<Texture>("cm_default", TextureType::CubeMap, Texture::Properties()));

    // then
    RecordingRenderPass pass;
    mesh.render(pass);
    ASSERT_EQ(1ull, pass.draws.size());
    EXPECT_FALSE(pass.draws[0].transparent);
    EXPECT_EQ(fixture.texture.get(), pass.draws[0].envMap) << "the TXI's envmap, as the mock resolves it";
    EXPECT_EQ(nullptr, pass.draws[0].envMapCube);
}

// A room decal with alpha and no envmap still blends, whatever its
// transparency hint.
TEST(MeshSceneNode, should_blend_texture_alpha_without_an_envmap) {
    // given
    MeshFixture fixture;
    fixture.texture->setPixelFormat(PixelFormat::DXT5);
    fixture.addMesh(1, "shadow", "lts_shad01");

    // when
    fixture.build();

    // then
    EXPECT_TRUE(fixture.meshNode("shadow").isTransparent());
}
