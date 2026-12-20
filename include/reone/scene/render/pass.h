/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include "reone/graphics/imagequad.h"
#include "reone/graphics/types.h"

namespace reone {

namespace graphics {

class IContext;
class IMeshRegistry;
class IPBRTextures;
class IShaderRegistry;
class IStatistic;
class ITextureRegistry;
class IUniforms;
class Mesh;
class Texture;

struct GraphicsOptions;
struct LocalUniforms;
struct Material;

} // namespace graphics

namespace scene {

enum class RenderPassName {
    None,
    DirLightShadowsPass,
    PointLightShadows,
    OpaqueGeometry,
    /**
     * The blended model meshes, each drawn once over the opaque picture and
     * writing its depth where it shows, so each hides what is drawn after it.
     */
    OrderedBlendedGeometry,
    /** The blended model meshes write their depth, so what they cover stays hidden. */
    BlendedGeometryDepth,
    TransparentGeometry,
    PostProcessing,
    Debug
};

enum class ImageAlphaMode {
    Default,
    Sharpen,
    /** The image's colours are already multiplied by its alpha, as a 3D view's picture is. */
    Premultiplied
};

struct ParticleInstance {
    int frame {0};
    glm::vec3 position {0.0f};
    glm::vec2 size {0.0f};
    glm::vec4 color {1.0f};
    glm::vec3 right {0.0f};
    glm::vec3 up {0.0f};
};

struct GrassInstance {
    int variant {0};
    glm::vec3 position {0.0f};
    glm::vec2 lightmapUV {0.0f};
    glm::vec2 sway {0.0f}; /**< how far the top leans along x and y */
};

class IRenderPass {
public:
    virtual ~IRenderPass() = default;

    virtual void draw(graphics::Mesh &mesh,
                      graphics::Material &material,
                      const glm::mat4 &transform,
                      const glm::mat4 &transformInv) = 0;

    virtual void drawSkinned(graphics::Mesh &mesh,
                             graphics::Material &material,
                             const glm::mat4 &transform,
                             const glm::mat4 &transformInv,
                             const std::vector<glm::mat4> &bones) = 0;

    virtual void drawDangly(graphics::Mesh &mesh,
                            graphics::Material &material,
                            const glm::mat4 &transform,
                            const glm::mat4 &transformInv,
                            const std::vector<glm::vec4> &positions) = 0;

    virtual void drawSaber(graphics::Mesh &mesh,
                           graphics::Material &material,
                           const glm::mat4 &transform,
                           const glm::mat4 &transformInv,
                           const glm::mat4 &trailEnd) = 0;

    virtual void drawBillboard(graphics::Texture &texture,
                               const glm::vec4 &color,
                               const glm::mat4 &transform,
                               const glm::mat4 &transformInv,
                               std::optional<float> size) = 0;

    virtual void drawParticles(graphics::Texture &texture,
                               graphics::FaceCullMode faceCulling,
                               bool additive,
                               const glm::ivec2 &gridSize,
                               const std::vector<ParticleInstance> &particles) = 0;

    /** Draws a projected beam's geometry in a flat translucent colour. */
    virtual void drawProjectedBeam(graphics::Mesh &mesh,
                                   const glm::mat4 &transform,
                                   const glm::mat4 &transformInv,
                                   const glm::vec4 &color) = 0;

    virtual void drawGrass(float radius,
                           float quadSize,
                           const glm::vec3 &selfIllumColor,
                           bool affectedByFog,
                           graphics::Texture &texture,
                           std::optional<std::reference_wrapper<graphics::Texture>> &lightmap,
                           const std::vector<GrassInstance> &instances) = 0;

    virtual void drawAABB(const std::vector<glm::vec4> &corners) = 0;

    /** A texture that cycles through frames shows \p frame. */
    virtual void drawImage(graphics::Texture &texture,
                           const glm::ivec2 &position,
                           const glm::ivec2 &scale,
                           glm::vec4 color = glm::vec4(1.0f),
                           glm::mat3x4 uv = glm::mat3x4(1.0f),
                           ImageAlphaMode alphaMode = ImageAlphaMode::Default,
                           int frame = 0) = 0;

    /** A plain quad in \p color, at \p position, \p scale across. */
    virtual void drawQuad(const glm::ivec2 &position, const glm::ivec2 &scale, glm::vec4 color) = 0;

    /**
     * Draws \p quads in their order, each as drawImage draws an image, all
     * of \p texture and tinted by \p color, or, with no texture, each as
     * drawQuad draws a plain quad; the pass may draw them together. Only
     * ImageAlphaMode::Sharpen changes how they are drawn; an image of
     * premultiplied colours is drawn with drawImage.
     */
    virtual void drawImages(graphics::Texture *texture,
                            const std::vector<graphics::ImageQuad> &quads,
                            glm::vec4 color,
                            ImageAlphaMode alphaMode = ImageAlphaMode::Default,
                            int frame = 0) = 0;

    void drawIcon(graphics::Texture &texture,
                  const glm::ivec2 &position,
                  const glm::ivec2 &scale,
                  glm::vec4 color = glm::vec4(1.0f),
                  glm::mat3x4 uv = glm::mat3x4(1.0f)) {
        drawImage(texture, position, scale, color, uv, ImageAlphaMode::Sharpen);
    }
};

} // namespace scene

} // namespace reone
