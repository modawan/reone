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

#include <gtest/gtest.h>

#include <array>

#include "reone/graphics/format/txireader.h"
#include "reone/graphics/textureutil.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"

using namespace reone;
using namespace reone::graphics;

static Texture::Features loadFeatures(std::string txiBytes) {
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();
    reader.load(txi);
    return reader.features();
}

static Texture::Features shippedNoiseFeatures() {
    return loadFeatures(StringBuilder()
                            .append("proceduretype random\n")
                            .append("defaultwidth 32\n")
                            .append("defaultheight 32\n")
                            .append("channelscale 4\n0.02\n0.02\n0.02\n0\n")
                            .append("channeltranslate 4\n0\n0\n0\n1\n")
                            .string());
}

static std::array<uint8_t, 4> texelAt(const Texture &texture, size_t index) {
    const auto &pixels = *texture.layers().front().pixels;
    return {static_cast<uint8_t>(pixels[index * 4]),
            static_cast<uint8_t>(pixels[index * 4 + 1]),
            static_cast<uint8_t>(pixels[index * 4 + 2]),
            static_cast<uint8_t>(pixels[index * 4 + 3])};
}

TEST(TextureUtil, should_scale_random_noise_texel_by_channel) {
    // given
    auto features = shippedNoiseFeatures();

    // expect
    EXPECT_EQ((std::array<uint8_t, 4> {5, 5, 5, 255}), getRandomNoiseTexel(features, 255));
    EXPECT_EQ((std::array<uint8_t, 4> {0, 0, 0, 255}), getRandomNoiseTexel(features, 49));
    EXPECT_EQ((std::array<uint8_t, 4> {0, 0, 0, 255}), getRandomNoiseTexel(features, 0));
}

TEST(TextureUtil, should_keep_random_value_in_channels_without_lists) {
    // given
    auto features = Texture::Features();

    // expect
    EXPECT_EQ((std::array<uint8_t, 4> {200, 200, 200, 200}), getRandomNoiseTexel(features, 200));
}

TEST(TextureUtil, should_wrap_random_noise_channel_sum_round_a_byte) {
    // given
    auto features = Texture::Features();
    features.channelScale = {1.0f};
    features.channelTranslate = {1.0f};

    // expect
    EXPECT_EQ(6, getRandomNoiseTexel(features, 7)[0]);
}

TEST(TextureUtil, should_make_no_random_noise_texture_without_valid_size) {
    // given
    auto features = shippedNoiseFeatures();

    // when
    auto small = features;
    small.defaultWidth = 0;
    auto missing = features;
    missing.defaultHeight = 0;
    auto large = features;
    large.defaultWidth = 1025;

    // then
    EXPECT_EQ(nullptr, newRandomNoiseTexture("filmnoisetex", small));
    EXPECT_EQ(nullptr, newRandomNoiseTexture("filmnoisetex", missing));
    EXPECT_EQ(nullptr, newRandomNoiseTexture("filmnoisetex", large));
}

TEST(TextureUtil, should_make_grey_opaque_random_noise_texture_of_given_size) {
    // given
    auto features = shippedNoiseFeatures();

    // when
    auto texture = newRandomNoiseTexture("filmnoisetex", features);

    // then
    ASSERT_NE(nullptr, texture);
    EXPECT_EQ(32, texture->width());
    EXPECT_EQ(32, texture->height());
    EXPECT_EQ(static_cast<int>(PixelFormat::RGBA8), static_cast<int>(texture->pixelFormat()));
    ASSERT_EQ(32u * 32u * 4u, texture->layers().front().pixels->size());
    for (size_t i = 0; i < 32 * 32; ++i) {
        auto texel = texelAt(*texture, i);
        EXPECT_LE(texel[0], 5);
        EXPECT_EQ(texel[0], texel[1]);
        EXPECT_EQ(texel[0], texel[2]);
        EXPECT_EQ(255, texel[3]);
    }
}

TEST(TextureUtil, should_renew_random_noise_from_source_for_every_texel) {
    // given
    auto texture = newRandomNoiseTexture("filmnoisetex", shippedNoiseFeatures());
    ASSERT_NE(nullptr, texture);
    int next = 0;

    // when
    renewRandomNoiseTexture(*texture, false, [&next]() { return (next++) % 256; });

    // then
    EXPECT_EQ(1024, next);
    EXPECT_EQ((std::array<uint8_t, 4> {0, 0, 0, 255}), texelAt(*texture, 0));
    EXPECT_EQ((std::array<uint8_t, 4> {5, 5, 5, 255}), texelAt(*texture, 255));
    EXPECT_EQ((std::array<uint8_t, 4> {1, 1, 1, 255}), texelAt(*texture, 100));
}

TEST(TextureUtil, should_give_different_random_noise_each_time_with_every_level_in_expected_share) {
    // given
    auto texture = newRandomNoiseTexture("filmnoisetex", shippedNoiseFeatures());
    ASSERT_NE(nullptr, texture);
    const ByteBuffer first = *texture->layers().front().pixels;
    int counts[6] {};

    // when
    bool changed = false;
    for (int i = 0; i < 100; ++i) {
        renewRandomNoiseTexture(*texture, false);
        changed = changed || *texture->layers().front().pixels != first;
        for (size_t j = 0; j < 32 * 32; ++j) {
            ++counts[texelAt(*texture, j)[0]];
        }
    }

    // then
    EXPECT_TRUE(changed);
    const double total = 100.0 * 32 * 32;
    const double expected[6] {0.2, 0.195, 0.195, 0.195, 0.195, 0.02};
    for (int level = 0; level < 6; ++level) {
        EXPECT_NEAR(expected[level], counts[level] / total, 0.015) << "level " << level;
    }
}
