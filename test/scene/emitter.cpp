#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/particles.h"
#include "reone/graphics/texture.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/model.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

using testing::_;
using testing::Return;

namespace {

/** A particle as the tests see it. */
struct SeenParticle {
    glm::vec3 origin;
    glm::vec3 velocity;
    glm::vec3 color;
    glm::vec2 size;
    float alpha;
    float lifetime;
    int frame;
};

/** The particles of \p emitter, in the order it draws them. */
std::vector<SeenParticle> particlesOf(const EmitterSceneNode &emitter) {
    std::vector<SeenParticle> seen;
    for (const auto &particle : emitter.particles()) {
        seen.push_back({.origin = emitter.positionInWorld(particle),
                        .velocity = particle.velocity,
                        .color = particle.color,
                        .size = particle.size,
                        .alpha = particle.alpha,
                        .lifetime = particle.lifetime,
                        .frame = particle.frame});
    }
    return seen;
}

/** Keeps what the last particle draw was given. */
class ParticleDrawRecorder : public NullRenderPass {
public:
    bool drawn {false};
    bool additive {false};
    FaceCullMode faceCulling {FaceCullMode::Front}; /**< that no emitter asks for */
    glm::ivec2 gridSize {0};
    std::vector<ParticleInstance> particles;

    void drawParticles(const ParticleLook &look, const std::vector<ParticleInstance> &instances) override {
        drawn = true;
        additive = look.additive;
        faceCulling = look.faceCulling;
        gridSize = look.gridSize;
        particles = instances;
    }
};

} // namespace

TEST(EmitterSceneNode, looping_model_animation_rearms_single_emitter_after_particle_expires) {
    TestScene test;
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    addEmitterNode(*rootNode, 1, "single", ModelNode::Emitter::UpdateMode::Single, 0.05f);

    std::vector<std::shared_ptr<Animation>> animations;
    animations.push_back(newClip("default", 0.0f, 0.0f, "", nullptr, std::vector<Animation::Event>()));
    auto model = std::make_shared<Model>("single_loop", 0, rootNode, animations, "", 1.0f);
    model->init();
    auto sceneModel = test.scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    test.scene->addRoot(sceneModel);

    auto single = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("single"));
    ASSERT_TRUE(single);

    test.scene->update(0.0f);
    ASSERT_EQ(1, particlesOf(*single).size());

    test.scene->update(0.1f);
    EXPECT_EQ(1, particlesOf(*single).size());

    test.scene->update(0.0f);
    EXPECT_EQ(1, particlesOf(*single).size());
}

