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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/graphics/particles.h"
#include "reone/graphics/texture.h"

#include "../fixtures/instanceddraw.h"

using namespace reone;
using namespace reone::graphics;
using namespace testing;

namespace {

/** One drawParticles, and what the uniforms and the driver are given by it. */
struct ParticleDraw : InstancedDraw {
    ParticleUniforms particles;

    ParticleDraw() :
        InstancedDraw(ShaderProgramId::oitParticles) {
        ON_CALL(uniforms, setParticles(_)).WillByDefault(Invoke([this](auto block) { block(particles); }));
    }

    void draw(const ParticleLook &look, const std::vector<ParticleInstance> &instances) {
        drawParticles(context, uniforms, shaders, meshes, statistic, look, instances);
    }
};

} // namespace

TEST(DrawParticles, gives_the_shader_the_look_and_draws_all_the_particles_at_once) {
    Texture texture("fx_spark", TextureType::TwoDim, Texture::Properties());
    ParticleDraw draw;
    EXPECT_CALL(draw.context, useProgram(Ref(draw.program)));
    EXPECT_CALL(draw.context, bindTexture(Ref(texture), TextureUnits::mainTex));

    draw.draw({.texture = texture, .gridSize = glm::ivec2(4, 2), .faceCulling = FaceCullMode::Back, .additive = true},
              std::vector<ParticleInstance>(100));

    EXPECT_EQ(glm::ivec2(4, 2), draw.particles.gridSize);
    EXPECT_EQ(UniformsFeatureFlags::additive, draw.locals.featureMask);
    EXPECT_EQ(static_cast<GLsizeiptr>(100 * sizeof(ParticleInstance)), draw.gl.lastBufferSize);
    EXPECT_EQ(static_cast<GLsizei>(sizeof(ParticleInstance)), draw.gl.lastInstanceSize);
    EXPECT_EQ(std::vector<GLsizei> {100}, draw.gl.instancesDrawn);
    EXPECT_EQ(100, draw.statistic.numParticles());
}

TEST(DrawParticles, culls_as_the_look_says_while_it_draws) {
    Texture texture("fx_spark", TextureType::TwoDim, Texture::Properties());
    ParticleDraw draw;
    EXPECT_CALL(draw.context, withFaceCullMode(FaceCullMode::None, _)).WillOnce([&draw](auto, const auto &block) {
        EXPECT_TRUE(draw.gl.instancesDrawn.empty());
        block();
        EXPECT_EQ(std::vector<GLsizei> {1}, draw.gl.instancesDrawn);
    });

    draw.draw({.texture = texture, .gridSize = glm::ivec2(1), .faceCulling = FaceCullMode::None, .additive = false},
              std::vector<ParticleInstance>(1));

    EXPECT_EQ(0, draw.locals.featureMask);
}
