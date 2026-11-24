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

#include "reone/scene/graph.h"

#include <algorithm>

#include "reone/audio/context.h"
#include "reone/audio/di/services.h"
#include "reone/audio/source.h"
#include "reone/graphics/camera/perspective.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/uniforms.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/collision.h"
#include "reone/scene/drawdebug.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/grass.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/particle.h"
#include "reone/scene/node/sound.h"
#include "reone/scene/node/trigger.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/scene/render/pipeline.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/randomutil.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

static constexpr int kMaxFlareLights = 4;

static constexpr float kShadowFadeSpeed = 2.0f;

static constexpr float kLightRadiusBias = 64.0f;
static constexpr float kMinShadowLightColor = 0.1f;

static constexpr float kPointLightShadowsFOV = glm::radians(90.0f);
static constexpr float kPointLightShadowsNearPlane = 0.25f;
static constexpr float kPointLightShadowsFarPlane = 2500.0f;

static const std::vector<float> g_shadowCascadeDivisors {
    0.005f,
    0.015f,
    0.045f,
    0.135f};

void SceneGraph::clear() {
    _modelRoots.clear();
    _walkmeshRoots.clear();
    _triggerRoots.clear();
    // A sound leaves the scene silent.
    for (auto &root : _soundRoots) {
        root->stopSound();
    }
    _soundRoots.clear();
    _grassRoots.clear();
    _roomWalkmeshes.clear();
    _floorStacking.reset();
    _roomTest.reset();
    _activeLights.clear();
    // An emptied scene has no fog or wind, and the frame is black where
    // nothing is drawn until the next area sets its fog.
    setFog(FogProperties());
    setWind(WindProperties());

    // Clear nodes by type: opaque, transparent, blended, shell, etc.
    refresh();
    // These also point into the scene, and update() rebuilds them only once a
    // camera is active.
    _transparentLeafs.clear();
    _flareLights.clear();
    _shadowLight = nullptr;
    _shadowActive = false;
    _shadowStrength = 0.0f;
}

void SceneGraph::releaseUnheldNodes() {
    // Nodes point to one another only by pointer, so the graph cannot tell a
    // node another needs from one nothing needs. It lets nodes go a group at
    // a time instead: nodes joined by any pointer form a group, and a group
    // goes only when nothing outside the graph holds any node of it.
    std::unordered_map<const SceneNode *, size_t> indices;
    indices.reserve(_nodes.size());
    for (auto &node : _nodes) {
        indices.emplace(node.get(), indices.size());
    }
    std::vector<size_t> groups(indices.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        groups[i] = i;
    }
    auto groupOf = [&groups](size_t i) {
        while (groups[i] != i) {
            groups[i] = groups[groups[i]];
            i = groups[i];
        }
        return i;
    };
    std::vector<bool> held(indices.size(), false);
    // A pointer is only looked up, never followed: it may name a node of
    // another graph, or one already gone, and either keeps the group.
    auto join = [&](size_t index, const SceneNode *other) {
        if (!other) {
            return;
        }
        auto it = indices.find(other);
        if (it == indices.end()) {
            held[index] = true;
            return;
        }
        groups[groupOf(index)] = groupOf(it->second);
    };
    auto keep = [&](const SceneNode *node) {
        if (auto it = indices.find(node); it != indices.end()) {
            held[it->second] = true;
        }
    };
    size_t index = 0;
    for (auto &node : _nodes) {
        if (node.use_count() > 1) {
            held[index] = true;
        }
        join(index, node->parent());
        for (auto *child : node->children()) {
            join(index, child);
        }
        switch (node->type()) {
        case SceneNodeType::Model:
            static_cast<const ModelSceneNode &>(*node).forEachLinkedNode([&](const SceneNode *linked) {
                join(index, linked);
            });
            break;
        case SceneNodeType::Mesh: {
            auto &mesh = static_cast<const MeshSceneNode &>(*node);
            join(index, &mesh.model());
            join(index, mesh.projectedBeamTarget());
            break;
        }
        case SceneNodeType::Light:
            join(index, &static_cast<const LightSceneNode &>(*node).model());
            break;
        default:
            break;
        }
        if (auto maker = _makers.find(node.get()); maker != _makers.end()) {
            join(index, maker->second);
        }
        ++index;
    }
    // What the graph itself still points to stays. After clear, that is at
    // most the camera.
    keep(_activeCamera);
    keep(_shadowLight);
    for (auto *light : _flareLights) {
        keep(light);
    }
    for (auto *light : _activeLights) {
        keep(light);
    }
    for (auto *light : _lights) {
        keep(light);
    }
    for (auto *emitter : _emitters) {
        keep(emitter);
    }
    for (auto *meshes : {&_opaqueMeshes, &_transparentMeshes, &_blendedDepthMeshes, &_orderedBlendedMeshes, &_shellMeshes, &_shadowMeshes}) {
        for (auto *mesh : *meshes) {
            keep(mesh);
        }
    }
    for (auto &[parent, children] : _transparentLeafs) {
        keep(parent);
        for (auto *child : children) {
            keep(child);
        }
    }
    std::vector<bool> groupHeld(held.size(), false);
    for (size_t i = 0; i < held.size(); ++i) {
        if (held[i]) {
            groupHeld[groupOf(i)] = true;
        }
    }
    index = 0;
    for (auto it = _nodes.begin(); it != _nodes.end(); ++index) {
        if (groupHeld[groupOf(index)]) {
            ++it;
            continue;
        }
        _makers.erase(it->get());
        it = _nodes.erase(it);
    }
}

void SceneGraph::forEachModelRoot(const std::function<void(const ModelSceneNode &)> &visit) const {
    for (const auto &root : _modelRoots) {
        visit(*root);
    }
}

void SceneGraph::addRoot(std::shared_ptr<ModelSceneNode> node) {
    _modelRoots.push_back(std::move(node));
}

void SceneGraph::addRoot(std::shared_ptr<WalkmeshSceneNode> node) {
    _walkmeshRoots.push_back(std::move(node));
}

void SceneGraph::addRoot(std::shared_ptr<TriggerSceneNode> node) {
    _triggerRoots.push_back(std::move(node));
}

void SceneGraph::addRoot(std::shared_ptr<GrassSceneNode> node) {
    _grassRoots.push_back(std::move(node));
}

void SceneGraph::addRoot(std::shared_ptr<SoundSceneNode> node) {
    _soundRoots.push_back(std::move(node));
}

void SceneGraph::removeRoot(ModelSceneNode &node) {
    for (auto it = _activeLights.begin(); it != _activeLights.end();) {
        if (&(*it)->model() == &node) {
            it = _activeLights.erase(it);
        } else {
            ++it;
        }
    }
    auto it = std::remove_if(
        _modelRoots.begin(),
        _modelRoots.end(),
        [&node](auto &root) { return root.get() == &node; });
    _modelRoots.erase(it, _modelRoots.end());
}

void SceneGraph::removeRoot(WalkmeshSceneNode &node) {
    auto it = std::remove_if(
        _walkmeshRoots.begin(),
        _walkmeshRoots.end(),
        [&node](auto &root) { return root.get() == &node; });
    _walkmeshRoots.erase(it, _walkmeshRoots.end());
}

void SceneGraph::removeRoot(TriggerSceneNode &node) {
    auto it = std::remove_if(
        _triggerRoots.begin(),
        _triggerRoots.end(),
        [&node](auto &root) { return root.get() == &node; });
    _triggerRoots.erase(it, _triggerRoots.end());
}

void SceneGraph::removeRoot(GrassSceneNode &node) {
    auto it = std::remove_if(
        _grassRoots.begin(),
        _grassRoots.end(),
        [&node](auto &root) { return root.get() == &node; });
    _grassRoots.erase(it, _grassRoots.end());
}

void SceneGraph::removeRoot(SoundSceneNode &node) {
    node.stopSound();
    auto it = std::remove_if(
        _soundRoots.begin(),
        _soundRoots.end(),
        [&node](auto &root) { return root.get() == &node; });
    _soundRoots.erase(it, _soundRoots.end());
}

static constexpr float kForceSightPulsePeriod = 2.048f;
/** Seconds each gust of wind lasts. */
static constexpr float kGustDuration = 2.0f;

void SceneGraph::update(float dt, std::optional<float> rootsDt) {
    R_PROFILE_ZONE("SceneGraph::update");
    updateWalkmeshRevision();
    _forceSightPhase = std::fmod(_forceSightPhase + dt, kForceSightPulsePeriod);
    _textureTime += dt;
    if (rootsDt) {
        updateWind(*rootsDt);
        for (auto &root : _modelRoots) {
            root->update(*rootsDt);
        }
        updateGrass(*rootsDt);
        for (auto &root : _soundRoots) {
            root->update(*rootsDt);
        }
    }
    if (!_activeCamera) {
        return;
    }
    cullRoots();
    cullGrass();
    refresh();
    updateLighting();
    updateShadowLight(dt);
    updateFlareLights();
    updateSounds();
    prepareTransparentLeafs();
}

void SceneGraph::updateGrass(float dt) {
    R_PROFILE_ZONE("SceneGraph::updateGrass");
    // Grass is kept round the camera only while the option shows it; it
    // grows back where the camera is once the option is turned on again.
    if (!_graphicsOpt.grass) {
        return;
    }
    for (auto &root : _grassRoots) {
        root->update(dt);
    }
}

void SceneGraph::setWind(WindProperties wind) {
    _wind = std::move(wind);
    _gustTime = 0.0f;
    if (_wind.velocity != glm::vec3(0.0f)) {
        for (auto &field : _windFields) {
            field = randomWindField();
        }
    }
}

// Nearby squares have more of their strength in common than far ones.
SceneGraph::WindField SceneGraph::randomWindField() {
    static constexpr std::array<std::pair<int, float>, 5> kLayers {{{4, 0.5f}, {2, 0.25f}, {1, 0.125f}, {1, 0.0625f}, {1, 0.03125f}}};
    WindField field {};
    for (const auto &[size, strength] : kLayers) {
        for (int x = 0; x < kNumWindCells; x += size) {
            for (int y = 0; y < kNumWindCells; y += size) {
                const float value = randomFloat(0.0f, strength);
                for (int i = x; i < x + size; ++i) {
                    for (int j = y; j < y + size; ++j) {
                        field[i][j] += value;
                    }
                }
            }
        }
    }
    return field;
}

