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
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/texture.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/system/framerate.h"
#include "reone/system/threadutil.h"

#include "../fixtures/gl.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

using testing::_;
using testing::Return;

namespace {

// Minimal creature-usage model with an arbitrary number of mesh nodes, built
// through the production scene graph so that MeshSceneNode::init and the
// setMainTexture propagation path are the real ones.
struct MeshFixture : TestScene {
    std::shared_ptr<ModelNode> rootNode;
    std::vector<std::shared_ptr<ModelNode::TriangleMesh>> meshes;
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;
    std::shared_ptr<Texture> texture;

    MeshFixture() {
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

    // Adds a mesh called "skin", without vertices, below a node, skinned to the
    // bone of this index, whose space its vertices are in.
    void addSkin(ModelNode &parent, uint16_t number, uint16_t bone) {
        auto mesh = std::make_shared<ModelNode::TriangleMesh>();
        mesh->diffuseMap = "some_texture";
        mesh->mesh = std::make_shared<Mesh>(std::vector<Mesh::Vertex>(), Mesh::VertexLayout(), std::vector<Mesh::Face>());
        mesh->skin = std::make_shared<ModelNode::Skin>();
        mesh->skin->boneSerial = {bone};
        mesh->skin->boneMatrices.assign(bone + 1, glm::mat4(1.0f));
        graphics::makeNode(number, "skin", true, &parent)->setMesh(mesh);
    }

    void build(ModelUsage usage = ModelUsage::Creature) {
        model = std::make_shared<Model>("some_model", 0, rootNode,
                                        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        node = makeNode<ModelSceneNode>(model, usage);
        node->init();
    }

    MeshSceneNode &meshNode(const std::string &name) {
        auto sceneNode = node->findPart(name);
        return *static_cast<MeshSceneNode *>(sceneNode);
    }
};

// Records the transform and bones of the last skinned draw.
class SkinnedDrawRecorder : public NullRenderPass {
public:
    glm::mat4 transform {1.0f};
    std::vector<glm::mat4> bones;

    void drawSkinned(Mesh &, Material &, const glm::mat4 &transform, const glm::mat4 &, const std::vector<glm::mat4> &bones) override {
        this->transform = transform;
        this->bones = bones;
    }
};

// A piece of cloth or a blade that a clip moves along x.
struct TrailFixture : MeshFixture {
    struct Recorder : NullRenderPass {
        glm::vec3 meshAt {0.0f};
        glm::vec3 clothAt {0.0f};
        glm::vec3 trailEnd {0.0f};

        void drawDangly(Mesh &, Material &, const glm::mat4 &transform, const glm::mat4 &, const std::vector<glm::vec3> &positions) override {
            meshAt = glm::vec3(transform[3]);
            clothAt = glm::vec3(transform * glm::vec4(positions.at(0), 1.0f));
        }
        void drawSaber(Mesh &, Material &, const glm::mat4 &transform, const glm::mat4 &, const glm::mat4 &trailEnd) override {
            meshAt = glm::vec3(transform[3]);
            this->trailEnd = glm::vec3(trailEnd[3]);
        }
    } pass;

    TrailFixture() {
        // The scene checks that it is updated on the main thread.
        markMainThread();
        seeFrom();
    }

    // Adds cloth of one loose vertex, at \p place on the mesh.
    void addCloth(const glm::vec3 &place = glm::vec3(0.0f)) {
        // It can swing more than half a metre. How it swings is arbitrary.
        addMoving().danglymesh = std::make_shared<ModelNode::Danglymesh>(ModelNode::Danglymesh {.displacement = 1.0f, .tightness = 2.0f, .period = 4.0f, .constraints = {100.0f}, .positions = {place}});
        addToScene();
    }

    void addBlade() {
        addMoving().saber = true;
        addToScene();
    }

    /** Has a frame of the scene go by with the mesh at \p x, and draws the mesh if it is \p seen. */
    void frame(float x, bool seen = true, float dt = kReferenceFrameTime) {
        auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
        // The clip is of no model, so none has a scale for it.
        properties.scale = 1.0f;
        node->playAnimation(makeStanceClip("move", {{model->getNodeByName("moving").get(), {.place = {x, 0.0f, 0.0f}}}}), nullptr, properties);
        node->setRendered(seen);
        scene->update(dt);
        if (seen) {
            meshNode("moving").render(pass);
        }
    }

private:
    void addToScene() {
        build();
        node->setCullingEnabled(false);
        scene->addRoot(node);
    }

    ModelNode::TriangleMesh &addMoving() {
        auto mesh = addMesh(1, "moving", "some_texture");
        mesh->mesh = std::make_shared<Mesh>(std::vector<Mesh::Vertex>(), Mesh::VertexLayout(), std::vector<Mesh::Face>());
        return *mesh;
    }
};

} // namespace

TEST(MeshSceneNode, should_leave_cloth_behind_as_a_clip_moves_it_off) {
    TrailFixture fixture;
    fixture.addCloth();
    // Half a step over, as cloth is drawn between its last two steps.
    fixture.frame(0.0f, true, 1.5f * kReferenceFrameTime);

    fixture.frame(0.5f);

    EXPECT_LT(fixture.pass.clothAt.x, 0.4f);
}

TEST(MeshSceneNode, should_not_leave_cloth_behind_for_what_it_moved_out_of_view) {
    TrailFixture fixture;
    fixture.addCloth();
    fixture.frame(0.0f, true, 1.5f * kReferenceFrameTime);
    fixture.frame(0.5f);
    fixture.frame(0.5f);
    const float before = fixture.pass.clothAt.x - fixture.pass.meshAt.x;

    fixture.frame(1.0f, false);
    fixture.frame(1.5f);

    // It goes on back to rest from where it was.
    const float after = fixture.pass.clothAt.x - fixture.pass.meshAt.x;
    EXPECT_GT(after, before);
    EXPECT_LT(after, 0.0f);
}

TEST(MeshSceneNode, should_not_leave_cloth_behind_for_a_turn_out_of_view) {
    const glm::vec3 place(0.0f, 0.3f, 0.0f);
    TrailFixture fixture;
    fixture.addCloth(place);
    fixture.frame(0.0f);
    const glm::mat4 turn {glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f))};

