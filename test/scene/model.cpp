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
#include "reone/graphics/options.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/scene/collision.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/modelnode.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/framerate.h"
#include "reone/system/stream/memoryinput.h"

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
using testing::ReturnRef;

class MockUser : public IUser {
public:
    ~MockUser() {}
};

TEST(SceneInitializer, defaults_to_orthographic_projection_and_default_depth) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();

    gui::SceneInitializer(*scene)
        .aspect(2.5f)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_EQ(CameraType::Orthographic, camera->type());
    EXPECT_FLOAT_EQ(kDefaultClipPlaneNear, camera->zNear());
    EXPECT_FLOAT_EQ(kDefaultClipPlaneFar, camera->zFar());
}

TEST(SceneInitializer, perspective_uses_requested_fov_aspect_and_depth) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    constexpr float kVerticalFov = glm::radians(35.0f);

    gui::SceneInitializer(*scene)
        .aspect(2.5f)
        .depth(0.1f, 10000.0f)
        .perspective(kVerticalFov)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = std::dynamic_pointer_cast<PerspectiveCamera>(maybeCameraNode->get().camera());
    ASSERT_TRUE(camera);
    EXPECT_FLOAT_EQ(kVerticalFov, camera->fovy());
    EXPECT_FLOAT_EQ(2.5f, camera->aspect());
    EXPECT_FLOAT_EQ(0.1f, camera->zNear());
    EXPECT_FLOAT_EQ(10000.0f, camera->zFar());
}

TEST(SceneInitializer, camera_tracks_authored_model_hook_after_initialization) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto cameraHook = std::make_shared<ModelNode>(1, "camerahook", glm::vec3(3.0f, 4.0f, 5.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(cameraHook);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    std::shared_ptr<ModelSceneNode> sceneModel;

    gui::SceneInitializer(*scene)
        .modelSupplier([&model, &sceneModel](ISceneGraph &graph) {
            sceneModel = graph.newModel(model, ModelUsage::GUI);
            return sceneModel;
        })
        .cameraFromModelNode("camerahook")
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_LT(glm::length(camera->position() - glm::vec3(3.0f, 4.0f, 5.0f)), 1e-5f);

    auto hookNode = sceneModel->getNodeByName("camerahook");
    ASSERT_TRUE(hookNode);
    hookNode->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(6.0f, 7.0f, 8.0f)));
    EXPECT_LT(glm::length(camera->position() - glm::vec3(6.0f, 7.0f, 8.0f)), 1e-5f);
}

TEST(SceneInitializer, static_camera_hook_preserves_local_camera_transform) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto cameraHook = std::make_shared<ModelNode>(1, "camerahook", glm::vec3(3.0f, 4.0f, 5.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(cameraHook);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();

    gui::SceneInitializer(*scene)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .cameraFromModelNode("camerahook")
        .cameraTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)))
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_LT(glm::length(camera->position() - glm::vec3(4.0f, 6.0f, 8.0f)), 1e-5f);
}

TEST(ModelSceneNode, should_build_from_model) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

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
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();

    // then
    EXPECT_EQ(1ll, modelSceneNode->children().size());

    auto rootNodeSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootNodeSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Dummy), static_cast<int>(rootNodeSceneNode->type()));

    EXPECT_EQ(3ll, rootNodeSceneNode->children().size());

    auto meshSceneNode = modelSceneNode->getNodeByName("mesh_node");
    EXPECT_TRUE(static_cast<bool>(meshSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Mesh), static_cast<int>(meshSceneNode->type()));

    auto lightSceneNode = modelSceneNode->getNodeByName("light_node");
    EXPECT_TRUE(static_cast<bool>(lightSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Light), static_cast<int>(lightSceneNode->type()));

    auto emitterSceneNode = modelSceneNode->getNodeByName("emitter_node");
    EXPECT_TRUE(static_cast<bool>(emitterSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Emitter), static_cast<int>(emitterSceneNode->type()));
}

namespace {

// A model carrying several zero-length animations on disjoint nodes, which is
// the shape of the shipped minigame HUD: one heading pose plus a contact loop
// per fighter, all needing to run at once.
struct OverlayModelFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelNode> rootNode;
    std::vector<std::shared_ptr<Animation>> animations;
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;

    explicit OverlayModelFixture(const std::vector<std::string> &names) {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());
        rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f),
                                               glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        for (const auto &name : names) {
            auto animRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f),
                                                        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
            animations.push_back(std::make_shared<Animation>(
                name, 0.0f, 0.0f, "", animRoot, std::vector<Animation::Event>()));
        }
        model = std::make_shared<Model>("hud_model", 0, rootNode, animations, "", 1.0f);
        node = std::make_shared<ModelSceneNode>(model, ModelUsage::Placeable, *scene,
                                                graphicsModule.services(),
                                                audioModule.services(),
                                                resourceModule.services());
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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);

    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::fireForget));
    modelSceneNode->update(1.25f);

    // then
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(1ll, channels.size());
    EXPECT_EQ(1.0f, channels[0].time);
    EXPECT_TRUE(channels[0].finished);
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(1.0f, rootPosition.x, 1e-5);
    EXPECT_NEAR(2.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(3.0f, rootPosition.z, 1e-5);
}


