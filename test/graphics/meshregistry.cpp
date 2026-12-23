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

#include "reone/graphics/grass.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/statistic.h"
#include "reone/system/threadutil.h"

#include "../fixtures/gl.h"

using namespace reone;
using namespace reone::graphics;

TEST(MeshRegistry, gives_the_grass_shader_each_field_of_an_instance_of_grass) {
    VertexSetupGL gl;
    markMainThread();
    Statistic statistic;
    MeshRegistry registry(statistic);

    registry.init();

    // Only grass has values that each instance has its own of.
    std::map<GLuint, VertexSetupGL::Attribute> inputs;
    for (const auto &attribute : gl.attributes) {
        if (attribute.divisor != 0) {
            inputs.emplace(attribute.location, attribute);
        }
    }
    // As v_grass declares them.
    ASSERT_EQ(6u, inputs.size());
    const std::map<GLuint, std::pair<GLint, size_t>> expected {
        {10, {3, offsetof(GrassInstance, position)}},
        {11, {1, offsetof(GrassInstance, variant)}},
        {12, {2, offsetof(GrassInstance, lightmapUV)}},
        {13, {2, offsetof(GrassInstance, sway)}},
        {14, {1, offsetof(GrassInstance, turn)}},
        {15, {1, offsetof(GrassInstance, height)}}};
    for (const auto &[location, input] : inputs) {
        const auto [components, offset] = expected.at(location);
        EXPECT_EQ(components, input.components) << "location " << location;
        EXPECT_EQ(offset, input.offset) << "location " << location;
        EXPECT_EQ(location == 11, input.integer) << "location " << location;
        EXPECT_EQ(static_cast<GLenum>(location == 11 ? GL_INT : GL_FLOAT), input.type) << "location " << location;
        EXPECT_EQ(static_cast<GLsizei>(sizeof(GrassInstance)), input.stride) << "location " << location;
        EXPECT_EQ(1u, input.divisor) << "location " << location;
        EXPECT_EQ(inputs.at(10).buffer, input.buffer) << "location " << location;
    }
    // The mesh's own vertices are in a buffer of theirs.
    for (const auto &attribute : gl.attributes) {
        if (attribute.divisor == 0) {
            EXPECT_NE(inputs.at(10).buffer, attribute.buffer);
        }
    }
}
