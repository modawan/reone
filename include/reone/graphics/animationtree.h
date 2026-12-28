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

#include <cassert>
#include <optional>
#include <span>
#include <tuple>

#include "keyframetrack.h"
#include "types.h"

namespace reone {

namespace graphics {

/**
 * The nodes of an animation and what it keys on each, in a few arrays for the
 * whole animation.
 *
 * Nodes come depth first with the root at 0, so a node is followed by those
 * below it, and those by its next sibling.
 */
class AnimationTree {
public:
    struct Node {
        uint16_t number {0}; /**< the number of the model's node it moves (ModelNode::number) */
        uint16_t numTracks {0};
        uint32_t firstTrack {0};
        uint32_t branchSize {1}; /**< the node and all below it */
    };

    enum class ValueType : uint8_t {
        Float,
        Vector,
        Quaternion
    };

    struct Track {
        ControllerType controller {0};
        uint16_t numKeys {0}; /**< a file counts them in 16 bits too */
        ValueType valueType {ValueType::Float};
        bool curved {false};
        uint32_t firstKey {0};
        uint32_t firstHandles {0}; /**< of a curved track */
    };

    // Building

    /**
     * Adds a node after the last. Its tracks are added next, then the nodes
     * below it, and then endBranch closes it.
     *
     * @return the node's index
     */
    uint32_t addNode(uint16_t number);

    /** Adds a track to the node added last. */
    template <class Value>
    void addTrack(ControllerType controller, KeyframeView<Value> keys) {
        auto &[keyframes, handles] = std::get<Keys<Value>>(_keys);
        _tracks.push_back({.controller = controller,
                           .numKeys = static_cast<uint16_t>(keys.keyframes().size()),
                           .valueType = valueType<Value>(),
                           .curved = !keys.handles().empty(),
                           .firstKey = static_cast<uint32_t>(keyframes.size()),
                           .firstHandles = static_cast<uint32_t>(handles.size())});
        keyframes.insert(keyframes.end(), keys.keyframes().begin(), keys.keyframes().end());
        handles.insert(handles.end(), keys.handles().begin(), keys.handles().end());
        ++_nodes.back().numTracks;
    }

    /** Ends the branch of the node at \p index: all added since are below it. */
    void endBranch(uint32_t index);

    // END Building

    bool empty() const { return _nodes.empty(); }
    const std::vector<Node> &nodes() const { return _nodes; }

    /** What its arrays take of the heap, as heapBytes counts it. */
    std::uint64_t bytes() const;

    std::span<const Track> tracks(const Node &node) const { return std::span(_tracks).subspan(node.firstTrack, node.numTracks); }

    /** The first node right below the one at \p parent that has the number, or none. */
    std::optional<uint32_t> findChild(uint32_t parent, uint16_t number) const;

    /** The node's track of such values for a controller, or null without one or its keys. */
    template <class Value>
    const Track *findTrack(const Node &node, ControllerType controller) const {
        for (const auto &track : tracks(node)) {
            if (track.controller == controller && track.valueType == valueType<Value>()) {
                return track.numKeys > 0 ? &track : nullptr;
            }
        }
        return nullptr;
    }

    /** The keys of a track of such values. */
    template <class Value>
    KeyframeView<Value> keys(const Track &track) const {
        assert(track.valueType == valueType<Value>());
        const auto &[keyframes, handles] = std::get<Keys<Value>>(_keys);
        return {std::span(keyframes).subspan(track.firstKey, track.numKeys),
                std::span(handles).subspan(track.firstHandles, track.curved ? track.numKeys : 0)};
    }

    template <class Value>
    bool valueAtTime(const Track &track, float time, Value &value) const {
        return keys<Value>(track).valueAtTime(time, value);
    }

private:
    template <class Value>
    struct Keys {
        std::vector<Keyframe<Value>> keyframes;
        std::vector<KeyframeHandles<Value>> handles;
    };

    std::vector<Node> _nodes;
    std::vector<Track> _tracks;
    std::tuple<Keys<float>, Keys<glm::vec3>, Keys<glm::quat>> _keys;

    template <class Value>
    static constexpr ValueType valueType() {
        if constexpr (std::is_same_v<Value, float>) {
            return ValueType::Float;
        } else if constexpr (std::is_same_v<Value, glm::vec3>) {
            return ValueType::Vector;
        } else {
            static_assert(std::is_same_v<Value, glm::quat>);
            return ValueType::Quaternion;
        }
    }
};

} // namespace graphics

} // namespace reone