TEST(EmitterSceneNode, non_looping_model_animation_does_not_rearm_single_emitter) {
    TestScene test;
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    addEmitterNode(*rootNode, 1, "single", ModelNode::Emitter::UpdateMode::Single, 0.05f);

    auto animation = newClip("once", 0.1f, 0.0f, "", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("single_once", 0, rootNode, std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    model->init();
    auto sceneModel = test.scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    sceneModel->playAnimation(animation, nullptr, AnimationProperties());
    test.scene->addRoot(sceneModel);

    auto single = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("single"));
    ASSERT_TRUE(single);

    test.scene->update(0.0f);
    ASSERT_EQ(1, particlesOf(*single).size());

    test.scene->update(0.1f);
    test.scene->update(0.0f);
    EXPECT_TRUE(particlesOf(*single).empty());
}

TEST(EmitterSceneNode, unrelated_looping_overlay_does_not_rearm_single_emitter) {
    TestScene test;
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto loopingBranch = std::make_shared<ModelNode>(1, "looping_branch", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    auto singleBranch = std::make_shared<ModelNode>(2, "single_branch", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(loopingBranch);
    rootNode->addChild(singleBranch);

    addEmitterNode(*singleBranch, 3, "single", ModelNode::Emitter::UpdateMode::Single, 0.05f);

    auto nonLooping = newClip("single_state", 1.0f, 0.0f, "single_branch", nullptr, std::vector<Animation::Event>());
    auto looping = newClip("unrelated_loop", 0.05f, 0.0f, "looping_branch", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("concurrent_single", 0, rootNode, std::vector<std::shared_ptr<Animation>> {nonLooping, looping}, "", 1.0f);
    model->init();
    auto sceneModel = test.scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    sceneModel->playAnimation(nonLooping, nullptr, AnimationProperties::fromFlags(AnimationFlags::overlay));
    sceneModel->playAnimation(looping, nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    test.scene->addRoot(sceneModel);

    auto single = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("single"));
    ASSERT_TRUE(single);

    test.scene->update(0.0f);
    ASSERT_EQ(2, sceneModel->animationChannels().size());
    ASSERT_EQ(1, particlesOf(*single).size());

    test.scene->update(0.1f);
    test.scene->update(0.0f);
    EXPECT_TRUE(particlesOf(*single).empty());
}

namespace {

/** An effect with an explosion emitter of 20 particles and an idle fountain, and a clip of a second with \p events. */
struct BlastFixture : TestScene {
    std::shared_ptr<ModelSceneNode> model;
    EmitterSceneNode *explosion;
    EmitterSceneNode *fountain;

    explicit BlastFixture(std::vector<Animation::Event> events) {
        auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        uint16_t number = 1;
        for (const auto &[name, updateMode] : {std::make_pair("explosion", ModelNode::Emitter::UpdateMode::Explosion),
                                               std::make_pair("fountain", ModelNode::Emitter::UpdateMode::Fountain)}) {
            auto emitterNode = addEmitterNode(*rootNode, number++, name, updateMode, 10.0f);
            emitterNode->floatTracks()[ControllerTypes::birthrate].add(0.0f, updateMode == ModelNode::Emitter::UpdateMode::Explosion ? 20.5f : 0.0f);
        }
        std::vector<std::shared_ptr<Animation>> animations {newClip("impact", 1.0f, 0.0f, "", nullptr, std::move(events))};
        auto source = std::make_shared<Model>("blast", 0, rootNode, animations, "", 1.0f);
        source->init();
        model = scene->newModel(source, ModelUsage::Projectile);
        scene->addRoot(model);
        explosion = static_cast<EmitterSceneNode *>(model->getNodeByName("explosion"));
        fountain = static_cast<EmitterSceneNode *>(model->getNodeByName("fountain"));
    }
};

} // namespace

TEST(EmitterSceneNode, each_detonation_bursts_an_explosion_emitter_once_from_the_start_of_a_clip_and_within_one_update) {
    // The two at the start are a single detonation. Other events at that
    // moment each count.
    BlastFixture test({{0.0f, "detonate"}, {0.0f, "Hit"}, {0.0f, "Hit"}, {0.0f, "detonate"}, {0.05f, "detonate"}});
    EventRecorder listener;
    test.model->setAnimationEventListener(listener);
    test.model->playAnimation("impact");

    for (int i = 0; i < 4; ++i) {
        test.scene->update(0.1f);
    }

    EXPECT_EQ(40, particlesOf(*test.explosion).size());
    EXPECT_EQ(0, particlesOf(*test.fountain).size());
    EXPECT_EQ((std::vector<std::string> {"Hit", "Hit"}), listener.names);
}

TEST(EmitterSceneNode, a_looping_clip_detonates_each_time_round) {
    BlastFixture test({{0.05f, "detonate"}});
    test.model->playAnimation("impact", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));

    // The burst comes in the update after the detonation.
    test.scene->update(0.5f);
    test.scene->update(0.01f);
    EXPECT_EQ(20, particlesOf(*test.explosion).size());
    test.scene->update(0.75f);
    test.scene->update(0.01f);
    EXPECT_EQ(40, particlesOf(*test.explosion).size());
}

TEST(EmitterSceneNode, rearming_single_does_not_affect_fountain_emission) {
    TestScene test;
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto emitterNode = addEmitterNode(*rootNode, 1, "fountain", ModelNode::Emitter::UpdateMode::Fountain, 1.0f);
    emitterNode->floatTracks()[ControllerTypes::birthrate].add(0.0f, 10.0f);

    auto animation = newClip("loop", 0.05f, 0.0f, "root", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("fountain_loop", 0, rootNode, std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    model->init();
    auto sceneModel = test.scene->newModel(model, ModelUsage::GUI);
    sceneModel->init();
    sceneModel->playAnimation(animation, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    test.scene->addRoot(sceneModel);

    auto fountain = static_cast<EmitterSceneNode *>(sceneModel->getNodeByName("fountain"));
    ASSERT_TRUE(fountain);

    test.scene->update(0.05f);
    ASSERT_TRUE(particlesOf(*fountain).empty());
    test.scene->update(0.05f);
    ASSERT_EQ(1, particlesOf(*fountain).size());
    test.scene->update(0.05f);
    EXPECT_EQ(1, particlesOf(*fountain).size());
}

namespace {

/** A scene to build a GUI model with one emitter in, with a camera at the origin that sees 10 m around it. */
struct EmitterScene : TestScene {
    std::shared_ptr<ModelSceneNode> model;

    EmitterScene() {
        auto texture = std::make_shared<Texture>("fx_spark", TextureType::TwoDim, Texture::Properties());
        EXPECT_CALL(resourceModule.textures(), get(_, _)).WillRepeatedly(Return(texture));
    }

    /** Build the GUI scene and hand back its one emitter. */
    EmitterSceneNode *build(std::shared_ptr<Model> source, bool prewarm) {
        gui::SceneInitializer initializer(*scene);
        initializer.modelSupplier([this, &source](ISceneGraph &graph) {
            model = graph.newModel(source, ModelUsage::GUI);
            return model;
        });
        initializer.modelScale(10.0f).depth(-10.0f, 10.0f);
        if (prewarm) {
            initializer.prewarmEmitters();
        }
        initializer.invoke();
        return static_cast<EmitterSceneNode *>(model->getNodeByName("emitter"));
    }

    static ParticleDrawRecorder drawOf(const EmitterSceneNode &emitter) {
        ParticleDrawRecorder pass;
        emitter.render(pass);
        return pass;
    }
};

/**
 * A model carrying one emitter of the given mode, emitting at the given
 * birthrate for the given particle life expectancy, with the given clips.
 * \p more has the emitter's node before the model is made of it.
 */
std::shared_ptr<Model> newEmitterModel(
    const std::string &name,
    ModelNode::Emitter::UpdateMode updateMode,
    float birthrate,
    float lifeExpectancy,
    float randomBirthrate = 0.0f,
    std::vector<std::shared_ptr<Animation>> animations = {},
    const std::function<void(ModelNode &)> &more = nullptr) {

    auto rootNode = std::make_shared<ModelNode>(
        0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto emitterNode = addEmitterNode(*rootNode, 1, "emitter", updateMode, lifeExpectancy);
    emitterNode->floatTracks()[ControllerTypes::birthrate].add(0.0f, birthrate);
    emitterNode->floatTracks()[ControllerTypes::randomBirthRate].add(0.0f, randomBirthrate);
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

    if (more) {
        more(*emitterNode);
    }

    auto model = std::make_shared<Model>(name, 0, rootNode, std::move(animations), "", 1.0f);
    model->init();
    return model;
}

std::vector<float> particleLifetimes(const EmitterSceneNode &emitter) {
    std::vector<float> lifetimes;
    for (const auto &particle : particlesOf(emitter)) {
        lifetimes.push_back(particle.lifetime);
    }
    std::sort(lifetimes.begin(), lifetimes.end());
    return lifetimes;
}

std::optional<SeenParticle> oldestParticle(const EmitterSceneNode &emitter) {
    const auto particles = particlesOf(emitter);
    const auto oldest = std::ranges::max_element(particles, {}, &SeenParticle::lifetime);
    return oldest != particles.end() ? std::optional(*oldest) : std::nullopt;
}

/** The turn that points the Z axis down the world's -Y. */
const glm::quat kBack {glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f))};

/** A scene with a bolt, struck each half a second from an emitter turned by kBack to the dummy 2 m along its Z axis, whose bends stray by up to half of \p radius. */
struct BoltScene : EmitterScene {
    EmitterSceneNode *bolt;

    explicit BoltScene(float subdivisions, float radius = 0.0f) {
        auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto emitterNode = addEmitterNode(*rootNode, 1, "emitter", ModelNode::Emitter::UpdateMode::Lightning, 10.0f, glm::vec3(0.0f), kBack);
        emitterNode->emitter()->renderMode = ModelNode::Emitter::RenderMode::Linked;
        emitterNode->floatTracks()[ControllerTypes::lightingSubDiv].add(0.0f, subdivisions);
        emitterNode->floatTracks()[ControllerTypes::lightingRadius].add(0.0f, radius);
        emitterNode->floatTracks()[ControllerTypes::lightingDelay].add(0.0f, 0.5f);
        emitterNode->floatTracks()[ControllerTypes::lightingScale].add(0.0f, 0.25f);
        emitterNode->addChild(std::make_shared<ModelNode>(2, "target", glm::vec3(0.0f, 0.0f, 2.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, emitterNode.get()));
        auto source = std::make_shared<Model>("lightning_bolt", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        source->init();
        bolt = build(source, false);
    }
};

} // namespace

TEST(EmitterSceneNode, a_lightning_bolt_is_cut_into_its_subdivisions_and_one_segment_more_and_never_fewer_than_one) {
    // Subdivisions below zero, as a key or the model's own, still draw one segment.
    const std::vector<std::pair<float, size_t>> cases {{-1.0f, 1}, {0.0f, 1}, {2.0f, 3}};
    for (const auto &[subdivisions, segments] : cases) {
        SCOPED_TRACE(subdivisions);
        BoltScene test(subdivisions);

        test.scene->update(0.1f);

        EXPECT_EQ(segments, particlesOf(*test.bolt).size());
    }
}

TEST(EmitterSceneNode, the_segments_of_a_bolt_are_drawn_end_to_end_until_the_next_bolt_replaces_them) {
    BoltScene test(1.0f);

    // It strikes in the first of these and again in the last.
    for (const float dt : {0.1f, 0.25f, 0.25f}) {
        test.scene->update(dt);

        const auto segments = test.drawOf(*test.bolt).particles;
        ASSERT_EQ(2u, segments.size());
        for (int i = 0; i < 2; ++i) {
            SCOPED_TRACE(i);
            const auto &segment = segments[i];
            EXPECT_LT(glm::distance(glm::vec3(0.0f, -0.5f - i, 0.0f), segment.position), 1e-5f);
            EXPECT_LT(glm::distance(glm::vec3(0.0f, -1.0f, 0.0f), segment.up), 1e-5f);
            // Its other side is square to the camera, which looks along Z.
            EXPECT_LT(glm::distance(glm::vec3(1.0f, 0.0f, 0.0f), segment.right), 1e-5f);
            EXPECT_LT(glm::distance(glm::vec2(0.25f, 1.0f), segment.size), 1e-5f);
        }
    }
}

TEST(EmitterPrewarm, a_gui_scene_that_does_not_opt_in_starts_its_fountain_cold) {
    EmitterScene fixture;
    auto model = newEmitterModel("cold", ModelNode::Emitter::UpdateMode::Fountain, 10.0f, 2.0f);

    auto emitter = fixture.build(model, false);

    ASSERT_TRUE(emitter);
    EXPECT_TRUE(particlesOf(*emitter).empty());
}

TEST(EmitterPrewarm, opting_in_seeds_a_fountain_at_its_steady_state_population) {
    EmitterScene fixture;
    // Ten a second, each living two seconds: twenty alive once it is running.
    auto model = newEmitterModel("warm", ModelNode::Emitter::UpdateMode::Fountain, 10.0f, 2.0f);

    auto emitter = fixture.build(model, true);

    ASSERT_TRUE(emitter);
    EXPECT_EQ(20u, particlesOf(*emitter).size());
}

TEST(EmitterPrewarm, seeded_particle_ages_are_spread_across_the_authored_lifetime) {
    EmitterScene fixture;
    auto model = newEmitterModel("spread", ModelNode::Emitter::UpdateMode::Fountain, 2.0f, 2.0f);

    auto emitter = fixture.build(model, true);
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
    EmitterScene fixture;
    auto model = newEmitterModel("aged", ModelNode::Emitter::UpdateMode::Fountain, 1.0f, 2.0f);

    auto emitter = fixture.build(model, true);
    ASSERT_TRUE(emitter);
    ASSERT_EQ(2u, particlesOf(*emitter).size());

    // The older of the two is halfway through its life, so it carries the
    // authored midpoint of every property that varies over a particle's life.
    auto oldest = oldestParticle(*emitter);
    ASSERT_TRUE(oldest);
    EXPECT_FLOAT_EQ(1.0f, oldest->lifetime);
    EXPECT_EQ(0, oldest->frame);
    EXPECT_FLOAT_EQ(2.0f, oldest->size.x);
    EXPECT_FLOAT_EQ(0.5f, oldest->alpha);
    EXPECT_LT(glm::length(oldest->color - glm::vec3(0.0f, 1.0f, 0.0f)), 1e-5f);
}

TEST(EmitterPrewarm, prewarming_leaves_a_single_emitter_alone) {
    EmitterScene fixture;
    auto model = newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 10.0f, 2.0f);

    auto emitter = fixture.build(model, true);

    ASSERT_TRUE(emitter);
    // Its one particle is still the ordinary lifecycle's to create.
    EXPECT_TRUE(particlesOf(*emitter).empty());

    fixture.scene->update(0.0f);
    EXPECT_EQ(1u, particlesOf(*emitter).size());
}

TEST(EmitterPrewarm, seeds_a_large_population_whole) {
    EmitterScene fixture;
    auto model = newEmitterModel("large_population", ModelNode::Emitter::UpdateMode::Fountain, 25.0f, 4.0f);

    auto emitter = fixture.build(model, true);

    ASSERT_TRUE(emitter);
    EXPECT_EQ(100u, particlesOf(*emitter).size());
}

TEST(EmitterPrewarm, appearance_uses_the_authored_lifecycle_percentages) {
    EmitterScene fixture;
    auto model = newEmitterModel("early_midpoint", ModelNode::Emitter::UpdateMode::Fountain, 1.0f, 10.0f);
    auto sourceEmitter = model->rootNode()->children().front();
    sourceEmitter->floatTracks().erase(ControllerTypes::percentMid);
    sourceEmitter->floatTracks()[ControllerTypes::percentMid].add(0.0f, 0.1f);

    auto emitter = fixture.build(model, true);

    ASSERT_TRUE(emitter);
    const auto particles = particlesOf(*emitter);
    const auto oneSecondOld = std::ranges::find(particles, 1.0f, &SeenParticle::lifetime);
    ASSERT_NE(particles.end(), oneSecondOld);
    EXPECT_FLOAT_EQ(2.0f, oneSecondOld->size.x);
    EXPECT_FLOAT_EQ(0.5f, oneSecondOld->alpha);
    EXPECT_LT(glm::length(oneSecondOld->color - glm::vec3(0.0f, 1.0f, 0.0f)), 1e-5f);
}

TEST(EmitterPrewarm, zero_fps_keeps_the_authored_start_frame) {
    EmitterScene fixture;
    auto model = newEmitterModel("static_atlas_frame", ModelNode::Emitter::UpdateMode::Fountain, 1.0f, 2.0f);
    auto sourceEmitter = model->rootNode()->children().front();
    sourceEmitter->floatTracks().erase(ControllerTypes::frameStart);
    sourceEmitter->floatTracks()[ControllerTypes::frameStart].add(0.0f, 3.0f);
    sourceEmitter->floatTracks()[ControllerTypes::fps].add(0.0f, 0.0f);

    auto emitter = fixture.build(model, true);

    ASSERT_TRUE(emitter);
    auto oldest = oldestParticle(*emitter);
    ASSERT_TRUE(oldest);
    EXPECT_EQ(3, oldest->frame);
}

TEST(EmitterPrewarm, random_birthrate_changes_the_authored_fountain_population) {
    EmitterScene fixture;
    auto model = newEmitterModel(
        "random_birthrate",
        ModelNode::Emitter::UpdateMode::Fountain,
        10.0f,
        10.0f,
        9.0f);

    auto emitter = fixture.build(model, true);

    ASSERT_TRUE(emitter);
    EXPECT_GT(particlesOf(*emitter).size(), 0u);
    EXPECT_LT(particlesOf(*emitter).size(), 100u);
}

TEST(EmitterPrewarm, emission_carries_on_at_the_authored_cadence_after_prewarming) {
    EmitterScene fixture;
    auto model = newEmitterModel("cadence", ModelNode::Emitter::UpdateMode::Fountain, 2.0f, 2.0f);

    auto emitter = fixture.build(model, true);
    ASSERT_TRUE(emitter);
    ASSERT_EQ(4u, particlesOf(*emitter).size());

    // A tick well short of the half-second birth interval must not add one: a
    // birth timer left at zero by prewarming would fire straight away.
    fixture.scene->update(0.1f);
    EXPECT_EQ(4u, particlesOf(*emitter).size());

    // Reaching the interval emits exactly one more, and nothing has expired yet.
    fixture.scene->update(0.4f);
    EXPECT_EQ(5u, particlesOf(*emitter).size());
}

TEST(EmitterPrewarm, seeded_ages_follow_the_birth_interval_not_an_even_share_of_the_lifetime) {
    EmitterScene fixture;
    // Two a second for three quarters of a second: the product is 1.5, so an
    // even share of the lifetime and the authored cadence disagree. A running
    // emitter holds the newborn and the one emitted half a second before it;
    // sharing the lifetime evenly would instead claim an age of 0.375, which no
    // emission at this cadence could ever have produced.
    auto model = newEmitterModel("cadence_phase", ModelNode::Emitter::UpdateMode::Fountain, 2.0f, 0.75f);

    auto emitter = fixture.build(model, true);
    ASSERT_TRUE(emitter);

    auto lifetimes = particleLifetimes(*emitter);
    ASSERT_EQ(2u, lifetimes.size());
    EXPECT_FLOAT_EQ(0.0f, lifetimes[0]);
    EXPECT_FLOAT_EQ(0.5f, lifetimes[1]);
    EXPECT_LT(lifetimes.back(), 0.75f);
}

TEST(EmitterPrewarm, a_fractional_birthrate_still_seeds_whole_birth_intervals) {
    EmitterScene fixture;
    // Two and a half a second for a second: three alive, spaced four tenths
    // apart, the oldest still short of the end of its life.
    auto model = newEmitterModel("fractional", ModelNode::Emitter::UpdateMode::Fountain, 2.5f, 1.0f);

    auto emitter = fixture.build(model, true);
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
        EmitterScene fixture;
        auto model = newEmitterModel("expiry", ModelNode::Emitter::UpdateMode::Fountain, birthrate, lifeExpectancy);

        auto emitter = fixture.build(model, true);
        ASSERT_TRUE(emitter);

        auto lifetimes = particleLifetimes(*emitter);
        ASSERT_FALSE(lifetimes.empty()) << "birthrate " << birthrate << " life " << lifeExpectancy;
        EXPECT_LT(lifetimes.back(), lifeExpectancy)
            << "birthrate " << birthrate << " life " << lifeExpectancy;

        // Nothing is dropped by the first update, so the field it opens with is
        // the field it keeps.
        auto seeded = particlesOf(*emitter).size();
        fixture.scene->update(0.0f);
        EXPECT_EQ(seeded, particlesOf(*emitter).size())
            << "birthrate " << birthrate << " life " << lifeExpectancy;
    }
}

namespace {

/** A fountain of ten particles a second whose place, way and speed are all left to its random numbers. */
std::shared_ptr<Model> newRandomFountain(float randomBirthrate = 0.0f) {
    const auto source = newEmitterModel("fountain", ModelNode::Emitter::UpdateMode::Fountain, 10.0f, 10.0f, randomBirthrate);
    auto &node = *source->rootNode()->children().front();
    auto &tracks = node.floatTracks();
    // In centimetres, across.
    tracks[ControllerTypes::xSize].add(0.0f, 200.0f);
    tracks[ControllerTypes::ySize].add(0.0f, 100.0f);
    tracks[ControllerTypes::spread].add(0.0f, 1.0f);
    tracks[ControllerTypes::velocity].add(0.0f, 2.0f);
    tracks[ControllerTypes::randVel].add(0.0f, 3.0f);
    return source;
}

} // namespace

TEST(EmitterParticles, take_a_place_two_angles_and_a_speed_from_the_random_numbers_in_that_order) {
    TestScene test;
    const auto fountain = newRandomFountain();
    // The seed is arbitrary.
    auto emitter = test.makeNode<EmitterSceneNode>(*fountain->rootNode()->children().front(), VisualRandom(7));
    emitter->init();

    emitter->update(0.5f);

    VisualRandom random(7);
    const auto particles = particlesOf(*emitter);
    ASSERT_EQ(5u, particles.size());
    for (const auto &particle : particles) {
        const float x = random.nextFloat(-1.0f, 1.0f);
        const float y = random.nextFloat(-0.5f, 0.5f);
        const float a = random.nextFloat(-0.5f, 0.5f);
        const float b = random.nextFloat(-0.5f, 0.5f);
        const float speed = 2.0f + random.nextFloat(0.0f, 3.0f);
        const auto velocity = speed * glm::vec3(glm::sin(a), glm::sin(b), glm::cos(a) * glm::cos(b));
        EXPECT_LT(glm::distance(velocity, particle.velocity), 1e-5f);
        EXPECT_LT(glm::distance(glm::vec3(x, y, 0.0f) + 0.5f * velocity, particle.origin), 1e-5f);
    }
}

TEST(EmitterParticles, differ_between_emitters_but_not_by_which_is_updated_first_or_the_wind) {
    const auto fountain = newRandomFountain();
    const auto velocities = [&fountain](bool windyAndSecondFirst) {
        TestScene test;
        if (windyAndSecondFirst) {
            test.scene->setWind({.velocity = glm::vec3(2.0f, 0.0f, 0.0f)});
        }
        const std::array models {test.scene->newModel(fountain, ModelUsage::Placeable), test.scene->newModel(fountain, ModelUsage::Placeable)};
        const std::array emitters {models[0]->emitters().front(), models[1]->emitters().front()};
        emitters[windyAndSecondFirst ? 1 : 0]->update(0.5f);
        emitters[windyAndSecondFirst ? 0 : 1]->update(0.5f);
        std::array<std::vector<glm::vec3>, 2> seen;
        for (size_t i = 0; i < seen.size(); ++i) {
            std::ranges::transform(particlesOf(*emitters[i]), std::back_inserter(seen[i]), &SeenParticle::velocity);
        }
        return seen;
    };

    const auto seen = velocities(false);

    EXPECT_EQ(5u, seen[0].size());
    EXPECT_NE(seen[0], seen[1]);
    EXPECT_EQ(seen, velocities(true));
}

TEST(EmitterParticles, and_the_wind_leave_the_games_dice_alone) {
    TestScene test;
    const auto model = test.scene->newModel(newRandomFountain(5.0f), ModelUsage::Placeable);
    auto *fountain = model->emitters().front();
    BoltScene crooked(2.0f, 1.0f);

    EXPECT_TRUE(leavesDiceAlone([&]() { test.scene->setWind({.velocity = glm::vec3(2.0f, 0.0f, 0.0f)}); }));
    EXPECT_TRUE(leavesDiceAlone([&]() { fountain->update(0.5f); }));
    EXPECT_TRUE(leavesDiceAlone([&]() { crooked.scene->update(0.1f); }));
    EXPECT_FALSE(particlesOf(*fountain).empty());
    EXPECT_NE(0.0f, particlesOf(*crooked.bolt).front().origin.x);
}

// A model's nodes are updated before its animation, so the keys of a frame
// show on its particles in the next.
TEST(EmitterParticles, look_as_the_keys_of_the_frame_before_had_them) {
    auto clipRoot = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto clipEmitter = std::make_shared<ModelNode>(1, "emitter", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, clipRoot.get());
    clipEmitter->floatTracks()[ControllerTypes::alphaStart].add(0.0f, 0.25f);
    clipRoot->addChild(clipEmitter);
    auto clip = newClip("dim", 1.0f, 0.0f, "root", clipRoot, std::vector<Animation::Event>());
    for (float lifeExpectancy : {10.0f, -1.0f}) {
        SCOPED_TRACE(lifeExpectancy);
        EmitterScene fixture;
        auto emitter = fixture.build(newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, lifeExpectancy, 0.0f, {clip}), false);
        fixture.model->playAnimation("dim");

        fixture.scene->update(0.0f);
        EXPECT_FLOAT_EQ(1.0f, particlesOf(*emitter).front().alpha);
        fixture.scene->update(0.0f);
        EXPECT_FLOAT_EQ(0.25f, particlesOf(*emitter).front().alpha);
    }
}

TEST(EmitterParticles, stay_as_they_last_were_for_the_update_they_die_in) {
    EmitterScene fixture;
    auto source = newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, 1.0f);
    source->rootNode()->children().front()->floatTracks()[ControllerTypes::velocity].add(0.0f, 1.0f);
    auto emitter = fixture.build(source, false);
    fixture.scene->update(0.25f);
    const auto before = particlesOf(*emitter);
    ASSERT_EQ(1u, before.size());

    fixture.scene->update(1.0f);

    const auto dying = particlesOf(*emitter);
    ASSERT_EQ(1u, dying.size());
    EXPECT_EQ(1.0f, dying[0].lifetime);
    EXPECT_EQ(before[0].origin, dying[0].origin);
    EXPECT_EQ(before[0].alpha, dying[0].alpha);
    EXPECT_EQ(before[0].size, dying[0].size);
    fixture.scene->update(0.0f);
    EXPECT_TRUE(particlesOf(*emitter).empty());
}

// The model starts a Single emitter again after its nodes are updated, so the
// particle is drawn once at its start with the look it had at the end.
TEST(EmitterParticles, started_again_by_a_looping_clip_keep_their_look_until_the_next_update) {
    auto clip = newClip("default", 1.0f, 0.0f, "root", nullptr, std::vector<Animation::Event>());
    EmitterScene fixture;
    auto source = newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, 2.0f, 0.0f, {clip});
    source->rootNode()->children().front()->floatTracks()[ControllerTypes::velocity].add(0.0f, 1.0f);
    auto emitter = fixture.build(source, false);
    fixture.model->playAnimation("default", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    fixture.scene->update(0.5f);
    ASSERT_FLOAT_EQ(0.5f, particlesOf(*emitter).front().origin.z);

    // The clip comes round when the particle is 1.25 of its 2 seconds old, a
    // quarter of the way from the middle keys to the last.
    fixture.scene->update(0.75f);

    const auto again = particlesOf(*emitter);
    ASSERT_EQ(1u, again.size());
    EXPECT_EQ(0.0f, again[0].lifetime);
    EXPECT_EQ(0.0f, again[0].origin.z);
    EXPECT_FLOAT_EQ(0.375f, again[0].alpha);
    fixture.scene->update(0.0f);
    EXPECT_FLOAT_EQ(1.0f, particlesOf(*emitter).front().alpha);
}

// The clip comes round in an update that has already removed the dead
// particle, so the new one has not been updated when it is drawn.
TEST(EmitterParticles, started_again_by_a_looping_clip_once_dead_look_new_at_once) {
    auto clip = newClip("default", 1.0f, 0.0f, "root", nullptr, std::vector<Animation::Event>());
    EmitterScene fixture;
    auto emitter = fixture.build(newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, 0.5f, 0.0f, {clip}), false);
    fixture.model->playAnimation("default", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));

    for (const float dt : {0.25f, 0.25f, 0.25f}) {
        fixture.scene->update(dt);
    }
    ASSERT_TRUE(particlesOf(*emitter).empty());
    fixture.scene->update(0.5f);

    const auto particles = particlesOf(*emitter);
    ASSERT_EQ(1u, particles.size());
    EXPECT_EQ(0.0f, particles[0].lifetime);
    EXPECT_EQ(1.0f, particles[0].alpha);
    EXPECT_EQ(glm::vec3(1.0f, 0.0f, 0.0f), particles[0].color);
}

TEST(EmitterParticles, without_a_life_are_seen_once_as_they_start) {
    EmitterScene fixture;
    auto emitter = fixture.build(newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, 0.0f), false);

    fixture.scene->update(0.25f);

    const auto particles = particlesOf(*emitter);
    ASSERT_EQ(1u, particles.size());
    EXPECT_EQ(1.0f, particles[0].alpha);
    EXPECT_EQ(glm::vec3(1.0f, 0.0f, 0.0f), particles[0].color);
    fixture.scene->update(0.25f);
    EXPECT_TRUE(particlesOf(*emitter).empty());
}

