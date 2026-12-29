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

#include <cmath>

#include <gtest/gtest.h>

#include "reone/game/types.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/camera/orthographic.h"
#include "reone/graphics/camera/perspective.h"
#include "reone/graphics/format/bwmreader.h"
#include "reone/graphics/lipanimation.h"
#include "reone/graphics/mesh.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/scene/clipplayer.h"
#include "reone/scene/collision.h"
#include "reone/scene/graphs.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/modelnode.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/scene/shownmodel.h"
#include "reone/system/framerate.h"
#include "reone/system/stream/memoryinput.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

using testing::_;
using testing::ReturnRef;

class MockUser : public IUser {
public:
    ~MockUser() {}
};

TEST(SceneInitializer, defaults_to_orthographic_projection_and_default_depth) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();

    gui::SceneInitializer(*test.scene)
        .aspect(2.5f)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    auto maybeCameraNode = test.scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_EQ(CameraType::Orthographic, camera->type());
    EXPECT_FLOAT_EQ(kDefaultClipPlaneNear, camera->zNear());
    EXPECT_FLOAT_EQ(kDefaultClipPlaneFar, camera->zFar());
}

TEST(SceneInitializer, perspective_uses_requested_fov_aspect_and_depth) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    constexpr float kVerticalFov = glm::radians(35.0f);

    gui::SceneInitializer(*test.scene)
        .aspect(2.5f)
        .depth(0.1f, 10000.0f)
        .perspective(kVerticalFov)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    auto maybeCameraNode = test.scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = std::dynamic_pointer_cast<PerspectiveCamera>(maybeCameraNode->get().camera());
    ASSERT_TRUE(camera);
    EXPECT_FLOAT_EQ(kVerticalFov, camera->fovy());
    EXPECT_FLOAT_EQ(2.5f, camera->aspect());
    EXPECT_FLOAT_EQ(0.1f, camera->zNear());
    EXPECT_FLOAT_EQ(10000.0f, camera->zFar());
}

TEST(SceneInitializer, camera_tracks_authored_model_hook_after_initialization) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto cameraHook = std::make_shared<ModelNode>(1, "camerahook", glm::vec3(3.0f, 4.0f, 5.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(cameraHook);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    std::shared_ptr<ModelSceneNode> sceneModel;

    gui::SceneInitializer(*test.scene)
        .modelSupplier([&model, &sceneModel](ISceneGraph &graph) {
            sceneModel = graph.newModel(model, ModelUsage::GUI);
            return sceneModel;
        })
        .cameraFromModelNode("camerahook")
        .invoke();

    auto maybeCameraNode = test.scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_LT(glm::length(camera->position() - glm::vec3(3.0f, 4.0f, 5.0f)), 1e-5f);

    holdNode(*sceneModel, "camerahook", {.place = glm::vec3(6.0f, 7.0f, 8.0f)});
    EXPECT_LT(glm::length(maybeCameraNode->get().camera()->position() - glm::vec3(6.0f, 7.0f, 8.0f)), 1e-5f);
}

TEST(SceneInitializer, static_camera_hook_preserves_local_camera_transform) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto cameraHook = std::make_shared<ModelNode>(1, "camerahook", glm::vec3(3.0f, 4.0f, 5.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(cameraHook);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();

    gui::SceneInitializer(*test.scene)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .cameraFromModelNode("camerahook")
        .cameraTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)))
        .invoke();

    auto maybeCameraNode = test.scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_LT(glm::length(camera->position() - glm::vec3(4.0f, 6.0f, 8.0f)), 1e-5f);
}

