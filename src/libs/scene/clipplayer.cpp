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

#include "reone/scene/clipplayer.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

#include "reone/graphics/lipanimation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/cliphost.h"
#include "reone/scene/types.h"
#include "reone/system/framerate.h"
#include "reone/system/profilezone.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

// The length of a channel: that of its lip animation, if any.
static float channelLength(const AnimationChannel &channel) {
    return channel.lipAnim ? channel.lipAnim->length() : channel.anim->length();
}

// Lip sync shows in full from its first frame and, once over, fades out over
// half a second; any other clip blends in, and a layer out, over its transition
// time.
static constexpr float kLipSyncFadeOutTime = 0.5f;

static float transitionTime(const AnimationChannel &channel) {
    if (channel.isLayer() && channel.lipAnim) {
        return channel.finished ? kLipSyncFadeOutTime : 0.0f;
    }
    return channel.anim->transitionTime();
}

static NodePose restPose(const ModelNode &node) {
    return {.translation = node.restPosition(), .rotation = node.restOrientation()};
}

glm::mat4 NodePose::transform() const {
    glm::mat4 transform {scale * glm::mat3_cast(rotation)};
    transform[3] = glm::vec4(translation, 1.0f);
    return transform;
}

void AnimationChannel::startAt(float startTime) {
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

void AnimationChannel::startPull() {
    left = 1.0f;
    wayTime = timeAfter(kWayShare * transitionTime(*this)).first;
}

// A channel played backwards runs from its end to its start. A loop that runs
// past an end carries the time it ran over into its next round, up to a whole
// round.
std::pair<float, bool> AnimationChannel::timeAfter(float dt) const {
    const float length = channelLength(*this);
    const bool backwards = properties.speed < 0.0f;
    float after = time + properties.speed * dt;
    const bool wrapped = (properties.flags & AnimationFlags::loop) && (backwards ? after < 0.0f : after > length);
    if (wrapped) {
        after = backwards ? glm::max(0.0f, after + length) : glm::min(length, after - length);
    }
    return {glm::clamp(after, 0.0f, length), wrapped};
}

ClipPlayer::ClipPlayer(const Model &model, IClipHost &host) :
    _model(model),
    _host(host) {
}

bool ClipPlayer::play(const std::shared_ptr<Animation> &anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    if (properties.flags & AnimationFlags::layer) {
        playLayer(anim, std::move(lipAnim), properties);
        return true;
    }
    const auto base = baseChannel();
    if (base && base->get().anim == anim && base->get().lipAnim == lipAnim && base->get().properties == properties) {
        return false;
    }
    playBase(anim, std::move(lipAnim), properties);
    return true;
}

void ClipPlayer::advance(float dt) {
    moveOn(dt);
    allowTransitions();
}

// A layer goes on top of the other layers and removes nothing. A layer already
// running the same animation is moved on top and goes on from where it is; one
// that has finished and is blending out blends back in from its current
// weight, a loop asked for again going on from where it is and anything else
// starting over.
void ClipPlayer::playLayer(const std::shared_ptr<Animation> &anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    const auto running = std::ranges::find_if(_channels, [&anim](const auto &channel) { return channel.isLayer() && channel.anim == anim; });
    if (running == _channels.end()) {
        _channels.insert(_channels.begin(), AnimationChannel(anim, std::move(lipAnim), properties));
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
    std::rotate(_channels.begin(), running, std::next(running));
}

// Anything but a layer replaces the base channels, or joins them in an
// overlay; the layers stay on top of it. A clip that blends pulls the nodes it
// moves from where the clips before it left them, over its transition time; on
// a body no base clip has posed yet it starts in full.
void ClipPlayer::playBase(const std::shared_ptr<Animation> &anim, std::shared_ptr<LipAnimation> lipAnim, AnimationProperties properties) {
    settle([](const AnimationChannel &channel) { return !channel.isLayer(); });
    const BlendMode blendMode = blendModeOf(properties.flags);
    AnimationChannel channel(anim, std::move(lipAnim), properties);
    auto firstBase = _channels.begin() + static_cast<std::ptrdiff_t>(layerCount());
    // A model moved to new staging starts the new clip in full too.
    channel.transition = blendMode == BlendMode::Blend && std::ranges::any_of(_stood, &StoodNode::base) && !_skipTransitions;
    if (blendMode != BlendMode::Overlay || _blendMode != BlendMode::Overlay) {
        firstBase = _channels.erase(firstBase, _channels.end());
    }
    _channels.insert(firstBase, std::move(channel));
    _blendMode = blendMode;
}

size_t ClipPlayer::layerCount() const {
    size_t count = 0;
    while (count < _channels.size() && _channels[count].isLayer()) {
        ++count;
    }
    return count;
}

std::optional<std::reference_wrapper<const AnimationChannel>> ClipPlayer::baseChannel() const {
    const size_t layers = layerCount();
    if (layers == _channels.size()) {
        return std::nullopt;
    }
    return _channels[layers];
}

bool ClipPlayer::eraseChannels(FunctionRef<bool(const AnimationChannel &)> goes) {
    if (std::ranges::none_of(_channels, goes)) {
        return false;
    }
    settle(goes);
    std::erase_if(_channels, goes);
    return true;
}

bool ClipPlayer::remove(const std::string &name) {
    const std::string lower(boost::to_lower_copy(name));
    const bool removed = eraseChannels([&lower](const AnimationChannel &channel) { return channel.anim && channel.anim->name() == lower; });
    if (removed && !baseChannel()) {
        _blendMode = BlendMode::Single;
    }
    return removed;
}

bool ClipPlayer::fadeOutLayer(const std::string &name) {
    auto lower = boost::to_lower_copy(name);
    bool found = false;
    const size_t layers = layerCount();
    for (size_t i = 0; i < layers; ++i) {
        if (_channels[i].anim->name() != lower) {
            continue;
        }
        _channels[i].finished = true;
        found = true;
    }
    return found;
}

void ClipPlayer::removeLayers() {
    eraseChannels([](const AnimationChannel &channel) { return channel.isLayer(); });
}

void ClipPlayer::skipTransitions() {
    for (auto &channel : _channels) {
        channel.transition = false;
    }
    _skipTransitions = true;
}

bool ClipPlayer::restart(const Animation &anim) {
    auto channel = std::find_if(_channels.begin(), _channels.end(), [&](const auto &channel) {
        return channel.anim.get() == &anim;
    });
    if (channel == _channels.end()) {
        return false;
    }

    // A layer that starts over stays where it is among the others.
    settle([&channel](const AnimationChannel &other) { return !other.isLayer() && &other == &*channel; });
    channel->startAt(0.0f);
    channel->finished = false;
    return true;
}

void ClipPlayer::endLoop(const std::string &name) {
    auto lower = boost::to_lower_copy(name);
    for (size_t i = layerCount(); i < _channels.size(); ++i) {
        auto &channel = _channels[i];
        if (channel.anim && channel.anim->name() == lower) {
            channel.properties.flags = (channel.properties.flags & ~AnimationFlags::loop) | AnimationFlags::hold;
        }
    }
}

void ClipPlayer::pause() {
    if (_channels.empty()) {
        return;
    }
    _channels.front().freeze = true;
}

void ClipPlayer::resume() {
    if (_channels.empty()) {
        return;
    }
    _channels.front().freeze = false;
}

void ClipPlayer::setTime(float time) {
    if (_channels.empty()) {
        return;
    }
    auto &channel = _channels.front();
    channel.time = glm::clamp(time, 0.0f, channelLength(channel));
    ++_revision;
    channel.startEventsDue = false;
    // Moving on takes finished clips off.
    channel.finished = false;
    bool frozen = channel.freeze;
    channel.freeze = false;
    moveOn(0.0f);
    channel.freeze = frozen;
}

void ClipPlayer::setSpeed(const std::string &name, float speed) {
    std::string lower(boost::to_lower_copy(name));
    for (size_t i = layerCount(); i < _channels.size(); ++i) {
        if (_channels[i].anim->name() == lower) {
            _channels[i].properties.speed = speed;
        }
    }
}

ClipPlayer::BlendMode ClipPlayer::blendModeOf(int flags) {
    return (flags & AnimationFlags::blend) ? BlendMode::Blend : ((flags & AnimationFlags::overlay) ? BlendMode::Overlay : BlendMode::Single);
}

void ClipPlayer::moveOn(float dt) {
    R_PROFILE_ZONE("ClipPlayer::advance");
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
        if (_blendMode == BlendMode::Blend) {
            return !channel.transition && !(channel.properties.flags & AnimationFlags::hold);
        }
        return (channel.properties.flags & AnimationFlags::fireForget) != 0;
    });

    if (_channels.empty()) {
        // As the nodes, the values are where the last clips to go left them.
        setValues();
        if (const auto anim = _model.getAnimation("default")) {
            auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
            properties.scale = _model.animationScaleFor(*anim);
            play(anim, nullptr, properties);
        }
        return;
    }

    // A frozen channel comes in no further: its nodes stay where they are.
    bool arrived = false;
    for (auto &channel : _channels) {
        if (channel.anim && !channel.freeze) {
            const bool pulled = channel.left > 0.0f;
            moveOn(channel, dt);
            arrived = arrived || (!channel.isLayer() && pulled && channel.left <= 0.0f);
        }
    }
    findTracks();
    if (arrived) {
        dropStood();
    }
    setValues();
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

void ClipPlayer::moveOn(AnimationChannel &channel, float dt) {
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
            _host.onClipEvent(event.name);
        }
    }

    if (wrapped) {
        _host.onClipLooped(channel.anim->root());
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
    const float leftBefore = channel.left;
    channel.left *= transitionLeft(blendTime, weightBefore, channel.weight);
    channel.transition = channel.transition && channel.weight < 1.0f;

    // A clip held at its end leaves every node where it is.
    if (channel.time != oldTime || channel.weight != weightBefore || channel.left != leftBefore) {
        ++_revision;
    }
}

