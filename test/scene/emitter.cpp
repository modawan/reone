#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/particle.h"
#include "reone/system/randomutil.h"

#include "../fixtures/audio.h"
#include "../fixtures/graphics.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::audio;
using namespace reone::scene;
using namespace reone::resource;

using testing::_;
using testing::Return;

TEST(EmitterSceneNode, looping_model_animation_rearms_single_emitter_after_particle_expires) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto emitter = std::make_shared<ModelNode::Emitter>();
    emitter->updateMode = ModelNode::Emitter::UpdateMode::Single;
    emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;
    auto emitterNode = std::make_shared<ModelNode>(1, "single", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitter);
    emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 0.05f);
    rootNode->addChild(emitterNode);

    std::vector<std::shared_ptr<Animation>> animations;
    animations.push_back(std::make_shared<Animation>("default", 0.0f, 0.0f, "", nullptr, std::vector<Animation::Event>()));
    auto model = std::make_shared<Model>("single_loop", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto sceneModel = scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    scene->addRoot(sceneModel);

    auto single = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("single"));
    ASSERT_TRUE(single);

    scene->update(0.0f);
    ASSERT_EQ(1, single->children().size());

    scene->update(0.1f);
    EXPECT_EQ(1, single->children().size());

    scene->update(0.0f);
    EXPECT_EQ(1, single->children().size());
}

TEST(EmitterSceneNode, non_looping_model_animation_does_not_rearm_single_emitter) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto emitter = std::make_shared<ModelNode::Emitter>();
    emitter->updateMode = ModelNode::Emitter::UpdateMode::Single;
    emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;
    auto emitterNode = std::make_shared<ModelNode>(1, "single", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitter);
    emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 0.05f);
    rootNode->addChild(emitterNode);

    auto animation = std::make_shared<Animation>("once", 0.1f, 0.0f, "", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("single_once", 0, rootNode, std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    model->init();
    auto sceneModel = scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    sceneModel->playAnimation(*animation, nullptr, AnimationProperties());
    scene->addRoot(sceneModel);

    auto single = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("single"));
    ASSERT_TRUE(single);

    scene->update(0.0f);
    ASSERT_EQ(1, single->children().size());

    scene->update(0.1f);
    scene->update(0.0f);
    EXPECT_TRUE(single->children().empty());
}

TEST(EmitterSceneNode, unrelated_looping_overlay_does_not_rearm_single_emitter) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto loopingBranch = std::make_shared<ModelNode>(1, "looping_branch", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    auto singleBranch = std::make_shared<ModelNode>(2, "single_branch", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(loopingBranch);
    rootNode->addChild(singleBranch);

    auto emitter = std::make_shared<ModelNode::Emitter>();
    emitter->updateMode = ModelNode::Emitter::UpdateMode::Single;
    emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;
    auto emitterNode = std::make_shared<ModelNode>(3, "single", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, singleBranch.get());
    emitterNode->setEmitter(emitter);
    emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 0.05f);
    singleBranch->addChild(emitterNode);

    auto nonLooping = std::make_shared<Animation>("single_state", 1.0f, 0.0f, "single_branch", nullptr, std::vector<Animation::Event>());
    auto looping = std::make_shared<Animation>("unrelated_loop", 0.05f, 0.0f, "looping_branch", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("concurrent_single", 0, rootNode, std::vector<std::shared_ptr<Animation>> {nonLooping, looping}, "", 1.0f);
    model->init();
    auto sceneModel = scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    sceneModel->playAnimation(*nonLooping, nullptr, AnimationProperties::fromFlags(AnimationFlags::overlay));
    sceneModel->playAnimation(*looping, nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    scene->addRoot(sceneModel);

    auto single = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("single"));
    ASSERT_TRUE(single);

    scene->update(0.0f);
    ASSERT_EQ(2, sceneModel->animationChannels().size());
    ASSERT_EQ(1, single->children().size());

    scene->update(0.1f);
    scene->update(0.0f);
    EXPECT_TRUE(single->children().empty());
}

TEST(EmitterSceneNode, each_detonation_bursts_an_explosion_emitter_once_from_the_start_of_a_clip_and_within_one_update) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    uint16_t number = 1;
    for (const auto &[name, updateMode] : {std::make_pair("explosion", ModelNode::Emitter::UpdateMode::Explosion),
                                           std::make_pair("fountain", ModelNode::Emitter::UpdateMode::Fountain)}) {
        auto emitter = std::make_shared<ModelNode::Emitter>();
        emitter->updateMode = updateMode;
        emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;
        auto emitterNode = std::make_shared<ModelNode>(number++, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
        emitterNode->setEmitter(emitter);
        emitterNode->floatTracks()[ControllerTypes::birthrate].add(0.0f, updateMode == ModelNode::Emitter::UpdateMode::Explosion ? 20.5f : 0.0f);
        emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 10.0f);
        rootNode->addChild(emitterNode);
    }

    std::vector<std::shared_ptr<Animation>> animations;
    animations.push_back(std::make_shared<Animation>("impact", 1.0f, 0.0f, "", nullptr, std::vector<Animation::Event> {{0.0f, "detonate"}, {0.05f, "detonate"}}));
    auto model = std::make_shared<Model>("blast", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto sceneModel = scene->newModel(model, ModelUsage::Projectile);
    scene->addRoot(sceneModel);
    sceneModel->playAnimation("impact");

    auto explosion = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("explosion"));
    auto fountain = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("fountain"));
    ASSERT_TRUE(explosion);
    ASSERT_TRUE(fountain);

    for (int i = 0; i < 4; ++i) {
        scene->update(0.1f);
    }
    EXPECT_EQ(40, explosion->children().size());
    EXPECT_EQ(0, fountain->children().size());
}