// As the rings of the Star Map, whose symbols hang from them.
TEST(EmitterParticles, started_again_by_a_looping_clip_leave_the_emitters_under_theirs_alone) {
    auto clip = newClip("default", 1.0f, 0.0f, "root", nullptr, std::vector<Animation::Event>());
    EmitterScene fixture;
    auto source = newEmitterModel("ring", ModelNode::Emitter::UpdateMode::Single, 1.0f, 10.0f, 0.0f, {clip}, [](ModelNode &ring) {
        addEmitterNode(ring, 2, "symbol", ModelNode::Emitter::UpdateMode::Single, 10.0f);
    });
    auto emitter = fixture.build(source, false);
    const auto &symbol = static_cast<const EmitterSceneNode &>(*fixture.model->getNodeByName("symbol"));
    fixture.model->playAnimation("default", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));

    for (int i = 0; i < 5; ++i) {
        fixture.scene->update(0.5f);
    }

    EXPECT_EQ(1u, particlesOf(*emitter).size());
    EXPECT_EQ(1u, particlesOf(symbol).size());
    EXPECT_EQ(1u, countBelow(*emitter, SceneNodeType::Emitter)) << "it is still under its ring";
}

TEST(EmitterParticles, of_a_looping_single_emitter_with_a_node_under_it_start_again_once_dead) {
    EmitterScene fixture;
    auto source = newEmitterModel("ring", ModelNode::Emitter::UpdateMode::Single, 1.0f, 1.0f, 0.0f, {}, [](ModelNode &ring) {
        ring.emitter()->loop = true;
        makeNode(2, "child", true, &ring);
    });
    auto emitter = fixture.build(source, false);

    fixture.scene->update(0.75f);
    fixture.scene->update(0.75f);
    fixture.scene->update(0.25f);

    const auto particles = particlesOf(*emitter);
    ASSERT_EQ(1u, particles.size());
    EXPECT_EQ(0.25f, particles[0].lifetime);
}

