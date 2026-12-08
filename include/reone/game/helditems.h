/*
 * Copyright (c) 2026 The reone project contributors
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
#include <utility>
#include <vector>

#include "object.h"
#include "object/item.h"

namespace reone {

namespace game {

/**
 * The items an object holds, those \p included chooses or all of them, each
 * by its id with its stack size, as they were when taken. A screen that lists
 * them compares a fresh one to tell whether they have changed.
 */
class HeldItems {
public:
    HeldItems() = default;

    explicit HeldItems(const Object &holder, const std::function<bool(const Item &)> &included = {}) {
        for (const auto &item : holder.items()) {
            if (!included || included(*item)) {
                _items.emplace_back(item->id(), item->stackSize());
            }
        }
    }

    /** Whether the holder holds the same items, as \p included chooses them, with the same stack sizes. */
    bool matches(const Object &holder, const std::function<bool(const Item &)> &included = {}) const {
        size_t taken = 0;
        for (const auto &item : holder.items()) {
            if (included && !included(*item)) {
                continue;
            }
            if (taken == _items.size() || _items[taken] != std::make_pair(item->id(), item->stackSize())) {
                return false;
            }
            ++taken;
        }
        return taken == _items.size();
    }

    bool empty() const { return _items.empty(); }

private:
    std::vector<std::pair<uint32_t, int>> _items;
};

} // namespace game

} // namespace reone
