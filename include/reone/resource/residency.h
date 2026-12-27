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

namespace reone {

namespace resource {

/**
 * A time on the clock of whoever asks for resources. Those that keep
 * resources know only earlier from later by it: a game may count the loads
 * it has finished, a client that streams a world whatever it measures demand
 * by.
 */
using DemandTime = std::uint64_t;

/**
 * What a decoded value was counted as taking when its cache took it in.
 *
 * Counted from the sizes of the value's own data, once, and not measured:
 * what the allocator and the graphics driver keep for it is more. The sum
 * over a cache is neither the memory of the process nor video memory.
 */
struct ResourceCost {
    /** Bytes of the heap the value's data takes. */
    std::uint64_t cpuBytes {0};
    /** Bytes of the value's data handed to the graphics device: what was sent, not what the device keeps. */
    std::uint64_t deviceBytes {0};
};

/** A number of cache entries and what they were counted as taking. */
struct ResidencyShare {
    std::uint64_t entries {0};
    std::uint64_t cpuBytes {0};
    std::uint64_t deviceBytes {0};

    void add(const ResourceCost &cost) {
        ++entries;
        cpuBytes += cost.cpuBytes;
        deviceBytes += cost.deviceBytes;
    }
};

/**
 * What a cache holds, each entry counted once under what keeps its value.
 * A value several users share is one entry and is counted once.
 */
struct Residency {
    /** Held outside the cache too: something uses the value. */
    ResidencyShare held;
    /** Held by the cache alone: nothing uses the value now. */
    ResidencyShare alone;
    /** Of what the cache holds alone, what was last asked for before the time the census was given. */
    ResidencyShare stale;
    /** Entries for what could not be made: no value, and nothing counted. */
    ResidencyShare absent;
};

/** What one turn of retiring did. */
struct Retired {
    /** What the cache let go of, as it was counted when taken in. */
    ResidencyShare released;
    /** The turn ended with entries it had not come to, or was not taken: there is more to do. */
    bool more {false};
};

} // namespace resource

} // namespace reone
