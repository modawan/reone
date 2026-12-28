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

#include <cassert>

#include "reone/system/memorybudget.h"

namespace reone {

namespace resource {

/**
 * What workers make ahead of need for the thread that owns it, each thing in
 * a slot under its key: who has it in hand, and what became of it.
 *
 * A thing is made once: by the worker that fills its slot, or by the owner,
 * when it is left to it. A slot changes in these ways and in no other:
 *
 *     NotStarted -> Running -> Made     fill, on a worker
 *                   Running -> Left     fill, when nothing came of it
 *     NotStarted -> Left                leave
 *     Left -> NotStarted                giveBack
 *     Made, Left -> Taken               take, for good
 *
 * Closing ends the table, for good. Nothing more is begun in it, what a
 * worker is still making is not kept, and nothing is taken from it: a slot
 * says Made when the thing was made and never taken, for whoever counts it,
 * and holds nothing.
 *
 * This is a table and not a scheduler. How work reaches the workers, what is
 * made more urgent, what is given to them again and when the owner stops
 * coming back for it is up to whoever keeps the table. What that is decided
 * by is guarded by the table's lock too, so that it and the slots change
 * together. No other lock is taken here.
 *
 * All but lock and fill is called with the lock held. What take and close
 * give is let go of off it, as letting go of it can take long.
 *
 * @tparam Notes what whoever keeps the table notes of each thing
 */
template <class Key, class Value, class Notes, class Hash = std::hash<Key>>
class PreparedSlots : boost::noncopyable {
public:
    using Lock = std::unique_lock<std::mutex>;

    enum class Progress {
        NotStarted,
        /** A worker is making it. */
        Running,
        /** Made by a worker, and not yet taken. */
        Made,
        /** Left to the owner, which has not taken it on yet. */
        Left,
        /** The owner's: what was made was handed over, or it is its own to make. */
        Taken
    };

    /** Why a thing is left to the owner. */
    enum class LeftFor {
        /** No worker had started it. */
        NotStarted,
        /** The workers took no job for it. */
        Refused,
        /** The budget had no room for it then. */
        NoRoom,
        /** It is too large for the budget ever to hold. */
        Oversized,
        /** Making it threw: the owner makes it, and meets the failure there. */
        Failed,
        /** The owner holds it already. */
        Held,
        /** No one asked for it ahead: the owner came to it first. */
        NotAsked
    };

    class Slot {
    public:
        Notes notes;

        Progress progress() const { return _progress; }
        /** Why the thing is left to the owner, when it is. */
        LeftFor leftFor() const { return _leftFor; }
        /** The least making it was found to need, when the budget turned it away. */
        std::uint64_t needed() const { return _needed; }
        /** What was made, until it is taken; none otherwise. */
        const Value *made() const { return _made.get(); }

    private:
        friend class PreparedSlots;

        Progress _progress {Progress::NotStarted};
        LeftFor _leftFor {LeftFor::NotStarted};
        std::uint64_t _needed {0};
        std::unique_ptr<Value> _made;
    };

    // A slot stays where it is while the table grows, so one is held by
    // reference across a wait and while it is filled.
    using Slots = std::unordered_map<Key, Slot, Hash>;

    Lock lock() const { return Lock {_mutex}; }

    const Slots &all() const { return _slots; }
    Slot &at(const Key &key) { return _slots.at(key); }

    /** The slot under key, and whether it is new. */
    std::pair<Slot &, bool> add(const Key &key) {
        auto added = _slots.try_emplace(key);
        return {added.first->second, added.second};
    }

    /** Leaves to the owner a thing no worker has started. */
    void leave(Slot &slot, LeftFor why) {
        assert(slot._progress == Progress::NotStarted && "a worker has had it in hand");
        slot._progress = Progress::Left;
        slot._leftFor = why;
    }

    /** Gives a thing left to the owner, and not taken on yet, to the workers again. */
    void giveBack(Slot &slot) {
        assert(slot._progress == Progress::Left && "it was not left to the owner");
        slot._progress = Progress::NotStarted;
    }

    /** Hands the thing over to the owner: what was made of it, or nothing when it is the owner's to make. */
    std::unique_ptr<Value> take(Slot &slot) {
        assert((slot._made || slot._progress == Progress::Left) && "there is nothing to take, or it was taken");
        slot._progress = Progress::Taken;
        return std::move(slot._made);
    }

    /** Waits while a worker is filling the slot. */
    void wait(Lock &lock, const Slot &slot) {
        _changed.wait(lock, [&slot]() { return slot._progress != Progress::Running; });
    }

    /**
     * Fills the slot, on a worker, unless someone has the thing in hand or
     * the table is closed. The lock is given back while work makes the thing.
     * However that ends, the slot is given its outcome and whoever waits for
     * it is told: one left running would be waited for, or come back to, for
     * ever.
     *
     * Nothing work throws goes further. What it had made by then, and what is
     * made for a table closed meanwhile, goes off the lock.
     *
     * @param budget what work holds what it makes against
     * @param work makes the thing; gives none when the owner holds it already
     * @param settled called with the slot and the lock held, as it is given its
     *                outcome and before whoever waits is told; it does not throw
     * @return whether the thing is made, and there to be taken
     */
    template <class Work, class Settled>
    bool fill(Lock lock, Slot &slot, const MemoryBudget &budget, Work work, Settled settled) {
        static_assert(std::is_nothrow_invocable_v<Settled &, const Slot &>, "settled may not throw: whoever waits is told after it");
        if (_closed || slot._progress != Progress::NotStarted) {
            return false;
        }
        slot._progress = Progress::Running;
        lock.unlock();

        std::unique_ptr<Value> made;
        auto leftFor = LeftFor::Failed;
        std::uint64_t needed = 0;
        try {
            made = work();
            if (!made) {
                leftFor = LeftFor::Held;
            }
        } catch (const MemoryBudgetExceededException &e) {
            // Too large for the budget ever to hold when what it needed by
            // then passes the limit; otherwise there was no room for it this
            // time.
            leftFor = e.needed() > budget.limit() ? LeftFor::Oversized : LeftFor::NoRoom;
            needed = e.needed();
        } catch (...) {
        }

        lock.lock();
        const bool kept = made && !_closed;
        if (kept) {
            slot._made = std::move(made);
        }
        slot._progress = kept ? Progress::Made : Progress::Left;
        slot._leftFor = leftFor;
        slot._needed = needed;
        settled(slot);
        lock.unlock();
        _changed.notify_all();
        return kept;
    }

    template <class Work>
    bool fill(Lock lock, Slot &slot, const MemoryBudget &budget, Work work) {
        return fill(std::move(lock), slot, budget, std::move(work), [](const Slot &) noexcept {});
    }

    /** How many things are made and not taken. */
    int untaken() const {
        return static_cast<int>(std::count_if(_slots.begin(), _slots.end(), [](const auto &slot) {
            return slot.second._progress == Progress::Made;
        }));
    }

    /**
     * Ends the table, and gives up everything made and not taken, to be let
     * go of: a job still running may keep the table, and is not to keep what
     * the others made with it. Closed again, it gives nothing.
     */
    std::vector<std::unique_ptr<Value>> close() {
        _closed = true;
        std::vector<std::unique_ptr<Value>> made;
        for (auto &slot : _slots) {
            if (slot.second._made) {
                made.push_back(std::move(slot.second._made));
            }
        }
        return made;
    }

    bool closed() const { return _closed; }

private:
    mutable std::mutex _mutex;
    std::condition_variable _changed;
    Slots _slots;
    bool _closed {false};
};

} // namespace resource

} // namespace reone
