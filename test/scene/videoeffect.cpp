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

#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/scene/render/pipeline.h"

using namespace reone::graphics;
using namespace reone::scene;

namespace {

std::shared_ptr<Texture> makeTexture(const std::string &name) {
    return std::make_shared<Texture>(name, TextureType::TwoDim, getTextureProperties(TextureUsage::Sprite));
}

} // namespace

TEST(VideoEffect, lays_the_clairvoyance_overlay_without_a_distortion_texture) {
    VideoEffect effect;
    effect.clairvoyance = makeTexture("fx_clair01");

    EXPECT_TRUE(effect.hasDistortionOverlay());
}

TEST(VideoEffect, lays_the_fury_overlay_without_a_distortion_texture) {
    VideoEffect effect;
    effect.fury = makeTexture("fx_fury01");

    EXPECT_TRUE(effect.hasDistortionOverlay());
}

TEST(VideoEffect, lays_an_overlay_with_a_distortion_texture) {
    VideoEffect effect;
    effect.distortion = makeTexture("distortiontex");
    effect.clairvoyance = makeTexture("fx_clair01");

    EXPECT_TRUE(effect.hasDistortionOverlay());
}

TEST(VideoEffect, lays_no_overlay_for_a_distortion_texture_alone) {
    VideoEffect effect;
    effect.distortion = makeTexture("distortiontex");

    EXPECT_FALSE(effect.hasDistortionOverlay());
}

TEST(VideoEffect, lays_no_overlay_for_the_other_treatments) {
    VideoEffect effect;
    effect.scanNoise = makeTexture("filmnoisetex");
    effect.saturation = true;

    EXPECT_FALSE(effect.hasDistortionOverlay());
}

TEST(ScreenEffectUniforms, distorts_through_the_distortion_texture_by_default) {
    ScreenEffectUniforms uniforms;

    EXPECT_EQ(1.0f, uniforms.videoDistortionEnabled);
}
