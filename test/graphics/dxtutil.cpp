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

#include "reone/graphics/dxtutil.h"

using namespace reone;
using namespace reone::graphics;

// Arbitrary, but distinct from the white the blocks below decode to.
static constexpr uint32_t kUntouched = 0xdeadbeef;

// A 4x2 image is one block high, so the decoder has two block rows that fall
// outside the image. The buffer has room for the whole block, so a row written
// past the image lands where the test can see it.

TEST(DxtUtil, should_decompress_dxt1_without_writing_past_the_last_row) {
    // given
    // Both colours white and every index 0.
    const uint8_t block[] = {0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00};
    auto image = std::vector<uint32_t>(4 * 4, kUntouched);

    // when
    decompressDXT1(4, 2, block, image.data());

    // then
    for (size_t i = 0; i < 4 * 2; ++i) {
        EXPECT_NE(kUntouched, image[i]) << "pixel " << i;
    }
    for (size_t i = 4 * 2; i < image.size(); ++i) {
        EXPECT_EQ(kUntouched, image[i]) << "pixel " << i;
    }
}

TEST(DxtUtil, should_decompress_dxt5_without_writing_past_the_last_row) {
    // given
    // Both alphas opaque, then a DXT1 colour block as above.
    const uint8_t block[] = {
        0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00};
    auto image = std::vector<uint32_t>(4 * 4, kUntouched);

    // when
    decompressDXT5(4, 2, block, image.data());

    // then
    for (size_t i = 0; i < 4 * 2; ++i) {
        EXPECT_NE(kUntouched, image[i]) << "pixel " << i;
    }
    for (size_t i = 4 * 2; i < image.size(); ++i) {
        EXPECT_EQ(kUntouched, image[i]) << "pixel " << i;
    }
}

TEST(DxtUtil, should_read_every_alpha_a_dxt5_block_can_code) {
    const auto expectAlphas = [](uint8_t first, uint8_t second, const std::vector<uint32_t> &byCode) {
        // Three bits a pixel: the codes 0 to 7 in turn, twice. Then black.
        const std::vector<uint8_t> block {first, second, 0x88, 0xc6, 0xfa, 0x88, 0xc6, 0xfa, 0, 0, 0, 0, 0, 0, 0, 0};
        std::vector<uint32_t> image(4 * 4);

        decompressDXT5(4, 4, block.data(), image.data());

        uint64_t sum = 0;
        for (size_t i = 0; i < image.size(); ++i) {
            EXPECT_EQ(byCode[i % 8], image[i] & 0xff) << "pixel " << i;
            sum += byCode[i % 8];
        }
        EXPECT_EQ(sum, sumDXT5Alpha(4, 4, block));
    };

    // Arbitrary, but their steps are whole.
    expectAlphas(220, 10, {220, 10, 190, 160, 130, 100, 70, 40});
    expectAlphas(50, 100, {50, 100, 60, 70, 80, 90, 0, 255});
    expectAlphas(80, 80, {80, 80, 80, 80, 80, 80, 0, 255});
}

TEST(DxtUtil, should_sum_the_alpha_of_a_dxt5_images_own_pixels) {
    // given a 6x5 image, so its blocks to the right and below pass its edges
    auto block = [](uint8_t alpha) {
        // Every pixel coded to the first alpha, then black.
        std::vector<uint8_t> bytes(16, 0);
        bytes[0] = alpha;
        return bytes;
    };
    std::vector<uint8_t> blocks;
    // Arbitrary, but no two sums of them are equal.
    for (uint8_t alpha : {1, 10, 50, 255}) {
        const auto bytes = block(alpha);
        blocks.insert(blocks.end(), bytes.begin(), bytes.end());
    }

    // then
    EXPECT_EQ(16u * 1 + 8 * 10 + 4 * 50 + 2 * 255, sumDXT5Alpha(6, 5, blocks));
    EXPECT_EQ(16u * 1 + 8 * 10, sumDXT5Alpha(6, 5, std::span(blocks).first(40))) << "cut off in the third block";
}
