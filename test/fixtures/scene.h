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

#pragma once

#include <gmock/gmock.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/scene/animeventlistener.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/grassproperties.h"
#include "reone/scene/render/pass.h"
#include "reone/scene/render/pipeline.h"

#include "audio.h"
#include "graphics.h"
#include "resource.h"

namespace reone {

namespace scene {

class MockSceneGraph : public ISceneGraph, boost::noncopyable {
public:
    MockSceneGraph();
    ~MockSceneGraph() override;

    MOCK_METHOD(void, update, (float dt), (override));
    MOCK_METHOD(void, update, (float dt, std::optional<float> rootsDt), (override));
    MOCK_METHOD(void, queueAnimationEvent, (ModelSceneNode & model, const std::string &name), (override));
    MOCK_METHOD(graphics::Texture &, render, (const glm::ivec2 &dim), (override));

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(void, forget, (const SceneNode &leaving), (override));
    MOCK_METHOD(graphics::VisualRandom, newRandom, (), (override));

    MOCK_METHOD(void, setSpeedBlur, (bool enabled), (override));
    MOCK_METHOD(void, setSpeedBlurRatio, (float ratio), (override));
    MOCK_METHOD(bool, isSpeedBlurEnabled, (), (const override));
    MOCK_METHOD(void, setVideoEffect, (std::optional<VideoEffect>), (override));
    MOCK_METHOD(bool, isForceSightEnabled, (), (const override));
    MOCK_METHOD(void, clearForceSight, (), (override));
    MOCK_METHOD(float, forceSightPulse, (), (const override));
    MOCK_METHOD(double, textureTime, (), (const override));

    MOCK_METHOD(void, addRoot, (std::shared_ptr<ModelSceneNode>), (override));
    MOCK_METHOD(void, addRoot, (std::shared_ptr<WalkmeshSceneNode>), (override));
    MOCK_METHOD(void, addRoot, (std::shared_ptr<TriggerSceneNode>), (override));
    MOCK_METHOD(void, addRoot, (std::shared_ptr<GrassSceneNode>), (override));
    MOCK_METHOD(void, addRoot, (std::shared_ptr<SoundSceneNode>), (override));

    MOCK_METHOD(void, removeRoot, (ModelSceneNode &), (override));
    MOCK_METHOD(void, removeRoot, (WalkmeshSceneNode &), (override));
    MOCK_METHOD(void, removeRoot, (TriggerSceneNode &), (override));
    MOCK_METHOD(void, removeRoot, (GrassSceneNode &), (override));
    MOCK_METHOD(void, removeRoot, (SoundSceneNode &), (override));
    MOCK_METHOD(void, forEachModelRoot, (const std::function<void(const ModelSceneNode &)> &), (const, override));

    MOCK_METHOD(bool, testLineOfSight, (const glm::vec3 &, const glm::vec3 &, Collision &), (const override));
    MOCK_METHOD(uint32_t, walkmeshRevision, (), (const override));
    MOCK_METHOD(bool, testSceneHit, (const glm::vec3 &, const glm::vec3 &, const std::vector<const IUser *> &, const std::string &, Collision &), (const override));
    MOCK_METHOD(bool, testWalk, (const glm::vec3 &, const glm::vec3 &, const IUser *, Collision &), (const override));
    MOCK_METHOD(bool, testWalkExcluding, (const glm::vec3 &, const glm::vec3 &, const std::vector<const IUser *> &, Collision &), (const override));
    MOCK_METHOD(bool, testCameraLine, (const glm::vec3 &, const glm::vec3 &, Collision &), (const override));
    MOCK_METHOD(std::optional<glm::vec3>, findDrawnRoomPoint, (const glm::vec3 &, const glm::vec3 &), (const override));
    MOCK_METHOD(std::shared_ptr<WalkmeshSceneNode>, findRoomWalkmesh, (const glm::vec3 &), (const override));
    MOCK_METHOD(std::optional<RoomFace>, findRoomFace, (const WalkmeshSceneNode &, const glm::vec3 &, RoomFaceProbe), (const override));
    MOCK_METHOD(bool, testRoomWalk, (const glm::vec3 &, const glm::vec3 &, float, float, std::optional<int>, std::vector<float> &, Collision &), (const override));
    MOCK_METHOD(bool, hasStackedFloors, (), (const override));
    MOCK_METHOD(RoomWalkEnd, walkRooms, (const glm::vec3 &, const glm::vec3 &, std::optional<int>, bool, std::vector<RoomStretch> &, Collision &), (const override));

