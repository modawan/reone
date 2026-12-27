/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/graphics/aabb.h"

using namespace reone;
using namespace reone::graphics;

TEST(AABB, should_find_ray_aabb_intersection__intersection_from_within) {
    // given
    auto aabb = AABB(glm::vec3(-1.0f, -2.0f, -3.0f), glm::vec3(3.0f, 2.0f, 1.0f));

    // when
    float distance = -1.0f;
    bool intersected = aabb.raycast(glm::vec3(0.0f), 1.0f / glm::vec3(1.0f, 0.0f, 0.0f), std::numeric_limits<float>::max(), distance);

    // then
    EXPECT_TRUE(intersected);
    EXPECT_NEAR(0.0f, distance, 1e-5);
}

TEST(AABB, should_find_ray_aabb_intersection__intersection_from_up_close) {
    // given
    auto aabb = AABB(glm::vec3(-1.0f, -2.0f, -3.0f), glm::vec3(3.0f, 2.0f, 1.0f));

    // when
    float distance = -1.0f;
    bool intersected = aabb.raycast(glm::vec3(-2.0f, 0.0f, 0.0f), 1.0f / glm::vec3(1.0f, 0.0f, 0.0f), 10.0f, distance);

    // then
    EXPECT_TRUE(intersected);
    EXPECT_NEAR(1.0f, distance, 1e-5);
}

TEST(AABB, should_find_ray_aabb_intersection__intersection_from_too_far) {
    // given
    auto aabb = AABB(glm::vec3(-1.0f, -2.0f, -3.0f), glm::vec3(3.0f, 2.0f, 1.0f));

    // when
    float distance = -1.0f;
    bool intersected = aabb.raycast(glm::vec3(-20.0f, 0.0f, 0.0f), 1.0f / glm::vec3(1.0f, 0.0f, 0.0f), 10.0f, distance);

    // then
    EXPECT_TRUE(!intersected);
}

TEST(AABB, should_find_ray_aabb_intersection__no_intersection) {
    // given
    auto aabb = AABB(glm::vec3(-1.0f, -2.0f, -3.0f), glm::vec3(3.0f, 2.0f, 1.0f));

    // when
    float distance = -1.0f;
    bool intersected = aabb.raycast(glm::vec3(-2.0f, 0.0f, 0.0f), 1.0f / glm::vec3(0.0f, 0.0f, 1.0f), 10.0f, distance);

    // then
    EXPECT_TRUE(!intersected);
}

// The faces of the box that is drawn name its corners by their place.
TEST(AABB, gives_its_corners_in_the_order_they_are_drawn_by) {
    EXPECT_THAT(AABB(glm::vec3(1.0f, 2.0f, 3.0f), glm::vec3(4.0f, 5.0f, 6.0f)).corners(),
                testing::ElementsAre(glm::vec3(1.0f, 2.0f, 3.0f), glm::vec3(1.0f, 2.0f, 6.0f),
                                     glm::vec3(1.0f, 5.0f, 3.0f), glm::vec3(1.0f, 5.0f, 6.0f),
                                     glm::vec3(4.0f, 2.0f, 3.0f), glm::vec3(4.0f, 2.0f, 6.0f),
                                     glm::vec3(4.0f, 5.0f, 3.0f), glm::vec3(4.0f, 5.0f, 6.0f)));
}

// After an eighth of a turn each side is reached by corners that are neither
// the minimum nor the maximum.
TEST(AABB, holds_a_turned_box_in_one_along_the_axes) {
    const AABB box(glm::vec3(-1.0f), glm::vec3(1.0f));

    const AABB turned = box * glm::rotate(glm::quarter_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));

    const float reach = glm::root_two<float>();
    EXPECT_LT(glm::distance(glm::vec3(-reach, -reach, -1.0f), turned.min()), 1e-5f);
    EXPECT_LT(glm::distance(glm::vec3(reach, reach, 1.0f), turned.max()), 1e-5f);
}

TEST(AABB, stays_empty_when_moved) {
    EXPECT_TRUE((AABB() * glm::translate(glm::vec3(1.0f))).isDegenerate());
}

TEST(AABB, moves_as_large_as_it_has_grown) {
    AABB box;
    box.expand(glm::vec3(1.0f));
    box.expand(glm::vec3(2.0f, 3.0f, -4.0f));

    const AABB moved = box * glm::translate(glm::vec3(1.0f, 0.0f, 0.0f));

    EXPECT_EQ(glm::vec3(2.0f, 1.0f, -4.0f), moved.min());
    EXPECT_EQ(glm::vec3(3.0f, 3.0f, 1.0f), moved.max());
}

TEST(AABB, grows_to_hold_another) {
    AABB box(glm::vec3(0.0f), glm::vec3(1.0f));

    box.expand(AABB(glm::vec3(-1.0f, 0.5f, 0.5f), glm::vec3(0.5f, 0.5f, 2.0f)));

    EXPECT_EQ(glm::vec3(-1.0f, 0.0f, 0.0f), box.min());
    EXPECT_EQ(glm::vec3(1.0f, 1.0f, 2.0f), box.max());
}

// A mesh without vertices has an empty box. Its zeroes are no place.
TEST(AABB, takes_nothing_from_an_empty_one) {
    AABB box(glm::vec3(5.0f), glm::vec3(6.0f));
    box.expand(AABB());
    EXPECT_EQ(glm::vec3(5.0f), box.min());
    EXPECT_EQ(glm::vec3(6.0f), box.max());

    AABB empty;
    empty.expand(AABB());
    EXPECT_TRUE(empty.isDegenerate());
}

TEST(AABB, is_empty_once_reset) {
    AABB box(glm::vec3(1.0f), glm::vec3(2.0f));

    box.reset();

    EXPECT_TRUE(box.isDegenerate());
    box.expand(glm::vec3(3.0f));
    EXPECT_EQ(glm::vec3(3.0f), box.min());
}

TEST(AABB, has_its_centre_halfway_between_its_corners) {
    const AABB box(glm::vec3(-1.0f, -2.0f, -3.0f), glm::vec3(3.0f, 2.0f, 1.0f));

    EXPECT_EQ(glm::vec3(1.0f, 0.0f, -1.0f), box.centre());
}
