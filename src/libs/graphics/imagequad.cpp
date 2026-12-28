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

#include "reone/graphics/imagequad.h"

#include <cassert>

#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"

namespace reone {

namespace graphics {

void drawImageQuad(IContext &context,
                   IUniforms &uniforms,
                   IShaderRegistry &shaderRegistry,
                   IMeshRegistry &meshRegistry,
                   IStatistic &statistic,
                   Texture &texture,
                   const glm::mat4 &transform,
                   const glm::vec4 &color,
                   const char *program,
                   const glm::mat3x4 &uv,
                   int frame,
                   bool premultiplied) {
    uniforms.setLocals([&](auto &locals) {
        locals.reset();
        locals.model = transform;
        locals.color = color;
        locals.uv = uv;
        locals.mainTexFrame = frame;
        locals.featureMask |= texture.imageFeatureMask();
    });
    // A texture of frames is drawn one frame at a time.
    if (texture.is2DArray()) {
        context.useProgram(shaderRegistry.get(ShaderProgramId::mvpTextureArray));
        context.bindTexture(texture, TextureUnits::mainTexArray);
    } else {
        context.useProgram(shaderRegistry.get(program));
        context.bindTexture(texture, TextureUnits::mainTex);
    }
    context.withBlendMode(premultiplied ? BlendMode::Premultiplied : texture.imageBlendMode(), [&]() {
        meshRegistry.get(MeshName::quad).draw(statistic);
    });
}

std::vector<float> imageQuadVertices(const std::vector<ImageQuad> &quads, size_t first, size_t count) {
    assert(first <= quads.size() && count <= quads.size() - first);
    std::vector<float> vertices;
    vertices.reserve(4 * 5 * count);
    for (size_t i = first; i < first + count; ++i) {
        const ImageQuad &quad = quads[i];
        for (const auto &corner : kUnitQuadCorners) {
            const glm::vec2 position = glm::vec2(quad.position) + glm::vec2(corner.x, corner.y) * glm::vec2(quad.size);
            const glm::vec4 uv = quad.uv * glm::vec3(corner.u, corner.v, 1.0f);
            vertices.insert(vertices.end(), {position.x, position.y, 0.0f, uv.x, uv.y});
        }
    }
    return vertices;
}

// Draws \p quads in one draw, or kMaxImageQuads at a time, of \p texture with
// \p program, or with no texture in plain colour. drawImages keeps a texture
// of frames from it, which \p program cannot show.
static void drawImageQuads(IContext &context,
                           IUniforms &uniforms,
                           IShaderRegistry &shaderRegistry,
                           IMeshRegistry &meshRegistry,
                           IStatistic &statistic,
                           Texture *texture,
                           const std::vector<ImageQuad> &quads,
                           const glm::vec4 &color,
                           const char *program) {
    if (quads.empty()) {
        return;
    }
    // Each quad is placed and mapped as it is built, so the draw's own
    // placement and mapping are none.
    uniforms.setLocals([&](auto &locals) {
        locals.reset();
        locals.color = color;
        if (texture) {
            locals.featureMask |= texture->imageFeatureMask();
        }
    });
    if (texture) {
        context.useProgram(shaderRegistry.get(program));
        context.bindTexture(*texture, TextureUnits::mainTex);
    } else {
        context.useProgram(shaderRegistry.get(ShaderProgramId::mvpColor));
    }
    auto &mesh = meshRegistry.get(MeshName::quads);
    for (size_t first = 0; first < quads.size(); first += kMaxImageQuads) {
        const size_t count = std::min(static_cast<size_t>(kMaxImageQuads), quads.size() - first);
        mesh.streamVertexData(imageQuadVertices(quads, first, count));
        context.withBlendMode(texture ? texture->imageBlendMode() : BlendMode::Normal, [&]() {
            mesh.drawFaces(static_cast<int>(2 * count), statistic);
        });
    }
}

void drawImages(IContext &context,
                IUniforms &uniforms,
                IShaderRegistry &shaderRegistry,
                IMeshRegistry &meshRegistry,
                IStatistic &statistic,
                Texture *texture,
                const std::vector<ImageQuad> &quads,
                const glm::vec4 &color,
                bool sharpen,
                int frame) {
    const char *program = sharpen ? ShaderProgramId::mvpIcon : ShaderProgramId::mvpTexture;
    if (texture && (quads.size() == 1 || texture->is2DArray())) {
        for (const auto &quad : quads) {
            const glm::mat4 transform = glm::translate(glm::vec3(quad.position, 0.0f)) * glm::scale(glm::vec3(quad.size, 1.0f));
            drawImageQuad(context, uniforms, shaderRegistry, meshRegistry, statistic, *texture, transform, color, program, quad.uv, frame);
        }
        return;
    }
    drawImageQuads(context, uniforms, shaderRegistry, meshRegistry, statistic, texture, quads, color, program);
}

void drawImageQuad(GraphicsServices &graphics,
                   Texture &texture,
                   const glm::mat4 &transform,
                   const glm::vec4 &color,
                   const char *program,
                   const glm::mat3x4 &uv,
                   int frame) {
    drawImageQuad(graphics.context, graphics.uniforms, graphics.shaderRegistry, graphics.meshRegistry, graphics.statistic,
                  texture, transform, color, program, uv, frame);
}

} // namespace graphics

} // namespace reone