TEST(ModelSceneNode, should_retarget_external_animation_root_to_live_model_root) {
    // given: retail stunt animations carry placement on a proxy model root,
    // while the live participant uses its appearance model's root name.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto liveRoot = std::make_shared<ModelNode>(
        0, "pmbbs", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto proxyRoot = std::make_shared<ModelNode>(
        0, "m12aa_c01_char01", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    proxyRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    proxyRoot->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 5.0f, 6.0f));

    auto external = std::make_shared<Animation>(
        "cut003w", 1.0f, 0.0f, "", proxyRoot,
        std::vector<Animation::Event>());
    auto model = std::make_shared<Model>(
        "pmbbs", 0, liveRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when: a clip of another model carries that model's scale
    modelSceneNode->init();
    auto properties = AnimationProperties::fromFlags(AnimationFlags::external);
    properties.scale = 1.0f;
    modelSceneNode->playAnimation(*external, nullptr, properties);
    modelSceneNode->update(1.0f);

    // then
    auto rootSceneNode = modelSceneNode->getNodeByName("pmbbs");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    const auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(4.0f, rootPosition.x, 1e-5);
    EXPECT_NEAR(5.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(6.0f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_animate_whole_model_when_animation_root_names_a_missing_node) {
    // given: TSL's planet_04 was copied from planet_03: its animations are
    // still rooted at planet_03, a node planet_04 does not contain, and their
    // node tree, copied with them, is still named after it.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(
        0, "planet_04", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(
        0, "planet_03", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("zoomin", 1.0f, 0.0f, "planet_03", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("planet_04", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Placeable,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("zoomin", nullptr, AnimationProperties());
    modelSceneNode->update(0.5f);

    // then
    auto rootSceneNode = modelSceneNode->getNodeByName("planet_04");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    const auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(0.5f, rootPosition.x, 1e-5);
    EXPECT_NEAR(1.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(1.5f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_animate_only_the_branch_an_animation_tree_holds) {
    // given: an animation rooted at "arm" holds, as a made animation does,
    // only the branch from the root down to "arm" and below it, with tracks
    // on "arm" and its child "hand"; the model also has a "leg".
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto makeNode = [](uint16_t number, const std::string &name, bool animated, ModelNode *parent) {
        auto node = std::make_shared<ModelNode>(
            number, name, glm::vec3(0.0f),
            glm::quat(1.0f, 0.0f, 0.0f, 0.0f), animated, parent);
        if (parent) {
            parent->addChild(node);
        }
        return node;
    };
    auto addPositionTrack = [](ModelNode &node, glm::vec3 end) {
        node.vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        node.vectorTracks()[ControllerTypes::position].add(1.0f, end);
    };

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
        std::make_shared<Animation>("wave", 1.0f, 0.0f, "arm", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("wave", nullptr, AnimationProperties());
    modelSceneNode->update(1.0f);

    // then
    auto armSceneNode = modelSceneNode->getNodeByName("arm");
    auto handSceneNode = modelSceneNode->getNodeByName("hand");
    auto legSceneNode = modelSceneNode->getNodeByName("leg");
    ASSERT_TRUE(static_cast<bool>(armSceneNode));
    ASSERT_TRUE(static_cast<bool>(handSceneNode));
    ASSERT_TRUE(static_cast<bool>(legSceneNode));
    EXPECT_NEAR(1.0f, armSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(2.0f, armSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(3.0f, armSceneNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(4.0f, handSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(5.0f, handSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(6.0f, handSceneNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode->localTransform()[3].z, 1e-5);
}

TEST(ModelSceneNode, should_not_animate_nodes_above_the_models_animation_root) {
    // given: a model whose animation root is its "body", below its root; the
    // animation carries tracks on both.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto makeNode = [](uint16_t number, const std::string &name, bool animated, ModelNode *parent) {
        auto node = std::make_shared<ModelNode>(
            number, name, glm::vec3(0.0f),
            glm::quat(1.0f, 0.0f, 0.0f, 0.0f), animated, parent);
        if (parent) {
            parent->addChild(node);
        }
        return node;
    };
    auto addPositionTrack = [](ModelNode &node, glm::vec3 end) {
        node.vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        node.vectorTracks()[ControllerTypes::position].add(1.0f, end);
    };

    auto rootNode = makeNode(0, "root_node", false, nullptr);
    makeNode(1, "body", true, rootNode.get());

    auto animRootNode = makeNode(0, "root_node", false, nullptr);
    auto animBody = makeNode(1, "body", false, animRootNode.get());
    addPositionTrack(*animRootNode, glm::vec3(7.0f, 8.0f, 9.0f));
    addPositionTrack(*animBody, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("move", 1.0f, 0.0f, "", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("move", nullptr, AnimationProperties());
    modelSceneNode->update(1.0f);

    // then
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    auto bodySceneNode = modelSceneNode->getNodeByName("body");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    ASSERT_TRUE(static_cast<bool>(bodySceneNode));
    EXPECT_NEAR(0.0f, rootSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(0.0f, rootSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(0.0f, rootSceneNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(1.0f, bodySceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(2.0f, bodySceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(3.0f, bodySceneNode->localTransform()[3].z, 1e-5);
}

TEST(ModelSceneNode, should_apply_external_stunt_tracks_to_an_attached_appearance_head) {
    // given: Game 5's cut003w proxy has no local clip on pmhb05, but carries
    // matching facial nodes whose tracks close the player's eyes.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>(
        "test", pipelineFactory, graphicsOpt,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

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

    auto external = std::make_shared<Animation>(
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
    auto accessoryOverlay = std::make_shared<Animation>(
        "local_overlay", 1.0f, 0.0f, "", accessoryAnimRoot,
        std::vector<Animation::Event>());
    auto accessoryModel = std::make_shared<Model>(
        "unrelated_creature_attachment", 0, accessoryRoot,
        std::vector<std::shared_ptr<Animation>> {accessoryOverlay}, "", 1.0f);
    auto body = std::make_shared<ModelSceneNode>(
        bodyModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto head = std::make_shared<ModelSceneNode>(
        headModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto accessory = std::make_shared<ModelSceneNode>(
        accessoryModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

    // when
    body->init();
    head->init();
    accessory->init();
    body->attach("headhook", *head);
    body->attach("accessoryhook", *accessory);
    accessory->playAnimation(
        "local_overlay", nullptr,
        AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    // A clip of another model carries that model's scale.
    auto properties = AnimationProperties::fromFlags(AnimationFlags::propagate | AnimationFlags::external);
    properties.scale = 1.0f;
    body->playAnimation(*external, nullptr, properties);
    body->update(1.0f);

    // then
    auto bodyRootNode = body->getNodeByName("pmbbs");
    auto headRootNode = head->getNodeByName("pmhb05");
    auto eyelidNode = head->getNodeByName("eyeLid");
    ASSERT_TRUE(static_cast<bool>(bodyRootNode));
    ASSERT_TRUE(static_cast<bool>(headRootNode));
    ASSERT_TRUE(static_cast<bool>(eyelidNode));
    EXPECT_NEAR(4.0f, bodyRootNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(5.0f, bodyRootNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(6.0f, bodyRootNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(0.0f, headRootNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(-0.25f, eyelidNode->localTransform()[3].z, 1e-5);
    EXPECT_EQ("local_overlay", accessory->activeAnimationName());
    EXPECT_EQ(1u, accessory->animationChannels().size());
}

TEST(SceneInitializer, turns_the_room_half_round_about_the_up_axis) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    auto roomRootNode = std::make_shared<ModelNode>(0, "room_root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto roomModel = std::make_shared<Model>("gui_room", 0, roomRootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    roomModel->init();
    auto room = scene->newModel(roomModel, ModelUsage::Room);

    gui::SceneInitializer(*scene)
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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());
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
struct LoopingModelFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelSceneNode> body;
    std::shared_ptr<ModelSceneNode> head;

    LoopingModelFixture() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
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
            std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};
        auto model = std::make_shared<Model>(name, 0, rootNode, animations, "", 1.0f);
        auto node = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        node->init();
        return node;
    }
};

} // namespace

TEST(ModelSceneNode, an_ended_loop_plays_to_its_end_and_holds_there_on_attachments_too) {
    LoopingModelFixture fixture;
    fixture.body->attach("headhook", *fixture.head);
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
    struct Listener : IAnimationEventListener {
        std::vector<std::string> names;
        void onEventSignalled(const std::string &name) override { names.push_back(name); }
    };
    LoopingModelFixture fixture;
    Animation animation {"with_events", 1.0f, 0.0f, "root_node", nullptr, {{0.0f, "first"}, {1.0f, "last"}}};
    auto signalled = [&](float speed, float startTime) {
        Listener listener;
        fixture.body->setAnimationEventListener(listener);
        auto properties = AnimationProperties::fromFlags(0);
        properties.speed = speed;
        properties.scale = 1.0f;
        properties.startTime = startTime;
        fixture.body->playAnimation(animation, nullptr, properties);
        fixture.body->update(0.0f);
        fixture.body->update(0.25f);
        fixture.body->update(0.25f);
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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.25f);

    // then: the loop carries the time it ran over into its next round
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(1ll, channels.size());
    EXPECT_NEAR(0.25f, channels[0].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(0.25f, rootPosition.x, 1e-5);
    EXPECT_NEAR(0.5f, rootPosition.y, 1e-5);
    EXPECT_NEAR(0.75f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_compose_world_transforms_of_animated_chain_and_attachment) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>(
        "test", pipelineFactory, graphicsOpt,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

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
    auto animation = std::make_shared<Animation>(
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
    auto body = std::make_shared<ModelSceneNode>(
        bodyModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto prop = std::make_shared<ModelSceneNode>(
        propModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

    // when
    body->init();
    prop->init();
    body->attach("hook", *prop);
    body->setLocalTransform(glm::translate(glm::vec3(10.0f, 0.0f, 0.0f)));
    body->playAnimation("pose", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    body->update(0.5f);

    // then
    auto rootNode = body->getNodeByName("root");
    auto spineNode = body->getNodeByName("spine");
    auto hookNode = body->getNodeByName("hook");
    ASSERT_TRUE(static_cast<bool>(rootNode));
    ASSERT_TRUE(static_cast<bool>(spineNode));
    ASSERT_TRUE(static_cast<bool>(hookNode));
    for (const SceneNode *node : std::initializer_list<const SceneNode *> {rootNode, spineNode, hookNode, prop.get()}) {
        const glm::mat4 expected = node->parent()->absoluteTransform() * node->localTransform();
        for (int column = 0; column < 4; ++column) {
            for (int row = 0; row < 4; ++row) {
                EXPECT_NEAR(expected[column][row], node->absoluteTransform()[column][row], 1e-5);
            }
        }
    }
    // Animated positions add to the rest position, so the spine sits at
    // z = 1 + 3. It turns a quarter about Z, so the hook's offset along +Y
    // lands along -X: (10 + 2 - 1, 0, 4).
    const glm::vec3 propOrigin {prop->absoluteTransform()[3]};
    EXPECT_NEAR(11.0f, propOrigin.x, 1e-5);
    EXPECT_NEAR(0.0f, propOrigin.y, 1e-5);
    EXPECT_NEAR(4.0f, propOrigin.z, 1e-5);
}

TEST(ModelSceneNode, should_restart_a_completed_queued_animation_explicitly) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 0.0f, 0.0f));
    auto animation = std::make_shared<Animation>("presentation", 1.0f, 0.0f, "root_node", animRootNode, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    model->init();

    auto modelSceneNode = scene->newModel(model, ModelUsage::GUI);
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
    ASSERT_TRUE(modelSceneNode->animationChannels().front().stateByIndex.empty());

    modelSceneNode->update(0.25f);
    EXPECT_FALSE(modelSceneNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(0.25f, modelSceneNode->animationChannels().front().time);
    EXPECT_NEAR(1.0f, modelSceneNode->getNodeByName("root_node")->localTransform()[3].x, 1e-5);
}

TEST(ModelSceneNode, should_not_restart_an_animation_that_is_not_queued) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto queued = std::make_shared<Animation>("queued", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto notQueued = std::make_shared<Animation>("not_queued", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {queued, notQueued}, "", 1.0f);
    model->init();

    auto modelSceneNode = scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    modelSceneNode->playAnimation("queued");
    modelSceneNode->update(0.25f);

    ASSERT_FALSE(modelSceneNode->restartAnimation("not_queued"));
    ASSERT_EQ(1, modelSceneNode->animationChannels().size());
    EXPECT_EQ(queued.get(), modelSceneNode->animationChannels().front().anim);
    EXPECT_FLOAT_EQ(0.25f, modelSceneNode->animationChannels().front().time);
}

TEST(ModelSceneNode, should_restart_only_the_requested_overlay_channel) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto first = std::make_shared<Animation>("first", 2.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto second = std::make_shared<Animation>("second", 2.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {first, second}, "", 1.0f);
    model->init();

    auto modelSceneNode = scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    auto overlay = AnimationProperties::fromFlags(AnimationFlags::loopOverlay);
    modelSceneNode->playAnimation("first", nullptr, overlay);
    modelSceneNode->playAnimation("second", nullptr, overlay);
    modelSceneNode->update(0.5f);

    ASSERT_TRUE(modelSceneNode->restartAnimation("first"));
    ASSERT_EQ(2, modelSceneNode->animationChannels().size());
    EXPECT_EQ(second.get(), modelSceneNode->animationChannels()[0].anim);
    EXPECT_FLOAT_EQ(0.5f, modelSceneNode->animationChannels()[0].time);
    EXPECT_EQ(first.get(), modelSceneNode->animationChannels()[1].anim);
    EXPECT_FLOAT_EQ(0.0f, modelSceneNode->animationChannels()[1].time);
}

TEST(ModelSceneNode, should_play_two_overlayed_animations) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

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
        std::make_shared<Animation>("animation1", 1.0f, 0.5f, "root_node", anim1RootNode, std::vector<Animation::Event>()),
        std::make_shared<Animation>("animation2", 2.0f, 0.5f, "root_node", anim2RootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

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
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(0.25f, rootPosition.x, 1e-5);
    EXPECT_NEAR(0.5f, rootPosition.y, 1e-5);
    EXPECT_NEAR(0.75f, rootPosition.z, 1e-5);
    auto dummySceneNode = modelSceneNode->getNodeByName("dummy_node");
    EXPECT_TRUE(static_cast<bool>(dummySceneNode));
    auto &dummyPosition = dummySceneNode->localTransform()[3];
    EXPECT_NEAR(2.5f, dummyPosition.x, 1e-5);
    EXPECT_NEAR(3.125f, dummyPosition.y, 1e-5);
    EXPECT_NEAR(3.75f, dummyPosition.z, 1e-5);
}

// A keyed scale sizes the node and what hangs from it; the node keeps its
// place under its parent.
TEST(ModelSceneNode, a_scale_key_leaves_a_node_where_it_is) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, true, nullptr);
    auto animRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, false, nullptr);
    animRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    animRoot->floatTracks()[ControllerTypes::scale].add(0.0f, 2.0f);
    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("grow", 1.0f, 0.0f, "root_node", animRoot, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto modelSceneNode = scene->newModel(model, ModelUsage::Creature);

    // when
    modelSceneNode->playAnimation("grow", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(0.1f);

    // then
    const glm::mat4 &transform = modelSceneNode->getNodeByName("root_node")->localTransform();
    EXPECT_NEAR(1.0f, transform[3].x, 1e-5);
    EXPECT_NEAR(2.0f, glm::length(glm::vec3(transform[0])), 1e-5);
}

TEST(ModelSceneNode, hould_transition_between_two_animations) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto anim1RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto anim2RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim2RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim2RootNode->vectorTracks()[ControllerTypes::position].add(2.0f, glm::vec3(4.0f, 5.0f, 6.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("animation1", 1.0f, 0.5f, "root_node", anim1RootNode, std::vector<Animation::Event>()),
        std::make_shared<Animation>("animation2", 2.0f, 0.5f, "root_node", anim2RootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("animation1", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    modelSceneNode->playAnimation("animation2", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    modelSceneNode->update(1.25f);

    // then
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(2ll, channels.size());
    EXPECT_NEAR(1.25f, channels[0].time, 1e-5);
    EXPECT_NEAR(0.0f, channels[1].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    EXPECT_TRUE(!channels[1].finished);
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(2.5f, rootPosition.x, 1e-5);
    EXPECT_NEAR(3.125f, rootPosition.y, 1e-5);
    EXPECT_NEAR(3.75f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_blend_a_clip_in_alike_at_any_frame_rate) {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();
    SceneGraph scene("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // "from" holds the root at the origin, and "to" holds it at (1, 0, 0)
    // and blends in over a quarter of a second.
    const float transitionTime = 0.25f;
    auto makeClip = [](const std::string &name, float x, float transition) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        root->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(x, 0.0f, 0.0f));
        root->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(x, 0.0f, 0.0f));
        return std::make_shared<Animation>(name, 1.0f, transition, "root_node", root, std::vector<Animation::Event>());
    };
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animations = std::vector<std::shared_ptr<Animation>> {makeClip("from", 0.0f, 0.0f), makeClip("to", 1.0f, transitionTime)};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);

    // The share left a sixth of a second in, frame by frame at kReferenceFrameRate.
    const float transitionFrames = transitionTime * kReferenceFrameRate;
    const int framesGone = static_cast<int>(kReferenceFrameRate / 6.0f);
    float left = 1.0f;
    for (int frame = 1; frame <= framesGone; ++frame) {
        left *= 1.0f - static_cast<float>(frame) / transitionFrames;
    }
    // A sixth of a second is a whole number of frames at each rate.
    for (int rate : {30, 60, 120, 144, 240}) {
        auto node = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        node->init();
        const float frameTime = 1.0f / static_cast<float>(rate);
        node->playAnimation("from", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
        node->update(frameTime);
        node->playAnimation("to", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
        float x = node->getNodeByName("root_node")->localTransform()[3].x;
        bool movesEveryFrame = true;
        for (int frame = 0; frame < rate / 6; ++frame) {
            node->update(frameTime);
            const float next = node->getNodeByName("root_node")->localTransform()[3].x;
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
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();
    SceneGraph scene("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // "from" keys the alpha at 0 and the colour black; "to" keys the alpha at
    // 1 and an arbitrary colour, and blends in over a quarter of a second.
    const glm::vec3 toColor(1.0f, 0.5f, 0.25f);
    auto makeClip = [](const std::string &name, float alpha, glm::vec3 color, float transition) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        auto emitter = std::make_shared<ModelNode>(1, "emitter", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
        emitter->floatTracks()[ControllerTypes::alphaStart].add(0.0f, alpha);
        emitter->vectorTracks()[ControllerTypes::colorStart].add(0.0f, color);
        root->addChild(emitter);
        return std::make_shared<Animation>(name, 1.0f, transition, "root_node", root, std::vector<Animation::Event>());
    };
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto emitterData = std::make_shared<ModelNode::Emitter>();
    emitterData->updateMode = ModelNode::Emitter::UpdateMode::Fountain;
    emitterData->renderMode = ModelNode::Emitter::RenderMode::Normal;
    auto emitterNode = std::make_shared<ModelNode>(1, "emitter", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitterData);
    rootNode->addChild(emitterNode);
    auto animations = std::vector<std::shared_ptr<Animation>> {makeClip("from", 0.0f, glm::vec3(0.0f), 0.0f), makeClip("to", 1.0f, toColor, 0.25f)};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto node = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
    node->init();
    auto &emitter = static_cast<EmitterSceneNode &>(*node->getNodeByName("emitter"));
    const float frameTime = 1.0f / kReferenceFrameRate;

    // A clip with no transition sets both at once.
    node->playAnimation("from", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    node->update(frameTime);
    EXPECT_FLOAT_EQ(0.0f, emitter.animatedFloat(ControllerTypes::alphaStart));
    EXPECT_EQ(glm::vec3(0.0f), emitter.animatedVector(ControllerTypes::colorStart));

    // One frame into the next clip's transition, both have moved part of the
    // way, by the same share.
    node->playAnimation("to", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    node->update(frameTime);
    const float share = emitter.animatedFloat(ControllerTypes::alphaStart);
    EXPECT_GT(share, 0.0f);
    EXPECT_LT(share, 1.0f);
    const glm::vec3 color = emitter.animatedVector(ControllerTypes::colorStart);
    for (int i = 0; i < 3; ++i) {
        EXPECT_NEAR(share * toColor[i], color[i], 1e-5f) << "component " << i;
    }

    // Once the transition is over, both are the clip's.
    node->update(0.5f);
    EXPECT_FLOAT_EQ(1.0f, emitter.animatedFloat(ControllerTypes::alphaStart));
    EXPECT_EQ(toColor, emitter.animatedVector(ControllerTypes::colorStart));
}

// A clip replaced in the frame it started never posed, and the clip that
// replaced it blends in from the pose the model shows.
TEST(ModelSceneNode, should_blend_in_past_a_clip_replaced_before_it_posed) {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();
    SceneGraph scene("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // Each clip moves the root from the origin to its end over a second, and
    // blends in over half a second.
    const float transitionTime = 0.5f;
    auto makeClip = [transitionTime](const std::string &name, const glm::vec3 &end) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        root->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        root->vectorTracks()[ControllerTypes::position].add(1.0f, end);
        return std::make_shared<Animation>(name, 1.0f, transitionTime, "root_node", root, std::vector<Animation::Event>());
    };
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animations = std::vector<std::shared_ptr<Animation>> {
        makeClip("first", glm::vec3(1.0f)),
        makeClip("second", glm::vec3(2.0f)),
        makeClip("third", glm::vec3(3.0f))};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto node = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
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
    EXPECT_NEAR(1.0f + weight * (target - 1.0f), node->getNodeByName("root_node")->localTransform()[3].x, 1e-5);
}

namespace {

// A model with one child node, "arm", under its root.
struct BlendFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelSceneNode> node;

    explicit BlendFixture(std::vector<std::shared_ptr<Animation>> clips) {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        root->addChild(std::make_shared<ModelNode>(1, "arm", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get()));
        auto model = std::make_shared<Model>("some_model", 0, root, std::move(clips), "", 1.0f);
        node = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        node->init();
    }

    void play(const std::string &clip, int flags) {
        node->playAnimation(clip, nullptr, AnimationProperties::fromFlags(flags));
    }

    float x(const std::string &nodeName) const {
        return node->getNodeByName(nodeName)->localTransform()[3].x;
    }
};

// A clip of the model above that holds each node it keys at a point along x
// for its whole length, and blends in over its transition time. The tests
// pick transition times that are arbitrary, but many frames long so a blend
// shows.
std::shared_ptr<Animation> makeHoldClip(const std::string &name, float length, float transitionTime, const std::vector<std::pair<std::string, float>> &xByNode) {
    auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto arm = std::make_shared<ModelNode>(1, "arm", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
    root->addChild(arm);
    for (const auto &[nodeName, x] : xByNode) {
        auto &track = (nodeName == "arm" ? arm : root)->vectorTracks()[ControllerTypes::position];
        track.add(0.0f, glm::vec3(x, 0.0f, 0.0f));
        track.add(length, glm::vec3(x, 0.0f, 0.0f));
    }
    return std::make_shared<Animation>(name, length, transitionTime, "root_node", root, std::vector<Animation::Event>());
}

} // namespace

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
    EXPECT_NEAR(4.0f, fixture.node->getNodeByName("twin")->localTransform()[3].y, 1e-5);
}

// A node's pose is its size, then its turn, then its place, in a clip as in a
// blend into it from a node sized unevenly.
TEST(ModelSceneNode, should_pose_a_node_by_its_size_turn_and_place) {
    // Arbitrary poses, turned about different axes.
    const glm::vec3 fromPlace {1.0f, 2.0f, 3.0f};
    const glm::quat fromTurn {glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f)))};
    const glm::vec3 fromSize {1.5f, 0.5f, 2.0f};
    const glm::vec3 toPlace {-2.0f, 0.5f, 4.0f};
    const glm::quat toTurn {glm::angleAxis(1.1f, glm::normalize(glm::vec3(-1.0f, 0.5f, 2.0f)))};
    const float toSize = 0.75f;
    const float transitionTime = 0.5f;
    auto posed = makeHoldClip("posed", 1.0f, transitionTime, {});
    auto &arm = *posed->rootNode()->children().front();
    arm.vectorTracks()[ControllerTypes::position].add(0.0f, toPlace);
    arm.quaternionTracks()[ControllerTypes::orientation].add(0.0f, toTurn);
    arm.floatTracks()[ControllerTypes::scale].add(0.0f, toSize);
    BlendFixture fixture({makeHoldClip("still", 1.0f, 0.0f, {}), posed});
    auto &shownArm = *fixture.node->getNodeByName("arm");
    shownArm.setLocalTransform(glm::translate(fromPlace) * glm::mat4_cast(fromTurn) * glm::scale(fromSize));
    auto expectPose = [&shownArm](const glm::vec3 &place, const glm::quat &turn, const glm::vec3 &size) {
        const glm::mat4 expected = glm::translate(place) * glm::mat4_cast(turn) * glm::scale(size);
        for (int column = 0; column < 4; ++column) {
            for (int row = 0; row < 4; ++row) {
                EXPECT_NEAR(expected[column][row], shownArm.localTransform()[column][row], 1e-5f) << "column " << column << " row " << row;
            }
        }
    };

    fixture.play("still", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    fixture.play("posed", AnimationFlags::loopBlend);
    fixture.node->update(kReferenceFrameTime);
    const float weight = kReferenceFrameTime / transitionTime;
    expectPose(glm::mix(fromPlace, toPlace, weight), glm::slerp(fromTurn, toTurn, weight), glm::mix(fromSize, glm::vec3(toSize), weight));

    fixture.node->update(transitionTime);
    expectPose(toPlace, toTurn, glm::vec3(toSize));
}

// A node's index follows the depth-first order in which a skin names its
// bones, so a branch comes in full before the next one.
TEST(ModelSceneNode, should_index_nodes_depth_first) {
    BlendFixture fixture({});
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, true, nullptr);
    auto arm = std::make_shared<ModelNode>(1, "arm", glm::vec3(0.0f), identity, true, root.get());
    arm->addChild(std::make_shared<ModelNode>(3, "hand", glm::vec3(0.0f), identity, true, arm.get()));
    root->addChild(arm);
    root->addChild(std::make_shared<ModelNode>(2, "leg", glm::vec3(0.0f), identity, true, root.get()));
    auto model = std::make_shared<Model>("some_model", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);

    auto node = fixture.scene->newModel(model, ModelUsage::Creature);

    const std::vector<std::string> names {"root_node", "arm", "hand", "leg"};
    for (uint32_t i = 0; i < names.size(); ++i) {
        EXPECT_EQ(i, model->getNodeByName(names[i])->index()) << names[i];
        EXPECT_EQ(node->getNodeByName(names[i]), node->getNodeByIndex(i)) << names[i];
    }
    EXPECT_EQ(nullptr, node->getNodeByIndex(static_cast<uint32_t>(names.size())));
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
    float left = 1.0f;
    for (int frame = 1; frame <= framesRun; ++frame) {
        fixture.node->update(kReferenceFrameTime);
        left *= 1.0f - frame * kReferenceFrameTime / transitionTime;
    }

    EXPECT_NEAR(2.0f - left, fixture.x("arm"), 1e-5);
}

// A layer over a node nothing beneath it animates pulls the node in, and on
// while it fades out, on the course it takes at kReferenceFrameRate.
TEST(ModelSceneNode, should_pull_a_layer_in_and_out_alike_at_any_frame_rate) {
    const float transitionTime = 0.5f;
    // Arbitrary, but short of the transition time, and a whole number of
    // frames at each rate below.
    const float elapsed = 1.0f / 6.0f;

    // At kReferenceFrameRate each frame pulls the arm by the weight it
    // reaches, which climbs a frame's share of the transition each frame,
    // then falls back the same way.
    const int referenceFrames = static_cast<int>(std::lround(elapsed * kReferenceFrameRate));
    const float frameWeight = kReferenceFrameTime / transitionTime;
    float leftIn = 1.0f;
    for (int frame = 1; frame <= referenceFrames; ++frame) {
        leftIn *= 1.0f - frame * frameWeight;
    }
    float leftOut = leftIn;
    for (int frame = referenceFrames - 1; frame >= 0; --frame) {
        leftOut *= 1.0f - frame * frameWeight;
    }

    for (float frameRate : {30.0f, 60.0f, 144.0f, 240.0f}) {
        BlendFixture fixture({makeHoldClip("standing", 1.0f, 0.0f, {{"root_node", 0.0f}}),
                              makeHoldClip("wave", 1.0f, transitionTime, {{"arm", 1.0f}})});
        fixture.play("standing", AnimationFlags::loopBlend);
        fixture.node->update(1.0f / frameRate);
        const int frames = static_cast<int>(std::lround(elapsed * frameRate));

        fixture.play("wave", AnimationFlags::layer | AnimationFlags::loop);
        for (int frame = 0; frame < frames; ++frame) {
            fixture.node->update(1.0f / frameRate);
        }
        EXPECT_NEAR(1.0f - leftIn, fixture.x("arm"), 1e-5) << frameRate << " fps, fading in";

        fixture.node->fadeOutLayer("wave");
        for (int frame = 0; frame < frames; ++frame) {
            fixture.node->update(1.0f / frameRate);
        }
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

    // At kReferenceFrameRate each frame pulls the arm by the weight the clip
    // reaches; the layer's weight climbs a frame's share each frame.
    const int referenceFrames = static_cast<int>(std::lround(elapsed * kReferenceFrameRate));
    const float frameWeight = kReferenceFrameTime / transitionTime;
    float left = 1.0f;
    for (int frame = 1; frame <= referenceFrames; ++frame) {
        left *= 1.0f - frame * frameWeight;
    }
    const float beneath = 1.0f - left;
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
        for (int frame = 0; frame < frames; ++frame) {
            fixture.node->update(1.0f / frameRate);
        }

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

namespace {

// A square across the plane x = 0 of its model, |y| and |z| up to 0.5,
// facing -x, kept on the CPU only, for the pointer to meet.
std::shared_ptr<ModelNode> newPickSquare(uint16_t number, ModelNode &parent) {
    auto mesh = std::make_shared<ModelNode::TriangleMesh>();
    Mesh::VertexLayout layout;
    layout.stride = 3 * sizeof(float);
    layout.offPosition = 0;
    std::vector<Mesh::Vertex> vertices(4);
    vertices[0].position = glm::vec3(0.0f, -0.5f, -0.5f);
    vertices[1].position = glm::vec3(0.0f, 0.5f, -0.5f);
    vertices[2].position = glm::vec3(0.0f, 0.5f, 0.5f);
    vertices[3].position = glm::vec3(0.0f, -0.5f, 0.5f);
    std::vector<Mesh::Face> faces {Mesh::Face({0, 1, 2}), Mesh::Face({0, 2, 3})};
    for (auto &face : faces) {
        face.normal = glm::vec3(-1.0f, 0.0f, 0.0f);
    }
    mesh->mesh = std::make_shared<Mesh>(std::move(vertices), layout, std::move(faces));
    auto node = std::make_shared<ModelNode>(number, "square", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, &parent);
    node->setMesh(mesh);
    parent.addChild(node);
    return node;
}

} // namespace

TEST(ModelSceneNode, pick_model_at) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto dummyNode = std::make_shared<ModelNode>(1, "dummy", glm::vec3(0.0f, 1.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(dummyNode);
    newPickSquare(2, *rootNode);

    std::vector<std::shared_ptr<Animation>> animations;
    auto dummyModel = std::make_shared<Model>("dummy1", 0, rootNode, animations, "", 1.0f);

    auto dummy1 = std::make_shared<ModelSceneNode>(
        dummyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    auto dummy2 = std::make_shared<ModelSceneNode>(
        dummyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    dummy1->init();
    dummy2->init();
    scene->addRoot(dummy1);
    scene->addRoot(dummy2);

    dummy1->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
    dummy2->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f)));

    dummy1->setPickable(true);
    dummy2->setPickable(true);

    MockUser user1;
    MockUser user2;

    dummy1->setUser(user1);
    dummy2->setUser(user2);

    std::shared_ptr<CameraSceneNode> camera = scene->newCamera();

    glm::mat4 view(
        glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f),
                    glm::vec3(1.0f, 0.0f, 0.0f),
                    glm::vec3(0.0f, 1.0f, 0.0f)));
    camera->setLocalTransform(view);
    camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, -3.0f);
    scene->setActiveCamera(camera.get());

    ModelSceneNode *picked2 =
        scene->pickModelAt(graphicsOpt.width / 2, graphicsOpt.height / 2, dummy1->user());
    EXPECT_EQ(dummy2.get(), picked2);

    ModelSceneNode *picked1 =
        scene->pickModelAt(graphicsOpt.width / 2, graphicsOpt.height / 2, nullptr);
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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    scene->setLineOfSightSurfaces({7});

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    newPickSquare(1, *rootNode);
    std::vector<std::shared_ptr<Animation>> animations;
    auto model = std::make_shared<Model>("target", 0, rootNode, animations, "", 1.0f);
    auto target = std::make_shared<ModelSceneNode>(
        model, ModelUsage::Placeable, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
    target->init();
    scene->addRoot(target);
    target->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f)));
    target->setPickable(true);
    MockUser targetUser;
    target->setUser(targetUser);

    const bool roomWall = kind != Wall::ObjectWalkmesh;
    auto walkmesh = loadWallWalkmesh(roomWall);
    EXPECT_EQ(roomWall, walkmesh->isAreaWalkmesh());
    // Built without init(), which would upload a GPU mesh the test does not need.
    auto wall = std::make_shared<WalkmeshSceneNode>(
        walkmesh, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
    MockUser wallUser;
    wall->setUser(wallUser);
    scene->addRoot(wall);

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
        room = std::make_shared<ModelSceneNode>(
            roomModel, ModelUsage::Room, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        room->init();
        scene->addRoot(room);
    }

    std::shared_ptr<CameraSceneNode> camera = scene->newCamera();
    camera->setLocalTransform(glm::lookAt(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, -3.0f);
    scene->setActiveCamera(camera.get());

    Collision collision;
    EXPECT_TRUE(scene->testLineOfSight(glm::vec3(0.0f), glm::vec3(2.0f, 0.0f, 0.0f), collision))
        << "the wall must block line of sight for the test to mean anything";

    return scene->pickModelAt(graphicsOpt.width / 2, graphicsOpt.height / 2, nullptr) == target.get();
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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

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
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto bodyModel = std::make_shared<Model>("some_body", 0, bodyRootNode, bodyAnimations, "", 1.0f);

    // head model, without any animation of its own
    auto headRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto eyelidNode = std::make_shared<ModelNode>(1, "eyelid_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, headRootNode.get());
    headRootNode->addChild(eyelidNode);

    auto headModel = std::make_shared<Model>("some_head", 0, headRootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);

    auto bodySceneNode = std::make_shared<ModelSceneNode>(
        bodyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    auto headSceneNode = std::make_shared<ModelSceneNode>(
        headModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    bodySceneNode->init();
    headSceneNode->init();
    bodySceneNode->attach("headhook", *headSceneNode);
    bodySceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    bodySceneNode->update(1.0f);

    // then: the head plays the body animation object, not a lookup by name
    auto &headChannels = headSceneNode->animationChannels();
    ASSERT_EQ(1ll, headChannels.size());
    EXPECT_EQ(bodyModel->getAnimation("some_animation").get(), headChannels[0].anim);

    // then: the body controller reaches the node that only the head owns
    auto eyelidSceneNode = headSceneNode->getNodeByName("eyelid_node");
    ASSERT_TRUE(static_cast<bool>(eyelidSceneNode));
    auto &eyelidPosition = eyelidSceneNode->localTransform()[3];
    EXPECT_NEAR(1.0f, eyelidPosition.x, 1e-5);
    EXPECT_NEAR(2.0f, eyelidPosition.y, 1e-5);
    EXPECT_NEAR(3.0f, eyelidPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_keep_equipment_attachment_animation_local) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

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
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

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
        std::make_shared<Animation>("off", 1.0f, 0.5f, "root_node", offAnimRootNode, std::vector<Animation::Event>())};

    auto weaponModel = std::make_shared<Model>("some_weapon", 0, weaponRootNode, weaponAnimations, "", 1.0f);

    auto bodySceneNode = std::make_shared<ModelSceneNode>(
        bodyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    auto weaponSceneNode = std::make_shared<ModelSceneNode>(
        weaponModel,
        ModelUsage::Equipment,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    bodySceneNode->init();
    weaponSceneNode->init();
    bodySceneNode->attach("rhand", *weaponSceneNode);
    weaponSceneNode->playAnimation("off", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    bodySceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    bodySceneNode->update(1.0f);

    // then: the weapon has no animation of that name and keeps its local state
    EXPECT_EQ("off", weaponSceneNode->activeAnimationName());
    auto &weaponChannels = weaponSceneNode->animationChannels();
    ASSERT_EQ(1ll, weaponChannels.size());
    EXPECT_EQ(weaponModel->getAnimation("off").get(), weaponChannels[0].anim);

    // then: the body controller does not reach the weapon blade
    auto bladeSceneNode = weaponSceneNode->getNodeByName("blade_node");
    ASSERT_TRUE(static_cast<bool>(bladeSceneNode));
    auto &bladePosition = bladeSceneNode->localTransform()[3];
    EXPECT_NEAR(-1.0f, bladePosition.x, 1e-5);
    EXPECT_NEAR(-2.0f, bladePosition.y, 1e-5);
    EXPECT_NEAR(-3.0f, bladePosition.z, 1e-5);
}

TEST(ModelSceneNode, should_keep_lip_animation_alive_for_channel_lifetime) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("talk", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), identity, false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("talk", 1.0f, 0.25f, "root_node", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto modelSceneNode = scene->newModel(model, ModelUsage::Creature);
    auto lipAnim = std::make_shared<LipAnimation>(
        "talk", 1.0f, std::vector<LipAnimation::Keyframe> {{0.5f, 0}, {1.0f, 1}});

    // when
    modelSceneNode->playAnimation("talk", lipAnim, AnimationProperties::fromFlags(AnimationFlags::layer));
    modelSceneNode->update(0.1f);

    // then: shape 0 is the talk animation's pose a sixteenth of the way in
    auto root = modelSceneNode->getNodeByName("root_node");
    ASSERT_TRUE(root);
    EXPECT_NEAR(1.0f / 16.0f, root->localTransform()[3].x, 1e-4);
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
    BlendFixture fixture({std::make_shared<Animation>("talk", 1.0f, 0.25f, "root_node", root, std::vector<Animation::Event>())});
    // Each line holds one shape. The shapes are arbitrary, but differ.
    auto speak = [&fixture](uint8_t shape) {
        auto line = std::make_shared<LipAnimation>("line", 1.0f, std::vector<LipAnimation::Keyframe> {{0.0f, shape}});
        fixture.node->playAnimation("talk", line, AnimationProperties::fromFlags(AnimationFlags::layer));
        fixture.node->update(0.1f);
    };
    auto expectShape = [&fixture](uint8_t shape) {
        const float share = (shape + 1) / 16.0f;
        const float angle = share * glm::half_pi<float>();
        const glm::mat4 &shown = fixture.node->getNodeByName("arm")->localTransform();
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

TEST(ModelSceneNode, a_look_at_ends_when_a_new_model_has_no_such_bone) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // A body with a head bone, swapped mid-look for a suit without one, as a
    // disguise does. The look is only applied while an animation plays.
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto bodyRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, true, nullptr);
    bodyRoot->addChild(std::make_shared<ModelNode>(1, "hturn_g", glm::vec3(0.0f), identity, true, bodyRoot.get()));
    auto body = std::make_shared<Model>("body", 0, bodyRoot, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    body->init();
    auto suitRoot = std::make_shared<ModelNode>(0, "suit", glm::vec3(0.0f), identity, true, nullptr);
    std::vector<std::shared_ptr<Animation>> suitAnimations;
    suitAnimations.push_back(std::make_shared<Animation>("default", 1.0f, 0.0f, "", nullptr, std::vector<Animation::Event>()));
    auto suit = std::make_shared<Model>("suit", 0, suitRoot, suitAnimations, "", 1.0f);
    suit->init();

    auto modelSceneNode = scene->newModel(body, ModelUsage::Creature);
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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // The body's clip moves its root only.
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto bodyRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, true, nullptr);
    bodyRoot->addChild(std::make_shared<ModelNode>(1, "hturn_g", glm::vec3(0.0f), identity, true, bodyRoot.get()));
    auto animRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, false, nullptr);
    animRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    std::vector<std::shared_ptr<Animation>> animations;
    animations.push_back(std::make_shared<Animation>("default", 1.0f, 0.0f, "body", animRoot, std::vector<Animation::Event>()));
    auto body = std::make_shared<Model>("body", 0, bodyRoot, animations, "", 1.0f);
    body->init();
    auto modelSceneNode = scene->newModel(body, ModelUsage::Creature);
    modelSceneNode->update(1.0f / 60.0f);
    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, false));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 0.0f, 0.0f));
    for (int frame = 0; frame < 60; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }
    auto head = modelSceneNode->getNodeByName("hturn_g");
    ASSERT_TRUE(head);
    ASSERT_LT(head->localTransform()[1].y, 0.9f);

    // when
    modelSceneNode->endLookAt();
    for (int frame = 0; frame < 10; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }

    // then
    EXPECT_FALSE(modelSceneNode->isLookingAt());
    EXPECT_NEAR(1.0f, head->localTransform()[1].y, 1e-5);
}

// A look let go through rest, as TSL does, turns the head back to rest over a
// quarter second, then eases it into its clip's pose over an eighth.
TEST(ModelSceneNode, a_look_let_go_through_rest_turns_back_to_rest_then_to_the_clip) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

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
    animations.push_back(std::make_shared<Animation>("turned", 1.0f, 0.0f, "body", animRoot, std::vector<Animation::Event>()));
    auto body = std::make_shared<Model>("body", 0, bodyRoot, animations, "", 1.0f);
    body->init();
    auto modelSceneNode = scene->newModel(body, ModelUsage::Creature);
    modelSceneNode->playAnimation("turned", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.0f / 60.0f);
    auto head = modelSceneNode->getNodeByName("hturn_g");
    ASSERT_TRUE(head);

    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, true));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 10.0f, 0.0f));
    for (int frame = 0; frame < 60; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }
    // A turn shows as where it points the head's forward axis.
    auto facing = [](const glm::quat &turn) { return glm::vec3(glm::mat4_cast(turn)[1]); };
    // Where the look left the head: well away from both rest and the clip's pose.
    const glm::quat looked = glm::quat_cast(glm::mat3(head->localTransform()));
    const float apart = std::cos(glm::radians(30.0f));
    ASSERT_LT(glm::dot(facing(looked), facing(identity)), apart);
    ASSERT_LT(glm::dot(facing(looked), facing(clipTurn)), apart);

    auto expectFacing = [&head, &facing](const glm::quat &expected) {
        const glm::vec3 shown {head->localTransform()[1]};
        const glm::vec3 wanted {facing(expected)};
        EXPECT_NEAR(wanted.x, shown.x, 1e-4);
        EXPECT_NEAR(wanted.y, shown.y, 1e-4);
        EXPECT_NEAR(wanted.z, shown.z, 1e-4);
    };
    // Steps of a sixteenth of a second add up to the quarter and eighth exactly.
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
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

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
        animations.push_back(std::make_shared<Animation>(name, 1.0f, 0.0f, "body", animRoot, std::vector<Animation::Event>()));
    }
    auto body = std::make_shared<Model>("body", 0, bodyRoot, animations, "", 1.0f);
    body->init();
    auto modelSceneNode = scene->newModel(body, ModelUsage::Creature);
    modelSceneNode->playAnimation("grow", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.0f / 60.0f);
    auto head = modelSceneNode->getNodeByName("hturn_g");
    ASSERT_TRUE(head);

    // when
    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f, false));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 0.0f, 1.5f));
    for (int frame = 0; frame < 30; ++frame) {
        modelSceneNode->update(1.0f / 60.0f);
    }

    // then
    EXPECT_LT(glm::normalize(glm::vec3(head->localTransform()[1])).y, 0.9f);
    EXPECT_NEAR(2.0f, glm::length(glm::vec3(head->localTransform()[1])), 1e-4);
    EXPECT_NEAR(1.5f, head->localTransform()[3].z, 1e-5);

    // when
    modelSceneNode->playAnimation("hide", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.0f / 60.0f);

    // then
    const glm::mat4 &transform = head->localTransform();
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[0])), 1e-5);
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[1])), 1e-5);
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[2])), 1e-5);
    EXPECT_NEAR(1.5f, transform[3].z, 1e-5);
}

TEST(ModelSceneNode, children_keep_the_order_the_model_lists_them_in) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // Enough children that an order by hash would show.
    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    std::vector<std::string> names;
    for (uint16_t number = 1; number <= 32; ++number) {
        names.push_back("child_" + std::to_string(number));
        rootNode->addChild(std::make_shared<ModelNode>(number, names.back(), glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get()));
    }
    auto model = std::make_shared<Model>("some_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();

    // then
    std::vector<std::string> order;
    for (auto *child : modelSceneNode->getNodeByName("root_node")->children()) {
        order.push_back(static_cast<ModelNodeSceneNode *>(child)->modelNode().name());
    }
    EXPECT_EQ(order, names);
}