void SceneGraph::updateWind(float dt) {
    if (_wind.velocity == glm::vec3(0.0f)) {
        return;
    }
    _gustTime += dt;
    if (_gustTime < kGustDuration) {
        return;
    }
    // The wind passes on to a new field; after more than one gust, the field
    // it passes from is new too.
    _windFields[0] = _gustTime < 2.0f * kGustDuration ? _windFields[1] : randomWindField();
    _windFields[1] = randomWindField();
    _gustTime = std::fmod(_gustTime, kGustDuration);
}

glm::vec3 SceneGraph::windAt(const glm::vec3 &position) const {
    if (_wind.velocity == glm::vec3(0.0f)) {
        return glm::vec3(0.0f);
    }
    const int x = windCell(position.x);
    const int y = windCell(position.y);
    const float gust = _gustTime / kGustDuration;
    const float strength = glm::mix(_windFields[0][x][y], _windFields[1][x][y], gust);
    const float tilt = glm::mix(_windFields[0][y][x], _windFields[1][y][x], gust);
    const float yaw = _wind.yawDeviation * (2.0f * strength - 1.0f);
    const float pitch = _wind.pitchDeviation * (2.0f * tilt - 1.0f);
    const auto turn = glm::angleAxis(yaw, glm::vec3(0.0f, 0.0f, 1.0f)) * glm::angleAxis(pitch, glm::vec3(1.0f, 0.0f, 0.0f));
    return turn * (strength * _wind.velocity);
}

// The glow pulses between half and full strength.
float SceneGraph::forceSightPulse() const {
    return 0.75f + 0.25f * std::sin(glm::two_pi<float>() * _forceSightPhase / kForceSightPulsePeriod);
}

void SceneGraph::cullRoots() {
    R_PROFILE_ZONE("SceneGraph::cullRoots");
    const auto roomTest = _roomTest.lock();
    for (auto &root : _modelRoots) {
        if (!root->isEnabled() || !root->isRendered() || (roomTest && root->usage() != ModelUsage::Room && !roomTest->model(*root))) {
            root->setCulled(true);
            continue;
        }

        if (!root->isCullingEnabled()) {
            root->setCulled(false);
            continue; // disable distance and frustum culling
        }

        float distanceToCamera = root->getSquareDistanceTo(*_activeCamera);
        float drawDistance = root->drawDistance() * root->drawDistance();

        bool culled = (distanceToCamera > drawDistance) || (!_activeCamera->isInFrustum(*root));
        root->setCulled(culled);
    }
}

void SceneGraph::cullGrass() {
    R_PROFILE_ZONE("SceneGraph::cullGrass");
    // The grass option decides each frame whether grass is drawn.
    for (auto &root : _grassRoots) {
        root->setCulled(!_graphicsOpt.grass || !root->isEnabled());
        if (!root->isCulled()) {
            root->cullClusters(*_activeCamera->camera());
        }
    }
}

void SceneGraph::updateWalkmeshRevision() {
    size_t signature = 0;
    for (const auto &root : _walkmeshRoots) {
        boost::hash_combine(signature, root.get());
        boost::hash_combine(signature, &root->walkmesh());
        boost::hash_combine(signature, root->isEnabled());
        const glm::mat4 &transform = root->absoluteTransform();
        for (int column = 0; column < 4; ++column) {
            for (int row = 0; row < 4; ++row) {
                boost::hash_combine(signature, transform[column][row]);
            }
        }
    }
    if (signature != _walkmeshSignature) {
        _walkmeshSignature = signature;
        ++_walkmeshRevision;
    }
}

// How far a light reaches is measured across the ground, whatever its height.
static bool isWithinReach(float groundDistance2, float reach) {
    return groundDistance2 < reach * reach;
}

void SceneGraph::updateLighting() {
    R_PROFILE_ZONE("SceneGraph::updateLighting");
    // Find closest lights and create a lookup
    auto closestLights = computeClosestLights(kMaxLights, true, [](auto &light, float groundDistance2) {
        return isWithinReach(groundDistance2, light.radius() + kLightRadiusBias);
    });
    std::set<LightSceneNode *> lookup;
    for (auto &light : closestLights) {
        lookup.insert(light);
    }
    // De-activate active lights, unless found in a lookup. Active lights are removed from the lookup
    for (auto &light : _activeLights) {
        if (lookup.count(light) == 0) {
            light->setActive(false);
        } else {
            lookup.erase(light);
        }
    }
    // Remove active lights that are inactive and completely faded
    for (auto it = _activeLights.begin(); it != _activeLights.end();) {
        auto light = *it;
        if ((!light->isActive() && light->strength() == 0.0f) || (!light->model().isEnabled())) {
            it = _activeLights.erase(it);
        } else {
            ++it;
        }
    }
    // Add the closest lights not yet in the list, in the order they rank, so a
    // scene is lit the same way wherever its lights are in memory.
    for (auto &light : closestLights) {
        if (lookup.erase(light) == 0) {
            continue;
        }
        if (_activeLights.size() >= kMaxLights) {
            return;
        }
        light->setActive(true);
        _activeLights.push_back(light);
    }
}

void SceneGraph::updateShadowLight(float dt) {
    // A light that is too dim, or only adds to the ambient light, casts no shadows
    auto closestLights = computeClosestLights(1, true, [](auto &light, float groundDistance2) {
        const auto &node = *light.modelNode().light();
        if (!node.shadow || node.ambientOnly || !glm::any(glm::greaterThan(light.color(), glm::vec3(kMinShadowLightColor)))) {
            return false;
        }
        return isWithinReach(groundDistance2, light.radius());
    });
    if (_shadowLight) {
        if (closestLights.empty() || _shadowLight != closestLights.front()) {
            _shadowActive = false;
        }
        if (_shadowActive) {
            _shadowStrength = glm::min(1.0f, _shadowStrength + kShadowFadeSpeed * dt);
        } else {
            _shadowStrength = glm::max(0.0f, _shadowStrength - kShadowFadeSpeed * dt);
            if (_shadowStrength == 0.0f) {
                _shadowLight = nullptr;
            }
        }
    }
    if (!_shadowLight && !closestLights.empty()) {
        _shadowLight = closestLights.front();
        _shadowActive = true;
    }
}

void SceneGraph::updateFlareLights() {
    _flareLights = computeClosestLights(kMaxFlareLights, false, [](auto &light, float distance2) {
        if (light.modelNode().light()->flares.empty()) {
            return false;
        }
        float radius = light.modelNode().light()->flareRadius;
        return distance2 < radius * radius;
    });
}

// A sound is audible while it is enabled and, when positional, within its
// maximum distance of the listener, as when it plays. Which audible sounds
// play is the mixer's to share out, by their groups and the voices.
void SceneGraph::updateSounds() {
    const glm::vec3 listener {_audioSvc.context.listenerPosition()};
    for (auto &root : _soundRoots) {
        const bool audible = root->isEnabled() &&
                             (!root->isPositional() || audio::AudioSource::isWithinRange(root->origin(), root->maxDistance(), listener));
        root->setAudible(audible);
    }
}

void SceneGraph::refresh() {
    R_PROFILE_ZONE("SceneGraph::refresh");
    _opaqueMeshes.clear();
    _transparentMeshes.clear();
    _blendedDepthMeshes.clear();
    _orderedBlendedMeshes.clear();
    _shellMeshes.clear();
    _shadowMeshes.clear();
    _lights.clear();
    _emitters.clear();

    // A room's lights go with the room, which is disabled while hidden; an
    // object's light goes with the room it stands in itself.
    const auto roomTest = _roomTest.lock();
    for (auto &root : _modelRoots) {
        const bool room = root->usage() == ModelUsage::Room;
        refreshFromNode(*root, room ? nullptr : roomTest.get(), false);
    }
}

void SceneGraph::refreshFromNode(SceneNode &node, const RoomTest *roomTest, bool lightsOnly) {
    // A disabled node (and its subtree) is skipped from the render lists, so
    // callers can suppress a specific mesh or emitter. The renderer otherwise
    // ignores isEnabled on child nodes.
    if (!node.isEnabled()) {
        return;
    }

    bool propagate = true;

    switch (node.type()) {
    case SceneNodeType::Model: {
        // A culled model is not drawn, but its lights shine whether it is
        // drawn or not; one that is not rendered gives nothing.
        auto &model = static_cast<ModelSceneNode &>(node);
        if (model.isCulled()) {
            propagate = model.isRendered();
            lightsOnly = true;
        }
        // A distortion model bends what is seen through it and shows nothing
        // of its own. No pass bends the picture yet, so it is not drawn.
        if ((model.model().classification() & MdlClassification::distortion) != 0) {
            lightsOnly = true;
        }
        break;
    }
    case SceneNodeType::Mesh: {
        if (lightsOnly) {
            break;
        }
        // For model nodes, determine whether they should be rendered and cast shadows
        auto &modelNode = static_cast<MeshSceneNode &>(node);
        bool shouldRender = modelNode.shouldRender();
        if (shouldRender) {
            // Sort model nodes into transparent and opaque
            if (modelNode.isTransparent()) {
                // A blended mesh that writes its depth is drawn once, in
                // order, over the opaque picture. A hologram, an additive
                // mesh and a model shown through Force Sight blend with the
                // rest of the transparent geometry.
                if (modelNode.writesBlendedDepth() && !modelNode.isHologram()) {
                    _orderedBlendedMeshes.push_back(&modelNode);
                } else {
                    _transparentMeshes.push_back(&modelNode);
                    if (modelNode.writesBlendedDepth()) {
                        _blendedDepthMeshes.push_back(&modelNode);
                    }
                }
            } else {
                _opaqueMeshes.push_back(&modelNode);
            }
        }
        if (shouldRender && modelNode.model().hasBumpedOutShell()) {
            _shellMeshes.push_back(&modelNode);
        }
        if (modelNode.shouldCastShadows()) {
            _shadowMeshes.push_back(&modelNode);
        }
        break;
    }
    case SceneNodeType::Light:
        if (!roomTest || roomTest->point(node.origin())) {
            _lights.push_back(static_cast<LightSceneNode *>(&node));
        }
        break;
    case SceneNodeType::Emitter:
        if (!lightsOnly) {
            _emitters.push_back(static_cast<EmitterSceneNode *>(&node));
        }
        break;
    default:
        break;
    }

    if (propagate) {
        for (auto &child : node.children()) {
            refreshFromNode(*child, roomTest, lightsOnly);
        }
    }
}

bool SceneGraph::hasShadowLight() const {
    return _graphicsOpt.shadows && _shadowLight;
}