    MOCK_METHOD(ModelSceneNode *, pickModelAt, (int, int, IUser *), (const override));
    MOCK_METHOD(std::optional<std::reference_wrapper<ModelSceneNode>>, pickModelRay, (const glm::vec3 &, const glm::vec3 &), (const override));

    MOCK_METHOD(const std::string &, name, (), (const override));
    MOCK_METHOD(std::optional<std::reference_wrapper<CameraSceneNode>>, camera, (), (override));

    MOCK_METHOD(void, setAmbientLightColor, (glm::vec3), (override));
    MOCK_METHOD(void, setFog, (FogProperties fog), (override));
    MOCK_METHOD(void, setWind, (WindProperties), (override));
    MOCK_METHOD(void, setBlendedModelOrder, (BlendedModelOrder), (override));
    MOCK_METHOD(glm::vec3, windAt, (const glm::vec3 &), (const override));

    MOCK_METHOD(void, setWalkableSurfaces, (std::set<uint32_t>), (override));
    MOCK_METHOD(void, setWalkcheckSurfaces, (std::set<uint32_t>), (override));
    MOCK_METHOD(void, setRoomWalkmeshes, (std::vector<std::shared_ptr<WalkmeshSceneNode>>), (override));
    MOCK_METHOD(void, setRoomTest, (std::weak_ptr<const RoomTest>), (override));
    MOCK_METHOD(void, setLineOfSightSurfaces, (std::set<uint32_t>), (override));
    MOCK_METHOD(void, setCameraSurfaces, (std::set<uint32_t>), (override));

    MOCK_METHOD(void, setActiveCamera, (std::shared_ptr<CameraSceneNode>), (override));

    MOCK_METHOD(void, setRenderAABB, (bool), (override));
    MOCK_METHOD(void, setRenderWalkmeshes, (bool), (override));
    MOCK_METHOD(void, setRenderTriggers, (bool), (override));

    MOCK_METHOD(std::shared_ptr<CameraSceneNode>, newCamera, (), (override));
    MOCK_METHOD(std::shared_ptr<ModelSceneNode>, newModel, (std::shared_ptr<graphics::Model>, ModelUsage), (override));
    MOCK_METHOD(std::shared_ptr<WalkmeshSceneNode>, newWalkmesh, (std::shared_ptr<graphics::Walkmesh> walkmesh), (override));
    MOCK_METHOD(std::shared_ptr<TriggerSceneNode>, newTrigger, (std::vector<glm::vec3> geometry), (override));
    MOCK_METHOD(std::shared_ptr<SoundSceneNode>, newSound, (), (override));
    MOCK_METHOD(std::shared_ptr<GrassSceneNode>, newGrass, (GrassProperties properties, graphics::ModelNode &aabbNode, const glm::mat4 &place), (override));

    MOCK_METHOD(std::shared_ptr<graphics::Camera>, camera, (), (const override));
    MOCK_METHOD(const glm::vec3 &, ambientLightColor, (), (const override));

    MOCK_METHOD(bool, isFogEnabled, (), (const override));

    MOCK_METHOD(float, fogNear, (), (const override));
    MOCK_METHOD(float, fogFar, (), (const override));
    MOCK_METHOD(const glm::vec3 &, fogColor, (), (const override));

    MOCK_METHOD(bool, hasShadowLight, (), (const override));
    MOCK_METHOD(bool, isShadowLightDirectional, (), (const override));

    MOCK_METHOD(glm::vec3, shadowLightPosition, (), (const override));
    MOCK_METHOD(float, shadowStrength, (), (const override));
    MOCK_METHOD(float, shadowRadius, (), (const override));
};

/** Adds an emitter to \p parent whose particles are born as \p updateMode says and live for \p lifeExpectancy seconds. */
std::shared_ptr<graphics::ModelNode> addEmitterNode(graphics::ModelNode &parent,
                                                    uint16_t number,
                                                    const std::string &name,
                                                    graphics::ModelNode::Emitter::UpdateMode updateMode,
                                                    float lifeExpectancy,
                                                    const glm::vec3 &position = glm::vec3(0.0f),
                                                    const glm::quat &orientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));

/**
 * Adds a square across the plane x = 0 of the node, |y| and |z| up to 0.5,
 * facing -x, kept on the CPU only, for a line to meet.
 */
std::shared_ptr<graphics::ModelNode> addSquareNode(graphics::ModelNode &parent, uint16_t number, const std::string &name = "square");

/** Where a node of a model stands on its parent. */
struct Stance {
    glm::vec3 place {0.0f};
    glm::quat turn {1.0f, 0.0f, 0.0f, 0.0f};
    float size {1.0f};

