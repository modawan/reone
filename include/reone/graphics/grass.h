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

namespace reone {

namespace graphics {

class IContext;
class IMeshRegistry;
class IShaderRegistry;
class IStatistic;
class IUniforms;
class Texture;

/** A cluster of grass, uploaded as it is: the grass mesh's instance layout has its fields. */
struct GrassInstance {
    glm::vec3 position {0.0f};
    int variant {0}; /**< which quarter of the texture it shows */
    glm::vec2 lightmapUV {0.0f};
    glm::vec2 sway {0.0f}; /**< how far the top leans along x and y */
    float turn {0.0f};     /**< round the vertical, in radians */
    float height {1.0f};   /**< of the quad, and how wide its top is, in quad sizes */
};

/** How a room's grass looks, the same for all of it. */
struct GrassLook {
    float radius;     /**< how far from the camera it is gone */
    float fullRadius; /**< how far from the camera it starts to fade */
    float quadSize;
    glm::vec4 tops;           /**< how far up each quarter of the texture is drawn (measureGrassTops) */
    glm::vec3 selfIllumColor; /**< lights it where there is no lightmap */
    bool affectedByShadows;
    bool affectedByFog;
    Texture &texture;
    Texture *lightmap; /**< null for none */
};

/**
 * How far up each quarter of \p texture its grass reaches, from 0 for a
 * quarter without any to 1: lower left and right, then upper left and right.
 * What lies above is clear, or too faint for the retro shader to draw. 1 for
 * all of a texture without alpha.
 */
glm::vec4 measureGrassTops(const Texture &texture);

/** Draws \p instances with \p program, one of the grass programs, all in one draw. */
void drawGrass(IContext &context,
               IUniforms &uniforms,
               IShaderRegistry &shaderRegistry,
               IMeshRegistry &meshRegistry,
               IStatistic &statistic,
               const char *program,
               const GrassLook &look,
               const std::vector<GrassInstance> &instances);

} // namespace graphics

} // namespace reone
