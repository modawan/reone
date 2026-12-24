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

#include "animationtree.h"

namespace reone {

namespace graphics {

class Animation : boost::noncopyable {
public:
    struct Event {
        float time {0.0f};
        std::string name;
    };

    /** @param tree copied, so that the animation has the room it needs and no more */
    Animation(
        std::string name,
        float length,
        float transitionTime,
        std::string root,
        const AnimationTree &tree,
        std::vector<Event> events);

    const std::string &name() const { return _name; }
    float length() const { return _length; }
    float transitionTime() const { return _transitionTime; }
    const std::string &root() const { return _root; }
    const AnimationTree &tree() const { return _tree; }
    const std::vector<Event> &events() const { return _events; }

private:
    std::string _name;
    float _length {0.0f};
    float _transitionTime {0.0f};
    std::string _root;
    AnimationTree _tree;
    std::vector<Event> _events;
};

} // namespace graphics

} // namespace reone