TEST(EmitterParticles, are_kept_oldest_first_as_the_old_die) {
    EmitterScene fixture;
    auto emitter = fixture.build(newEmitterModel("fountain", ModelNode::Emitter::UpdateMode::Fountain, 10.0f, 0.35f), false);

    for (int i = 0; i < 12; ++i) {
        fixture.scene->update(0.125f);
    }

    std::vector<float> lifetimes;
    for (const auto &particle : particlesOf(*emitter)) {
        lifetimes.push_back(particle.lifetime);
    }
    ASSERT_GE(lifetimes.size(), 3u);
    EXPECT_TRUE(std::ranges::is_sorted(lifetimes, std::greater {}));
}

TEST(EmitterParticles, go_and_turn_with_their_emitter) {
    EmitterScene fixture;
    auto source = newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, 10.0f);
    source->rootNode()->children().front()->floatTracks()[ControllerTypes::velocity].add(0.0f, 1.0f);
    auto emitter = fixture.build(source, false);
    fixture.scene->update(1.0f);
    ASSERT_EQ(glm::vec3(0.0f, 0.0f, 1.0f), particlesOf(*emitter).front().origin);

    fixture.model->setLocalTransform(glm::translate(glm::vec3(1.0f, 2.0f, 3.0f)) * glm::mat4_cast(kBack));

    EXPECT_LT(glm::distance(glm::vec3(1.0f, 1.0f, 3.0f), particlesOf(*emitter).front().origin), 1e-5f);
}

