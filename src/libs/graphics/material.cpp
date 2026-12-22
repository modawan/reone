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
    if (const Texture *main = mainTexture()) {
        const auto &mainTex = *main;
        switch (mainTex.features().blending) {
        case Texture::Blending::PunchThrough:
            mask |= UniformsFeatureFlags::hashedalphatest;
            break;
        case Texture::Blending::Additive:
            if (!texture<TextureUnits::envMap>() && !texture<TextureUnits::envMapCube>()) {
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
    if (texture<TextureUnits::mainTexArray>()) {
        mask |= UniformsFeatureFlags::maintexarray;
    }
    if (texture<TextureUnits::lightmap>()) {
        mask |= UniformsFeatureFlags::lightmap;
    }
    if (texture<TextureUnits::envMap>()) {
        mask |= UniformsFeatureFlags::envmap;
    }
    if (texture<TextureUnits::envMapCube>()) {
        mask |= UniformsFeatureFlags::envmap | UniformsFeatureFlags::envmapcube;
    }
    if (texture<TextureUnits::normalMap>()) {
        mask |= UniformsFeatureFlags::normalmap;
    }
    if (texture<TextureUnits::bumpMapArray>()) {
        mask |= UniformsFeatureFlags::bumpmap;
    }
    if (texture<TextureUnits::hologram>()) {
        mask |= UniformsFeatureFlags::hologram;
    }
    if (texture<TextureUnits::hologramArray>()) {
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
