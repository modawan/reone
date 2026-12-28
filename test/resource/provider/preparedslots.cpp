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

#include <future>

#include <gtest/gtest.h>

#include "../../../src/libs/resource/provider/preparedslots.h"

#include "../../fixtures/system.h"

using namespace reone;
using namespace reone::resource;

namespace {

// What the tests have made. A test can see it let go of.
struct Thing {
    MemoryReservation memory;
    std::function<void()> letGo;

    ~Thing() {
        if (letGo) {
            letGo();
        }
    }
};

struct NoNotes {};

using Things = PreparedSlots<std::string, Thing, NoNotes>;
using Progress = Things::Progress;
using LeftFor = Things::LeftFor;

constexpr std::uint64_t kLimit = 100;
constexpr std::uint64_t kThing = 60;

} // namespace

class PreparedSlotsTest : public testing::Test {
protected:
    std::unique_ptr<Thing> make(std::uint64_t bytes = kThing) {
        auto thing = std::make_unique<Thing>();
        thing->memory = MemoryReservation(_budget);
        thing->memory.grow(bytes);
        return thing;
    }

    /// As a worker does.
    bool fill(const std::string &key, const std::function<std::unique_ptr<Thing>()> &work) {
        auto lock = _things.lock();
        auto &slot = _things.add(key).first;
        return _things.fill(std::move(lock), slot, *_budget, work);
    }

    Progress progress(const std::string &key) {
        auto lock = _things.lock();
        return _things.at(key).progress();
    }

    std::shared_ptr<MemoryBudget> _budget {std::make_shared<MemoryBudget>(kLimit)};
    Things _things;
};

TEST_F(PreparedSlotsTest, a_worker_leaves_a_thing_someone_has_in_hand) {
    auto again = [this](const std::string &key) {
        bool worked = false;
        const auto before = progress(key);
        EXPECT_FALSE(fill(key, [&]() {
            worked = true;
            return make();
        }));
        EXPECT_FALSE(worked);
        EXPECT_EQ(before, progress(key));
    };

    fill("made", [&]() {
        again("made"); // while the first worker makes it
        return make();
    });
    again("made");
    {
        auto lock = _things.lock();
        _things.leave(_things.add("left").first, LeftFor::NotStarted);
    }
    again("left");
    {
        auto lock = _things.lock();
        _things.take(_things.at("left"));
    }
    again("left");
}

// The one who waits holds the lock from before the worker may end until it
// waits, so the worker ends while it is waited for.
TEST_F(PreparedSlotsTest, whoever_waits_is_told_however_the_making_ends) {
    struct Ending {
        std::function<std::unique_ptr<Thing>()> work;
        Progress progress;
        LeftFor leftFor;
        std::uint64_t needed;
    };
    const std::map<std::string, Ending> endings {
        {"made", {[this]() { return make(); }, Progress::Made, LeftFor::Failed, 0}},
        {"held already", {[]() { return nullptr; }, Progress::Left, LeftFor::Held, 0}},
        {"no room", {[this]() {
                         auto other = make();
                         return make();
                     },
                     Progress::Left, LeftFor::NoRoom, kThing}},
        {"too large", {[this]() { return make(kLimit + 1); }, Progress::Left, LeftFor::Oversized, kLimit + 1}},
        {"failed", {[this]() -> std::unique_ptr<Thing> {
                        auto begun = make();
                        throw std::runtime_error("failed");
                    },
                    Progress::Left, LeftFor::Failed, 0}},
        {"threw what is no exception", {[]() -> std::unique_ptr<Thing> { throw 1; }, Progress::Left, LeftFor::Failed, 0}},
    };
    for (const auto &[name, ending] : endings) {
        SCOPED_TRACE(name);
        test::Gate started;
        test::Gate release;
        std::thread worker([&, &key = name, &work = ending.work]() {
            fill(key, [&]() {
                started.open();
                release.wait();
                return work();
            });
        });
        started.wait();
        std::unique_ptr<Thing> taken;
        {
            auto lock = _things.lock();
            auto &slot = _things.at(name);
            EXPECT_EQ(Progress::Running, slot.progress());
            release.open();
            _things.wait(lock, slot);
            EXPECT_EQ(ending.progress, slot.progress());
            EXPECT_EQ(ending.progress == Progress::Made, slot.made() != nullptr);
            if (ending.progress == Progress::Left) {
                EXPECT_EQ(ending.leftFor, slot.leftFor());
            }
            EXPECT_EQ(ending.needed, slot.needed());
            taken = _things.take(slot);
            EXPECT_EQ(Progress::Taken, slot.progress());
        }
        worker.join();
        EXPECT_EQ(taken ? kThing : 0, _budget->reserved()) << "only what was made is held for";
    }
}

