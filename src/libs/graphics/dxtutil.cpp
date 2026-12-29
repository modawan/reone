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

#include "reone/graphics/dxtutil.h"

#include <algorithm>
#include <array>

namespace reone {

namespace graphics {

static uint32_t packRGBA(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((r << 24) | (g << 16) | (b << 8) | a);
}

// The alpha of each pixel of a DXT5 block, row by row. A pixel's three-bit code
// stands for one of the two alphas the block holds or an even step between
// them. Unless the first is the larger, there are fewer steps, and the last two
// codes stand for clear and solid.
static std::array<uint8_t, 4 * 4> getBlockAlphas(const uint8_t *block) {
    const uint8_t first = block[0];
    const uint8_t second = block[1];
    std::array<uint8_t, 8> byCode {first, second};
    if (first > second) {
        for (size_t code = 2; code < 8; ++code) {
            byCode[code] = static_cast<uint8_t>(((8 - code) * first + (code - 1) * second) / 7);
        }
    } else {
        for (size_t code = 2; code < 6; ++code) {
            byCode[code] = static_cast<uint8_t>(((6 - code) * first + (code - 1) * second) / 5);
        }
        byCode[6] = 0;
        byCode[7] = 255;
    }
    const uint64_t codes = boost::endian::load_little_u64(block + 2);
    std::array<uint8_t, 4 * 4> alphas {};
    for (size_t i = 0; i < alphas.size(); ++i) {
        alphas[i] = byCode[(codes >> (3 * i)) & 0x07];
    }
    return alphas;
}

static void decompressDXT15Block(uint32_t x,
                                 uint32_t y,
                                 uint32_t width,
                                 uint32_t height,
                                 const uint8_t *blockStorage,
                                 bool hasAlpha,
                                 uint32_t *outImage) {
    std::array<uint8_t, 4 * 4> alphas {};
    uint16_t colors[2];
    uint32_t colorCodes;
    if (hasAlpha) {
        alphas = getBlockAlphas(blockStorage);
        colors[0] = boost::endian::load_little_u16(blockStorage + 8);
        colors[1] = boost::endian::load_little_u16(blockStorage + 10);
        colorCodes = boost::endian::load_little_u32(blockStorage + 12);
    } else {
        alphas.fill(255);
        colors[0] = boost::endian::load_little_u16(blockStorage + 0);
        colors[1] = boost::endian::load_little_u16(blockStorage + 2);
        colorCodes = boost::endian::load_little_u32(blockStorage + 4);
    }

    uint8_t r[2], g[2], b[2];
    for (int i = 0; i < 2; ++i) {
        uint32_t temp = (colors[i] >> 11) * 255 + 16;
        r[i] = static_cast<uint8_t>((temp / 32 + temp) / 32);
        temp = ((colors[i] & 0x07e0) >> 5) * 255 + 32;
        g[i] = static_cast<uint8_t>((temp / 64 + temp) / 64);
        temp = (colors[i] & 0x001f) * 255 + 16;
        b[i] = static_cast<uint8_t>((temp / 32 + temp) / 32);
    }

    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            const uint8_t alpha = alphas[4 * j + i];

            int colorCodeIdx = 2 * (4 * j + i);
            uint8_t colorCode = (colorCodes >> colorCodeIdx) & 0x03;
            uint32_t color = 0;
            if (hasAlpha || colors[0] > colors[1]) {
                switch (colorCode) {
                case 0:
                    color = packRGBA(r[0], g[0], b[0], alpha);
                    break;
                case 1:
                    color = packRGBA(r[1], g[1], b[1], alpha);
                    break;
                case 2:
                    color = packRGBA((2 * r[0] + r[1]) / 3, (2 * g[0] + g[1]) / 3, (2 * b[0] + b[1]) / 3, alpha);
                    break;
                case 3:
                    color = packRGBA((r[0] + 2 * r[1]) / 3, (g[0] + 2 * g[1]) / 3, (b[0] + 2 * b[1]) / 3, alpha);
                    break;
                }
            } else {
                switch (colorCode) {
                case 0:
                    color = packRGBA(r[0], g[0], b[0], alpha);
                    break;
                case 1:
                    color = packRGBA(r[1], g[1], b[1], alpha);
                    break;
                case 2:
                    color = packRGBA((r[0] + r[1]) / 2, (g[0] + g[1]) / 2, (b[0] + b[1]) / 2, alpha);
                    break;
                case 3:
                    color = packRGBA(0, 0, 0, alpha);
                    break;
                }
            }

            if (x + i < width && y + j < height) {
                outImage[(y + j) * width + (x + i)] = color;
            }
        }
    }
}

void decompressDXT1(uint32_t width,
                    uint32_t height,
                    const uint8_t *blockStorage,
                    uint32_t *outImage) {
    uint32_t blockCountX = (width + 3) / 4;
    uint32_t blockCountY = (height + 3) / 4;
    for (uint32_t j = 0; j < blockCountY; j++) {
        for (uint32_t i = 0; i < blockCountX; i++) {
            decompressDXT15Block(i * 4, j * 4, width, height,
                                 blockStorage + i * 8, false, outImage);
        }
        blockStorage += blockCountX * 8;
    }
}

void decompressDXT5(uint32_t width,
                    uint32_t height,
                    const uint8_t *blockStorage,
                    uint32_t *outImage) {
    uint32_t blockCountX = (width + 3) / 4;
    uint32_t blockCountY = (height + 3) / 4;
    for (uint32_t j = 0; j < blockCountY; j++) {
        for (uint32_t i = 0; i < blockCountX; i++) {
            decompressDXT15Block(i * 4, j * 4, width, height,
                                 blockStorage + i * 16, true, outImage);
        }
        blockStorage += blockCountX * 16;
    }
}

uint64_t sumDXT5Alpha(uint32_t width, uint32_t height, std::span<const uint8_t> blocks) {
    static constexpr size_t kBlockSize = 16;
    uint64_t sum = 0;
    for (uint32_t y = 0; y < height; y += 4) {
        for (uint32_t x = 0; x < width; x += 4) {
            if (blocks.size() < kBlockSize) {
                return sum;
            }
            const auto alphas = getBlockAlphas(blocks.data());
            // Pixels past the image's edge are left out.
            for (uint32_t j = 0; j < std::min(4u, height - y); ++j) {
                for (uint32_t i = 0; i < std::min(4u, width - x); ++i) {
                    sum += alphas[4 * j + i];
                }
            }
            blocks = blocks.subspan(kBlockSize);
        }
    }
    return sum;
}

} // namespace graphics

} // namespace reone
