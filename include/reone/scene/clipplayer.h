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

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "reone/graphics/animation.h"
#include "reone/graphics/types.h"
#include "reone/system/functionref.h"

#include "animproperties.h"
#include "types.h"

namespace reone {

namespace graphics {

class LipAnimation;
class Model;
class ModelNode;

} // namespace graphics

namespace scene {

class IClipHost;

/** A node's place, turn and size, as its parent has them. */
struct NodePose {
    glm::vec3 translation {0.0f};
    glm::quat rotation {1.0f, 0.0f, 0.0f, 0.0f};
    float scale {1.0f};

    glm::mat4 transform() const;
};

/** The tracks of a node's transform in a clip, each null if the clip has none. */
struct NodeTracks {
    uint32_t node {0}; /**< by its index (ModelNode::index) */
    const graphics::AnimationTree::Track *position {nullptr};
    const graphics::AnimationTree::Track *orientation {nullptr};
    const graphics::AnimationTree::Track *scale {nullptr};
};

/** The track of a value a clip keys on a part besides its transform. */
struct ValueTrack {
    uint32_t value {0}; /**< by its place among the model's animated values */
    const graphics::AnimationTree::Track *track {nullptr};
};

/** What a clip keys on the model. */
struct ClipTracks {
    std::vector<NodeTracks> nodes; /**< by ascending index */
    std::vector<ValueTrack> values;
};

/** A clip that plays, how far along it is and how far it has come in. */
struct AnimationChannel {
    std::shared_ptr<graphics::Animation> anim;
    std::shared_ptr<graphics::LipAnimation> lipAnim;
    AnimationProperties properties;
    float time {0.0f};
    bool startEventsDue {false};      /**< the channel has yet to move, and passes the events at the end it starts from when it does */
    std::optional<ClipTracks> tracks; /**< found when the clip first shows */
    bool freeze {false};              /**< channel time is not to be updated */
    bool transition {false};          /**< blending in from where the nodes stood */
    bool finished {false};            /**< finished channels will be erased from the queue */
    float weight {0.0f};              /**< how far the channel has come in, from none before it first moves to in full; a layer mixes by it over what the base clips move */
    float left {1.0f};                /**< how much of the way from where they stood the nodes the channel pulls have yet to go */
    float wayTime {0.0f};             /**< the time of the clip by which those nodes pick their way round */

    AnimationChannel(std::shared_ptr<graphics::Animation> anim, std::shared_ptr<graphics::LipAnimation> lipAnim, AnimationProperties properties) :
        anim(std::move(anim)),
        lipAnim(std::move(lipAnim)),
        properties(std::move(properties)) {
        startAt(this->properties.startTime);
    }

    bool isLayer() const { return (properties.flags & AnimationFlags::layer) != 0; }
    /** Whether the channel has moved since it was made, and so shows. */
    bool shows() const { return weight > 0.0f || left < 1.0f; }

    /**
     * Puts the channel at a time from its start, a looping one's taken
     * round its length. At none it starts from its start, which is its end
     * when it plays backwards, and passes the events there when it first
     * moves.
     */
    void startAt(float startTime);
    /** Has the nodes it pulls start from where they stand now. */
    void startPull();
    /** Its time \p dt seconds on, and whether a loop runs past an end on the way. */
    std::pair<float, bool> timeAfter(float dt) const;
};

/**
 * Turns a bone from how the clips have it, on its parent, which is at a place
 * on the model. It is asked in the midst of a pose, so it can't ask a model
 * where something is.
 */
using BoneTurn = FunctionRef<NodePose(const NodePose &shown, const glm::mat4 &parent)>;

/**
 * Plays clips on a model: which of them run, how far along they are, how they
 * blend, and where that has the nodes. It knows the shared model and nothing of
 * the scene. What the clips key on the model's parts goes through its host.
 *
 * Clips are layers, on top, or base clips beneath them, which replace one
 * another unless their flags say otherwise (AnimationFlags).
 */
class ClipPlayer : boost::noncopyable {
public:
    /** The model and the host have to outlive the player. */
    ClipPlayer(const graphics::Model &model, IClipHost &host);

    /**
     * Plays a clip, at the scale of \p properties, which have to give one.
     * False when it already plays as a base clip just so, which changes
     * nothing.
     */
    bool play(const std::shared_ptr<graphics::Animation> &anim, std::shared_ptr<graphics::LipAnimation> lipAnim, AnimationProperties properties);
    /** Starts a clip that plays over. False when it does not play. */
    bool restart(const graphics::Animation &anim);
    /** Takes off the clips of the name. False when none plays. */
    bool remove(const std::string &name);
    /** Has the layers of the name blend out as if they had finished. False when there is none. */
    bool fadeOutLayer(const std::string &name);
    void removeLayers();
    /** Has the base clips of the name play to the end of their round and hold there. */
    void endLoop(const std::string &name);
    /** Shows every clip in full, and until allowTransitions those played from now on. */
    void skipTransitions();
    void allowTransitions() { _skipTransitions = false; }

    /** Holds the front clip still. */
    void pause();
    void resume();
    /** Puts the front clip at a time. */
    void setTime(float time);
    /** Sets the speed of the base clips of the name. */
    void setSpeed(const std::string &name, float speed);