void SceneGraph::prepareTransparentLeafs() {
    R_PROFILE_ZONE("SceneGraph::prepareTransparentLeafs");
    _transparentLeafs.clear();

    auto camera = _activeCamera->camera();

    // Add meshes and emitters to transparent leafs
    std::vector<SceneNode *> leafs;
    for (auto &mesh : _transparentMeshes) {
        leafs.push_back(mesh);
    }
    // Particles are dropped here rather than at the emitter, so the emitters
    // still simulate and still advance the shared random sequence. A switch
    // that also stopped the simulation would move every later draw's noise and
    // make two builds disagree for a reason that is not what is being compared.
    if (_graphicsOpt.particles) {
        for (auto &emitter : _emitters) {
            for (auto &child : emitter->children()) {
                if (child->type() != SceneNodeType::Particle) {
                    continue;
                }
                auto particle = static_cast<ParticleSceneNode *>(child);
                if (!camera->isInFrustum(particle->origin())) {
                    continue;
                }
                leafs.push_back(particle);
            }
        }
    }

    // Group transparent leafs into buckets
    SceneNode *bucketParent = nullptr;
    std::vector<SceneNode *> bucket;
    for (auto leaf : leafs) {
        SceneNode *parent = leaf->parent();
        if (leaf->type() == SceneNodeType::Mesh) {
            parent = &static_cast<MeshSceneNode *>(leaf)->model();
        }
        if (!bucket.empty()) {
            int maxCount = 1;
            if (parent->type() == SceneNodeType::Emitter) {
                maxCount = kMaxParticles;
            }
            if (bucketParent != parent || bucket.size() >= maxCount) {
                _transparentLeafs.push_back(std::make_pair(bucketParent, bucket));
                bucket.clear();
            }
        }
        bucketParent = parent;
        bucket.push_back(leaf);
    }
    if (bucketParent && !bucket.empty()) {
        _transparentLeafs.push_back(std::make_pair(bucketParent, bucket));
    }
}

static const glm::vec3 kForceSightFogLuminance {0.30f, 0.59f, 0.11f};
static constexpr float kForceSightFogGrey = 0.65f;

void SceneGraph::takeRenderPipeline(SceneGraph &other) {
    _renderPipeline = std::move(other._renderPipeline);
    _renderPipelineSize = other._renderPipelineSize;
}

Texture &SceneGraph::render(const glm::ivec2 &dim) {
    R_PROFILE_ZONE("SceneGraph::render");
    R_PROFILE_ZONE_NAME(_name);
    // A pipeline's targets have one size, so another size takes a new one.
    if (!_renderPipeline || dim != _renderPipelineSize) {
        auto rendererType = _graphicsOpt.pbr ? RendererType::PBR : RendererType::Retro;
        if (_renderPipelineSource) {
            _renderPipeline = _renderPipelineSource(rendererType, dim);
        } else {
            _renderPipeline = _renderPipelineFactory.create(rendererType, dim);
            _renderPipeline->init();
        }
        _renderPipelineSize = dim;
    }
    auto &pipeline = *_renderPipeline;
    pipeline.reset();

    auto cameraNode = this->camera();
    if (cameraNode) {
        auto camera = cameraNode->get().camera();
        _graphicsSvc.uniforms.setGlobals([this, &camera](auto &globals) {
            globals.projection = camera->projection();
            globals.projectionInv = camera->projectionInv();
            globals.view = camera->view();
            globals.viewInv = camera->viewInv();
            globals.cameraPosition = glm::vec4(camera->position(), 1.0f);
            globals.worldAmbientColor = glm::vec4(ambientLightColor(), 1.0f);
            globals.clipNear = camera->zNear();
            globals.clipFar = camera->zFar();
            globals.numLights = static_cast<int>(_activeLights.size());
            for (size_t i = 0; i < _activeLights.size(); ++i) {
                auto &light = globals.lights[i];
                light.position = glm::vec4(_activeLights[i]->origin(), _activeLights[i]->isDirectional() ? 0.0f : 1.0f);
                light.color = glm::vec4(_activeLights[i]->color(), 1.0f);
                light.multiplier = _activeLights[i]->multiplier() * _activeLights[i]->strength();
                light.radius = _activeLights[i]->radius();
                light.ambientOnly = static_cast<int>(_activeLights[i]->modelNode().light()->ambientOnly);
                light.dynamicType = _activeLights[i]->modelNode().light()->dynamicType;
                light.fade = _activeLights[i]->strength();
            }
            if (hasShadowLight()) {
                computeLightSpaceMatrices();
                for (int i = 0; i < kNumShadowLightSpace; ++i) {
                    globals.shadowLightSpace[i] = _shadowLightSpace[i];
                }
                globals.shadowLightPosition = glm::vec4(shadowLightPosition(), isShadowLightDirectional() ? 0.0 : 1.0);
                globals.shadowCascadeFarPlanes = _shadowCascadeFarPlanes;
                globals.shadowStrength = shadowStrength();
                globals.shadowRadius = shadowRadius();
                globals.shadowSoft = _graphicsOpt.softShadows ? 1 : 0;
            }
            globals.forceSight = isForceSightEnabled() ? 1 : 0;
            if (isFogEnabled()) {
                globals.fogNear = fogNear();
                globals.fogFar = fogFar();
                // Under Force Sight the fog turns to the darkened grey of its
                // colour.
                globals.fogColor = isForceSightEnabled()
                                       ? glm::vec4(glm::vec3(glm::dot(fogColor(), kForceSightFogLuminance) * kForceSightFogGrey), 1.0f)
                                       : glm::vec4(fogColor(), 1.0f);
            }
        });
        auto halfDim = dim / 2;
        auto screenProjection = glm::mat4(1.0f);
        screenProjection *= glm::scale(glm::vec3(halfDim.x, halfDim.y, 1.0f));
        screenProjection *= glm::translate(glm::vec3(0.5f, 0.5f, 0.0f));
        screenProjection *= glm::scale(glm::vec3(0.5f, 0.5f, 1.0f));
        screenProjection *= camera->projection();
        _graphicsSvc.uniforms.setScreenEffect([&camera, &screenProjection](auto &screenEffect) {
            screenEffect.projection = camera->projection();
            screenEffect.projectionInv = glm::inverse(screenEffect.projection);
            screenEffect.screenProjection = screenProjection;
            screenEffect.clipNear = camera->zNear();
            screenEffect.clipFar = camera->zFar();
        });
        if (hasShadowLight()) {
            auto passName = isShadowLightDirectional()
                                ? RenderPassName::DirLightShadowsPass
                                : RenderPassName::PointLightShadows;
            pipeline.inRenderPass(passName, [this](auto &pass) {
                renderShadows(pass);
            });
        }
        pipeline.inRenderPass(RenderPassName::OpaqueGeometry, [this](auto &pass) {
            renderOpaque(pass);
        });
        if (!_orderedBlendedMeshes.empty()) {
            sortOrderedBlendedMeshes();
            pipeline.inRenderPass(RenderPassName::OrderedBlendedGeometry, [this](auto &pass) {
                renderOrderedBlended(pass);
            });
        }
        pipeline.inRenderPass(RenderPassName::BlendedGeometryDepth, [this](auto &pass) {
            R_PROFILE_ZONE("blended depth");
            for (auto &mesh : _blendedDepthMeshes) {
                mesh->renderBlendedDepth(pass);
            }
        });
        pipeline.inRenderPass(RenderPassName::TransparentGeometry, [this](auto &pass) {
            renderTransparent(pass);
        });
        pipeline.inRenderPass(RenderPassName::PostProcessing, [this, &camera](auto &pass) {
            if (!_flareLights.empty()) {
                renderLensFlares(pass);
            }
        });
        pipeline.inRenderPass(RenderPassName::Debug, [this, &camera](auto &pass) {
            renderDrawDebug(pass, _graphicsSvc, _resourceSvc, name());
        });
    } else {
        // With nothing to draw, the transparent pass still clears its
        // targets, which the pipeline blends with the opaque picture
        // whether or not the pass runs, and which another scene sharing
        // the pipeline may have drawn into.
        pipeline.inRenderPass(RenderPassName::TransparentGeometry, [](auto &) {});
    }

    return pipeline.render(_frameEffects);
}

void SceneGraph::renderShadows(IRenderPass &pass) {
    R_PROFILE_ZONE("SceneGraph::renderShadows");
    if (!_activeCamera) {
        return;
    }
    _graphicsSvc.context.withFaceCullMode(FaceCullMode::Front, [this, &pass]() {
        for (auto &mesh : _shadowMeshes) {
            mesh->renderShadow(pass);
        }
    });
}

void SceneGraph::renderOpaque(IRenderPass &pass) {
    R_PROFILE_ZONE("SceneGraph::renderOpaque");
    if (!_activeCamera) {
        return;
    }
    if (_renderWalkmeshes || _renderTriggers) {
        _graphicsSvc.uniforms.setWalkmesh([this](auto &walkmesh) {
            for (int i = 0; i < kMaxWalkmeshMaterials - 1; ++i) {
                walkmesh.materials[i] = _walkableSurfaces.count(i) > 0 ? glm::vec4(0.0f, 1.0f, 0.0f, 1.0f) : glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
            }
            walkmesh.materials[kMaxWalkmeshMaterials - 1] = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f); // triggers
        });
    }

    // Draw opaque meshes
    for (auto &mesh : _opaqueMeshes) {
        mesh->render(pass);
    }
    {
        R_PROFILE_ZONE("grass");
        for (auto &grass : _grassRoots) {
            if (!grass->isCulled()) {
                grass->render(pass);
            }
        }
    }

    if (_renderAABB) {
        for (auto &model : _modelRoots) {
            if (model->isEnabled() && !model->isCulled()) {
                model->renderAABB(pass);
            }
        }
    }
    if (_renderWalkmeshes) {
        for (auto &walkmesh : _walkmeshRoots) {
            if (walkmesh->isEnabled() && !walkmesh->isCulled()) {
                walkmesh->render(pass);
            }
        }
    }
    if (_renderTriggers) {
        for (auto &trigger : _triggerRoots) {
            if (trigger->isEnabled() && !trigger->isCulled()) {
                trigger->render(pass);
            }
        }
    }
}

// The pass a blended model is drawn in: a room's surfaces first, then the
// models. Under the second game's Force Sight, characters and doors have a
// pass of their own after the rest.
static int blendedModelPass(const ModelSceneNode &model, BlendedModelOrder order, bool forceSight) {
    if (model.usage() == ModelUsage::Room) {
        return 0;
    }
    if (order == BlendedModelOrder::DoorsFirst && forceSight &&
        (model.model().classification() & (MdlClassification::character | MdlClassification::door)) != 0) {
        return 2;
    }
    return 1;
}

