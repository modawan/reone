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

#include "reone/graphics/animation.h"

namespace reone {

namespace graphics {

Animation::Animation(
    std::string name,
    float length,
    float transitionTime,
    std::string root,
    std::shared_ptr<AnimationNode> rootNode,
    std::vector<Event> events) :
    _name(std::move(name)),
    _length(length),
    _transitionTime(transitionTime),
    _root(std::move(root)),
    _rootNode(std::move(rootNode)),
    _events(std::move(events)) {
}

namespace {

// Playback pairs the two trees directly. Occasional lookups can walk the
// clip in the same order as the old index (root, then last child first).
template <class Matches>
std::shared_ptr<AnimationNode> findNode(const std::shared_ptr<AnimationNode> &node, const Matches &matches) {
    if (!node || matches(*node)) {
        return node;
    }
    const auto &children = node->children();
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        if (auto found = findNode(*it, matches)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

std::shared_ptr<AnimationNode> Animation::getNodeByNumber(uint16_t number) const {
    return findNode(_rootNode, [number](const AnimationNode &node) { return node.number() == number; });
}

std::shared_ptr<AnimationNode> Animation::getNodeByName(const std::string &name) const {
    return findNode(_rootNode, [&name](const AnimationNode &node) { return node.name() == name; });
}

} // namespace graphics

} // namespace reone
