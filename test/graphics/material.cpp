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

#include <gtest/gtest.h>

#include "reone/graphics/material.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"

using namespace reone;
using namespace reone::graphics;

TEST(Material, is_drawn_the_way_its_main_texture_asks_to_be_blended) {
    for (const auto &[blending, feature] : {std::pair(Texture::Blending::None, 0),
                                            std::pair(Texture::Blending::Additive, UniformsFeatureFlags::additive),
                                            std::pair(Texture::Blending::PunchThrough, UniformsFeatureFlags::punchthrough)}) {
        Texture texture("leaves", TextureType::TwoDim, Texture::Properties());
        texture.setFeatures({.blending = blending});
        Material material;
        material.setTexture<TextureUnits::mainTex>(&texture);

        EXPECT_EQ(feature, material.featureMask());
    }
}

TEST(Material, that_reflects_is_not_added_to_what_is_behind_it) {
    Texture texture("window", TextureType::TwoDim, Texture::Properties());
    texture.setFeatures({.blending = Texture::Blending::Additive});
    Texture reflection("sky", TextureType::TwoDim, Texture::Properties());
    Material flat;
    flat.setTexture<TextureUnits::mainTex>(&texture);
    flat.setTexture<TextureUnits::envMap>(&reflection);
    Material cube;
    cube.setTexture<TextureUnits::mainTex>(&texture);
    cube.setTexture<TextureUnits::envMapCube>(&reflection);

    EXPECT_EQ(UniformsFeatureFlags::envmap, flat.featureMask());
    EXPECT_EQ(UniformsFeatureFlags::envmap | UniformsFeatureFlags::envmapcube, cube.featureMask());
}
