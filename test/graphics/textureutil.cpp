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

#include "reone/graphics/textureutil.h"

#include "../fixtures/graphics.h"

using namespace reone;
using namespace reone::graphics;

TEST(CopyFillingHiddenColor, gives_a_hidden_pixel_the_colour_beside_it_in_rgba) {
    // A red pixel, then a green one that is clear, in either order of colours.
    const ByteBuffer rgba {'\xc8', 0, 0, '\x50', 0, '\xff', 0, 0};
    const ByteBuffer bgra {0, 0, '\xc8', '\x50', 0, '\xff', 0, 0};
    for (const auto &[format, pixels] : {std::pair(PixelFormat::RGBA8, rgba), std::pair(PixelFormat::BGRA8, bgra)}) {
        const auto texture = makeTexture(2, 1, format, pixels);

        const auto copy = copyFillingHiddenColor(*texture, Texture::Properties());

        ASSERT_TRUE(copy);
        EXPECT_EQ(PixelFormat::RGBA8, copy->pixelFormat());
        const ByteBuffer expected {'\xc8', 0, 0, '\x50', '\xc8', 0, 0, 0};
        EXPECT_EQ(expected, *copy->layers().front().pixels);
        EXPECT_EQ(pixels, *texture->layers().front().pixels) << "the texture itself stays as it was";
    }
}

TEST(CopyFillingHiddenColor, has_nothing_to_copy_without_alpha) {
    const auto texture = makeTexture(1, 1, PixelFormat::RGB8, ByteBuffer(3, '\0'));

    EXPECT_FALSE(copyFillingHiddenColor(*texture, Texture::Properties()));
}