    /**
     * Moves the clips on by \p dt seconds, tells the host what they reach and
     * sets the values they key. Without a clip to play it starts "default",
     * if the model has one.
     */
    void advance(float dt);

    /** The layers first, the newest leading, and then the base clips. */
    const std::vector<AnimationChannel> &channels() const { return _channels; }
    std::optional<std::reference_wrapper<const AnimationChannel>> baseChannel() const;

    /** Changes whenever the clips can have a node elsewhere than before. */
    uint32_t revision() const { return _revision; }
    /** Whether a clip has ever moved the node of \p index or one above it. Any other is where the model's file has it. */
    bool hasMoved(uint32_t index) const { return !_moved.empty() && _moved[index]; }
    /** Works out where the clips have each node on the model, by its index (ModelNode::index). */
    void pose(std::vector<glm::mat4x3> &posed) const;
    /** The same, with the bone of the index turned by \p turn. */
    void pose(std::vector<glm::mat4x3> &posed, uint32_t bone, BoneTurn turn) const;

private:
    enum class BlendMode {
        Single,
        Blend,
        Overlay
    };

    /**
     * Where a node stood when the clips that move it last changed: beneath the
     * layers if a base clip has ever moved it, and otherwise where the lowest
     * layer that stayed had it, or the last to go left it.
     */
    struct StoodNode {
        uint32_t node {0}; /**< by its index (ModelNode::index) */
        bool base {false}; /**< a base clip has moved it */
        NodePose pose;
    };

    /** A value besides the transform that a clip has keyed on a part (IClipHost::animatedKeys), and what it was, as StoodNode has it for a node. */
    struct AnimatedValue {
        uint32_t node {0}; /**< the part's, by its index */
        graphics::ControllerType type {0};
        bool base {false}; /**< a base clip has changed it */
        glm::vec3 stood {0.0f};
    };

    /** A node or a value as clips are laid over it. */
    template <class Value>
    struct Slot;
    using NodeSlots = std::vector<Slot<NodePose>>;
    using ValueSlots = std::vector<Slot<glm::vec3>>;

    const graphics::Model &_model;
    IClipHost &_host;

    /**
     * Layers lead the channels, newest first; the rest are the base channels,
     * which the blend mode describes.
     */
    std::vector<AnimationChannel> _channels;
    BlendMode _blendMode {BlendMode::Single};
    bool _skipTransitions {false};
    uint32_t _revision {0};
    std::vector<bool> _moved; /**< by the index of the node; see hasMoved */

    /**
     * The nodes that clips have moved, but for those that a base clip in full
     * moves. Any other stands as the model has it.
     */
    std::vector<StoodNode> _stood;
    std::vector<AnimatedValue> _values;

    /** Plays \p anim as a layer over the base channels. */
    void playLayer(const std::shared_ptr<graphics::Animation> &anim, std::shared_ptr<graphics::LipAnimation> lipAnim, AnimationProperties properties);
    /** Plays \p anim in the base channels, under the layers. */
    void playBase(const std::shared_ptr<graphics::Animation> &anim, std::shared_ptr<graphics::LipAnimation> lipAnim, AnimationProperties properties);
    /** The number of layers leading the channels. */
    size_t layerCount() const;
    /** Takes out the channels that \p goes picks. Whether there were any. */
    bool eraseChannels(FunctionRef<bool(const AnimationChannel &)> goes);

    void moveOn(float dt);
    void moveOn(AnimationChannel &channel, float dt);
    /** Finds what the clips key that have come to show. */
    void findTracks();
    /** Notes the nodes that \p tracks move, and those below them. */
    void noteMoved(const ClipTracks &tracks);
    /** Adds the tracks the animation's node at \p animIndex and those below it have for \p modelNode and those below it. */
    void matchTracks(const graphics::ModelNode &modelNode, const graphics::AnimationTree &animTree, uint32_t animIndex, ClipTracks &tracks);
    /** The place in _values of a value of the part at \p node, which is added there if no clip has keyed it before. */
    uint32_t valueIndex(uint32_t node, graphics::ControllerType type);

    /**
     * Notes where the nodes and values that clips have moved stand, for what
     * moves them next to start from. Call it before the clips change; \p goes
     * picks those that go, start over or change places.
     */
    void settle(FunctionRef<bool(const AnimationChannel &)> goes);
    /** Lets go of where nodes stood that a base clip now has in full. */
    void dropStood();
    /** Sets the values of the parts as the clips have them now. */
    void setValues();
    /** Every node where it stood. The next call reuses what it returns, as the one for values does. */
    NodeSlots &standingNodes() const;
    ValueSlots &standingValues() const;
    void layBaseClips(NodeSlots &nodes) const;
    /** Lays what a clip keys over what is there, and with \p note notes that as where it stands. Whether it moved the model's root. */
    bool layNodes(const AnimationChannel &clip, NodeSlots &nodes, bool note) const;
    void layValues(const AnimationChannel &clip, ValueSlots &values, bool note) const;

    static BlendMode blendModeOf(int flags);
};

} // namespace scene

} // namespace reone
