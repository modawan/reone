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

#include <gtest/gtest.h>

#include "reone/resource/decodedcache.h"

using namespace reone;
using namespace reone::resource;

namespace {

struct Blob {
    std::uint64_t heap {0};
    std::uint64_t device {0};
};

struct BlobCost {
    static int asked;
    ResourceCost operator()(const Blob &blob) const {
        ++asked;
        return ResourceCost {blob.heap, blob.device};
    }
};

int BlobCost::asked = 0;

using BlobCache = DecodedCache<std::string, Blob, std::hash<std::string>, BlobCost>;

std::shared_ptr<Blob> decoded(BlobCache &cache, const std::string &key, std::uint64_t heap, std::uint64_t device) {
    return cache.get(key, [&](ResourceReads &) { return std::make_shared<Blob>(Blob {heap, device}); }).value;
}

bool heldOutside(const BlobCache::Entry &entry) {
    return entry.value.use_count() > 1;
}

} // namespace

TEST(DecodedCache, should_count_what_a_value_takes_once_when_it_is_taken_in) {
    BlobCost::asked = 0;
    BlobCache cache;

    auto first = decoded(cache, "a", 100, 40);
    auto again = decoded(cache, "a", 999, 999);
    BlobCache::Entry made;
    made.value = std::make_shared<Blob>(Blob {7, 3});
    cache.insert("b", made);
    cache.insert("b", made);

    EXPECT_EQ(first, again);
    EXPECT_EQ(2, BlobCost::asked) << "once for the value decoded and once for the one taken in, not at each hand-out";
    EXPECT_EQ(100u, cache.find("a")->cost.cpuBytes);
    EXPECT_EQ(40u, cache.find("a")->cost.deviceBytes);
    EXPECT_EQ(7u, cache.find("b")->cost.cpuBytes);
    EXPECT_EQ(3u, cache.find("b")->cost.deviceBytes);
}

TEST(DecodedCache, should_count_each_entry_once_under_what_keeps_its_value) {
    BlobCache cache;
    auto shared = decoded(cache, "shared", 100, 40);
    auto alsoShared = decoded(cache, "shared", 100, 40);
    auto used = decoded(cache, "used", 10, 4);
    decoded(cache, "idle", 1000, 400);
    decoded(cache, "idle too", 2000, 800);
    cache.get("missing", [](ResourceReads &) { return std::shared_ptr<Blob>(); });

    auto residency = cache.census(heldOutside);

    EXPECT_EQ(2u, residency.held.entries) << "a value two users share is one entry";
    EXPECT_EQ(110u, residency.held.cpuBytes);
    EXPECT_EQ(44u, residency.held.deviceBytes);
    EXPECT_EQ(2u, residency.alone.entries);
    EXPECT_EQ(3000u, residency.alone.cpuBytes);
    EXPECT_EQ(1200u, residency.alone.deviceBytes);
    EXPECT_EQ(1u, residency.absent.entries);
    EXPECT_EQ(0u, residency.absent.cpuBytes);

    // when: the last user of a value lets go of it
    used.reset();
    residency = cache.census(heldOutside);

    EXPECT_EQ(1u, residency.held.entries);
    EXPECT_EQ(100u, residency.held.cpuBytes);
    EXPECT_EQ(3u, residency.alone.entries);
    EXPECT_EQ(3010u, residency.alone.cpuBytes);
}

TEST(DecodedCache, should_count_nothing_for_a_cache_that_does_not_say_what_its_values_take) {
    DecodedCache<std::string, Blob> cache;
    auto value = cache.get("a", [](ResourceReads &) { return std::make_shared<Blob>(Blob {100, 40}); }).value;

    auto residency = cache.census([](const auto &entry) { return entry.value.use_count() > 1; });

    EXPECT_EQ(1u, residency.held.entries);
    EXPECT_EQ(0u, residency.held.cpuBytes);
    EXPECT_EQ(0u, residency.held.deviceBytes);
}
