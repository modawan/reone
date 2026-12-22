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

#include <array>

#include "types.h"

namespace reone {

namespace graphics {

class Texture;

enum class MaterialType {
    OpaqueModel,
    TransparentModel,
    /** The depth of a blended model mesh, written where it shows before it is blended. */
    BlendedModelDepth,
    DirLightShadow,
    PointLightShadow,
    Walkmesh,
    Count
};

constexpr size_t kMaterialTypeCount = static_cast<size_t>(MaterialType::Count);

struct Material : boost::noncopyable {
public:
    MaterialType type {MaterialType::OpaqueModel};
    glm::mat3x4 uv {1.0f};
    glm::vec4 color {1.0f};
    int bumpMapFrame {0};
    /** The frame of a main texture that cycles through frames, bound to TextureUnits::mainTexArray. */
    int mainTexFrame {0};
    /** The frame of a hologram texture that cycles through frames, bound to TextureUnits::hologramArray. */
    int hologramFrame {0};
    float shellOffset {0.0f};

    glm::vec3 ambientColor {1.0f};
    glm::vec3 diffuseColor {1.0f};
    glm::vec3 selfIllumColor {0.0f};

    /** Under Force Sight, whether the surface glows. */
    bool forceGlow {false};
    /**
     * Under Force Sight, the glow colour of a glowing surface, or the alpha
     * the grey of any other surface is drawn with.
     */
    glm::vec4 forceSightColor {0.0f, 0.0f, 0.0f, 1.0f};

    /**
     * An object's illumination colour, such as the tint colour of a
     * placeable or door: the lighting is moved by twice the colour less one,
     * so 0.5 leaves it as it is. Off while alpha is 0.
     */
    glm::vec4 illumination {0.0f};

    bool staticObject {false};
    bool affectedByShadows {false};
    bool affectedByFog {false};
    /**
     * Whether lights shine on the surface at their colour times how far they
     * have faded in, leaving out their multiplier.
     */
    bool unscaledLights {false};

    std::optional<BlendMode> blending;
    std::optional<FaceCullMode> faceCulling;
    std::optional<PolygonMode> polygonMode;

    /** The main texture, whether bound as one image or as a texture of frames, or null. */
    Texture *mainTexture() const {
        return texture<TextureUnits::mainTex>() ? texture<TextureUnits::mainTex>() : texture<TextureUnits::mainTexArray>();
    }

    /** The shader features (UniformsFeatureFlags) the material is drawn with. */
    int featureMask() const;

    /** The texture bound to each unit (TextureUnits), or null. */
    const std::array<Texture *, TextureUnits::count> &textures() const { return _textures; }

    /**
     * The texture of unit \p Unit, or null. \p Unit must be below
     * TextureUnits::count, which is checked at compile time.
     */
    template <TextureUnits::Unit Unit>
    Texture *texture() const {
        static_assert(Unit >= 0 && Unit < TextureUnits::count, "the unit must be below TextureUnits::count");
        return _textures[Unit];
    }

    /**
     * Sets the texture of unit \p Unit, or clears it with null. \p Unit must
     * be below TextureUnits::count, which is checked at compile time.
     */
    template <TextureUnits::Unit Unit>
    void setTexture(Texture *texture) {
        static_assert(Unit >= 0 && Unit < TextureUnits::count, "the unit must be below TextureUnits::count");
        _textures[Unit] = texture;
    }

private:
    std::array<Texture *, TextureUnits::count> _textures {};
};

} // namespace graphics

} // namespace reone
