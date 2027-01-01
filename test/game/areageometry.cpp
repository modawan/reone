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

#include "../fixtures/walkmesh.h"

#include "reone/game/areageometry.h"

using namespace reone;
using namespace reone::game;
using namespace reone::graphics;

using FloorProbe = AreaGeometry::FloorProbe;
using WalkEnd = AreaGeometry::WalkEnd;

namespace {

// Rows of surfacemat.2da: dirt is walked on, nobody walks on the second, and
// no walk checks the others.
constexpr uint32_t kDirt = 1;
constexpr uint32_t kNonWalk = 7;
constexpr uint32_t kObscuring = 2;
constexpr uint32_t kTrigger = 30;

// How far every floor of these tests goes along y, from 0.
constexpr float kDepth = 10.0f;

// A level floor over a stretch of x.
struct Strip {
    float from;
    float to;
    float z;
    uint32_t surface;
};

Strip strip(float from, float to, float z = 0.0f, uint32_t surface = kDirt) {
    return Strip {.from = from, .to = to, .z = z, .surface = surface};
}

RoomExit exitAt(float x, int room) {
    return RoomExit {.from = {x, 0.0f}, .to = {x, kDepth}, .room = room};
}

// A room of strips, those of dirt before all others.
std::shared_ptr<Walkmesh> makeRoom(const std::vector<Strip> &floors, const std::vector<RoomExit> &exits = {}) {
    Walkmesh room;
    uint32_t dirt = 0;
    for (const Strip &floor : floors) {
        addFloor(room, {floor.from, 0.0f}, {floor.to, kDepth}, floor.z, floor.surface);
        dirt += floor.surface == kDirt ? 2 : 0;
    }
    return asRoomWalkmesh(room, dirt, exits);
}

AreaGeometry makeGeometry(std::vector<std::shared_ptr<const Walkmesh>> rooms) {
    return AreaGeometry(std::move(rooms), {kDirt}, {kDirt, kNonWalk});
}

int roomAt(const AreaGeometry &geometry, const glm::vec3 &point) {
    const auto ground = geometry.groundAt(point);
    return ground ? ground->room : -1;
}

} // namespace

TEST(AreaGeometry, a_point_over_two_rooms_is_in_the_first_of_the_layout) {
    const auto geometry = makeGeometry({nullptr, makeRoom({strip(0.0f, 10.0f)}), makeRoom({strip(5.0f, 15.0f, 0.5f)})});

    EXPECT_FALSE(geometry.hasStackedFloors());
    EXPECT_EQ(1, roomAt(geometry, {7.0f, 5.0f, 0.5f}));
    EXPECT_EQ(2, roomAt(geometry, {12.0f, 5.0f, 0.0f}));
    EXPECT_EQ(-1, roomAt(geometry, {20.0f, 5.0f, 0.0f}));
    EXPECT_EQ(-1, roomAt(AreaGeometry(), {0.0f, 0.0f, 0.0f}));
}

TEST(AreaGeometry, where_rooms_lie_over_one_another_a_point_is_in_the_one_at_its_level) {
    const auto geometry = makeGeometry({makeRoom({strip(0.0f, 10.0f)}), makeRoom({strip(2.0f, 8.0f, 4.0f)})});

    EXPECT_TRUE(geometry.hasStackedFloors());
    EXPECT_EQ(0, roomAt(geometry, {5.0f, 4.5f, 0.5f}));
    EXPECT_EQ(1, roomAt(geometry, {5.0f, 4.5f, 3.5f}));
    EXPECT_EQ(0, roomAt(geometry, {5.0f, 4.5f, 2.0f})) << "at the level of neither";
}

TEST(AreaGeometry, a_point_in_a_crack_stands_on_the_floor_beside_it) {
    // Narrower than the point is moved to look again.
    constexpr float kCrack = 0.0003f;
    const auto geometry = makeGeometry({makeRoom({strip(0.0f, 1.0f), strip(1.0f + kCrack, 2.0f)})});

    EXPECT_EQ(0, roomAt(geometry, {1.0f + kCrack / 2.0f, 0.3f, 0.0f}));
    EXPECT_EQ(-1, roomAt(geometry, {2.0f + kCrack, 0.3f, 0.0f}));
}