    glm::mat4 transform() const { return glm::translate(place) * glm::mat4_cast(turn) * glm::scale(glm::vec3(size)); }
};

/** A clip that holds nodes of a model in a stance each: one at its root, and each of the rest below the one before it. */
std::shared_ptr<graphics::Animation> makeStanceClip(const std::string &name, const std::vector<std::pair<const graphics::ModelNode *, Stance>> &chain);

/** How many degrees to the left of north something at a transform faces, along its Y axis. */
float degreesFaced(const glm::mat4 &transform);

/** Expects two transforms to be the same but for rounding. */
void expectAt(const glm::mat4 &expected, const glm::mat4 &actual, const std::string &what = "");

/** Has a clip hold a node of a model in a stance from now on, in place of what the model played. */
void holdNode(ModelSceneNode &model, const std::string &name, const Stance &stance);

/** Whether \p block takes none of the random numbers that the game rolls by. */
bool leavesDiceAlone(const std::function<void()> &block);

/** Keeps the names of the events it hears. */
class EventRecorder : public IAnimationEventListener {
public:
    std::vector<std::string> names;

    void onEventSignalled(const std::string &name) override { names.push_back(name); }
};

/** A render pass that draws nothing, for a test to override what it looks at. */
class NullRenderPass : public IRenderPass {
public:
    void draw(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawSkinned(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::mat4> &) override {}
    void drawDangly(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::vec4> &) override {}
    void drawSaber(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawBillboard(graphics::Texture &, const glm::vec4 &, const glm::mat4 &, const glm::mat4 &, std::optional<float>) override {}
    void drawParticles(const graphics::ParticleLook &, const std::vector<graphics::ParticleInstance> &) override {}
    void drawProjectedBeam(graphics::Mesh &, const glm::mat4 &, const glm::mat4 &, const glm::vec4 &) override {}
    void drawGrass(const graphics::GrassLook &, const std::vector<graphics::GrassInstance> &) override {}
    void drawAABB(const std::vector<glm::vec4> &) override {}
    void drawImage(graphics::Texture &, const glm::ivec2 &, const glm::ivec2 &, glm::vec4, glm::mat3x4, ImageAlphaMode, int) override {}
    void drawQuad(const glm::ivec2 &, const glm::ivec2 &, glm::vec4) override {}
    void drawImages(graphics::Texture *, const std::vector<graphics::ImageQuad> &, glm::vec4, ImageAlphaMode, int) override {}
};

class MockSceneGraphs : public ISceneGraphs, boost::noncopyable {
public:
    MockSceneGraphs();
    ~MockSceneGraphs() override;

    MOCK_METHOD(void, reserve, (std::string name), (override));
    MOCK_METHOD(void, remove, (const std::string &name), (override));
    MOCK_METHOD(ISceneGraph &, get, (const std::string &name), (override));
    MOCK_METHOD(std::set<std::string>, sceneNames, (), (const override));
    MOCK_METHOD(void, setBlendedModelOrder, (BlendedModelOrder), (override));
};

class MockRenderPipeline : public IRenderPipeline, boost::noncopyable {
public:
    MockRenderPipeline();
    ~MockRenderPipeline() override;

    MOCK_METHOD(void, init, (), (override));

    MOCK_METHOD(void, reset, (), (override));
    MOCK_METHOD(void, inRenderPass, (RenderPassName, std::function<void(IRenderPass &)>), (override));

    MOCK_METHOD(graphics::Texture &, render, (const FrameEffects &), (override));
};

class MockRenderPipelineFactory : public IRenderPipelineFactory, boost::noncopyable {
public:
    MockRenderPipelineFactory();
    ~MockRenderPipelineFactory() override;

    MOCK_METHOD(std::unique_ptr<IRenderPipeline>, create, (RendererType, glm::ivec2), (override));
};

class TestSceneModule : boost::noncopyable {
public:
    void init() {
        _graphs = std::make_unique<MockSceneGraphs>();
        _renderPipelineFactory = std::make_unique<MockRenderPipelineFactory>();

        _services = std::make_unique<SceneServices>(*_graphs, *_renderPipelineFactory);
    }

    MockSceneGraphs &graphs() {
        return *_graphs;
    }

    MockRenderPipelineFactory &renderPipelineFactory() {
        return *_renderPipelineFactory;
    }

    SceneServices &services() {
        return *_services;
    }

private:
    std::unique_ptr<MockSceneGraphs> _graphs;
    std::unique_ptr<MockRenderPipelineFactory> _renderPipelineFactory;

    std::unique_ptr<SceneServices> _services;
};

/** A character's model with a node for each of \p hooks, a name and a place, on its root. */
inline std::shared_ptr<graphics::Model> makeHookedModel(std::string name, const std::vector<std::pair<std::string, glm::vec3>> &hooks) {
    const glm::quat unrotated(1.0f, 0.0f, 0.0f, 0.0f);
    auto root = std::make_shared<graphics::ModelNode>(0, "root", glm::vec3(0.0f), unrotated, true, nullptr);
    for (size_t i = 0; i < hooks.size(); ++i) {
        root->addChild(std::make_shared<graphics::ModelNode>(static_cast<uint16_t>(1 + i), hooks[i].first, hooks[i].second, unrotated, true, root.get()));
    }
    return std::make_shared<graphics::Model>(std::move(name), graphics::MdlClassification::character, std::move(root),
                                             std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f);
}

/** The models that stand in a scene on their own. */
inline std::vector<const ModelSceneNode *> standingModels(const ISceneGraph &scene) {
    std::vector<const ModelSceneNode *> models;
    scene.forEachModelRoot([&models](const ModelSceneNode &model) { models.push_back(&model); });
    return models;
}

/** A node of a model by its name, as the model is posed when it is asked. */
class NamedNode {
public:
    NamedNode(const ModelSceneNode &model, const std::string &name) :
        _model(model),
        _node(model.model().getNodeByName(name)) {
    }

    explicit operator bool() const { return _node != nullptr; }

    glm::mat4 localTransform() const { return _model.nodeTransformOnParent(_node->index()); }
    /** Whether the part at the node is shown, as far as the model's nodes go. */
    bool isShown() const;

private:
    const ModelSceneNode &_model;
    std::shared_ptr<graphics::ModelNode> _node;
};

/** The models that hang from a model, but not those that hang from them. */
std::vector<const ModelSceneNode *> hungModels(const ModelSceneNode &model);

/** A scene graph over mocked graphics, audio and resources, for a test of what is in a scene. */
struct TestScene : boost::noncopyable {
    graphics::GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    graphics::TestGraphicsModule graphicsModule;
    audio::TestAudioModule audioModule;
    resource::TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;

    TestScene() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    }

    /** Has the scene seen from \p place along -z, as far as a hundred units. */
    void seeFrom(const glm::vec3 &place = glm::vec3(0.0f)) {
        auto camera = scene->newCamera();
        camera->setPerspectiveProjection(1.0f, 1.0f, 0.1f, 100.0f);
        camera->setLocalTransform(glm::translate(place));
        scene->setActiveCamera(std::move(camera));
    }

    /** Adds a white light at \p position that casts shadows and reaches a kilometre. */
    std::shared_ptr<ModelSceneNode> addShadowLight(const glm::vec3 &position) {
        auto light = std::make_shared<graphics::ModelNode::Light>();
        light->shadow = true;
        auto root = std::make_shared<graphics::ModelNode>(0, "light", position, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        root->setLight(light);
        root->floatTracks()[graphics::ControllerTypes::radius].add(0.0f, 1000.0f);
        root->vectorTracks()[graphics::ControllerTypes::color].add(0.0f, glm::vec3(1.0f));
        auto model = std::make_shared<graphics::Model>("light", 0, root, std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f);
        auto node = scene->newModel(model, ModelUsage::Room);
        scene->addRoot(node);
        return node;
    }

    /** Makes a node of this scene without its init. */
    template <class Node, class... Args>
    std::shared_ptr<Node> makeNode(Args &&...args) {
        return std::make_shared<Node>(std::forward<Args>(args)..., *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
    }
};

} // namespace scene

} // namespace reone
