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

#include "reone/graphics/particles.h"

#include "reone/graphics/context.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/statistic.h"
#include "reone/graphics/uniforms.h"

namespace reone {

namespace graphics {

void drawParticles(IContext &context,
                   IUniforms &uniforms,
                   IShaderRegistry &shaderRegistry,
                   IMeshRegistry &meshRegistry,
                   IStatistic &statistic,
                   const ParticleLook &look,
                   const std::vector<ParticleInstance> &instances) {
    context.useProgram(shaderRegistry.get(ShaderProgramId::oitParticles));
    context.bindTexture(look.texture, TextureUnits::mainTex);
    uniforms.setLocals([&look](auto &locals) {
        locals.reset();
        if (look.additive) {
            locals.featureMask |= UniformsFeatureFlags::additive;
        }
    });
    uniforms.setParticles([&look](auto &particles) {
        particles.gridSize = look.gridSize;
    });
    auto &mesh = meshRegistry.get(MeshName::particle);
    mesh.streamInstanceData(std::as_bytes(std::span(instances)));
    const auto count = static_cast<int>(instances.size());
    const auto draw = [&mesh, &statistic, count]() { mesh.drawInstanced(count, statistic); };
    // By reference, as std::function allocates to keep a copy of a lambda this large.
    context.withFaceCullMode(look.faceCulling, std::ref(draw));
    statistic.addParticles(count);
}

} // namespace graphics

} // namespace reone
