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

#include "reone/graphics/lipanimation.h"

using namespace reone;
using namespace reone::graphics;

namespace {

// Arbitrary shapes and times, distinct so that a wrong key shows.
LipAnimation threeKeys() {
    return LipAnimation("lip", 2.0f, {{0.0f, 3}, {1.0f, 7}, {1.5f, 11}});
}

} // namespace

TEST(LipAnimation, should_hold_first_shape_at_first_key) {
    // given
    auto lip = threeKeys();
    uint8_t left = 0;
    uint8_t right = 0;
    float factor = -1.0f;

    // when
    bool found = lip.getKeyframes(0.0f, left, right, factor);

    // then
    ASSERT_TRUE(found);
    EXPECT_EQ(3, left);
    EXPECT_EQ(3, right);
    EXPECT_EQ(0.0f, factor);
}

TEST(LipAnimation, should_blend_between_neighbouring_keys) {
    // given
    auto lip = threeKeys();
    uint8_t left = 0;
    uint8_t right = 0;
    float factor = -1.0f;

    // when
    bool found = lip.getKeyframes(1.25f, left, right, factor);

    // then
    ASSERT_TRUE(found);
    EXPECT_EQ(7, left);
    EXPECT_EQ(11, right);
    EXPECT_FLOAT_EQ(0.5f, factor);
}

TEST(LipAnimation, should_hold_last_shape_past_last_key) {
    // given
    auto lip = threeKeys();
    uint8_t left = 0;
    uint8_t right = 0;
    float factor = -1.0f;

    // when
    bool found = lip.getKeyframes(1.75f, left, right, factor);

    // then
    ASSERT_TRUE(found);
    EXPECT_EQ(11, left);
    EXPECT_EQ(11, right);
    EXPECT_EQ(0.0f, factor);
}
