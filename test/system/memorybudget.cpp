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

#include "reone/system/memorybudget.h"

using namespace reone;

TEST(MemoryBudget, reserves_nothing_when_a_reservation_would_pass_the_limit) {
    MemoryBudget budget(100);

    EXPECT_TRUE(budget.tryReserve(60));
    EXPECT_FALSE(budget.tryReserve(41));
    EXPECT_FALSE(budget.tryReserve(std::numeric_limits<std::uint64_t>::max()));
    EXPECT_EQ(60, budget.reserved());
    EXPECT_TRUE(budget.tryReserve(40));

    budget.release(100);
    EXPECT_EQ(0, budget.reserved());
    EXPECT_EQ(100, budget.takePeak());
    EXPECT_EQ(0, budget.takePeak());
}

TEST(MemoryReservation, gives_back_what_it_holds_once_whoever_it_was_moved_to_is_done) {
    auto budget = std::make_shared<MemoryBudget>(100);
    {
        MemoryReservation kept(budget);
        kept.grow(10);
        {
            MemoryReservation made(budget);
            made.grow(60);
            EXPECT_THROW(made.grow(31), MemoryBudgetExceededException);
            EXPECT_EQ(60, made.bytes());
            // What the one assigned to held before goes back.
            kept = std::move(made);
        }
        EXPECT_EQ(60, kept.bytes());
        EXPECT_EQ(60, budget->reserved());
        kept.shrink(20);
        EXPECT_EQ(40, budget->reserved());
    }
    EXPECT_EQ(0, budget->reserved());
}

TEST(MemoryReservation, holds_nothing_more_once_it_has_no_budget) {
    auto budget = std::make_shared<MemoryBudget>(100);

    MemoryReservation empty;
    EXPECT_FALSE(empty.tryGrow(1));
    EXPECT_THROW(empty.grow(1), MemoryBudgetExceededException);
    empty.shrink(0);
    EXPECT_EQ(0, empty.bytes());

    MemoryReservation constructedFrom(budget);
    constructedFrom.grow(30);
    MemoryReservation constructed(std::move(constructedFrom));
    EXPECT_EQ(0, constructedFrom.bytes());
    EXPECT_EQ(30, constructed.bytes());

    MemoryReservation assignedFrom(budget);
    assignedFrom.grow(20);
    MemoryReservation assigned;
    assigned = std::move(assignedFrom);
    EXPECT_EQ(0, assignedFrom.bytes());
    EXPECT_EQ(20, assigned.bytes());

    // What was moved stays counted once, and those moved from take no more.
    EXPECT_FALSE(constructedFrom.tryGrow(1));
    EXPECT_FALSE(assignedFrom.tryGrow(1));
    EXPECT_EQ(50, budget->reserved());

    constructed.shrink(30);
    assigned.grow(10);
    EXPECT_EQ(30, assigned.bytes());
    EXPECT_EQ(30, budget->reserved());
}

TEST(MemoryReservation, refuses_to_give_back_more_than_it_holds) {
    auto budget = std::make_shared<MemoryBudget>(100);
    MemoryReservation reservation(budget);
    reservation.grow(30);

    EXPECT_THROW(reservation.shrink(31), ValidationException);
    EXPECT_EQ(30, reservation.bytes());
    EXPECT_EQ(30, budget->reserved());

    MemoryReservation empty;
    EXPECT_THROW(empty.shrink(1), ValidationException);
}

TEST(MemoryReservation, resizes_to_what_it_is_asked_to_hold) {
    auto budget = std::make_shared<MemoryBudget>(100);
    MemoryReservation held(budget);

    held.resize(60);
    EXPECT_EQ(60u, budget->reserved());
    held.resize(20);
    EXPECT_EQ(20u, budget->reserved());

    EXPECT_THROW(held.resize(101), MemoryBudgetExceededException);
    EXPECT_EQ(20u, held.bytes());
}