    fixture.node->setLocalTransform(turn);
    fixture.frame(0.0f, false);

    // Cloth is drawn a step late.
    for (int frame = 0; frame < 2; ++frame) {
        fixture.frame(0.0f);
        EXPECT_NEAR(0.0f, glm::distance(glm::vec3(turn * glm::vec4(place, 1.0f)), fixture.pass.clothAt), 1e-5f);
    }
}

TEST(MeshSceneNode, should_not_leave_cloth_behind_on_a_jump) {
    TrailFixture fixture;
    fixture.addCloth();
    fixture.frame(0.0f);

    // More than the five units that still count as a move.
    fixture.frame(6.0f);
    fixture.frame(6.0f);

    EXPECT_FLOAT_EQ(6.0f, fixture.pass.clothAt.x);
}

TEST(MeshSceneNode, should_trail_a_blade_from_where_it_was_drawn_in_the_frame_before) {
    TrailFixture fixture;
    fixture.addBlade();
    fixture.frame(0.0f);

    fixture.frame(0.5f);
    EXPECT_FLOAT_EQ(0.5f, fixture.pass.meshAt.x);
    // Twelve milliseconds of a move that took a sixtieth of a second.
    EXPECT_NEAR(0.5f - 0.5f * 0.012f / kReferenceFrameTime, fixture.pass.trailEnd.x, 1e-5f);

    fixture.frame(0.75f, false);
    fixture.frame(1.0f);
    EXPECT_EQ(fixture.pass.meshAt, fixture.pass.trailEnd) << "back in view";
}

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

