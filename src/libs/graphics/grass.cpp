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
#include "reone/graphics/uniforms.h"

namespace reone {

namespace graphics {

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
        grass.selfIllumColor = glm::vec4(look.selfIllumColor, 1.0f);
    });
    auto &mesh = meshRegistry.get(MeshName::grass);
    mesh.streamInstanceData(std::as_bytes(std::span(instances)));
    mesh.drawInstanced(static_cast<int>(instances.size()), statistic);
}

} // namespace graphics

} // namespace reone
