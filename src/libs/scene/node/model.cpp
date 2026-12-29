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
#include <optional>
#include <span>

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
#include "reone/scene/clipplayer.h"
#include "reone/scene/graph.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/render/pass.h"
#include "reone/scene/types.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace scene {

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
    _usage(usage),
    _clips(std::make_unique<ClipPlayer>(*_model, static_cast<IClipHost &>(*this))) {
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
        _clips->allowTransitions();
        return;
    }
    // Those on the model go first: a clip's events are heard after those of
    // what hangs from the model.
    for (const auto &below : _below) {
        if (auto *model = below.model()) {
            model->moveClips(dt);
        }
    }
    _clips->advance(dt);
}

void ModelSceneNode::moveLooks(float dt) {
    R_PROFILE_ZONE("ModelSceneNode::moveLooks");
    if (!_enabled) {
        return;
    }
    if (_lookAt) {
        const glm::mat4 place {absoluteTransform()};
        const auto turn = [this, dt, &place](const NodePose &shown, const glm::mat4 &parent) { return turnLook(dt, shown, place * parent); };
        _clips->pose(_posed, _lookAt->node, turn);
    } else if (!_culled && !_clips->channels().empty()) {
        // Only what is in view is posed.
        _clips->pose(_posed);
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

    if (!_clips->play(anim, lipAnim, properties)) {
        return;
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

bool ModelSceneNode::isAnimationFinished() const {
    return _clips->channels().empty() || _clips->channels().front().finished;
}

std::string ModelSceneNode::activeAnimationName() const {
    if (_clips->channels().empty()) {
        return "";
    }
    const AnimationChannel &channel = _clips->channels().front();
    return channel.anim->name();
}

bool ModelSceneNode::restartAnimation(const std::string &name) {
    const auto anim = _model->getAnimation(name);
    return anim && _clips->restart(*anim);
}

void ModelSceneNode::endAnimationLoop(const std::string &name) {
    _clips->endLoop(name);
    forEachWorn([&name](ModelSceneNode &worn) { worn.endAnimationLoop(name); });
}

void ModelSceneNode::pauseAnimation() {
    _clips->pause();
}

void ModelSceneNode::resumeAnimation() {
    _clips->resume();
}

void ModelSceneNode::setAnimationTime(float time) {
    _clips->setTime(time);
    if (!_culled && !_clips->channels().empty()) {
        pose();
    }
}

void ModelSceneNode::setAnimationSpeed(const std::string &name, float speed) {
    _clips->setSpeed(name, speed);
    forEachWorn([&name, speed](ModelSceneNode &worn) { worn.setAnimationSpeed(name, speed); });
}

bool ModelSceneNode::removeAnimation(const std::string &name) {
    return _clips->remove(name);
}

bool ModelSceneNode::fadeOutLayer(const std::string &name) {
    return _clips->fadeOutLayer(name);
}

void ModelSceneNode::removeLayers() {
    _clips->removeLayers();
}

void ModelSceneNode::skipTransitions() {
    _clips->skipTransitions();
    forEachWorn([](ModelSceneNode &worn) { worn.skipTransitions(); });
}

const std::vector<AnimationChannel> &ModelSceneNode::animationChannels() const {
    return _clips->channels();
}

size_t ModelSceneNode::animationChannelCount() const {
    return _clips->channels().size();
}

std::optional<std::reference_wrapper<const AnimationChannel>> ModelSceneNode::baseAnimationChannel() const {
    return _clips->baseChannel();
}

bool ModelSceneNode::isAnimationPlaying(const std::string &name) const {
    std::string lower(boost::to_lower_copy(name));
    for (const auto &channel : _clips->channels()) {
        if (channel.anim && channel.anim->name() == lower) {
            return true;
        }
    }
    return false;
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
NodePose ModelSceneNode::turnLook(float dt, const NodePose &shown, const glm::mat4 &parent) {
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
        const glm::mat4 world {hungAt * turned().transform()};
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

void ModelSceneNode::onClipEvent(const std::string &name) {
    if (name == kDetonateEvent) {
        for (auto *emitter : _emitters) {
            emitter->detonate();
        }
    } else if (_animEventListener) {
        _sceneGraph.queueAnimationEvent(*this, name);
    }
}

void ModelSceneNode::onClipLooped(const std::string &root) {
    for (auto *emitter : _emitters) {
        if (doesNodeHaveAncestor(emitter->modelNode(), root)) {
            emitter->rearmSingle();
        }
    }
}

AnimatedKeys ModelSceneNode::animatedKeys(uint32_t node) const {
    return _model->nodes()[node]->isDummy() ? AnimatedKeys() : _parts[partAt(node)]->animatedKeys();
}

glm::vec3 ModelSceneNode::animatedValue(uint32_t node, ControllerType type) const {
    return _parts[partAt(node)]->animatedValue(type);
}

void ModelSceneNode::setAnimatedValue(uint32_t node, ControllerType type, const glm::vec3 &value) {
    _parts[partAt(node)]->setAnimatedValue(type, value);
}

void ModelSceneNode::pose() {
    if (!_lookAt) {
        _clips->pose(_posed);
        return;
    }
    const auto held = [this](const NodePose &shown, const glm::mat4 &) {
        return NodePose {.translation = shown.translation, .rotation = _lookAt->rotation, .scale = shown.scale};
    };
    _clips->pose(_posed, _lookAt->node, held);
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

    _clips = std::make_unique<ClipPlayer>(*_model, static_cast<IClipHost &>(*this));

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
