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

#include <vector>

#include <gtest/gtest.h>

#include "reone/game/floatingtext.h"

using namespace reone::game;

namespace {

struct Draw {
    glm::vec3 position;
    glm::vec4 color;
};

std::vector<Draw> capture(const glm::vec2 &position, const glm::vec3 &color, float alpha) {
    std::vector<Draw> draws;
    FloatingText::drawWithEdge(
        [&draws](const glm::vec3 &p, const glm::vec4 &c) { draws.push_back({p, c}); },
        position,
        color,
        alpha);
    return draws;
}

} // namespace

TEST(FloatingText, should_draw_four_black_copies_before_the_coloured_text) {
    // given
    glm::vec3 color(0.74f, 0.11f, 0.0f);

    // when
    auto draws = capture(glm::vec2(400.0f, 300.0f), color, 1.0f);

    // then
    ASSERT_EQ(5u, draws.size());
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), draws[i].color);
    }
    EXPECT_EQ(glm::vec4(color, 1.0f), draws[4].color);
    EXPECT_EQ(glm::vec3(400.0f, 300.0f, 0.0f), draws[4].position);
}

TEST(FloatingText, should_offset_black_copies_by_one_unit_towards_each_diagonal) {
    // when
    auto draws = capture(glm::vec2(400.0f, 300.0f), glm::vec3(1.0f), 1.0f);

    // then
    ASSERT_EQ(5u, draws.size());
    EXPECT_EQ(glm::vec3(399.0f, 301.0f, 0.0f), draws[0].position);
    EXPECT_EQ(glm::vec3(401.0f, 301.0f, 0.0f), draws[1].position);
    EXPECT_EQ(glm::vec3(401.0f, 299.0f, 0.0f), draws[2].position);
    EXPECT_EQ(glm::vec3(399.0f, 299.0f, 0.0f), draws[3].position);
}

TEST(FloatingText, should_use_the_same_offsets_at_every_resolution) {
    // when
    auto small = capture(glm::vec2(0.0f), glm::vec3(1.0f), 1.0f);
    auto large = capture(glm::vec2(1920.0f, 1080.0f), glm::vec3(1.0f), 1.0f);

    // then
    ASSERT_EQ(5u, small.size());
    ASSERT_EQ(5u, large.size());
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(small[i].position - small[4].position, large[i].position - large[4].position);
    }
}

TEST(FloatingText, should_give_black_copies_the_alpha_of_the_text) {
    // when
    auto draws = capture(glm::vec2(0.0f), glm::vec3(0.95f, 0.0f, 0.85f), 0.5f);

    // then
    ASSERT_EQ(5u, draws.size());
    for (const Draw &draw : draws) {
        EXPECT_FLOAT_EQ(0.5f, draw.color.a);
    }
}
