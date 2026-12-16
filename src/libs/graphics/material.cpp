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

#include "reone/graphics/material.h"

#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"

namespace reone {

namespace graphics {

int Material::featureMask() const {
    int mask = 0;
    if (auto texture = mainTexture()) {
        const auto &mainTex = texture->get();
        switch (mainTex.features().blending) {
        case Texture::Blending::PunchThrough:
            mask |= UniformsFeatureFlags::hashedalphatest;
            break;
        case Texture::Blending::Additive:
            if (textures.count(TextureUnits::envMap) == 0 &&
                textures.count(TextureUnits::envMapCube) == 0) {
                mask |= UniformsFeatureFlags::additive;
            }
            break;
        default:
            break;
        }
        if (mainTex.features().waterAlpha != -1.0f) {
            mask |= UniformsFeatureFlags::water;
        }
    }
    if (textures.count(TextureUnits::mainTexArray) > 0) {
        mask |= UniformsFeatureFlags::maintexarray;
    }
    if (textures.count(TextureUnits::lightmap) > 0) {
        mask |= UniformsFeatureFlags::lightmap;
    }
    if (textures.count(TextureUnits::envMap) > 0) {
        mask |= UniformsFeatureFlags::envmap;
    }
    if (textures.count(TextureUnits::envMapCube) > 0) {
        mask |= UniformsFeatureFlags::envmap | UniformsFeatureFlags::envmapcube;
    }
    if (textures.count(TextureUnits::normalMap) > 0) {
        mask |= UniformsFeatureFlags::normalmap;
    }
    if (textures.count(TextureUnits::bumpMapArray) > 0) {
        mask |= UniformsFeatureFlags::bumpmap;
    }
    if (textures.count(TextureUnits::hologram) > 0) {
        mask |= UniformsFeatureFlags::hologram;
    }
    if (textures.count(TextureUnits::hologramArray) > 0) {
        mask |= UniformsFeatureFlags::hologram | UniformsFeatureFlags::hologramarray;
    }
    if (staticObject) {
        mask |= UniformsFeatureFlags::staticobj;
    }
    if (shellOffset != 0.0f) {
        mask |= UniformsFeatureFlags::shell;
    }
    if (forceGlow) {
        mask |= UniformsFeatureFlags::forceglow;
    }
    if (affectedByShadows) {
        mask |= UniformsFeatureFlags::shadows;
    }
    if (affectedByFog) {
        mask |= UniformsFeatureFlags::fog;
    }
    if (unscaledLights) {
        mask |= UniformsFeatureFlags::unscaledlights;
    }
    return mask;
}

} // namespace graphics

} // namespace reone