// Where a blended model is drawn among those of its pass and fade: an effect
// last, and before it the models with no see-through mesh before those with
// one, each by the model's kind.
static int blendedModelRank(const ModelSceneNode &model, bool seeThrough, BlendedModelOrder order, bool forceSight) {
    static constexpr int kNumKinds = 4;
    int classification = model.model().classification();
    if ((classification & MdlClassification::effect) != 0) {
        return 2 * kNumKinds;
    }
    bool character = (classification & MdlClassification::character) != 0;
    bool door = (classification & MdlClassification::door) != 0;
    int kind;
    if (order == BlendedModelOrder::CharactersFirst) {
        if (character) {
            kind = 0;
        } else if ((classification & MdlClassification::lightsaber) != 0) {
            kind = 3;
        } else {
            kind = door ? 2 : 1;
        }
    } else if (forceSight) {
        // Characters and doors are drawn after everything else.
        kind = door ? 2 : (character ? 1 : 0);
    } else {
        kind = door ? 0 : (character ? 2 : 1);
    }
    return (seeThrough ? kNumKinds : 0) + kind;
}

// Whether a node stands for a model its own model's file refers to: such a
// model is part of the one that refers to it. A model the game hangs from
// another, a head from its body or a weapon from a hand, is not.
static bool isReferenceNode(const SceneNode *node) {
    return node && node->type() == SceneNodeType::Dummy &&
           static_cast<const ModelNodeSceneNode *>(node)->modelNode().isReference();
}

// Whether any mesh of a model, or of a model its file refers to, is given
// partial alpha by its file. An animation that changes a mesh's alpha leaves
// this as it was.
static bool hasSeeThroughMesh(const SceneNode &node) {
    if (node.type() == SceneNodeType::Mesh) {
        float alpha = 1.0f;
        static_cast<const MeshSceneNode &>(node).modelNode().floatValueAtTime(ControllerTypes::alpha, 0.0f, alpha);
        if (alpha < 1.0f) {
            return true;
        }
    }
    for (const auto &child : node.children()) {
        if (child->type() == SceneNodeType::Model && !isReferenceNode(&node)) {
            continue;
        }
        if (hasSeeThroughMesh(*child)) {
            return true;
        }
    }
    return false;
}

// The model a mesh's model is part of, or its own.
static const ModelSceneNode &rootModel(const ModelSceneNode &model) {
    const ModelSceneNode *root = &model;
    while (isReferenceNode(root->parent())) {
        const SceneNode *node = root->parent();
        while (node && node->type() != SceneNodeType::Model) {
            node = node->parent();
        }
        if (!node) {
            break;
        }
        root = static_cast<const ModelSceneNode *>(node);
    }
    return *root;
}

void SceneGraph::sortOrderedBlendedMeshes() {
    R_PROFILE_ZONE("SceneGraph::sortOrderedBlendedMeshes");
    struct Key {
        int pass;
        float fade; // its root model's fade alpha as a negative, so the least faded comes first
        int rank;
        // For a room's surface how much of its texture shows through; for a
        // model's mesh how near its model is, as a negative.
        float major;
        size_t root; // the order its root model was first met in
        int order;   // where it comes in its root model's file
        MeshSceneNode *mesh;
    };
    struct Root {
        const ModelSceneNode *model;
        int pass;
        float fade;
        int rank;
        float major;
    };
    static thread_local std::vector<Key> keys;
    static thread_local std::vector<Root> roots;
    keys.clear();
    roots.clear();
    bool forceSight = isForceSightEnabled();
    glm::vec3 eye = _activeCamera->origin();
    size_t rootIdx = 0;
    for (auto *mesh : _orderedBlendedMeshes) {
        const auto &root = rootModel(mesh->model());
        // The meshes of a model mostly come one after another.
        if (rootIdx >= roots.size() || roots[rootIdx].model != &root) {
            auto it = std::find_if(roots.begin(), roots.end(), [&root](const Root &seen) { return seen.model == &root; });
            rootIdx = static_cast<size_t>(it - roots.begin());
            if (it == roots.end()) {
                bool room = root.usage() == ModelUsage::Room;
                roots.push_back(Root {&root,
                                      blendedModelPass(root, _blendedModelOrder, forceSight),
                                      room ? 0.0f : -root.fadeAlpha(),
                                      room ? 0 : blendedModelRank(root, hasSeeThroughMesh(root), _blendedModelOrder, forceSight),
                                      room ? 0.0f : -glm::distance2(root.getWorldCenterOfAABB(), eye)});
            }
        }
        float major = roots[rootIdx].major;
        if (roots[rootIdx].pass == 0) {
            // The background before any other, then by texture, the most
            // solid first.
            const auto *texture = mesh->diffuseTexture();
            bool background = mesh->modelNode().mesh() && mesh->modelNode().mesh()->backgroundGeometry;
            major = background ? -1.0f : 1.0f - (texture ? texture->alphaMean() : 0.0f);
        }
        const Root &seen = roots[rootIdx];
        keys.push_back(Key {seen.pass, seen.fade, seen.rank, major, rootIdx, mesh->orderInModel(), mesh});
    }
    // A room's surfaces of one texture stay as they were met. A model's
    // meshes, and those of the models its file refers to, come in the order
    // the file holds them, wherever a skinned mesh was met.
    std::stable_sort(keys.begin(), keys.end(), [](const Key &l, const Key &r) {
        if (l.pass != r.pass) {
            return l.pass < r.pass;
        }
        if (l.fade != r.fade) {
            return l.fade < r.fade;
        }
        if (l.rank != r.rank) {
            return l.rank < r.rank;
        }
        if (l.major != r.major) {
            return l.major < r.major;
        }
        if (l.pass == 0) {
            return false;
        }
        if (l.root != r.root) {
            return l.root < r.root;
        }
        return l.order < r.order;
    });
    for (size_t i = 0; i < keys.size(); ++i) {
        _orderedBlendedMeshes[i] = keys[i].mesh;
    }
}

void SceneGraph::renderOrderedBlended(IRenderPass &pass) {
    R_PROFILE_ZONE("SceneGraph::renderOrderedBlended");
    if (!_activeCamera || _renderWalkmeshes) {
        return;
    }
    for (auto &mesh : _orderedBlendedMeshes) {
        mesh->render(pass);
    }
}

void SceneGraph::renderTransparent(IRenderPass &pass) {
    R_PROFILE_ZONE("SceneGraph::renderTransparent");
    if (!_activeCamera || _renderWalkmeshes) {
        return;
    }
    // Draw transparent leafs (incl. meshes)
    for (auto &[node, leafs] : _transparentLeafs) {
        node->renderLeafs(pass, leafs);
    }
    for (auto &mesh : _shellMeshes) {
        auto &model = mesh->model();
        mesh->renderBumpedOutShell(pass, *model.bumpedOutShellTexture(), model.bumpedOutShellOffset());
    }
}

void SceneGraph::renderLensFlares(IRenderPass &pass) {
    R_PROFILE_ZONE("SceneGraph::renderLensFlares");
    // Draw lens flares
    if (_flareLights.empty() || _renderWalkmeshes) {
        return;
    }
    _graphicsSvc.context.withDepthTestMode(DepthTestMode::None, [this, &pass]() {
        for (auto &light : _flareLights) {
            Collision collision;
            if (testLineOfSight(_activeCamera->origin(), light->origin(), collision)) {
                continue;
            }
            light->renderLensFlare(pass, light->modelNode().light()->flares.front());
        }
    });
}

static std::vector<glm::vec4> computeFrustumCornersWorldSpace(const glm::mat4 &projection, const glm::mat4 &view) {
    auto inv = glm::inverse(projection * view);

    std::vector<glm::vec4> corners;
    for (auto x = 0; x < 2; ++x) {
        for (auto y = 0; y < 2; ++y) {
            for (auto z = 0; z < 2; ++z) {
                auto pt = inv * glm::vec4(
                                    2.0f * x - 1.0f,
                                    2.0f * y - 1.0f,
                                    2.0f * z - 1.0f,
                                    1.0f);
                corners.push_back(pt / pt.w);
            }
        }
    }

    return corners;
}

static glm::mat4 computeDirectionalLightSpaceMatrix(
    float fov,
    float aspect,
    float near, float far,
    const glm::vec3 &lightDir,
    const glm::mat4 &cameraView) {

    auto projection = glm::perspective(fov, aspect, near, far);

    glm::vec3 center(0.0f);
    auto corners = computeFrustumCornersWorldSpace(projection, cameraView);
    for (auto &v : corners) {
        center += glm::vec3(v);
    }
    center /= corners.size();

    auto lightView = glm::lookAt(center - lightDir, center, glm::vec3(0.0f, 1.0f, 0.0f));

    float minX = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    float minY = std::numeric_limits<float>::max();
    float maxY = std::numeric_limits<float>::lowest();
    float minZ = std::numeric_limits<float>::max();
    float maxZ = std::numeric_limits<float>::lowest();
    for (auto &v : corners) {
        auto trf = lightView * v;
        minX = std::min(minX, trf.x);
        maxX = std::max(maxX, trf.x);
        minY = std::min(minY, trf.y);
        maxY = std::max(maxY, trf.y);
        minZ = std::min(minZ, trf.z);
        maxZ = std::max(maxZ, trf.z);
    }
    float zMult = 10.0f;
    if (minZ < 0.0f) {
        minZ *= zMult;
    } else {
        minZ /= zMult;
    }
    if (maxZ < 0.0f) {
        maxZ /= zMult;
    } else {
        maxZ *= zMult;
    }

    auto lightProjection = glm::ortho(minX, maxX, minY, maxY, minZ, maxZ);
    return lightProjection * lightView;
}

static glm::mat4 getPointLightView(const glm::vec3 &lightPos, CubeMapFace face) {
    switch (face) {
    case CubeMapFace::PositiveX:
        return glm::lookAt(lightPos, lightPos + glm::vec3(1.0, 0.0, 0.0), glm::vec3(0.0, -1.0, 0.0));
    case CubeMapFace::NegativeX:
        return glm::lookAt(lightPos, lightPos + glm::vec3(-1.0, 0.0, 0.0), glm::vec3(0.0, -1.0, 0.0));
    case CubeMapFace::PositiveY:
        return glm::lookAt(lightPos, lightPos + glm::vec3(0.0, 1.0, 0.0), glm::vec3(0.0, 0.0, 1.0));
    case CubeMapFace::NegativeY:
        return glm::lookAt(lightPos, lightPos + glm::vec3(0.0, -1.0, 0.0), glm::vec3(0.0, 0.0, -1.0));
    case CubeMapFace::PositiveZ:
        return glm::lookAt(lightPos, lightPos + glm::vec3(0.0, 0.0, 1.0), glm::vec3(0.0, -1.0, 0.0));
    case CubeMapFace::NegativeZ:
        return glm::lookAt(lightPos, lightPos + glm::vec3(0.0, 0.0, -1.0), glm::vec3(0.0, -1.0, 0.0));
    default:
        throw std::invalid_argument("Invalid cube map face: " + std::to_string(static_cast<int>(face)));
    }
}

