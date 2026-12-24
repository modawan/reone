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

#include "reone/graphics/animationtree.h"

#include "reone/system/memorybudget.h"

namespace reone {

namespace graphics {

uint32_t AnimationTree::addNode(uint16_t number) {
    _nodes.push_back({.number = number, .firstTrack = static_cast<uint32_t>(_tracks.size())});
    return static_cast<uint32_t>(_nodes.size() - 1);
}

void AnimationTree::endBranch(uint32_t index) {
    _nodes[index].branchSize = static_cast<uint32_t>(_nodes.size()) - index;
}

std::uint64_t AnimationTree::bytes() const {
    const auto bytesOf = [](const auto &array) -> std::uint64_t {
        return array.empty() ? 0 : heapBytes(array.size() * sizeof(array.front()));
    };
    return bytesOf(_nodes) + bytesOf(_tracks) +
           std::apply([&bytesOf](const auto &...keys) { return (... + (bytesOf(keys.keyframes) + bytesOf(keys.handles))); }, _keys);
}

std::optional<uint32_t> AnimationTree::findChild(uint32_t parent, uint16_t number) const {
    const uint32_t end = parent + _nodes[parent].branchSize;
    for (uint32_t child = parent + 1; child < end; child += _nodes[child].branchSize) {
        if (_nodes[child].number == number) {
            return child;
        }
    }
    return std::nullopt;
}

} // namespace graphics

} // namespace reone
