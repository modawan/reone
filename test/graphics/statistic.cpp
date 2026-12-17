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

#include "reone/graphics/statistic.h"

using namespace reone::graphics;

TEST(Statistic, should_count_every_particle_drawn_until_reset) {
    Statistic statistic;

    statistic.addParticles(3);
    statistic.addParticles(4);

    EXPECT_EQ(7, statistic.numParticles());
    statistic.reset();
    EXPECT_EQ(0, statistic.numParticles());
}

TEST(Statistic, should_start_the_draw_calls_over_when_reset) {
    Statistic statistic;
    statistic.incrementDrawCalls();

    EXPECT_EQ(1, statistic.numDrawCalls());
    statistic.reset();
    EXPECT_EQ(0, statistic.numDrawCalls());
}
