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
    /** Another value this one keeps, as a model keeps the one it is built on. */
    std::shared_ptr<Blob> holds;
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

const auto kNoHurry = std::chrono::steady_clock::time_point::max();
const auto kLongPast = std::chrono::steady_clock::time_point::min();

// Decodes a value under key at the given time and lets go of it.
void decodedAt(BlobCache &cache, DemandTime time, const std::string &key, std::uint64_t heap = 1) {
    cache.setDemandTime(time);
    decoded(cache, key, heap, heap);
}

std::set<std::string> keys(const BlobCache &cache) {
    std::set<std::string> held;
    cache.visit([&held](const std::string &key, const BlobCache::Entry &) { held.insert(key); });
    return held;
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

    auto residency = cache.census();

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
    residency = cache.census();

    EXPECT_EQ(1u, residency.held.entries);
    EXPECT_EQ(100u, residency.held.cpuBytes);
    EXPECT_EQ(3u, residency.alone.entries);
    EXPECT_EQ(3010u, residency.alone.cpuBytes);
}

TEST(DecodedCache, should_count_nothing_for_a_cache_that_does_not_say_what_its_values_take) {
    DecodedCache<std::string, Blob> cache;
    auto value = cache.get("a", [](ResourceReads &) { return std::make_shared<Blob>(Blob {100, 40}); }).value;

    auto residency = cache.census();

    EXPECT_EQ(1u, residency.held.entries);
    EXPECT_EQ(0u, residency.held.cpuBytes);
    EXPECT_EQ(0u, residency.held.deviceBytes);
}

TEST(DecodedCache, should_let_go_of_what_nothing_uses_and_nothing_has_asked_for_since) {
    BlobCache cache;
    decodedAt(cache, 1, "old", 100);
    decodedAt(cache, 1, "old and used", 10);
    cache.setDemandTime(1);
    cache.get("old and missing", [](ResourceReads &) { return std::shared_ptr<Blob>(); });
    decodedAt(cache, 2, "asked for again", 1000);
    decodedAt(cache, 3, "new", 10000);
    auto used = cache.find("old and used")->value;
    cache.setDemandTime(3);
    decoded(cache, "asked for again", 0, 0);
    cache.setDemandTime(5);

    auto census = cache.census(3);
    EXPECT_EQ(1u, census.stale.entries);
    EXPECT_EQ(100u, census.stale.cpuBytes);
    auto retired = cache.retire(3, kNoHurry);

    EXPECT_EQ(1u, retired.released.entries);
    EXPECT_EQ(100u, retired.released.cpuBytes);
    EXPECT_EQ(100u, retired.released.deviceBytes);
    EXPECT_FALSE(retired.more);
    EXPECT_EQ((std::set<std::string> {"old and used", "old and missing", "asked for again", "new"}), keys(cache))
        << "an entry for what could not be made holds nothing and is left";
    EXPECT_EQ(0u, cache.census(3).stale.entries);
}

TEST(DecodedCache, should_keep_what_was_in_use_as_long_after_as_what_was_asked_for_then) {
    BlobCache cache;
    decodedAt(cache, 1, "used");
    auto used = cache.find("used")->value;
    cache.setDemandTime(7);

    EXPECT_EQ(0u, cache.retire(7, kNoHurry).released.entries);
    used.reset();

    EXPECT_EQ(7u, cache.find("used")->demanded) << "found in use at 7";
    EXPECT_EQ(0u, cache.retire(7, kNoHurry).released.entries);
    cache.setDemandTime(8);
    EXPECT_EQ(1u, cache.retire(8, kNoHurry).released.entries);
}

// What is in use is kept whatever the time given: the clock decides how long
// a value is kept unasked for, never whether one in use may go.
TEST(DecodedCache, should_keep_what_is_in_use_even_when_told_to_let_go_of_everything) {
    BlobCache cache;
    decodedAt(cache, 1, "used");
    decodedAt(cache, 1, "unused");
    auto used = cache.find("used")->value;

    auto retired = cache.retire(std::numeric_limits<DemandTime>::max(), kNoHurry);

    EXPECT_EQ(1u, retired.released.entries);
    EXPECT_EQ((std::set<std::string> {"used"}), keys(cache));
    EXPECT_EQ(used, cache.find("used")->value);
}