TEST(EmitterParticles, of_an_emitter_under_another_are_updated_with_the_others) {
    EmitterScene fixture;
    auto source = newEmitterModel("ring", ModelNode::Emitter::UpdateMode::Single, 1.0f, 10.0f, 0.0f, {}, [](ModelNode &ring) {
        addEmitterNode(ring, 2, "symbol", ModelNode::Emitter::UpdateMode::Single, 10.0f);
    });
    auto emitter = fixture.build(source, false);
    const auto &symbol = static_cast<const EmitterSceneNode &>(*fixture.model->getNodeByName("symbol"));

    fixture.scene->update(0.25f);

    EXPECT_EQ(std::vector<float> {0.25f}, particleLifetimes(*emitter));
    EXPECT_EQ(std::vector<float> {0.25f}, particleLifetimes(symbol));
}

// The frame rate only says that there is an animation.
TEST(EmitterParticles, show_their_frames_over_their_life) {
    EmitterScene fixture;
    auto source = newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, 2.0f);
    source->rootNode()->children().front()->floatTracks()[ControllerTypes::fps].add(0.0f, 30.0f);
    auto emitter = fixture.build(source, false);

    // Of frames 0 to 10, a quarter of the way is 2.5, which is rounded up.
    fixture.scene->update(0.0f);
    EXPECT_EQ(0, particlesOf(*emitter).front().frame);
    fixture.scene->update(0.5f);
    EXPECT_EQ(3, particlesOf(*emitter).front().frame);
}