// The arch over a swoop track's finish line is room geometry that names no
// texture: it shows in its material's colour.
TEST(MeshSceneNode, should_render_a_rooms_mesh_without_a_diffuse_texture_in_white) {
    // given
    MeshFixture fixture;
    auto white = std::make_shared<Texture>("white", TextureType::TwoDim, Texture::Properties());
    EXPECT_CALL(fixture.graphicsModule.textureRegistry(), get(TextureName::white2dRgb)).WillRepeatedly(Return(white));
    fixture.addMesh(1, "arch", "");
    fixture.build(ModelUsage::Room);

    // when
    auto &mesh = fixture.meshNode("arch");

    // then
    EXPECT_TRUE(mesh.shouldRender());
}

TEST(MeshSceneNode, should_cast_a_shadow_from_a_minigame_models_mesh_only_if_it_is_marked_to) {
    // given
    MeshFixture fixture;
    fixture.addMesh(1, "body", "v_superbike")->shadow = true;
    fixture.addMesh(2, "cockpit", "lmg_hud01")->shadow = false;
    fixture.build(ModelUsage::Minigame);

    // then
    EXPECT_TRUE(fixture.meshNode("body").shouldCastShadows());
    EXPECT_FALSE(fixture.meshNode("cockpit").shouldCastShadows());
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

TEST(MeshSceneNode, should_cull_mesh_at_an_alpha_of_a_thousandth_or_below) {
    // A mesh keyed below zero would otherwise take light away, if additive.
    const std::vector<std::pair<float, bool>> alphas {{-1.0f, false}, {0.0f, false}, {0.0005f, false}, {0.001f, false}, {0.002f, true}, {1.0f, true}};
    for (const auto &[alpha, rendered] : alphas) {
        SCOPED_TRACE(alpha);
        // given
        MeshFixture fixture;
        fixture.addMesh(1, "body_g", "c_mk1_drd");
        fixture.build();
        auto &mesh = fixture.meshNode("body_g");

        // when
        mesh.setAlpha(alpha);

        // then
        EXPECT_EQ(rendered, mesh.shouldRender());
    }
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

TEST(MeshSceneNode, should_blend_by_its_textures_alpha_unless_that_masks_a_reflection) {
    // given
    MeshFixture fixture;
    fixture.texture->setPixelFormat(PixelFormat::DXT5);
    // Arbitrary, but below one.
    fixture.texture->setAlphaMean(0.5f);
    fixture.addMesh(1, "torso_g", "some_texture");
    fixture.build();
    auto &mesh = fixture.meshNode("torso_g");
    ASSERT_TRUE(mesh.isTransparent());

    // when
    fixture.node->setTextureAlphaMasksReflection(true);

    // then
    EXPECT_FALSE(mesh.isTransparent());

    // when it fades, arbitrary but between hidden and fully shown
    fixture.node->setFadeAlpha(0.5f);

    // then
    EXPECT_TRUE(mesh.isTransparent());
}

TEST(MeshSceneNode, should_blend_where_its_texture_is_see_through_however_lit_it_is) {
    // given
    MeshFixture fixture;
    fixture.texture->setPixelFormat(PixelFormat::DXT5);
    fixture.addMesh(1, "panel", "some_texture");
    fixture.build(ModelUsage::Room);
    auto &mesh = fixture.meshNode("panel");

    // The first and last are unlit and fully lit, the middle one is arbitrary.
    for (float light : {0.0f, 0.5f, 1.0f}) {
        mesh.setAnimatedValue(ControllerTypes::selfIllumColor, glm::vec3(light));

        fixture.texture->setAlphaMean(1.0f);
        EXPECT_FALSE(mesh.isTransparent()) << light;

        // Arbitrary, but below one.
        fixture.texture->setAlphaMean(0.5f);
        EXPECT_TRUE(mesh.isTransparent()) << light;
    }
}

TEST(MeshSceneNode, should_blend_a_hologram_without_a_shadow_and_leave_out_the_meshes_hidden_in_one) {
    // given
    MeshFixture fixture;
    fixture.addMesh(1, "body_g", "some_texture")->shadow = true;
    fixture.addMesh(2, "hair_g", "some_texture")->hiddenInHolograms = true;
    fixture.build();
    auto &body = fixture.meshNode("body_g");
    auto &hair = fixture.meshNode("hair_g");
    EXPECT_FALSE(body.isTransparent());
    EXPECT_TRUE(body.shouldCastShadows());
    EXPECT_TRUE(hair.shouldRender());

    // when
    fixture.node->setHologramTexture(fixture.texture);

    // then
    EXPECT_TRUE(body.shouldRender());
    EXPECT_TRUE(body.isTransparent());
    EXPECT_TRUE(body.writesBlendedDepth());
    EXPECT_FALSE(body.shouldCastShadows());
    EXPECT_FALSE(hair.shouldRender());
}

TEST(MeshSceneNode, should_draw_a_beam_from_its_target_until_that_has_gone) {
    struct BeamRecorder : NullRenderPass {
        std::vector<glm::vec3> farEnds; /**< the last vertex of each beam */
        void drawProjectedBeam(Mesh &mesh, const glm::mat4 &, const glm::mat4 &, const glm::vec4 &) override {
            farEnds.push_back(mesh.vertices().back().position);
        }
    } pass;
    VertexSetupGL gl; // a beam's mesh is made as it is first drawn
    markMainThread();
    Mesh::VertexLayout layout;
    layout.stride = 3 * sizeof(float);
    layout.offPosition = 0;
    Mesh::Face face({0, 1, 2});
    face.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    face.adjacentFaces = {0xffff, 0xffff, 0xffff}; // none on any side
    MeshFixture fixture;
    auto triangle = fixture.addMesh(1, "beam", "");
    triangle->beaming = true;
    triangle->mesh = std::make_shared<Mesh>(
        std::vector<Mesh::Vertex> {{.position = {1.0f, 0.0f, 0.0f}}, {.position = {0.0f, 1.0f, 0.0f}}, {.position = {-1.0f, -1.0f, 0.0f}}}, layout, std::vector<Mesh::Face> {face});
    fixture.build();
    auto &beam = fixture.meshNode("beam");
    auto body = fixture.scene->newModel(makeHookedModel("body", {{"impact", glm::vec3(0.0f, 0.0f, 5.0f)}}), ModelUsage::Creature);

    beam.setProjectedBeamTarget(body->findHook("impact"));
    ASSERT_TRUE(beam.shouldRender());
    beam.render(pass);
    // Twenty metres from the target, through the mesh.
    EXPECT_EQ(std::vector<glm::vec3> {glm::vec3(0.0f, 0.0f, -15.0f)}, pass.farEnds);

    // As when the body changes after the meshes to draw were collected.
    body->setModel(makeHookedModel("other", {}));
    beam.render(pass);
    EXPECT_FALSE(beam.shouldRender());
    EXPECT_EQ(1u, pass.farEnds.size());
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

TEST(MeshSceneNode, should_place_skinned_vertices_by_their_bones_when_the_skin_node_is_animated) {
    // given a skin node turned half a turn about z at rest, like a creature
    // body, and a bone above it
    MeshFixture fixture;
    const glm::quat skinRest = glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    auto bone = std::make_shared<ModelNode>(1, "bone", glm::vec3(0.0f, 0.0f, 1.0f),
                                            glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, fixture.rootNode.get());
    fixture.rootNode->addChild(bone);
    auto skinNode = std::make_shared<ModelNode>(2, "skin", glm::vec3(0.0f), skinRest, true, fixture.rootNode.get());
    auto skinMesh = std::make_shared<ModelNode::TriangleMesh>();
    skinMesh->diffuseMap = "some_texture";
    skinMesh->mesh = std::make_shared<Mesh>(std::vector<Mesh::Vertex>(), Mesh::VertexLayout(), std::vector<Mesh::Face>());
    skinMesh->skin = std::make_shared<ModelNode::Skin>();
    // The bone comes right after the root.
    skinMesh->skin->boneSerial = {1};
    skinMesh->skin->boneMatrices = {glm::mat4(1.0f), glm::inverse(glm::inverse(skinNode->localTransform()) * bone->localTransform())};
    skinNode->setMesh(skinMesh);
    fixture.rootNode->addChild(skinNode);
    fixture.build();
    auto &skin = fixture.meshNode("skin");

    // when an animation turns the skin node off its rest, by an arbitrary
    // angle large enough to tell from rounding
    holdNode(*fixture.node, "skin", {.turn = skinRest * glm::angleAxis(glm::radians(7.0f), glm::vec3(0.0f, 0.0f, 1.0f))});
    SkinnedDrawRecorder pass;
    skin.render(pass);

    // then the vertices go where the bone puts them, whatever the skin node's own pose
    ASSERT_FALSE(pass.bones.empty());
    // Arbitrary, but off the z axis so that a turn about z moves it.
    const glm::vec4 vertex(0.5f, 0.25f, 0.0f, 1.0f);
    // Float rounding over a few matrix products.
    const float tolerance = 1e-5f;
    const glm::vec4 drawn = pass.transform * pass.bones[0] * vertex;
    const glm::vec4 expected = fixture.node->nodeTransform(bone->index()) * skinMesh->skin->boneMatrices[1] * vertex;
    for (int i = 0; i < 4; ++i) {
        EXPECT_NEAR(expected[i], drawn[i], tolerance) << "component " << i;
    }
}

// A skin follows its bones alone, whatever a clip does to the node it is below.
TEST(MeshSceneNode, should_draw_a_skin_by_its_bones_when_the_node_above_it_has_no_size) {
    MeshFixture fixture;
    const glm::vec3 place(0.0f, 0.0f, 1.0f);
    fixture.rootNode->addChild(std::make_shared<ModelNode>(1, "bone", place, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, fixture.rootNode.get()));
    fixture.addSkin(*graphics::makeNode(2, "sleeve", true, fixture.rootNode.get()), 3, 1);
    fixture.build();

    holdNode(*fixture.node, "sleeve", {.size = 0.0f});
    SkinnedDrawRecorder pass;
    fixture.meshNode("skin").render(pass);

    ASSERT_FALSE(pass.bones.empty());
    expectAt(glm::translate(place), pass.transform * pass.bones[0]);
}

// Some bodies number two of their nodes alike; a skin says which is its bone.
TEST(MeshSceneNode, should_follow_the_bone_a_skin_names_among_nodes_of_one_number) {
    // given two nodes of one number, the skin's bone the first of them
    MeshFixture fixture;
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    fixture.rootNode->addChild(std::make_shared<ModelNode>(1, "bone", glm::vec3(0.0f, 0.0f, 1.0f), identity, true, fixture.rootNode.get()));
    fixture.rootNode->addChild(std::make_shared<ModelNode>(1, "twin", glm::vec3(0.0f, 0.0f, 5.0f), identity, true, fixture.rootNode.get()));
    fixture.addSkin(*fixture.rootNode, 2, 1);
    fixture.build();

    // when
    SkinnedDrawRecorder pass;
    fixture.meshNode("skin").render(pass);

    // then
    ASSERT_FALSE(pass.bones.empty());
    EXPECT_NEAR(1.0f, (pass.transform * pass.bones[0])[3].z, 1e-5);
}

// A loose vertex stays behind in the world as its model turns on the spot, and
// swings back to its place on the model.
TEST(MeshSceneNode, should_leave_a_loose_vertex_behind_on_a_turn) {
    const glm::vec3 place(0.0f, 0.3f, 0.0f);
    TrailFixture fixture;
    fixture.addCloth(place);
    fixture.frame(0.0f);
    const glm::mat4 turn {glm::rotate(glm::mat4(1.0f), glm::radians(30.0f), glm::vec3(0.0f, 0.0f, 1.0f))};
    const glm::vec3 turnedPlace {turn * glm::vec4(place, 1.0f)};

    // The mesh is drawn as far as the step before the last.
    fixture.node->setLocalTransform(turn);
    fixture.frame(0.0f);
    fixture.frame(0.0f);

    EXPECT_LT(glm::distance(place, fixture.pass.clothAt), 0.1f * glm::distance(place, turnedPlace));

    for (int frame = 0; frame < 240; ++frame) {
        fixture.frame(0.0f);
    }
    EXPECT_NEAR(0.0f, glm::distance(turnedPlace, fixture.pass.clothAt), 1e-3f);
}
