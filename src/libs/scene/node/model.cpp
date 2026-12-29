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
#include <span>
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

using NodePose = ModelSceneNode::NodePose;

// The length of a channel: that of its lip animation, if any.
static float channelLength(const ModelSceneNode::AnimationChannel &channel) {
    return channel.lipAnim ? channel.lipAnim->length() : channel.anim->length();
}

// Lip sync shows in full from its first frame and, once over, fades out over
// half a second; any other clip blends in, and a layer out, over its transition
// time.
static constexpr float kLipSyncFadeOutTime = 0.5f;

/** The clip event that bursts a model's explosion emitters. */
static constexpr std::string_view kDetonateEvent {"detonate"};

static float transitionTime(const ModelSceneNode::AnimationChannel &channel) {
    if (channel.isLayer() && channel.lipAnim) {
        return channel.finished ? kLipSyncFadeOutTime : 0.0f;
    }
    return channel.anim->transitionTime();
}

static NodePose restPose(const ModelNode &node) {
    return {.translation = node.restPosition(), .rotation = node.restOrientation()};
}

// A node's transform from its place, turn and size.
static glm::mat4 joinNodePose(const NodePose &pose) {
    glm::mat4 transform {pose.scale * glm::mat3_cast(pose.rotation)};
    transform[3] = glm::vec4(pose.translation, 1.0f);
    return transform;
}

ModelSceneNode::ModelSceneNode(
    std::shared_ptr<Model> model,
    ModelUsage usage,
    ISceneGraph &sceneGraph,
    GraphicsServices &graphicsSvc,
    AudioServices &audioSvc,
    ResourceServices &resourceSvc) :
    SceneNode(
        SceneNodeType::Model,
        sceneGraph,
        graphicsSvc,
        audioSvc,
        resourceSvc),
    _model(std::move(model)),
    _usage(usage) {
}

ModelSceneNode::~ModelSceneNode() {
    dropLinks();
}

void ModelSceneNode::init() {
    if (!_below.empty()) {
        return;
    }
    buildParts();
    computeAABB();
    _point = _aabb.isDegenerate();
}

void ModelSceneNode::buildParts() {
    _parts.reserve(std::ranges::count_if(_model->nodes(), [](const auto &node) { return !node->isDummy(); }));
    const auto add = [this](auto part, auto &kind) {
        part->init();
        kind.push_back(part.get());
        _parts.push_back(std::move(part));
    };
    for (const auto &node : _model->nodes()) {
        if (node->isMesh()) {
            add(std::make_unique<MeshSceneNode>(*this, *node), _meshes);
            _meshes.back()->setOrderInModel(_numMeshes++);
        } else if (node->isLight()) {
            add(std::make_unique<LightSceneNode>(*this, *node), _lights);
        } else if (node->isEmitter()) {
            add(std::make_unique<EmitterSceneNode>(*this, *node, _sceneGraph.newRandom()), _emitters);
        }

        const auto reference = node->reference();
        const auto model = reference && !reference->modelName.empty() ? _resourceSvc.models.get(reference->modelName) : nullptr;
        if (model) {
            // The meshes of a model this one refers to are numbered on from
            // this one's, and this one's on from theirs.
            auto referred = _sceneGraph.newModel(model, _usage);
            referred->init();
            referred->forEachModel([this](const ModelSceneNode &each) {
                for (auto *mesh : each.meshes()) {
                    mesh->setOrderInModel(mesh->orderInModel() + _numMeshes);
                }
            });
            _numMeshes += referred->_numMeshes;
            auto *worn = referred.get();
            link({.at = node->index(), .node = std::move(referred), .worn = worn, .ofFile = true});
        }
    }
    orderBelow();
}

void ModelSceneNode::orderBelow() {
    _below.clear();
    const auto addHung = [this](std::optional<uint32_t> at, bool ofFile, bool hidden) {
        for (const auto &link : _links) {
            if (link.at == at && link.ofFile == ofFile) {
                _below.push_back({.hung = link.node.get(), .hidden = hidden});
            }
        }
    };
    const auto addNode = [this, &addHung](const auto &addNode, const ModelNode &node, bool hidden) -> void {
        const uint32_t index = node.index();
        hidden = hidden || std::ranges::binary_search(_hiddenNodes, index);
        if (!node.isDummy()) {
            _below.push_back({.part = _parts[partAt(index)].get(), .hidden = hidden});
        }
        addHung(index, /*ofFile=*/true, hidden);
        for (const auto &child : node.children()) {
            if (!child->isSkinMesh()) {
                addNode(addNode, *child, hidden);
            }
        }
        addHung(index, /*ofFile=*/false, hidden);
    };
    for (const auto &node : _model->nodes()) {
        if (node->index() == 0 || node->isSkinMesh()) {
            addNode(addNode, *node, false);
        }
    }
    addHung(std::nullopt, /*ofFile=*/false, false);
}

void ModelSceneNode::showNodes(std::span<const uint32_t> indices, bool shown) {
    for (const uint32_t index : indices) {
        const auto at = std::ranges::lower_bound(_hiddenNodes, index);
        const bool hidden = at != _hiddenNodes.end() && *at == index;
        if (shown && hidden) {
            _hiddenNodes.erase(at);
        } else if (!shown && !hidden) {
            _hiddenNodes.insert(at, index);
        }
    }
    orderBelow();
}

ModelSceneNode *ModelSceneNode::Below::model() const {
    return hung && hung->type() == SceneNodeType::Model ? static_cast<ModelSceneNode *>(hung) : nullptr;
}

void ModelSceneNode::forEachModel(FunctionRef<void(const ModelSceneNode &)> visit) const {
    visit(*this);
    for (const auto &below : _below) {
        if (const auto *model = below.model()) {
            model->forEachModel(visit);
        }
    }
}