TEST(EmitterParticles, that_live_forever_keep_their_look_as_their_frames_run_over_and_over) {
    EmitterScene fixture;
    auto source = newEmitterModel("single", ModelNode::Emitter::UpdateMode::Single, 1.0f, -1.0f);
    auto &tracks = source->rootNode()->children().front()->floatTracks();
    // The frames, 0 to 10, take a second.
    tracks[ControllerTypes::fps].add(0.0f, 11.0f);
    // No time between the start look and the middle one, as on the symbols of the Star Map.
    tracks.erase(ControllerTypes::percentMid);
    tracks[ControllerTypes::percentMid].add(0.0f, 0.0f);
    auto emitter = fixture.build(source, false);

    for (const auto &[dt, frame] : {std::make_pair(0.25f, 3), std::make_pair(5.0f, 10), std::make_pair(5.0f, 0), std::make_pair(0.25f, 3)}) {
        fixture.scene->update(dt);
        const auto particles = particlesOf(*emitter);
        ASSERT_EQ(1u, particles.size());
        EXPECT_EQ(frame, particles[0].frame);
        EXPECT_EQ(1.0f, particles[0].alpha);
        EXPECT_EQ(glm::vec3(1.0f, 0.0f, 0.0f), particles[0].color);
        EXPECT_EQ(glm::vec2(1.0f), particles[0].size);
    }
}

