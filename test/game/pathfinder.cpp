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

#include <array>
#include <limits>
#include <set>

#include <gtest/gtest.h>

#include "reone/game/pathfinder.h"

using namespace reone;
using namespace reone::game;

void checkAdjecent(const Uniface &face, std::array<uint32_t, 3> ref) {
    for (uint32_t i = 0; i < 3; ++i) {
        EXPECT_EQ(face.adjecent[i], ref[i]);
    }
}

TEST(Pathfinder, should_find_shortest_path) {
    // Build a square subdivided into 8 triangles.
    Pathfinder pf;

    pf.uni.vertices = {
        // Center.
        {1.0f, 1.0f, 0.0f}, // 0
        // Vertices in clockwise order starting from the bottom left.
        {0.0f, 0.0f, 0.0f}, // 1
        {0.0f, 1.0f, 0.0f}, // 2
        {0.0f, 2.0f, 0.0f}, // 3
        {1.0f, 2.0f, 0.0f}, // 4
        {2.0f, 2.0f, 0.0f}, // 5
        {2.0f, 1.0f, 0.0f}, // 6
        {2.0f, 0.0f, 0.0f}, // 7
        {1.0f, 0.0f, 0.0f}, // 8
    };

    // Faces in clockwise order starting from the bottom left.
    pf.uni.faces = {
        {{0, 1, 2}}, // 0
        {{0, 2, 3}}, // 1
        {{0, 3, 4}}, // 2
        {{0, 4, 5}}, // 3
        {{0, 5, 6}}, // 4
        {{0, 6, 7}}, // 5
        {{0, 7, 8}}, // 6
        {{0, 8, 1}}, // 7
    };

    // Single room for all faces.
    pf.uni.rooms = {{0, 8, {0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f}}};

    // Build adjecency lists.
    for (Uniface &face : pf.uni.faces) {
        for (uint32_t i = 0; i < 3; ++i) {
            face.adjecent[i] = UINT32_MAX;
        }
    }
    uniwalkFinalize(pf.uni);

    checkAdjecent(pf.uni.faces[0], {7, UINT32_MAX, 1});
    checkAdjecent(pf.uni.faces[1], {0, UINT32_MAX, 2});
    checkAdjecent(pf.uni.faces[2], {1, UINT32_MAX, 3});
    checkAdjecent(pf.uni.faces[3], {2, UINT32_MAX, 4});
    checkAdjecent(pf.uni.faces[4], {3, UINT32_MAX, 5});
    checkAdjecent(pf.uni.faces[5], {4, UINT32_MAX, 6});
    checkAdjecent(pf.uni.faces[6], {5, UINT32_MAX, 7});
    checkAdjecent(pf.uni.faces[7], {6, UINT32_MAX, 0});

    pf.paths.resize(1);

    // Find a path from face 0 to face 5.
    glm::vec3 current = {0.2f, 0.8f, 0.0f};
    glm::vec3 dest = {1.8f, 0.8f, 0.0f};
    std::optional<Path> path = createPath(pf, current, dest);
    EXPECT_TRUE(path);

    // The funnel algorithm should determine that there is a straight line from
    // current to dest.
    glm::vec3 v0 = getNextPathPoint(pf, *path);
    EXPECT_EQ(v0, dest);

    // The actual path is a sequence of faces.
    AStarPath &astarPath = pf.paths[path->index];
    std::vector<uint32_t> expectedPath = {
        0, 7, 6, 5};
    EXPECT_EQ(astarPath.faces, expectedPath);
}

// A flat room's box has no height. A position a few centimetres above or below
// its floor, within the lift of the downward cast, still lies on the floor and
// a path leaves from it; a position half a metre up does not.
TEST(Pathfinder, a_position_just_off_a_flat_floor_lies_on_it) {
    Pathfinder pf;
    pf.uni.vertices = {
        {0.0f, 0.0f, 0.0f},
        {0.0f, 2.0f, 0.0f},
        {10.0f, 2.0f, 0.0f},
        {10.0f, 0.0f, 0.0f},
    };
    pf.uni.faces = {
        {{0, 1, 2}},
        {{0, 2, 3}},
    };
    pf.uni.rooms = {{0, 2, {0.0f, 0.0f, 0.0f}, {10.0f, 2.0f, 0.0f}}};
    for (Uniface &face : pf.uni.faces) {
        for (uint32_t i = 0; i < 3; ++i) {
            face.adjecent[i] = UINT32_MAX;
        }
    }
    uniwalkFinalize(pf.uni);

    const glm::vec3 dest {9.0f, 1.0f, 0.0f};
    EXPECT_TRUE(pathExists(pf, glm::vec3(1.0f, 1.0f, 0.0f), dest));
    EXPECT_TRUE(pathExists(pf, glm::vec3(1.0f, 1.0f, 0.05f), dest));
    EXPECT_TRUE(pathExists(pf, glm::vec3(1.0f, 1.0f, -0.05f), dest));
    EXPECT_FALSE(pathExists(pf, glm::vec3(1.0f, 1.0f, 0.5f), dest));
}

// A walk toward a point past the edge of the ground ends just in from the
// edge: a step onto the very edge can be refused, and the walk would not end.
TEST(Pathfinder, the_nearest_reachable_point_lies_in_from_the_edge_of_the_ground) {
    Pathfinder pf;
    graphics::Walkmesh walkmesh;
    walkmesh.vertices = {
        {-5.0f, -5.0f, 0.0f},
        {-5.0f, 5.0f, 0.0f},
        {5.0f, 5.0f, 0.0f},
        {5.0f, -5.0f, 0.0f}};
    walkmesh.faces = {{{0, 1, 2}}, {{0, 2, 3}}};
    walkmesh.materials = {0, 0};
    std::set<uint32_t> walkable {0};
    uniwalkLoadRoom(pf.uni, walkmesh, walkable);
    uniwalkFinalize(pf.uni);

    const auto nearest = nearestReachablePoint(pf, glm::vec3(0.0f), glm::vec3(5.05f, 0.0f, 0.0f));
    ASSERT_TRUE(nearest);
    EXPECT_GT(nearest->x, 4.98f);
    EXPECT_LT(nearest->x, 4.995f);
    EXPECT_NEAR(0.0f, nearest->y, 0.02f);
}

