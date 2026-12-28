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
#include "reone/graphics/particles.h"
#include "reone/graphics/statistic.h"
#include "reone/system/threadutil.h"

#include "../fixtures/gl.h"

using namespace reone;
using namespace reone::graphics;

namespace {

struct Input {
    GLint components;
    size_t offset;
    bool integer {false};
};

/** Whether a mesh of the registry gives each instance, of \p size bytes, the \p expected inputs by location. */
void expectInstanceInputs(size_t size, const std::map<GLuint, Input> &expected) {
    VertexSetupGL gl;
    markMainThread();
    Statistic statistic;
    MeshRegistry registry(statistic);

    registry.init();

    // A mesh is told by how many bytes of values each of its instances has.
    std::map<GLuint, VertexSetupGL::Attribute> inputs;
    for (const auto &attribute : gl.attributes) {
        if (attribute.divisor != 0 && attribute.stride == static_cast<GLsizei>(size)) {
            inputs.emplace(attribute.location, attribute);
        }
    }
    ASSERT_EQ(expected.size(), inputs.size());
    const auto buffer = inputs.begin()->second.buffer;
    for (const auto &[location, input] : inputs) {
        SCOPED_TRACE(location);
        const auto &[components, offset, integer] = expected.at(location);
        EXPECT_EQ(components, input.components);
        EXPECT_EQ(offset, input.offset);
        EXPECT_EQ(integer, input.integer);
        EXPECT_EQ(static_cast<GLenum>(integer ? GL_INT : GL_FLOAT), input.type);
        EXPECT_EQ(1u, input.divisor);
        EXPECT_EQ(buffer, input.buffer);
    }
    // The mesh's own vertices are in a buffer of theirs.
    for (const auto &attribute : gl.attributes) {
        if (attribute.divisor == 0) {
            EXPECT_NE(buffer, attribute.buffer);
        }
    }
}

} // namespace

TEST(MeshRegistry, gives_the_grass_shader_each_field_of_an_instance_of_grass) {
    // As v_grass declares them.
    expectInstanceInputs(sizeof(GrassInstance), {{10, {3, offsetof(GrassInstance, position)}},
                                                 {11, {1, offsetof(GrassInstance, variant), true}},
                                                 {12, {2, offsetof(GrassInstance, lightmapUV)}},
                                                 {13, {2, offsetof(GrassInstance, sway)}},
                                                 {14, {1, offsetof(GrassInstance, turn)}},
                                                 {15, {1, offsetof(GrassInstance, height)}}});
}

TEST(MeshRegistry, gives_the_particle_shader_each_field_of_a_particle) {
    // As v_particles declares them.
    expectInstanceInputs(sizeof(ParticleInstance), {{10, {3, offsetof(ParticleInstance, position)}},
                                                    {11, {1, offsetof(ParticleInstance, frame), true}},
                                                    {12, {3, offsetof(ParticleInstance, right)}},
                                                    {13, {3, offsetof(ParticleInstance, up)}},
                                                    {14, {2, offsetof(ParticleInstance, size)}},
                                                    {15, {4, offsetof(ParticleInstance, color)}}});
}