glm::mat4 ModelSceneNode::nodeTransformOnModel(uint32_t index) const {
    return _posed.empty() ? _model->nodes()[index]->absoluteTransform() : glm::mat4(_posed[index]);
}

glm::mat4 ModelSceneNode::nodeTransformOnModelInverse(uint32_t index) const {
    return _posed.empty() ? _model->nodes()[index]->absoluteTransformInverse() : glm::affineInverse(glm::mat4(_posed[index]));
}

glm::mat4 ModelSceneNode::nodeTransform(uint32_t index) const {
    return absoluteTransform() * nodeTransformOnModel(index);
}

glm::mat4 ModelSceneNode::nodeTransformInverse(uint32_t index) const {
    return nodeTransformOnModelInverse(index) * absoluteTransformInverse();
}

glm::mat4 ModelSceneNode::nodeTransformOnParent(uint32_t index) const {
    const ModelNode &node = *_model->nodes()[index];
    if (_posed.empty()) {
        return node.localTransform();
    }
    if (!node.parent()) {
        return nodeTransformOnModel(index);
    }
    return nodeTransformOnModelInverse(node.parent()->index()) * nodeTransformOnModel(index);
}

void ModelSceneNode::update(float dt) {
    moveClips(dt);
    moveLooks(dt);
    moveParts(dt);
}

void ModelSceneNode::moveClips(float dt) {
    R_PROFILE_ZONE("ModelSceneNode::moveClips");
    // A model outside the scene is not animated. A clip played after this
    // update blends in as usual.
    if (!_enabled) {
        _skipTransitions = false;
        return;
    }
    // Those on the model go first: a clip's events are heard after those of
    // what hangs from the model.
    for (const auto &below : _below) {
        if (auto *model = below.model()) {
            model->moveClips(dt);
        }
    }
    updateAnimations(dt);
    _skipTransitions = false;
}

void ModelSceneNode::moveLooks(float dt) {
    R_PROFILE_ZONE("ModelSceneNode::moveLooks");
    if (!_enabled) {
        return;
    }
    if (_lookAt) {
        const glm::mat4 place {absoluteTransform()};
        const auto turn = [this, dt, &place](const NodePose &shown, const glm::mat4 &parent) { return turnLook(dt, shown, place * parent); };
        poseNodes(_posed, _lookAt->node, turn);
    } else if (!_culled && !_animChannels.empty()) {
        // Only what is in view is posed.
        poseNodes(_posed);
    }
    for (const auto &below : _below) {
        if (auto *model = below.model()) {
            model->moveLooks(dt);
        }
    }
}

void ModelSceneNode::moveParts(float dt) {
    R_PROFILE_ZONE("ModelSceneNode::moveParts");
    if (!_enabled) {
        return;
    }
    for (const auto &below : _below) {
        if (below.part) {
            below.part->update(dt);
        } else if (auto *model = below.model()) {
            model->moveParts(dt);
        } else {
            below.hung->update(dt);
        }
    }
}

void ModelSceneNode::renderAABB(IRenderPass &pass) {
    auto aabbWorld = _aabb * absoluteTransform();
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
    forEachModel([](const ModelSceneNode &each) {
        for (auto *emitter : each.emitters()) {
            emitter->prewarmContinuousParticles();
        }
    });
}

void ModelSceneNode::attach(const std::string &hook, std::shared_ptr<ModelSceneNode> model) {
    if (const auto at = _model->getNodeByName(hook)) {
        auto *worn = model.get();
        link({.at = at->index(), .node = std::move(model), .worn = worn});
        orderBelow();
        computeAABB();
    }
}

void ModelSceneNode::hang(const std::string &hook, std::shared_ptr<SceneNode> node) {
    if (const auto at = _model->getNodeByName(hook)) {
        hang(at->index(), std::move(node));
    }
}

void ModelSceneNode::hang(uint32_t index, std::shared_ptr<SceneNode> node) {
    link({.at = index, .node = std::move(node)});
    orderBelow();
}

void ModelSceneNode::hang(std::shared_ptr<SceneNode> node) {
    link({.node = std::move(node)});
    orderBelow();
}

void ModelSceneNode::link(Link link) {
    if (link.node->_holder) {
        link.node->_holder->detach(*link.node);
    }
    link.node->hangFrom(this, link.at);
    _links.push_back(std::move(link));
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
    node.hangFrom(nullptr);
    orderBelow();
    if (taken.worn) {
        computeAABB();
    }
}

void ModelSceneNode::clearHook(const std::string &hook) {
    const auto at = _model->getNodeByName(hook);
    if (!at) {
        return;
    }
    for (size_t i = _links.size(); i-- > 0;) {
        if (_links[i].at == at->index()) {
            detach(*_links[i].node);
        }
    }
}

