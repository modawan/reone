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

#include <array>

#include <gtest/gtest.h>

#include "reone/graphics/imagequad.h"

using namespace reone;
using namespace reone::graphics;

namespace {

// One corner of a quad as the quads mesh takes it.
struct Corner {
    glm::vec2 position;
    glm::vec2 uv;
};

Corner cornerAt(const std::vector<float> &vertices, size_t index) {
    const size_t offset = 5 * index;
    return {{vertices[offset], vertices[offset + 1]}, {vertices[offset + 3], vertices[offset + 4]}};
}

} // namespace

TEST(ImageQuadVertices, a_quarter_turned_piece_takes_the_uvs_the_shader_gives_the_unit_quad) {
    // A quarter turn, as a border's left edge is turned: the shader maps the
    // unit quad's (u, v) to (v, 1 - u).
    const glm::mat3x4 quarterTurn(
        glm::vec4(0.0f, -1.0f, 0.0f, 0.0f),
        glm::vec4(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
    const std::vector<ImageQuad> quads {ImageQuad {{10, 20}, {30, 40}, quarterTurn}};

    const auto vertices = imageQuadVertices(quads, 0, 1);

    ASSERT_EQ(20u, vertices.size());
    // The unit quad's corners lie at (0, 0), (1, 0), (1, 1) and (0, 1), with
    // UVs (0, 1), (1, 1), (1, 0) and (0, 0).
    const std::array<Corner, 4> expected {{
        {{10.0f, 20.0f}, {1.0f, 1.0f}},
        {{40.0f, 20.0f}, {1.0f, 0.0f}},
        {{40.0f, 60.0f}, {0.0f, 0.0f}},
        {{10.0f, 60.0f}, {0.0f, 1.0f}},
    }};
    for (size_t i = 0; i < expected.size(); ++i) {
        const Corner corner = cornerAt(vertices, i);
        EXPECT_EQ(expected[i].position, corner.position) << "corner " << i;
        EXPECT_EQ(expected[i].uv, corner.uv) << "corner " << i;
        EXPECT_EQ(0.0f, vertices[5 * i + 2]) << "corner " << i;
    }
}

TEST(ImageQuadVertices, takes_only_the_quads_asked_for) {
    const std::vector<ImageQuad> quads {
        ImageQuad {{0, 0}, {1, 1}},
        ImageQuad {{5, 6}, {2, 3}},
        ImageQuad {{9, 9}, {1, 1}}};

    const auto vertices = imageQuadVertices(quads, 1, 1);

    ASSERT_EQ(20u, vertices.size());
    EXPECT_EQ(glm::vec2(5.0f, 6.0f), cornerAt(vertices, 0).position);
    EXPECT_EQ(glm::vec2(7.0f, 9.0f), cornerAt(vertices, 2).position);
    // An unturned quad keeps the unit quad's UVs.
    EXPECT_EQ(glm::vec2(0.0f, 1.0f), cornerAt(vertices, 0).uv);
    EXPECT_EQ(glm::vec2(1.0f, 0.0f), cornerAt(vertices, 2).uv);
}
