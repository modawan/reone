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

#pragma once

#include "types.h"

namespace reone {

namespace graphics {

class IContext;
class IMeshRegistry;
class IShaderRegistry;
class IStatistic;
class IUniforms;
class Texture;

/** A particle, uploaded as it is: the particle mesh's instance layout has its fields. */
struct ParticleInstance {
    glm::vec3 position {0.0f};
    int frame {0}; /**< of its texture, counted across and then up */
    glm::vec3 right {0.0f};
    glm::vec3 up {0.0f};
    glm::vec2 size {0.0f}; /**< along right and up */
    glm::vec4 color {1.0f};
};

/** How the particles of an emitter look, the same for all of them. */
struct ParticleLook {
    Texture &texture;
    glm::ivec2 gridSize; /**< frames across and up the texture */
    FaceCullMode faceCulling;
    bool additive; /**< they add their light to what is behind them */
};

/** Draws \p instances, all in one draw. */
void drawParticles(IContext &context,
                   IUniforms &uniforms,
                   IShaderRegistry &shaderRegistry,
                   IMeshRegistry &meshRegistry,
                   IStatistic &statistic,
                   const ParticleLook &look,
                   const std::vector<ParticleInstance> &instances);

} // namespace graphics

} // namespace reone