TEST(AreaGeometry, a_probe_decides_which_faces_count_and_where_they_are_looked_for) {
    const auto geometry = makeGeometry({nullptr, makeRoom({strip(0.0f, 10.0f), strip(0.0f, 10.0f, 0.5f, kObscuring)})});
    const auto heightOf = [&geometry](int room, float z, FloorProbe probe) -> std::optional<float> {
        const auto floor = geometry.floorOf(room, {5.0f, 4.5f, z}, probe);
        return floor ? std::make_optional(floor->height) : std::nullopt;
    };

    EXPECT_EQ(0.0f, heightOf(1, 0.0f, FloorProbe::Locating));
    EXPECT_EQ(0.0f, heightOf(1, 0.0f, FloorProbe::WalkCheck));
    EXPECT_EQ(0.5f, heightOf(1, 0.0f, FloorProbe::Any));
    // Past a thousand units under the floors.
    EXPECT_EQ(-1, roomAt(geometry, {5.0f, 4.5f, -1500.0f}));
    EXPECT_EQ(std::nullopt, heightOf(1, -1500.0f, FloorProbe::Locating));
    EXPECT_EQ(0.0f, heightOf(1, -1500.0f, FloorProbe::WalkCheck));
    EXPECT_EQ(0.5f, heightOf(1, -1500.0f, FloorProbe::Any));

    for (int noRoom : {-1, 0, 2}) {
        EXPECT_EQ(std::nullopt, heightOf(noRoom, 0.0f, FloorProbe::Any)) << noRoom;
    }
}

TEST(AreaGeometry, the_highest_face_is_that_of_any_room_and_no_trigger) {
    const auto geometry = makeGeometry({makeRoom({strip(0.0f, 10.0f)}),
                                        makeRoom({strip(0.0f, 10.0f, 0.0f, kNonWalk), strip(0.0f, 10.0f, 6.0f, kTrigger), strip(0.0f, 5.0f, 3.0f, kObscuring)})});

    const auto roof = geometry.highestAt({2.0f, 4.5f});
    ASSERT_TRUE(roof);
    EXPECT_EQ(3.0f, roof->height);
    EXPECT_EQ(kObscuring, roof->material);

    const auto open = geometry.highestAt({7.0f, 4.5f});
    ASSERT_TRUE(open);
    EXPECT_EQ(0.0f, open->height);
    EXPECT_EQ(kDirt, open->material) << "of two as high, the first room's";

    EXPECT_FALSE(geometry.highestAt({20.0f, 4.5f}));
}

TEST(AreaGeometry, a_walk_ends_before_one_room_more_than_it_may_pass_over) {
    const auto geometry = makeGeometry({makeRoom({strip(0.0f, 4.0f)}, {exitAt(4.0f, 1)}),
                                        makeRoom({strip(4.0f, 8.0f)}, {exitAt(8.0f, 2)}),
                                        makeRoom({strip(8.0f, 12.0f)})});
    const glm::vec3 from {2.0f, 1.0f, 0.0f};
    const glm::vec3 to {10.0f, 1.0f, 0.0f};

    const auto limited = geometry.walk(from, to, /*maxRooms=*/2, /*withHeights=*/true);
    EXPECT_EQ(WalkEnd::RoomLimit, limited.end);
    EXPECT_EQ(glm::vec3(8.0f, 1.0f, 0.0f), limited.point);
    EXPECT_EQ(glm::vec3(-1.0f, 0.0f, 0.0f), limited.normal);

    const auto whole = geometry.walk(from, to, /*maxRooms=*/3, /*withHeights=*/false);
    EXPECT_EQ(WalkEnd::Dest, whole.end);
    ASSERT_EQ(3u, whole.stretches.size());
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(i, whole.stretches[i].room);
        EXPECT_FALSE(whole.stretches[i].heights) << "none were asked for";
    }
    EXPECT_FLOAT_EQ(0.25f, whole.stretches[1].from);
    EXPECT_FLOAT_EQ(0.75f, whole.stretches[2].from);
}