namespace {

/**
 * A scene with one single emitter of the given blend, whose one particle is
 * keyed with the given colour and alpha for its whole life.
 */
struct ParticleDrawScene : EmitterScene {
    EmitterSceneNode *emitter {nullptr};

    ParticleDrawScene(ModelNode::Emitter::BlendMode blendMode, glm::vec3 color, float alpha,
                      ModelNode::Emitter::RenderMode renderMode = ModelNode::Emitter::RenderMode::Normal,
                      glm::quat orientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                      int classification = MdlClassification::other) {
        auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto emitterNode = addEmitterNode(*rootNode, 1, "emitter", ModelNode::Emitter::UpdateMode::Single, 1.0f, glm::vec3(0.0f), orientation);
        emitterNode->emitter()->renderMode = renderMode;
        emitterNode->emitter()->blendMode = blendMode;
        emitterNode->floatTracks()[ControllerTypes::alphaStart].add(0.0f, alpha);
        emitterNode->floatTracks()[ControllerTypes::alphaMid].add(0.0f, alpha);
        emitterNode->floatTracks()[ControllerTypes::alphaEnd].add(0.0f, alpha);
        emitterNode->vectorTracks()[ControllerTypes::colorStart].add(0.0f, color);
        emitterNode->vectorTracks()[ControllerTypes::colorMid].add(0.0f, color);
        emitterNode->vectorTracks()[ControllerTypes::colorEnd].add(0.0f, color);
        auto modelData = std::make_shared<Model>("particle_draw", classification, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        modelData->init();
        emitter = build(modelData, false);
        scene->update(0.0f);
    }

    ParticleDrawRecorder draw() { return drawOf(*emitter); }

    /** What the scene draws of it among its see-through things. */
    ParticleDrawRecorder drawScene() {
        // The model is kept in whatever its bounds.
        model->setCullingEnabled(false);
        scene->update(0.0f);
        ParticleDrawRecorder pass;
        scene->renderTransparent(pass);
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
        ParticleDrawScene fixture(blendMode, glm::vec3(1.0f), 1.0f);
        ASSERT_TRUE(fixture.emitter);

        auto pass = fixture.draw();

        ASSERT_TRUE(pass.drawn);
        EXPECT_EQ(additive, pass.additive);
    }
}

TEST(EmitterParticleDraw, a_colour_and_alpha_below_0_are_drawn_as_0) {
    // The Star Map's sun flares are keyed with an alpha of about -34.
    ParticleDrawScene fixture(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(-0.5f, 0.25f, -2.0f), -34.0f);
    ASSERT_TRUE(fixture.emitter);

    auto pass = fixture.draw();

    ASSERT_EQ(1, pass.particles.size());
    EXPECT_EQ(glm::vec4(0.0f, 0.25f, 0.0f, 0.0f), pass.particles[0].color);
}

TEST(EmitterParticleDraw, a_colour_and_alpha_above_1_are_drawn_as_1) {
    ParticleDrawScene fixture(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(1.5f, 0.75f, 3.0f), 2.0f);
    ASSERT_TRUE(fixture.emitter);

    auto pass = fixture.draw();

    ASSERT_EQ(1, pass.particles.size());
    EXPECT_EQ(glm::vec4(1.0f, 0.75f, 1.0f, 1.0f), pass.particles[0].color);
}

TEST(EmitterSceneNode, wind_carries_particles_of_emitters_it_affects) {
    TestScene test;
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    // The wind blows across the world, whichever way an emitter is turned.
    const auto left = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    addEmitterNode(*rootNode, 1, "windy", ModelNode::Emitter::UpdateMode::Single, 10.0f, glm::vec3(0.0f), left)->emitter()->affectedByWind = true;
    addEmitterNode(*rootNode, 2, "still", ModelNode::Emitter::UpdateMode::Single, 10.0f);
    auto model = std::make_shared<Model>("wind", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    auto sceneModel = test.scene->newModel(model, ModelUsage::Room);
    sceneModel->init();
    test.scene->addRoot(sceneModel);
    const auto particlePosition = [&sceneModel](const std::string &name) {
        return particlesOf(static_cast<const EmitterSceneNode &>(*sceneModel->getNodeByName(name))).front().origin;
    };

    test.scene->update(1.0f);
    EXPECT_FLOAT_EQ(0.0f, particlePosition("windy").x);

    WindProperties wind;
    wind.velocity = glm::vec3(2.0f, 0.0f, 0.0f);
    test.scene->setWind(wind);
    test.scene->update(1.0f);
    EXPECT_GT(particlePosition("windy").x, 0.0f);
    EXPECT_LT(particlePosition("windy").x, 2.0f);
    EXPECT_NEAR(0.0f, particlePosition("windy").y, 1e-5f);
    EXPECT_FLOAT_EQ(0.0f, particlePosition("still").x);
}

// An emitter that is not two-sided shows a quad from its front only, so the
// way a quad faces decides whether it is seen at all.
TEST(EmitterParticleDraw, a_quad_flat_across_the_emitters_z_axis_faces_the_way_the_axis_points) {
    // The axis points back, as a thruster's does.
    ParticleDrawScene fixture(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(1.0f), 1.0f,
                              ModelNode::Emitter::RenderMode::BillboardToLocalZ, kBack);
    ASSERT_TRUE(fixture.emitter);

    auto pass = fixture.draw();

    ASSERT_EQ(1, pass.particles.size());
    auto front = glm::cross(glm::vec3(pass.particles[0].right), glm::vec3(pass.particles[0].up));
    EXPECT_NEAR(0.0f, front.x, 1e-5f);
    EXPECT_NEAR(-1.0f, front.y, 1e-5f);
    EXPECT_NEAR(0.0f, front.z, 1e-5f);
}

TEST(EmitterParticleDraw, a_quad_flat_on_the_ground_faces_up) {
    ParticleDrawScene fixture(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(1.0f), 1.0f,
                              ModelNode::Emitter::RenderMode::BillboardToWorldZ, kBack);
    ASSERT_TRUE(fixture.emitter);

    auto pass = fixture.draw();

    ASSERT_EQ(1, pass.particles.size());
    auto front = glm::cross(glm::vec3(pass.particles[0].right), glm::vec3(pass.particles[0].up));
    EXPECT_EQ(glm::vec3(0.0f, 0.0f, 1.0f), front);
}

TEST(EmitterParticleDraw, a_quad_aligned_to_the_way_particles_go_stands_along_the_emitters_z_axis) {
    ParticleDrawScene fixture(ModelNode::Emitter::BlendMode::Lighten, glm::vec3(1.0f), 1.0f,
                              ModelNode::Emitter::RenderMode::AlignedToParticleDir, kBack);

    auto pass = fixture.draw();

    ASSERT_EQ(1, pass.particles.size());
    EXPECT_LT(glm::distance(glm::vec3(1.0f, 0.0f, 0.0f), pass.particles[0].right), 1e-5f);
    EXPECT_LT(glm::distance(glm::vec3(0.0f, -1.0f, 0.0f), pass.particles[0].up), 1e-5f);
}

TEST(EmitterParticleDraw, a_blurred_quad_is_stretched_the_way_it_goes_and_turned_to_the_camera) {
    EmitterScene fixture;
    auto source = newEmitterModel("blur", ModelNode::Emitter::UpdateMode::Single, 1.0f, 10.0f);
    auto &node = *source->rootNode()->children().front();
    node.emitter()->renderMode = ModelNode::Emitter::RenderMode::MotionBlur;
    node.floatTracks()[ControllerTypes::velocity].add(0.0f, 2.0f);
    node.floatTracks()[ControllerTypes::blurLength].add(0.0f, 4.0f);
    auto emitter = fixture.build(source, false);
    fixture.model->setLocalTransform(glm::translate(glm::vec3(3.0f, 0.0f, 0.0f)));
    fixture.scene->update(0.0f);

    const auto pass = fixture.drawOf(*emitter);

    ASSERT_EQ(1, pass.particles.size());
    const auto &quad = pass.particles[0];
    EXPECT_EQ(glm::vec3(3.0f, 0.0f, 0.0f), quad.position);
    EXPECT_EQ(glm::vec3(0.0f, 0.0f, 1.0f), quad.up);
    EXPECT_EQ(glm::vec3(0.0f, -1.0f, 0.0f), quad.right);
    // A metre across, and longer by what it goes in a quarter of a second, times the blur.
    EXPECT_EQ(glm::vec2(1.0f, 3.0f), quad.size);
}

TEST(EmitterParticleDraw, takes_its_frames_and_the_sides_it_is_seen_from_as_the_emitter_has_them) {
    EmitterScene fixture;
    auto source = newEmitterModel("frames", ModelNode::Emitter::UpdateMode::Single, 1.0f, 10.0f);
    auto &node = *source->rootNode()->children().front();
    auto &data = *node.emitter();
    data.gridSize = glm::ivec2(4, 2);
    node.floatTracks().erase(ControllerTypes::frameStart);
    node.floatTracks()[ControllerTypes::frameStart].add(0.0f, 5.0f);
    auto emitter = fixture.build(source, false);
    fixture.scene->update(0.0f);

    const auto pass = fixture.drawOf(*emitter);
    EXPECT_EQ(glm::ivec2(4, 2), pass.gridSize);
    ASSERT_EQ(1, pass.particles.size());
    EXPECT_EQ(5, pass.particles[0].frame);

    EXPECT_EQ(FaceCullMode::Back, pass.faceCulling);
    data.twosided = true;
    EXPECT_EQ(FaceCullMode::None, fixture.drawOf(*emitter).faceCulling);
    // A blurred quad faces the camera with either side.
    data.twosided = false;
    data.renderMode = ModelNode::Emitter::RenderMode::MotionBlur;
    EXPECT_EQ(FaceCullMode::None, fixture.drawOf(*emitter).faceCulling);
}

// The heat behind a swoop bike's engines and the ring of a Force Push are
// distortion models. Their textures steer the bending and are not pictures.
TEST(EmitterParticleDraw, a_distortion_models_particles_are_not_drawn_as_sprites) {
    auto drawn = [](int classification) {
        ParticleDrawScene fixture(ModelNode::Emitter::BlendMode::PunchThrough, glm::vec3(1.0f), 1.0f,
                                  ModelNode::Emitter::RenderMode::Normal, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), classification);
        return fixture.drawScene().drawn;
    };
    EXPECT_TRUE(drawn(MdlClassification::effect));
    EXPECT_FALSE(drawn(MdlClassification::distortion));
}
