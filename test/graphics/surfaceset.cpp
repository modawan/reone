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

#include "reone/graphics/surfaceset.h"

using namespace reone::graphics;

TEST(SurfaceSet, holds_the_surfaces_it_is_made_of) {
    const SurfaceSet surfaces {0, 7, 31};

    EXPECT_TRUE(surfaces.contains(0));
    EXPECT_TRUE(surfaces.contains(7));
    EXPECT_TRUE(surfaces.contains(31));
    EXPECT_FALSE(surfaces.contains(1));
    EXPECT_FALSE(SurfaceSet().contains(0));
    EXPECT_EQ(surfaces, SurfaceSet(std::set<uint32_t> {0, 7, 31}));
}

TEST(SurfaceSet, counts_a_surface_past_the_last_from_the_first_again) {
    const SurfaceSet surfaces {7};

    EXPECT_TRUE(surfaces.contains(7 + SurfaceSet::kCount));
    EXPECT_FALSE(surfaces.contains(SurfaceSet::kCount));
    EXPECT_EQ(surfaces, SurfaceSet({7 + SurfaceSet::kCount}));
}

TEST(SurfaceSet, leaves_out_the_surfaces_of_another) {
    EXPECT_EQ(SurfaceSet({7}), SurfaceSet({1, 7}).without({1, 3}));

    const SurfaceSet allButOne {SurfaceSet::all().without({30})};
    for (uint32_t surface = 0; surface < SurfaceSet::kCount; ++surface) {
        EXPECT_EQ(surface != 30, allButOne.contains(surface)) << surface;
    }
}
