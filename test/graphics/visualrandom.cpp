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

TEST(VisualRandom, spreads_evenly_over_the_bounds_it_is_given) {
    // Enough numbers that chance alone moves neither result by its tolerance.
    constexpr int kCount = 20000;
    VisualRandom random(1);
    float sum = 0.0f;
    std::map<int, int> rolls;
    for (int i = 0; i < kCount; ++i) {
        const float number = random.nextFloat(-2.0f, 3.0f);
        EXPECT_GE(number, -2.0f);
        EXPECT_LT(number, 3.0f);
        sum += number;
        ++rolls[random.nextInt(-1, 2)];
    }

    EXPECT_NEAR(0.5f, sum / kCount, 0.05f);
    ASSERT_EQ(4u, rolls.size());
    EXPECT_EQ(-1, rolls.begin()->first);
    for (const auto &[roll, count] : rolls) {
        EXPECT_NEAR(kCount / 4, count, 300) << roll;
    }
}

TEST(VisualRandom, splits_into_sequences_that_differ_from_it_and_each_other) {
    VisualRandom random(1);
    auto first = random.split();
    auto second = random.split();
    const auto take = [](VisualRandom &from) {
        return std::array {from.next(), from.next(), from.next()};
    };

    const auto numbers = take(random);
    const auto numbersOfFirst = take(first);
    const auto numbersOfSecond = take(second);

    // By a seed of 41 * 32768 + 18467, the first two numbers of its parent.
    EXPECT_EQ(23930u, numbersOfFirst[0]);
    EXPECT_NE(numbers, numbersOfFirst);
    EXPECT_NE(numbers, numbersOfSecond);
    EXPECT_NE(numbersOfFirst, numbersOfSecond);
}
