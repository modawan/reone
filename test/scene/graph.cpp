/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"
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

namespace {

// The properties of a light that stands in a scene for the shadow choice.
struct TestLight {
    glm::vec3 position;
    float radius;
    glm::vec3 color {1.0f};
    int priority {0};
    int dynamicType {1};
    bool affectDynamic {false};
    bool shadow {true};

    TestLight(glm::vec3 position, float radius) :
        position(position), radius(radius) {
    }

    TestLight &black() {
        color = glm::vec3(0.0f);
        return *this;
    }

    TestLight &withPriority(int value) {
        priority = value;
        return *this;
    }

    TestLight &withType(int value) {
        dynamicType = value;
        return *this;
    }

    TestLight &affectingDynamic() {
        affectDynamic = true;
        return *this;
    }

    TestLight &unflagged() {
        shadow = false;
        return *this;
    }
};

struct ShadowFixture : GraphFixture {
    std::shared_ptr<CameraSceneNode> camera;
    std::vector<std::shared_ptr<ModelSceneNode>> models;

    ShadowFixture() {
        graphicsOpt.shadows = true;
        camera = scene->newCamera();
        scene->setActiveCamera(camera.get());
        moveCamera(glm::vec3(0.0f));
    }

    void moveCamera(const glm::vec3 &position) {
        camera->setLocalTransform(glm::translate(position));
    }

    ModelSceneNode &addLight(const TestLight &spec) {
        auto light = std::make_shared<ModelNode::Light>();
        light->priority = spec.priority;
        light->dynamicType = spec.dynamicType;
        light->affectDynamic = spec.affectDynamic;
        light->shadow = spec.shadow;
        auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto lightNode = std::make_shared<ModelNode>(1, "light_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
        lightNode->setLight(light);
        rootNode->addChild(lightNode);
        auto model = std::make_shared<Model>("light_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        auto modelNode = std::make_shared<ModelSceneNode>(model, ModelUsage::Room, *scene,
                                                          graphicsModule.services(),
                                                          audioModule.services(),
                                                          resourceModule.services());
        modelNode->init();
        auto lightSceneNode = static_cast<LightSceneNode *>(modelNode->getNodeByName("light_node"));
        lightSceneNode->setRadius(spec.radius);
        lightSceneNode->setColor(spec.color);
        modelNode->setLocalTransform(glm::translate(spec.position));
        scene->addRoot(modelNode);
        models.push_back(modelNode);
        return *modelNode;
    }

    // The position of the light that casts the shadow, if there is one.
    std::optional<glm::vec3> shadowAt() {
        scene->update(0.0f);
        if (!scene->hasShadowLight()) {
            return std::nullopt;
        }
        return scene->shadowLightPosition();
    }
};

} // namespace

TEST(SceneGraph, shadow_light_is_chosen_around_the_leader_not_the_camera) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    fixture.addLight(TestLight(glm::vec3(20.0f, 0.0f, 0.0f), 30.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));

    fixture.moveCamera(glm::vec3(19.0f, 0.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    fixture.moveCamera(glm::vec3(119.0f, 0.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    fixture.moveCamera(glm::vec3(0.0f, -100.0f, 40.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_is_never_black) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(0.5f, 0.0f, 0.0f), 3.0f).black());
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    EXPECT_FALSE(fixture.shadowAt().has_value());

    fixture.addLight(TestLight(glm::vec3(4.0f, 0.0f, 0.0f), 6.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(4.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_reaches_as_far_as_its_radius_in_plan_and_ignores_height) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(3.0f, 4.0f, 50.0f), 5.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(3.0f, 4.0f, 50.0f));

    ShadowFixture other;
    other.addLight(TestLight(glm::vec3(3.0f, 4.5f, 0.0f), 5.0f));
    other.scene->setShadowPoint(glm::vec3(0.0f));
    EXPECT_FALSE(other.shadowAt().has_value());
}

TEST(SceneGraph, shadow_light_must_be_flagged_sized_and_reach_creatures) {
    ShadowFixture fixture;
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 0.0f));
    fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f).unflagged());
    fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f).withType(0));
    EXPECT_FALSE(fixture.shadowAt().has_value());

    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 5.0f).withType(0).affectingDynamic());
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_is_ranked_by_priority_then_type_then_ratio) {
    {
        // Priority comes before how deep the point lies inside.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(9.0f, 0.0f, 0.0f), 10.0f).withPriority(1));
        fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 10.0f).withPriority(3));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(9.0f, 0.0f, 0.0f));
    }
    for (int type : {1, 2}) {
        // Types 1 and 2 come before type 0 at equal priority.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 10.0f).withType(0).affectingDynamic());
        fixture.addLight(TestLight(glm::vec3(9.0f, 0.0f, 0.0f), 10.0f).withType(type));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(9.0f, 0.0f, 0.0f));
    }
    {
        // At equal priority and type the lower ratio wins.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(5.0f, 0.0f, 0.0f), 10.0f));
        fixture.addLight(TestLight(glm::vec3(0.0f, 2.0f, 0.0f), 10.0f));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(0.0f, 2.0f, 0.0f));
    }
    {
        // A better ranked light without the shadow flag is skipped.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 10.0f).withPriority(1).unflagged());
        fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 10.0f).withPriority(3));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    }
}

TEST(SceneGraph, shadow_light_is_chosen_around_the_camera_while_there_is_no_leader) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    fixture.addLight(TestLight(glm::vec3(20.0f, 0.0f, 0.0f), 30.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    fixture.moveCamera(glm::vec3(19.0f, 0.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));

    fixture.scene->clearShadowPoint();
    // The light the camera was in is chosen once the old one has faded out.
    for (int i = 0; i < 10; ++i) {
        fixture.scene->update(0.1f);
    }
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(20.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_changes_when_the_leader_moves_to_another_light) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    fixture.addLight(TestLight(glm::vec3(52.0f, 0.0f, 0.0f), 6.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    for (int i = 0; i < 10; ++i) {
        fixture.scene->update(0.1f);
    }
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));

    fixture.scene->setShadowPoint(glm::vec3(50.0f, 0.0f, 0.0f));
    for (int i = 0; i < 10; ++i) {
        fixture.scene->update(0.1f);
    }
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(52.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_of_a_model_the_camera_culls_still_counts) {
    ShadowFixture fixture;
    auto &model = fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    model.setDrawDistance(10.0f);
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    fixture.moveCamera(glm::vec3(0.0f, 1.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));

    fixture.moveCamera(glm::vec3(0.0f, 500.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    EXPECT_TRUE(model.isCulled());
}
