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

#include "reone/graphics/grass.h"

#include "reone/graphics/context.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"

namespace reone {

namespace graphics {

// ALPHA_THRESHOLD of f_rtr_grass, which leaves out this much and less.
static constexpr float kAlphaThreshold = 0.4f;

glm::vec4 measureGrassTops(const Texture &texture) {
    const int width = texture.width();
    const int height = texture.height();
    PixelFormat format {PixelFormat::RGBA8};
    const auto pixels = getPixelsWithAlpha(texture, format);
    if (!pixels || width < 2 || height < 2) {
        return glm::vec4(1.0f);
    }
    glm::vec4 tops(0.0f);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto alpha = static_cast<uint8_t>((*pixels)[4 * (static_cast<size_t>(y) * width + x) + 3]);
            if (alpha <= kAlphaThreshold * 255.0f) {
                continue;
            }
            const int right = 2 * x >= width ? 1 : 0;
            const int upper = 2 * y >= height ? 1 : 0;
            // To the end of the row above, which filtering spreads the grass to.
            const float top = 2.0f * static_cast<float>(y + 2) / static_cast<float>(height) - static_cast<float>(upper);
            tops[2 * upper + right] = std::min(1.0f, top);
        }
    }
    return tops;
}

void drawGrass(IContext &context,
               IUniforms &uniforms,
               IShaderRegistry &shaderRegistry,
               IMeshRegistry &meshRegistry,
               IStatistic &statistic,
               const char *program,
               const GrassLook &look,
               const std::vector<GrassInstance> &instances) {
    context.useProgram(shaderRegistry.get(program));
    context.bindTexture(look.texture, TextureUnits::mainTex);
    if (look.lightmap) {
        context.bindTexture(*look.lightmap, TextureUnits::lightmap);
    }
    uniforms.setLocals([&look](auto &locals) {
        locals.reset();
        if (look.lightmap) {
            locals.featureMask |= UniformsFeatureFlags::lightmap;
        }
        if (look.affectedByShadows) {
            locals.featureMask |= UniformsFeatureFlags::shadows;
        }
        if (look.affectedByFog) {
            locals.featureMask |= UniformsFeatureFlags::fog;
        }
    });
    uniforms.setGrass([&look](auto &grass) {
        grass.radius = look.radius;
        grass.fullRadius = look.fullRadius;
        grass.quadSize = glm::vec2(look.quadSize);
        grass.tops = look.tops;
        grass.selfIllumColor = glm::vec4(look.selfIllumColor, 1.0f);
    });
    auto &mesh = meshRegistry.get(MeshName::grass);
    mesh.streamInstanceData(std::as_bytes(std::span(instances)));
    mesh.drawInstanced(static_cast<int>(instances.size()), statistic);
}

} // namespace graphics

} // namespace reone