void ModelSceneNode::dropLinks() {
    for (auto &link : _links) {
        auto place = std::make_unique<glm::mat4>(link.node->absoluteTransform());
        link.node->hangFrom(nullptr);
        link.node->_leftAt = std::move(place);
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

const std::string &ModelSceneNode::hookName(const Link &link) const {
    return _model->nodes()[*link.at]->name();
}

uint32_t ModelSceneNode::partAt(uint32_t node) const {
    const auto part = std::ranges::lower_bound(_parts, node, {}, [](const auto &part) { return part->modelNode().index(); });
    return static_cast<uint32_t>(part - _parts.begin());
}

ModelNodeSceneNode *ModelSceneNode::findPart(const std::string &name) {
    const auto node = _model->getNodeByName(name);
    return node && !node->isDummy() ? _parts[partAt(node->index())].get() : nullptr;
}

Hook ModelSceneNode::findHook(const std::string &name) {
    const auto node = _model->getNodeByName(name);
    return node ? Hook(weak_from_this(), _model, node->index()) : Hook();
}

Hook ModelSceneNode::rootHook() {
    return _model->rootNode() ? Hook(weak_from_this(), _model, 0) : Hook();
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
    const glm::mat4 toModel {absoluteTransformInverse()};
    const glm::vec4 fromOnModel {toModel * glm::vec4(from, 1.0f)};
    const glm::vec4 toOnModel {toModel * glm::vec4(to, 1.0f)};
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
        const glm::mat4 toLocal {nodeTransformOnModelInverse(node->modelNode().index())};
        const glm::vec3 localFrom {toLocal * fromOnModel};
        const glm::vec3 localTo {toLocal * toOnModel};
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
        if (!link.worn || !link.worn->isEnabled() || hookName(link) == skipped || !link.worn->takesSceneHits(test)) {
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
    const auto it = std::ranges::find_if(_links, [this, &node](const Link &link) { return link.worn && hookName(link) == node->name(); });
    return it != _links.end() ? it->worn : nullptr;
}

// A model the game puts on another, a head on its body or a weapon in a hand, is
// not one the file refers to.
bool ModelSceneNode::refersTo(const ModelSceneNode &model) const {
    return std::ranges::any_of(_links, [&model](const Link &link) { return link.ofFile && link.worn == &model; });
}

const ModelSceneNode &ModelSceneNode::wholeModel() const {
    const ModelSceneNode *model = this;
    while (model->_holder && model->_holder->refersTo(*model)) {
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
           std::ranges::any_of(_links, [](const Link &link) { return link.ofFile && link.worn->hasSeeThroughMesh(); });
}

void ModelSceneNode::setMainTexture(std::shared_ptr<Texture> texture) {
    for (auto *mesh : _meshes) {
        mesh->setMainTexture(texture);
    }
}

void ModelSceneNode::setEnvironmentMap(std::shared_ptr<Texture> texture) {
    for (auto *mesh : _meshes) {
        mesh->setEnvironmentMap(texture);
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
    // One of another model that comes with none has no scale to play at.
    if (!properties.scale) {
        properties.scale = _model->animationScaleFor(*anim);
        if (!properties.scale) {
            warn(LogChannel::Scene, "Animation %s is not of model %s and came with no scale: it is not played", anim->name(), _model->name());
            return;
        }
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
            attachedProperties.scale.reset();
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
    startPull();
}

// How far into a transition a node looks at the clip to pick its way round:
// by then it has come a good part of the way, and most turns are clear of
// where both ways are as long.
static constexpr float kWayShare = 0.25f;

void ModelSceneNode::AnimationChannel::startPull() {
    left = 1.0f;
    wayTime = timeAfter(kWayShare * transitionTime(*this)).first;
}

// A channel played backwards runs from its end to its start. A loop that runs
// past an end carries the time it ran over into its next round, up to a whole
// round.
std::pair<float, bool> ModelSceneNode::AnimationChannel::timeAfter(float dt) const {
    const float length = channelLength(*this);
    const bool backwards = properties.speed < 0.0f;
    float after = time + properties.speed * dt;
    const bool wrapped = (properties.flags & AnimationFlags::loop) && (backwards ? after < 0.0f : after > length);
    if (wrapped) {
        after = backwards ? glm::max(0.0f, after + length) : glm::min(length, after - length);
    }
    return {glm::clamp(after, 0.0f, length), wrapped};
}

// A layer goes on top of the other layers and removes nothing. A layer already
// running the same animation is moved on top and goes on from where it is; one
// that has finished and is blending out blends back in from its current
// weight, a loop asked for again going on from where it is and anything else
// starting over.
void ModelSceneNode::playLayer(const std::shared_ptr<Animation> &anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    const auto running = std::ranges::find_if(_animChannels, [&anim](const auto &channel) { return channel.isLayer() && channel.anim == anim; });
    if (running == _animChannels.end()) {
        _animChannels.insert(_animChannels.begin(), AnimationChannel(anim, std::move(lipAnim), properties));
        return;
    }
    settle([&running](const AnimationChannel &channel) { return &channel == &*running; });
    const bool startOver = running->finished &&
                           (!(running->properties.flags & AnimationFlags::loop) || !(properties.flags & AnimationFlags::loop));
    running->finished = false;
    running->lipAnim = std::move(lipAnim);
    running->properties = properties;
    if (startOver) {
        running->startAt(0.0f);
    }
    std::rotate(_animChannels.begin(), running, std::next(running));
}

// Anything but a layer replaces the base channels, or joins them in an
// overlay; the layers stay on top of it. A clip that blends pulls the nodes it
// moves from where the clips before it left them, over its transition time; on
// a body no base clip has posed yet it starts in full.
void ModelSceneNode::playBase(const std::shared_ptr<Animation> &anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    settle([](const AnimationChannel &channel) { return !channel.isLayer(); });
    const AnimationBlendMode blendMode = getAnimationBlendMode(properties.flags);
    AnimationChannel channel(anim, std::move(lipAnim), properties);
    auto firstBase = _animChannels.begin() + static_cast<std::ptrdiff_t>(layerCount());
    // A model moved to new staging starts the new clip in full too.
    channel.transition = blendMode == AnimationBlendMode::Blend && std::ranges::any_of(_stood, &StoodNode::base) && !_skipTransitions;
    if (blendMode != AnimationBlendMode::Overlay || _animBlendMode != AnimationBlendMode::Overlay) {
        firstBase = _animChannels.erase(firstBase, _animChannels.end());
    }
    _animChannels.insert(firstBase, std::move(channel));
    _animBlendMode = blendMode;
}

size_t ModelSceneNode::layerCount() const {
    size_t count = 0;
    while (count < _animChannels.size() && _animChannels[count].isLayer()) {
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

bool ModelSceneNode::eraseChannels(FunctionRef<bool(const AnimationChannel &)> goes) {
    if (std::ranges::none_of(_animChannels, goes)) {
        return false;
    }
    settle(goes);
    std::erase_if(_animChannels, goes);
    return true;
}

bool ModelSceneNode::removeAnimation(const std::string &name) {
    const std::string lower(boost::to_lower_copy(name));
    const bool removed = eraseChannels([&lower](const AnimationChannel &channel) { return channel.anim && channel.anim->name() == lower; });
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
    eraseChannels([](const AnimationChannel &channel) { return channel.isLayer(); });
}

void ModelSceneNode::skipTransitions() {
    for (auto &channel : _animChannels) {
        channel.transition = false;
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

    // A layer that starts over stays where it is among the others.
    settle([&channel](const AnimationChannel &other) { return !other.isLayer() && &other == &*channel; });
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
    // A finished layer goes once it has blended out, whether it finished or was
    // faded out: a layer never holds its last pose. A base clip that ends while
    // it blends in keeps its last pose until it is fully in.
    eraseChannels([this](const AnimationChannel &channel) {
        if (!channel.finished) {
            return false;
        }
        if (channel.isLayer()) {
            return channel.weight <= 0.0f || transitionTime(channel) <= 0.0f;
        }
        if (_animBlendMode == AnimationBlendMode::Blend) {
            return !channel.transition && !(channel.properties.flags & AnimationFlags::hold);
        }
        return (channel.properties.flags & AnimationFlags::fireForget) != 0;
    });

    if (_animChannels.empty()) {
        playAnimation("default", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
        return;
    }

    // A frozen channel comes in no further: its nodes stay where they are.
    bool arrived = false;
    for (auto &channel : _animChannels) {
        if (channel.anim && !channel.freeze) {
            const bool pulled = channel.left > 0.0f;
            updateAnimationChannel(channel, dt);
            arrived = arrived || (!channel.isLayer() && pulled && channel.left <= 0.0f);
        }
    }
    findTracks();
    if (arrived) {
        dropStood();
    }
    setValues();
}

// Head look-at

// How long a bone let go takes to turn to rest, and to ease into its animated
// pose.
static constexpr float kLookAtBlendTime = 0.25f;
static constexpr float kMaxLookAtArc = 89.0f;
// Shorter than this, a direction to look along has no length.
static constexpr float kMinLookLength = 1e-4f;

bool ModelSceneNode::beginLookAt(const std::string &bone, float arcH, float arcV, bool returnViaRest, float seconds) {
    const auto node = _model->getNodeByName(bone);
    if (!node) {
        endLookAt();
        return false;
    }
    LookAt look;
    look.bone = bone;
    look.node = node->index();
    look.arcH = std::min(kMaxLookAtArc, std::abs(arcH));
    look.arcV = std::min(kMaxLookAtArc, std::abs(arcV));
    look.returnViaRest = returnViaRest;
    look.seconds = seconds;
    // The turn starts from wherever the bone is now. One that a clip shrinks to
    // nothing has no turn to start from.
    glm::mat3 turn {nodeTransformOnParent(node->index())};
    if (const float size = glm::length(turn[0]); size > 0.0f) {
        look.rotation = glm::quat_cast(turn / size);
    }
    look.point = glm::vec3(nodeTransform(node->index())[3]);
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
// closes the gap over the look's time constant, so it turns at the same pace at
// any frame rate.
ModelSceneNode::NodePose ModelSceneNode::turnLook(float dt, const NodePose &shown, const glm::mat4 &parent) {
    R_PROFILE_ZONE("ModelSceneNode::turnLook");
    auto &look = *_lookAt;
    // The look turns the bone; it keeps the bone's place and size.
    const auto turned = [&look, &shown]() {
        return NodePose {.translation = shown.translation, .rotation = look.rotation, .scale = shown.scale};
    };
    if (look.returning) {
        // A look that returns via rest first turns the bone back to rest. The
        // bone then eases from where the look left it into its animated pose,
        // and is let go.
        look.returnTime += dt;
        const glm::quat rest {1.0f, 0.0f, 0.0f, 0.0f};
        const float turnTime = look.returnViaRest ? kLookAtBlendTime : 0.0f;
        float release = 0.0f;
        if (look.returnTime < turnTime) {
            look.rotation = glm::slerp(look.returnFrom, rest, look.returnTime / turnTime);
        } else {
            release = std::min(1.0f, (look.returnTime - turnTime) / kLookAtBlendTime);
            look.rotation = glm::slerp(look.returnViaRest ? rest : look.returnFrom, shown.rotation, release);
        }
        const NodePose pose {turned()};
        if (release >= 1.0f) {
            _lookAt.reset();
        }
        return pose;
    }
    // Where the point is from the pose the look held last frame, had the bone
    // hung there. A point on the bone itself gives no direction, so the look
    // stays as it is. A bone facing straight up or down, or a point straight
    // above or below, gives no level turn.
    struct Aim {
        glm::quat rotation;
        float beyond;
    };
    const auto aimFrom = [&look, &turned](const glm::mat4 &hungAt) -> std::optional<Aim> {
        const glm::mat4 world {hungAt * joinNodePose(turned())};
        const glm::vec3 toPoint {look.point - glm::vec3 {world[3]}};
        if (glm::length(toPoint) <= kMinLookLength) {
            return std::nullopt;
        }
        const glm::vec3 forward {world * glm::vec4 {0.0f, 1.0f, 0.0f, 0.0f}};
        const glm::vec3 direction {glm::normalize(toPoint)};
        const glm::vec3 levelForward {forward.x, forward.y, 0.0f};
        const glm::vec3 levelDirection {direction.x, direction.y, 0.0f};
        const glm::quat arc = glm::length(levelForward) > kMinLookLength && glm::length(levelDirection) > kMinLookLength
                                  ? glm::rotation(glm::normalize(levelForward), glm::normalize(levelDirection))
                                  : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        const glm::vec3 facing {(arc * look.rotation) * glm::vec3 {0.0f, 1.0f, 0.0f}};
        const float yaw = glm::degrees(std::atan2(-facing.x, facing.y));
        const float pitch = glm::degrees(std::asin(glm::clamp(direction.z, -1.0f, 1.0f)));
        const float clampedYaw = glm::clamp(yaw, -look.arcH, look.arcH);
        const float clampedPitch = glm::clamp(pitch, -look.arcV, look.arcV);
        return Aim {glm::angleAxis(glm::radians(clampedYaw), glm::vec3(0.0f, 0.0f, 1.0f)) *
                        glm::angleAxis(glm::radians(clampedPitch), glm::vec3(1.0f, 0.0f, 0.0f)),
                    std::abs(yaw - clampedYaw)};
    };
    const auto aim = aimFrom(parent);
    const auto hungAt = std::exchange(look.hungAt, parent);
    if (!aim) {
        return turned();
    }
    // As the body turns or walks on, the head goes on facing the way it did,
    // rather than along with the body. One behind the body can be on its other
    // side at once, and the head then turns round to that.
    if (const auto before = hungAt ? aimFrom(*hungAt) : std::nullopt; before && (before->beyond == 0.0f || aim->beyond == 0.0f)) {
        look.rotation = glm::normalize(aim->rotation * glm::inverse(before->rotation) * look.rotation);
    }
    look.rotation = glm::slerp(look.rotation, aim->rotation, 1.0f - std::exp(-dt / look.seconds));
    return turned();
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

// The share of its way to a clip's pose that a node has yet to go once the
// clip's weight went from weightBefore to weightAfter, of what it had before.
// At kReferenceFrameRate each frame closes as much of the gap as the weight it
// reaches, leaving the product of (1 - weight) over those frames. Its closed
// form in Gamma functions extends that product between frames, so the course is
// the same at any frame rate.
static float transitionLeft(float transitionTime, float weightBefore, float weightAfter) {
    if (weightAfter >= 1.0f) {
        return 0.0f;
    }
    const double frames = static_cast<double>(transitionTime) * kReferenceFrameRate;
    const double before = weightBefore * frames;
    const double after = weightAfter * frames;
    return static_cast<float>(std::exp(
        after > before
            ? std::lgamma(frames - before) - std::lgamma(frames - after) - (after - before) * std::log(frames)
            : std::lgamma(frames - after + 1.0) - std::lgamma(frames - before + 1.0) - (before - after) * std::log(frames)));
}

void ModelSceneNode::updateAnimationChannel(AnimationChannel &channel, float dt) {
    const bool backwards = channel.properties.speed < 0.0f;
    const float oldTime = channel.time;
    // The first step takes in the events right where the channel starts.
    const bool starts = channel.startEventsDue && channel.properties.speed * dt != 0.0f;
    channel.startEventsDue = channel.startEventsDue && !starts;
    const auto [time, wrapped] = channel.timeAfter(dt);
    channel.time = time;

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

    if (wrapped) {
        rearmSingleEmitters(channel.anim->root());
    } else if (!(channel.properties.flags & AnimationFlags::loop) && channel.time == (backwards ? 0.0f : channelLength(channel))) {
        channel.finished = true;
    }

    // A clip blending in and a layer come in over their transition time, and a
    // finished layer goes out over it again. Anything else shows in full at
    // once.
    const float weightBefore = channel.weight;
    const float blendTime = channel.isLayer() || channel.transition ? transitionTime(channel) : 0.0f;
    if (blendTime > 0.0f) {
        const float step = dt / blendTime;
        channel.weight = glm::clamp(channel.isLayer() && channel.finished ? weightBefore - step : weightBefore + step, 0.0f, 1.0f);
    } else {
        channel.weight = 1.0f;
    }
    channel.left *= transitionLeft(blendTime, weightBefore, channel.weight);
    channel.transition = channel.transition && channel.weight < 1.0f;
}

void ModelSceneNode::rearmSingleEmitters(const std::string &animationRoot) {
    for (auto *emitter : _emitters) {
        if (doesNodeHaveAncestor(emitter->modelNode(), animationRoot)) {
            emitter->rearmSingle();
        }
    }
}

// The values besides the transform an animation keys on each kind of part; an
// emitter lists its own.
static constexpr ControllerType kMeshFloatKeys[] {ControllerTypes::alpha};
static constexpr ControllerType kMeshVectorKeys[] {ControllerTypes::selfIllumColor};
static constexpr ControllerType kLightFloatKeys[] {ControllerTypes::radius, ControllerTypes::multiplier};
static constexpr ControllerType kLightVectorKeys[] {ControllerTypes::color};

struct AnimatedKeys {
    std::span<const ControllerType> floats;
    std::span<const ControllerType> vectors;
};

static AnimatedKeys animatedKeys(SceneNodeType kind) {
    switch (kind) {
    case SceneNodeType::Mesh:
        return {.floats = kMeshFloatKeys, .vectors = kMeshVectorKeys};
    case SceneNodeType::Light:
        return {.floats = kLightFloatKeys, .vectors = kLightVectorKeys};
    case SceneNodeType::Emitter:
        return {.floats = EmitterSceneNode::kAnimatedFloats, .vectors = EmitterSceneNode::kAnimatedVectors};
    default:
        return {};
    }
}

// A value of a part an animation keys, by its controller (animatedKeys); a
// controller the part's kind does not take reads 0 and sets nothing.
static float animatedFloat(const ModelNodeSceneNode &node, ControllerType type) {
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

static glm::vec3 animatedVector(const ModelNodeSceneNode &node, ControllerType type) {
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

static void setAnimatedFloat(ModelNodeSceneNode &node, ControllerType type, float value) {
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

static void setAnimatedVector(ModelNodeSceneNode &node, ControllerType type, const glm::vec3 &value) {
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
void ModelSceneNode::matchTracks(const ModelNode &modelNode, const AnimationTree &animTree, uint32_t animIndex, ClipTracks &tracks) {
    if (modelNode.isAnimated()) {
        const auto &animNode = animTree.nodes()[animIndex];
        NodeTracks node;
        node.node = modelNode.index();
        node.position = animTree.findTrack<glm::vec3>(animNode, ControllerTypes::position);
        node.orientation = animTree.findTrack<glm::quat>(animNode, ControllerTypes::orientation);
        node.scale = animTree.findTrack<float>(animNode, ControllerTypes::scale);
        if (node.position || node.orientation || node.scale) {
            tracks.nodes.push_back(node);
        }
        // A part takes the keys of its kind; the kinds share controller
        // numbers.
        if (!modelNode.isDummy()) {
            const uint32_t part = partAt(modelNode.index());
            const AnimatedKeys keys = animatedKeys(_parts[part]->type());
            for (const ControllerType type : keys.floats) {
                if (auto *track = animTree.findTrack<float>(animNode, type)) {
                    tracks.values.push_back({.value = valueIndex(part, type, false), .track = track});
                }
            }
            for (const ControllerType type : keys.vectors) {
                if (auto *track = animTree.findTrack<glm::vec3>(animNode, type)) {
                    tracks.values.push_back({.value = valueIndex(part, type, true), .track = track});
                }
            }
        }
    }
    for (auto &child : modelNode.children()) {
        if (const auto animChild = animTree.findChild(animIndex, child->number())) {
            matchTracks(*child, animTree, *animChild, tracks);
        }
    }
}

uint32_t ModelSceneNode::valueIndex(uint32_t part, ControllerType type, bool vector) {
    const auto known = std::ranges::find_if(_values, [part, type](const auto &value) { return value.part == part && value.type == type; });
    if (known == _values.end()) {
        // No clip has changed it yet.
        const auto &owner = *_parts[part];
        _values.push_back({.part = part,
                           .type = type,
                           .vector = vector,
                           .stood = vector ? animatedVector(owner, type) : glm::vec3(animatedFloat(owner, type), 0.0f, 0.0f)});
        return static_cast<uint32_t>(_values.size() - 1);
    }
    return static_cast<uint32_t>(known - _values.begin());
}

// What a clip gives at one of its times.
class ClipSample {
public:
    ClipSample(const ModelSceneNode::AnimationChannel &clip, float time) :
        _tree(clip.anim->tree()),
        _time(time),
        _scale(*clip.properties.scale),
        _lips(clip.lipAnim != nullptr) {
        if (!_lips) {
            return;
        }
        // Lip shape n is the talk animation's pose at n + 1 of its sixteenths:
        // the last shape is its last frame.
        uint8_t leftShape = 0;
        uint8_t rightShape = 0;
        _shaped = clip.lipAnim->getKeyframes(time, leftShape, rightShape, _shapeShare);
        const float shapeLength = clip.anim->length() / static_cast<float>(kNumLipShapes);
        _leftTime = (leftShape + 1) * shapeLength;
        _rightTime = (rightShape + 1) * shapeLength;
    }

    // The pose of a node by its tracks, or none when it has none to show. Its
    // scale sizes the node and what hangs from it, not its place under its
    // parent.
    std::optional<NodePose> pose(const ModelSceneNode::NodeTracks &tracks, const ModelNode &node) const {
        NodePose pose = restPose(node);
        if (_lips) {
            if (!_shaped || (!tracks.position && !tracks.orientation)) {
                return std::nullopt;
            }
            if (tracks.position) {
                glm::vec3 left {0.0f};
                glm::vec3 right {0.0f};
                _tree.valueAtTime(*tracks.position, _leftTime, left);
                _tree.valueAtTime(*tracks.position, _rightTime, right);
                pose.translation += _scale * glm::mix(left, right, _shapeShare);
            }
            if (tracks.orientation) {
                glm::quat left {1.0f, 0.0f, 0.0f, 0.0f};
                glm::quat right {1.0f, 0.0f, 0.0f, 0.0f};
                _tree.valueAtTime(*tracks.orientation, _leftTime, left);
                _tree.valueAtTime(*tracks.orientation, _rightTime, right);
                pose.rotation = glm::slerp(left, right, _shapeShare);
            }
            return pose;
        }
        if (tracks.position) {
            glm::vec3 offset {0.0f};
            _tree.valueAtTime(*tracks.position, _time, offset);
            pose.translation += _scale * offset;
        }
        if (tracks.orientation) {
            _tree.valueAtTime(*tracks.orientation, _time, pose.rotation);
        }
        if (tracks.scale) {
            float scale = 1.0f;
            _tree.valueAtTime(*tracks.scale, _time, scale);
            pose.scale = scale;
        }
        return pose;
    }

    // A value by its track, one number in the first of the three.
    glm::vec3 value(const AnimationTree::Track &track) const {
        glm::vec3 value {0.0f};
        if (track.valueType == AnimationTree::ValueType::Float) {
            _tree.valueAtTime(track, _time, value.x);
        } else {
            _tree.valueAtTime(track, _time, value);
        }
        return value;
    }

private:
    const AnimationTree &_tree;
    float _time;
    float _scale;
    bool _lips;
    bool _shaped {false};
    float _leftTime {0.0f};
    float _rightTime {0.0f};
    float _shapeShare {0.0f};
};

// Closer than this to minus one, the dot product of two turns puts them a
// whole turn apart, to under two degrees.
static constexpr float kWholeTurnApart = -0.9999f;

// The pose a share of the way from one to another. The turn goes round by the
// side way is on; with to's own that is the shorter way.
static NodePose mixPoses(const NodePose &from, const NodePose &to, float share, const glm::quat &way) {
    // A turn is the same negated, and on the other side.
    const auto onSide = [&way](const glm::quat &turn) { return glm::dot(turn, way) < 0.0f ? -turn : turn; };
    const glm::quat start = onSide(from.rotation);
    const glm::quat end = onSide(to.rotation);
    // A whole turn apart, both are the same turn and nothing lies between them.
    const bool same = glm::dot(start, end) < kWholeTurnApart;
    return {.translation = glm::mix(from.translation, to.translation, share),
            .rotation = same ? end : glm::mix(start, end, share),
            .scale = glm::mix(from.scale, to.scale, share)};
}

// A node or an animated value of a model as clips are laid over it, the base
// clips and then the layers, the oldest first.
template <class Value>
struct ModelSceneNode::Slot {
    Value value {};
    Value stood {};       /**< where what moves it now started, and once noted, where what moves it next starts */
    bool moved {false};   /**< by a clip, now or before */
    bool base {false};    /**< by a base clip, now or before */
    bool covered {false}; /**< by a base clip, now or before, or by a layer now: a layer over it mixes */
    bool inFull {false};  /**< by a base clip, so that where it stood does not show */
    bool noted {false};

    Slot() = default;
    Slot(Value stood, bool base) :
        value(stood), stood(std::move(stood)), moved(true), base(base), covered(base) {
    }

    // How much of its way to what the clip gives it goes.
    float shareOf(const AnimationChannel &clip) const {
        return clip.isLayer() && covered ? clip.weight : 1.0f - clip.left;
    }

    void lay(bool byBase, float share, Value laid) {
        value = std::move(laid);
        moved = true;
        base = base || byBase;
        covered = true;
        inFull = inFull || (byBase && share >= 1.0f);
    }

    void note() {
        if (!noted) {
            stood = value;
            noted = true;
        }
    }
};

void ModelSceneNode::findTracks() {
    for (auto &channel : _animChannels) {
        if (channel.shows() && !channel.tracks) {
            channel.tracks.emplace();
            // An animation without nodes animates none.
            if (const AnimationTree &animTree = channel.anim->tree(); !animTree.empty()) {
                matchTracks(*_model->rootNode(), animTree, 0, *channel.tracks);
            }
        }
    }
}

ModelSceneNode::NodeSlots &ModelSceneNode::standingNodes() const {
    // One for all models, as a thread poses one at a time.
    static thread_local NodeSlots nodes;
    nodes.assign(_model->nodes().size(), {});
    for (const auto &stood : _stood) {
        nodes[stood.node] = {stood.pose, stood.base};
    }
    return nodes;
}

ModelSceneNode::ValueSlots &ModelSceneNode::standingValues() const {
    static thread_local ValueSlots values;
    values.clear();
    for (const auto &value : _values) {
        values.emplace_back(value.stood, value.base);
    }
    return values;
}

bool ModelSceneNode::layNodes(const AnimationChannel &clip, NodeSlots &nodes, bool note) const {
    if (!clip.shows()) {
        return false;
    }
    const ClipSample now(clip, clip.time);
    const ClipSample ahead(clip, clip.wayTime);
    bool rootMoved = false;
    for (const auto &tracks : clip.tracks->nodes) {
        const ModelNode &node = *_model->nodes()[tracks.node];
        const auto given = now.pose(tracks, node);
        if (!given) {
            continue;
        }
        rootMoved = rootMoved || !node.parent();
        auto &slot = nodes[tracks.node];
        if (!slot.moved) {
            slot = {restPose(node), false};
        }
        const float share = slot.shareOf(clip);
        if (share >= 1.0f) {
            slot.lay(!clip.isLayer(), share, *given);
        } else {
            const auto way = clip.isLayer() && slot.covered ? given : ahead.pose(tracks, node);
            slot.lay(!clip.isLayer(), share, mixPoses(slot.value, *given, share, way.value_or(*given).rotation));
        }
        if (note) {
            slot.note();
        }
    }
    return rootMoved;
}

void ModelSceneNode::layValues(const AnimationChannel &clip, ValueSlots &values, bool note) const {
    if (!clip.shows()) {
        return;
    }
    const ClipSample now(clip, clip.time);
    for (const auto &[index, track] : clip.tracks->values) {
        auto &slot = values[index];
        const float share = slot.shareOf(clip);
        const glm::vec3 given = now.value(*track);
        slot.lay(!clip.isLayer(), share, share >= 1.0f ? given : glm::mix(slot.value, given, share));
        if (note) {
            slot.note();
        }
    }
}

// The model's root is placed by any base clip that moves it, as a clip of
// another model placed on it does (see matchTracks). One that does not brings
// it back to rest over its transition, from where the last such clip left it.
// Layers mix over it whether a base clip has moved it or not.
void ModelSceneNode::layBaseClips(NodeSlots &nodes) const {
    const size_t layers = layerCount();
    bool rootMoved = false;
    for (size_t i = _animChannels.size(); i-- > layers;) {
        rootMoved = layNodes(_animChannels[i], nodes, /*note=*/false) || rootMoved;
    }
    if (rootMoved) {
        return;
    }
    const NodePose rest = restPose(*_model->rootNode());
    auto &root = nodes.front();
    if (!root.moved) {
        root = {rest, false};
    }
    const AnimationChannel *newest = layers < _animChannels.size() ? &_animChannels[layers] : nullptr;
    const float share = newest ? 1.0f - newest->left : 0.0f;
    root.lay(newest && newest->shows(), share, share >= 1.0f ? rest : mixPoses(root.value, rest, share, rest.rotation));
}

void ModelSceneNode::settle(FunctionRef<bool(const AnimationChannel &)> goes) {
    if (std::ranges::none_of(_animChannels, &AnimationChannel::shows)) {
        return;
    }
    const bool baseGoes = std::ranges::any_of(_animChannels, [&goes](const auto &channel) { return !channel.isLayer() && goes(channel); });
    const size_t layers = layerCount();
    NodeSlots &nodes = standingNodes();
    ValueSlots &values = standingValues();
    const auto forEachSlot = [&nodes, &values](auto &&visit) {
        std::ranges::for_each(nodes, visit);
        std::ranges::for_each(values, visit);
    };
    layBaseClips(nodes);
    for (size_t i = _animChannels.size(); i-- > layers;) {
        layValues(_animChannels[i], values, /*note=*/false);
    }
    // What layers mix over starts from where it is beneath them, or, under a
    // base clip that stays, goes on from where it started.
    forEachSlot([baseGoes](auto &slot) {
        if (slot.covered && baseGoes) {
            slot.stood = slot.value;
        }
        slot.noted = slot.covered;
    });
    // What only layers have moved starts from where the lowest one that stays
    // has it, as those above go on mixing over that, or else from where it
    // shows. One that has faded out counts as gone.
    for (size_t i = layers; i-- > 0;) {
        const AnimationChannel &layer = _animChannels[i];
        const bool note = layer.weight > 0.0f && !goes(layer);
        layNodes(layer, nodes, note);
        layValues(layer, values, note);
    }
    forEachSlot([](auto &slot) { slot.note(); });

    _stood.clear();
    for (uint32_t index = 0; index < nodes.size(); ++index) {
        if (const auto &slot = nodes[index]; slot.moved && (baseGoes || !slot.inFull)) {
            _stood.push_back({.node = index, .base = slot.base, .pose = slot.stood});
        }
    }
    for (size_t i = 0; i < _values.size(); ++i) {
        _values[i].base = values[i].base;
        _values[i].stood = values[i].stood;
    }
    for (auto &channel : _animChannels) {
        if (channel.isLayer()) {
            channel.startPull();
        }
    }
}

void ModelSceneNode::dropStood() {
    NodeSlots &nodes = standingNodes();
    layBaseClips(nodes);
    std::erase_if(_stood, [&nodes](const StoodNode &stood) { return nodes[stood.node].inFull; });
    _stood.shrink_to_fit();
}

void ModelSceneNode::setValues() {
    if (_values.empty()) {
        return;
    }
    ValueSlots &values = standingValues();
    for (size_t i = _animChannels.size(); i-- > 0;) {
        layValues(_animChannels[i], values, /*note=*/false);
    }
    for (size_t i = 0; i < _values.size(); ++i) {
        const AnimatedValue &value = _values[i];
        const glm::vec3 &shown = values[i].value;
        if (value.vector) {
            setAnimatedVector(*_parts[value.part], value.type, shown);
        } else {
            setAnimatedFloat(*_parts[value.part], value.type, shown.x);
        }
    }
}

void ModelSceneNode::pose() {
    if (!_lookAt) {
        poseNodes(_posed);
        return;
    }
    const auto held = [this](const NodePose &shown, const glm::mat4 &) {
        return NodePose {.translation = shown.translation, .rotation = _lookAt->rotation, .scale = shown.scale};
    };
    poseNodes(_posed, _lookAt->node, held);
}

void ModelSceneNode::poseNodes(std::vector<glm::mat4x3> &posed) const {
    // No node has the index, so none is turned.
    poseNodes(posed, std::numeric_limits<uint32_t>::max(), [](const NodePose &shown, const glm::mat4 &) { return shown; });
}

void ModelSceneNode::poseNodes(std::vector<glm::mat4x3> &posed, uint32_t bone, BoneTurn turn) const {
    NodeSlots &slots = standingNodes();
    layBaseClips(slots);
    for (size_t i = layerCount(); i-- > 0;) {
        layNodes(_animChannels[i], slots, /*note=*/false);
    }
    const auto &nodes = _model->nodes();
    posed.resize(nodes.size());
    for (size_t index = 0; index < nodes.size(); ++index) {
        const ModelNode &node = *nodes[index];
        const auto &slot = slots[index];
        // A skinned mesh stands under the model itself. It follows its bones
        // alone, also when a clip shrinks the node it is below to nothing.
        const bool skinned = node.isSkinMesh();
        const ModelNode *parent = skinned ? nullptr : node.parent();
        glm::mat4 onParent;
        if (index == bone) {
            const glm::mat4 above {parent ? glm::mat4(posed[parent->index()]) : glm::mat4(1.0f)};
            onParent = joinNodePose(turn(slot.moved ? slot.value : restPose(node), above));
        } else if (slot.moved) {
            onParent = joinNodePose(slot.value);
        } else {
            onParent = skinned ? node.absoluteTransform() : node.localTransform();
        }
        posed[index] = parent ? posed[parent->index()] * onParent : glm::mat4x3(onParent);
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
    channel.time = glm::clamp(time, 0.0f, channelLength(channel));
    channel.startEventsDue = false;
    // The update takes finished clips off.
    channel.finished = false;
    bool frozen = channel.freeze;
    channel.freeze = false;
    updateAnimations(0.0f);
    channel.freeze = frozen;
    if (!_culled) {
        pose();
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
    _below.clear();
    _hiddenNodes.clear();
    _posed.clear();
    _meshes.clear();
    _lights.clear();
    _emitters.clear();
    _parts.clear();

    _model = std::move(model);

    _animChannels.clear();
    _animBlendMode = AnimationBlendMode::Single;
    _stood.clear();
    _values.clear();

    buildParts();
    computeAABB();

    // A look carries over, turned as it was, to a model with its bone, and
    // ends on one without.
    if (_lookAt) {
        if (const auto bone = _model->getNodeByName(_lookAt->bone)) {
            _lookAt->node = bone->index();
        } else {
            _lookAt.reset();
        }
    }
}

} // namespace scene

} // namespace reone
