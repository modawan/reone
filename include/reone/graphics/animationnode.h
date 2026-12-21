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

#include "nodecontrollers.h"

namespace reone {

namespace graphics {

/** One node in a clip. The corresponding ModelNode supplies the rest pose and geometry. */
class AnimationNode : public NodeControllers {
public:
    AnimationNode(uint16_t number, std::string name) :
        _number(number),
        _name(std::move(name)) {
    }

    uint16_t number() const { return _number; }
    const std::string &name() const { return _name; }

    const std::vector<std::shared_ptr<AnimationNode>> &children() const { return _children; }
    void addChild(std::shared_ptr<AnimationNode> child) { _children.push_back(std::move(child)); }

private:
    uint16_t _number;
    std::string _name;
    std::vector<std::shared_ptr<AnimationNode>> _children;
};

} // namespace graphics

} // namespace reone
