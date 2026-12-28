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

#include <span>

namespace reone {

namespace graphics {

/** What a track holds at a time. */
template <class Value>
struct Keyframe {
    float time {0.0f};
    Value value {Value()};
};

/**
 * The handles of a key of a curved track, as offsets from its value: the
 * incoming one shapes the curve from the key before, the outgoing one the
 * curve to the key after.
 */
template <class Value>
struct KeyframeHandles {
    Value incoming {Value()};
    Value outgoing {Value()};
};

/** The keys of a track, by ascending time, in arrays kept elsewhere. */
template <class Value>
class KeyframeView {
public:
    /** @param handles one per key of a curved track; none for a track of straight segments */
    KeyframeView(std::span<const Keyframe<Value>> keyframes, std::span<const KeyframeHandles<Value>> handles) :
        _keyframes(keyframes),
        _handles(handles) {
    }

    bool valueAtTime(float time, Value &value) const {
        if (_keyframes.empty()) {
            return false;
        }
        if (_keyframes.size() == 1 || _keyframes.front().time >= time) {
            value = _keyframes.front().value;
            return true;
        }
        // From its last key on, a track holds its last value.
        if (_keyframes.back().time <= time) {
            value = _keyframes.back().value;
            return true;
        }
        // The key at or after the time, which the first is not.
        const auto rest = _keyframes.subspan(1);
        const auto left = static_cast<size_t>(std::ranges::lower_bound(rest, time, {}, &Keyframe<Value>::time) - rest.begin());
        const auto &from = _keyframes[left];
        const auto &to = _keyframes[left + 1];
        const float factor = (time - from.time) / (to.time - from.time);
        value = _handles.empty() ? lineBetween(from.value, to.value, factor)
                                 : curveBetween(from.value, _handles[left].outgoing, _handles[left + 1].incoming, to.value, factor);
        return true;
    }

    std::span<const Keyframe<Value>> keyframes() const { return _keyframes; }
    std::span<const KeyframeHandles<Value>> handles() const { return _handles; }

private:
    std::span<const Keyframe<Value>> _keyframes;
    std::span<const KeyframeHandles<Value>> _handles;

    static Value lineBetween(const Value &from, const Value &to, float factor) {
        // For quaternions we have to use slerp to always take a shorter path.
        if constexpr (std::is_same_v<Value, glm::quat>) {
            return glm::slerp(from, to, factor);
        } else {
            return glm::mix(from, to, factor);
        }
    }

    // A curved segment is the cubic Bezier curve from the left key's value to
    // the right key's, pulled towards the left key's outgoing handle and the
    // right key's incoming one.
    static Value curveBetween(const Value &from, const Value &outgoing, const Value &incoming, const Value &to, float factor) {
        const Value fromHandle = from + outgoing;
        const Value toHandle = to + incoming;
        const float rest = 1.0f - factor;
        return (rest * rest * rest) * from +
               (3.0f * rest * rest * factor) * fromHandle +
               (3.0f * rest * factor * factor) * toHandle +
               (factor * factor * factor) * to;
    }
};

template <class Value>
class KeyframeTrack {
public:
    KeyframeTrack() = default;
    /** Copies the keys of another track. */
    explicit KeyframeTrack(KeyframeView<Value> keys) :
        _keyframes(keys.keyframes().begin(), keys.keyframes().end()),
        _handles(keys.handles().begin(), keys.handles().end()) {
    }

    void add(float time, Value value) {
        _keyframes.push_back({time, std::move(value)});
    }

    /**
     * Adds a key of a curved track, with its handles (KeyframeHandles). A
     * track's keys are all curved or none is.
     */
    void addCurved(float time, Value value, Value incoming, Value outgoing) {
        add(time, std::move(value));
        _handles.push_back({std::move(incoming), std::move(outgoing)});
    }

    void update() {
        auto byTime = [](const auto &lhs, const auto &rhs) {
            return lhs.time < rhs.time;
        };
        if (_handles.empty()) {
            std::sort(_keyframes.begin(), _keyframes.end(), byTime);
            return;
        }
        // The handles move with their keys.
        std::vector<size_t> order(_keyframes.size());
        for (size_t index = 0; index < order.size(); ++index) {
            order[index] = index;
        }
        std::stable_sort(order.begin(), order.end(), [&](size_t lhs, size_t rhs) {
            return byTime(_keyframes[lhs], _keyframes[rhs]);
        });
        std::vector<Keyframe<Value>> keyframes;
        std::vector<KeyframeHandles<Value>> handles;
        keyframes.reserve(order.size());
        handles.reserve(order.size());
        for (size_t index : order) {
            keyframes.push_back(std::move(_keyframes[index]));
            handles.push_back(std::move(_handles[index]));
        }
        _keyframes = std::move(keyframes);
        _handles = std::move(handles);
    }

    bool valueAtTime(float time, Value &value) const { return view().valueAtTime(time, value); }

    /** The track's keys, for as long as it lives and is not changed. */
    KeyframeView<Value> view() const { return {_keyframes, _handles}; }

    const std::vector<Keyframe<Value>> &keyframes() const {
        return _keyframes;
    }

private:
    std::vector<Keyframe<Value>> _keyframes;
    /** One per key of a curved track; empty for a track of straight segments. */
    std::vector<KeyframeHandles<Value>> _handles;
};

} // namespace graphics

} // namespace reone
