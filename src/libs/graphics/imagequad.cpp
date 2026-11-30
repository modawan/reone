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
                   int frame) {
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
    context.withBlendMode(texture.imageBlendMode(), [&]() {
        meshRegistry.get(MeshName::quad).draw(statistic);
    });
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
