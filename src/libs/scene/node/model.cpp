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

#include "reone/scene/node/model.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string_view>

#include "glm/gtx/quaternion.hpp"

#include "reone/graphics/animation.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/material.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/uniforms.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/models.h"
#include "reone/scene/graph.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/dummy.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/render/pass.h"
#include "reone/scene/types.h"
#include "reone/system/framerate.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace scene {

// The length of a channel: that of its lip animation, if any.
static float channelLength(const ModelSceneNode::AnimationChannel &channel) {
    return channel.lipAnim ? channel.lipAnim->length() : channel.anim->length();
}

// Lip sync shows in full from its first frame and, once over, fades out over
// a quarter second; any other layer blends in and out over its transition
// time.
static constexpr float kLipSyncFadeOutTime = 0.25f;

/** The clip event that bursts a model's explosion emitters. */
static constexpr std::string_view kDetonateEvent {"detonate"};

static float layerTransitionTime(const ModelSceneNode::AnimationChannel &channel) {
    if (channel.lipAnim) {
        return channel.finished ? kLipSyncFadeOutTime : 0.0f;
    }
    return channel.anim->transitionTime();
}

// Where the state of the node of an index is kept, made on first use.
static ModelSceneNode::AnimationState &keptStateSlot(std::vector<ModelSceneNode::AnimationState> &kept, uint32_t index) {
    if (index >= kept.size()) {
        kept.resize(static_cast<size_t>(index) + 1);
    }
    return kept[index];
}

// The state kept for the node of an index, or one that keys nothing.
static const ModelSceneNode::AnimationState &keptState(const std::vector<ModelSceneNode::AnimationState> &kept, uint32_t index) {
    static const ModelSceneNode::AnimationState none;
    return index < kept.size() ? kept[index] : none;
}