TEST(AreaGeometry, a_walk_ends_at_an_exit_into_a_place_without_a_walkmesh) {
    for (int noRoom : {1, 2}) {
        const auto geometry = makeGeometry({makeRoom({strip(0.0f, 4.0f)}, {exitAt(4.0f, noRoom)}), nullptr});

        const auto walk = geometry.walk({2.0f, 1.0f, 0.0f}, {10.0f, 1.0f, 0.0f}, std::nullopt, /*withHeights=*/false);

        EXPECT_EQ(WalkEnd::Edge, walk.end) << noRoom;
        EXPECT_EQ(glm::vec3(4.0f, 1.0f, 0.0f), walk.point) << noRoom;
    }
}

TEST(AreaGeometry, a_walk_from_no_room_ends_where_it_starts) {
    const auto geometry = makeGeometry({makeRoom({strip(0.0f, 4.0f)})});
    const glm::vec3 from {6.0f, 1.0f, 0.0f};

    const auto walk = geometry.walk(from, {2.0f, 1.0f, 0.0f}, std::nullopt, /*withHeights=*/true);

    EXPECT_EQ(WalkEnd::OffRooms, walk.end);
    EXPECT_EQ(from, walk.point);
    EXPECT_EQ(glm::vec3(1.0f, 0.0f, 0.0f), walk.normal);
    EXPECT_TRUE(walk.stretches.empty());
}

TEST(AreaGeometry, where_a_room_lays_a_floor_over_its_own_a_walk_follows_the_faces) {
    // A ramp goes up to a loft, with ground under the loft that goes on past it.
    Walkmesh made;
    addRamp(made, {0.0f, 0.0f}, {4.0f, 4.0f}, 0.0f, 4.0f, kDirt);
    addFloor(made, {4.0f, 0.0f}, {8.0f, 4.0f}, 4.0f, kDirt);
    addFloor(made, {4.0f, 0.0f}, {12.0f, 4.0f}, 0.0f, kDirt);
    const auto geometry = makeGeometry({asRoomWalkmesh(made, static_cast<uint32_t>(made.faces.size()))});
    ASSERT_TRUE(geometry.hasStackedFloors());

    for (bool withHeights : {false, true}) {
        const auto walk = geometry.walk({1.0f, 1.0f, 1.0f}, {11.0f, 1.0f, 1.0f}, std::nullopt, withHeights);

        EXPECT_EQ(WalkEnd::Edge, walk.end);
        EXPECT_LT(glm::distance(glm::vec3(8.0f, 1.0f, 4.0f), walk.point), 1e-4f) << "the end of the loft";
        ASSERT_EQ(1u, walk.stretches.size());
        ASSERT_EQ(withHeights, walk.stretches[0].heights.has_value());
        if (withHeights) {
            EXPECT_FLOAT_EQ(1.0f, walk.stretches[0].heights->low);
            EXPECT_FLOAT_EQ(4.0f, walk.stretches[0].heights->high);
        }
    }
}

TEST(AreaGeometry, a_wall_is_a_face_a_walk_checks_and_nobody_walks_on) {
    Walkmesh made;
    addFloor(made, {0.0f, 0.0f}, {10.0f, 10.0f}, 0.0f, kDirt);
    addWall(made, {4.0f, 10.0f}, {4.0f, 0.0f}, 0.0f, 3.0f, kObscuring);
    addWall(made, {8.0f, 10.0f}, {8.0f, 0.0f}, 0.0f, 3.0f, kNonWalk);
    const auto geometry = makeGeometry({asRoomWalkmesh(made, /*floors=*/2)});
    const auto isWallNear = [&geometry](const glm::vec3 &point) { return geometry.hasWallWithin(0, point, 0.5f, -1.0f, 1.0f); };

    EXPECT_FALSE(isWallNear({2.0f, 5.0f, 0.0f}));
    EXPECT_FALSE(isWallNear({4.2f, 5.0f, 0.0f}));
    EXPECT_TRUE(isWallNear({7.8f, 5.0f, 0.0f}));

    const auto wall = geometry.findWall(0, {2.0f, 5.0f, 0.0f}, {9.0f, 5.0f, 0.0f}, 0.5f, -1.0f, 1.0f);
    ASSERT_TRUE(wall);
    EXPECT_NEAR(5.5f, wall->distance, 0.05f) << "half a metre short of the second";
    EXPECT_FALSE(geometry.findWall(0, {2.0f, 5.0f, 0.0f}, {7.0f, 5.0f, 0.0f}, 0.5f, -1.0f, 1.0f));
}
