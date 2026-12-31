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

#include "reone/graphics/mesh.h"
#include "reone/graphics/statistic.h"
#include "reone/system/threadutil.h"

#include "../fixtures/gl.h"

using namespace reone;
using namespace reone::graphics;

TEST(Mesh, should_draw_deformed_from_a_position_for_each_vertex_and_then_from_its_own_again) {
    // given
    VertexSetupGL gl;
    markMainThread();
    Statistic statistic;
    // One more position than the 16 KB every driver takes in a uniform block hold.
    const std::vector<Mesh::Vertex> vertices(1025);
    Mesh::VertexLayout layout;
    layout.stride = 5 * sizeof(float); // not the size of a position
    layout.offPosition = 0;
    Mesh mesh {vertices, layout, {Mesh::Face({0, 1, 2})}};
    mesh.init();

    // when
    mesh.draw(statistic);
    mesh.drawDeformed(std::vector<glm::vec3>(vertices.size()), statistic);
    const auto streamed = gl.lastBufferSize;
    mesh.draw(statistic);

    // then
    ASSERT_EQ(3, gl.positionsDrawn.size());
    const auto &own = gl.positionsDrawn[0];
    const auto &deformed = gl.positionsDrawn[1];
    const auto &after = gl.positionsDrawn[2];
    EXPECT_EQ(vertices.size() * sizeof(glm::vec3), streamed);
    EXPECT_NE(own.buffer, deformed.buffer);
    EXPECT_EQ(sizeof(glm::vec3), deformed.stride);
    EXPECT_EQ(own.buffer, after.buffer);
    EXPECT_EQ(own.stride, after.stride);
}