// A node's place, turn and size, read apart from each other.
struct NodePose {
    glm::vec3 translation {0.0f};
    glm::quat rotation {1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale {1.0f};
};

// Reads a node's place, turn and size into the pose. A node with no size has
// no turn to read: it keeps the pose's turn, and the result is false.
static bool splitNodePose(const glm::mat4 &transform, NodePose &pose) {
    glm::vec3 skew;
    glm::vec4 perspective;
    if (glm::decompose(transform, pose.scale, pose.rotation, pose.translation, skew, perspective)) {
        return true;
    }
    pose.translation = glm::vec3(transform[3]);
    pose.scale = glm::vec3(glm::length(glm::vec3(transform[0])), glm::length(glm::vec3(transform[1])), glm::length(glm::vec3(transform[2])));
    return false;
}

// A node's transform from its place, turn and size.
static glm::mat4 joinNodePose(const NodePose &pose) {
    glm::mat4 transform {glm::mat4_cast(pose.rotation)};
    transform[0] *= pose.scale.x;
    transform[1] *= pose.scale.y;
    transform[2] *= pose.scale.z;
    transform[3] = glm::vec4(pose.translation, 1.0f);
    return transform;
}

ModelSceneNode::~ModelSceneNode() {
    dropLinks();
}

void ModelSceneNode::init() {
    if (!_nodes.empty()) {
        return;
    }
    if (_model->rootNode()) {
        buildNodeTree(*_model->rootNode(), *this);
    }
    computeAABB();
    _point = _aabb.isDegenerate();
}

void ModelSceneNode::buildNodeTree(ModelNode &node, SceneNode &parent) {
    // Convert model node to scene node
    std::unique_ptr<ModelNodeSceneNode> sceneNode;
    if (node.isMesh()) {
        auto mesh = std::make_unique<MeshSceneNode>(*this, node, _sceneGraph, _graphicsSvc, _audioSvc, _resourceSvc);
        mesh->init();
        mesh->setOrderInModel(_numMeshes++);
        _meshes.push_back(mesh.get());
        sceneNode = std::move(mesh);
    } else if (node.isLight()) {
        auto light = std::make_unique<LightSceneNode>(*this, node, _sceneGraph, _graphicsSvc, _audioSvc, _resourceSvc);
        light->init();
        _lights.push_back(light.get());
        sceneNode = std::move(light);
    } else if (node.isEmitter()) {
        auto emitter = std::make_unique<EmitterSceneNode>(node, _sceneGraph.newRandom(), _sceneGraph, _graphicsSvc, _audioSvc, _resourceSvc);
        emitter->init();
        _emitters.push_back(emitter.get());
        sceneNode = std::move(emitter);
    } else {
        sceneNode = std::make_unique<DummySceneNode>(node, _sceneGraph, _graphicsSvc, _audioSvc, _resourceSvc);
    }

    if (node.isSkinMesh()) {
        // Reparent skin meshes to prevent animation being applied twice
        glm::mat4 transform(node.parent()->absoluteTransform() * node.localTransform());
        sceneNode->setLocalTransform(std::move(transform));
        addChild(*sceneNode);
    } else {
        sceneNode->setLocalTransform(node.localTransform());
        parent.addChild(*sceneNode);
    }
    // Built in the order the model gives its nodes their index.
    auto &built = *_nodes.emplace_back(std::move(sceneNode));
    _nodeByName[node.name()] = &built;

    if (node.isReference()) {
        auto reference = node.reference();
        if (!reference->modelName.empty()) {
            auto model = _resourceSvc.models.get(reference->modelName);
            if (model) {
                // The meshes of a model this one refers to are numbered on
                // from this one's, and this one's on from theirs.
                auto refModelNode = _sceneGraph.newModel(model, _usage);
                refModelNode->init();
                refModelNode->forEachBelow([this](SceneNode &below) {
                    if (below.type() == SceneNodeType::Mesh) {
                        auto &mesh = static_cast<MeshSceneNode &>(below);
                        mesh.setOrderInModel(mesh.orderInModel() + _numMeshes);
                    }
                });
                _numMeshes += refModelNode->_numMeshes;
                attach(node.name(), std::move(refModelNode));
            }
        }
    }
    for (auto &child : node.children()) {
        buildNodeTree(*child, built);
    }
}

void ModelSceneNode::update(float dt) {
    R_PROFILE_ZONE("ModelSceneNode::update");
    // A model outside the scene is not animated. A clip played after this
    // update blends in as usual.
    if (!_enabled) {
        _skipTransitions = false;
        return;
    }
    SceneNode::update(dt);
    updateAnimations(dt);
    _skipTransitions = false;
}

void ModelSceneNode::renderAABB(IRenderPass &pass) {
    auto aabbWorld = _aabb * _absTransform;
    std::vector<glm::vec4> corners;
    corners.reserve(8);
    for (const auto &corner : aabbWorld.corners()) {
        corners.emplace_back(corner, 1.0f);
    }
    pass.drawAABB(corners);
}

void ModelSceneNode::computeAABB() {
    _aabb = _model->aabb();
    forEachWorn([this](ModelSceneNode &worn) {
        AABB modelSpaceAABB(worn.aabb() * worn.absoluteTransform() * absoluteTransformInverse());
        _aabb.expand(modelSpaceAABB);
    });
}

void ModelSceneNode::signalEvent(const std::string &name) {
    if (name == kDetonateEvent) {
        for (auto *emitter : _emitters) {
            emitter->detonate();
        }
    } else if (_animEventListener) {
        _sceneGraph.queueAnimationEvent(*this, name);
    }
}

void ModelSceneNode::prewarmEmitters() {
    forEachBelow([](SceneNode &node) {
        if (node.type() == SceneNodeType::Emitter) {
            static_cast<EmitterSceneNode &>(node).prewarmContinuousParticles();
        }
    });
}

void ModelSceneNode::attach(const std::string &hook, std::shared_ptr<ModelSceneNode> model) {
    if (auto *at = getNodeByName(hook)) {
        auto *worn = model.get();
        link(*at, std::move(model), worn);
        computeAABB();
    }
}

void ModelSceneNode::hang(const std::string &hook, std::shared_ptr<SceneNode> node) {
    if (auto *at = getNodeByName(hook)) {
        hang(*at, std::move(node));
    }
}

void ModelSceneNode::hang(ModelNodeSceneNode &at, std::shared_ptr<SceneNode> node) {
    link(at, std::move(node));
}

void ModelSceneNode::hang(std::shared_ptr<SceneNode> node) {
    link(*this, std::move(node));
}

void ModelSceneNode::link(SceneNode &at, std::shared_ptr<SceneNode> node, ModelSceneNode *worn) {
    if (node->_holder) {
        node->_holder->detach(*node);
    }
    at.addChild(*node);
    node->_holder = this;
    _links.push_back({&at, std::move(node), worn});
}

void ModelSceneNode::detach(SceneNode &node) {
    const auto it = std::ranges::find(_links, &node, [](const Link &link) { return link.node.get(); });
    if (it == _links.end()) {
        return;
    }
    // The link may be the last to hold the node.
    const Link taken = std::move(*it);
    _links.erase(it);
    _sceneGraph.forget(node);
    node._holder = nullptr;
    taken.at->removeChild(node);
    if (taken.worn) {
        computeAABB();
    }
}

void ModelSceneNode::clearHook(const std::string &hook) {
    const SceneNode *at = getNodeByName(hook);
    if (!at) {
        return;
    }
    for (size_t i = _links.size(); i-- > 0;) {
        if (_links[i].at == at) {
            detach(*_links[i].node);
        }
    }
}

void ModelSceneNode::dropLinks() {
    for (auto &link : _links) {
        link.node->_parent = nullptr;
        link.node->_holder = nullptr;
    }
    _links.clear();
}

void ModelSceneNode::forEachWorn(FunctionRef<void(ModelSceneNode &)> visit) const {
    for (const auto &link : _links) {
        if (link.worn) {
            visit(*link.worn);
        }
    }
}

// The name of the node something is worn at.
static const std::string &hookName(const SceneNode &at) {
    return static_cast<const ModelNodeSceneNode &>(at).modelNode().name();
}

ModelNodeSceneNode *ModelSceneNode::getNodeByIndex(uint32_t index) {
    return index < _nodes.size() ? _nodes[index].get() : nullptr;
}

ModelNodeSceneNode *ModelSceneNode::getNodeByNumber(uint16_t number) {
    auto it = std::ranges::find(_nodes, number, [](const auto &node) { return node->modelNode().number(); });
    return it != _nodes.end() ? it->get() : nullptr;
}

ModelNodeSceneNode *ModelSceneNode::getNodeByName(const std::string &name) {
    auto it = _nodeByName.find(name);
    return it != _nodeByName.end() ? it->second : nullptr;
}

Hook ModelSceneNode::findHook(const std::string &name) {
    const auto *node = getNodeByName(name);
    return node ? Hook(weak_from_this(), _model, node->modelNode().index()) : Hook();
}

Hook ModelSceneNode::rootHook() {
    return Hook(weak_from_this(), _model, 0);
}

static bool doesNodeHaveAncestor(const ModelNode &node, const std::string &name) {
    if (name.empty()) {
        return true;
    }
    if (node.name() == name) {
        return true;
    }
    auto parent = node.parent();
    if (!parent) {
        return false;
    }
    return doesNodeHaveAncestor(*parent, name);
}

std::optional<ModelSceneNode::SegmentHit> ModelSceneNode::findSegmentHit(const glm::vec3 &from, const glm::vec3 &to, const std::string &under, SegmentMeshes meshes, bool frontFacesOnly) const {
    std::optional<SegmentHit> nearest;
    for (const auto *node : _meshes) {
        auto mesh = node->modelNode().mesh();
        if (!mesh || !mesh->mesh || mesh->skin || mesh->saber || !doesNodeHaveAncestor(node->modelNode(), under)) {
            continue;
        }
        if (meshes != SegmentMeshes::All && (!mesh->render || node->modelNode().isAABBMesh())) {
            continue;
        }
        if (meshes == SegmentMeshes::Opaque && node->isTransparent()) {
            continue;
        }
        const glm::vec3 localFrom {node->absoluteTransformInverse() * glm::vec4(from, 1.0f)};
        const glm::vec3 localTo {node->absoluteTransformInverse() * glm::vec4(to, 1.0f)};
        const float length = glm::length(localTo - localFrom);
        if (length == 0.0f) {
            continue;
        }
        const glm::vec3 dir {(localTo - localFrom) / length};
        float boxDistance = 0.0f;
        if (!mesh->mesh->aabb().raycast(localFrom, 1.0f / dir, length, boxDistance)) {
            continue;
        }
        const auto &vertices = mesh->mesh->vertices();
        for (const auto &face : mesh->mesh->faces()) {
            if (frontFacesOnly && glm::dot(dir, face.normal) >= 0.0f) {
                continue;
            }
            const auto &a = vertices[face.vertices[0]].position;
            const auto &b = vertices[face.vertices[1]].position;
            const auto &c = vertices[face.vertices[2]].position;
            glm::vec2 barycentric {0.0f};
            float distance = 0.0f;
            if (glm::intersectRayTriangle(localFrom, dir, a, b, c, barycentric, distance) &&
                distance >= 0.0f && distance <= length && (!nearest || distance / length < nearest->share)) {
                nearest = SegmentHit {distance / length, glm::cross(b - a, c - a), node};
            }
        }
    }
    if (nearest) {
        const glm::vec3 normal = glm::mat3(nearest->mesh->absoluteTransform()) * nearest->normal;
        nearest->normal = glm::length2(normal) > 0.0f ? glm::normalize(normal) : glm::vec3(0.0f, 0.0f, 1.0f);
    }
    return nearest;
}

std::optional<float> ModelSceneNode::intersectSegment(const glm::vec3 &from, const glm::vec3 &to, SegmentMeshes meshes, bool frontFacesOnly) const {
    const auto hit = findSegmentHit(from, to, "", meshes, frontFacesOnly);
    return hit ? std::make_optional(hit->share) : std::nullopt;
}

std::optional<float> ModelSceneNode::intersectAttachments(const glm::vec3 &from, const glm::vec3 &to, const std::string &skipped, HitTest test) const {
    std::optional<float> nearest;
    for (const auto &link : _links) {
        if (!link.worn || !link.worn->isEnabled() || hookName(*link.at) == skipped || !link.worn->takesSceneHits(test)) {
            continue;
        }
        if (auto share = link.worn->intersectWithAttachments(from, to, test); share && (!nearest || *share < *nearest)) {
            nearest = share;
        }
    }
    return nearest;
}

std::optional<float> ModelSceneNode::intersectWithAttachments(const glm::vec3 &from, const glm::vec3 &to, HitTest test) const {
    auto share = intersectSegment(from, to, SegmentMeshes::All, /*frontFacesOnly=*/test == HitTest::Pointer);
    if (auto attached = intersectAttachments(from, to, "", test); attached && (!share || *attached < *share)) {
        share = attached;
    }
    return share;
}

bool ModelSceneNode::takesSceneHits(HitTest test) const {
    // A model faded this far or further is passed through.
    static constexpr float kMostFadedHit = 0.25f;
    static constexpr int kNoPointerHits = graphics::MdlClassification::distortion | graphics::MdlClassification::sceneHitExcluded;
    static constexpr int kNoSceneHits = kNoPointerHits | graphics::MdlClassification::effect;
    const int excluded = test == HitTest::Pointer ? kNoPointerHits : kNoSceneHits;
    return (_model->classification() & excluded) == 0 &&
           (_model->subclassification() & graphics::MdlSubclassification::inEveryRoom) == 0 &&
           _fadeAlpha > kMostFadedHit;
}

void ModelSceneNode::setFadeAlpha(float alpha) {
    _fadeAlpha = alpha;
    forEachWorn([alpha](ModelSceneNode &worn) { worn.setFadeAlpha(alpha); });
}

ModelSceneNode *ModelSceneNode::getAttachment(const std::string &hook) {
    const auto node = _model->getNodeByName(hook);
    if (!node) {
        return nullptr;
    }
    const auto it = std::ranges::find_if(_links, [&node](const Link &link) { return link.worn && hookName(*link.at) == node->name(); });
    return it != _links.end() ? it->worn : nullptr;
}

// Whether a node stands for a model its own model's file refers to: such a
// model is part of the one that refers to it. A model the game hangs from
// another, a head from its body or a weapon from a hand, is not.
static bool isReferenceNode(const SceneNode &node) {
    return node.type() == SceneNodeType::Dummy && static_cast<const ModelNodeSceneNode &>(node).modelNode().isReference();
}

const ModelSceneNode &ModelSceneNode::wholeModel() const {
    const ModelSceneNode *model = this;
    while (model->_holder && isReferenceNode(*model->_parent)) {
        model = model->_holder;
    }
    return *model;
}

bool ModelSceneNode::hasSeeThroughMesh() const {
    return std::ranges::any_of(_meshes, [](const auto *mesh) {
               float alpha = 1.0f;
               mesh->modelNode().floatValueAtTime(ControllerTypes::alpha, 0.0f, alpha);
               return alpha < 1.0f;
           }) ||
           std::ranges::any_of(_links, [](const Link &link) {
               return link.worn && isReferenceNode(*link.at) && link.worn->hasSeeThroughMesh();
           });
}

void ModelSceneNode::setMainTexture(std::shared_ptr<Texture> texture) {
    for (auto &child : _children) {
        if (child->type() == SceneNodeType::Dummy || child->type() == SceneNodeType::Mesh) {
            static_cast<ModelNodeSceneNode *>(child)->setMainTexture(texture);
        }
    }
}

void ModelSceneNode::setEnvironmentMap(std::shared_ptr<Texture> texture) {
    for (auto &child : _children) {
        if (child->type() == SceneNodeType::Dummy || child->type() == SceneNodeType::Mesh) {
            static_cast<ModelNodeSceneNode *>(child)->setEnvironmentMap(texture);
        }
    }
}

// Whether an animation reaches any node of a model below its root.
static bool animationReachesModel(const Animation &anim, const ModelNode &modelRoot) {
    const auto &tree = anim.tree();
    return !tree.empty() && std::ranges::any_of(modelRoot.children(), [&tree](const auto &child) {
        return tree.findChild(0, child->number()).has_value();
    });
}

static bool shouldReuseExternalAnimationForAttachment(
    const Animation &anim,
    const ModelSceneNode &attachedModel,
    const AnimationProperties &properties) {
    if (attachedModel.usage() != ModelUsage::Creature) {
        return false;
    }
    // Upstream drives ordinary body animations into every composite creature
    // attachment. External stunt clips are different: only a clip that
    // reaches the attachment may replace its local animation or overlay
    // channels.
    return !(properties.flags & AnimationFlags::external) ||
           animationReachesModel(anim, *attachedModel.model().rootNode());
}

void ModelSceneNode::setBumpedOutShell(std::shared_ptr<Texture> texture, float offset) {
    _bumpedOutShellTexture = std::move(texture);
    _bumpedOutShellOffset = offset;
}

void ModelSceneNode::clearBumpedOutShell() {
    _bumpedOutShellTexture.reset();
    _bumpedOutShellOffset = 0.0f;
}

void ModelSceneNode::playAnimation(const std::string &name, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    auto anim = _model->getAnimation(name);
    if (anim) {
        playAnimation(std::move(anim), std::move(lipAnim), std::move(properties));
    }
}

void ModelSceneNode::playAnimation(std::shared_ptr<Animation> anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    // An animation of this model's chain plays at the chain's scale for it; a
    // caller playing an animation of another model gives that model's scale.
    if (properties.scale == 0.0f) {
        properties.scale = _model->animationScaleFor(*anim);
    }

    if (properties.flags & AnimationFlags::layer) {
        playLayer(anim, lipAnim, properties);
    } else {
        // Return if same animation is already playing
        auto base = baseAnimationChannel();
        if (base && base->get().anim == anim && base->get().lipAnim == lipAnim && base->get().properties == properties) {
            return;
        }
        playBase(anim, lipAnim, properties);
    }

    // Optionally propagate animation to attachments
    if (properties.flags & AnimationFlags::propagate) {
        forEachWorn([&](ModelSceneNode &attachedModel) {
            if (shouldReuseExternalAnimationForAttachment(
                    *anim, attachedModel, properties)) {
                // External stunt models include facial tracks for the live
                // appearance head, but that head has no local stunt clip.
                // Reuse the proxy animation where its nodes pair with the
                // head's. The head animates from its neck down, so the
                // clip's placement root does not move it.
                attachedModel.playAnimation(anim, lipAnim, properties);
                return;
            }
            // Attachments have their own animation sets. Resolve by name so
            // an unrelated body animation cannot replace a weapon's local
            // state animation (for example, a lightsaber's "off" pose). The
            // attachment's own animation plays at its own chain's scale.
            auto attachedProperties = properties;
            attachedProperties.scale = 0.0f;
            attachedModel.playAnimation(anim->name(), lipAnim, std::move(attachedProperties));
        });
    }
}

void ModelSceneNode::AnimationChannel::startAt(float startTime) {
    const float length = channelLength(*this);
    if (startTime > 0.0f) {
        time = (properties.flags & AnimationFlags::loop) && length > 0.0f ? std::fmod(startTime, length) : startTime;
    } else {
        time = properties.speed < 0.0f ? length : 0.0f;
    }
    startEventsDue = startTime <= 0.0f && properties.speed != 0.0f;
    stateByIndex.clear();
}

// A layer goes on top of the other layers and removes nothing. A layer already
// running the same animation is moved on top and goes on from where it is; one
// that has finished and is blending out blends back in from its current
// weight, a loop asked for again going on from where it is and anything else
// starting over.
void ModelSceneNode::playLayer(const std::shared_ptr<Animation> &anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    const size_t layers = layerCount();
    for (size_t i = 0; i < layers; ++i) {
        if (_animChannels[i].anim != anim) {
            continue;
        }
        AnimationChannel running = std::move(_animChannels[i]);
        _animChannels.erase(_animChannels.begin() + static_cast<std::ptrdiff_t>(i));
        const bool startOver = running.finished &&
                               (!(running.properties.flags & AnimationFlags::loop) || !(properties.flags & AnimationFlags::loop));
        running.finished = false;
        running.lipAnim = std::move(lipAnim);
        running.properties = std::move(properties);
        if (startOver) {
            running.startAt(0.0f);
        }
        _animChannels.insert(_animChannels.begin(), std::move(running));
        return;
    }
    AnimationChannel channel {anim, std::move(lipAnim), std::move(properties)};
    channel.weight = 0.0f;
    _animChannels.insert(_animChannels.begin(), std::move(channel));
}

// Anything but a layer replaces or blends into the base channels only; the
// layers stay on top of it.
void ModelSceneNode::playBase(const std::shared_ptr<Animation> &anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    const size_t layers = layerCount();
    std::vector<AnimationChannel> layerChannels(
        std::make_move_iterator(_animChannels.begin()),
        std::make_move_iterator(_animChannels.begin() + static_cast<std::ptrdiff_t>(layers)));
    _animChannels.erase(_animChannels.begin(), _animChannels.begin() + static_cast<std::ptrdiff_t>(layers));

    AnimationBlendMode blendMode = getAnimationBlendMode(properties.flags);

    switch (blendMode) {
    case AnimationBlendMode::Single:
        // In Single mode, clear channels and add animation on top
        _animChannels.clear();
        _animChannels.insert(_animChannels.begin(), AnimationChannel(anim, lipAnim, properties));
        break;

    case AnimationBlendMode::Blend: {
        // The new animation plays from its start time and blends in over its
        // transition time from the pose the model shows.
        bool transition = false;
        if (!_animChannels.empty()) {
            AnimationChannel &replaced = _animChannels[0];
            // A clip replaced while it blends in holds its nodes, and their
            // values, where they show beneath the layers, so those the new
            // clip does not key stay there.
            if (replaced.transition) {
                for (uint32_t index = 0; index < replaced.stateByIndex.size(); ++index) {
                    AnimationState &state = replaced.stateByIndex[index];
                    if (state.flags & AnimationStateFlags::transform) {
                        state.transform = basePose(index, *_nodes[index]);
                    }
                    const AnimationState &shown = keptState(_baseValuesByIndex, index);
                    AnimationState held;
                    takeAnimationStates(held, shown, false);
                    held.floatsKeyed &= state.floatsKeyed;
                    held.vectorsKeyed &= state.vectorsKeyed;
                    takeAnimationStates(state, held, false);
                }
            }
            replaced.freeze = true;
            replaced.transition = false;
            // A model moved to new staging starts the new clip in full.
            transition = !_skipTransitions;
        }
        _animChannels.insert(_animChannels.begin(), AnimationChannel(anim, lipAnim, properties));
        if (transition) {
            _animChannels[0].transition = true;
            _animChannels[0].weight = 0.0f;
        }
        while (_animChannels.size() > 2ll) {
            _animChannels.pop_back();
        }
        break;
    }

    case AnimationBlendMode::Overlay:
        // In Overlay mode, clear channels only if previous mode is not
        // Overlay and add animation on top
        if (_animBlendMode != AnimationBlendMode::Overlay) {
            _animChannels.clear();
        }
        _animChannels.insert(_animChannels.begin(), AnimationChannel(anim, lipAnim, properties));
        break;

    default:
        break;
    }

    _animBlendMode = blendMode;

    _animChannels.insert(_animChannels.begin(),
                         std::make_move_iterator(layerChannels.begin()),
                         std::make_move_iterator(layerChannels.end()));
}

size_t ModelSceneNode::layerCount() const {
    size_t count = 0;
    while (count < _animChannels.size() && (_animChannels[count].properties.flags & AnimationFlags::layer)) {
        ++count;
    }
    return count;
}

std::optional<std::reference_wrapper<const ModelSceneNode::AnimationChannel>> ModelSceneNode::baseAnimationChannel() const {
    const size_t layers = layerCount();
    if (layers == _animChannels.size()) {
        return std::nullopt;
    }
    return _animChannels[layers];
}

bool ModelSceneNode::removeAnimation(const std::string &name) {
    std::string lower(boost::to_lower_copy(name));
    bool removed = false;
    for (auto it = _animChannels.begin(); it != _animChannels.end();) {
        if (it->anim && it->anim->name() == lower) {
            it = _animChannels.erase(it);
            removed = true;
            continue;
        }
        ++it;
    }
    if (removed && !baseAnimationChannel()) {
        _animBlendMode = AnimationBlendMode::Single;
    }
    return removed;
}

bool ModelSceneNode::fadeOutLayer(const std::string &name) {
    auto lower = boost::to_lower_copy(name);
    bool found = false;
    const size_t layers = layerCount();
    for (size_t i = 0; i < layers; ++i) {
        if (_animChannels[i].anim->name() != lower) {
            continue;
        }
        _animChannels[i].finished = true;
        found = true;
    }
    return found;
}

void ModelSceneNode::removeLayers() {
    _animChannels.erase(_animChannels.begin(), _animChannels.begin() + static_cast<std::ptrdiff_t>(layerCount()));
}

void ModelSceneNode::skipTransitions() {
    for (size_t i = layerCount(); i < _animChannels.size(); ++i) {
        if (_animChannels[i].transition) {
            _animChannels[i].transition = false;
            _animChannels[i].weight = 1.0f;
        }
    }
    _skipTransitions = true;
    forEachWorn([](ModelSceneNode &worn) { worn.skipTransitions(); });
}

bool ModelSceneNode::isAnimationPlaying(const std::string &name) const {
    std::string lower(boost::to_lower_copy(name));
    for (const auto &channel : _animChannels) {
        if (channel.anim && channel.anim->name() == lower) {
            return true;
        }
    }
    return false;
}

bool ModelSceneNode::restartAnimation(const std::string &name) {
    auto anim = _model->getAnimation(name);
    if (!anim) {
        return false;
    }
    auto channel = std::find_if(_animChannels.begin(), _animChannels.end(), [&](const auto &channel) {
        return channel.anim == anim;
    });
    if (channel == _animChannels.end()) {
        return false;
    }

    channel->startAt(0.0f);
    channel->finished = false;
    return true;
}

void ModelSceneNode::endAnimationLoop(const std::string &name) {
    auto lower = boost::to_lower_copy(name);
    for (size_t i = layerCount(); i < _animChannels.size(); ++i) {
        auto &channel = _animChannels[i];
        if (channel.anim && channel.anim->name() == lower) {
            channel.properties.flags = (channel.properties.flags & ~AnimationFlags::loop) | AnimationFlags::hold;
        }
    }
    forEachWorn([&name](ModelSceneNode &worn) { worn.endAnimationLoop(name); });
}

ModelSceneNode::AnimationBlendMode ModelSceneNode::getAnimationBlendMode(int flags) {
    return (flags & AnimationFlags::blend) ? AnimationBlendMode::Blend : ((flags & AnimationFlags::overlay) ? AnimationBlendMode::Overlay : AnimationBlendMode::Single);
}

void ModelSceneNode::updateAnimations(float dt) {
    R_PROFILE_ZONE("ModelSceneNode::updateAnimations");
    // Erase finished layers once they have blended out, whether they finished
    // or were faded out: a layer never holds its last pose.
    const auto layersEnd = _animChannels.begin() + static_cast<std::ptrdiff_t>(layerCount());
    auto layersToErase = std::remove_if(_animChannels.begin(), layersEnd, [](auto &channel) {
        return channel.finished && (channel.weight <= 0.0f || layerTransitionTime(channel) <= 0.0f);
    });
    _animChannels.erase(layersToErase, layersEnd);
    const size_t layers = layerCount();

    // Erase finished base channels
    switch (_animBlendMode) {
    case AnimationBlendMode::Single:
    case AnimationBlendMode::Overlay: {
        auto firstBase = _animChannels.begin() + static_cast<std::ptrdiff_t>(layers);
        auto channelsToErase = std::remove_if(firstBase, _animChannels.end(), [](auto &channel) { return channel.finished && (channel.properties.flags & AnimationFlags::fireForget); });
        _animChannels.erase(channelsToErase, _animChannels.end());
        break;
    }
    case AnimationBlendMode::Blend:
        if (_animChannels.size() > layers + 1 && !_animChannels[layers].transition) {
            _animChannels.pop_back();
        }
        // A clip that ends while it blends in keeps its last pose until it is
        // fully in, so the one beneath does not show again.
        if (_animChannels.size() > layers && _animChannels[layers].finished && !_animChannels[layers].transition &&
            !(_animChannels[layers].properties.flags & AnimationFlags::hold)) {
            _animChannels.erase(_animChannels.begin() + static_cast<std::ptrdiff_t>(layers));
        }
        break;
    default:
        break;
    }

    if (_animChannels.empty()) {
        playAnimation("default", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
        return;
    }

    // A frozen channel pulls nothing: its nodes stay where they are.
    for (auto &channel : _animChannels) {
        if (!channel.anim) {
            continue;
        }
        if (channel.freeze) {
            channel.pull = 0.0f;
        } else {
            updateAnimationChannel(channel, dt);
        }
    }

    // Apply states and compute bone transforms only when this model is not culled
    if (!_culled) {
        applyAnimationStates(layerCount());
        // The look-at reads the head's absolute transform, so the pose must
        // be in place first.
        computeAbsoluteTransforms();
        applyLookAt(dt);
    }
}

// Head look-at

static constexpr float kLookAtBlendTime = 0.25f;
// How long a bone let go takes to ease into its animated pose.
static constexpr float kLookAtReleaseTime = 0.125f;
static constexpr float kMaxLookAtArc = 89.0f;
// Shorter than this, a direction to look along has no length.
static constexpr float kMinLookLength = 1e-4f;

bool ModelSceneNode::beginLookAt(const std::string &bone, float arcH, float arcV, bool returnViaRest) {
    auto node = _nodeByName.find(bone);
    if (node == _nodeByName.end()) {
        endLookAt();
        return false;
    }
    LookAt look;
    look.bone = bone;
    look.arcH = std::min(kMaxLookAtArc, std::abs(arcH));
    look.arcV = std::min(kMaxLookAtArc, std::abs(arcV));
    look.returnViaRest = returnViaRest;
    // The turn starts from wherever the bone is now.
    NodePose pose;
    splitNodePose(node->second->localTransform(), pose);
    look.rotation = pose.rotation;
    look.point = glm::vec3(node->second->absoluteTransform()[3]);
    _lookAt = std::move(look);
    return true;
}

void ModelSceneNode::setLookAtPoint(const glm::vec3 &point) {
    if (_lookAt && !_lookAt->returning) {
        _lookAt->point = point;
    }
}

void ModelSceneNode::endLookAt() {
    if (!_lookAt || _lookAt->returning) {
        return;
    }
    _lookAt->returning = true;
    _lookAt->returnTime = 0.0f;
    _lookAt->returnFrom = _lookAt->rotation;
}

// The bone's rotation becomes a yaw toward the point, then a pitch toward it,
// each held within its arc. The yaw is the level turn from where the bone
// faces to where the point lies, and the pitch the point's height. The bone
// closes the gap over a quarter-second time constant, so it turns at the same
// pace at any frame rate.
void ModelSceneNode::applyLookAt(float dt) {
    if (!_lookAt) {
        return;
    }
    R_PROFILE_ZONE("ModelSceneNode::applyLookAt");
    // A model without the bone ends the look.
    auto node = _nodeByName.find(_lookAt->bone);
    if (node == _nodeByName.end()) {
        _lookAt.reset();
        return;
    }
    auto &bone = *node->second;
    auto &look = *_lookAt;
    // The look turns the bone; it keeps the bone's place and size. A bone with
    // no size keeps the look's turn.
    NodePose shown;
    shown.rotation = look.rotation;
    splitNodePose(bone.localTransform(), shown);
    const auto turnBone = [&bone, &look, &shown]() {
        look.lastSet = joinNodePose({.translation = shown.translation, .rotation = look.rotation, .scale = shown.scale});
        bone.setLocalTransform(look.lastSet);
    };
    if (look.returning) {
        // A look that returns via rest first turns the bone back to rest. The
        // bone then eases from where the look left it into its animated pose,
        // and is let go. A bone no clip moved this frame still shows what the
        // look last set; its animated pose is then rest.
        look.returnTime += dt;
        const glm::quat rest {1.0f, 0.0f, 0.0f, 0.0f};
        const float turnTime = look.returnViaRest ? kLookAtBlendTime : 0.0f;
        float release = 0.0f;
        if (look.returnTime < turnTime) {
            look.rotation = glm::slerp(look.returnFrom, rest, look.returnTime / turnTime);
        } else {
            release = std::min(1.0f, (look.returnTime - turnTime) / kLookAtReleaseTime);
            const glm::quat animated = bone.localTransform() == look.lastSet ? rest : shown.rotation;
            look.rotation = glm::slerp(look.returnViaRest ? rest : look.returnFrom, animated, release);
        }
        turnBone();
        if (release >= 1.0f) {
            _lookAt.reset();
        }
        return;
    }
    // Measure from the pose the look held last frame.
    turnBone();
    const glm::mat4 &world = bone.absoluteTransform();
    const glm::vec3 toPoint {look.point - glm::vec3 {world[3]}};
    // A point on the bone itself gives no direction, so the look stays as it
    // is. A bone facing straight up or down, or a point straight above or
    // below, gives no level turn.
    if (glm::length(toPoint) <= kMinLookLength) {
        return;
    }
    const glm::vec3 forward {world * glm::vec4 {0.0f, 1.0f, 0.0f, 0.0f}};
    const glm::vec3 direction {glm::normalize(toPoint)};
    const glm::vec3 levelForward {forward.x, forward.y, 0.0f};
    const glm::vec3 levelDirection {direction.x, direction.y, 0.0f};
    const glm::quat arc = glm::length(levelForward) > kMinLookLength && glm::length(levelDirection) > kMinLookLength
                              ? glm::rotation(glm::normalize(levelForward), glm::normalize(levelDirection))
                              : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 turned {(arc * look.rotation) * glm::vec3 {0.0f, 1.0f, 0.0f}};
    const float yaw = glm::degrees(std::atan2(-turned.x, turned.y));
    const float pitch = glm::degrees(std::asin(glm::clamp(direction.z, -1.0f, 1.0f)));
    const float clampedYaw = glm::clamp(yaw, -look.arcH, look.arcH);
    const float clampedPitch = glm::clamp(pitch, -look.arcV, look.arcV);
    const glm::quat target =
        glm::angleAxis(glm::radians(clampedYaw), glm::vec3(0.0f, 0.0f, 1.0f)) *
        glm::angleAxis(glm::radians(clampedPitch), glm::vec3(1.0f, 0.0f, 0.0f));
    look.rotation = glm::slerp(look.rotation, target, 1.0f - std::exp(-dt / kLookAtBlendTime));
    turnBone();
}

// END Head look-at

void ModelSceneNode::setHologramTexture(std::shared_ptr<Texture> texture) {
    _hologramTexture = std::move(texture);
    forEachWorn([this](ModelSceneNode &worn) { worn.setHologramTexture(_hologramTexture); });
}

void ModelSceneNode::setHiliteColor(std::optional<glm::vec3> color) {
    _hiliteColor = color;
    forEachWorn([&color](ModelSceneNode &worn) { worn.setHiliteColor(color); });
}

// The share of its remaining way to a clip's pose that a node covers while the
// clip's weight goes from weightBefore to weightAfter. At kReferenceFrameRate
// each frame closes as much of the gap as the weight it reaches, leaving the
// product of (1 - weight) over those frames. Its closed form in Gamma functions
// extends that product between frames, so the course is the same at any frame rate.
static float transitionPull(float transitionTime, float weightBefore, float weightAfter) {
    if (weightAfter >= 1.0f) {
        return 1.0f;
    }
    const double frames = static_cast<double>(transitionTime) * kReferenceFrameRate;
    const double before = weightBefore * frames;
    const double after = weightAfter * frames;
    const double logLeft = after > before
                               ? std::lgamma(frames - before) - std::lgamma(frames - after) - (after - before) * std::log(frames)
                               : std::lgamma(frames - after + 1.0) - std::lgamma(frames - before + 1.0) - (before - after) * std::log(frames);
    return static_cast<float>(1.0 - std::exp(logLeft));
}

void ModelSceneNode::updateAnimationChannel(AnimationChannel &channel, float dt) {
    // Take length from the lip animation, if any
    float length = channelLength(channel);
    bool backwards = channel.properties.speed < 0.0f;

    // Advance time; a channel played backwards runs from its end to its start.
    // A loop that runs past an end carries the time it ran over into its next
    // round, up to a whole round.
    float oldTime = channel.time;
    // The first step takes in the events right where the channel starts.
    const bool starts = channel.startEventsDue && channel.properties.speed * dt != 0.0f;
    channel.startEventsDue = channel.startEventsDue && !starts;
    const bool loop = channel.properties.flags & AnimationFlags::loop;
    float time = channel.time + channel.properties.speed * dt;
    const bool wrapped = loop && (backwards ? time < 0.0f : time > length);
    if (wrapped) {
        time = backwards ? glm::max(0.0f, time + length) : glm::min(length, time - length);
    }
    channel.time = glm::clamp(time, 0.0f, length);

    // A channel blending in reaches full weight over its transition time.
    if (channel.transition) {
        float transitionTime = channel.anim->transitionTime();
        const float weight = transitionTime > 0.0f ? glm::min(1.0f, channel.weight + dt / transitionTime) : 1.0f;
        channel.pull = transitionPull(transitionTime, channel.weight, weight);
        channel.weight = weight;
        channel.transition = weight < 1.0f;
    }

    // Signal events between previous and current time, round the end of a
    // loop that wrapped. A detonate event reaches every emitter, so those that
    // a clip has at one moment, one for each emitter, are a single detonation.
    std::optional<float> detonatedAt;
    for (auto &event : channel.anim->events()) {
        bool passed;
        if (wrapped) {
            passed = backwards ? (event.time < oldTime || event.time >= channel.time)
                               : (event.time > oldTime || event.time <= channel.time);
        } else {
            passed = backwards ? (event.time < oldTime && event.time >= channel.time)
                               : (event.time > oldTime && event.time <= channel.time);
        }
        if (passed || (starts && event.time == oldTime)) {
            if (event.name == kDetonateEvent) {
                if (detonatedAt == event.time) {
                    continue;
                }
                detonatedAt = event.time;
            }
            signalEvent(event.name);
        }
    }

    // Compute animation states only when this model is not culled.
    if (!_culled) {
        computeAnimationStates(channel);
    }

    if (wrapped) {
        rearmSingleEmitters(channel.anim->root());
    } else if (!loop && channel.time == (backwards ? 0.0f : length)) {
        channel.finished = true;
    }

    // A layer blends in over its transition time and, once finished, blends
    // out over it again; without a transition time it is shown in full.
    if (channel.properties.flags & AnimationFlags::layer) {
        const float transitionTime = layerTransitionTime(channel);
        if (transitionTime <= 0.0f) {
            channel.weight = 1.0f;
        } else {
            const float weight = channel.finished ? glm::max(0.0f, channel.weight - dt / transitionTime)
                                                  : glm::min(1.0f, channel.weight + dt / transitionTime);
            channel.pull = transitionPull(transitionTime, channel.weight, weight);
            channel.weight = weight;
        }
    }
}

void ModelSceneNode::rearmSingleEmitters(const std::string &animationRoot) {
    for (auto *emitter : _emitters) {
        if (doesNodeHaveAncestor(emitter->modelNode(), animationRoot)) {
            emitter->rearmSingle();
        }
    }
}

// The values besides the transform an animation keys on each kind of part,
// in the order an AnimationState holds them; an emitter lists its own.
static constexpr ControllerType kMeshFloatKeys[] {ControllerTypes::alpha};
static constexpr ControllerType kMeshVectorKeys[] {ControllerTypes::selfIllumColor};
static constexpr ControllerType kLightFloatKeys[] {ControllerTypes::radius, ControllerTypes::multiplier};
static constexpr ControllerType kLightVectorKeys[] {ControllerTypes::color};

struct AnimatedKeys {
    const ControllerType *floats {nullptr};
    size_t floatCount {0};
    const ControllerType *vectors {nullptr};
    size_t vectorCount {0};
};

static AnimatedKeys animatedKeys(SceneNodeType kind) {
    switch (kind) {
    case SceneNodeType::Mesh:
        return {kMeshFloatKeys, std::size(kMeshFloatKeys), kMeshVectorKeys, std::size(kMeshVectorKeys)};
    case SceneNodeType::Light:
        return {kLightFloatKeys, std::size(kLightFloatKeys), kLightVectorKeys, std::size(kLightVectorKeys)};
    case SceneNodeType::Emitter:
        return {EmitterSceneNode::kAnimatedFloats, std::size(EmitterSceneNode::kAnimatedFloats),
                EmitterSceneNode::kAnimatedVectors, std::size(EmitterSceneNode::kAnimatedVectors)};
    default:
        return {};
    }
}

// A value of a part an animation keys, by its controller (animatedKeys); a
// controller the part's kind does not take reads 0 and sets nothing.
static float animatedFloat(const SceneNode &node, ControllerType type) {
    switch (node.type()) {
    case SceneNodeType::Mesh:
        return type == ControllerTypes::alpha ? static_cast<const MeshSceneNode &>(node).alpha() : 0.0f;
    case SceneNodeType::Light: {
        auto &light = static_cast<const LightSceneNode &>(node);
        switch (type) {
        case ControllerTypes::radius:
            return light.radius();
        case ControllerTypes::multiplier:
            return light.multiplier();
        default:
            return 0.0f;
        }
    }
    case SceneNodeType::Emitter:
        return static_cast<const EmitterSceneNode &>(node).animatedFloat(type);
    default:
        return 0.0f;
    }
}

static glm::vec3 animatedVector(const SceneNode &node, ControllerType type) {
    switch (node.type()) {
    case SceneNodeType::Mesh:
        return type == ControllerTypes::selfIllumColor ? static_cast<const MeshSceneNode &>(node).selfIllumColor() : glm::vec3(0.0f);
    case SceneNodeType::Light:
        return type == ControllerTypes::color ? static_cast<const LightSceneNode &>(node).color() : glm::vec3(0.0f);
    case SceneNodeType::Emitter:
        return static_cast<const EmitterSceneNode &>(node).animatedVector(type);
    default:
        return glm::vec3(0.0f);
    }
}

static void setAnimatedFloat(SceneNode &node, ControllerType type, float value) {
    switch (node.type()) {
    case SceneNodeType::Mesh:
        if (type == ControllerTypes::alpha) {
            static_cast<MeshSceneNode &>(node).setAlpha(value);
        }
        break;
    case SceneNodeType::Light: {
        auto &light = static_cast<LightSceneNode &>(node);
        switch (type) {
        case ControllerTypes::radius:
            light.setRadius(value);
            break;
        case ControllerTypes::multiplier:
            light.setMultiplier(value);
            break;
        default:
            break;
        }
        break;
    }
    case SceneNodeType::Emitter:
        static_cast<EmitterSceneNode &>(node).setAnimatedFloat(type, value);
        break;
    default:
        break;
    }
}

static void setAnimatedVector(SceneNode &node, ControllerType type, const glm::vec3 &value) {
    switch (node.type()) {
    case SceneNodeType::Mesh:
        if (type == ControllerTypes::selfIllumColor) {
            static_cast<MeshSceneNode &>(node).setSelfIllumColor(value);
        }
        break;
    case SceneNodeType::Light:
        if (type == ControllerTypes::color) {
            static_cast<LightSceneNode &>(node).setColor(value);
        }
        break;
    case SceneNodeType::Emitter:
        static_cast<EmitterSceneNode &>(node).setAnimatedVector(type, value);
        break;
    default:
        break;
    }
}

// An animation's nodes pair with a model's by node number, walking down from
// the roots, which always pair: a model node takes the track of the animation
// node with its number among the children of the animation node its parent
// took. Models record the numbers of the nodes they share with their
// supermodel, so a node the model adds, even under a supermodel node's name,
// is never animated by the supermodel's animations.
//
// An animation moves the model nodes its node tree pairs with, from the
// model's animation root down (ModelNode::isAnimated). The root the
// animation names limited its node tree to that node's branch when it was
// made, so it limits nothing here: a root the model lacks leaves the
// animation whole.
void ModelSceneNode::matchTracks(const ModelNode &modelNode, const AnimationTree &animTree, uint32_t animIndex, std::vector<NodeTracks> &tracks) const {
    if (modelNode.isAnimated()) {
        const auto &animNode = animTree.nodes()[animIndex];
        NodeTracks node;
        node.index = modelNode.index();
        node.position = animTree.findTrack<glm::vec3>(animNode, ControllerTypes::position);
        node.orientation = animTree.findTrack<glm::quat>(animNode, ControllerTypes::orientation);
        node.scale = animTree.findTrack<float>(animNode, ControllerTypes::scale);
        // A part takes the keys of its kind; the kinds share controller
        // numbers.
        const AnimatedKeys keys = animatedKeys(_nodes[node.index]->type());
        for (size_t i = 0; i < keys.floatCount; ++i) {
            if (auto *track = animTree.findTrack<float>(animNode, keys.floats[i])) {
                node.floats.emplace_back(i, track);
            }
        }
        for (size_t i = 0; i < keys.vectorCount; ++i) {
            if (auto *track = animTree.findTrack<glm::vec3>(animNode, keys.vectors[i])) {
                node.vectors.emplace_back(i, track);
            }
        }
        if (node.position || node.orientation || node.scale || !node.floats.empty() || !node.vectors.empty()) {
            tracks.push_back(std::move(node));
        }
    }
    for (auto &child : modelNode.children()) {
        if (const auto animChild = animTree.findChild(animIndex, child->number())) {
            matchTracks(*child, animTree, *animChild, tracks);
        }
    }
}

void ModelSceneNode::computeAnimationStates(AnimationChannel &channel) {
    const AnimationTree &animTree = channel.anim->tree();
    if (!channel.tracks) {
        channel.tracks.emplace();
        // An animation without nodes animates none.
        if (!animTree.empty()) {
            matchTracks(*_model->rootNode(), animTree, 0, *channel.tracks);
        }
    }
    if (channel.tracks->empty()) {
        return;
    }
    const float time = channel.time;

    // Lip shape n is the talk animation's pose at n + 1 of its sixteenths:
    // the last shape is its last frame.
    uint8_t leftShape = 0;
    uint8_t rightShape = 0;
    float factor = 0.0f;
    const bool shaped = channel.lipAnim && channel.lipAnim->getKeyframes(time, leftShape, rightShape, factor);
    const float shapeLength = channel.anim->length() / static_cast<float>(kNumLipShapes);
    const float leftShapeTime = (leftShape + 1) * shapeLength;
    const float rightShapeTime = (rightShape + 1) * shapeLength;

    channel.stateByIndex.resize(_nodes.size());
    for (const NodeTracks &node : *channel.tracks) {
        AnimationState &state = channel.stateByIndex[node.index];
        const ModelNode &modelNode = _nodes[node.index]->modelNode();
        glm::vec3 position(modelNode.restPosition());
        glm::quat orientation(modelNode.restOrientation());
        float scale = 1.0f;
        state.flags = 0;
        state.floatsKeyed = 0;
        state.vectorsKeyed = 0;
        if (channel.lipAnim) {
            if (shaped && node.position) {
                glm::vec3 left {0.0f};
                glm::vec3 right {0.0f};
                animTree.valueAtTime(*node.position, leftShapeTime, left);
                animTree.valueAtTime(*node.position, rightShapeTime, right);
                position += channel.properties.scale * glm::mix(left, right, factor);
                state.flags |= AnimationStateFlags::transform;
            }
            if (shaped && node.orientation) {
                glm::quat left {1.0f, 0.0f, 0.0f, 0.0f};
                glm::quat right {1.0f, 0.0f, 0.0f, 0.0f};
                animTree.valueAtTime(*node.orientation, leftShapeTime, left);
                animTree.valueAtTime(*node.orientation, rightShapeTime, right);
                orientation = glm::slerp(left, right, factor);
                state.flags |= AnimationStateFlags::transform;
            }
        } else {
            if (node.position) {
                glm::vec3 offset {0.0f};
                animTree.valueAtTime(*node.position, time, offset);
                position += channel.properties.scale * offset;
                state.flags |= AnimationStateFlags::transform;
            }
            if (node.orientation) {
                animTree.valueAtTime(*node.orientation, time, orientation);
                state.flags |= AnimationStateFlags::transform;
            }
            if (node.scale) {
                animTree.valueAtTime(*node.scale, time, scale);
                state.flags |= AnimationStateFlags::transform;
            }
        }
        // A node's scale sizes the node and what hangs from it, not its
        // place under its parent.
        if (state.flags & AnimationStateFlags::transform) {
            state.transform = joinNodePose({.translation = position, .rotation = orientation, .scale = glm::vec3(scale)});
        }
        for (const auto &[i, track] : node.floats) {
            animTree.valueAtTime(*track, time, state.floats[i]);
            state.floatsKeyed |= 1u << i;
        }
        for (const auto &[i, track] : node.vectors) {
            animTree.valueAtTime(*track, time, state.vectors[i]);
            state.vectorsKeyed |= 1u << i;
        }
    }
}

// The pose kept for the node of an index, or null.
static const glm::mat4 *keptPose(const std::vector<std::optional<glm::mat4>> &poses, uint32_t index) {
    return index < poses.size() && poses[index] ? &*poses[index] : nullptr;
}

// Where the pose of the node of an index is kept, made on first use.
static std::optional<glm::mat4> &keptPoseSlot(std::vector<std::optional<glm::mat4>> &poses, uint32_t index) {
    if (index >= poses.size()) {
        poses.resize(static_cast<size_t>(index) + 1);
    }
    return poses[index];
}

glm::mat4 ModelSceneNode::basePose(uint32_t index, const SceneNode &node) const {
    const glm::mat4 *pose = keptPose(_basePoseByIndex, index);
    return pose ? *pose : node.localTransform();
}

// The transform a factor of the way from one transform to another. A side
// with no size has no turn of its own, and takes the other side's.
static glm::mat4 blendTransforms(const glm::mat4 &from, const glm::mat4 &to, float factor) {
    NodePose start;
    NodePose end;
    const bool startTurned = splitNodePose(from, start);
    const bool endTurned = splitNodePose(to, end);
    if (!startTurned) {
        start.rotation = end.rotation;
    }
    if (!endTurned) {
        end.rotation = start.rotation;
    }
    return joinNodePose({.translation = glm::mix(start.translation, end.translation, factor),
                         .rotation = glm::slerp(start.rotation, end.rotation, factor),
                         .scale = glm::mix(start.scale, end.scale, factor)});
}

void ModelSceneNode::takeAnimationStates(AnimationState &into, const AnimationState &from, bool onlyMissing) {
    // Every kind's list fits an AnimationState, and its masks hold a bit for
    // each place.
    static_assert(kMaxAnimatedFloats <= 32 && kMaxAnimatedVectors <= 32);
    static_assert(std::size(kMeshFloatKeys) <= kMaxAnimatedFloats && std::size(kMeshVectorKeys) <= kMaxAnimatedVectors);
    static_assert(std::size(kLightFloatKeys) <= kMaxAnimatedFloats && std::size(kLightVectorKeys) <= kMaxAnimatedVectors);
    static_assert(std::size(EmitterSceneNode::kAnimatedFloats) <= kMaxAnimatedFloats);
    static_assert(std::size(EmitterSceneNode::kAnimatedVectors) <= kMaxAnimatedVectors);
    // Clips key no values on most nodes.
    if (!from.floatsKeyed && !from.vectorsKeyed) {
        return;
    }
    for (size_t i = 0; i < kMaxAnimatedFloats; ++i) {
        const uint32_t bit = 1u << i;
        if ((from.floatsKeyed & bit) && !(onlyMissing && (into.floatsKeyed & bit))) {
            into.floatsKeyed |= bit;
            into.floats[i] = from.floats[i];
        }
    }
    for (size_t i = 0; i < kMaxAnimatedVectors; ++i) {
        const uint32_t bit = 1u << i;
        if ((from.vectorsKeyed & bit) && !(onlyMissing && (into.vectorsKeyed & bit))) {
            into.vectorsKeyed |= bit;
            into.vectors[i] = from.vectors[i];
        }
    }
}

// The value at place i of a part's floats, or vectors, kept in \p kept, or
// else what \p node shows.
static float keptFloat(const ModelSceneNode::AnimationState &kept, const SceneNode &node, const AnimatedKeys &keys, size_t i) {
    return (kept.floatsKeyed & (1u << i)) ? kept.floats[i] : animatedFloat(node, keys.floats[i]);
}

static glm::vec3 keptVector(const ModelSceneNode::AnimationState &kept, const SceneNode &node, const AnimatedKeys &keys, size_t i) {
    return (kept.vectorsKeyed & (1u << i)) ? kept.vectors[i] : animatedVector(node, keys.vectors[i]);
}

// Pulls each value \p to keys into \p into by \p pull, from \p from's or,
// where \p from has none, from what \p node shows, as a clip blending in
// pulls a node's transform.
static void pullAnimatedValues(ModelSceneNode::AnimationState &into, const ModelSceneNode::AnimationState &to,
                               const ModelSceneNode::AnimationState &from, const SceneNode &node, float pull) {
    const AnimatedKeys keys = animatedKeys(node.type());
    for (size_t i = 0; i < keys.floatCount; ++i) {
        if (to.floatsKeyed & (1u << i)) {
            into.floatsKeyed |= 1u << i;
            into.floats[i] = glm::mix(keptFloat(from, node, keys, i), to.floats[i], pull);
        }
    }
    for (size_t i = 0; i < keys.vectorCount; ++i) {
        if (to.vectorsKeyed & (1u << i)) {
            into.vectorsKeyed |= 1u << i;
            into.vectors[i] = glm::mix(keptVector(from, node, keys, i), to.vectors[i], pull);
        }
    }
}

// Mixes each value \p layer keys into \p into as the layer does a node's
// transform: in full at full weight, its weight of the way from the value
// beneath, or, where nothing beneath keys it, pulled by its pull from where
// the layer left it last frame (\p shown), what the base gave it (\p base)
// or what \p node shows.
static void layerAnimatedValues(ModelSceneNode::AnimationState &into, const ModelSceneNode::AnimationState &layer,
                                const ModelSceneNode::AnimationState &shown, const ModelSceneNode::AnimationState &base,
                                const SceneNode &node, float weight, float pull) {
    const AnimatedKeys keys = animatedKeys(node.type());
    for (size_t i = 0; i < keys.floatCount; ++i) {
        const uint32_t bit = 1u << i;
        if (!(layer.floatsKeyed & bit)) {
            continue;
        }
        if (weight >= 1.0f) {
            into.floats[i] = layer.floats[i];
        } else if (into.floatsKeyed & bit) {
            into.floats[i] = glm::mix(into.floats[i], layer.floats[i], weight);
        } else {
            const float start = (shown.floatsKeyed & bit) ? shown.floats[i] : keptFloat(base, node, keys, i);
            into.floats[i] = glm::mix(start, layer.floats[i], pull);
        }
        into.floatsKeyed |= bit;
    }
    for (size_t i = 0; i < keys.vectorCount; ++i) {
        const uint32_t bit = 1u << i;
        if (!(layer.vectorsKeyed & bit)) {
            continue;
        }
        if (weight >= 1.0f) {
            into.vectors[i] = layer.vectors[i];
        } else if (into.vectorsKeyed & bit) {
            into.vectors[i] = glm::mix(into.vectors[i], layer.vectors[i], weight);
        } else {
            const glm::vec3 start = (shown.vectorsKeyed & bit) ? shown.vectors[i] : keptVector(base, node, keys, i);
            into.vectors[i] = glm::mix(start, layer.vectors[i], pull);
        }
        into.vectorsKeyed |= bit;
    }
}

// Keeps a part's values beneath the layers, as its pose is kept: what the
// base gave each, or, for one no layer keys, what the part shows; one only
// layers key keeps what it had, first what the part showed.
static void keepBaseValues(ModelSceneNode::AnimationState &kept, const ModelSceneNode::AnimationState &base,
                           uint32_t layeredFloats, uint32_t layeredVectors, const SceneNode &node) {
    const AnimatedKeys keys = animatedKeys(node.type());
    for (size_t i = 0; i < keys.floatCount; ++i) {
        const uint32_t bit = 1u << i;
        if (base.floatsKeyed & bit) {
            kept.floats[i] = base.floats[i];
        } else if (!(layeredFloats & bit) || !(kept.floatsKeyed & bit)) {
            kept.floats[i] = animatedFloat(node, keys.floats[i]);
        }
        kept.floatsKeyed |= bit;
    }
    for (size_t i = 0; i < keys.vectorCount; ++i) {
        const uint32_t bit = 1u << i;
        if (base.vectorsKeyed & bit) {
            kept.vectors[i] = base.vectors[i];
        } else if (!(layeredVectors & bit) || !(kept.vectorsKeyed & bit)) {
            kept.vectors[i] = animatedVector(node, keys.vectors[i]);
        }
        kept.vectorsKeyed |= bit;
    }
}

void ModelSceneNode::applyAnimationStates(size_t layers) {
    for (uint32_t index = 0; index < _nodes.size(); ++index) {
        auto *sceneNode = _nodes[index].get();
        const ModelNode &modelNode = sceneNode->modelNode();
        AnimationState combined;

        switch (_animBlendMode) {
        case AnimationBlendMode::Single:
        case AnimationBlendMode::Blend: {
            if (_animChannels.size() <= layers) {
                break;
            }
            const AnimationChannel &channel1 = _animChannels[layers];
            const AnimationState &state1 = keptState(channel1.stateByIndex, index);
            bool blend = _animBlendMode == AnimationBlendMode::Blend && channel1.transition && _animChannels.size() > layers + 1;
            if (blend) {
                const AnimationChannel &channel2 = _animChannels[layers + 1];
                const AnimationState &state2 = keptState(channel2.stateByIndex, index);
                // A channel blending in pulls each node it animates from where
                // the node is beneath the layers toward its own pose by its
                // pull, so the node closes most of the way well before the
                // weight is full.
                if (state1.flags & AnimationStateFlags::transform) {
                    combined.flags |= AnimationStateFlags::transform;
                    combined.transform = blendTransforms(basePose(index, *sceneNode), state1.transform, channel1.pull);
                } else if (state2.flags & AnimationStateFlags::transform) {
                    combined.flags |= AnimationStateFlags::transform;
                    combined.transform = state2.transform;
                }
                // Its values are pulled the same way, from what the base gave
                // them last frame; a value only the clip it replaces keys
                // holds that clip's.
                takeAnimationStates(combined, state2, false);
                pullAnimatedValues(combined, state1, keptState(_baseValuesByIndex, index), *sceneNode, channel1.pull);
            } else {
                if (state1.flags & AnimationStateFlags::transform) {
                    combined.flags |= AnimationStateFlags::transform;
                    combined.transform = state1.transform;
                }
                takeAnimationStates(combined, state1, false);
            }
            break;
        }
        case AnimationBlendMode::Overlay:
            for (size_t i = layers; i < _animChannels.size(); ++i) {
                const AnimationState &state = keptState(_animChannels[i].stateByIndex, index);
                if ((state.flags & AnimationStateFlags::transform) && !(combined.flags & AnimationStateFlags::transform)) {
                    combined.flags |= AnimationStateFlags::transform;
                    combined.transform = state.transform;
                }
                takeAnimationStates(combined, state, true);
            }
            break;
        default:
            break;
        }

        // The model's root is placed by the newest base clip, or in an overlay
        // by any base clip, that moves it, as a clip of another model placed
        // on it does (see matchTracks); otherwise it stands at rest,
        // not where the last such clip left it. A clip blending in that does
        // not move it pulls it back to rest over its transition.
        if (!modelNode.parent()) {
            bool moved = false;
            for (size_t i = layers; i < _animChannels.size() && !moved; ++i) {
                if (i > layers && _animBlendMode != AnimationBlendMode::Overlay) {
                    break;
                }
                moved = keptState(_animChannels[i].stateByIndex, index).flags & AnimationStateFlags::transform;
            }
            if (!moved) {
                const glm::mat4 rest = joinNodePose({.translation = modelNode.restPosition(), .rotation = modelNode.restOrientation()});
                const bool blendingIn = _animBlendMode == AnimationBlendMode::Blend && _animChannels.size() > layers + 1 && _animChannels[layers].transition;
                combined.flags |= AnimationStateFlags::transform;
                combined.transform = blendingIn ? blendTransforms(basePose(index, *sceneNode), rest, _animChannels[layers].pull) : rest;
            }
        }
        const bool baseMoved = combined.flags & AnimationStateFlags::transform;
        const glm::mat4 baseTransform = baseMoved ? combined.transform : sceneNode->localTransform();
        bool layered = false;
        const AnimationState baseValues = combined;
        uint32_t layeredFloats = 0;
        uint32_t layeredVectors = 0;

        // Layers go over the base from the oldest to the newest. Each mixes
        // the transform and the values of every node it animates with what
        // lies beneath by its weight or, where nothing beneath animates them,
        // pulls them from where the layer left them last frame by its pull.
        for (size_t i = layers; i-- > 0;) {
            AnimationChannel &channel = _animChannels[i];
            const AnimationState &state = keptState(channel.stateByIndex, index);
            if (state.flags & AnimationStateFlags::transform) {
                if (channel.weight >= 1.0f) {
                    combined.transform = state.transform;
                } else if (combined.flags & AnimationStateFlags::transform) {
                    combined.transform = blendTransforms(combined.transform, state.transform, channel.weight);
                } else {
                    const glm::mat4 *shown = keptPose(channel.shownByIndex, index);
                    const glm::mat4 from = shown ? *shown : basePose(index, *sceneNode);
                    combined.transform = blendTransforms(from, state.transform, channel.pull);
                }
                combined.flags |= AnimationStateFlags::transform;
                keptPoseSlot(channel.shownByIndex, index) = combined.transform;
                layered = true;
            }
            if (state.floatsKeyed || state.vectorsKeyed) {
                layerAnimatedValues(combined, state, keptState(channel.shownValuesByIndex, index),
                                    keptState(_baseValuesByIndex, index), *sceneNode, channel.weight, channel.pull);
                // What the layer left its values at, for the next frame.
                AnimationState left = combined;
                left.floatsKeyed &= state.floatsKeyed;
                left.vectorsKeyed &= state.vectorsKeyed;
                takeAnimationStates(keptStateSlot(channel.shownValuesByIndex, index), left, false);
                layeredFloats |= state.floatsKeyed;
                layeredVectors |= state.vectorsKeyed;
            }
        }

        // A node moved only by layers keeps its pose beneath them, first
        // taken from where it stood; any other takes what the base gave it,
        // or where it stands. Its values are kept the same way.
        std::optional<glm::mat4> &pose = keptPoseSlot(_basePoseByIndex, index);
        if (baseMoved || !layered || !pose) {
            pose = baseTransform;
        }
        keepBaseValues(keptStateSlot(_baseValuesByIndex, index), baseValues, layeredFloats, layeredVectors, *sceneNode);
        if (combined.flags & AnimationStateFlags::transform) {
            sceneNode->setLocalTransformDeferred(combined.transform);
        }
        const AnimatedKeys keys = animatedKeys(sceneNode->type());
        for (size_t i = 0; i < keys.floatCount; ++i) {
            if (combined.floatsKeyed & (1u << i)) {
                setAnimatedFloat(*sceneNode, keys.floats[i], combined.floats[i]);
            }
        }
        for (size_t i = 0; i < keys.vectorCount; ++i) {
            if (combined.vectorsKeyed & (1u << i)) {
                setAnimatedVector(*sceneNode, keys.vectors[i], combined.vectors[i]);
            }
        }
    }
}

void ModelSceneNode::pauseAnimation() {
    if (_animChannels.empty()) {
        return;
    }
    _animChannels.front().freeze = true;
}

void ModelSceneNode::resumeAnimation() {
    if (_animChannels.empty()) {
        return;
    }
    _animChannels.front().freeze = false;
}

void ModelSceneNode::setAnimationTime(float time) {
    if (_animChannels.empty()) {
        return;
    }
    auto &channel = _animChannels.front();
    channel.time = time;
    channel.startEventsDue = false;
    bool looped = (channel.properties.flags & AnimationFlags::loop) != 0;
    bool frozen = channel.freeze;
    if (looped) {
        channel.properties.flags ^= AnimationFlags::loop;
    }
    channel.freeze = false;
    updateAnimations(0.0f);
    channel.freeze = frozen;
    if (looped) {
        channel.properties.flags |= AnimationFlags::loop;
    }
}

void ModelSceneNode::setAnimationSpeed(const std::string &name, float speed) {
    std::string lower(boost::to_lower_copy(name));
    for (size_t i = layerCount(); i < _animChannels.size(); ++i) {
        if (_animChannels[i].anim->name() == lower) {
            _animChannels[i].properties.speed = speed;
        }
    }
    forEachWorn([&lower, speed](ModelSceneNode &worn) { worn.setAnimationSpeed(lower, speed); });
}

bool ModelSceneNode::isAnimationFinished() const {
    return _animChannels.empty() || _animChannels.front().finished;
}

std::string ModelSceneNode::activeAnimationName() const {
    if (_animChannels.empty()) {
        return "";
    }
    const AnimationChannel &channel = _animChannels.front();
    return channel.anim->name();
}

void ModelSceneNode::setModel(std::shared_ptr<Model> model) {
    _sceneGraph.forget(*this);
    dropLinks();
    _children.clear();
    _nodeByName.clear();
    _meshes.clear();
    _lights.clear();
    _emitters.clear();
    _nodes.clear();

    _model = std::move(model);

    _animChannels.clear();
    _animBlendMode = AnimationBlendMode::Single;
    _basePoseByIndex.clear();
    _baseValuesByIndex.clear();

    buildNodeTree(*_model->rootNode(), *this);
    computeAABB();

    // A look carries over, turned as it was, to a model with its bone, and
    // ends on one without.
    if (_lookAt && _nodeByName.find(_lookAt->bone) == _nodeByName.end()) {
        _lookAt.reset();
    }
}

} // namespace scene

} // namespace reone
