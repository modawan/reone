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

#include "reone/graphics/visualrandom.h"

using namespace reone;
using namespace reone::graphics;

TEST(VisualRandom, gives_the_same_numbers_from_the_same_seed) {
    VisualRandom random(1);

    // As the rand() of Microsoft's C library does.
    for (const uint32_t expected : {41u, 18467u, 6334u, 26500u, 19169u}) {
        EXPECT_EQ(expected, random.next());
    }
}