TEST(ModelSceneNode, should_build_from_model) {
    // given
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto mesh = std::make_shared<ModelNode::TriangleMesh>();
    auto meshNode = std::make_shared<ModelNode>(1, "mesh_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    meshNode->setMesh(mesh);
    rootNode->addChild(meshNode);

    auto light = std::make_shared<ModelNode::Light>();
    auto lightNode = std::make_shared<ModelNode>(2, "light_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    lightNode->setLight(light);
    rootNode->addChild(lightNode);

    auto emitter = std::make_shared<ModelNode::Emitter>();
    auto emitterNode = std::make_shared<ModelNode>(3, "emitter_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitter);
    rootNode->addChild(emitterNode);

    auto model = std::make_shared<Model>("some_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();

    // then
    EXPECT_EQ(nullptr, modelSceneNode->findPart("root_node")) << "a bone is no part";

    auto meshSceneNode = modelSceneNode->findPart("mesh_node");
    EXPECT_TRUE(static_cast<bool>(meshSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Mesh), static_cast<int>(meshSceneNode->type()));

    auto lightSceneNode = modelSceneNode->findPart("light_node");
    EXPECT_TRUE(static_cast<bool>(lightSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Light), static_cast<int>(lightSceneNode->type()));

    auto emitterSceneNode = modelSceneNode->findPart("emitter_node");
    EXPECT_TRUE(static_cast<bool>(emitterSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Emitter), static_cast<int>(emitterSceneNode->type()));

    std::vector<const ModelNodeSceneNode *> parts;
    std::ranges::transform(modelSceneNode->below(), std::back_inserter(parts), &ModelSceneNode::Below::part);
    EXPECT_EQ((std::vector<const ModelNodeSceneNode *> {meshSceneNode, lightSceneNode, emitterSceneNode}), parts);

    ASSERT_EQ(1ll, modelSceneNode->meshes().size());
    EXPECT_EQ(meshSceneNode, static_cast<ModelNodeSceneNode *>(modelSceneNode->meshes().front()));
    ASSERT_EQ(1ll, modelSceneNode->lights().size());
    EXPECT_EQ(lightSceneNode, static_cast<ModelNodeSceneNode *>(modelSceneNode->lights().front()));
    ASSERT_EQ(1ll, modelSceneNode->emitters().size());
    EXPECT_EQ(emitterSceneNode, static_cast<ModelNodeSceneNode *>(modelSceneNode->emitters().front()));
}

namespace {

// A model carrying several zero-length animations on disjoint nodes, which is
// the shape of the shipped minigame HUD: one heading pose plus a contact loop
// per fighter, all needing to run at once.
struct OverlayModelFixture : TestScene {
    std::shared_ptr<ModelNode> rootNode;
    std::vector<std::shared_ptr<Animation>> animations;
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;

    explicit OverlayModelFixture(const std::vector<std::string> &names) {
        rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f),
                                               glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        for (const auto &name : names) {
            auto animRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f),
                                                        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
            animations.push_back(newClip(
                name, 0.0f, 0.0f, "", animRoot, std::vector<Animation::Event>()));
        }
        model = std::make_shared<Model>("hud_model", 0, rootNode, animations, "", 1.0f);
        node = makeNode<ModelSceneNode>(model, ModelUsage::Placeable);
        node->init();
    }

    void overlay(const std::string &name) {
        node->playAnimation(name, nullptr,
                            AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    }
};

} // namespace

TEST(ModelSceneNode, overlay_animations_on_disjoint_nodes_run_together) {
    OverlayModelFixture fixture({"contact01", "contact02", "heading000"});

    fixture.overlay("contact01");
    fixture.overlay("contact02");
    fixture.overlay("heading000");

    EXPECT_EQ(fixture.node->animationChannelCount(), 3u);
    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact01"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("heading000"));
}

TEST(ModelSceneNode, removing_one_overlay_leaves_the_others_running) {
    OverlayModelFixture fixture({"contact01", "contact02", "heading000"});
    fixture.overlay("contact01");
    fixture.overlay("contact02");
    fixture.overlay("heading000");

    EXPECT_TRUE(fixture.node->removeAnimation("contact01"));

    EXPECT_EQ(fixture.node->animationChannelCount(), 2u);
    EXPECT_FALSE(fixture.node->isAnimationPlaying("contact01"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact02"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("heading000"));
}

TEST(ModelSceneNode, removing_an_animation_that_is_not_playing_is_harmless) {
    OverlayModelFixture fixture({"contact01", "heading000"});
    fixture.overlay("contact01");

    EXPECT_FALSE(fixture.node->removeAnimation("heading000"));
    EXPECT_FALSE(fixture.node->removeAnimation("no_such_animation"));

    EXPECT_EQ(fixture.node->animationChannelCount(), 1u);
    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact01"));
}

TEST(ModelSceneNode, repeated_removal_is_idempotent) {
    OverlayModelFixture fixture({"contact01"});
    fixture.overlay("contact01");

    EXPECT_TRUE(fixture.node->removeAnimation("contact01"));
    EXPECT_FALSE(fixture.node->removeAnimation("contact01"));
    EXPECT_FALSE(fixture.node->removeAnimation("contact01"));

    EXPECT_EQ(fixture.node->animationChannelCount(), 0u);
}

TEST(ModelSceneNode, replacing_a_pose_keeps_the_channel_count_bounded) {
    // Swapping one zero-length heading pose for the next, as the turret does
    // every time its yaw crosses a whole degree, must not accumulate channels.
    std::vector<std::string> names {"contact01"};
    for (int i = 0; i < 8; ++i) {
        names.push_back(str(boost::format("heading%03d") % i));
    }
    OverlayModelFixture fixture(names);
    fixture.overlay("contact01");

    std::string previous;
    for (int i = 0; i < 8; ++i) {
        std::string next = str(boost::format("heading%03d") % i);
        if (!previous.empty()) {
            fixture.node->removeAnimation(previous);
        }
        fixture.overlay(next);
        previous = next;
        EXPECT_EQ(fixture.node->animationChannelCount(), 2u) << "after " << next;
    }

    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact01"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("heading007"));
}

TEST(ModelSceneNode, should_play_single_fire_forget_animation) {
    // given
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);

    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::fireForget));
    modelSceneNode->update(1.25f);

    // then
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(1ll, channels.size());
    EXPECT_EQ(1.0f, channels[0].time);
    EXPECT_TRUE(channels[0].finished);
    const NamedNode rootSceneNode(*modelSceneNode, "root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    const glm::vec4 rootPosition {rootSceneNode.localTransform()[3]};
    EXPECT_NEAR(1.0f, rootPosition.x, 1e-5);
    EXPECT_NEAR(2.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(3.0f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_retarget_external_animation_root_to_live_model_root) {
    // given: retail stunt animations carry placement on a proxy model root,
    // while the live participant uses its appearance model's root name.
    TestScene test;

    auto liveRoot = std::make_shared<ModelNode>(
        0, "pmbbs", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto proxyRoot = std::make_shared<ModelNode>(
        0, "m12aa_c01_char01", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    proxyRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    proxyRoot->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 5.0f, 6.0f));

    auto external = newClip(
        "cut003w", 1.0f, 0.0f, "", proxyRoot,
        std::vector<Animation::Event>());
    auto model = std::make_shared<Model>(
        "pmbbs", 0, liveRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when: a clip of another model carries that model's scale
    modelSceneNode->init();
    auto properties = AnimationProperties::fromFlags(AnimationFlags::external);
    properties.scale = 1.0f;
    modelSceneNode->playAnimation(external, nullptr, properties);
    modelSceneNode->update(1.0f);

    // then
    const NamedNode rootSceneNode(*modelSceneNode, "pmbbs");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    const glm::vec4 rootPosition {rootSceneNode.localTransform()[3]};
    EXPECT_NEAR(4.0f, rootPosition.x, 1e-5);
    EXPECT_NEAR(5.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(6.0f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_animate_whole_model_when_animation_root_names_a_missing_node) {
    // given: TSL's planet_04 was copied from planet_03: its animations are
    // still rooted at planet_03, a node planet_04 does not contain, and their
    // node tree, copied with them, is still named after it.
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(
        0, "planet_04", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(
        0, "planet_03", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("zoomin", 1.0f, 0.0f, "planet_03", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("planet_04", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Placeable);

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("zoomin", nullptr, AnimationProperties());
    modelSceneNode->update(0.5f);

    // then
    const NamedNode rootSceneNode(*modelSceneNode, "planet_04");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    const glm::vec4 rootPosition {rootSceneNode.localTransform()[3]};
    EXPECT_NEAR(0.5f, rootPosition.x, 1e-5);
    EXPECT_NEAR(1.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(1.5f, rootPosition.z, 1e-5);
}

static void addPositionTrack(ModelNode &node, glm::vec3 end) {
    node.vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    node.vectorTracks()[ControllerTypes::position].add(1.0f, end);
}

TEST(ModelSceneNode, should_animate_only_the_branch_an_animation_tree_holds) {
    // given: an animation rooted at "arm" holds, as a made animation does,
    // only the branch from the root down to "arm" and below it, with tracks
    // on "arm" and its child "hand"; the model also has a "leg".
    TestScene test;

    auto rootNode = makeNode(0, "root_node", true, nullptr);
    auto arm = makeNode(1, "arm", true, rootNode.get());
    makeNode(2, "hand", true, arm.get());
    makeNode(3, "leg", true, rootNode.get());

    auto animRootNode = makeNode(0, "root_node", false, nullptr);
    auto animArm = makeNode(1, "arm", false, animRootNode.get());
    auto animHand = makeNode(2, "hand", false, animArm.get());
    addPositionTrack(*animArm, glm::vec3(1.0f, 2.0f, 3.0f));
    addPositionTrack(*animHand, glm::vec3(4.0f, 5.0f, 6.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("wave", 1.0f, 0.0f, "arm", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("wave", nullptr, AnimationProperties());
    modelSceneNode->update(1.0f);

    // then
    const NamedNode armSceneNode(*modelSceneNode, "arm");
    const NamedNode handSceneNode(*modelSceneNode, "hand");
    const NamedNode legSceneNode(*modelSceneNode, "leg");
    ASSERT_TRUE(static_cast<bool>(armSceneNode));
    ASSERT_TRUE(static_cast<bool>(handSceneNode));
    ASSERT_TRUE(static_cast<bool>(legSceneNode));
    EXPECT_NEAR(1.0f, armSceneNode.localTransform()[3].x, 1e-5);
    EXPECT_NEAR(2.0f, armSceneNode.localTransform()[3].y, 1e-5);
    EXPECT_NEAR(3.0f, armSceneNode.localTransform()[3].z, 1e-5);
    EXPECT_NEAR(4.0f, handSceneNode.localTransform()[3].x, 1e-5);
    EXPECT_NEAR(5.0f, handSceneNode.localTransform()[3].y, 1e-5);
    EXPECT_NEAR(6.0f, handSceneNode.localTransform()[3].z, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode.localTransform()[3].x, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode.localTransform()[3].y, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode.localTransform()[3].z, 1e-5);
}

TEST(ModelSceneNode, should_not_animate_nodes_above_the_models_animation_root) {
    // given: a model whose animation root is its "body", below its root; the
    // animation carries tracks on both.
    TestScene test;

    auto rootNode = makeNode(0, "root_node", false, nullptr);
    makeNode(1, "body", true, rootNode.get());

    auto animRootNode = makeNode(0, "root_node", false, nullptr);
    auto animBody = makeNode(1, "body", false, animRootNode.get());
    addPositionTrack(*animRootNode, glm::vec3(7.0f, 8.0f, 9.0f));
    addPositionTrack(*animBody, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("move", 1.0f, 0.0f, "", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("move", nullptr, AnimationProperties());
    modelSceneNode->update(1.0f);

    // then
    const NamedNode rootSceneNode(*modelSceneNode, "root_node");
    const NamedNode bodySceneNode(*modelSceneNode, "body");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    ASSERT_TRUE(static_cast<bool>(bodySceneNode));
    EXPECT_NEAR(0.0f, rootSceneNode.localTransform()[3].x, 1e-5);
    EXPECT_NEAR(0.0f, rootSceneNode.localTransform()[3].y, 1e-5);
    EXPECT_NEAR(0.0f, rootSceneNode.localTransform()[3].z, 1e-5);
    EXPECT_NEAR(1.0f, bodySceneNode.localTransform()[3].x, 1e-5);
    EXPECT_NEAR(2.0f, bodySceneNode.localTransform()[3].y, 1e-5);
    EXPECT_NEAR(3.0f, bodySceneNode.localTransform()[3].z, 1e-5);
}

TEST(ModelSceneNode, should_apply_external_stunt_tracks_to_an_attached_appearance_head) {
    // given: Game 5's cut003w proxy has no local clip on pmhb05, but carries
    // matching facial nodes whose tracks close the player's eyes.
    TestScene test;

    auto bodyRoot = std::make_shared<ModelNode>(
        0, "pmbbs", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto headHook = std::make_shared<ModelNode>(
        1, "headhook", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, bodyRoot.get());
    bodyRoot->addChild(headHook);
    auto accessoryHook = std::make_shared<ModelNode>(
        2, "accessoryhook", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, bodyRoot.get());
    bodyRoot->addChild(accessoryHook);

    // A head animates from its neck down, not at its root.
    auto headRoot = std::make_shared<ModelNode>(
        0, "pmhb05", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto eyelid = std::make_shared<ModelNode>(
        1, "eyeLid", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, headRoot.get());
    headRoot->addChild(eyelid);

    auto proxyRoot = std::make_shared<ModelNode>(
        0, "m12aa_c01_char01", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    proxyRoot->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 5.0f, 6.0f));
    auto proxyEyelid = std::make_shared<ModelNode>(
        1, "eyeLid", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, proxyRoot.get());
    proxyEyelid->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(0.0f, 0.0f, -0.25f));
    proxyRoot->addChild(proxyEyelid);

    auto external = newClip(
        "cut003w", 1.0f, 0.0f, "", proxyRoot,
        std::vector<Animation::Event>());
    auto bodyModel = std::make_shared<Model>(
        "pmbbs", 0, bodyRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto headModel = std::make_shared<Model>(
        "pmhb05", 0, headRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto accessoryRoot = std::make_shared<ModelNode>(
        0, "unrelated_root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto accessoryAnimRoot = std::make_shared<ModelNode>(
        0, "unrelated_root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto accessoryOverlay = newClip(
        "local_overlay", 1.0f, 0.0f, "", accessoryAnimRoot,
        std::vector<Animation::Event>());
    auto accessoryModel = std::make_shared<Model>(
        "unrelated_creature_attachment", 0, accessoryRoot,
        std::vector<std::shared_ptr<Animation>> {accessoryOverlay}, "", 1.0f);
    auto body = test.makeNode<ModelSceneNode>(bodyModel, ModelUsage::Creature);
    auto head = test.makeNode<ModelSceneNode>(headModel, ModelUsage::Creature);
    auto accessory = test.makeNode<ModelSceneNode>(accessoryModel, ModelUsage::Creature);

    // when
    body->init();
    head->init();
    accessory->init();
    body->attach("headhook", head);
    body->attach("accessoryhook", accessory);
    accessory->playAnimation(
        "local_overlay", nullptr,
        AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    // A clip of another model carries that model's scale.
    auto properties = AnimationProperties::fromFlags(AnimationFlags::propagate | AnimationFlags::external);
    properties.scale = 1.0f;
    body->playAnimation(external, nullptr, properties);
    body->update(1.0f);

    // then
    const NamedNode bodyRootNode(*body, "pmbbs");
    const NamedNode headRootNode(*head, "pmhb05");
    const NamedNode eyelidNode(*head, "eyeLid");
    ASSERT_TRUE(static_cast<bool>(bodyRootNode));
    ASSERT_TRUE(static_cast<bool>(headRootNode));
    ASSERT_TRUE(static_cast<bool>(eyelidNode));
    EXPECT_NEAR(4.0f, bodyRootNode.localTransform()[3].x, 1e-5);
    EXPECT_NEAR(5.0f, bodyRootNode.localTransform()[3].y, 1e-5);
    EXPECT_NEAR(6.0f, bodyRootNode.localTransform()[3].z, 1e-5);
    EXPECT_NEAR(0.0f, headRootNode.localTransform()[3].x, 1e-5);
    EXPECT_NEAR(-0.25f, eyelidNode.localTransform()[3].z, 1e-5);
    EXPECT_EQ("local_overlay", accessory->activeAnimationName());
    EXPECT_EQ(1u, accessory->animationChannels().size());
}

TEST(SceneInitializer, turns_the_room_half_round_about_the_up_axis) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    auto roomRootNode = std::make_shared<ModelNode>(0, "room_root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto roomModel = std::make_shared<Model>("gui_room", 0, roomRootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    roomModel->init();
    auto room = test.scene->newModel(roomModel, ModelUsage::Room);

    gui::SceneInitializer(*test.scene)
        .room(room)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    // A half turn about Z takes +X to -X and +Y to -Y and leaves Z as it is.
    const glm::mat4 &transform = room->localTransform();
    const glm::vec3 x = transform * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 y = transform * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    const glm::vec3 z = transform * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
    EXPECT_NEAR(-1.0f, x.x, 1e-5);
    EXPECT_NEAR(0.0f, x.y, 1e-5);
    EXPECT_NEAR(0.0f, y.x, 1e-5);
    EXPECT_NEAR(-1.0f, y.y, 1e-5);
    EXPECT_NEAR(1.0f, z.z, 1e-5);
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[3])), 1e-5);
}

TEST(ModelSceneNode, a_loop_started_past_its_length_starts_that_far_round_it) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);
    modelSceneNode->init();

    // A loop asked to start two and a half lengths in starts half way round.
    auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
    properties.startTime = 2.5f;
    modelSceneNode->playAnimation("some_animation", nullptr, properties);

    auto &channels = modelSceneNode->animationChannels();
    ASSERT_EQ(1ll, channels.size());
    EXPECT_NEAR(0.5f, channels[0].time, 1e-5);
    EXPECT_FALSE(channels[0].finished);
}

namespace {

// A model with one second-long animation moving its root, and a second model
// of the same build to attach to it.
struct LoopingModelFixture : TestScene {
    std::shared_ptr<ModelSceneNode> body;
    std::shared_ptr<ModelSceneNode> head;

    LoopingModelFixture() {
        body = newModel("some_body", true);
        head = newModel("some_head", false);
    }

    std::shared_ptr<ModelSceneNode> newModel(const std::string &name, bool hook) {
        auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        if (hook) {
            rootNode->addChild(std::make_shared<ModelNode>(1, "headhook", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get()));
        }
        auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
        auto animations = std::vector<std::shared_ptr<Animation>> {
            newClip("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};
        auto model = std::make_shared<Model>(name, 0, rootNode, animations, "", 1.0f);
        auto node = makeNode<ModelSceneNode>(model, ModelUsage::Creature);
        node->init();
        return node;
    }
};

} // namespace

TEST(ModelSceneNode, an_ended_loop_plays_to_its_end_and_holds_there_on_attachments_too) {
    LoopingModelFixture fixture;
    fixture.body->attach("headhook", fixture.head);
    fixture.body->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    fixture.body->update(0.25f);

    fixture.body->endAnimationLoop("Some_Animation");
    for (auto *node : {fixture.body.get(), fixture.head.get()}) {
        auto &channels = node->animationChannels();
        ASSERT_EQ(1ll, channels.size());
        EXPECT_FALSE(channels[0].properties.flags & AnimationFlags::loop);
        EXPECT_TRUE(channels[0].properties.flags & AnimationFlags::hold);
    }

    // Past the end of the round it was in, the animation stops at its end
    // rather than starting another.
    fixture.body->update(1.0f);
    for (auto *node : {fixture.body.get(), fixture.head.get()}) {
        auto &channels = node->animationChannels();
        ASSERT_EQ(1ll, channels.size());
        EXPECT_NEAR(1.0f, channels[0].time, 1e-5);
        EXPECT_TRUE(channels[0].finished);
    }
}

TEST(ModelSceneNode, an_animation_signals_the_events_at_the_end_it_starts_from_once) {
    LoopingModelFixture fixture;
    const auto animation = std::make_shared<Animation>("with_events", 1.0f, 0.0f, "root_node", AnimationTree {}, std::vector<Animation::Event> {{0.0f, "first"}, {1.0f, "last"}});
    auto signalled = [&](float speed, float startTime) {
        EventRecorder listener;
        fixture.body->setAnimationEventListener(listener);
        auto properties = AnimationProperties::fromFlags(0);
        properties.speed = speed;
        properties.scale = 1.0f;
        properties.startTime = startTime;
        fixture.body->playAnimation(animation, nullptr, properties);
        fixture.body->update(0.0f);
        fixture.body->update(0.25f);
        fixture.body->update(0.25f);
        fixture.scene->update(0.0f);
        fixture.body->clearAnimationEventListener();
        return listener.names;
    };

    EXPECT_EQ(std::vector<std::string> {"first"}, signalled(1.0f, 0.0f));
    EXPECT_EQ(std::vector<std::string> {"last"}, signalled(-1.0f, 0.0f));
    EXPECT_TRUE(signalled(1.0f, 0.25f).empty());
    EXPECT_TRUE(signalled(0.0f, 0.0f).empty());
}

TEST(ModelSceneNode, a_finished_blended_animation_that_holds_is_kept) {
    LoopingModelFixture fixture;
    fixture.body->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::blend | AnimationFlags::hold));
    fixture.body->update(2.0f);
    fixture.body->update(0.1f);

    auto &channels = fixture.body->animationChannels();
    ASSERT_EQ(1ll, channels.size());
    EXPECT_TRUE(channels[0].finished);
    EXPECT_NEAR(1.0f, channels[0].time, 1e-5);
}

TEST(ModelSceneNode, a_finished_blended_animation_that_does_not_hold_is_let_go) {
    LoopingModelFixture fixture;
    fixture.body->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::blend));
    fixture.body->update(2.0f);
    fixture.body->update(0.1f);

    // The model has no default animation to fall back on.
    EXPECT_TRUE(fixture.body->animationChannels().empty());
}

TEST(ModelSceneNode, should_play_single_looping_animation) {
    // given
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.25f);

    // then: the loop carries the time it ran over into its next round
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(1ll, channels.size());
    EXPECT_NEAR(0.25f, channels[0].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    const NamedNode rootSceneNode(*modelSceneNode, "root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    const glm::vec4 rootPosition {rootSceneNode.localTransform()[3]};
    EXPECT_NEAR(0.25f, rootPosition.x, 1e-5);
    EXPECT_NEAR(0.5f, rootPosition.y, 1e-5);
    EXPECT_NEAR(0.75f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_compose_world_transforms_of_animated_chain_and_attachment) {
    // given
    TestScene test;

    auto root = std::make_shared<ModelNode>(
        0, "root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto spine = std::make_shared<ModelNode>(
        1, "spine", glm::vec3(0.0f, 0.0f, 1.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
    root->addChild(spine);
    auto hook = std::make_shared<ModelNode>(
        2, "hook", glm::vec3(0.0f, 1.0f, 0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, spine.get());
    spine->addChild(hook);

    // Both the root and a node beneath it move, so the hook's world position
    // depends on two animated ancestors.
    auto animRoot = std::make_shared<ModelNode>(
        0, "root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(2.0f, 0.0f, 0.0f));
    auto animSpine = std::make_shared<ModelNode>(
        1, "spine", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, animRoot.get());
    animSpine->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f, 0.0f, 3.0f));
    animSpine->quaternionTracks()[ControllerTypes::orientation].add(
        0.0f, glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
    animRoot->addChild(animSpine);
    auto animation = newClip(
        "pose", 1.0f, 0.0f, "root", animRoot, std::vector<Animation::Event>());

    auto bodyModel = std::make_shared<Model>(
        "body", 0, root,
        std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    auto propRoot = std::make_shared<ModelNode>(
        0, "prop", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto propModel = std::make_shared<Model>(
        "prop", 0, propRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto body = test.makeNode<ModelSceneNode>(bodyModel, ModelUsage::Creature);
    auto prop = test.makeNode<ModelSceneNode>(propModel, ModelUsage::Creature);

    // when
    body->init();
    prop->init();
    body->attach("hook", prop);
    body->setLocalTransform(glm::translate(glm::vec3(10.0f, 0.0f, 0.0f)));
    body->playAnimation("pose", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    body->update(0.5f);

    // then
    // Animated positions add to the rest position, so the spine sits at
    // z = 1 + 3. It turns a quarter about Z, so the hook's offset along +Y
    // lands along -X: (10 + 2 - 1, 0, 4).
    const glm::vec3 propOrigin {prop->absoluteTransform()[3]};
    EXPECT_NEAR(11.0f, propOrigin.x, 1e-5);
    EXPECT_NEAR(0.0f, propOrigin.y, 1e-5);
    EXPECT_NEAR(4.0f, propOrigin.z, 1e-5);
}

TEST(ModelSceneNode, should_restart_a_completed_queued_animation_explicitly) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 0.0f, 0.0f));
    auto animation = newClip("presentation", 1.0f, 0.0f, "root_node", animRootNode, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    model->init();

    auto modelSceneNode = test.scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    modelSceneNode->playAnimation("presentation");
    modelSceneNode->update(1.0f);
    ASSERT_TRUE(modelSceneNode->isAnimationFinished());

    modelSceneNode->playAnimation("presentation");
    ASSERT_TRUE(modelSceneNode->isAnimationFinished());
    ASSERT_FLOAT_EQ(1.0f, modelSceneNode->animationChannels().front().time);

    ASSERT_TRUE(modelSceneNode->restartAnimation("presentation"));
    ASSERT_FALSE(modelSceneNode->isAnimationFinished());
    ASSERT_FLOAT_EQ(0.0f, modelSceneNode->animationChannels().front().time);

    modelSceneNode->update(0.25f);
    EXPECT_FALSE(modelSceneNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(0.25f, modelSceneNode->animationChannels().front().time);
    EXPECT_NEAR(1.0f, NamedNode(*modelSceneNode, "root_node").localTransform()[3].x, 1e-5);
}

TEST(ModelSceneNode, should_not_restart_an_animation_that_is_not_queued) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto queued = newClip("queued", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto notQueued = newClip("not_queued", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {queued, notQueued}, "", 1.0f);
    model->init();

    auto modelSceneNode = test.scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    modelSceneNode->playAnimation("queued");
    modelSceneNode->update(0.25f);

    ASSERT_FALSE(modelSceneNode->restartAnimation("not_queued"));
    ASSERT_EQ(1, modelSceneNode->animationChannels().size());
    EXPECT_EQ(queued, modelSceneNode->animationChannels().front().anim);
    EXPECT_FLOAT_EQ(0.25f, modelSceneNode->animationChannels().front().time);
}

TEST(ModelSceneNode, should_restart_only_the_requested_overlay_channel) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto first = newClip("first", 2.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto second = newClip("second", 2.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {first, second}, "", 1.0f);
    model->init();

    auto modelSceneNode = test.scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    auto overlay = AnimationProperties::fromFlags(AnimationFlags::loopOverlay);
    modelSceneNode->playAnimation("first", nullptr, overlay);
    modelSceneNode->playAnimation("second", nullptr, overlay);
    modelSceneNode->update(0.5f);

    ASSERT_TRUE(modelSceneNode->restartAnimation("first"));
    ASSERT_EQ(2, modelSceneNode->animationChannels().size());
    EXPECT_EQ(second, modelSceneNode->animationChannels()[0].anim);
    EXPECT_FLOAT_EQ(0.5f, modelSceneNode->animationChannels()[0].time);
    EXPECT_EQ(first, modelSceneNode->animationChannels()[1].anim);
    EXPECT_FLOAT_EQ(0.0f, modelSceneNode->animationChannels()[1].time);
}

TEST(ModelSceneNode, should_play_two_overlayed_animations) {
    // given
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto dummyNode = std::make_shared<ModelNode>(1, "dummy_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(dummyNode);

    auto anim1RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto anim2RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto anim2DummyNode = std::make_shared<ModelNode>(1, "dummy_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, anim2RootNode.get());
    anim2DummyNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim2DummyNode->vectorTracks()[ControllerTypes::position].add(2.0f, glm::vec3(4.0f, 5.0f, 6.0f));
    anim2RootNode->addChild(anim2DummyNode);

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("animation1", 1.0f, 0.5f, "root_node", anim1RootNode, std::vector<Animation::Event>()),
        newClip("animation2", 2.0f, 0.5f, "root_node", anim2RootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("animation1", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    modelSceneNode->playAnimation("animation2", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    modelSceneNode->update(1.25f);

    // then: the one-second loop carries the time it ran over into its next round
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(2ll, channels.size());
    EXPECT_NEAR(1.25f, channels[0].time, 1e-5);
    EXPECT_NEAR(0.25f, channels[1].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    EXPECT_TRUE(!channels[1].finished);
    const NamedNode rootSceneNode(*modelSceneNode, "root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    const glm::vec4 rootPosition {rootSceneNode.localTransform()[3]};
    EXPECT_NEAR(0.25f, rootPosition.x, 1e-5);
    EXPECT_NEAR(0.5f, rootPosition.y, 1e-5);
    EXPECT_NEAR(0.75f, rootPosition.z, 1e-5);
    const NamedNode dummySceneNode(*modelSceneNode, "dummy_node");
    EXPECT_TRUE(static_cast<bool>(dummySceneNode));
    const glm::vec4 dummyPosition {dummySceneNode.localTransform()[3]};
    EXPECT_NEAR(2.5f, dummyPosition.x, 1e-5);
    EXPECT_NEAR(3.125f, dummyPosition.y, 1e-5);
    EXPECT_NEAR(3.75f, dummyPosition.z, 1e-5);
}

// A keyed scale sizes the node and what hangs from it; the node keeps its
// place under its parent.
TEST(ModelSceneNode, a_scale_key_leaves_a_node_where_it_is) {
    // given
    TestScene test;

    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, true, nullptr);
    auto animRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, false, nullptr);
    animRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    animRoot->floatTracks()[ControllerTypes::scale].add(0.0f, 2.0f);
    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("grow", 1.0f, 0.0f, "root_node", animRoot, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto modelSceneNode = test.scene->newModel(model, ModelUsage::Creature);

    // when
    modelSceneNode->playAnimation("grow", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(0.1f);

    // then
    const glm::mat4 &transform = NamedNode(*modelSceneNode, "root_node").localTransform();
    EXPECT_NEAR(1.0f, transform[3].x, 1e-5);
    EXPECT_NEAR(2.0f, glm::length(glm::vec3(transform[0])), 1e-5);
}

TEST(ModelSceneNode, should_transition_between_two_animations) {
    // given
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto anim1RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto anim2RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim2RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim2RootNode->vectorTracks()[ControllerTypes::position].add(2.0f, glm::vec3(4.0f, 5.0f, 6.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("animation1", 1.0f, 0.5f, "root_node", anim1RootNode, std::vector<Animation::Event>()),
        newClip("animation2", 2.0f, 0.5f, "root_node", anim2RootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("animation1", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    modelSceneNode->playAnimation("animation2", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    modelSceneNode->update(1.25f);

    // then
    auto &channels = modelSceneNode->animationChannels();
    ASSERT_EQ(1ll, channels.size());
    EXPECT_NEAR(1.25f, channels[0].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    const NamedNode rootSceneNode(*modelSceneNode, "root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    const glm::vec4 rootPosition {rootSceneNode.localTransform()[3]};
    EXPECT_NEAR(2.5f, rootPosition.x, 1e-5);
    EXPECT_NEAR(3.125f, rootPosition.y, 1e-5);
    EXPECT_NEAR(3.75f, rootPosition.z, 1e-5);
}

// The share of its way that a node has yet to go once the weight of what pulls
// it has climbed for framesIn frames at kReferenceFrameRate, and then
// fallen for framesOut, by a frame's share of transitionFrames each:
// a frame leaves one less the weight it reaches.
static float shareLeft(int framesIn, int transitionFrames, int framesOut = 0) {
    float left = 1.0f;
    for (int frame = 1; frame <= framesIn; ++frame) {
        left *= 1.0f - static_cast<float>(frame) / transitionFrames;
    }
    for (int frame = framesIn - 1; frame >= framesIn - framesOut; --frame) {
        left *= 1.0f - static_cast<float>(frame) / transitionFrames;
    }
    return left;
}

TEST(ModelSceneNode, should_blend_a_clip_in_alike_at_any_frame_rate) {
    TestScene test;

    // "from" holds the root at the origin, and "to" holds it at (1, 0, 0)
    // and blends in over a quarter of a second.
    const float transitionTime = 0.25f;
    auto makeClip = [](const std::string &name, float x, float transition) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        root->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(x, 0.0f, 0.0f));
        root->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(x, 0.0f, 0.0f));
        return newClip(name, 1.0f, transition, "root_node", root, std::vector<Animation::Event>());
    };
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animations = std::vector<std::shared_ptr<Animation>> {makeClip("from", 0.0f, 0.0f), makeClip("to", 1.0f, transitionTime)};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);

    // The share left a sixth of a second in, frame by frame at kReferenceFrameRate.
    const float left = shareLeft(static_cast<int>(kReferenceFrameRate / 6.0f), static_cast<int>(transitionTime * kReferenceFrameRate));
    // A sixth of a second is a whole number of frames at each rate.
    for (int rate : {30, 60, 120, 144, 240}) {
        auto node = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);
        node->init();
        const float frameTime = 1.0f / static_cast<float>(rate);
        node->playAnimation("from", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
        node->update(frameTime);
        node->playAnimation("to", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
        float x = NamedNode(*node, "root_node").localTransform()[3].x;
        bool movesEveryFrame = true;
        for (int frame = 0; frame < rate / 6; ++frame) {
            node->update(frameTime);
            const float next = NamedNode(*node, "root_node").localTransform()[3].x;
            movesEveryFrame = movesEveryFrame && next > x;
            x = next;
        }
        EXPECT_TRUE(movesEveryFrame) << rate << " frames a second";
        EXPECT_NEAR(1.0f - left, x, 1e-4) << rate << " frames a second";
    }
}

// A clip keys an emitter's particle alpha and colour as it keys a position,
// and blends them in over its transition.
TEST(ModelSceneNode, should_key_an_emitters_alpha_and_colour_and_blend_them_in) {
    TestScene test;

    // "from" keys the alpha at 0 and the colour black; "to" keys the alpha at
    // 1 and an arbitrary colour, and blends in over a quarter of a second.
    const glm::vec3 toColor(1.0f, 0.5f, 0.25f);
    auto makeClip = [](const std::string &name, float alpha, glm::vec3 color, float transition) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        auto emitter = std::make_shared<ModelNode>(1, "emitter", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
        emitter->floatTracks()[ControllerTypes::alphaStart].add(0.0f, alpha);
        emitter->vectorTracks()[ControllerTypes::colorStart].add(0.0f, color);
        root->addChild(emitter);
        return newClip(name, 1.0f, transition, "root_node", root, std::vector<Animation::Event>());
    };
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    addEmitterNode(*rootNode, 1, "emitter", ModelNode::Emitter::UpdateMode::Fountain, 1.0f);
    auto animations = std::vector<std::shared_ptr<Animation>> {makeClip("from", 0.0f, glm::vec3(0.0f), 0.0f), makeClip("to", 1.0f, toColor, 0.25f)};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto node = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);
    node->init();
    auto &emitter = static_cast<EmitterSceneNode &>(*node->findPart("emitter"));
    const float frameTime = 1.0f / kReferenceFrameRate;

    // A clip with no transition sets both at once.
    node->playAnimation("from", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    node->update(frameTime);
    EXPECT_FLOAT_EQ(0.0f, emitter.animatedValue(ControllerTypes::alphaStart).x);
    EXPECT_EQ(glm::vec3(0.0f), emitter.animatedValue(ControllerTypes::colorStart));

    // One frame into the next clip's transition, both have moved part of the
    // way, by the same share.
    node->playAnimation("to", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    node->update(frameTime);
    const float share = emitter.animatedValue(ControllerTypes::alphaStart).x;
    EXPECT_GT(share, 0.0f);
    EXPECT_LT(share, 1.0f);
    const glm::vec3 color = emitter.animatedValue(ControllerTypes::colorStart);
    for (int i = 0; i < 3; ++i) {
        EXPECT_NEAR(share * toColor[i], color[i], 1e-5f) << "component " << i;
    }

    // Once the transition is over, both are the clip's.
    node->update(0.5f);
    EXPECT_FLOAT_EQ(1.0f, emitter.animatedValue(ControllerTypes::alphaStart).x);
    EXPECT_EQ(toColor, emitter.animatedValue(ControllerTypes::colorStart));
}

// A clip replaced in the frame it started never posed, and the clip that
// replaced it blends in from the pose the model shows.
TEST(ModelSceneNode, should_blend_in_past_a_clip_replaced_before_it_posed) {
    TestScene test;

    // Each clip moves the root from the origin to its end over a second, and
    // blends in over half a second.
    const float transitionTime = 0.5f;
    auto makeClip = [transitionTime](const std::string &name, const glm::vec3 &end) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        root->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        root->vectorTracks()[ControllerTypes::position].add(1.0f, end);
        return newClip(name, 1.0f, transitionTime, "root_node", root, std::vector<Animation::Event>());
    };
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animations = std::vector<std::shared_ptr<Animation>> {
        makeClip("first", glm::vec3(1.0f)),
        makeClip("second", glm::vec3(2.0f)),
        makeClip("third", glm::vec3(3.0f))};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto node = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);
    node->init();
    node->playAnimation("first", nullptr, AnimationProperties::fromFlags(AnimationFlags::blend));
    node->update(1.0f);

    node->playAnimation("second", nullptr, AnimationProperties::fromFlags(AnimationFlags::blend));
    node->playAnimation("third", nullptr, AnimationProperties::fromFlags(AnimationFlags::blend));
    node->update(kReferenceFrameTime);

    // One reference frame into its transition, "third" has pulled the root
    // its weight's share of the way from where "first" left it toward its own
    // pose.
    const float weight = kReferenceFrameTime / transitionTime;
    const float target = 3.0f * kReferenceFrameTime;
    EXPECT_NEAR(1.0f + weight * (target - 1.0f), NamedNode(*node, "root_node").localTransform()[3].x, 1e-5);
}

namespace {

// A model with two child nodes under its root: "arm", at rest at a point along
// x, and "spark", an emitter whose particles live a second and start at an
// alpha of 0.
struct BlendFixture : TestScene {
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;

    explicit BlendFixture(std::vector<std::shared_ptr<Animation>> clips, float armRest = 0.0f) {
        auto root = graphics::makeNode(0, "root_node", true, nullptr);
        root->addChild(std::make_shared<ModelNode>(1, "arm", glm::vec3(armRest, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get()));
        addEmitterNode(*root, 2, "spark", ModelNode::Emitter::UpdateMode::Fountain, 1.0f);
        model = std::make_shared<Model>("some_model", 0, root, std::move(clips), "", 1.0f);
        node = makeNode<ModelSceneNode>(model, ModelUsage::Creature);
        node->init();
    }

    void play(const std::string &clip, int flags) {
        node->playAnimation(clip, nullptr, AnimationProperties::fromFlags(flags));
    }

    float x(const std::string &nodeName) const {
        return NamedNode(*node, nodeName).localTransform()[3].x;
    }

    /** The alpha the spark's particles start at. */
    float alpha() const {
        return static_cast<EmitterSceneNode &>(*node->findPart("spark")).animatedValue(ControllerTypes::alphaStart).x;
    }

    /** The way the arm points, in degrees about z. */
    float degrees() const {
        const glm::mat4 &transform = NamedNode(*node, "arm").localTransform();
        return glm::degrees(std::atan2(transform[0].y, transform[0].x));
    }

    void run(int frames, float frameTime = kReferenceFrameTime) {
        for (int frame = 0; frame < frames; ++frame) {
            node->update(frameTime);
        }
    }

    /** Plays a looping clip for a frame: one with no transition has the model in its pose then. */
    void startIn(const std::string &clip) {
        play(clip, AnimationFlags::loopBlend);
        run(1);
    }

    /** Has the clips changed, and expects the arm and the spark where they were. */
    void expectStill(const std::function<void()> &change, float little = 1e-5f) {
        const float armBefore = x("arm");
        const float alphaBefore = alpha();
        change();
        node->update(0.0f);
        EXPECT_NEAR(armBefore, x("arm"), little);
        EXPECT_NEAR(alphaBefore, alpha(), little);
    }

    /** Runs a frame, and gives how far the arm turned in it, in degrees about z. */
    float turnInFrame() {
        const float before = degrees();
        run(1);
        return std::remainder(degrees() - before, 360.0f);
    }
};

/** The nodes of a clip of the model above. */
struct ClipNodes {
    std::shared_ptr<ModelNode> root {graphics::makeNode(0, "root_node", false, nullptr)};
    std::shared_ptr<ModelNode> arm {graphics::makeNode(1, "arm", false, root.get())};
    std::shared_ptr<ModelNode> spark {graphics::makeNode(2, "spark", false, root.get())};
};

// A clip of the model above that holds each node it keys at a point along x,
// or the spark at an alpha, for its whole length, and blends in over its
// transition time. The tests pick transition times that are arbitrary, but many
// frames long so a blend shows.
std::shared_ptr<Animation> makeHoldClip(const std::string &name, float length, float transitionTime, const std::vector<std::pair<std::string, float>> &xByNode) {
    const ClipNodes nodes;
    for (const auto &[nodeName, x] : xByNode) {
        if (nodeName == "spark") {
            auto &track = nodes.spark->floatTracks()[ControllerTypes::alphaStart];
            track.add(0.0f, x);
            track.add(length, x);
            continue;
        }
        auto &track = (nodeName == "arm" ? nodes.arm : nodes.root)->vectorTracks()[ControllerTypes::position];
        track.add(0.0f, glm::vec3(x, 0.0f, 0.0f));
        track.add(length, glm::vec3(x, 0.0f, 0.0f));
    }
    return newClip(name, length, transitionTime, "root_node", nodes.root, std::vector<Animation::Event>());
}

// A clip of the model above in which the arm moves along x and turns about z,
// steadily from one end of the clip to the other, and a value of the spark
// changes with it.
std::shared_ptr<Animation> makeMovingClip(const std::string &name, float length, float transitionTime, float fromX, float toX, float fromDegrees, float toDegrees) {
    const ClipNodes nodes;
    nodes.arm->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(fromX, 0.0f, 0.0f));
    nodes.arm->vectorTracks()[ControllerTypes::position].add(length, glm::vec3(toX, 0.0f, 0.0f));
    nodes.spark->floatTracks()[ControllerTypes::alphaStart].add(0.0f, 0.1f * fromX);
    nodes.spark->floatTracks()[ControllerTypes::alphaStart].add(length, 0.1f * toX);
    // A key every quarter turn or less, so that each step goes the right way.
    const int steps = 1 + static_cast<int>(std::abs(toDegrees - fromDegrees) / 90.0f);
    for (int step = 0; step <= steps; ++step) {
        const float share = static_cast<float>(step) / steps;
        nodes.arm->quaternionTracks()[ControllerTypes::orientation].add(share * length, glm::angleAxis(glm::radians(glm::mix(fromDegrees, toDegrees, share)), glm::vec3(0.0f, 0.0f, 1.0f)));
    }
    return newClip(name, length, transitionTime, "root_node", nodes.root, std::vector<Animation::Event>());
}

} // namespace

// A new body stands in its rest pose, arms out, and no clip blends in from
// that: not one that replaces another before either has posed the body, nor one
// that comes in under a layer.
TEST(ModelSceneNode, should_start_a_clip_in_full_on_a_body_no_base_clip_has_posed) {
    const float transitionTime = 0.5f;
    BlendFixture fixture({makeHoldClip("pause", 1.0f, transitionTime, {{"arm", 1.0f}}),
                          makeHoldClip("sit", 1.0f, transitionTime, {{"arm", 2.0f}}),
                          makeHoldClip("talk", 1.0f, 0.0f, {{"spark", 1.0f}})});
    fixture.play("talk", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(1);
    fixture.play("pause", AnimationFlags::loopBlend);
    fixture.startIn("sit");

    EXPECT_NEAR(2.0f, fixture.x("arm"), 1e-5);
}

// A clip taken off leaves the body in its last pose, and a clip played next
// blends in from there: the same one started over too.
TEST(ModelSceneNode, should_blend_in_from_the_pose_of_a_clip_taken_off) {
    const int transitionFrames = 10;
    BlendFixture fixture({makeMovingClip("shot", 0.5f, transitionFrames * kReferenceFrameTime, 0.0f, 2.0f, 0.0f, 0.0f)});
    const int once = AnimationFlags::blend | AnimationFlags::hold;
    fixture.play("shot", once);
    // The clip is thirty frames long, and holds its end.
    fixture.run(40);
    ASSERT_NEAR(2.0f, fixture.x("arm"), 1e-5);

    ASSERT_TRUE(fixture.node->removeAnimation("shot"));
    fixture.play("shot", once);
    fixture.run(1);

    // A frame in, the clip has the arm at a thirtieth of its way.
    const float target = 2.0f / 30.0f;
    EXPECT_NEAR(2.0f + (target - 2.0f) / transitionFrames, fixture.x("arm"), 1e-4);
}

// A clip that leaves the root at rest, blending in over one that moved it,
// pulls the root back to rest over its transition.
TEST(ModelSceneNode, should_pull_the_root_back_to_rest_under_a_clip_that_does_not_move_it) {
    const float transitionTime = 0.5f;
    BlendFixture fixture({makeHoldClip("placed", 1.0f, 0.0f, {{"root_node", 1.0f}}),
                          makeHoldClip("standing", 1.0f, transitionTime, {{"arm", 0.0f}})});
    fixture.play("placed", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    ASSERT_NEAR(1.0f, fixture.x("root_node"), 1e-5);

    fixture.play("standing", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    // One reference frame in, the root has come its weight's share of the way
    // back to rest.
    EXPECT_NEAR(1.0f - kReferenceFrameTime / transitionTime, fixture.x("root_node"), 1e-5);
}

// A clip replaced while it blends in leaves the nodes the next clip does not
// key where they show.
TEST(ModelSceneNode, should_leave_a_node_where_it_shows_when_its_blend_is_replaced) {
    const float transitionTime = 0.5f;
    BlendFixture fixture({makeHoldClip("first", 1.0f, 0.0f, {{"arm", 1.0f}}),
                          makeHoldClip("second", 1.0f, transitionTime, {{"arm", 2.0f}}),
                          makeHoldClip("third", 1.0f, transitionTime, {{"root_node", 0.0f}})});
    fixture.play("first", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    fixture.play("second", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    const float shown = 1.0f + kReferenceFrameTime / transitionTime;
    ASSERT_NEAR(shown, fixture.x("arm"), 1e-5);

    fixture.play("third", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    EXPECT_NEAR(shown, fixture.x("arm"), 1e-5);
}

// Some bodies number two of their nodes alike. Each takes the number's track
// from its own rest, and a blend pulls each once a frame.
TEST(ModelSceneNode, should_animate_every_node_of_a_number) {
    const float transitionTime = 0.5f;
    BlendFixture fixture({});
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, true, nullptr);
    root->addChild(std::make_shared<ModelNode>(1, "arm", glm::vec3(0.0f), identity, true, root.get()));
    root->addChild(std::make_shared<ModelNode>(1, "twin", glm::vec3(0.0f, 4.0f, 0.0f), identity, true, root.get()));
    std::vector<std::shared_ptr<Animation>> clips {makeHoldClip("first", 1.0f, 0.0f, {{"arm", 1.0f}}),
                                                   makeHoldClip("second", 1.0f, transitionTime, {{"arm", 2.0f}})};
    auto model = std::make_shared<Model>("some_model", 0, root, std::move(clips), "", 1.0f);
    fixture.node = fixture.scene->newModel(model, ModelUsage::Creature);

    fixture.play("first", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    fixture.play("second", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    const float shown = 1.0f + kReferenceFrameTime / transitionTime;
    EXPECT_NEAR(shown, fixture.x("arm"), 1e-5);
    EXPECT_NEAR(shown, fixture.x("twin"), 1e-5);
    EXPECT_NEAR(4.0f, NamedNode(*fixture.node, "twin").localTransform()[3].y, 1e-5);
}

// A clip's node moves the node of its number under the node its parent moves,
// so one number under two parents is two nodes. Of two in the clip under one
// parent the first moves it. Nothing moves a node below one the clip lacks, or
// one whose track has no keys.
TEST(ModelSceneNode, should_match_a_node_under_the_parent_its_clip_has_it_under) {
    const auto addKeyed = [](ModelNode &parent, uint16_t number, float x) {
        auto node = makeNode(number, "", true, &parent);
        node->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(x, 0.0f, 0.0f));
        return node;
    };
    // The model has the clip's branches the other way round, and one more.
    auto root = makeNode(0, "root", true, nullptr);
    auto modelTail = makeNode(3, "tail", true, root.get());
    makeNode(5, "tail_tip", true, modelTail.get());
    auto modelRight = makeNode(2, "right", true, root.get());
    makeNode(5, "right_tip", true, modelRight.get());
    auto modelLeft = makeNode(1, "left", true, root.get());
    makeNode(5, "left_tip", true, modelLeft.get());
    makeNode(2, "left_other", true, modelLeft.get()); // the number of the clip's next branch
    makeNode(6, "loose", true, root.get());
    auto clipRoot = makeNode(0, "root", true, nullptr);
    auto left = addKeyed(*clipRoot, 1, 10.0f);
    addKeyed(*addKeyed(*left, 4, 20.0f), 5, 30.0f);
    addKeyed(*left, 5, 1.0f);
    auto right = addKeyed(*clipRoot, 2, 11.0f);
    addKeyed(*right, 5, 2.0f);
    addKeyed(*right, 5, 3.0f);
    makeNode(6, "", true, clipRoot.get())->vectorTracks()[ControllerTypes::position];
    auto clip = newClip("clip", 1.0f, 0.0f, "", clipRoot, std::vector<Animation::Event>());
    TestScene test;
    auto node = test.makeNode<ModelSceneNode>(std::make_shared<Model>("some_model", 0, root, std::vector<std::shared_ptr<Animation>> {clip}, "", 1.0f), ModelUsage::Creature);
    node->init();
    // A track without keys leaves the node where the clip below has it.
    holdNode(*node, "loose", {.place = glm::vec3(7.0f, 0.0f, 0.0f)});

    node->playAnimation("clip", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    node->update(1.0f);

    const auto x = [&node](const std::string &name) { return NamedNode(*node, name).localTransform()[3].x; };
    EXPECT_EQ(10.0f, x("left"));
    EXPECT_EQ(1.0f, x("left_tip"));
    EXPECT_EQ(0.0f, x("left_other"));
    EXPECT_EQ(11.0f, x("right"));
    EXPECT_EQ(2.0f, x("right_tip"));
    EXPECT_EQ(0.0f, x("tail"));
    EXPECT_EQ(0.0f, x("tail_tip"));
    EXPECT_EQ(7.0f, x("loose"));
}

// A node's pose is its size, then its turn, then its place, in a clip as in a
// blend into it from another.
TEST(ModelSceneNode, should_pose_a_node_by_its_size_turn_and_place) {
    // Arbitrary poses, turned about different axes.
    const Stance from {.place = glm::vec3(1.0f, 2.0f, 3.0f), .turn = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f))), .size = 1.5f};
    const Stance to {.place = glm::vec3(-2.0f, 0.5f, 4.0f), .turn = glm::angleAxis(1.1f, glm::normalize(glm::vec3(-1.0f, 0.5f, 2.0f))), .size = 0.75f};
    const float transitionTime = 0.5f;
    const auto makePosedClip = [transitionTime](const std::string &name, const Stance &pose) {
        const ClipNodes nodes;
        nodes.arm->vectorTracks()[ControllerTypes::position].add(0.0f, pose.place);
        nodes.arm->quaternionTracks()[ControllerTypes::orientation].add(0.0f, pose.turn);
        nodes.arm->floatTracks()[ControllerTypes::scale].add(0.0f, pose.size);
        return newClip(name, 1.0f, transitionTime, "root_node", nodes.root, std::vector<Animation::Event>());
    };
    BlendFixture fixture({makePosedClip("from", from), makePosedClip("to", to)});
    auto expectPose = [&fixture](const Stance &pose) { expectAt(pose.transform(), NamedNode(*fixture.node, "arm").localTransform()); };

    fixture.startIn("from");
    expectPose(from);

    fixture.startIn("to");
    const float weight = kReferenceFrameTime / transitionTime;
    expectPose({.place = glm::mix(from.place, to.place, weight), .turn = glm::slerp(from.turn, to.turn, weight), .size = glm::mix(from.size, to.size, weight)});

    fixture.node->update(transitionTime);
    expectPose(to);
}

// A clip that ends before it has blended in keeps blending in from its last
// pose.
TEST(ModelSceneNode, should_keep_blending_in_a_clip_that_ends_first) {
    const float transitionTime = 0.5f;
    // Arbitrary, but the run outlasts the clip and stops short of the
    // transition.
    const int framesLong = 3;
    const int framesRun = 6;
    BlendFixture fixture({makeHoldClip("pause", 1.0f, 0.0f, {{"arm", 1.0f}}),
                          makeHoldClip("short", framesLong * kReferenceFrameTime, transitionTime, {{"arm", 2.0f}})});
    fixture.play("pause", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    fixture.play("short", AnimationFlags::blend);
    fixture.run(framesRun);

    const int transitionFrames = static_cast<int>(transitionTime * kReferenceFrameRate);
    EXPECT_NEAR(2.0f - shareLeft(framesRun, transitionFrames), fixture.x("arm"), 1e-5);
    // Once in, it goes, and the arm stays.
    fixture.run(transitionFrames);
    EXPECT_FALSE(fixture.node->isAnimationPlaying("short"));
    EXPECT_NEAR(2.0f, fixture.x("arm"), 1e-5);
}

// A layer over a node nothing beneath it animates pulls the node in, and on
// while it fades out, on the course it takes at kReferenceFrameRate.
TEST(ModelSceneNode, should_pull_a_layer_in_and_out_alike_at_any_frame_rate) {
    const float transitionTime = 0.5f;
    // Arbitrary, but short of the transition time, and a whole number of
    // frames at each rate below.
    const float elapsed = 1.0f / 6.0f;

    const int referenceFrames = static_cast<int>(std::lround(elapsed * kReferenceFrameRate));
    const int transitionFrames = static_cast<int>(transitionTime * kReferenceFrameRate);
    const float leftIn = shareLeft(referenceFrames, transitionFrames);
    const float leftOut = shareLeft(referenceFrames, transitionFrames, referenceFrames);

    for (float frameRate : {30.0f, 60.0f, 144.0f, 240.0f}) {
        BlendFixture fixture({makeHoldClip("standing", 1.0f, 0.0f, {{"root_node", 0.0f}}),
                              makeHoldClip("wave", 1.0f, transitionTime, {{"arm", 1.0f}})});
        fixture.play("standing", AnimationFlags::loopBlend);
        fixture.node->update(1.0f / frameRate);
        const int frames = static_cast<int>(std::lround(elapsed * frameRate));

        fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
        fixture.run(frames, 1.0f / frameRate);
        EXPECT_NEAR(1.0f - leftIn, fixture.x("arm"), 1e-5) << frameRate << " fps, fading in";

        fixture.node->fadeOutLayer("wave");
        fixture.run(frames, 1.0f / frameRate);
        EXPECT_NEAR(1.0f - leftOut, fixture.x("arm"), 1e-5) << frameRate << " fps, fading out";
    }
}

// A clip blending in beneath a layer that fades over the same node keeps the
// course it takes at kReferenceFrameRate, and the layer mixes over that by
// its weight: the layer's last frame does not feed back into the clip's pull.
TEST(ModelSceneNode, should_blend_a_clip_in_alike_at_any_frame_rate_beneath_a_fading_layer) {
    const float transitionTime = 0.5f;
    // Arbitrary, but short of the transition time, and a whole number of
    // frames at each rate below.
    const float elapsed = 1.0f / 6.0f;

    // The clip pulls the arm, and the layer's weight climbs a frame's share
    // each frame.
    const float beneath = 1.0f - shareLeft(static_cast<int>(std::lround(elapsed * kReferenceFrameRate)), static_cast<int>(transitionTime * kReferenceFrameRate));
    const float layerWeight = elapsed / transitionTime;
    const float shown = beneath + layerWeight * (2.0f - beneath);

    for (float frameRate : {30.0f, 60.0f, 144.0f, 240.0f}) {
        BlendFixture fixture({makeHoldClip("pause", 1.0f, 0.0f, {{"arm", 0.0f}}),
                              makeHoldClip("reach", 1.0f, transitionTime, {{"arm", 1.0f}}),
                              makeHoldClip("wave", 1.0f, transitionTime, {{"arm", 2.0f}})});
        fixture.play("pause", AnimationFlags::loopBlend);
        fixture.node->update(1.0f / frameRate);
        const int frames = static_cast<int>(std::lround(elapsed * frameRate));

        fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
        fixture.play("reach", AnimationFlags::loopBlend);
        fixture.run(frames, 1.0f / frameRate);

        EXPECT_NEAR(shown, fixture.x("arm"), 1e-4) << frameRate << " fps";
    }
}

// A clip replaced while it blends in beneath a layer holds its nodes where
// they showed beneath the layer, and the layer goes on mixing over them.
TEST(ModelSceneNode, should_hold_a_replaced_blend_where_it_showed_beneath_a_layer) {
    const float transitionTime = 0.5f;
    BlendFixture fixture({makeHoldClip("first", 1.0f, 0.0f, {{"arm", 1.0f}}),
                          makeHoldClip("second", 1.0f, transitionTime, {{"arm", 2.0f}}),
                          makeHoldClip("third", 1.0f, transitionTime, {{"root_node", 0.0f}}),
                          makeHoldClip("wave", 1.0f, transitionTime, {{"arm", 5.0f}})});
    fixture.play("first", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    fixture.play("second", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    // One reference frame in, "second" has pulled the arm its weight's share
    // of the way, and the layer mixes over that by the same weight.
    const float frameWeight = kReferenceFrameTime / transitionTime;
    const float held = 1.0f + frameWeight;
    ASSERT_NEAR(held + frameWeight * (5.0f - held), fixture.x("arm"), 1e-5);

    fixture.play("third", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    EXPECT_NEAR(held + 2.0f * frameWeight * (5.0f - held), fixture.x("arm"), 1e-5);
}

// A layer over a node and a value no clip beneath it has moved leaves both
// where it had them once it is over, and they do not go back.
TEST(ModelSceneNode, should_leave_what_only_a_layer_moved_where_the_layer_ended) {
    // Arbitrary, but the clip outlasts its transition.
    const int transitionFrames = 6;
    const int clipFrames = 12;
    BlendFixture fixture({makeHoldClip("standing", 1.0f, 0.0f, {{"root_node", 0.0f}}),
                          makeHoldClip("wave", clipFrames * kReferenceFrameTime, transitionFrames * kReferenceFrameTime, {{"arm", 2.0f}, {"spark", 0.5f}})});
    fixture.startIn("standing");

    fixture.play("wave", AnimationFlags::layer);
    fixture.run(clipFrames);
    EXPECT_NEAR(2.0f, fixture.x("arm"), 1e-5);
    fixture.run(2 * transitionFrames);

    ASSERT_FALSE(fixture.node->isAnimationPlaying("wave"));
    EXPECT_NEAR(2.0f, fixture.x("arm"), 1e-5);
    EXPECT_NEAR(0.5f, fixture.alpha(), 1e-5);
}

// A layer that ends before it has blended in, as some short clips of the
// minigames do, still brings a node nothing beneath it moves most of the way,
// and leaves it there.
TEST(ModelSceneNode, should_go_to_what_a_layer_covered_when_it_is_the_last_clip_to_go) {
    BlendFixture fixture({makeHoldClip("standing", 1.0f, 0.0f, {{"arm", 1.0f}, {"spark", 0.75f}}),
                          makeHoldClip("wave", 1.0f, 0.0f, {{"arm", 5.0f}, {"spark", 0.25f}})});
    fixture.startIn("standing");
    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(1);
    fixture.node->removeAnimation("standing");
    fixture.run(1);
    ASSERT_NEAR(5.0f, fixture.x("arm"), 1e-5);
    ASSERT_NEAR(0.25f, fixture.alpha(), 1e-5);

    fixture.node->removeLayers();
    fixture.run(1);

    EXPECT_NEAR(1.0f, fixture.x("arm"), 1e-5);
    EXPECT_NEAR(0.75f, fixture.alpha(), 1e-5);
}

TEST(ModelSceneNode, should_bring_a_node_most_of_the_way_under_a_layer_shorter_than_its_transition) {
    // The clip is half as long as its transition.
    const int transitionFrames = 16;
    const int clipFrames = transitionFrames / 2;
    BlendFixture fixture({makeHoldClip("fire", clipFrames * kReferenceFrameTime, transitionFrames * kReferenceFrameTime, {{"arm", 1.0f}})});

    fixture.play("fire", AnimationFlags::layer);
    fixture.run(2 * transitionFrames);

    // The layer starts to go out in the frame in which the clip ends.
    const float left = shareLeft(clipFrames - 1, transitionFrames, clipFrames - 1);
    ASSERT_FALSE(fixture.node->isAnimationPlaying("fire"));
    EXPECT_GT(fixture.x("arm"), 0.9f);
    EXPECT_NEAR(1.0f - left, fixture.x("arm"), 1e-5);
}

// The first clip to key a node or a value takes it from where the model has it.
TEST(ModelSceneNode, should_pull_from_where_the_model_has_what_a_clip_keys) {
    const int transitionFrames = 10;
    const float armRest = 3.0f;
    const ClipNodes nodes;
    // A place is keyed from the node's rest.
    nodes.arm->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    nodes.spark->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 5.0f);
    BlendFixture fixture({newClip("wave", 1.0f, transitionFrames * kReferenceFrameTime, "root_node", nodes.root, std::vector<Animation::Event>())}, armRest);

    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    // Arbitrary, but partway in.
    const int frames = 3;
    fixture.run(frames);

    const float left = shareLeft(frames, transitionFrames);
    EXPECT_NEAR(armRest + 1.0f - left, fixture.x("arm"), 1e-5);
    const auto &spark = static_cast<EmitterSceneNode &>(*fixture.node->findPart("spark"));
    EXPECT_NEAR(5.0f - 4.0f * left, spark.animatedValue(ControllerTypes::lifeExp).x, 1e-5);
}

// Its light still falls on what is in view.
TEST(ModelSceneNode, should_key_a_light_out_of_view) {
    TestScene test;
    auto root = graphics::makeNode(0, "root", true, nullptr);
    graphics::makeNode(1, "lamp", true, root.get())->setLight(std::make_shared<ModelNode::Light>());
    auto clipRoot = graphics::makeNode(0, "root", false, nullptr);
    const auto clipLamp = graphics::makeNode(1, "lamp", false, clipRoot.get());
    clipLamp->floatTracks()[ControllerTypes::radius].add(0.0f, 2.0f);
    clipLamp->floatTracks()[ControllerTypes::radius].add(1.0f, 6.0f);
    const std::vector<std::shared_ptr<Animation>> clips {newClip("flicker", 1.0f, 0.0f, "root", clipRoot, std::vector<Animation::Event>())};
    auto node = test.scene->newModel(std::make_shared<Model>("some_model", 0, root, clips, "", 1.0f), ModelUsage::Placeable);
    node->playAnimation("flicker", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    node->setCulled(true);

    node->update(0.5f);
    EXPECT_FLOAT_EQ(4.0f, node->lights().front()->radius());
    node->update(0.25f);
    EXPECT_FLOAT_EQ(5.0f, node->lights().front()->radius());
}

// The game gives some lights their colour, which their model does not know.
TEST(ModelSceneNode, should_pull_a_light_from_the_colour_the_game_gave_it) {
    TestScene test;
    auto root = graphics::makeNode(0, "root", true, nullptr);
    auto arm = graphics::makeNode(1, "arm", true, root.get());
    graphics::makeNode(2, "lamp", true, root.get())->setLight(std::make_shared<ModelNode::Light>());
    auto clipRoot = graphics::makeNode(0, "root", false, nullptr);
    graphics::makeNode(2, "lamp", false, clipRoot.get())->vectorTracks()[ControllerTypes::color].add(0.0f, glm::vec3(0.0f, 0.0f, 1.0f));
    const std::vector<std::shared_ptr<Animation>> clips {makeStanceClip("stand", {{arm.get(), {}}}), newClip("flare", 1.0f, 0.25f, "root", clipRoot, std::vector<Animation::Event>())};
    auto node = test.scene->newModel(std::make_shared<Model>("some_model", 0, root, clips, "", 1.0f), ModelUsage::Placeable);
    auto &light = *node->lights().front();
    node->playAnimation("stand", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    node->update(kReferenceFrameTime);

    light.setColor(glm::vec3(1.0f, 0.0f, 0.0f));
    node->playAnimation("flare", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    node->update(kReferenceFrameTime);

    const float share = light.color().b;
    EXPECT_GT(share, 0.0f);
    EXPECT_LT(share, 1.0f);
    EXPECT_NEAR(1.0f - share, light.color().r, 1e-5f);
}

// A layer played again as it goes out starts over, on top of the others. The
// one now lowest over the arm goes on from what showed, and the other mixes
// over that by the weight it had.
TEST(ModelSceneNode, should_play_a_layer_again_from_its_start_and_on_top) {
    const int transitionFrames = 30;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    const int waveFrames = 12;
    BlendFixture fixture({makeHoldClip("wave", waveFrames * kReferenceFrameTime, transitionTime, {{"arm", 1.0f}, {"spark", 0.2f}}),
                          makeHoldClip("point", 1.0f, transitionTime, {{"arm", 5.0f}, {"spark", 1.0f}})});
    fixture.play("wave", AnimationFlags::layer);
    fixture.run(waveFrames);
    fixture.play("point", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(5);
    const float x = fixture.x("arm");
    const float alpha = fixture.alpha();
    const auto &channels = fixture.node->animationChannels();
    ASSERT_EQ(2u, channels.size());
    ASSERT_TRUE(channels[1].finished);
    const float weight = channels[1].weight;
    ASSERT_GT(weight, 0.1f);

    fixture.play("wave", AnimationFlags::layer);
    EXPECT_EQ("wave", fixture.node->activeAnimationName());
    EXPECT_EQ(0.0f, channels[0].time);
    EXPECT_FALSE(channels[0].finished);
    fixture.node->update(0.0f);

    EXPECT_NEAR(glm::mix(x, 1.0f, weight), fixture.x("arm"), 1e-5);
    EXPECT_NEAR(glm::mix(alpha, 0.2f, weight), fixture.alpha(), 1e-5);
}

// A layer restarted partway in goes on from where it had what only it moves.
TEST(ModelSceneNode, should_go_on_from_where_a_restarted_layer_had_a_node) {
    const int transitionFrames = 30;
    BlendFixture fixture({makeHoldClip("wave", 1.0f, transitionFrames * kReferenceFrameTime, {{"arm", 1.0f}, {"spark", 0.8f}})});
    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(6);
    ASSERT_GT(fixture.x("arm"), 0.3f);

    fixture.expectStill([&fixture]() { EXPECT_TRUE(fixture.node->restartAnimation("wave")); });
}

// A clip placed the root, and has gone. The next one, which leaves the root
// alone, brings it back to rest over its transition from there.
TEST(ModelSceneNode, should_bring_the_root_back_to_rest_from_a_clip_taken_off) {
    const int transitionFrames = 30;
    BlendFixture fixture({makeHoldClip("placed", 1.0f, 0.0f, {{"root_node", 1.0f}}),
                          makeHoldClip("wave", 1.0f, 0.0f, {{"arm", 1.0f}}),
                          makeHoldClip("standing", 1.0f, transitionFrames * kReferenceFrameTime, {{"arm", 0.0f}})});
    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    fixture.startIn("placed");
    ASSERT_NEAR(1.0f, fixture.x("root_node"), 1e-5);
    ASSERT_TRUE(fixture.node->removeAnimation("placed"));
    fixture.run(1);
    const float before = fixture.x("root_node");

    fixture.play("standing", AnimationFlags::loopBlend);
    fixture.run(1);
    EXPECT_NEAR(before * (1.0f - 1.0f / transitionFrames), fixture.x("root_node"), 1e-5);
    fixture.run(transitionFrames);
    EXPECT_NEAR(0.0f, fixture.x("root_node"), 1e-5);
}

// A new body has nothing of the old one's poses, and its first clip starts in
// full.
TEST(ModelSceneNode, should_start_a_new_body_without_the_poses_of_the_old_one) {
    const std::vector<std::shared_ptr<Animation>> clips {makeHoldClip("reach", 1.0f, 0.5f, {{"arm", 1.0f}}),
                                                         makeHoldClip("standing", 1.0f, 0.5f, {{"root_node", 0.0f}})};
    BlendFixture fixture(clips);
    const BlendFixture other(clips, 3.0f);
    // The first clip leaves the arm where the second does not move it.
    fixture.startIn("reach");
    fixture.startIn("standing");

    fixture.node->setModel(other.model);
    fixture.startIn("reach");

    EXPECT_NEAR(4.0f, fixture.x("arm"), 1e-5);
}

// When the clip beneath a layer gives way to one that leaves a node and a
// value alone, the layer goes on mixing over where the first clip had them, by
// its weight, with no jump.
TEST(ModelSceneNode, should_mix_a_layer_on_over_what_the_clip_beneath_it_left) {
    const int transitionFrames = 30;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    // Arbitrary, but the layer is partway in at the change and after it.
    const int framesBefore = 10;
    const int framesAfter = 5;
    BlendFixture fixture({makeHoldClip("reach", 1.0f, 0.0f, {{"arm", 1.0f}, {"spark", 0.2f}}),
                          makeHoldClip("standing", 1.0f, transitionTime, {{"root_node", 0.0f}}),
                          makeHoldClip("wave", 1.0f, transitionTime, {{"arm", 5.0f}, {"spark", 1.0f}})});
    fixture.startIn("reach");
    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(framesBefore);

    fixture.play("standing", AnimationFlags::loopBlend);
    for (int frame = 1; frame <= framesAfter; ++frame) {
        fixture.run(1);
        const float weight = static_cast<float>(framesBefore + frame) / transitionFrames;
        EXPECT_NEAR(1.0f + weight * (5.0f - 1.0f), fixture.x("arm"), 1e-5) << frame << " frames after";
        EXPECT_NEAR(0.2f + weight * (1.0f - 0.2f), fixture.alpha(), 1e-5) << frame << " frames after";
    }
}

// A layer mixes over the value the clip beneath it keys, and gives it back as
// it fades out.
TEST(ModelSceneNode, should_give_a_value_back_to_the_clip_beneath_a_layer) {
    const int transitionFrames = 10;
    BlendFixture fixture({makeHoldClip("glow", 1.0f, 0.0f, {{"spark", 0.25f}}),
                          makeHoldClip("dim", 1.0f, transitionFrames * kReferenceFrameTime, {{"spark", 0.75f}})});
    fixture.startIn("glow");

    fixture.play("dim", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(transitionFrames / 2);
    EXPECT_NEAR(0.5f, fixture.alpha(), 1e-5);
    fixture.run(transitionFrames);
    EXPECT_NEAR(0.75f, fixture.alpha(), 1e-5);

    fixture.node->fadeOutLayer("dim");
    fixture.run(transitionFrames / 2);
    EXPECT_NEAR(0.5f, fixture.alpha(), 1e-5);
    fixture.run(transitionFrames);
    EXPECT_NEAR(0.25f, fixture.alpha(), 1e-5);
}

// A clip that does not key a value leaves it as the last clip that did had
// it, partway through its blend if it was replaced there.
TEST(ModelSceneNode, should_leave_a_value_as_the_last_clip_to_key_it_had_it) {
    const int transitionFrames = 20;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    BlendFixture fixture({makeHoldClip("glow", 1.0f, 0.0f, {{"spark", 0.25f}}),
                          makeHoldClip("dim", 1.0f, transitionTime, {{"spark", 0.75f}}),
                          makeHoldClip("standing", 1.0f, transitionTime, {{"root_node", 0.0f}})});
    fixture.startIn("glow");
    fixture.startIn("dim");
    const float shown = 0.25f + 0.5f / transitionFrames;
    ASSERT_NEAR(shown, fixture.alpha(), 1e-5);

    fixture.play("standing", AnimationFlags::loopBlend);
    fixture.run(2 * transitionFrames);

    EXPECT_NEAR(shown, fixture.alpha(), 1e-5);
}

// The pose partway through a blend depends on the clip and the time alone:
// not on the frame rate, and not on whether the model was posed on the way.
TEST(ModelSceneNode, should_pose_a_blend_between_moving_clips_alike_however_often_it_is_posed) {
    const float transitionTime = 0.5f;
    // Arbitrary, but in the middle of the transition and a whole number of
    // frames at each rate below.
    const float elapsed = 1.0f / 6.0f;
    // Where the first clip leaves the arm, and where the second has it then.
    const float fromX = 1.5f;
    const float toX = 8.0f - 16.0f * elapsed;
    std::optional<glm::vec3> first;
    for (bool culled : {false, true}) {
        for (float frameRate : {6.0f, 30.0f, 60.0f, 144.0f, 240.0f}) {
            BlendFixture fixture({makeMovingClip("walk", 1.0f, 0.0f, 1.0f, 3.0f, 0.0f, 60.0f),
                                  makeMovingClip("turn", 1.0f, transitionTime, 8.0f, -8.0f, 90.0f, -90.0f)});
            fixture.play("walk", AnimationFlags::loopBlend);
            fixture.node->update(0.25f);
            ASSERT_NEAR(fromX, fixture.x("arm"), 1e-5);

            fixture.play("turn", AnimationFlags::loopBlend);
            fixture.node->setCulled(culled);
            fixture.run(static_cast<int>(std::lround(elapsed * frameRate)), 1.0f / frameRate);
            fixture.node->setCulled(false);
            fixture.node->update(0.0f);

            const glm::vec3 shown(fixture.x("arm"), fixture.degrees(), fixture.alpha());
            if (!first) {
                first = shown;
                EXPECT_GT(shown.x, fromX + 0.1f);
                EXPECT_LT(shown.x, toX - 0.01f);
            }
            EXPECT_NEAR(first->x, shown.x, 1e-3) << frameRate << " fps, culled " << culled;
            EXPECT_NEAR(first->y, shown.y, 1e-2) << frameRate << " fps, culled " << culled;
            EXPECT_NEAR(first->z, shown.z, 1e-4) << frameRate << " fps, culled " << culled;
        }
    }
}

// A model whose clip changed out of view shows, when it comes back, the blend
// from where the first clip had it at the change.
TEST(ModelSceneNode, should_blend_from_where_a_clip_was_when_it_was_replaced_out_of_view) {
    const int transitionFrames = 20;
    BlendFixture fixture({makeMovingClip("walk", 1.0f, 0.0f, 0.0f, 6.0f, 0.0f, 0.0f),
                          makeHoldClip("pause", 1.0f, transitionFrames * kReferenceFrameTime, {{"arm", 0.0f}})});
    fixture.startIn("walk");
    fixture.node->setCulled(true);
    // Half way along the clip, at 3.
    fixture.run(29);

    fixture.play("pause", AnimationFlags::loopBlend);
    fixture.node->setCulled(false);
    fixture.run(1);

    EXPECT_NEAR(3.0f * (1.0f - 1.0f / transitionFrames), fixture.x("arm"), 1e-4);
}

// The clip starts short of half a turn from the arm and turns on past it, where
// the other way round gets shorter. The arm goes on the way it set out.
TEST(ModelSceneNode, should_turn_one_way_through_a_blend) {
    const int transitionFrames = 60;
    BlendFixture fixture({makeMovingClip("stand", 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
                          makeMovingClip("spin", 1.0f, transitionFrames * kReferenceFrameTime, 0.0f, 0.0f, 100.0f, 400.0f)});
    fixture.startIn("stand");

    fixture.play("spin", AnimationFlags::loopBlend);
    for (int frame = 0; frame < transitionFrames; ++frame) {
        // Against the clip it would have to turn back somewhere.
        EXPECT_GT(fixture.turnInFrame(), 0.0f) << "frame " << frame;
    }
    EXPECT_NEAR(0.0f, std::remainder(fixture.degrees() - 400.0f, 360.0f), 1e-2);
}

// The shorter way to where the clip starts is not the shorter way to where it
// goes. The arm sets out on the second.
TEST(ModelSceneNode, should_turn_the_way_that_is_shorter_once_the_clip_has_moved_on) {
    const int transitionFrames = 60;
    BlendFixture fixture({makeMovingClip("stand", 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
                          makeMovingClip("spin", 1.0f, transitionFrames * kReferenceFrameTime, 0.0f, 0.0f, 190.0f, 100.0f)});
    fixture.startIn("stand");

    fixture.play("spin", AnimationFlags::loopBlend);
    // Arbitrary, but early enough that the clip is still past half a turn.
    fixture.run(5);

    EXPECT_GT(fixture.degrees(), 1.0f);
}

// A loop that turns a whole turn a round ends its last key on the other side of
// the first. The arm turns on past that as evenly as before it.
TEST(ModelSceneNode, should_turn_on_when_a_loop_starts_its_next_round_in_a_blend) {
    BlendFixture fixture({makeMovingClip("stand", 1.0f, 0.0f, 0.0f, 0.0f, 240.0f, 240.0f),
                          makeMovingClip("spin", 1.0f, 0.5f, 0.0f, 0.0f, 0.0f, 360.0f)});
    fixture.startIn("stand");

    // The next round starts nine frames into the blend of thirty.
    auto properties = AnimationProperties::fromFlags(AnimationFlags::loopBlend);
    properties.startTime = 0.85f;
    fixture.node->playAnimation("spin", nullptr, properties);
    for (int frame = 0; frame < 30; ++frame) {
        // The clip turns 6 degrees a frame. Arbitrary, but a few times that.
        EXPECT_LT(std::abs(fixture.turnInFrame()), 20.0f) << "frame " << frame;
    }
}

// Halfway round from where the clip is headed, the arm meets the clip a whole
// turn on, where no way leads from one to the other. It keeps its size there.
// Only turns that come to minus one another exactly get there, so another
// maths library may pass this by another way.
TEST(ModelSceneNode, should_keep_a_node_whole_where_a_turn_has_no_way_round) {
    const int transitionFrames = 60;
    // Written out, as angles would not come to quite these.
    const glm::quat start(0.0f, 1.0f, 0.0f, 0.0f);
    const glm::quat half(0.0f, 0.0f, 0.0f, 1.0f);
    const ClipNodes stand;
    stand.arm->quaternionTracks()[ControllerTypes::orientation].add(0.0f, start);
    // Half a turn from there, held past a quarter of the transition, and then
    // a whole one.
    const ClipNodes spin;
    auto &turns = spin.arm->quaternionTracks()[ControllerTypes::orientation];
    turns.add(0.0f, half);
    turns.add(0.3f, half);
    turns.add(0.35f, -start);
    turns.add(1.0f, -start);
    BlendFixture fixture({newClip("stand", 1.0f, 0.0f, "root_node", stand.root, std::vector<Animation::Event>()),
                          newClip("spin", 1.0f, transitionFrames * kReferenceFrameTime, "root_node", spin.root, std::vector<Animation::Event>())});
    fixture.startIn("stand");

    fixture.play("spin", AnimationFlags::loopBlend);
    for (int frame = 0; frame < transitionFrames; ++frame) {
        fixture.run(1);
        EXPECT_NEAR(1.0f, glm::determinant(glm::mat3(NamedNode(*fixture.node, "arm").localTransform())), 1e-3) << "frame " << frame;
    }
}

// A layer over a clip turns a node the shorter way to where the layer has it
// now, whichever way was shorter when it started.
TEST(ModelSceneNode, should_turn_a_node_the_shorter_way_under_a_layer) {
    const int transitionFrames = 30;
    BlendFixture fixture({makeMovingClip("stand", 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
                          makeMovingClip("wave", 1.0f, transitionFrames * kReferenceFrameTime, 0.0f, 0.0f, 240.0f, 100.0f)});
    fixture.startIn("stand");

    fixture.play("wave", AnimationFlags::layer);
    // The layer is nine tenths in and has the arm at 177 degrees.
    fixture.run(27);

    EXPECT_NEAR(0.9f * 177.0f, fixture.degrees(), 0.1f);
}

// Once it has faded out, a layer gives a node back to where the last clip to
// move it had it, though the clip beneath leaves that node alone.
TEST(ModelSceneNode, should_give_a_node_back_that_a_clip_before_moved) {
    const int transitionFrames = 10;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    BlendFixture fixture({makeHoldClip("reach", 1.0f, 0.0f, {{"arm", 1.0f}, {"spark", 0.25f}}),
                          makeHoldClip("standing", 1.0f, transitionTime, {{"root_node", 0.0f}}),
                          makeHoldClip("wave", 1.0f, transitionTime, {{"arm", 5.0f}, {"spark", 0.75f}})});
    fixture.startIn("reach");
    fixture.play("standing", AnimationFlags::loopBlend);
    fixture.run(2 * transitionFrames);

    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(transitionFrames / 2);
    EXPECT_NEAR(3.0f, fixture.x("arm"), 1e-5);
    EXPECT_NEAR(0.5f, fixture.alpha(), 1e-5);
    fixture.run(transitionFrames);
    EXPECT_NEAR(5.0f, fixture.x("arm"), 1e-5);

    fixture.node->fadeOutLayer("wave");
    fixture.run(2 * transitionFrames);
    ASSERT_FALSE(fixture.node->isAnimationPlaying("wave"));
    EXPECT_NEAR(1.0f, fixture.x("arm"), 1e-5);
    EXPECT_NEAR(0.25f, fixture.alpha(), 1e-5);
}

// A layer that takes the place of another goes on from where that one had what
// only layers move. The camera of the swoop races changes layers each frame.
TEST(ModelSceneNode, should_go_on_from_where_the_layer_before_had_a_node) {
    const int transitionFrames = 10;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    BlendFixture fixture({makeHoldClip("near", 1.0f, transitionTime, {{"arm", 1.0f}, {"spark", 0.2f}}),
                          makeHoldClip("far", 1.0f, transitionTime, {{"arm", 1.0f}, {"spark", 0.2f}})});
    const std::array<std::string, 2> clips {"near", "far"};
    // Arbitrary, but more than the first frame of a transition covers.
    const int changes = 6;
    float left = 1.0f;
    for (int change = 0; change < changes; ++change) {
        fixture.node->removeAnimation(clips[(change + 1) % 2]);
        fixture.play(clips[change % 2], AnimationFlags::layer);
        fixture.run(1);
        left *= shareLeft(1, transitionFrames);
        EXPECT_NEAR(1.0f - left, fixture.x("arm"), 1e-5) << "change " << change;
        EXPECT_NEAR(0.2f * (1.0f - left), fixture.alpha(), 1e-5) << "change " << change;
    }
}

// A layer played again as it fades out goes on from where it shows. A base clip
// that comes in under a layer partway takes a node only the layer moved from
// there too, and the node moves little at the change.
TEST(ModelSceneNode, should_start_from_what_shows_when_the_clips_over_a_node_change) {
    const int transitionFrames = 30;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    BlendFixture fixture({makeHoldClip("standing", 1.0f, 0.0f, {{"root_node", 0.0f}}),
                          makeHoldClip("reach", 1.0f, transitionTime, {{"arm", -1.0f}, {"spark", 0.0f}}),
                          makeHoldClip("wave", 0.25f, transitionTime, {{"arm", 1.0f}, {"spark", 1.0f}})});
    fixture.startIn("standing");
    fixture.play("wave", AnimationFlags::layer);
    // Past the clip's end, and short of fading out.
    fixture.run(18);

    ASSERT_GT(fixture.x("arm"), 0.5f);
    ASSERT_LT(fixture.x("arm"), 1.0f - 1e-4f);
    {
        SCOPED_TRACE("the layer is played again");
        fixture.expectStill([&fixture]() { fixture.play("wave", AnimationFlags::layer); });
    }

    // A tenth of the way the layer took the arm.
    const float little = 0.1f;
    SCOPED_TRACE("a base clip comes in beneath it");
    fixture.expectStill([&fixture]() { fixture.play("reach", AnimationFlags::loopBlend); }, little);
}

// A clip blending in goes on from where it started when the layers over it
// change: the arm was left there by a layer before, and another one goes.
TEST(ModelSceneNode, should_blend_a_clip_on_when_the_layers_over_it_change) {
    const int transitionFrames = 30;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    // Arbitrary, but the layer goes with the clip partway in.
    const int framesBefore = 3;
    const int framesAfter = 3;
    for (bool replays : {false, true}) {
        BlendFixture fixture({makeHoldClip("standing", 1.0f, 0.0f, {{"root_node", 0.0f}}),
                              makeHoldClip("wave", 1.0f, 0.0f, {{"arm", 2.0f}, {"spark", 0.8f}}),
                              makeHoldClip("nod", 1.0f, 0.0f, {{"root_node", 0.0f}}),
                              makeHoldClip("reach", 1.0f, transitionTime, {{"arm", -1.0f}, {"spark", 0.2f}})});
        fixture.startIn("standing");
        fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
        fixture.run(1);
        fixture.node->removeLayers();
        ASSERT_NEAR(2.0f, fixture.x("arm"), 1e-5);
        fixture.play("nod", AnimationFlags::layer | AnimationFlags::loop);

        fixture.play("reach", AnimationFlags::loopBlend);
        fixture.run(framesBefore);
        if (replays) {
            fixture.play("nod", AnimationFlags::layer | AnimationFlags::loop);
        } else {
            fixture.node->removeAnimation("nod");
        }
        fixture.run(framesAfter);

        const float left = shareLeft(framesBefore + framesAfter, transitionFrames);
        EXPECT_NEAR(-1.0f + 3.0f * left, fixture.x("arm"), 1e-5) << "replays " << replays;
        EXPECT_NEAR(0.2f + 0.6f * left, fixture.alpha(), 1e-5) << "replays " << replays;
    }
}

// Two layers are partway in over a node nothing beneath them moves. It stays
// where it is when a third one goes, when the lower of the two goes, and when
// that starts over in its place.
TEST(ModelSceneNode, should_leave_a_node_under_layers_partway_in_where_it_is_when_they_change) {
    const int transitionFrames = 30;
    const float transitionTime = transitionFrames * kReferenceFrameTime;
    const std::vector<std::pair<std::string, std::function<bool(ModelSceneNode &)>>> changes {
        {"a third goes", [](ModelSceneNode &node) { return node.removeAnimation("nod"); }},
        {"the lower goes", [](ModelSceneNode &node) { return node.removeAnimation("wave"); }},
        {"the lower starts over", [](ModelSceneNode &node) { return node.restartAnimation("wave"); }}};
    for (const auto &[name, change] : changes) {
        SCOPED_TRACE(name);
        BlendFixture fixture({makeHoldClip("wave", 1.0f, transitionTime, {{"arm", 1.0f}, {"spark", 0.2f}}),
                              makeHoldClip("point", 1.0f, transitionTime, {{"arm", 5.0f}, {"spark", 1.0f}}),
                              makeHoldClip("nod", 1.0f, 0.0f, {{"root_node", 0.0f}})});
        fixture.play("nod", AnimationFlags::layer | AnimationFlags::loop);
        fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
        fixture.run(5);
        fixture.play("point", AnimationFlags::layer | AnimationFlags::loop);
        fixture.run(7);
        ASSERT_GT(fixture.x("arm"), 1.0f);

        fixture.expectStill([&]() { EXPECT_TRUE(change(*fixture.node)); });
    }
}

// A clip starts in the frame a layer has faded out, before the update that
// takes that layer off. The arm, which only layers move, stays where the layer
// over it has it.
TEST(ModelSceneNode, should_leave_a_node_where_it_is_when_a_clip_starts_as_a_layer_has_faded_out) {
    // Arbitrary, but the upper layer is partway in when the lower is out.
    const int fadeFrames = 5;
    const int transitionFrames = 30;
    BlendFixture fixture({makeHoldClip("wave", 1.0f, fadeFrames * kReferenceFrameTime, {{"arm", 1.0f}, {"spark", 0.2f}}),
                          makeHoldClip("point", 1.0f, transitionFrames * kReferenceFrameTime, {{"arm", 5.0f}, {"spark", 1.0f}}),
                          makeHoldClip("nod", 1.0f, 0.0f, {{"root_node", 0.0f}})});
    fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
    fixture.run(2 * fadeFrames);
    fixture.play("point", AnimationFlags::layer | AnimationFlags::loop);
    fixture.node->fadeOutLayer("wave");
    while (fixture.node->animationChannels().back().weight > 0.0f) {
        fixture.run(1);
    }
    ASSERT_EQ(2ll, fixture.node->animationChannels().size());
    ASSERT_GT(fixture.x("arm"), 1.5f);

    fixture.expectStill([&fixture]() { fixture.play("nod", AnimationFlags::loopBlend); });
}

// A clip goes on from a time set on it: one that has ended stays on the model,
// and a loop set to its end does not end there. A paused one stays paused.
TEST(ModelSceneNode, should_go_on_from_a_time_set_on_a_clip) {
    const float length = 0.5f;
    for (bool loops : {false, true}) {
        SCOPED_TRACE(loops);
        const float time = loops ? length : 0.5f * length;
        BlendFixture fixture({makeHoldClip("pause", 1.0f, 0.0f, {{"root_node", 0.0f}}),
                              makeHoldClip("wave", length, 0.0f, {{"arm", 1.0f}})});
        fixture.play("pause", AnimationFlags::overlay | AnimationFlags::loop);
        fixture.play("wave", AnimationFlags::overlay | (loops ? AnimationFlags::loop : AnimationFlags::fireForget));
        fixture.node->update(1.5f * length);
        ASSERT_EQ(!loops, fixture.node->isAnimationFinished());
        fixture.node->pauseAnimation();

        fixture.node->setAnimationTime(time);

        EXPECT_EQ("wave", fixture.node->activeAnimationName());
        EXPECT_FALSE(fixture.node->isAnimationFinished());
        const auto &wave = fixture.node->animationChannels().front();
        EXPECT_FLOAT_EQ(time, wave.time);
        EXPECT_TRUE(wave.freeze);
        EXPECT_EQ(loops, (wave.properties.flags & AnimationFlags::loop) != 0);

        // Arbitrary, but short of the end the one-shot goes on to.
        const float step = 0.25f * length;
        fixture.node->resumeAnimation();
        fixture.node->update(step);
        EXPECT_FLOAT_EQ(loops ? step : time + step, wave.time);
        EXPECT_NEAR(1.0f, fixture.x("arm"), 1e-5);
    }
}

// A clip played after a model is moved to new staging, before the next
// update, starts in full.
TEST(ModelSceneNode, should_start_a_clip_played_after_a_staging_move_in_full) {
    const float transitionTime = 0.5f;
    BlendFixture fixture({makeHoldClip("pause", 1.0f, 0.0f, {{"arm", 0.0f}}),
                          makeHoldClip("reach", 1.0f, transitionTime, {{"arm", 1.0f}})});
    fixture.play("pause", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    fixture.node->skipTransitions();
    fixture.play("reach", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    EXPECT_NEAR(1.0f, fixture.x("arm"), 1e-5);
}

// A staging move made while a model is outside the scene ends with its next
// update there, so a clip played once it is back blends in as usual.
TEST(ModelSceneNode, should_not_keep_a_staging_skip_past_an_update_outside_the_scene) {
    const float transitionTime = 0.5f;
    BlendFixture fixture({makeHoldClip("pause", 1.0f, 0.0f, {{"arm", 0.0f}}),
                          makeHoldClip("reach", 1.0f, transitionTime, {{"arm", 1.0f}})});
    fixture.play("pause", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    fixture.node->setEnabled(false);
    fixture.node->skipTransitions();
    fixture.node->update(kReferenceFrameTime);
    fixture.node->setEnabled(true);

    fixture.play("reach", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);

    EXPECT_NEAR(kReferenceFrameTime / transitionTime, fixture.x("arm"), 1e-5);
}

// A clip paused partway through blending in holds its nodes where they are.
TEST(ModelSceneNode, should_hold_a_blend_paused_partway_still) {
    const float transitionTime = 0.5f;
    // Arbitrary, but many frames, so a pull left running would show.
    const int framesPaused = 10;
    BlendFixture fixture({makeHoldClip("pause", 1.0f, 0.0f, {{"arm", 0.0f}}),
                          makeHoldClip("reach", 1.0f, transitionTime, {{"arm", 1.0f}})});
    fixture.play("pause", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    fixture.play("reach", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    const float shown = fixture.x("arm");
    ASSERT_NEAR(kReferenceFrameTime / transitionTime, shown, 1e-5);

    fixture.node->pauseAnimation();
    for (int frame = 0; frame < framesPaused; ++frame) {
        fixture.node->update(kReferenceFrameTime);
    }

    EXPECT_NEAR(shown, fixture.x("arm"), 1e-6);
}

TEST(ModelSceneNode, pick_model_at) {
    // given
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto dummyNode = std::make_shared<ModelNode>(1, "dummy", glm::vec3(0.0f, 1.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(dummyNode);
    addSquareNode(*rootNode, 2);

    std::vector<std::shared_ptr<Animation>> animations;
    auto dummyModel = std::make_shared<Model>("dummy1", 0, rootNode, animations, "", 1.0f);

    auto dummy1 = test.makeNode<ModelSceneNode>(dummyModel, ModelUsage::Creature);

    auto dummy2 = test.makeNode<ModelSceneNode>(dummyModel, ModelUsage::Creature);

    dummy1->init();
    dummy2->init();
    test.scene->addRoot(dummy1);
    test.scene->addRoot(dummy2);

    dummy1->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
    dummy2->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f)));

    dummy1->setPickable(true);
    dummy2->setPickable(true);

    MockUser user1;
    MockUser user2;

    dummy1->setUser(user1);
    dummy2->setUser(user2);

    std::shared_ptr<CameraSceneNode> camera = test.scene->newCamera();

    glm::mat4 view(
        glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f),
                    glm::vec3(1.0f, 0.0f, 0.0f),
                    glm::vec3(0.0f, 1.0f, 0.0f)));
    camera->setLocalTransform(view);
    camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, -3.0f);
    test.scene->setActiveCamera(camera);

    ModelSceneNode *picked2 =
        test.scene->pickModelAt(test.graphicsOpt.width / 2, test.graphicsOpt.height / 2, dummy1->user());
    EXPECT_EQ(dummy2.get(), picked2);

    ModelSceneNode *picked1 =
        test.scene->pickModelAt(test.graphicsOpt.width / 2, test.graphicsOpt.height / 2, nullptr);
    EXPECT_EQ(dummy1.get(), picked1);
}

namespace {

// A walkmesh holding one Nonwalk wall across the plane x = 1, |y| and |z|
// up to 5: as a room walkmesh (WOK), or as a door or placeable one.
std::shared_ptr<Walkmesh> loadWallWalkmesh(bool room) {
    std::string bytes;
    auto u32 = [&bytes](uint32_t value) { bytes.append(reinterpret_cast<const char *>(&value), 4); };
    auto f32 = [&bytes](float value) { bytes.append(reinterpret_cast<const char *>(&value), 4); };
    const uint32_t kData = 136;
    bytes.append("BWM V1.0");
    u32(room ? 1 : 0);
    for (int i = 0; i < 15; ++i) {
        f32(0.0f); // use positions and position
    }
    u32(3);          // vertices
    u32(kData);      // offset to vertices
    u32(1);          // faces
    u32(kData + 36); // offset to faces
    u32(kData + 48); // offset to materials
    u32(kData + 52); // offset to normals
    u32(0);          // offset to planar distances
    u32(1);          // AABB nodes
    u32(kData + 64); // offset to AABB nodes
    u32(0);          // unknown
    for (int i = 0; i < 6; ++i) {
        u32(0); // adjacencies, edges and perimeters: none
    }
    for (float v : {1.0f, -5.0f, -5.0f, 1.0f, 5.0f, -5.0f, 1.0f, 0.0f, 5.0f}) {
        f32(v);
    }
    u32(0);
    u32(1);
    u32(2);
    u32(7); // Nonwalk, which blocks line of sight
    f32(-1.0f);
    f32(0.0f);
    f32(0.0f);
    for (float v : {-10.0f, -10.0f, -10.0f, 10.0f, 10.0f, 10.0f}) {
        f32(v);
    }
    u32(0);          // the leaf's face
    u32(0);          // unknown
    u32(0);          // most significant plane
    u32(0xFFFFFFFF); // no children
    u32(0xFFFFFFFF);
    auto stream = MemoryInputStream(bytes);
    auto reader = BwmReader(stream);
    reader.load();
    return reader.walkmesh();
}

enum class Wall {
    // A room walkmesh wall with nothing drawn there: an invisible barrier.
    RoomBarrier,
    // A room walkmesh wall with the room's own geometry drawn over it.
    DrawnRoomWall,
    // A room walkmesh wall over room geometry that is not drawn.
    UndrawnRoomWall,
    // A door or placeable walkmesh wall.
    ObjectWalkmesh
};

// Whether a model straight ahead at x = 2 is picked with a wall at x = 1
// between it and the camera.
bool pickModelBehindWall(Wall kind) {
    TestScene test;
    test.scene->setLineOfSightSurfaces({7});

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    addSquareNode(*rootNode, 1);
    std::vector<std::shared_ptr<Animation>> animations;
    auto model = std::make_shared<Model>("target", 0, rootNode, animations, "", 1.0f);
    auto target = test.makeNode<ModelSceneNode>(model, ModelUsage::Placeable);
    target->init();
    test.scene->addRoot(target);
    target->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f)));
    target->setPickable(true);
    MockUser targetUser;
    target->setUser(targetUser);

    const bool roomWall = kind != Wall::ObjectWalkmesh;
    auto walkmesh = loadWallWalkmesh(roomWall);
    EXPECT_EQ(roomWall, walkmesh->isAreaWalkmesh());
    // Built without init(), which would upload a GPU mesh the test does not need.
    auto wall = test.makeNode<WalkmeshSceneNode>(walkmesh);
    MockUser wallUser;
    wall->setUser(wallUser);
    test.scene->addRoot(wall);

    // The room's geometry over the wall: a square across x = 1, |y| and |z|
    // up to 5, kept on the CPU only.
    auto roomRootNode = std::make_shared<ModelNode>(0, "room_root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto roomMesh = std::make_shared<ModelNode::TriangleMesh>();
    roomMesh->render = kind != Wall::UndrawnRoomWall;
    Mesh::VertexLayout layout;
    layout.stride = 3 * sizeof(float);
    layout.offPosition = 0;
    std::vector<Mesh::Vertex> vertices(4);
    vertices[0].position = glm::vec3(1.0f, -5.0f, -5.0f);
    vertices[1].position = glm::vec3(1.0f, 5.0f, -5.0f);
    vertices[2].position = glm::vec3(1.0f, 5.0f, 5.0f);
    vertices[3].position = glm::vec3(1.0f, -5.0f, 5.0f);
    std::vector<Mesh::Face> faces {Mesh::Face({0, 1, 2}), Mesh::Face({0, 2, 3})};
    roomMesh->mesh = std::make_shared<Mesh>(std::move(vertices), layout, std::move(faces));
    auto roomMeshNode = std::make_shared<ModelNode>(1, "room_wall", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, roomRootNode.get());
    roomMeshNode->setMesh(roomMesh);
    roomRootNode->addChild(roomMeshNode);
    auto roomModel = std::make_shared<Model>("room", 0, roomRootNode, animations, "", 1.0f);
    std::shared_ptr<ModelSceneNode> room;
    if (kind == Wall::DrawnRoomWall || kind == Wall::UndrawnRoomWall) {
        room = test.makeNode<ModelSceneNode>(roomModel, ModelUsage::Room);
        room->init();
        test.scene->addRoot(room);
    }

    std::shared_ptr<CameraSceneNode> camera = test.scene->newCamera();
    camera->setLocalTransform(glm::lookAt(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, -3.0f);
    test.scene->setActiveCamera(camera);

    Collision collision;
    EXPECT_TRUE(test.scene->testLineOfSight(glm::vec3(0.0f), glm::vec3(2.0f, 0.0f, 0.0f), collision))
        << "the wall must block line of sight for the test to mean anything";

    return test.scene->pickModelAt(test.graphicsOpt.width / 2, test.graphicsOpt.height / 2, nullptr) == target.get();
}

} // namespace

TEST(ModelSceneNode, pick_model_at_reaches_an_object_behind_a_room_walkmesh_barrier) {
    EXPECT_TRUE(pickModelBehindWall(Wall::RoomBarrier));
}

TEST(ModelSceneNode, pick_model_at_does_not_reach_an_object_behind_a_drawn_room_wall) {
    EXPECT_FALSE(pickModelBehindWall(Wall::DrawnRoomWall));
}

TEST(ModelSceneNode, pick_model_at_reaches_an_object_behind_room_geometry_that_is_not_drawn) {
    EXPECT_TRUE(pickModelBehindWall(Wall::UndrawnRoomWall));
}

TEST(ModelSceneNode, pick_model_at_does_not_reach_an_object_behind_a_door_or_placeable_walkmesh) {
    EXPECT_FALSE(pickModelBehindWall(Wall::ObjectWalkmesh));
}

TEST(ModelSceneNode, should_propagate_animation_object_to_creature_attachment) {
    // given
    TestScene test;

    // body model, with a head hook and no node of its own to animate
    auto bodyRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto headHookNode = std::make_shared<ModelNode>(1, "headhook", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRootNode.get());
    bodyRootNode->addChild(headHookNode);

    // body animation, targeting a node that only exists in the head model
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto animEyelidNode = std::make_shared<ModelNode>(1, "eyelid_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, animRootNode.get());
    animEyelidNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animEyelidNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
    animRootNode->addChild(animEyelidNode);

    auto bodyAnimations = std::vector<std::shared_ptr<Animation>> {
        newClip("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto bodyModel = std::make_shared<Model>("some_body", 0, bodyRootNode, bodyAnimations, "", 1.0f);

    // head model, without any animation of its own
    auto headRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto eyelidNode = std::make_shared<ModelNode>(1, "eyelid_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, headRootNode.get());
    headRootNode->addChild(eyelidNode);

    auto headModel = std::make_shared<Model>("some_head", 0, headRootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);

    auto bodySceneNode = test.makeNode<ModelSceneNode>(bodyModel, ModelUsage::Creature);

    auto headSceneNode = test.makeNode<ModelSceneNode>(headModel, ModelUsage::Creature);

    // when
    bodySceneNode->init();
    headSceneNode->init();
    bodySceneNode->attach("headhook", headSceneNode);
    bodySceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    bodySceneNode->update(1.0f);

    // then: the head plays the body animation object, not a lookup by name
    auto &headChannels = headSceneNode->animationChannels();
    ASSERT_EQ(1ll, headChannels.size());
    EXPECT_EQ(bodyModel->getAnimation("some_animation"), headChannels[0].anim);

    // then: the body controller reaches the node that only the head owns
    const NamedNode eyelidSceneNode(*headSceneNode, "eyelid_node");
    ASSERT_TRUE(static_cast<bool>(eyelidSceneNode));
    const glm::vec4 eyelidPosition {eyelidSceneNode.localTransform()[3]};
    EXPECT_NEAR(1.0f, eyelidPosition.x, 1e-5);
    EXPECT_NEAR(2.0f, eyelidPosition.y, 1e-5);
    EXPECT_NEAR(3.0f, eyelidPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_keep_equipment_attachment_animation_local) {
    // given
    TestScene test;

    // body model, with a right hand hook
    auto bodyRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto handHookNode = std::make_shared<ModelNode>(1, "rhand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRootNode.get());
    bodyRootNode->addChild(handHookNode);

    // body animation, targeting the blade node of the weapon model
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto animBladeNode = std::make_shared<ModelNode>(1, "blade_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, animRootNode.get());
    animBladeNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animBladeNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
    animRootNode->addChild(animBladeNode);

    auto bodyAnimations = std::vector<std::shared_ptr<Animation>> {
        newClip("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto bodyModel = std::make_shared<Model>("some_body", 0, bodyRootNode, bodyAnimations, "", 1.0f);

    // weapon model, with a local retracted blade animation
    auto weaponRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto bladeNode = std::make_shared<ModelNode>(1, "blade_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, weaponRootNode.get());
    weaponRootNode->addChild(bladeNode);

    auto offAnimRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto offAnimBladeNode = std::make_shared<ModelNode>(1, "blade_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, offAnimRootNode.get());
    offAnimBladeNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(-1.0f, -2.0f, -3.0f));
    offAnimRootNode->addChild(offAnimBladeNode);

    auto weaponAnimations = std::vector<std::shared_ptr<Animation>> {
        newClip("off", 1.0f, 0.5f, "root_node", offAnimRootNode, std::vector<Animation::Event>())};

    auto weaponModel = std::make_shared<Model>("some_weapon", 0, weaponRootNode, weaponAnimations, "", 1.0f);

    auto bodySceneNode = test.makeNode<ModelSceneNode>(bodyModel, ModelUsage::Creature);

    auto weaponSceneNode = test.makeNode<ModelSceneNode>(weaponModel, ModelUsage::Equipment);

    // when
    bodySceneNode->init();
    weaponSceneNode->init();
    bodySceneNode->attach("rhand", weaponSceneNode);
    weaponSceneNode->playAnimation("off", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    bodySceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    bodySceneNode->update(1.0f);

    // then: the weapon has no animation of that name and keeps its local state
    EXPECT_EQ("off", weaponSceneNode->activeAnimationName());
    auto &weaponChannels = weaponSceneNode->animationChannels();
    ASSERT_EQ(1ll, weaponChannels.size());
    EXPECT_EQ(weaponModel->getAnimation("off"), weaponChannels[0].anim);

    // then: the body controller does not reach the weapon blade
    const NamedNode bladeSceneNode(*weaponSceneNode, "blade_node");
    ASSERT_TRUE(static_cast<bool>(bladeSceneNode));
    const glm::vec4 bladePosition {bladeSceneNode.localTransform()[3]};
    EXPECT_NEAR(-1.0f, bladePosition.x, 1e-5);
    EXPECT_NEAR(-2.0f, bladePosition.y, 1e-5);
    EXPECT_NEAR(-3.0f, bladePosition.z, 1e-5);
}

// A model keeps a clip somebody else let go of for as long as it plays it.
TEST(ModelSceneNode, should_keep_a_clip_alive_while_it_plays) {
    TestScene test;
    auto model = std::make_shared<Model>("some_model", 0, makeNode(0, "root_node", true, nullptr), std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto node = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);
    node->init();
    auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
    // A clip of another model comes with that model's scale.
    properties.scale = 1.0f;
    const auto newLoop = [] { return newClip("stunt", 1.0f, 0.0f, "root_node", makeNode(0, "root_node", false, nullptr), std::vector<Animation::Event>()); };

    auto clip = newLoop();
    const std::weak_ptr<Animation> kept = clip;
    node->playAnimation(std::move(clip), nullptr, properties);
    node->update(kReferenceFrameTime);
    EXPECT_FALSE(kept.expired());

    node->playAnimation(newLoop(), nullptr, properties);
    EXPECT_TRUE(kept.expired());
}

namespace {

/** A clip that carries the root node from the origin to (1, 0, 0) over a second. */
std::shared_ptr<Animation> newMovingClip(const std::string &name) {
    auto root = makeNode(0, "root_node", false, nullptr);
    root->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    root->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    return newClip(name, 1.0f, 0.0f, "root_node", root, std::vector<Animation::Event>());
}

float rootX(ModelSceneNode &node) {
    return NamedNode(node, "root_node").localTransform()[3].x;
}

} // namespace

// A clip kept from a model that is gone has no scale in the chain of the
// model read again under its name. Played with none it is not played, and
// what the model was playing goes on; with the scale it was taken at, it
// plays at that.
TEST(ModelSceneNode, should_play_a_clip_of_a_model_that_is_gone_only_with_the_scale_it_was_taken_at) {
    TestScene test;
    auto kept = newMovingClip("cut");
    std::optional<float> taken;
    {
        auto gone = newScaledModel("body", {}, 3.0f, newScaledModel("super", {kept}, 1.0f));
        taken = gone->animationScaleFor(*kept);
    }
    auto pause = newMovingClip("pause");
    auto node = test.makeNode<ModelSceneNode>(
        newScaledModel("body", {pause}, 3.0f, newScaledModel("super", {newMovingClip("cut")}, 1.0f)), ModelUsage::Creature);
    node->init();
    node->playAnimation("pause", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));

    auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
    node->playAnimation(kept, nullptr, properties);
    ASSERT_EQ(1ll, node->animationChannels().size());
    EXPECT_EQ(pause, node->animationChannels().front().anim);

    properties.scale = taken;
    node->playAnimation(kept, nullptr, properties);
    node->update(0.5f);
    ASSERT_EQ(1ll, node->animationChannels().size());
    EXPECT_EQ(kept, node->animationChannels().front().anim);
    EXPECT_NEAR(1.5f, rootX(*node), 1e-5);
}

// A scale of nothing is a scale: the clip of another model plays, and moves
// nothing.
TEST(ModelSceneNode, should_play_a_clip_of_another_model_at_a_scale_of_zero) {
    TestScene test;
    auto node = test.makeNode<ModelSceneNode>(newScaledModel("body", {}, 1.0f), ModelUsage::Creature);
    node->init();
    auto stunt = newMovingClip("cut");
    auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
    properties.scale = 0.0f;

    node->playAnimation(stunt, nullptr, properties);
    node->update(0.5f);

    ASSERT_EQ(1ll, node->animationChannels().size());
    EXPECT_EQ(stunt, node->animationChannels().front().anim);
    EXPECT_NEAR(0.0f, rootX(*node), 1e-5);
}

// A model left without a clip starts its own, at its chain's scale for it.
TEST(ModelSceneNode, should_start_its_default_clip_at_the_scale_of_its_chain) {
    TestScene test;
    auto node = test.scene->newModel(newScaledModel("body", {}, 3.0f, newScaledModel("super", {newMovingClip("default")}, 1.0f)), ModelUsage::Creature);

    node->update(0.0f);
    node->update(0.5f);

    EXPECT_NEAR(1.5f, rootX(*node), 1e-5);
}

TEST(ModelSceneNode, should_keep_lip_animation_alive_for_channel_lifetime) {
    // given
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("talk", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    auto lipAnim = std::make_shared<LipAnimation>(
        "talk", 1.0f, std::vector<LipAnimation::Keyframe> {{0.0f, 0}, {1.0f, 1}});

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("talk", lipAnim, AnimationProperties::fromFlags(AnimationFlags::loop));

    // then: the channel co-owns the lip animation
    ASSERT_EQ(1ll, modelSceneNode->animationChannels().size());
    EXPECT_EQ(2l, lipAnim.use_count());

    // when: the external owner releases while the looping channel is still active
    modelSceneNode->update(0.5f);
    lipAnim.reset();
    modelSceneNode->update(0.5f);

    // then: the lip animation is still alive, kept by the channel, and usable
    auto &channels = modelSceneNode->animationChannels();
    ASSERT_EQ(1ll, channels.size());
    ASSERT_TRUE(static_cast<bool>(channels[0].lipAnim));
    EXPECT_EQ(1l, channels[0].lipAnim.use_count());
    EXPECT_NEAR(1.0f, channels[0].lipAnim->length(), 1e-5);
}

// Lip sync shows in full from its first frame, here with the first shape it
// holds until its first key.
TEST(ModelSceneNode, lip_sync_shows_in_full_from_its_first_frame) {
    // given
    TestScene test;

    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    auto animations = std::vector<std::shared_ptr<Animation>> {
        newClip("talk", 1.0f, 0.25f, "root_node", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto modelSceneNode = test.scene->newModel(model, ModelUsage::Creature);
    auto lipAnim = std::make_shared<LipAnimation>(
        "talk", 1.0f, std::vector<LipAnimation::Keyframe> {{0.5f, 0}, {1.0f, 1}});

    // when
    modelSceneNode->playAnimation("talk", lipAnim, AnimationProperties::fromFlags(AnimationFlags::layer));
    modelSceneNode->update(0.1f);

    // then: shape 0 is the talk animation's pose a sixteenth of the way in
    const NamedNode root(*modelSceneNode, "root_node");
    ASSERT_TRUE(root);
    EXPECT_NEAR(1.0f / 16.0f, root.localTransform()[3].x, 1e-4);
}

// Lip sync that is over fades out over half a second, whatever the transition
// of its clip, into what the clip beneath it shows.
TEST(ModelSceneNode, lip_sync_fades_out_over_half_a_second) {
    BlendFixture fixture({makeHoldClip("pause", 1.0f, 0.0f, {{"arm", 0.0f}}),
                          makeHoldClip("talk", 1.0f, 0.1f, {{"arm", 1.0f}})});
    fixture.startIn("pause");
    const float length = 1.0f;
    const auto lips = std::make_shared<LipAnimation>("talk", length, std::vector<LipAnimation::Keyframe> {{0.0f, 0}, {length, 1}});
    fixture.node->playAnimation("talk", lips, AnimationProperties::fromFlags(AnimationFlags::layer));
    fixture.node->update(0.75f * length);
    ASSERT_NEAR(1.0f, fixture.x("arm"), 1e-5);

    // The update in which it ends counts toward the fade.
    fixture.node->update(0.25f);
    EXPECT_NEAR(0.5f, fixture.x("arm"), 1e-5);

    fixture.node->update(0.25f);
    EXPECT_NEAR(0.0f, fixture.x("arm"), 1e-5);
}

// A talk replayed for the next line goes on with that line's lip shapes. Lip
// sync takes a node's place and turn from the shape, and leaves its size.
TEST(ModelSceneNode, should_follow_the_new_lip_sync_of_a_replayed_talk) {
    // given a talk whose shapes each move and turn the arm by a sixteenth more
    auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto arm = std::make_shared<ModelNode>(1, "arm", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
    arm->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    arm->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    arm->quaternionTracks()[ControllerTypes::orientation].add(0.0f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    arm->quaternionTracks()[ControllerTypes::orientation].add(1.0f, glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
    arm->floatTracks()[ControllerTypes::scale].add(0.0f, 2.0f);
    root->addChild(arm);
    BlendFixture fixture({newClip("talk", 1.0f, 0.25f, "root_node", root, std::vector<Animation::Event>())});
    // Each line holds one shape. The shapes are arbitrary, but differ.
    auto speak = [&fixture](uint8_t shape) {
        auto line = std::make_shared<LipAnimation>("line", 1.0f, std::vector<LipAnimation::Keyframe> {{0.0f, shape}});
        fixture.node->playAnimation("talk", line, AnimationProperties::fromFlags(AnimationFlags::layer));
        fixture.node->update(0.1f);
    };
    auto expectShape = [&fixture](uint8_t shape) {
        const float share = (shape + 1) / 16.0f;
        const float angle = share * glm::half_pi<float>();
        const glm::mat4 &shown = NamedNode(*fixture.node, "arm").localTransform();
        EXPECT_NEAR(share, shown[3].x, 1e-4f);
        EXPECT_NEAR(std::cos(angle), shown[0].x, 1e-4f);
        EXPECT_NEAR(std::sin(angle), shown[0].y, 1e-4f);
    };

    // when, then
    speak(3);
    expectShape(3);
    speak(11);
    expectShape(11);
}

// A head that looks at something stays on it as the body turns under it.
TEST(ModelSceneNode, should_keep_looking_as_the_body_turns) {
    TestScene test;
    auto node = test.scene->newModel(makeHookedModel("body", {{"hturn_g", glm::vec3(0.0f)}}), ModelUsage::Creature);
    const auto head = node->findHook("hturn_g");
    const float angle = glm::radians(20.0f);
    ASSERT_TRUE(node->beginLookAt("hturn_g", 60.0f, 30.0f, false));
    node->setLookAtPoint(glm::vec3(-10.0f * std::sin(angle), 10.0f * std::cos(angle), 0.0f));
    for (int frame = 0; frame < 120; ++frame) {
        node->update(kReferenceFrameTime);
    }
    ASSERT_NEAR(20.0f, degreesFaced(head.transform()), 0.1f);

    for (int frame = 1; frame <= 5; ++frame) {
        node->setLocalTransform(glm::rotate(glm::mat4(1.0f), glm::radians(4.0f * frame), glm::vec3(0.0f, 0.0f, 1.0f)));
        node->update(kReferenceFrameTime);
        EXPECT_NEAR(20.0f, degreesFaced(head.transform()), 0.1f) << frame;
    }
}

// In the time constant it is given, a look goes all of the way but 1/e.
TEST(ModelSceneNode, should_turn_a_look_at_the_pace_it_is_given) {
    const float angle = glm::radians(30.0f);
    for (const float seconds : {0.1f, LookAt::kSeconds, 1.0f}) {
        TestScene test;
        auto node = test.scene->newModel(makeHookedModel("body", {{"hturn_g", glm::vec3(0.0f)}}), ModelUsage::Creature);
        ASSERT_TRUE(node->beginLookAt("hturn_g", 60.0f, 30.0f, false, seconds));
        node->setLookAtPoint(glm::vec3(-std::sin(angle), std::cos(angle), 0.0f));

        for (int frame = 0; frame < 6; ++frame) {
            node->update(seconds / 6.0f);
        }

        EXPECT_NEAR(30.0f * (1.0f - std::exp(-1.0f)), degreesFaced(node->findHook("hturn_g").transform()), 0.05f) << seconds;
    }
}

TEST(ModelSceneNode, a_look_at_ends_when_a_new_model_has_no_such_bone) {
    // given
    TestScene test;

    // A body with a head bone, swapped mid-look for a suit without one, as a
    // disguise does.
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto bodyRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, true, nullptr);
    bodyRoot->addChild(std::make_shared<ModelNode>(1, "hturn_g", glm::vec3(0.0f), identity, true, bodyRoot.get()));
    auto body = std::make_shared<Model>("body", 0, bodyRoot, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    body->init();
    auto suitRoot = std::make_shared<ModelNode>(0, "suit", glm::vec3(0.0f), identity, true, nullptr);
    std::vector<std::shared_ptr<Animation>> suitAnimations;
    suitAnimations.push_back(newClip("default", 1.0f, 0.0f, "", nullptr, std::vector<Animation::Event>()));
    auto suit = std::make_shared<Model>("suit", 0, suitRoot, suitAnimations, "", 1.0f);
    suit->init();

    auto modelSceneNode = test.scene->newModel(body, ModelUsage::Creature);
    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, false));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 0.0f, 0.0f));

    // when
    modelSceneNode->setModel(suit);
    // The first frame on the new model starts its default animation.
    modelSceneNode->update(1.0f / 60.0f);

    // then
    EXPECT_NO_THROW(modelSceneNode->update(1.0f / 60.0f));
}

// A head no clip moves goes back to rest when a look without the turn back
// to rest is let go, as one a clip moves goes back to the clip's pose.
TEST(ModelSceneNode, a_head_no_clip_moves_is_let_go_at_rest) {
    // given
    TestScene test;

    // The body's clip moves its root only. The model has the head nod.
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    const glm::quat nod {glm::angleAxis(0.25f, glm::vec3(1.0f, 0.0f, 0.0f))};
    auto bodyRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, true, nullptr);
    bodyRoot->addChild(std::make_shared<ModelNode>(1, "hturn_g", glm::vec3(0.0f), nod, true, bodyRoot.get()));
    auto animRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, false, nullptr);
    animRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    std::vector<std::shared_ptr<Animation>> animations;
    animations.push_back(newClip("default", 1.0f, 0.0f, "body", animRoot, std::vector<Animation::Event>()));
    auto body = std::make_shared<Model>("body", 0, bodyRoot, animations, "", 1.0f);
    body->init();
    auto modelSceneNode = test.scene->newModel(body, ModelUsage::Creature);
    modelSceneNode->update(1.0f / 60.0f);
    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, false));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 0.0f, 0.0f));
    for (int frame = 0; frame < 60; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }
    const NamedNode head(*modelSceneNode, "hturn_g");
    ASSERT_TRUE(head);
    ASSERT_LT(head.localTransform()[1].y, 0.9f);

    // when: past the quarter second it takes
    modelSceneNode->endLookAt();
    for (int frame = 0; frame < 20; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }

    // then
    EXPECT_FALSE(modelSceneNode->isLookingAt());
    EXPECT_LT(glm::distance(nod * glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(head.localTransform()[1])), 1e-5f);
}

// A look let go through rest, as TSL does, turns the head back to rest over a
// quarter second, then eases it into its clip's pose over another.
TEST(ModelSceneNode, a_look_let_go_through_rest_turns_back_to_rest_then_to_the_clip) {
    // given
    TestScene test;

    // The clip holds the head a quarter turn round.
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    const glm::quat clipTurn = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    auto bodyRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, true, nullptr);
    bodyRoot->addChild(std::make_shared<ModelNode>(1, "hturn_g", glm::vec3(0.0f), identity, true, bodyRoot.get()));
    auto animRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, false, nullptr);
    auto animHead = std::make_shared<ModelNode>(1, "hturn_g", glm::vec3(0.0f), identity, false, animRoot.get());
    animHead->quaternionTracks()[ControllerTypes::orientation].add(0.0f, clipTurn);
    animRoot->addChild(animHead);
    std::vector<std::shared_ptr<Animation>> animations;
    animations.push_back(newClip("turned", 1.0f, 0.0f, "body", animRoot, std::vector<Animation::Event>()));
    auto body = std::make_shared<Model>("body", 0, bodyRoot, animations, "", 1.0f);
    body->init();
    auto modelSceneNode = test.scene->newModel(body, ModelUsage::Creature);
    modelSceneNode->playAnimation("turned", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.0f / 60.0f);
    const NamedNode head(*modelSceneNode, "hturn_g");
    ASSERT_TRUE(head);

    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, true));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 10.0f, 0.0f));
    for (int frame = 0; frame < 60; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }
    // A turn shows as where it points the head's forward axis.
    auto facing = [](const glm::quat &turn) { return glm::vec3(glm::mat4_cast(turn)[1]); };
    // Where the look left the head: well away from both rest and the clip's pose.
    const glm::quat looked = glm::quat_cast(glm::mat3(head.localTransform()));
    const float apart = std::cos(glm::radians(30.0f));
    ASSERT_LT(glm::dot(facing(looked), facing(identity)), apart);
    ASSERT_LT(glm::dot(facing(looked), facing(clipTurn)), apart);

    auto expectFacing = [&head, &facing](const glm::quat &expected) {
        const glm::vec3 shown {head.localTransform()[1]};
        const glm::vec3 wanted {facing(expected)};
        EXPECT_NEAR(wanted.x, shown.x, 1e-4);
        EXPECT_NEAR(wanted.y, shown.y, 1e-4);
        EXPECT_NEAR(wanted.z, shown.z, 1e-4);
    };
    // Steps of a sixteenth of a second add up to the quarters exactly.
    const float step = 1.0f / 16.0f;

    // when
    modelSceneNode->endLookAt();
    modelSceneNode->update(step);
    modelSceneNode->update(step);

    // then: halfway back to rest
    EXPECT_FALSE(modelSceneNode->isLookingAt());
    expectFacing(glm::slerp(looked, identity, 0.5f));

    // when
    modelSceneNode->update(step);
    modelSceneNode->update(step);

    // then: at rest, with the clip's pose not yet let in
    expectFacing(identity);

    // when
    modelSceneNode->update(step);
    modelSceneNode->update(step);

    // then: halfway from rest into the clip's pose
    expectFacing(glm::slerp(identity, clipTurn, 0.5f));

    // when
    modelSceneNode->update(step);
    modelSceneNode->update(step);

    // then: in the clip's pose, and let go
    expectFacing(clipTurn);
}

// A looking head keeps the size and place its clip gives it, and stays hidden
// while its clip shrinks it to nothing.
TEST(ModelSceneNode, a_looking_head_keeps_its_size_and_place) {
    // given
    TestScene test;

    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    const glm::vec3 neck {0.0f, 0.0f, 1.5f};
    auto bodyRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, true, nullptr);
    bodyRoot->addChild(std::make_shared<ModelNode>(1, "hturn_g", neck, identity, true, bodyRoot.get()));
    std::vector<std::shared_ptr<Animation>> animations;
    for (const auto &[name, scale] : {std::pair {"grow", 2.0f}, std::pair {"hide", 0.0f}}) {
        auto animRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, false, nullptr);
        auto animHead = std::make_shared<ModelNode>(1, "hturn_g", neck, identity, false, animRoot.get());
        animHead->floatTracks()[ControllerTypes::scale].add(0.0f, scale);
        animRoot->addChild(animHead);
        animations.push_back(newClip(name, 1.0f, 0.0f, "body", animRoot, std::vector<Animation::Event>()));
    }
    auto body = std::make_shared<Model>("body", 0, bodyRoot, animations, "", 1.0f);
    body->init();
    auto modelSceneNode = test.scene->newModel(body, ModelUsage::Creature);
    modelSceneNode->playAnimation("grow", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.0f / 60.0f);
    const NamedNode head(*modelSceneNode, "hturn_g");
    ASSERT_TRUE(head);

    // when
    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, false));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 0.0f, 1.5f));
    for (int frame = 0; frame < 30; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }

    // then
    EXPECT_LT(glm::normalize(glm::vec3(head.localTransform()[1])).y, 0.9f);
    EXPECT_NEAR(2.0f, glm::length(glm::vec3(head.localTransform()[1])), 1e-4);
    EXPECT_NEAR(1.5f, head.localTransform()[3].z, 1e-5);

    // when
    modelSceneNode->playAnimation("hide", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.0f / 60.0f);

    // then
    const glm::mat4 &transform = head.localTransform();
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[0])), 1e-5);
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[1])), 1e-5);
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[2])), 1e-5);
    EXPECT_NEAR(1.5f, transform[3].z, 1e-5);

    // A look that starts while the head has no size has no turn to start from.
    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, false));
    modelSceneNode->playAnimation("grow", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.0f / 60.0f);
    EXPECT_NEAR(2.0f, glm::length(glm::vec3(head.localTransform()[1])), 1e-4);
}

TEST(ModelSceneNode, children_keep_the_order_the_model_lists_them_in) {
    // given
    TestScene test;

    // Enough children that an order by hash would show.
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    std::vector<std::string> names;
    for (uint16_t number = 1; number <= 32; ++number) {
        names.push_back("child_" + std::to_string(number));
        addSquareNode(*rootNode, number, names.back());
    }
    auto model = std::make_shared<Model>("some_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto modelSceneNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);

    // when
    modelSceneNode->init();

    // then
    std::vector<std::string> order;
    std::ranges::transform(modelSceneNode->below(), std::back_inserter(order), [](const auto &below) { return below.part->modelNode().name(); });
    EXPECT_EQ(order, names);
}

TEST(ModelSceneNode, should_give_an_attachment_only_when_it_is_a_model) {
    TestScene test;
    auto body = test.scene->newModel(makeHookedModel("body", {{"hand", glm::vec3(0.0f)}, {"camerahook", glm::vec3(0.0f)}}), ModelUsage::Creature);
    auto weapon = test.scene->newModel(makeHookedModel("weapon", {}), ModelUsage::Creature);
    auto camera = test.scene->newCamera();

    body->attach("hand", weapon);
    body->hang("camerahook", camera);

    EXPECT_EQ(weapon.get(), body->getAttachment("hand"));
    EXPECT_EQ(nullptr, body->getAttachment("camerahook"));
    EXPECT_EQ(nullptr, body->getAttachment("root"));
}

TEST(ModelSceneNode, should_tell_where_and_on_which_mesh_a_segment_first_meets_it) {
    TestScene test;
    const glm::quat unrotated(1.0f, 0.0f, 0.0f, 0.0f);
    auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), unrotated, true, nullptr);
    addSquareNode(*root, 1);
    auto part = std::make_shared<ModelNode>(2, "part", glm::vec3(2.0f, 0.0f, 0.0f), unrotated, true, root.get());
    root->addChild(part);
    addSquareNode(*part, 3);
    auto node = test.scene->newModel(std::make_shared<Model>("model", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Placeable);
    const glm::vec3 from(-10.0f, 0.1f, 0.0f);
    const glm::vec3 to(10.0f, 0.1f, 0.0f);

    auto hit = node->findSegmentHit(from, to);
    ASSERT_TRUE(hit);
    EXPECT_FLOAT_EQ(0.5f, hit->share);
    EXPECT_EQ(node->meshes()[0], hit->mesh);
    EXPECT_EQ(glm::vec3(-1.0f, 0.0f, 0.0f), hit->normal);

    hit = node->findSegmentHit(from, to, "part");
    ASSERT_TRUE(hit);
    EXPECT_FLOAT_EQ(0.6f, hit->share);
    EXPECT_EQ(node->meshes()[1], hit->mesh);
    EXPECT_FALSE(node->findSegmentHit(from, to, "no_such_part"));

    // Turned half round, its part comes first and faces the other way.
    node->setLocalTransform(glm::rotate(glm::pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
    hit = node->findSegmentHit(from, to);
    ASSERT_TRUE(hit);
    EXPECT_FLOAT_EQ(0.4f, hit->share);
    EXPECT_EQ(node->meshes()[1], hit->mesh);
    EXPECT_NEAR(1.0f, hit->normal.x, 1e-5f);
}

namespace {

// A body that wears a head, which wears a mask, and a spark that only hangs
// from the body's hand. Each is a square across the x axis with two clips: the
// spark at -5, the mask at -3, the head at -2 and the body at 0.
struct DressedBodyFixture : TestScene {
    std::shared_ptr<ModelSceneNode> body;
    std::shared_ptr<ModelSceneNode> head;
    std::shared_ptr<ModelSceneNode> mask;
    ShownModel spark;

    DressedBodyFixture() {
        body = scene->newModel(newSquareModel("body", {{"headhook", -2.0f}, {"hand", -5.0f}}), ModelUsage::Creature);
        head = scene->newModel(newSquareModel("head", {{"maskhook", -1.0f}}), ModelUsage::Creature);
        mask = scene->newModel(newSquareModel("mask", {}), ModelUsage::Equipment);
        head->attach("maskhook", mask);
        body->attach("headhook", head);
        spark = ShownModel(newSquareModel("spark", {}), body->findHook("hand"));
    }

    std::shared_ptr<Model> newSquareModel(const std::string &name, const std::vector<std::pair<std::string, float>> &hooks) {
        const glm::quat unrotated(1.0f, 0.0f, 0.0f, 0.0f);
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), unrotated, true, nullptr);
        addSquareNode(*root, 1);
        for (const auto &[hook, x] : hooks) {
            root->addChild(std::make_shared<ModelNode>(static_cast<uint16_t>(1 + root->children().size()), hook, glm::vec3(x, 0.0f, 0.0f), unrotated, true, root.get()));
        }
        auto clipRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), unrotated, false, nullptr);
        std::vector<std::shared_ptr<Animation>> clips;
        for (const auto &clip : {"wave", "nod"}) {
            clips.push_back(newClip(clip, 1.0f, 0.5f, "root_node", clipRoot, std::vector<Animation::Event>()));
        }
        return std::make_shared<Model>(name, MdlClassification::character, root, clips, "", 1.0f);
    }
};

} // namespace

TEST(ModelSceneNode, should_pass_its_look_on_to_what_it_wears_and_not_to_what_only_hangs_from_it) {
    DressedBodyFixture fixture;
    const auto scanLines = std::make_shared<Texture>("holo", TextureType::TwoDim, Texture::Properties());
    const glm::vec3 red(1.0f, 0.0f, 0.0f);

    fixture.body->setFadeAlpha(0.5f);
    fixture.body->setHologramTexture(scanLines);
    fixture.body->setHiliteColor(red);

    for (const auto &worn : {fixture.head, fixture.mask}) {
        EXPECT_EQ(0.5f, worn->fadeAlpha()) << worn->model().name();
        EXPECT_EQ(scanLines, worn->hologramTexture()) << worn->model().name();
        EXPECT_EQ(red, worn->hiliteColor()) << worn->model().name();
    }
    EXPECT_EQ(1.0f, fixture.spark->fadeAlpha());
    EXPECT_EQ(nullptr, fixture.spark->hologramTexture());
    EXPECT_FALSE(fixture.spark->hiliteColor());
}

TEST(ModelSceneNode, should_pass_its_clips_on_to_what_it_wears_and_not_to_what_only_hangs_from_it) {
    DressedBodyFixture fixture;
    const auto waving = [](const ModelSceneNode &model) -> const AnimationProperties & {
        return model.animationChannels().front().properties;
    };
    const auto looping = AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate);

    fixture.body->playAnimation("wave", nullptr, looping);
    EXPECT_TRUE(fixture.mask->isAnimationPlaying("wave"));
    EXPECT_FALSE(fixture.spark->isAnimationPlaying("wave"));

    // Nor does it change the clip that what hangs from it plays by itself.
    fixture.spark->playAnimation("wave", nullptr, looping);
    fixture.body->setAnimationSpeed("wave", 2.0f);
    fixture.body->endAnimationLoop("wave");
    for (const auto &worn : {fixture.head, fixture.mask}) {
        EXPECT_EQ(2.0f, waving(*worn).speed) << worn->model().name();
        EXPECT_FALSE(waving(*worn).flags & AnimationFlags::loop) << worn->model().name();
    }
    EXPECT_EQ(1.0f, waving(*fixture.spark).speed);
    EXPECT_TRUE(waving(*fixture.spark).flags & AnimationFlags::loop);

    // Nor does it bring that clip in at once when it does its own.
    fixture.body->update(kReferenceFrameTime);
    fixture.spark->update(kReferenceFrameTime);
    const auto blending = AnimationProperties::fromFlags(AnimationFlags::blend | AnimationFlags::propagate);
    fixture.body->playAnimation("nod", nullptr, blending);
    fixture.spark->playAnimation("nod", nullptr, blending);
    fixture.body->skipTransitions();
    for (const auto &worn : {fixture.head, fixture.mask}) {
        EXPECT_FALSE(worn->animationChannels().front().transition) << worn->model().name();
    }
    EXPECT_TRUE(fixture.spark->animationChannels().front().transition);
}

TEST(ModelSceneNode, should_list_the_parts_of_the_model_it_shows_and_not_those_of_models_on_it) {
    DressedBodyFixture fixture;
    EXPECT_EQ(1u, fixture.body->meshes().size());

    fixture.body->setModel(makeHookedModel("bare", {}));

    EXPECT_TRUE(fixture.body->meshes().empty());
}

TEST(ModelSceneNode, should_be_as_big_and_be_hit_as_what_it_wears_and_not_as_what_only_hangs_from_it) {
    DressedBodyFixture fixture;

    EXPECT_FLOAT_EQ(-3.0f, fixture.body->aabb().min().x);
    // From x = -10 to 10, so that the mask at -3 is met after 7 of 20 units.
    const auto hit = fixture.body->intersectWithAttachments(glm::vec3(-10.0f, 0.1f, 0.0f), glm::vec3(10.0f, 0.1f, 0.0f));
    ASSERT_TRUE(hit);
    EXPECT_FLOAT_EQ(0.35f, *hit);

    fixture.head->detach(*fixture.mask);
    fixture.body->detach(*fixture.head);
    EXPECT_FLOAT_EQ(0.0f, fixture.body->aabb().min().x);
}

TEST(ModelSceneNode, should_hold_what_it_wears_and_what_hangs_from_it_and_let_them_go_with_it) {
    TestScene test;
    const auto newModel = [&test](const std::string &name) {
        return test.scene->newModel(makeHookedModel(name, {{"hook", glm::vec3(1.0f, 2.0f, 3.0f)}}), ModelUsage::Creature);
    };
    auto body = newModel("body");
    const auto gun = newModel("gun");
    std::weak_ptr<ModelSceneNode> head, mask, spark;
    {
        const auto newHead = newModel("head");
        const auto newMask = newModel("mask");
        const auto newSpark = newModel("spark");
        newHead->attach("hook", newMask);
        body->attach("hook", newHead);
        body->hang("hook", newSpark);
        body->attach("hook", gun);
        head = newHead;
        mask = newMask;
        spark = newSpark;
    }
    EXPECT_FALSE(head.expired() || mask.expired() || spark.expired());
    EXPECT_EQ(head.lock().get(), body->getAttachment("hook")) << "the first worn there";

    body->detach(*spark.lock());
    EXPECT_TRUE(spark.expired());

    body.reset();
    EXPECT_TRUE(head.expired());
    EXPECT_TRUE(mask.expired());
    EXPECT_FALSE(gun->isHanging());
    EXPECT_EQ(glm::vec3(1.0f, 2.0f, 3.0f), gun->origin()) << "something held elsewhere stays where it was";
    gun->setLocalTransform(glm::mat4(1.0f));
    EXPECT_EQ(glm::vec3(0.0f), gun->origin()) << "until it is given a place";
}

TEST(ModelSceneNode, should_take_a_node_from_where_it_hung) {
    TestScene test;
    const glm::vec3 handPlace(1.0f, 0.0f, 0.0f);
    auto first = test.scene->newModel(makeHookedModel("first", {{"hand", handPlace}}), ModelUsage::Creature);
    auto second = test.scene->newModel(makeHookedModel("second", {{"hand", 2.0f * handPlace}}), ModelUsage::Creature);
    auto weapon = test.scene->newModel(makeHookedModel("weapon", {}), ModelUsage::Equipment);
    first->attach("hand", weapon);

    second->hang("hand", weapon);
    EXPECT_EQ(nullptr, first->getAttachment("hand"));
    EXPECT_EQ(second.get(), weapon->holder());
    EXPECT_EQ(2.0f * handPlace, weapon->origin());

    second->hang(weapon);
    EXPECT_EQ(glm::vec3(0.0f), weapon->origin()) << "from the model itself";
    second->attach("no_such_node", weapon);
    EXPECT_EQ(second.get(), weapon->holder()) << "a model without the node does not take it";
    first->detach(*weapon);
    EXPECT_EQ(second.get(), weapon->holder()) << "nor does one it is not on let it go";
}

TEST(ModelSceneNode, should_clear_all_that_is_at_a_hook_and_nothing_else) {
    TestScene test;
    auto body = test.scene->newModel(makeHookedModel("body", {{"hand", glm::vec3(0.0f)}, {"head", glm::vec3(0.0f)}}), ModelUsage::Creature);
    std::vector<std::shared_ptr<ModelSceneNode>> things;
    for (int i = 0; i < 4; ++i) {
        things.push_back(test.scene->newModel(makeHookedModel("thing", {}), ModelUsage::Equipment));
    }
    body->attach("hand", things[0]);
    body->hang("head", things[1]);
    body->hang("hand", things[2]);
    body->hang(things[3]);

    body->clearHook("hand");
    body->clearHook("no_such_node");

    EXPECT_FALSE(things[0]->isHanging());
    EXPECT_TRUE(things[1]->isHanging());
    EXPECT_FALSE(things[2]->isHanging());
    EXPECT_TRUE(things[3]->isHanging());
}