// Each room has its own vertices, and those along a doorway need not match to
// the hair. The first two rooms here overlap at one end of the doorway and
// leave a gap at the other.
TEST(Pathfinder, rooms_whose_edges_lie_a_little_apart_are_joined) {
    Pathfinder pf;
    std::set<uint32_t> walkable {0};
    auto addRoom = [&pf, &walkable](std::vector<glm::vec3> vertices) {
        graphics::Walkmesh walkmesh;
        walkmesh.vertices = std::move(vertices);
        walkmesh.faces = {{{0, 1, 2}}, {{0, 2, 3}}};
        walkmesh.materials = {0, 0};
        uniwalkLoadRoom(pf.uni, walkmesh, walkable);
    };
    addRoom({{-5.0f, -5.02f, 0.0f}, {-5.0f, 5.0f, 0.0f}, {0.03f, 5.0f, 0.0f}, {-0.02f, -5.02f, 0.0f}});
    addRoom({{0.03f, -4.98f, 0.0f}, {-0.02f, 5.0f, 0.0f}, {5.0f, 5.0f, 0.0f}, {5.0f, -4.98f, 0.0f}});
    addRoom({{5.2f, -5.0f, 0.0f}, {5.2f, 5.0f, 0.0f}, {9.0f, 5.0f, 0.0f}, {9.0f, -5.0f, 0.0f}});
    uniwalkFinalize(pf.uni);

    const glm::vec3 from {-3.0f, 0.0f, 0.0f};
    EXPECT_TRUE(pathExists(pf, from, glm::vec3(3.0f, 0.0f, 0.0f)));
    EXPECT_FALSE(pathExists(pf, from, glm::vec3(7.0f, 0.0f, 0.0f))) << "the third room lies too far off";
}

// Floors that overlap can put three faces on one edge. Each of the two on the
// same side leads across it, and the one across leads to the last of them.
TEST(Pathfinder, an_edge_shared_by_three_faces_leads_to_the_last_of_them) {
    Pathfinder pf;
    pf.uni.vertices = {
        {0.0f, 0.0f, 0.0f},
        {0.0f, 2.0f, 0.0f},
        {-2.0f, 1.0f, 0.0f},
        {2.0f, 1.0f, 0.0f},
        {2.0f, 1.0f, 0.5f},
    };
    pf.uni.faces = {
        {{0, 1, 3}},
        {{1, 0, 2}},
        {{0, 1, 4}},
    };
    for (Uniface &face : pf.uni.faces) {
        std::fill(std::begin(face.adjecent), std::end(face.adjecent), UINT32_MAX);
    }
    uniwalkFinalize(pf.uni);

    checkAdjecent(pf.uni.faces[0], {1, UINT32_MAX, UINT32_MAX});
    checkAdjecent(pf.uni.faces[1], {2, UINT32_MAX, UINT32_MAX});
    checkAdjecent(pf.uni.faces[2], {1, UINT32_MAX, UINT32_MAX});
}

// A damaged walkmesh can hold a coordinate that is infinite or not a number.
// That vertex is joined to none, not even its like, and the others are joined
// as they are without it.
TEST(Pathfinder, vertex_without_finite_coordinates_leaves_the_others_joined) {
    constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    for (int axis = 0; axis < 3; ++axis) {
        for (float value : {kNaN, kInfinity, -kInfinity}) {
            SCOPED_TRACE("axis " + std::to_string(axis) + ", " + std::to_string(value));
            glm::vec3 malformed(11.0f, 0.0f, 0.0f);
            malformed[axis] = value;
            Pathfinder pf;
            for (float x : {11.0f, 0.0f, 17.0f, 10.0f, 19.0f, 2.0f, 5.0f, 8.0f, 11.0f}) {
                pf.uni.vertices.emplace_back(x, 0.0f, 0.0f);
            }
            pf.uni.vertices[1] = malformed;
            pf.uni.vertices.push_back(malformed);
            // The first two share an edge once 8 is joined to 0. The last two
            // would if 9 were joined to 1.
            pf.uni.faces = {
                {{0, 2, 5}},
                {{2, 8, 6}},
                {{1, 3, 4}},
                {{3, 9, 7}},
            };
            for (Uniface &face : pf.uni.faces) {
                std::fill(std::begin(face.adjecent), std::end(face.adjecent), UINT32_MAX);
            }
            uniwalkFinalize(pf.uni);

            EXPECT_EQ(0u, pf.uni.faces[1].vertices[1]);
            EXPECT_EQ(9u, pf.uni.faces[3].vertices[1]);
            checkAdjecent(pf.uni.faces[0], {1, UINT32_MAX, UINT32_MAX});
            checkAdjecent(pf.uni.faces[1], {0, UINT32_MAX, UINT32_MAX});
            checkAdjecent(pf.uni.faces[2], {UINT32_MAX, UINT32_MAX, UINT32_MAX});
            checkAdjecent(pf.uni.faces[3], {UINT32_MAX, UINT32_MAX, UINT32_MAX});
            EXPECT_EQ(pf.uni.regions[0], pf.uni.regions[1]);
            EXPECT_NE(pf.uni.regions[2], pf.uni.regions[3]);
        }
    }
}
