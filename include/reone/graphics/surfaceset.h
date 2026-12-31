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
#include <initializer_list>
#include <set>

namespace reone {

namespace graphics {

/**
 * A set of surface materials, the rows of surfacemat.2da. A material of kCount
 * or more counts as its material modulo kCount.
 */
class SurfaceSet {
public:
    /** How many materials a set can tell apart. */
    static constexpr uint32_t kCount = 32;

    constexpr SurfaceSet() = default;
    constexpr SurfaceSet(std::initializer_list<uint32_t> surfaces) {
        for (uint32_t surface : surfaces) {
            _bits |= bit(surface);
        }
    }
    explicit SurfaceSet(const std::set<uint32_t> &surfaces) {
        for (uint32_t surface : surfaces) {
            _bits |= bit(surface);
        }
    }

    /** Every surface material. */
    static constexpr SurfaceSet all() { return ofBits(~0u); }

    constexpr bool contains(uint32_t surface) const { return (_bits & bit(surface)) != 0; }

    /** The surfaces of this set that are not in the other. */
    constexpr SurfaceSet without(SurfaceSet other) const { return ofBits(_bits & ~other._bits); }

    constexpr bool operator==(const SurfaceSet &) const = default;

private:
    uint32_t _bits {0};

    static constexpr uint32_t bit(uint32_t surface) { return 1u << (surface % kCount); }
    static constexpr SurfaceSet ofBits(uint32_t bits) {
        SurfaceSet surfaces;
        surfaces._bits = bits;
        return surfaces;
    }
};

} // namespace graphics

} // namespace reone