TEST_F(PreparedSlotsTest, whoever_waits_for_one_thing_waits_on_when_another_is_made) {
    test::Gate startedA;
    test::Gate startedB;
    test::Gate releaseA;
    test::Gate releaseB;
    std::thread workerA([&]() {
        fill("a", [&]() {
            startedA.open();
            releaseA.wait();
            return make(1);
        });
    });
    std::thread workerB([&]() {
        fill("b", [&]() {
            startedB.open();
            releaseB.wait();
            return make(1);
        });
        // Long enough for one woken by this to go on.
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        releaseA.open();
    });
    startedA.wait();
    startedB.wait();
    {
        auto lock = _things.lock();
        releaseB.open();
        _things.wait(lock, _things.at("a"));
        EXPECT_EQ(Progress::Made, _things.at("a").progress());
    }
    workerA.join();
    workerB.join();
}

TEST_F(PreparedSlotsTest, what_is_made_for_a_table_closed_meanwhile_goes_off_the_lock) {
    std::future<void> locked;
    bool lockWasFree = false;

    EXPECT_FALSE(fill("a", [&]() {
        {
            auto lock = _things.lock();
            EXPECT_TRUE(_things.close().empty());
        }
        auto thing = make();
        thing->letGo = [&]() {
            // Asked for on another thread, as this one may hold it.
            locked = std::async(std::launch::async, [this]() { _things.lock(); });
            lockWasFree = locked.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
        };
        return thing;
    }));

    EXPECT_TRUE(lockWasFree);
    EXPECT_EQ(Progress::Left, progress("a"));
    EXPECT_EQ(0u, _budget->reserved());
}

// A worker may look whether its work was called off, and come to the thing
// once the table is closed.
TEST_F(PreparedSlotsTest, a_worker_begins_nothing_in_a_closed_table) {
    {
        auto lock = _things.lock();
        _things.add("a");
        _things.close();
    }
    bool worked = false;

    EXPECT_FALSE(fill("a", [&]() {
        worked = true;
        return make();
    }));

    EXPECT_FALSE(worked);
    EXPECT_EQ(Progress::NotStarted, progress("a"));
}

TEST_F(PreparedSlotsTest, closing_gives_up_what_was_made_once_and_still_counts_it) {
    fill("a", [this]() { return make(); });

    std::vector<std::unique_ptr<Thing>> made;
    auto lock = _things.lock();
    made = _things.close();

    EXPECT_EQ(1u, made.size());
    EXPECT_TRUE(_things.close().empty());
    EXPECT_FALSE(_things.at("a").made());
    EXPECT_EQ(1, _things.untaken());
    EXPECT_TRUE(_things.closed());
}

// The owner comes to each thing while workers come to them all: it takes what
// a worker made, or makes the thing itself.
TEST_F(PreparedSlotsTest, each_thing_is_made_once_whoever_comes_to_it_first) {
    constexpr int kThings = 200;
    std::vector<std::atomic_int> made(kThings);
    std::vector<std::thread> workers;
    for (int i = 0; i < 3; ++i) {
        workers.emplace_back([&]() {
            for (int thing = kThings - 1; thing >= 0; --thing) {
                fill(std::to_string(thing), [&]() {
                    ++made[thing];
                    return std::make_unique<Thing>();
                });
            }
        });
    }
    int taken = 0;
    int madeHere = 0;
    for (int thing = 0; thing < kThings; ++thing) {
        auto lock = _things.lock();
        auto &slot = _things.add(std::to_string(thing)).first;
        if (slot.progress() == Progress::NotStarted) {
            _things.leave(slot, LeftFor::NotStarted);
        }
        _things.wait(lock, slot);
        auto one = _things.take(slot);
        lock.unlock();
        if (one) {
            ++taken;
        } else {
            ++madeHere;
            ++made[thing];
        }
    }
    for (auto &worker : workers) {
        worker.join();
    }

    EXPECT_EQ(kThings, taken + madeHere);
    EXPECT_TRUE(std::all_of(made.begin(), made.end(), [](const auto &times) { return times == 1; }));
}