void SceneGraph::computeLightSpaceMatrices() {
    if (isShadowLightDirectional()) {
        auto camera = std::static_pointer_cast<PerspectiveCamera>(this->camera()->get().camera());
        auto lightDir = glm::normalize(camera->position() - shadowLightPosition());
        float fovy = camera->fovy();
        float aspect = camera->aspect();
        float cameraNear = camera->zNear();
        // The cascades divide the distance a camera sees in ordinary play. A
        // camera that sees farther, as a swoop race's does, would spread each
        // cascade's texels over as many times more ground.
        float cameraFar = glm::min(camera->zFar(), kDefaultClipPlaneFar);
        for (int i = 0; i < kNumShadowCascades; ++i) {
            float far = cameraFar * g_shadowCascadeDivisors[i];
            float near = cameraNear;
            if (i > 0) {
                near = cameraFar * g_shadowCascadeDivisors[i - 1];
            }
            _shadowLightSpace[i] = computeDirectionalLightSpaceMatrix(fovy, aspect, near, far, lightDir, camera->view());
            _shadowCascadeFarPlanes[i] = far;
        }
    } else {
        glm::mat4 projection(glm::perspective(kPointLightShadowsFOV, 1.0f, kPointLightShadowsNearPlane, kPointLightShadowsFarPlane));
        for (int i = 0; i < kNumCubeFaces; ++i) {
            glm::mat4 lightView(getPointLightView(shadowLightPosition(), static_cast<CubeMapFace>(i)));
            _shadowLightSpace[i] = projection * lightView;
        }
    }
}

std::vector<LightSceneNode *> SceneGraph::computeClosestLights(int count, bool onGround, const std::function<bool(const LightSceneNode &, float)> &pred) const {
    // A distance across the ground does not tell floors apart, so where one
    // floor lies over another, a light on another floor is left out. A
    // directional light lights the whole area, not one floor.
    const bool stacked = onGround && hasStackedFloors();

    // Compute distance from each light to the camera
    std::vector<std::pair<LightSceneNode *, float>> distances;
    for (auto &light : _lights) {
        float distance2 = onGround ? light->getSquareDistanceTo2D(_activeCamera->origin2D()) : light->getSquareDistanceTo(*_activeCamera);
        if (!pred(*light, distance2)) {
            continue;
        }
        distances.push_back(std::make_pair(light, distance2));
    }

    // Sort lights by that distance to the camera. Lights measured across the
    // ground go by their priority first, the lowest number first. Directional
    // lights are prioritizied
    sort(distances.begin(), distances.end(), [onGround](auto &a, auto &b) {
        auto aLight = a.first;
        auto bLight = b.first;
        if (onGround) {
            const int aPriority = aLight->modelNode().light()->priority;
            const int bPriority = bLight->modelNode().light()->priority;
            if (aPriority != bPriority) {
                return aPriority < bPriority;
            }
        }
        if (aLight->isDirectional() && !bLight->isDirectional()) {
            return true;
        }
        if (!aLight->isDirectional() && bLight->isDirectional()) {
            return false;
        }
        float aDistance = a.second;
        float bDistance = b.second;
        return aDistance < bDistance;
    });

    // Keep up to maximum number of lights, testing for a floor in between
    // only until enough are kept
    std::vector<LightSceneNode *> lights;
    for (auto &light : distances) {
        if (lights.size() >= static_cast<size_t>(count)) {
            break;
        }
        if (stacked && !light.first->isDirectional() && isFloorBetweenLightAndCamera(*light.first)) {
            continue;
        }
        lights.push_back(light.first);
    }
    return lights;
}

bool SceneGraph::isFloorBetweenLightAndCamera(const LightSceneNode &light) const {
    Collision collision;
    return testLineOfSight(light.origin(), _activeCamera->origin(), collision) &&
           collision.normal.z >= graphics::Walkmesh::kLevelCosine;
}

// The inverse of a unit direction for a box test, a zero component taken as
// the largest float, so that a line starting on a box face still has a
// number for its distance to it.
static glm::vec3 inverseDirection(const glm::vec3 &dir) {
    glm::vec3 inverse;
    for (int i = 0; i < 3; ++i) {
        inverse[i] = dir[i] != 0.0f ? 1.0f / dir[i] : std::numeric_limits<float>::max();
    }
    return inverse;
}

static bool intersectsWalkmeshBox(const AABB &box, const glm::vec3 &origin, const glm::vec3 &dir, float maxDistance) {
    auto invDir = inverseDirection(dir);
    // When the line runs along an upper face, use a negative reciprocal
    // for that axis so the box test doesn't put the exit at distance zero.
    for (int i = 0; i < 3; ++i) {
        if (dir[i] == 0.0f && origin[i] == box.max()[i]) {
            invDir[i] = -invDir[i];
        }
    }
    float boxDistance = 0.0f;
    return box.raycast(origin, invDir, maxDistance, boxDistance);
}

bool SceneGraph::testLineOfSight(const glm::vec3 &origin, const glm::vec3 &dest, Collision &outCollision) const {
    return testLineOfSight(origin, dest, LineOfSightScope::AllWalkmeshes, outCollision);
}

bool SceneGraph::testLineOfSight(const glm::vec3 &origin, const glm::vec3 &dest, LineOfSightScope scope, Collision &outCollision) const {
    const auto originToDest = dest - origin;
    const float maxDistance = glm::length(originToDest);
    // A line of no length meets nothing.
    if (maxDistance == 0.0f) {
        return false;
    }
    const auto dir = originToDest / maxDistance;
    float minDistance = std::numeric_limits<float>::max();

    // Consider every room and object, preserving their order for equal hits.
    for (auto &root : _walkmeshRoots) {
        if (!root->isEnabled()) {
            continue;
        }
        glm::vec3 originLocal;
        glm::vec3 dirLocal;
        if (root->walkmesh().isAreaWalkmesh()) {
            if (scope == LineOfSightScope::ObjectWalkmeshesOnly) {
                continue;
            }
            originLocal = origin;
            dirLocal = dir;
        } else {
            originLocal = root->absoluteTransformInverse() * glm::vec4 {origin, 1.0f};
            dirLocal = root->absoluteTransformInverse() * glm::vec4 {dir, 0.0f};
        }
        if (!intersectsWalkmeshBox(root->aabb(), originLocal, dirLocal, maxDistance)) {
            continue;
        }
        auto raycast = root->walkmesh().raycast(_lineOfSightSurfaces, originLocal, dirLocal, maxDistance, /*ignoreBackface=*/false);
        if (raycast.fail || raycast.distance > minDistance) {
            continue;
        }
        uint32_t material = root->walkmesh().materials[raycast.face];
        glm::vec3 normal = root->walkmesh().normals[raycast.face];
        outCollision.user = root->user();
        outCollision.intersection = origin + raycast.distance * dir;
        outCollision.normal = root->absoluteTransform() * glm::vec4(normal, 0.0f);
        outCollision.material = material;
        minDistance = raycast.distance;
    }

    return minDistance != std::numeric_limits<float>::max();
}

// Walk lines are tested a tenth of a metre above the ground (Area). A low,
// steep sill of walkable ground in a room, met from its upper side, is a step
// up, not a wall: the line goes on from where it meets the sill, as far above
// it again, as a walker stepping up it would test. Without this, a sill higher
// and steeper than that tenth stops every walk up it while walks down it pass
// over. Only a face whose normal lies between kSteepestStep and kGentlestStep
// from upright and that tops out no more than kMaxStepUp over the ground the
// line set out from is stepped up. Anything else stops the line as before:
// gentler slopes (a walk's own steps go up those), higher or steeper walkable
// ground, faces of other materials, faces met from below, and door and
// placeable walkmeshes.
bool SceneGraph::testWalk(const glm::vec3 &origin, const glm::vec3 &dest, const IUser *excludeUser, Collision &outCollision) const {
    R_PROFILE_ZONE("SceneGraph::testWalk");
    static constexpr float kClimbLift = 0.1f;
    static constexpr float kMaxStepUp = 0.3f;
    // The least and most upright a stepped-up face's normal may be (about 60
    // and 37 degrees of slope).
    static constexpr float kSteepestStep = 0.5f;
    static constexpr float kGentlestStep = 0.8f;
    // A guard: a line that has stepped up this many times is stopped.
    static constexpr int kMaxSteps = 16;

    glm::vec3 originToDest(dest - origin);
    glm::vec3 dir(glm::normalize(originToDest));
    const float length = glm::length(originToDest);
    glm::vec3 from {origin};
    float travelled = 0.0f;
    // The ground the line set out from.
    const float ground = origin.z - kClimbLift;
    for (int steps = 0;; ++steps) {
        const float maxDistance = length - travelled;
        float minDistance = std::numeric_limits<float>::max();
        Collision nearest;
        bool climbable = false;
        for (auto &root : _walkmeshRoots) {
            if (!root->isEnabled() || root->user() == excludeUser) {
                continue;
            }
            glm::vec3 objSpaceOrigin(root->absoluteTransformInverse() * glm::vec4(from, 1.0f));
            glm::vec3 objSpaceDir(root->absoluteTransformInverse() * glm::vec4(dir, 0.0f));
            if (!root->walkmesh().isAreaWalkmesh() &&
                !intersectsWalkmeshBox(root->aabb(), objSpaceOrigin, objSpaceDir, maxDistance)) {
                continue;
            }
            auto raycast = root->walkmesh().raycast(_walkcheckSurfaces, objSpaceOrigin, objSpaceDir, maxDistance, /*ignoreBackface=*/false);
            if (raycast.fail || raycast.distance > maxDistance || raycast.distance > minDistance) {
                continue;
            }
            uint32_t material = root->walkmesh().materials[raycast.face];
            glm::vec3 normal = root->walkmesh().normals[raycast.face];
            nearest.user = root->user();
            nearest.intersection = from + raycast.distance * dir;
            nearest.normal = root->absoluteTransform() * glm::vec4(normal, 0.0f);
            nearest.material = material;
            climbable = false;
            if (root->walkmesh().isAreaWalkmesh() && Walkmesh::hasSurfaceMaterial(_walkableSurfaces, material) &&
                nearest.normal.z >= kSteepestStep && nearest.normal.z < kGentlestStep && glm::dot(nearest.normal, dir) < 0.0f) {
                const auto &face = root->walkmesh().faces[raycast.face];
                float top = -std::numeric_limits<float>::max();
                for (uint32_t index : face.indices) {
                    const glm::vec3 vertex {root->absoluteTransform() * glm::vec4(root->walkmesh().vertices[index], 1.0f)};
                    top = std::max(top, vertex.z);
                }
                climbable = top <= ground + kMaxStepUp;
            }
            minDistance = raycast.distance;
        }
        if (minDistance == std::numeric_limits<float>::max()) {
            return false;
        }
        if (!climbable || steps == kMaxSteps) {
            outCollision = nearest;
            return true;
        }
        travelled += minDistance;
        from = nearest.intersection + glm::vec3(0.0f, 0.0f, kClimbLift);
    }
}

