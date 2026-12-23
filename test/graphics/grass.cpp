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

#include "reone/graphics/grass.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderprogram.h"
#include "reone/graphics/statistic.h"
#include "reone/graphics/texture.h"
#include "reone/system/threadutil.h"

#include "../fixtures/gl.h"
#include "../fixtures/graphics.h"

using namespace reone;
using namespace reone::graphics;
using namespace testing;

namespace {

/** One drawGrass, and what the uniforms and the driver are given by it. */
struct GrassDraw {
    VertexSetupGL gl;
    NiceMock<MockContext> context;
    NiceMock<MockShaderRegistry> shaders;
    NiceMock<MockUniforms> uniforms;
    Statistic statistic;
    ShaderProgram program {{}};
    LocalUniforms locals;
    GrassUniforms grass;

    void draw(const GrassLook &look, const std::vector<GrassInstance> &instances) {
        markMainThread();
        MeshRegistry meshes(statistic);
        meshes.init();
        ON_CALL(shaders, get("a grass program")).WillByDefault(ReturnRef(program));
        ON_CALL(uniforms, setLocals(_)).WillByDefault(Invoke([this](auto block) { block(locals); }));
        ON_CALL(uniforms, setGrass(_)).WillByDefault(Invoke([this](auto block) { block(grass); }));
        drawGrass(context, uniforms, shaders, meshes, statistic, "a grass program", look, instances);
    }
};

} // namespace

TEST(DrawGrass, gives_the_shader_the_look_and_draws_all_the_grass_at_once) {
    Texture texture("grass", TextureType::TwoDim, Texture::Properties());
    Texture lightmap("room_lm0", TextureType::TwoDim, Texture::Properties());
    GrassDraw draw;
    EXPECT_CALL(draw.context, useProgram(Ref(draw.program)));
    EXPECT_CALL(draw.context, bindTexture(Ref(texture), TextureUnits::mainTex));
    EXPECT_CALL(draw.context, bindTexture(Ref(lightmap), TextureUnits::lightmap));

    draw.draw({.radius = 30.0f,
               .fullRadius = 15.0f,
               .quadSize = 2.0f,
               .selfIllumColor = glm::vec3(0.1f, 0.2f, 0.3f),
               .affectedByShadows = true,
               .affectedByFog = false,
               .texture = texture,
               .lightmap = &lightmap},
              std::vector<GrassInstance>(3));

    EXPECT_EQ(30.0f, draw.grass.radius);
    EXPECT_EQ(15.0f, draw.grass.fullRadius);
    EXPECT_EQ(glm::vec2(2.0f), draw.grass.quadSize);
    EXPECT_EQ(glm::vec3(0.1f, 0.2f, 0.3f), glm::vec3(draw.grass.selfIllumColor));
    EXPECT_EQ(UniformsFeatureFlags::lightmap | UniformsFeatureFlags::shadows, draw.locals.featureMask);
    EXPECT_EQ(static_cast<GLsizeiptr>(3 * sizeof(GrassInstance)), draw.gl.lastBufferSize);
    EXPECT_EQ(std::vector<GLsizei> {3}, draw.gl.instancesDrawn);
}

TEST(DrawGrass, without_a_lightmap_leaves_it_out) {
    Texture texture("grass", TextureType::TwoDim, Texture::Properties());
    GrassDraw draw;
    EXPECT_CALL(draw.context, bindTexture(_, _)).Times(0);
    EXPECT_CALL(draw.context, bindTexture(Ref(texture), TextureUnits::mainTex));

    draw.draw({.affectedByShadows = false, .affectedByFog = true, .texture = texture, .lightmap = nullptr}, std::vector<GrassInstance>(1));

    EXPECT_EQ(UniformsFeatureFlags::fog, draw.locals.featureMask);
}
