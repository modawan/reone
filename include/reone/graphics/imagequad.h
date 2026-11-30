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

struct GraphicsServices;
class IContext;
class IMeshRegistry;
class IShaderRegistry;
class IStatistic;
class IUniforms;
class Texture;

/**
 * Draws \p texture over the unit quad that \p transform places, with
 * \p program, tinted by \p color and mapped by \p uv, in the blending its
 * TXI asks for, punching through included. A texture of frames shows frame
 * \p frame, with the program for frames.
 */
void drawImageQuad(IContext &context,
                   IUniforms &uniforms,
                   IShaderRegistry &shaderRegistry,
                   IMeshRegistry &meshRegistry,
                   IStatistic &statistic,
                   Texture &texture,
                   const glm::mat4 &transform,
                   const glm::vec4 &color,
                   const char *program,
                   const glm::mat3x4 &uv = glm::mat3x4(1.0f),
                   int frame = 0);

/** As drawImageQuad above, with \p graphics's services. */
void drawImageQuad(GraphicsServices &graphics,
                   Texture &texture,
                   const glm::mat4 &transform,
                   const glm::vec4 &color,
                   const char *program,
                   const glm::mat3x4 &uv = glm::mat3x4(1.0f),
                   int frame = 0);

} // namespace graphics

} // namespace reone
