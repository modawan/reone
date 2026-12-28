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

#include "reone/system/checkutil.h"

namespace reone {

/** No more could be held against a budget: the work that asked gives up. */
class MemoryBudgetExceededException : public std::runtime_error {
public:
    /** @param needed what the work would have held, had the budget had room */
    explicit MemoryBudgetExceededException(std::uint64_t needed) :
        std::runtime_error("Memory budget exceeded"),
        _needed(needed) {
    }

    /** What the work would have held: the least it needs to go on. */
    std::uint64_t needed() const { return _needed; }

private:
    std::uint64_t _needed;
};

/**
 * What the heap takes for one allocation of the given size: the bytes, what
 * the allocator keeps with the block, and, for a block large enough to be
 * mapped on its own, the rest of its last page. An allowance sized from the
 * system allocator's behaviour, not a bound it guarantees.
 */
constexpr std::uint64_t heapBytes(std::uint64_t bytes) {
    constexpr std::uint64_t kBlockBytes = 32;
    constexpr std::uint64_t kMappedBytes = 128 * 1024;
    constexpr std::uint64_t kPageBytes = 4096;
    return bytes + kBlockBytes + (bytes >= kMappedBytes ? kPageBytes : 0);
}

/**
 * A limit on the bytes held at one time by work that many threads do.
 *
 * Bytes are reserved before the memory they stand for is allocated, and given
 * back when it has been freed. A reservation that would pass the limit is
 * refused, and nothing waits for room: whoever was refused decides what to do
 * without it. What is counted is what the work says it is about to take: it
 * is an estimate, and nothing here measures the heap.
 */
class MemoryBudget : boost::noncopyable {
public:
    explicit MemoryBudget(std::uint64_t limit) :
        _limit(limit) {
    }

    /** Reserves the bytes, or reserves nothing when that would pass the limit. */
    bool tryReserve(std::uint64_t bytes) {
        auto reserved = _reserved.load(std::memory_order_relaxed);
        do {
            if (bytes > _limit || reserved > _limit - bytes) {
                return false;
            }
        } while (!_reserved.compare_exchange_weak(reserved, reserved + bytes, std::memory_order_relaxed));
        auto peak = _peak.load(std::memory_order_relaxed);
        while (reserved + bytes > peak &&
               !_peak.compare_exchange_weak(peak, reserved + bytes, std::memory_order_relaxed)) {
        }
        return true;
    }

    void release(std::uint64_t bytes) {
        _reserved.fetch_sub(bytes, std::memory_order_relaxed);
    }

    std::uint64_t limit() const { return _limit; }
    std::uint64_t reserved() const { return _reserved.load(std::memory_order_relaxed); }

    /** The most that was ever reserved at once since the last call, which starts the count again from what is reserved now. */
    std::uint64_t takePeak() {
        return _peak.exchange(reserved(), std::memory_order_relaxed);
    }

private:
    const std::uint64_t _limit;
    std::atomic<std::uint64_t> _reserved {0};
    std::atomic<std::uint64_t> _peak {0};
};

/**
 * Bytes one piece of work holds against a budget.
 *
 * It grows before the work allocates and shrinks after it frees. Whatever it
 * still holds goes back to the budget when it is destroyed, so it is kept
 * with the memory it stands for and declared before it. It keeps its budget
 * alive, and belongs to one thread at a time.
 */
class MemoryReservation : boost::noncopyable {
public:
    MemoryReservation() = default;

    explicit MemoryReservation(std::shared_ptr<MemoryBudget> budget) :
        _budget(std::move(budget)) {
    }

    MemoryReservation(MemoryReservation &&other) noexcept :
        _budget(std::move(other._budget)),
        _bytes(std::exchange(other._bytes, 0)) {
    }

    MemoryReservation &operator=(MemoryReservation &&other) noexcept {
        if (this != &other) {
            shrink(_bytes);
            _budget = std::move(other._budget);
            _bytes = std::exchange(other._bytes, 0);
        }
        return *this;
    }

    ~MemoryReservation() {
        shrink(_bytes);
    }

    /**
     * Holds that many bytes more, or no more when the budget has no room for
     * them. One with no budget, made empty or moved from, holds nothing more.
     */
    bool tryGrow(std::uint64_t bytes) {
        if (!_budget || !_budget->tryReserve(bytes)) {
            return false;
        }
        _bytes += bytes;
        return true;
    }

    /** @throws MemoryBudgetExceededException when the budget has no room for them */
    void grow(std::uint64_t bytes) {
        if (!tryGrow(bytes)) {
            throw MemoryBudgetExceededException(_bytes + bytes);
        }
    }

    /** @throws ValidationException when it holds fewer bytes, leaving it and its budget as they were */
    void shrink(std::uint64_t bytes) {
        checkLessOrEqual("bytes", bytes, _bytes);
        if (bytes > 0) {
            _budget->release(bytes);
            _bytes -= bytes;
        }
    }

    /**
     * Grows or shrinks to that many bytes in all.
     *
     * @throws MemoryBudgetExceededException when the budget has no room for them
     */
    void resize(std::uint64_t bytes) {
        if (bytes > _bytes) {
            grow(bytes - _bytes);
        } else {
            shrink(_bytes - bytes);
        }
    }

    std::uint64_t bytes() const { return _bytes; }

private:
    std::shared_ptr<MemoryBudget> _budget;
    std::uint64_t _bytes {0};
};

} // namespace reone
