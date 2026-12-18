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