// How far along a line, in an AABB mesh's space and along a unit direction,
// it first meets a face of one of the surfaces, from either side, within its
// length; and which face. The tree's boxes pass over what the line misses and
// what lies beyond the nearest face found.
static std::optional<float> raycastAABBMesh(const ModelNode::TriangleMesh &mesh, const std::set<uint32_t> &surfaces,
                                            const glm::vec3 &origin, const glm::vec3 &dir, float maxDistance, uint32_t &outFace) {
    const auto &faces = mesh.mesh->faces();
    const auto &vertices = mesh.mesh->vertices();
    const glm::vec3 invDir {inverseDirection(dir)};
    std::optional<float> nearest;
    std::stack<const ModelNode::AABBTree *> nodes;
    nodes.push(mesh.aabbTree.get());
    while (!nodes.empty()) {
        const auto *node = nodes.top();
        nodes.pop();
        const float reach = nearest.value_or(maxDistance);
        float boxDistance = 0.0f;
        if (!node->aabb.raycast(origin, invDir, reach, boxDistance)) {
            continue;
        }
        if (node->faceIndex < 0) {
            if (node->left) {
                nodes.push(node->left.get());
            }
            if (node->right) {
                nodes.push(node->right.get());
            }
            continue;
        }
        const auto faceIndex = static_cast<size_t>(node->faceIndex);
        if (faceIndex >= faces.size()) {
            continue;
        }
        const auto &face = faces[faceIndex];
        if (surfaces.count(face.material) == 0 ||
            std::any_of(face.vertices.begin(), face.vertices.end(), [&vertices](uint16_t vertex) {
                return vertex >= vertices.size();
            })) {
            continue;
        }
        glm::vec2 baryPosition {0.0f};
        float distance = 0.0f;
        if (glm::intersectRayTriangle(origin, dir,
                                      vertices[face.vertices[0]].position,
                                      vertices[face.vertices[1]].position,
                                      vertices[face.vertices[2]].position,
                                      baryPosition, distance) &&
            distance > 0.0f && distance < reach) {
            nearest = distance;
            outFace = static_cast<uint32_t>(faceIndex);
        }
    }
    return nearest;
}

// A door's or placeable's model stops a camera unless the object lets it
// through, it takes no scene hits, or the model is classified as a
// character or a lightsaber, or as a placeable without the hit filter
// override of its subclassification.
static bool modelStopsCamera(const ModelSceneNode &root) {
    static constexpr int kPassedClassifications = MdlClassification::character | MdlClassification::lightsaber;
    const auto usage = root.usage();
    if ((usage != ModelUsage::Door && usage != ModelUsage::Placeable) || !root.isEnabled() || root.cameraPassesThrough() ||
        !root.takesSceneHits()) {
        return false;
    }
    const int classification = root.model().classification();
    if ((classification & kPassedClassifications) != 0) {
        return false;
    }
    return (classification & MdlClassification::placeable) == 0 ||
           (root.model().subclassification() & MdlSubclassification::hitFilterOverride) != 0;
}

// A room stops a camera by the AABB mesh of its model, every room whether it
// is shown or not. A door or placeable that does stops it by the triangles of
// its model's meshes as they are posed.
bool SceneGraph::testCameraLine(const glm::vec3 &origin, const glm::vec3 &dest, Collision &outCollision) const {
    const glm::vec3 originToDest {dest - origin};
    const float maxDistance = glm::length(originToDest);
    // A line of no length meets nothing.
    if (maxDistance == 0.0f) {
        return false;
    }
    const glm::vec3 dir {originToDest / maxDistance};
    float nearest = std::numeric_limits<float>::max();
    for (auto &root : _modelRoots) {
        if (!modelStopsCamera(*root)) {
            continue;
        }
        const auto share = root->intersectSegment(origin, dest);
        if (!share || *share * maxDistance >= nearest) {
            continue;
        }
        outCollision.user = root->user();
        outCollision.intersection = origin + *share * originToDest;
        outCollision.normal = -dir;
        outCollision.material = -1;
        nearest = *share * maxDistance;
    }
    testRoomModels(origin, dest, nearest, outCollision);
    return nearest != std::numeric_limits<float>::max();
}

void SceneGraph::testRoomModels(const glm::vec3 &origin, const glm::vec3 &dest, float &nearest, Collision &outCollision) const {
    const glm::vec3 dir {glm::normalize(dest - origin)};
    for (auto &root : _modelRoots) {
        if (root->usage() != ModelUsage::Room) {
            continue;
        }
        const auto aabbNode = root->model().getAABBNode();
        if (!aabbNode || !aabbNode->mesh()->mesh) {
            continue;
        }
        // A room stands still: a line that misses its model's box misses its
        // mesh, and is let go before its mesh's space is worked out.
        const glm::vec3 roomOrigin {root->absoluteTransformInverse() * glm::vec4 {origin, 1.0f}};
        const glm::vec3 roomDest {root->absoluteTransformInverse() * glm::vec4 {dest, 1.0f}};
        const float roomLength = glm::length(roomDest - roomOrigin);
        float boxDistance = 0.0f;
        if (roomLength == 0.0f ||
            !root->aabb().raycast(roomOrigin, inverseDirection((roomDest - roomOrigin) / roomLength), roomLength, boxDistance)) {
            continue;
        }
        // The line is taken into the mesh's space and its hit brought back.
        const glm::mat4 toWorld {root->absoluteTransform() * aabbNode->absoluteTransform()};
        const glm::vec3 meshOrigin {aabbNode->absoluteTransformInverse() * glm::vec4 {roomOrigin, 1.0f}};
        const glm::vec3 meshDest {aabbNode->absoluteTransformInverse() * glm::vec4 {roomDest, 1.0f}};
        const float meshLength = glm::length(meshDest - meshOrigin);
        if (meshLength == 0.0f) {
            continue;
        }
        const glm::vec3 meshDir {(meshDest - meshOrigin) / meshLength};
        uint32_t faceIndex = 0;
        const auto hit = raycastAABBMesh(*aabbNode->mesh(), _cameraSurfaces, meshOrigin, meshDir, meshLength, faceIndex);
        if (!hit) {
            continue;
        }
        const glm::vec3 intersection {toWorld * glm::vec4 {meshOrigin + *hit * meshDir, 1.0f}};
        const float distance = glm::length(intersection - origin);
        if (distance >= nearest) {
            continue;
        }
        const auto &face = aabbNode->mesh()->mesh->faces()[faceIndex];
        // A face met from behind still turns its normal back along the line.
        glm::vec3 normal {glm::normalize(glm::vec3 {toWorld * glm::vec4 {face.normal, 0.0f}})};
        if (glm::dot(normal, dir) > 0.0f) {
            normal = -normal;
        }
        outCollision.user = root->user();
        outCollision.intersection = intersection;
        outCollision.normal = normal;
        outCollision.material = static_cast<int>(face.material);
        nearest = distance;
    }
}

// The rooms, and the posed models of creatures, placeables and doors, and of
// what is attached to them, that take scene hits. Of the excluded objects
// only the models attached to them count, except the one at the excluded hook.
bool SceneGraph::testSceneHit(const glm::vec3 &origin, const glm::vec3 &dest, const std::vector<const IUser *> &excluded, const std::string &excludedHook, Collision &outCollision) const {
    const glm::vec3 originToDest {dest - origin};
    const float maxDistance = glm::length(originToDest);
    if (maxDistance == 0.0f) {
        return false;
    }
    float nearest = std::numeric_limits<float>::max();
    testRoomModels(origin, dest, nearest, outCollision);
    for (auto &root : _modelRoots) {
        const auto usage = root->usage();
        if (!root->isEnabled() || (usage != ModelUsage::Creature && usage != ModelUsage::Placeable && usage != ModelUsage::Door) ||
            !root->takesSceneHits()) {
            continue;
        }
        std::optional<float> share;
        if (std::find(excluded.begin(), excluded.end(), root->user()) != excluded.end()) {
            share = root->intersectAttachments(origin, dest, excludedHook);
        } else {
            share = root->intersectWithAttachments(origin, dest);
        }
        if (!share || *share * maxDistance >= nearest) {
            continue;
        }
        outCollision.user = root->user();
        outCollision.intersection = origin + *share * originToDest;
        outCollision.normal = -originToDest / maxDistance;
        outCollision.material = -1;
        nearest = *share * maxDistance;
    }
    return nearest != std::numeric_limits<float>::max();
}

void SceneGraph::setWalkableSurfaces(std::set<uint32_t> surfaces) {
    _walkableSurfaces = std::move(surfaces);
    updateBlockingSurfaces();
    _floorStacking.reset();
}

void SceneGraph::setWalkcheckSurfaces(std::set<uint32_t> surfaces) {
    _walkcheckSurfaces = std::move(surfaces);
    updateBlockingSurfaces();
}

void SceneGraph::updateBlockingSurfaces() {
    _blockingSurfaces.clear();
    for (uint32_t material : _walkcheckSurfaces) {
        if (_walkableSurfaces.count(material) == 0) {
            _blockingSurfaces.insert(material);
        }
    }
}

void SceneGraph::setRoomWalkmeshes(std::vector<std::shared_ptr<WalkmeshSceneNode>> rooms) {
    // An area made active again sets the same rooms, whose floors are known.
    if (rooms == _roomWalkmeshes) {
        return;
    }
    _roomWalkmeshes = std::move(rooms);
    _floorStacking.reset();
}