void ClipPlayer::findTracks() {
    for (auto &channel : _channels) {
        if (channel.shows() && !channel.tracks) {
            channel.tracks.emplace();
            // An animation without nodes animates none.
            if (const AnimationTree &animTree = channel.anim->tree(); !animTree.empty()) {
                matchTracks(*_model.rootNode(), animTree, 0, *channel.tracks);
                noteMoved(*channel.tracks);
            }
        }
    }
}

void ClipPlayer::noteMoved(const ClipTracks &tracks) {
    if (tracks.nodes.empty()) {
        return;
    }
    const auto &nodes = _model.nodes();
    _moved.resize(nodes.size());
    for (const auto &node : tracks.nodes) {
        _moved[node.node] = true;
    }
    // A parent comes before its children. A skinned mesh stands under the model
    // itself.
    for (size_t i = 1; i < nodes.size(); ++i) {
        if (!nodes[i]->isSkinMesh() && _moved[nodes[i]->parent()->index()]) {
            _moved[i] = true;
        }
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
void ClipPlayer::matchTracks(const ModelNode &modelNode, const AnimationTree &animTree, uint32_t animIndex, ClipTracks &tracks) {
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
        const AnimatedKeys keys = _host.animatedKeys(modelNode.index());
        for (const ControllerType type : keys.floats) {
            if (auto *track = animTree.findTrack<float>(animNode, type)) {
                tracks.values.push_back({.value = valueIndex(modelNode.index(), type), .track = track});
            }
        }
        for (const ControllerType type : keys.vectors) {
            if (auto *track = animTree.findTrack<glm::vec3>(animNode, type)) {
                tracks.values.push_back({.value = valueIndex(modelNode.index(), type), .track = track});
            }
        }
    }
    for (auto &child : modelNode.children()) {
        if (const auto animChild = animTree.findChild(animIndex, child->number())) {
            matchTracks(*child, animTree, *animChild, tracks);
        }
    }
}

uint32_t ClipPlayer::valueIndex(uint32_t node, ControllerType type) {
    const auto known = std::ranges::find_if(_values, [node, type](const auto &value) { return value.node == node && value.type == type; });
    if (known == _values.end()) {
        // No clip has changed it yet.
        _values.push_back({.node = node, .type = type, .stood = _host.animatedValue(node, type)});
        return static_cast<uint32_t>(_values.size() - 1);
    }
    return static_cast<uint32_t>(known - _values.begin());
}

// What a clip gives at one of its times.
class ClipSample {
public:
    ClipSample(const AnimationChannel &clip, float time) :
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
    std::optional<NodePose> pose(const NodeTracks &tracks, const ModelNode &node) const {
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
struct ClipPlayer::Slot {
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

ClipPlayer::NodeSlots &ClipPlayer::standingNodes() const {
    // One for all models, as a thread poses one at a time.
    static thread_local NodeSlots nodes;
    nodes.assign(_model.nodes().size(), {});
    for (const auto &stood : _stood) {
        nodes[stood.node] = {stood.pose, stood.base};
    }
    return nodes;
}

ClipPlayer::ValueSlots &ClipPlayer::standingValues() const {
    static thread_local ValueSlots values;
    values.clear();
    for (const auto &value : _values) {
        values.emplace_back(value.stood, value.base);
    }
    return values;
}

bool ClipPlayer::layNodes(const AnimationChannel &clip, NodeSlots &nodes, bool note) const {
    if (!clip.shows()) {
        return false;
    }
    const ClipSample now(clip, clip.time);
    const ClipSample ahead(clip, clip.wayTime);
    bool rootMoved = false;
    for (const auto &tracks : clip.tracks->nodes) {
        const ModelNode &node = *_model.nodes()[tracks.node];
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

void ClipPlayer::layValues(const AnimationChannel &clip, ValueSlots &values, bool note) const {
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
void ClipPlayer::layBaseClips(NodeSlots &nodes) const {
    const size_t layers = layerCount();
    bool rootMoved = false;
    for (size_t i = _channels.size(); i-- > layers;) {
        rootMoved = layNodes(_channels[i], nodes, /*note=*/false) || rootMoved;
    }
    if (rootMoved) {
        return;
    }
    const NodePose rest = restPose(*_model.rootNode());
    auto &root = nodes.front();
    if (!root.moved) {
        root = {rest, false};
    }
    const AnimationChannel *newest = layers < _channels.size() ? &_channels[layers] : nullptr;
    const float share = newest ? 1.0f - newest->left : 0.0f;
    root.lay(newest && newest->shows(), share, share >= 1.0f ? rest : mixPoses(root.value, rest, share, rest.rotation));
}

void ClipPlayer::settle(FunctionRef<bool(const AnimationChannel &)> goes) {
    if (std::ranges::none_of(_channels, &AnimationChannel::shows)) {
        return;
    }
    ++_revision;
    const bool baseGoes = std::ranges::any_of(_channels, [&goes](const auto &channel) { return !channel.isLayer() && goes(channel); });
    const size_t layers = layerCount();
    NodeSlots &nodes = standingNodes();
    ValueSlots &values = standingValues();
    const auto forEachSlot = [&nodes, &values](auto &&visit) {
        std::ranges::for_each(nodes, visit);
        std::ranges::for_each(values, visit);
    };
    layBaseClips(nodes);
    for (size_t i = _channels.size(); i-- > layers;) {
        layValues(_channels[i], values, /*note=*/false);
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
        const AnimationChannel &layer = _channels[i];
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
    for (auto &channel : _channels) {
        if (channel.isLayer()) {
            channel.startPull();
        }
    }
}

void ClipPlayer::dropStood() {
    NodeSlots &nodes = standingNodes();
    layBaseClips(nodes);
    std::erase_if(_stood, [&nodes](const StoodNode &stood) { return nodes[stood.node].inFull; });
    _stood.shrink_to_fit();
}

void ClipPlayer::setValues() {
    if (_values.empty()) {
        return;
    }
    ValueSlots &values = standingValues();
    for (size_t i = _channels.size(); i-- > 0;) {
        layValues(_channels[i], values, /*note=*/false);
    }
    for (size_t i = 0; i < _values.size(); ++i) {
        _host.setAnimatedValue(_values[i].node, _values[i].type, values[i].value);
    }
}

void ClipPlayer::pose(std::vector<glm::mat4x3> &posed) const {
    // No node has the index, so none is turned.
    pose(posed, std::numeric_limits<uint32_t>::max(), [](const NodePose &shown, const glm::mat4 &) { return shown; });
}

void ClipPlayer::pose(std::vector<glm::mat4x3> &posed, uint32_t bone, BoneTurn turn) const {
    NodeSlots &slots = standingNodes();
    layBaseClips(slots);
    for (size_t i = layerCount(); i-- > 0;) {
        layNodes(_channels[i], slots, /*note=*/false);
    }
    const auto &nodes = _model.nodes();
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
            onParent = turn(slot.moved ? slot.value : restPose(node), above).transform();
        } else if (slot.moved) {
            onParent = slot.value.transform();
        } else {
            onParent = skinned ? node.absoluteTransform() : node.localTransform();
        }
        posed[index] = parent ? posed[parent->index()] * onParent : glm::mat4x3(onParent);
    }
}

} // namespace scene

} // namespace reone