TEST(EmitterSceneNode, rearming_single_does_not_affect_fountain_emission) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto emitter = std::make_shared<ModelNode::Emitter>();
    emitter->updateMode = ModelNode::Emitter::UpdateMode::Fountain;
    emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;
    auto emitterNode = std::make_shared<ModelNode>(1, "fountain", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitter);
    emitterNode->floatTracks()[ControllerTypes::birthrate].add(0.0f, 10.0f);
    emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 1.0f);
    rootNode->addChild(emitterNode);

    auto animation = std::make_shared<Animation>("loop", 0.05f, 0.0f, "root", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("fountain_loop", 0, rootNode, std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    model->init();
    auto sceneModel = scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    sceneModel->playAnimation(*animation, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    scene->addRoot(sceneModel);

    auto fountain = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("fountain"));
    ASSERT_TRUE(fountain);

    scene->update(0.05f);
    ASSERT_TRUE(fountain->children().empty());
    scene->update(0.05f);
    ASSERT_EQ(1, fountain->children().size());
    scene->update(0.05f);
    EXPECT_EQ(1, fountain->children().size());
}

TEST(EmitterSceneNode, a_lightning_bolt_is_cut_into_its_subdivisions_and_one_segment_more_and_never_fewer_than_one) {
    // Subdivisions below zero, as a key or the model's own, still draw one segment.
    const std::vector<std::pair<float, size_t>> cases {{-1.0f, 1}, {0.0f, 1}, {2.0f, 3}};
    for (const auto &[subdivisions, segments] : cases) {
        SCOPED_TRACE(subdivisions);
        auto graphicsOpt = GraphicsOptions();
        auto pipelineFactory = MockRenderPipelineFactory();

        auto graphicsModule = TestGraphicsModule();
        graphicsModule.init();
        auto audioModule = TestAudioModule();
        audioModule.init();
        auto resourceModule = TestResourceModule();
        resourceModule.init();

        auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
        auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto emitter = std::make_shared<ModelNode::Emitter>();
        emitter->updateMode = ModelNode::Emitter::UpdateMode::Lightning;
        emitter->renderMode = ModelNode::Emitter::RenderMode::Linked;
        auto emitterNode = std::make_shared<ModelNode>(1, "lightning", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
        emitterNode->setEmitter(emitter);
        emitterNode->floatTracks()[ControllerTypes::lightingSubDiv].add(0.0f, subdivisions);
        emitterNode->floatTracks()[ControllerTypes::lightingDelay].add(0.0f, 1.0f);
        rootNode->addChild(emitterNode);
        // The bolt runs from the emitter to the dummy under it.
        auto target = std::make_shared<ModelNode>(2, "target", glm::vec3(0.0f, 0.0f, 1.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, emitterNode.get());
        emitterNode->addChild(target);
        auto model = std::make_shared<Model>("lightning_bolt", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        model->init();
        auto sceneModel = scene->newModel(model, ModelUsage::GUI);
        sceneModel->init();
        scene->addRoot(sceneModel);

        auto bolt = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("lightning"));
        ASSERT_TRUE(bolt);
        scene->update(0.1f);

        size_t particles = 0;
        for (auto &child : bolt->children()) {
            if (child->type() == SceneNodeType::Particle) {
                ++particles;
            }
        }
        EXPECT_EQ(segments, particles);
    }
}

namespace {

/** The engine modules and scene graph a GUI model scene needs to exist. */
struct PrewarmScene {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> graph;
    std::shared_ptr<ModelSceneNode> model;

    PrewarmScene() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        graph = std::make_unique<SceneGraph>(
            "test",
            pipelineFactory,
            graphicsOpt,
            graphicsModule.services(),
            audioModule.services(),
            resourceModule.services());
    }

    /** Build the GUI scene and hand back its one emitter. */
    EmitterSceneNode *build(std::shared_ptr<Model> source, bool prewarm) {
        gui::SceneInitializer initializer(*graph);
        initializer.modelSupplier([this, &source](ISceneGraph &graph) {
            model = graph.newModel(source, ModelUsage::GUI);
            return model;
        });
        if (prewarm) {
            initializer.prewarmEmitters();
        }
        initializer.invoke();
        return static_cast<EmitterSceneNode *>(model->getNodeByName("emitter"));
    }
};

/**
 * A model carrying one emitter of the given mode, emitting at the given
 * birthrate for the given particle life expectancy.
 */
std::shared_ptr<Model> newEmitterModel(
    const std::string &name,
    ModelNode::Emitter::UpdateMode updateMode,
    float birthrate,
    float lifeExpectancy,
    float randomBirthrate = 0.0f) {

    auto rootNode = std::make_shared<ModelNode>(
        0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto emitter = std::make_shared<ModelNode::Emitter>();
    emitter->updateMode = updateMode;
    emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;

    auto emitterNode = std::make_shared<ModelNode>(
        1, "emitter", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitter);
    emitterNode->floatTracks()[ControllerTypes::birthrate].add(0.0f, birthrate);
    emitterNode->floatTracks()[ControllerTypes::randomBirthRate].add(0.0f, randomBirthrate);
    emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, lifeExpectancy);
    // Authored appearance over a particle's life, so a seeded particle can be
    // checked against the point in that life it claims to be at.
    emitterNode->floatTracks()[ControllerTypes::frameStart].add(0.0f, 0.0f);
    emitterNode->floatTracks()[ControllerTypes::frameEnd].add(0.0f, 10.0f);
    emitterNode->floatTracks()[ControllerTypes::sizeStart].add(0.0f, 1.0f);
    emitterNode->floatTracks()[ControllerTypes::sizeMid].add(0.0f, 2.0f);
    emitterNode->floatTracks()[ControllerTypes::sizeEnd].add(0.0f, 3.0f);
    emitterNode->floatTracks()[ControllerTypes::alphaStart].add(0.0f, 1.0f);
    emitterNode->floatTracks()[ControllerTypes::alphaMid].add(0.0f, 0.5f);
    emitterNode->floatTracks()[ControllerTypes::alphaEnd].add(0.0f, 0.0f);
    emitterNode->floatTracks()[ControllerTypes::percentStart].add(0.0f, 0.0f);
    emitterNode->floatTracks()[ControllerTypes::percentMid].add(0.0f, 0.5f);
    emitterNode->floatTracks()[ControllerTypes::percentEnd].add(0.0f, 1.0f);
    emitterNode->vectorTracks()[ControllerTypes::colorStart].add(0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
    emitterNode->vectorTracks()[ControllerTypes::colorMid].add(0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
    emitterNode->vectorTracks()[ControllerTypes::colorEnd].add(0.0f, glm::vec3(0.0f, 0.0f, 1.0f));
    rootNode->addChild(emitterNode);

    auto model = std::make_shared<Model>(
        name, 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    return model;
}

std::vector<float> particleLifetimes(const EmitterSceneNode &emitter) {
    std::vector<float> lifetimes;
    for (auto &child : emitter.children()) {
        if (child->type() != SceneNodeType::Particle) {
            continue;
        }
        lifetimes.push_back(static_cast<const ParticleSceneNode *>(child)->lifetime());
    }
    std::sort(lifetimes.begin(), lifetimes.end());
    return lifetimes;
}

const ParticleSceneNode *oldestParticle(const EmitterSceneNode &emitter) {
    const ParticleSceneNode *oldest = nullptr;
    for (auto &child : emitter.children()) {
        if (child->type() != SceneNodeType::Particle) {
            continue;
        }
        auto particle = static_cast<const ParticleSceneNode *>(child);
        if (!oldest || particle->lifetime() > oldest->lifetime()) {
            oldest = particle;
        }
    }
    return oldest;
}

} // namespace

TEST(EmitterSceneNode, fountains_and_explosions_allocate_particles_as_they_spawn_and_reuse_them) {
    for (auto mode : {ModelNode::Emitter::UpdateMode::Fountain, ModelNode::Emitter::UpdateMode::Explosion}) {
        PrewarmScene scene;
        MockSceneGraph graph;
        auto model = newEmitterModel("burst", mode, 2.0f, 0.25f);
        EmitterSceneNode emitter(*model->getNodeByName("emitter"), graph, scene.graphicsModule.services(),
                                 scene.audioModule.services(), scene.resourceModule.services());
        int made = 0;
        EXPECT_CALL(graph, newParticle(_)).WillRepeatedly([&](EmitterSceneNode &source) {
            ++made;
            return scene.graph->newParticle(source);
        });
        emitter.init();
        ASSERT_EQ(0, made);
        for (int i = 0; i < 2; ++i) {
            emitter.detonate();
            emitter.update(1.0f);
            EXPECT_EQ(2u, emitter.children().size());
            EXPECT_EQ(2, made);
        }
    }
}

TEST(EmitterPrewarm, a_gui_scene_that_does_not_opt_in_starts_its_fountain_cold) {
    PrewarmScene scene;
    auto model = newEmitterModel("cold", ModelNode::Emitter::UpdateMode::Fountain, 10.0f, 2.0f);

    auto emitter = scene.build(model, false);

    ASSERT_TRUE(emitter);
    EXPECT_TRUE(emitter->children().empty());
}

TEST(EmitterPrewarm, opting_in_seeds_a_fountain_at_its_steady_state_population) {
    PrewarmScene scene;
    // Ten a second, each living two seconds: twenty alive once it is running.
    auto model = newEmitterModel("warm", ModelNode::Emitter::UpdateMode::Fountain, 10.0f, 2.0f);

    auto emitter = scene.build(model, true);

    ASSERT_TRUE(emitter);
    EXPECT_EQ(20u, emitter->children().size());
}

TEST(EmitterPrewarm, seeded_particle_ages_are_spread_across_the_authored_lifetime) {
    PrewarmScene scene;
    auto model = newEmitterModel("spread", ModelNode::Emitter::UpdateMode::Fountain, 2.0f, 2.0f);

    auto emitter = scene.build(model, true);
    ASSERT_TRUE(emitter);

    // Four particles over a two second life: one per half-second birth interval.
    auto lifetimes = particleLifetimes(*emitter);
    ASSERT_EQ(4u, lifetimes.size());
    EXPECT_FLOAT_EQ(0.0f, lifetimes[0]);
    EXPECT_FLOAT_EQ(0.5f, lifetimes[1]);
    EXPECT_FLOAT_EQ(1.0f, lifetimes[2]);
    EXPECT_FLOAT_EQ(1.5f, lifetimes[3]);
    // None of them is already at the end of its life.
    EXPECT_LT(lifetimes.back(), 2.0f);
}

TEST(EmitterPrewarm, a_seeded_particle_looks_like_one_that_lived_that_long) {
    PrewarmScene scene;
    auto model = newEmitterModel("aged", ModelNode::Emitter::UpdateMode::Fountain, 1.0f, 2.0f);

    auto emitter = scene.build(model, true);
    ASSERT_TRUE(emitter);
    ASSERT_EQ(2u, emitter->children().size());

    // The older of the two is halfway through its life, so it carries the
    // authored midpoint of every property that varies over a particle's life.
    auto oldest = oldestParticle(*emitter);
    ASSERT_TRUE(oldest);
    EXPECT_FLOAT_EQ(1.0f, oldest->lifetime());
    EXPECT_EQ(0, oldest->frame());
    EXPECT_FLOAT_EQ(2.0f, oldest->size().x);
    EXPECT_FLOAT_EQ(0.5f, oldest->alpha());
    EXPECT_LT(glm::length(oldest->color() - glm::vec3(0.0f, 1.0f, 0.0f)), 1e-5f);
}

TEST(EmitterPrewarm, prewarming_leaves_a_single_emitter_alone) {
    PrewarmScene scene;
    auto model = newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 10.0f, 2.0f);

    auto emitter = scene.build(model, true);

    ASSERT_TRUE(emitter);
    // Its one particle is still the ordinary lifecycle's to create.
    EXPECT_TRUE(emitter->children().empty());

    scene.graph->update(0.0f);
    EXPECT_EQ(1u, emitter->children().size());
}

TEST(EmitterPrewarm, steady_state_population_can_exceed_one_gpu_particle_batch) {
    PrewarmScene scene;
    auto model = newEmitterModel("large_population", ModelNode::Emitter::UpdateMode::Fountain, 25.0f, 4.0f);

    auto emitter = scene.build(model, true);

    ASSERT_TRUE(emitter);
    EXPECT_EQ(100u, emitter->children().size());
}

TEST(EmitterPrewarm, appearance_uses_the_authored_lifecycle_percentages) {
    PrewarmScene scene;
    auto model = newEmitterModel("early_midpoint", ModelNode::Emitter::UpdateMode::Fountain, 1.0f, 10.0f);
    auto sourceEmitter = model->rootNode()->children().front();
    sourceEmitter->floatTracks().erase(ControllerTypes::percentMid);
    sourceEmitter->floatTracks()[ControllerTypes::percentMid].add(0.0f, 0.1f);

    auto emitter = scene.build(model, true);

    ASSERT_TRUE(emitter);
    auto oneSecondOldIt = std::find_if(emitter->children().begin(), emitter->children().end(), [](auto child) {
        return child->type() == SceneNodeType::Particle &&
               static_cast<const ParticleSceneNode *>(child)->lifetime() == 1.0f;
    });
    ASSERT_NE(emitter->children().end(), oneSecondOldIt);
    auto oneSecondOld = static_cast<const ParticleSceneNode *>(*oneSecondOldIt);
    EXPECT_FLOAT_EQ(2.0f, oneSecondOld->size().x);
    EXPECT_FLOAT_EQ(0.5f, oneSecondOld->alpha());
    EXPECT_LT(glm::length(oneSecondOld->color() - glm::vec3(0.0f, 1.0f, 0.0f)), 1e-5f);
}

TEST(EmitterPrewarm, zero_fps_keeps_the_authored_start_frame) {
    PrewarmScene scene;
    auto model = newEmitterModel("static_atlas_frame", ModelNode::Emitter::UpdateMode::Fountain, 1.0f, 2.0f);
    auto sourceEmitter = model->rootNode()->children().front();
    sourceEmitter->floatTracks().erase(ControllerTypes::frameStart);
    sourceEmitter->floatTracks()[ControllerTypes::frameStart].add(0.0f, 3.0f);
    sourceEmitter->floatTracks()[ControllerTypes::fps].add(0.0f, 0.0f);

    auto emitter = scene.build(model, true);

    ASSERT_TRUE(emitter);
    auto oldest = oldestParticle(*emitter);
    ASSERT_TRUE(oldest);
    EXPECT_EQ(3, oldest->frame());
}

TEST(EmitterPrewarm, random_birthrate_changes_the_authored_fountain_population) {
    setRandomSeed(0x4b324d4du);
    PrewarmScene scene;
    auto model = newEmitterModel(
        "random_birthrate",
        ModelNode::Emitter::UpdateMode::Fountain,
        10.0f,
        10.0f,
        9.0f);

    auto emitter = scene.build(model, true);

    ASSERT_TRUE(emitter);
    EXPECT_GT(emitter->children().size(), 0u);
    EXPECT_LT(emitter->children().size(), 100u);
}

TEST(EmitterPrewarm, emission_carries_on_at_the_authored_cadence_after_prewarming) {
    PrewarmScene scene;
    auto model = newEmitterModel("cadence", ModelNode::Emitter::UpdateMode::Fountain, 2.0f, 2.0f);

    auto emitter = scene.build(model, true);
    ASSERT_TRUE(emitter);
    ASSERT_EQ(4u, emitter->children().size());

    // A tick well short of the half-second birth interval must not add one: a
    // birth timer left at zero by prewarming would fire straight away.
    scene.graph->update(0.1f);
    EXPECT_EQ(4u, emitter->children().size());

    // Reaching the interval emits exactly one more, and nothing has expired yet.
    scene.graph->update(0.4f);
    EXPECT_EQ(5u, emitter->children().size());
}

TEST(EmitterPrewarm, seeded_ages_follow_the_birth_interval_not_an_even_share_of_the_lifetime) {
    PrewarmScene scene;
    // Two a second for three quarters of a second: the product is 1.5, so an
    // even share of the lifetime and the authored cadence disagree. A running
    // emitter holds the newborn and the one emitted half a second before it;
    // sharing the lifetime evenly would instead claim an age of 0.375, which no
    // emission at this cadence could ever have produced.
    auto model = newEmitterModel("cadence_phase", ModelNode::Emitter::UpdateMode::Fountain, 2.0f, 0.75f);

    auto emitter = scene.build(model, true);
    ASSERT_TRUE(emitter);

    auto lifetimes = particleLifetimes(*emitter);
    ASSERT_EQ(2u, lifetimes.size());
    EXPECT_FLOAT_EQ(0.0f, lifetimes[0]);
    EXPECT_FLOAT_EQ(0.5f, lifetimes[1]);
    EXPECT_LT(lifetimes.back(), 0.75f);
}

TEST(EmitterPrewarm, a_fractional_birthrate_still_seeds_whole_birth_intervals) {
    PrewarmScene scene;
    // Two and a half a second for a second: three alive, spaced four tenths
    // apart, the oldest still short of the end of its life.
    auto model = newEmitterModel("fractional", ModelNode::Emitter::UpdateMode::Fountain, 2.5f, 1.0f);

    auto emitter = scene.build(model, true);
    ASSERT_TRUE(emitter);

    auto lifetimes = particleLifetimes(*emitter);
    ASSERT_EQ(3u, lifetimes.size());
    EXPECT_FLOAT_EQ(0.0f, lifetimes[0]);
    EXPECT_FLOAT_EQ(0.4f, lifetimes[1]);
    EXPECT_FLOAT_EQ(0.8f, lifetimes[2]);
    EXPECT_LT(lifetimes.back(), 1.0f);
}

TEST(EmitterPrewarm, no_seeded_particle_is_born_already_expired) {
    // Across products either side of a whole number, the oldest seeded particle
    // must still be short of the life expectancy, or it would be removed on the
    // very first update and the field would open a particle short.
    const std::vector<std::pair<float, float>> cases {
        {2.0f, 2.0f},  // exactly 4
        {2.0f, 0.75f}, // 1.5
        {4.0f, 1.1f},  // 4.4
        {2.5f, 1.0f},  // 2.5
        {3.0f, 1.0f},  // exactly 3
        {7.0f, 0.3f}   // 2.1
    };
    for (const auto &[birthrate, lifeExpectancy] : cases) {
        PrewarmScene scene;
        auto model = newEmitterModel("expiry", ModelNode::Emitter::UpdateMode::Fountain, birthrate, lifeExpectancy);

        auto emitter = scene.build(model, true);
        ASSERT_TRUE(emitter);

        auto lifetimes = particleLifetimes(*emitter);
        ASSERT_FALSE(lifetimes.empty()) << "birthrate " << birthrate << " life " << lifeExpectancy;
        EXPECT_LT(lifetimes.back(), lifeExpectancy)
            << "birthrate " << birthrate << " life " << lifeExpectancy;

        // Nothing is dropped by the first update, so the field it opens with is
        // the field it keeps.
        auto seeded = emitter->children().size();
        scene.graph->update(0.0f);
        EXPECT_EQ(seeded, emitter->children().size())
            << "birthrate " << birthrate << " life " << lifeExpectancy;
    }
}

namespace {

/** Records the blend and the particles of the last particle draw. */
class ParticleDrawRecorder : public IRenderPass {
public:
    bool drawn {false};
    bool additive {false};
    std::vector<ParticleInstance> particles;

    void drawParticles(Texture &, FaceCullMode, bool additive, const glm::ivec2 &, const std::vector<ParticleInstance> &particles) override {
        drawn = true;
        this->additive = additive;
        this->particles = particles;
    }

    void draw(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawSkinned(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::mat4> &) override {}
    void drawDangly(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::vec4> &) override {}
    void drawSaber(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawBillboard(Texture &, const glm::vec4 &, const glm::mat4 &, const glm::mat4 &, std::optional<float>) override {}
    void drawProjectedBeam(Mesh &, const glm::mat4 &, const glm::mat4 &, const glm::vec4 &) override {}
    void drawGrass(float, float, const glm::vec3 &, bool, Texture &, std::optional<std::reference_wrapper<Texture>> &, const std::vector<GrassInstance> &) override {}
    void drawAABB(const std::vector<glm::vec4> &) override {}
    void drawImage(Texture &, const glm::ivec2 &, const glm::ivec2 &, glm::vec4, glm::mat3x4, ImageAlphaMode, int) override {}
    void drawQuad(const glm::ivec2 &, const glm::ivec2 &, glm::vec4) override {}
    void drawImages(Texture *, const std::vector<ImageQuad> &, glm::vec4, ImageAlphaMode, int) override {}
};

/**
 * A scene with a camera and one single emitter of the given blend, whose one
 * particle is keyed with the given colour and alpha for its whole life.
 */
struct ParticleDrawScene {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> graph;
    std::shared_ptr<CameraSceneNode> camera;
    std::shared_ptr<ModelSceneNode> model;
    EmitterSceneNode *emitter {nullptr};

    ParticleDrawScene(ModelNode::Emitter::BlendMode blendMode, glm::vec3 color, float alpha,
                      ModelNode::Emitter::RenderMode renderMode = ModelNode::Emitter::RenderMode::Normal,
                      glm::quat orientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                      int classification = MdlClassification::other) {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        graph = std::make_unique<SceneGraph>(
            "test",
            pipelineFactory,
            graphicsOpt,
            graphicsModule.services(),
            audioModule.services(),
            resourceModule.services());
        auto texture = std::make_shared<Texture>("fx_spark", TextureType::TwoDim, Texture::Properties());
        EXPECT_CALL(resourceModule.textures(), get(_, _)).WillRepeatedly(Return(texture));
        camera = graph->newCamera();
        camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, -3.0f);
        graph->setActiveCamera(camera.get());

        auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto emitterData = std::make_shared<ModelNode::Emitter>();
        emitterData->updateMode = ModelNode::Emitter::UpdateMode::Single;
        emitterData->renderMode = renderMode;
        emitterData->blendMode = blendMode;
        emitterData->textureName = "fx_spark";
        auto emitterNode = std::make_shared<ModelNode>(1, "emitter", glm::vec3(0.0f), orientation, true, rootNode.get());
        emitterNode->setEmitter(emitterData);
        emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 1.0f);
        emitterNode->floatTracks()[ControllerTypes::alphaStart].add(0.0f, alpha);
        emitterNode->floatTracks()[ControllerTypes::alphaMid].add(0.0f, alpha);
        emitterNode->floatTracks()[ControllerTypes::alphaEnd].add(0.0f, alpha);
        emitterNode->vectorTracks()[ControllerTypes::colorStart].add(0.0f, color);
        emitterNode->vectorTracks()[ControllerTypes::colorMid].add(0.0f, color);
        emitterNode->vectorTracks()[ControllerTypes::colorEnd].add(0.0f, color);
        rootNode->addChild(emitterNode);
        auto modelData = std::make_shared<Model>("particle_draw", classification, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        modelData->init();

        model = graph->newModel(modelData, ModelUsage::GUI);
        model->init();
        graph->addRoot(model);
        emitter = static_cast<EmitterSceneNode *>(model->getNodeByName("emitter"));
        // The first update spawns the particle, the second gives it its keys.
        graph->update(0.0f);
        graph->update(0.0f);
    }

    ParticleDrawRecorder draw() {
        ParticleDrawRecorder pass;
        std::vector<SceneNode *> leafs(emitter->children().begin(), emitter->children().end());
        emitter->renderLeafs(pass, leafs);
        return pass;
    }

    /** What the scene draws of it among its see-through things. */
    ParticleDrawRecorder drawScene() {
        // The particle is at the camera: a projection with it well inside,
        // and the model kept in whatever its bounds.
        model->setCullingEnabled(false);
        camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f);
        graph->update(0.0f);
        ParticleDrawRecorder pass;
        graph->renderTransparent(pass);
        return pass;
    }
};

} // namespace

TEST(EmitterParticleDraw, only_normal_and_punch_through_blends_cover_what_is_behind) {
    const std::vector<std::pair<ModelNode::Emitter::BlendMode, bool>> blends {
        {ModelNode::Emitter::BlendMode::Normal, false},
        {ModelNode::Emitter::BlendMode::PunchThrough, false},
        {ModelNode::Emitter::BlendMode::Lighten, true},
        {ModelNode::Emitter::BlendMode::Invalid, true}};
    for (const auto &[blendMode, additive] : blends) {
        SCOPED_TRACE(static_cast<int>(blendMode));
        ParticleDrawScene scene(blendMode, glm::vec3(1.0f), 1.0f);
        ASSERT_TRUE(scene.emitter);

        auto pass = scene.draw();

        ASSERT_TRUE(pass.drawn);
        EXPECT_EQ(additive, pass.additive);
    }
}

TEST(EmitterParticleDraw, a_colour_and_alpha_below_0_are_drawn_as_0) {
    // The Star Map's sun flares are keyed with an alpha of about -34.
    ParticleDrawScene scene(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(-0.5f, 0.25f, -2.0f), -34.0f);
    ASSERT_TRUE(scene.emitter);

    auto pass = scene.draw();

    ASSERT_EQ(1, pass.particles.size());
    EXPECT_EQ(glm::vec4(0.0f, 0.25f, 0.0f, 0.0f), pass.particles[0].color);
}

TEST(EmitterParticleDraw, a_colour_and_alpha_above_1_are_drawn_as_1) {
    ParticleDrawScene scene(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(1.5f, 0.75f, 3.0f), 2.0f);
    ASSERT_TRUE(scene.emitter);

    auto pass = scene.draw();

    ASSERT_EQ(1, pass.particles.size());
    EXPECT_EQ(glm::vec4(1.0f, 0.75f, 1.0f, 1.0f), pass.particles[0].color);
}

TEST(EmitterSceneNode, wind_carries_particles_of_emitters_it_affects) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    uint16_t number = 1;
    for (const std::string name : {"windy", "still"}) {
        auto emitter = std::make_shared<ModelNode::Emitter>();
        emitter->updateMode = ModelNode::Emitter::UpdateMode::Single;
        emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;
        emitter->affectedByWind = name == "windy";
        auto emitterNode = std::make_shared<ModelNode>(number++, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
        emitterNode->setEmitter(emitter);
        emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 10.0f);
        rootNode->addChild(emitterNode);
    }
    auto model = std::make_shared<Model>("wind", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    auto sceneModel = scene->newModel(model, ModelUsage::Room);
    sceneModel->init();
    scene->addRoot(sceneModel);
    const auto particlePosition = [&sceneModel](const std::string &name) {
        return sceneModel->getNodeByName(name)->children().front()->origin();
    };

    scene->update(1.0f);
    EXPECT_FLOAT_EQ(0.0f, particlePosition("windy").x);

    WindProperties wind;
    wind.velocity = glm::vec3(2.0f, 0.0f, 0.0f);
    scene->setWind(wind);
    scene->update(1.0f);
    EXPECT_GT(particlePosition("windy").x, 0.0f);
    EXPECT_LT(particlePosition("windy").x, 2.0f);
    EXPECT_FLOAT_EQ(0.0f, particlePosition("still").x);
}

// An emitter that is not two-sided shows a quad from its front only, so the
// way a quad faces decides whether it is seen at all.
TEST(EmitterParticleDraw, a_quad_flat_across_the_emitters_z_axis_faces_the_way_the_axis_points) {
    // The emitter's Z axis points down the world's -Y, as a thruster's points back.
    auto back = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    ParticleDrawScene scene(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(1.0f), 1.0f,
                            ModelNode::Emitter::RenderMode::BillboardToLocalZ, back);
    ASSERT_TRUE(scene.emitter);

    auto pass = scene.draw();

    ASSERT_EQ(1, pass.particles.size());
    auto front = glm::cross(glm::vec3(pass.particles[0].right), glm::vec3(pass.particles[0].up));
    EXPECT_NEAR(0.0f, front.x, 1e-5f);
    EXPECT_NEAR(-1.0f, front.y, 1e-5f);
    EXPECT_NEAR(0.0f, front.z, 1e-5f);
}

TEST(EmitterParticleDraw, a_quad_flat_on_the_ground_faces_up) {
    auto back = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    ParticleDrawScene scene(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(1.0f), 1.0f,
                            ModelNode::Emitter::RenderMode::BillboardToWorldZ, back);
    ASSERT_TRUE(scene.emitter);

    auto pass = scene.draw();

    ASSERT_EQ(1, pass.particles.size());
    auto front = glm::cross(glm::vec3(pass.particles[0].right), glm::vec3(pass.particles[0].up));
    EXPECT_EQ(glm::vec3(0.0f, 0.0f, 1.0f), front);
}

// The heat behind a swoop bike's engines and the ring of a Force Push are
// distortion models. Their textures steer the bending and are not pictures.
TEST(EmitterParticleDraw, a_distortion_models_particles_are_not_drawn_as_sprites) {
    auto drawn = [](int classification) {
        ParticleDrawScene scene(ModelNode::Emitter::BlendMode::PunchThrough, glm::vec3(1.0f), 1.0f,
                                ModelNode::Emitter::RenderMode::Normal, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), classification);
        return scene.drawScene().drawn;
    };
    EXPECT_TRUE(drawn(MdlClassification::effect));
    EXPECT_FALSE(drawn(MdlClassification::distortion));
}