const SceneGraph::FloorStacking &SceneGraph::floorStacking() const {
    if (_floorStacking) {
        return *_floorStacking;
    }
    FloorStacking stacking;
    // The rooms with walkable faces, each with the level box round them and
    // its floor normals, worked out once for every pair it is in.
    struct Floors {
        const WalkmeshSceneNode *room {nullptr};
        glm::vec2 low {std::numeric_limits<float>::max()};
        glm::vec2 high {-std::numeric_limits<float>::max()};
        Walkmesh::FloorNormals normals;
    };
    std::vector<Floors> floors;
    for (const auto &room : _roomWalkmeshes) {
        if (!room) {
            continue;
        }
        const Walkmesh &walkmesh = room->walkmesh();
        Floors box {room.get()};
        for (size_t index = 0; index < walkmesh.faces.size(); ++index) {
            if (!Walkmesh::hasSurfaceMaterial(_walkableSurfaces, walkmesh.materials[index])) {
                continue;
            }
            for (uint32_t vertex : walkmesh.faces[index].indices) {
                const glm::vec2 point {room->absoluteTransform() * glm::vec4(walkmesh.vertices[vertex], 1.0f)};
                box.low = glm::min(box.low, point);
                box.high = glm::max(box.high, point);
            }
        }
        if (box.low.x > box.high.x) {
            continue;
        }
        box.normals = walkmesh.floorNormals(_walkableSurfaces);
        if (walkmesh.hasFloorOverFloor(box.normals)) {
            stacking.rooms.insert(room.get());
        }
        floors.push_back(std::move(box));
    }
    stacking.area = !stacking.rooms.empty();
    for (size_t i = 0; i < floors.size() && !stacking.area; ++i) {
        for (size_t j = i + 1; j < floors.size() && !stacking.area; ++j) {
            const Floors &a = floors[i];
            const Floors &b = floors[j];
            if (a.high.x < b.low.x || b.high.x < a.low.x || a.high.y < b.low.y || b.high.y < a.low.y) {
                continue;
            }
            stacking.area = a.room->walkmesh().hasFloorOver(a.normals, b.room->walkmesh(), b.normals,
                                                            a.room->absoluteTransformInverse() * b.room->absoluteTransform());
        }
    }
    if (stacking.area) {
        if (stacking.rooms.empty()) {
            debug(LogChannel::Scene, "Scene '%s' lays floors over floors: rooms lay floors over one another", _name);
        } else {
            debug(LogChannel::Scene, "Scene '%s' lays floors over floors: %d rooms lay floors over their own", _name, stacking.rooms.size());
        }
    }
    _floorStacking = std::move(stacking);
    return *_floorStacking;
}

// Room surfaces are looked for from this high above a point down to as far
// below it.
static constexpr float kRoomSurfaceReach = 1000.0f;

// The face of the given materials of a room walkmesh that a point, in the
// walkmesh's own coordinates, stands on (see Walkmesh::standingFace), going
// down from a height over twice kRoomSurfaceReach; a vertical that meets none
// is tried once more, shifted 0.001 along the diagonal of x and y.
static std::optional<Walkmesh::Standing> standingRoomFace(const WalkmeshSceneNode &room, const std::set<uint32_t> &surfaces,
                                                          const std::set<uint32_t> &walkable, const glm::vec3 &point, float top,
                                                          bool stacked) {
    static const glm::vec3 kRetryShift {0.001f * glm::normalize(glm::vec3 {1.0f, 1.0f, 0.0f})};
    auto found = room.walkmesh().standingFace(surfaces, walkable, point, top, 2.0f * kRoomSurfaceReach, stacked);
    if (!found) {
        found = room.walkmesh().standingFace(surfaces, walkable, point + kRetryShift, top, 2.0f * kRoomSurfaceReach, stacked);
    }
    return found;
}

std::shared_ptr<WalkmeshSceneNode> SceneGraph::findRoomWalkmesh(const glm::vec3 &position) const {
    R_PROFILE_ZONE("SceneGraph::findRoomWalkmesh");
    // The first room met; where floors lie over others, the first whose floor
    // under the point is at its level comes before it.
    const bool stacked = hasStackedFloors();
    std::shared_ptr<WalkmeshSceneNode> first;
    for (const auto &room : _roomWalkmeshes) {
        if (!room) {
            continue;
        }
        const glm::mat4 &toLocal = room->absoluteTransformInverse();
        const glm::vec3 local {toLocal * glm::vec4(position, 1.0f)};
        const float top = (toLocal * glm::vec4(position + glm::vec3 {0.0f, 0.0f, kRoomSurfaceReach}, 1.0f)).z;
        const auto face = standingRoomFace(*room, _walkcheckSurfaces, _walkableSurfaces, local, top, isStacked(*room));
        if (!face) {
            continue;
        }
        if (!stacked) {
            return room;
        }
        if (std::abs(face->height - local.z) <= Walkmesh::kFloorHeadroom) {
            return room;
        }
        if (!first) {
            first = room;
        }
    }
    return first;
}

std::optional<RoomFace> SceneGraph::findRoomFace(const WalkmeshSceneNode &room, const glm::vec3 &position, RoomFaceProbe probe) const {
    static const std::set<uint32_t> kAllSurfaces = [] {
        std::set<uint32_t> all;
        for (uint32_t material = 0; material < Walkmesh::kSurfaceMaterialCount; ++material) {
            all.insert(material);
        }
        return all;
    }();
    const glm::vec3 local {room.absoluteTransformInverse() * glm::vec4(position, 1.0f)};
    const float top = probe == RoomFaceProbe::Locating
                          ? (room.absoluteTransformInverse() * glm::vec4(position + glm::vec3 {0.0f, 0.0f, kRoomSurfaceReach}, 1.0f)).z
                          : kRoomSurfaceReach;
    const auto standing = standingRoomFace(room, probe == RoomFaceProbe::Any ? kAllSurfaces : _walkcheckSurfaces, _walkableSurfaces, local, top,
                                           isStacked(room));
    if (!standing) {
        return std::nullopt;
    }
    const Walkmesh::Face face {room.walkmesh().getFace(standing->face)};
    // The face's plane is taken at the point itself; an upright plane gives
    // height 0.
    float localHeight = 0.0f;
    if (face.normal.z != 0.0f) {
        const float distance = -glm::dot(face.normal, face.vertices[0]);
        localHeight = -(face.normal.x * local.x + face.normal.y * local.y + distance) / face.normal.z;
    }
    const glm::vec3 point {room.absoluteTransform() * glm::vec4(local.x, local.y, localHeight, 1.0f)};
    return RoomFace {face.material, point.z, glm::vec3 {room.absoluteTransform() * glm::vec4(face.normal, 0.0f)}};
}

RoomWalkEnd SceneGraph::walkRooms(const glm::vec3 &origin, const glm::vec3 &dest, std::optional<int> maxRooms, bool withBands,
                                  std::vector<RoomStretch> &outStretches, Collision &outCollision) const {
    // A perimeter crossing this close to where the walk entered a room, or to
    // where it ends, is that point itself.
    static constexpr float kPerimeterTolerance = 1e-4f;

    const glm::vec3 line {dest - origin};
    const glm::vec2 level {line};
    const float length = glm::length(level);
    const glm::vec3 back {length > 0.0f ? glm::vec3(-level / length, 0.0f) : glm::vec3(0.0f)};
    auto room = findRoomWalkmesh(origin);
    if (!room) {
        outCollision.user = nullptr;
        outCollision.intersection = origin;
        outCollision.normal = back;
        return RoomWalkEnd::OffRooms;
    }
    const float tolerance = length > kPerimeterTolerance ? kPerimeterTolerance / length : 1.0f;
    float entered = 0.0f;
    // The height of the floor at the perimeter edge the walk last crossed,
    // where the faces it walked across give it.
    std::optional<float> edgeHeight;
    for (int rooms = 1;; ++rooms) {
        glm::vec3 entry {origin + line * entered};
        if (edgeHeight) {
            entry.z = *edgeHeight;
        }
        if (maxRooms && rooms > *maxRooms) {
            outCollision.user = room->user();
            outCollision.intersection = entry;
            outCollision.normal = back;
            return RoomWalkEnd::RoomLimit;
        }
        const glm::mat4 &toLocal = room->absoluteTransformInverse();
        const glm::vec3 localEntry {toLocal * glm::vec4(entry, 1.0f)};
        const glm::vec3 localDest {toLocal * glm::vec4(dest, 1.0f)};
        const float shift = localEntry.z - entry.z;
        // In a room that lays floors over floors, the walk leaves it where it
        // leaves the faces it crosses, not where its level line first meets
        // the perimeter of any.
        const bool stacked = isStacked(*room);
        std::optional<graphics::Walkmesh::FaceWalk> faceWalk;
        if (withBands || stacked) {
            faceWalk = room->walkmesh().walkFaces(_walkcheckSurfaces, _walkableSurfaces, localEntry, localDest, stacked);
        }
        std::optional<graphics::Walkmesh::HeightBand> band;
        if (withBands && faceWalk) {
            band = graphics::Walkmesh::HeightBand {faceWalk->band.low - shift, faceWalk->band.high - shift};
        }
        outStretches.push_back(RoomStretch {room, entered, band});
        if (length <= kPerimeterTolerance) {
            return RoomWalkEnd::Dest;
        }
        // A face walk that leaves the faces no further on than where it
        // entered the room gives way to the level line.
        std::optional<graphics::Walkmesh::PerimeterCrossing> crossing;
        bool walked = stacked && faceWalk;
        edgeHeight.reset();
        if (walked && faceWalk->exit) {
            crossing = faceWalk->exit;
            crossing->fraction = entered + (1.0f - entered) * crossing->fraction;
            if (crossing->fraction > entered + tolerance) {
                edgeHeight = faceWalk->exitHeight - shift;
            } else {
                crossing.reset();
                walked = false;
            }
        }
        if (!walked) {
            crossing = room->walkmesh().findPerimeterCrossing(
                glm::vec2(toLocal * glm::vec4(origin, 1.0f)),
                glm::vec2(localDest),
                entered + tolerance);
        }
        if (!crossing || crossing->fraction >= 1.0f - tolerance) {
            return RoomWalkEnd::Dest;
        }
        const int next = crossing->transition;
        if (next >= 0 && next < static_cast<int>(_roomWalkmeshes.size()) && _roomWalkmeshes[next]) {
            room = _roomWalkmeshes[next];
            entered = crossing->fraction;
            continue;
        }
        outCollision.user = room->user();
        outCollision.intersection = origin + line * crossing->fraction;
        if (edgeHeight) {
            outCollision.intersection.z = *edgeHeight;
        }
        outCollision.normal = room->absoluteTransform() * glm::vec4(crossing->normal, 0.0f, 0.0f);
        return RoomWalkEnd::Edge;
    }
}

