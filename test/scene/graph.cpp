/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/particle.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/threadutil.h"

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
using testing::ByMove;
using testing::Invoke;
using testing::NiceMock;
using testing::Return;
using testing::ReturnRef;

namespace {

struct GraphFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<Walkmesh> walkmesh {std::make_shared<Walkmesh>()};

    GraphFixture() {
        // The graph's update checks it runs on the main thread.
        markMainThread();
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());
    }

    // A model of a root with a mesh, a light and an emitter under it.
    std::shared_ptr<ModelSceneNode> newModel(const std::string &name) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto mesh = std::make_shared<ModelNode>(1, "mesh_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        mesh->setMesh(std::make_shared<ModelNode::TriangleMesh>());
        root->addChild(mesh);
        auto light = std::make_shared<ModelNode>(2, "light_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        light->setLight(std::make_shared<ModelNode::Light>());
        root->addChild(light);
        auto emitter = std::make_shared<ModelNode>(3, "emitter_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        emitter->setEmitter(std::make_shared<ModelNode::Emitter>());
        root->addChild(emitter);
        models.push_back(root);
        return scene->newModel(std::make_shared<Model>(name, 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Placeable);
    }
    std::vector<std::shared_ptr<ModelNode>> models;

    // The revision after an update, which is when the graph looks again.
    uint32_t revisionAfterUpdate() {
        scene->update(0.0f);
        return scene->walkmeshRevision();
    }
};

} // namespace

TEST(SceneGraph, walkmesh_revision_moves_on_when_a_walkmesh_comes_goes_switches_or_moves) {
    GraphFixture fixture;
    // Made directly, as newWalkmesh would also upload a mesh to draw.
    auto node = std::make_shared<WalkmeshSceneNode>(fixture.walkmesh, *fixture.scene,
                                                    fixture.graphicsModule.services(),
                                                    fixture.audioModule.services(),
                                                    fixture.resourceModule.services());
    fixture.scene->addRoot(node);
    uint32_t revision = fixture.revisionAfterUpdate();
    EXPECT_EQ(fixture.revisionAfterUpdate(), revision);

    node->setEnabled(false);
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    node->setLocalTransform(glm::translate(glm::vec3(1.0f, 0.0f, 0.0f)));
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    fixture.scene->removeRoot(*node);
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    fixture.scene->setLineOfSightSurfaces({1});
    EXPECT_NE(fixture.scene->walkmeshRevision(), revision);
}

TEST(SceneGraphs, a_renewed_graph_renders_with_the_pipeline_of_the_graph_it_replaces) {
    GraphFixture fixture;
    SceneGraphs graphs(fixture.pipelineFactory, fixture.graphicsOpt,
                       fixture.graphicsModule.services(),
                       fixture.audioModule.services(),
                       fixture.resourceModule.services());
    Texture target("target", TextureType::TwoDim, Texture::Properties {});
    auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
    ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
    std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
    // One pipeline is made, for the first graph's first render.
    EXPECT_CALL(fixture.pipelineFactory, create(_, glm::ivec2(64, 48)))
        .WillOnce(Return(ByMove(std::move(made))));

    graphs.renew("view");
    graphs.get("view").render(glm::ivec2(64, 48));
    graphs.renew("view");
    EXPECT_EQ(&target, &graphs.get("view").render(glm::ivec2(64, 48)));
}

TEST(SceneGraph, a_cleared_graph_lets_go_of_the_models_nothing_holds_and_keeps_those_something_does) {
    GraphFixture fixture;
    auto kept = fixture.newModel("kept");
    std::weak_ptr<ModelSceneNode> released = fixture.newModel("released");
    fixture.scene->addRoot(kept);
    fixture.scene->addRoot(released.lock());
    std::weak_ptr<ModelSceneNode> rootHeld = fixture.newModel("root");
    fixture.scene->addRoot(rootHeld.lock());

    fixture.scene->releaseUnheldNodes();
    EXPECT_FALSE(released.expired());
    EXPECT_FALSE(rootHeld.expired());

    fixture.scene->clear();
    fixture.scene->releaseUnheldNodes();
    EXPECT_TRUE(released.expired());
    EXPECT_TRUE(rootHeld.expired());
    EXPECT_EQ(static_cast<int>(SceneNodeType::Mesh), static_cast<int>(kept->getNodeByName("mesh_node")->type()));
}

TEST(SceneGraph, nodes_joined_to_one_something_holds_stay) {
    GraphFixture fixture;
    // A model attached to one that is held, and one that a held node is
    // attached to, each stay; so do the parts of both.
    auto body = fixture.newModel("body");
    std::weak_ptr<ModelSceneNode> head = fixture.newModel("head");
    body->attach("root_node", *head.lock());
    std::weak_ptr<ModelSceneNode> mount = fixture.newModel("mount");
    auto gun = fixture.newModel("gun");
    mount.lock()->attach("root_node", *gun);
    // A particle hangs on its emitter by pointer only.
    auto &emitter = static_cast<EmitterSceneNode &>(*body->getNodeByName("emitter_node"));
    std::weak_ptr<ParticleSceneNode> particle = fixture.scene->newParticle(emitter);
    // The graph's camera stays while it is the camera.
    std::weak_ptr<CameraSceneNode> camera = fixture.scene->newCamera();
    fixture.scene->setActiveCamera(camera.lock().get());
    std::weak_ptr<CameraSceneNode> unused = fixture.scene->newCamera();

    fixture.scene->clear();
    fixture.scene->releaseUnheldNodes();
    EXPECT_FALSE(head.expired());
    EXPECT_EQ(head.lock().get(), body->getAttachment("root_node"));
    EXPECT_FALSE(mount.expired());
    EXPECT_FALSE(particle.expired());
    EXPECT_FALSE(camera.expired());
    EXPECT_TRUE(unused.expired());

    // Once nothing holds them, they go together.
    body.reset();
    gun.reset();
    fixture.scene->setActiveCamera(nullptr);
    fixture.scene->releaseUnheldNodes();
    EXPECT_TRUE(head.expired());
    EXPECT_TRUE(mount.expired());
    EXPECT_TRUE(particle.expired());
    EXPECT_TRUE(camera.expired());
}

TEST(SceneGraph, a_node_under_one_of_another_graph_stays) {
    GraphFixture fixture;
    SceneGraph view("view", fixture.pipelineFactory, fixture.graphicsOpt,
                    fixture.graphicsModule.services(),
                    fixture.audioModule.services(),
                    fixture.resourceModule.services());
    auto light = view.newCamera();
    std::weak_ptr<ModelSceneNode> shown = fixture.newModel("shown");
    light->addChild(*shown.lock());

    fixture.scene->releaseUnheldNodes();
    EXPECT_FALSE(shown.expired());

    light->removeChild(*shown.lock());
    fixture.scene->releaseUnheldNodes();
    EXPECT_TRUE(shown.expired());
}

// Seen from either end of a row, the same lamps rank in opposite orders, so
// whichever way their addresses run, one view goes against them.
TEST(SceneGraph, new_lights_reach_the_shader_in_the_order_they_rank) {
    const std::vector<std::pair<float, std::vector<float>>> views {
        {0.0f, {10.0f, 20.0f, 30.0f, 40.0f}},
        {50.0f, {40.0f, 30.0f, 20.0f, 10.0f}},
    };
    for (const auto &[cameraX, nearestFirst] : views) {
        GraphFixture fixture;
        // Arbitrary, but distinct and within reach of a light with no radius.
        for (float x : {10.0f, 20.0f, 30.0f, 40.0f}) {
            auto lamp = fixture.newModel("lamp");
            lamp->setLocalTransform(glm::translate(glm::vec3(x, 0.0f, 0.0f)));
            fixture.scene->addRoot(lamp);
        }
        auto camera = fixture.scene->newCamera();
        camera->setPerspectiveProjection(1.0f, 1.0f, 0.1f, 100.0f);
        camera->setLocalTransform(glm::translate(glm::vec3(cameraX, 0.0f, 0.0f)));
        fixture.scene->setActiveCamera(camera.get());
        fixture.scene->update(0.0f);

        GlobalUniforms globals;
        ON_CALL(fixture.graphicsModule.uniforms(), setGlobals(_)).WillByDefault(Invoke([&globals](const auto &edit) {
            edit(globals);
        }));
        Texture target("target", TextureType::TwoDim, Texture::Properties {});
        auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
        ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
        std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
        EXPECT_CALL(fixture.pipelineFactory, create(_, _)).WillOnce(Return(ByMove(std::move(made))));
        fixture.scene->render(glm::ivec2(64, 48));

        ASSERT_EQ(4, globals.numLights) << "seen from x = " << cameraX;
        for (int i = 0; i < 4; ++i) {
            EXPECT_FLOAT_EQ(nearestFirst[i], globals.lights[i].position.x) << "seen from x = " << cameraX;
        }
    }
}

// A swoop race's camera sees to 40000 units. Its shadows are cast over the
// distances of ordinary play all the same, so a cascade's texels are as fine.
TEST(SceneGraph, shadow_cascades_span_the_distances_of_ordinary_play_however_far_a_camera_sees) {
    GraphFixture fixture;
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto sun = std::make_shared<ModelNode::Light>();
    sun->shadow = true;
    auto sunNode = std::make_shared<ModelNode>(1, "sun", glm::vec3(0.0f, 0.0f, 500.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    sunNode->setLight(sun);
    sunNode->floatTracks()[ControllerTypes::radius].add(0.0f, 1000.0f);
    sunNode->vectorTracks()[ControllerTypes::color].add(0.0f, glm::vec3(1.0f));
    rootNode->addChild(sunNode);
    auto modelData = std::make_shared<Model>("track", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    modelData->init();
    auto room = fixture.scene->newModel(modelData, ModelUsage::Room);
    room->init();
    fixture.scene->addRoot(room);
    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(glm::radians(65.0f), 16.0f / 9.0f, 0.1f, 40000.0f);
    fixture.scene->setActiveCamera(camera.get());
    fixture.scene->update(0.0f);

    GlobalUniforms globals;
    ON_CALL(fixture.graphicsModule.uniforms(), setGlobals(_)).WillByDefault(Invoke([&globals](const auto &edit) {
        edit(globals);
    }));
    Texture target("target", TextureType::TwoDim, Texture::Properties {});
    auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
    ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
    std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
    EXPECT_CALL(fixture.pipelineFactory, create(_, _)).WillOnce(Return(ByMove(std::move(made))));
    fixture.scene->render(glm::ivec2(64, 48));

    // As for a camera that sees to the usual 2500.
    EXPECT_FLOAT_EQ(12.5f, globals.shadowCascadeFarPlanes[0]);
    EXPECT_FLOAT_EQ(37.5f, globals.shadowCascadeFarPlanes[1]);
    EXPECT_FLOAT_EQ(112.5f, globals.shadowCascadeFarPlanes[2]);
    EXPECT_FLOAT_EQ(337.5f, globals.shadowCascadeFarPlanes[3]);
}

TEST(SceneGraph, a_nodes_inverse_transform_stays_current_as_it_or_an_ancestor_moves_or_it_is_detached) {
    GraphFixture fixture;
    auto body = fixture.newModel("body");
    auto head = fixture.newModel("head");
    body->attach("root_node", *head);
    auto &bodyMesh = *body->getNodeByName("mesh_node");
    auto &headMesh = *head->getNodeByName("mesh_node");
    auto isInverse = [](const SceneNode &node) {
        return node.absoluteTransformInverse() == glm::inverse(node.absoluteTransform());
    };
    // Each move comes after a read, so the read after it tests the cache.
    EXPECT_TRUE(isInverse(bodyMesh));
    EXPECT_TRUE(isInverse(headMesh));

    body->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)));
    EXPECT_TRUE(isInverse(bodyMesh));
    EXPECT_TRUE(isInverse(headMesh));

    body->setWorldOffset(glm::vec3(0.0f, 0.0f, 0.5f));
    EXPECT_TRUE(isInverse(bodyMesh));
    EXPECT_TRUE(isInverse(headMesh));

    head->setLocalTransform(glm::rotate(glm::mat4(1.0f), 1.0f, glm::vec3(0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(isInverse(headMesh));

    bodyMesh.setLocalTransform(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)));
    EXPECT_TRUE(isInverse(bodyMesh));

    body->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(-4.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(isInverse(headMesh));

    body->detach(*head);
    EXPECT_TRUE(isInverse(headMesh));
}

TEST(SceneGraph, a_moved_camera_looks_from_where_it_is) {
    GraphFixture fixture;
    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(1.0f, 1.0f, 0.1f, 100.0f);
    camera->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(4.0f, 5.0f, 6.0f)));
    EXPECT_EQ(glm::inverse(camera->absoluteTransform()), camera->camera()->view());
    camera->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(-1.0f, 0.0f, 2.0f)));
    EXPECT_EQ(glm::inverse(camera->absoluteTransform()), camera->camera()->view());
}
