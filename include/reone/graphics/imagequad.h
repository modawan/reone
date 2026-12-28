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
 * TXI asks for, punching through included. With \p premultiplied, the
 * texture's colours are already multiplied by their alpha and are drawn
 * as such, and \p color must be premultiplied too. A texture of frames
 * shows frame \p frame, with the program for frames.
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
                   int frame = 0,
                   bool premultiplied = false);

/** A quad of an image, at \p position, \p size across, mapped by \p uv. */
struct ImageQuad {
    glm::ivec2 position {0};
    glm::ivec2 size {0};
    glm::mat3x4 uv {1.0f};
};

/**
 * The vertices of \p count of \p quads from \p first on, as the quads mesh
 * takes them, five floats a corner: each quad's four corners in the unit
 * quad's order (kUnitQuadCorners), each placed at the quad's position and
 * size, with z 0, and mapped by the quad's uv as the image shaders map the
 * unit quad's UV. The quads asked for must lie within \p quads.
 */
std::vector<float> imageQuadVertices(const std::vector<ImageQuad> &quads, size_t first, size_t count);

/**
 * Draws \p quads in their order, each as drawImageQuad draws the unit quad
 * placed at its position and size and mapped by its uv: of \p texture, with
 * the icon program when \p sharpen is set and else the texture program,
 * tinted by \p color, in the blending its TXI asks for, or, with no texture,
 * in plain \p color. They are drawn together, kMaxImageQuads to a draw; a
 * lone quad of \p texture, or the quads of a texture of frames, showing frame
 * \p frame, are drawn one by one as drawImageQuad draws them.
 */
void drawImages(IContext &context,
                IUniforms &uniforms,
                IShaderRegistry &shaderRegistry,
                IMeshRegistry &meshRegistry,
                IStatistic &statistic,
                Texture *texture,
                const std::vector<ImageQuad> &quads,
                const glm::vec4 &color,
                bool sharpen,
                int frame);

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
