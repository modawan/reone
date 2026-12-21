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

#include <boost/container/flat_map.hpp>

#include "keyframetrack.h"
#include "types.h"

namespace reone {

namespace graphics {

/** MDL controllers are shared by the model's base pose and animation clips. */
class NodeControllers : boost::noncopyable {
public:
    // Most nodes have just one track of a given value type.
    template <class Value>
    using KeyframeTrackMap = boost::container::flat_map<ControllerType, KeyframeTrack<Value>>;

    bool positionAtTime(float time, glm::vec3 &position) const {
        return vectorValueAtTime(ControllerTypes::position, time, position);
    }

    bool orientationAtTime(float time, glm::quat &orientation) const {
        return quaternionValueAt(ControllerTypes::orientation, time, orientation);
    }

    bool scaleAtTime(float time, float &scale) const {
        return floatValueAtTime(ControllerTypes::scale, time, scale);
    }

    bool floatValueAtTime(ControllerType type, float time, float &value) const {
        return sample(_floatTracks, type, time, value);
    }

    bool vectorValueAtTime(ControllerType type, float time, glm::vec3 &value) const {
        return sample(_vectorTracks, type, time, value);
    }

    bool quaternionValueAt(ControllerType type, float time, glm::quat &value) const {
        return sample(_quaternionTracks, type, time, value);
    }

    KeyframeTrackMap<float> &floatTracks() { return _floatTracks; }
    KeyframeTrackMap<glm::vec3> &vectorTracks() { return _vectorTracks; }
    KeyframeTrackMap<glm::quat> &quaternionTracks() { return _quaternionTracks; }

    const KeyframeTrackMap<float> &floatTracks() const { return _floatTracks; }
    const KeyframeTrackMap<glm::vec3> &vectorTracks() const { return _vectorTracks; }
    const KeyframeTrackMap<glm::quat> &quaternionTracks() const { return _quaternionTracks; }

protected:
    ~NodeControllers() = default;

private:
    KeyframeTrackMap<glm::vec3> _vectorTracks;
    KeyframeTrackMap<glm::quat> _quaternionTracks;
    KeyframeTrackMap<float> _floatTracks;

    template <class Value>
    static bool sample(const KeyframeTrackMap<Value> &tracks, ControllerType type, float time, Value &value) {
        auto it = tracks.find(type);
        return it != tracks.end() && it->second.valueAtTime(time, value);
    }
};

} // namespace graphics

} // namespace reone
