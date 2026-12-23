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

// Not square, so that rows and columns cannot be mixed up.
constexpr int kQuarterWidth = 4;
constexpr int kQuarterHeight = 8;
constexpr int kWidth = 2 * kQuarterWidth;
constexpr int kHeight = 2 * kQuarterHeight;

/** A texture, clear but for a blade as wide as a pixel in each quarter, of \p heights pixels and of \p alpha. */
std::shared_ptr<Texture> bladesOf(const glm::ivec4 &heights, uint8_t alpha = 255, PixelFormat format = PixelFormat::RGBA8) {
    ByteBuffer pixels(4 * kWidth * kHeight, '\0');
    for (int quarter = 0; quarter < 4; ++quarter) {
        for (int row = 0; row < heights[quarter]; ++row) {
            const int x = quarter % 2 * kQuarterWidth + 3;
            const int y = quarter / 2 * kQuarterHeight + row;
            pixels[4 * (y * kWidth + x) + 3] = static_cast<char>(alpha);
        }
    }
    return makeTexture(kWidth, kHeight, format, pixels);
}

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
               .tops = glm::vec4(0.6f, 0.7f, 0.8f, 0.9f),
               .selfIllumColor = glm::vec3(0.1f, 0.2f, 0.3f),
               .affectedByShadows = true,
               .affectedByFog = false,
               .texture = texture,
               .lightmap = &lightmap},
              std::vector<GrassInstance>(3));

    EXPECT_EQ(30.0f, draw.grass.radius);
    EXPECT_EQ(15.0f, draw.grass.fullRadius);
    EXPECT_EQ(glm::vec2(2.0f), draw.grass.quadSize);
    EXPECT_EQ(glm::vec4(0.6f, 0.7f, 0.8f, 0.9f), draw.grass.tops);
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

TEST(MeasureGrassTops, gives_each_quarter_the_height_of_its_grass_and_a_row_for_filtering) {
    for (const auto format : {PixelFormat::RGBA8, PixelFormat::BGRA8}) {
        const auto tops = measureGrassTops(*bladesOf({3, 5, 1, 6}, 255, format));

        EXPECT_EQ(glm::vec4(4.0f, 6.0f, 2.0f, 7.0f) / 8.0f, tops);
    }
}

TEST(MeasureGrassTops, has_nothing_to_draw_in_a_quarter_without_grass) {
    const auto tops = measureGrassTops(*bladesOf({3, 0, 8, 0}));

    EXPECT_EQ(glm::vec4(0.5f, 0.0f, 1.0f, 0.0f), tops);
}

TEST(MeasureGrassTops, leaves_out_what_is_too_faint_to_be_drawn) {
    // On either side of the 0.4 that the retro shader draws above.
    EXPECT_EQ(glm::vec4(0.0f), measureGrassTops(*bladesOf(glm::ivec4(4), 102)));
    EXPECT_EQ(glm::vec4(5.0f / 8.0f), measureGrassTops(*bladesOf(glm::ivec4(4), 103)));
}

TEST(MeasureGrassTops, reads_a_compressed_texture) {
    // Two blocks by two, a block for each quarter: the lower right one is
    // clear and the rest are solid. The colours do not matter.
    ByteBuffer blocks;
    for (const bool solid : {true, false, true, true}) {
        const char alpha = solid ? '\xff' : '\0';
        blocks.insert(blocks.end(), {alpha, alpha, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    }

    EXPECT_EQ(glm::vec4(1.0f, 0.0f, 1.0f, 1.0f), measureGrassTops(*makeTexture(8, 8, PixelFormat::DXT5, blocks)));
}

TEST(MeasureGrassTops, draws_all_of_a_texture_it_cannot_measure) {
    const Texture empty("grass", TextureType::TwoDim, Texture::Properties());

    EXPECT_EQ(glm::vec4(1.0f), measureGrassTops(*makeTexture(2, 2, PixelFormat::RGB8, ByteBuffer(3 * 2 * 2, '\0'))));
    EXPECT_EQ(glm::vec4(1.0f), measureGrassTops(*makeTexture(1, 1, PixelFormat::RGBA8, ByteBuffer(4, '\0'))));
    EXPECT_EQ(glm::vec4(1.0f), measureGrassTops(empty));
}