TEST(DecodedCache, should_not_take_looking_at_a_value_for_asking_for_it) {
    BlobCache cache;
    decodedAt(cache, 1, "looked at");
    decodedAt(cache, 1, "used");
    decodedAt(cache, 1, "got");
    decodedAt(cache, 1, "taken in again");
    cache.setDemandTime(2);

    EXPECT_TRUE(cache.find("looked at"));
    cache.visit([](const std::string &, const BlobCache::Entry &) {});
    cache.census(2);
    EXPECT_TRUE(cache.use("used"));
    decoded(cache, "got", 0, 0);
    BlobCache::Entry again;
    again.value = std::make_shared<Blob>();
    cache.insert("taken in again", again);
    BlobCache::Entry made;
    made.value = std::make_shared<Blob>();
    cache.insert("taken in", made);
    again.value.reset();
    made.value.reset();

    EXPECT_EQ(1u, cache.find("looked at")->demanded);
    EXPECT_EQ(2u, cache.find("used")->demanded);
    EXPECT_EQ(2u, cache.find("got")->demanded);
    EXPECT_EQ(1u, cache.find("taken in again")->demanded) << "an entry that is there already is not replaced, nor asked for";
    EXPECT_EQ(2u, cache.find("taken in")->demanded);
    EXPECT_FALSE(cache.use("nowhere"));
    cache.retire(2, kNoHurry);
    EXPECT_EQ((std::set<std::string> {"used", "got", "taken in"}), keys(cache));
}

TEST(DecodedCache, should_not_take_a_time_back_when_the_clock_is_set_back) {
    BlobCache cache;
    decodedAt(cache, 5, "a");

    cache.setDemandTime(2);
    decoded(cache, "a", 0, 0);

    EXPECT_EQ(5u, cache.find("a")->demanded);
    EXPECT_EQ(2u, cache.demandTime());
}

// A value let go of lets go of what it held. Whichever of the two the cache
// comes to first, what was held is kept as what was in use when the turn
// began, and goes when it has gone unasked for as long as anything else.
TEST(DecodedCache, should_keep_what_a_value_let_go_of_was_holding_whichever_is_come_to_first) {
    BlobCache cache;
    cache.setDemandTime(1);
    std::set<std::string> bases;
    for (int i = 0; i < 64; ++i) {
        const std::string base = "base " + std::to_string(i);
        bases.insert(base);
        auto built = std::make_shared<Blob>();
        built->holds = decoded(cache, base, 1, 1);
        BlobCache::Entry entry;
        entry.value = std::move(built);
        cache.insert("built on " + std::to_string(i), std::move(entry));
    }
    cache.setDemandTime(4);

    auto retired = cache.retire(4, kNoHurry);

    EXPECT_EQ(64u, retired.released.entries);
    EXPECT_FALSE(retired.more);
    EXPECT_EQ(bases, keys(cache));
    EXPECT_EQ(0u, cache.retire(4, kNoHurry).released.entries) << "going through again finds nothing more";

    cache.setDemandTime(5);
    EXPECT_EQ(64u, cache.retire(5, kNoHurry).released.entries);
    EXPECT_TRUE(keys(cache).empty());
}

TEST(DecodedCache, should_stop_at_the_deadline_having_let_go_of_one_value_and_go_on_when_called_again) {
    BlobCache cache;
    decodedAt(cache, 1, "a", 10);
    decodedAt(cache, 1, "b", 10);
    decodedAt(cache, 1, "c", 10);
    decodedAt(cache, 2, "new");
    cache.setDemandTime(2);

    auto first = cache.retire(2, kLongPast);
    EXPECT_EQ(1u, first.released.entries) << "a turn lets go of one value however late it is";
    EXPECT_EQ(10u, first.released.cpuBytes);
    EXPECT_TRUE(first.more);
    EXPECT_EQ(3u, keys(cache).size());

    auto second = cache.retire(2, kLongPast);
    EXPECT_EQ(1u, second.released.entries);
    EXPECT_TRUE(second.more);

    auto third = cache.retire(2, kLongPast);
    EXPECT_EQ(1u, third.released.entries);
    EXPECT_FALSE(third.more) << "nothing was left that it did not come to";
    EXPECT_EQ((std::set<std::string> {"new"}), keys(cache));

    auto fourth = cache.retire(2, kLongPast);
    EXPECT_EQ(0u, fourth.released.entries);
    EXPECT_FALSE(fourth.more);
}

TEST(DecodedCache, should_keep_what_is_asked_for_or_taken_into_use_between_two_turns) {
    BlobCache cache;
    for (const char *key : {"a", "b", "c", "d"}) {
        decodedAt(cache, 1, key);
    }
    cache.setDemandTime(2);
    ASSERT_TRUE(cache.retire(2, kLongPast).more);
    auto left = keys(cache);
    ASSERT_EQ(3u, left.size());
    auto key = left.begin();
    const std::string askedFor = *key++;
    const std::string takenIntoUse = *key++;
    const std::string neither = *key;

    // Between the turns: one is asked for and let go of again, one is held.
    cache.use(askedFor);
    auto held = cache.find(takenIntoUse)->value;
    decoded(cache, "e", 1, 1);
    auto retired = cache.retire(2, kNoHurry);

    EXPECT_EQ(1u, retired.released.entries);
    EXPECT_FALSE(retired.more);
    EXPECT_EQ((std::set<std::string> {askedFor, takenIntoUse, "e"}), keys(cache)) << "all but " << neither;
}