bool SceneGraph::testRoomWalk(const glm::vec3 &origin, const glm::vec3 &dest, float radius, float height,
                              std::optional<int> maxRooms, std::vector<float> &outCrossings, Collision &outCollision) const {
    // Blocking faces are looked for this far beyond the heights the walk spans.
    static constexpr float kBandMargin = 0.1f;

    std::vector<RoomStretch> stretches;
    const RoomWalkEnd end = walkRooms(origin, dest, maxRooms, /*withBands=*/false, stretches, outCollision);
    for (size_t i = 1; i < stretches.size(); ++i) {
        outCrossings.push_back(stretches[i].from);
    }
    if (end != RoomWalkEnd::Edge) {
        return end != RoomWalkEnd::Dest;
    }
    const auto &room = stretches.back().room;
    const glm::vec3 entry {origin + (dest - origin) * stretches.back().from};
    const glm::vec3 exit {outCollision.intersection};
    const glm::vec3 localExit {room->absoluteTransformInverse() * glm::vec4(exit, 1.0f)};
    const float shift = localExit.z - exit.z;
    const float minZ = std::min(entry.z, exit.z) - kBandMargin + shift;
    const float maxZ = std::max(entry.z, exit.z) + height + kBandMargin + shift;
    return !room->walkmesh().hasFaceWithin(_blockingSurfaces, localExit, localExit, radius, minZ, maxZ);
}

ModelSceneNode *SceneGraph::pickModelAt(int x, int y, IUser *except) const {
    if (!_activeCamera) {
        return nullptr;
    }

    auto camera = _activeCamera->camera();
    glm::vec4 viewport(0.0f, 0.0f, _graphicsOpt.width, _graphicsOpt.height);
    glm::vec3 start(glm::unProject(glm::vec3(x, _graphicsOpt.height - y, 0.0f), camera->view(), camera->projection(), viewport));
    glm::vec3 end(glm::unProject(glm::vec3(x, _graphicsOpt.height - y, 1.0f), camera->view(), camera->projection(), viewport));
    glm::vec3 dir(glm::normalize(end - start));

    const float length = glm::length(end - start);

    // Collect the drawn models of the creatures, placeables and doors of the
    // area's objects that take the pointer's hits whose meshes, as they are
    // posed, or whose attached models the line meets between the near and
    // far planes, nearest first; \p except's is passed through, as are models
    // of no object, such as a minigame's. A model's bounding box holds its
    // meshes as they rest, where an animation can carry a body a metre away
    // from it, so it does not stand for them here. Skinned meshes are not met (see
    // ModelSceneNode::intersectSegment): a character's body is met by the
    // meshes of its skeleton, which are not drawn. A triangle is met only
    // from its front, so a camera inside a model does not pick it wherever
    // the pointer is.
    std::vector<std::pair<ModelSceneNode *, float>> distances;
    for (auto &model : _modelRoots) {
        const auto usage = model->usage();
        if ((usage != ModelUsage::Creature && usage != ModelUsage::Placeable && usage != ModelUsage::Door) ||
            !model->user() || !model->isEnabled() || model->isCulled() || except == model->user() ||
            !model->takesSceneHits(ModelSceneNode::HitTest::Pointer)) {
            continue;
        }
        if (auto share = model->intersectWithAttachments(start, end, ModelSceneNode::HitTest::Pointer)) {
            distances.push_back(std::make_pair(model.get(), *share * length));
        }
    }
    if (distances.empty()) {
        return nullptr;
    }
    sort(distances.begin(), distances.end(), [](auto &left, auto &right) { return left.second < right.second; });

    // Rooms hide an object from the pointer by what they draw, not by their
    // walkmeshes: a room walkmesh also holds invisible barriers, and a module
    // can put an object to use behind one. The Ebon Hawk's ramp in Davik's
    // hangar (tar_m08aa) stands past a Nonwalk wall the player cannot cross.
    // Candidates are nearest first, so once a drawn room hit is found it
    // stands in front of every later candidate and no further room search
    // is needed; until then, rooms are searched only as far as the
    // candidate being tested.
    std::optional<float> roomHit;
    float roomSearchedTo = 0.0f;

    for (auto &[model, distance] : distances) {
        if (roomHit && *roomHit < distance) {
            continue;
        }
        if (roomSearchedTo < distance) {
            roomHit = nearestRoomHit(start, dir, distance, ModelSceneNode::SegmentMeshes::Opaque);
            roomSearchedTo = distance;
            if (roomHit && *roomHit < distance) {
                continue;
            }
        }
        // A closed door still stands in the way through its walkmesh.
        Collision collision;
        if (testLineOfSight(start, start + distance * dir, LineOfSightScope::ObjectWalkmeshesOnly, collision) && collision.user != model->user()) {
            continue;
        }
        // The nearest model met is picked when it can be. One that cannot
        // stops the pointer, which then picks nothing, unless the pointer
        // passes through it.
        if (model->isPickable()) {
            return model;
        }
        if (!model->pointerPassesThrough()) {
            return nullptr;
        }
    }
    return nullptr;
}

std::optional<glm::vec3> SceneGraph::findDrawnRoomPoint(const glm::vec3 &origin, const glm::vec3 &dest) const {
    const float length = glm::distance(origin, dest);
    if (length == 0.0f) {
        return std::nullopt;
    }
    const glm::vec3 dir {(dest - origin) / length};
    const auto hit = nearestRoomHit(origin, dir, length, ModelSceneNode::SegmentMeshes::Drawn);
    return hit ? std::make_optional(origin + *hit * dir) : std::nullopt;
}

std::optional<float> SceneGraph::nearestRoomHit(const glm::vec3 &origin, const glm::vec3 &dir, float maxDistance, ModelSceneNode::SegmentMeshes meshes) const {
    std::optional<float> nearest;
    for (auto &room : _modelRoots) {
        if (room->usage() != ModelUsage::Room || !room->isEnabled()) {
            continue;
        }
        // Only rooms whose box the ray enters before the nearest hit found
        // so far can hold a nearer hit. The segment shortens as that
        // hit shrinks, so meshes past it are rejected by their bounding
        // boxes inside intersectSegment.
        const float bound = nearest ? *nearest : maxDistance;
        auto objSpaceStart = room->absoluteTransformInverse() * glm::vec4(origin, 1.0f);
        auto objSpaceInvDir = 1.0f / (room->absoluteTransformInverse() * glm::vec4(dir, 0.0f));
        float boxDistance;
        if (!room->aabb().raycast(objSpaceStart, objSpaceInvDir, bound, boxDistance)) {
            continue;
        }
        auto share = room->intersectSegment(origin, origin + bound * dir, meshes);
        if (share) {
            float hit = *share * bound;
            if (!nearest || hit < *nearest) {
                nearest = hit;
            }
        }
    }
    return nearest;
}

std::optional<std::reference_wrapper<ModelSceneNode>> SceneGraph::pickModelRay(const glm::vec3 &origin, const glm::vec3 &dir) const {
    ModelSceneNode *model {nullptr};
    float minDistance = std::numeric_limits<float>::max();
    for (auto &root : _modelRoots) {
        if (!root->isEnabled() || root->isCulled() || !root->isPickable()) {
            continue;
        }
        auto aabbWorld = root->aabb() * root->absoluteTransform();
        float distance;
        if (aabbWorld.raycast(origin, 1.0f / dir, std::numeric_limits<float>::max(), distance) &&
            distance < minDistance) {
            model = root.get();
            minDistance = distance;
        }
    }
    if (!model) {
        return std::nullopt;
    }
    return *model;
}

std::shared_ptr<CameraSceneNode> SceneGraph::newCamera() {
    auto node = newSceneNode<CameraSceneNode>();
    return std::move(node);
}

std::shared_ptr<DummySceneNode> SceneGraph::newDummy(ModelNode &modelNode) {
    auto node = newSceneNode<DummySceneNode, ModelNode &>(modelNode);
    return std::move(node);
}

std::shared_ptr<ModelSceneNode> SceneGraph::newModel(std::shared_ptr<Model> model, ModelUsage usage) {
    auto node = newSceneNode<ModelSceneNode, std::shared_ptr<Model>, ModelUsage>(std::move(model), usage);
    node->init();
    return std::move(node);
}

std::shared_ptr<WalkmeshSceneNode> SceneGraph::newWalkmesh(std::shared_ptr<Walkmesh> walkmesh) {
    auto node = newSceneNode<WalkmeshSceneNode, std::shared_ptr<Walkmesh>>(std::move(walkmesh));
    node->init();
    return std::move(node);
}

std::shared_ptr<SoundSceneNode> SceneGraph::newSound() {
    auto node = newSceneNode<SoundSceneNode>();
    return std::move(node);
}

std::shared_ptr<MeshSceneNode> SceneGraph::newMesh(ModelSceneNode &model, ModelNode &modelNode) {
    auto node = newSceneNode<MeshSceneNode, ModelSceneNode &, ModelNode &>(model, modelNode);
    node->init();
    return std::move(node);
}

std::shared_ptr<LightSceneNode> SceneGraph::newLight(ModelSceneNode &model, ModelNode &modelNode) {
    auto node = newSceneNode<LightSceneNode, ModelSceneNode &, ModelNode &>(model, modelNode);
    node->init();
    return std::move(node);
}

std::shared_ptr<TriggerSceneNode> SceneGraph::newTrigger(std::vector<glm::vec3> geometry) {
    auto node = newSceneNode<TriggerSceneNode, std::vector<glm::vec3>>(std::move(geometry));
    node->init();
    return std::move(node);
}

std::shared_ptr<EmitterSceneNode> SceneGraph::newEmitter(ModelNode &modelNode) {
    auto node = newSceneNode<EmitterSceneNode, ModelNode &>(modelNode);
    node->init();
    return std::move(node);
}

std::shared_ptr<ParticleSceneNode> SceneGraph::newParticle(EmitterSceneNode &emitter) {
    auto node = newSceneNode<ParticleSceneNode, EmitterSceneNode &>(emitter);
    _makers.emplace(node.get(), &emitter);
    return std::move(node);
}

std::shared_ptr<GrassSceneNode> SceneGraph::newGrass(GrassProperties properties, ModelNode &aabbNode) {
    auto node = newSceneNode<GrassSceneNode, GrassProperties, ModelNode &>(properties, aabbNode);
    node->init();
    return std::move(node);
}

} // namespace scene

} // namespace reone
