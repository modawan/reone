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
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "texture.h"

namespace reone {

namespace graphics {

void convertGridTextureToArray(Texture &texture, int numX, int numY);

/** Makes a texture of frames one image, its first frame. */
void keepFirstFrame(Texture &texture);

/**
 * Unpacks the DXT1 or DXT5 \p layer of a \p width by \p height image into
 * RGB8 or RGBA8 pixels, the format of which it stores in \p dstFormat.
 */
void decompressLayer(int width, int height, Texture::Layer &layer, PixelFormat srcFormat, PixelFormat &dstFormat);

/**
 * The frame a cycling texture shows \p time seconds into its clock: its
 * frames in turn, each for one beat of its rate, over and over. Any other
 * texture, and a cycling one with no frames or no rate above zero, shows its
 * first frame.
 */
int getCycleFrame(const Texture &texture, double time);

/**
 * The size of the image \p texture was loaded from. A grid of frames is kept
 * as one frame per layer, but its image is the whole grid.
 */
glm::ivec2 getImageSize(const Texture &texture);

Texture::Properties getTextureProperties(TextureUsage usage);

/**
 * The four bytes, red to alpha, that a texel of random noise takes from the
 * random number \p value, 0 to 255. A channel is the whole part of the
 * number times the channel's scale (when above 0) plus the whole part of its
 * translation times 255 (when above 0), kept as one byte, so that a sum past
 * 255 wraps round. A channel past the end of the TXI's lists is scaled by 1
 * and translated by 0.
 */
std::array<uint8_t, 4> getRandomNoiseTexel(const Texture::Features &features, int value);

/**
 * A texture of random noise as its TXI describes it, for one that ships no
 * image: RGBA8, of the size the TXI gives, repeating and filtered linearly
 * without mipmaps, filled as renewRandomNoiseTexture fills it. Null when the
 * TXI gives no size from 1 to 1024 across and down. Not yet initialized.
 */
std::shared_ptr<Texture> newRandomNoiseTexture(const std::string &name, const Texture::Features &features);

/**
 * Gives every texel of the random noise \p texture a new random number's
 * colour, and sends the pixels to the GPU when \p upload is set, in which
 * case the texture must be bound. Numbers come from \p source, 0 to 255, or
 * from a generator of the noise's own, apart from the game's, when none is
 * given.
 */
void renewRandomNoiseTexture(Texture &texture, bool upload, const std::function<int()> &source = nullptr);

/**
 * A copy of the 2D \p texture's image in RGBA8, with \p properties, in which
 * every fully transparent pixel takes the colour of the nearest visible
 * pixels, so that the image filtered shows no colour its transparency hides.
 * Null when the texture is not 2D or has no alpha or no pixels to copy. The
 * copy is not yet initialized.
 */
std::shared_ptr<Texture> copyFillingHiddenColor(const Texture &texture, Texture::Properties properties);

inline bool isCompressed(PixelFormat format) {
    return format == PixelFormat::DXT1 || format == PixelFormat::DXT5;
}

inline bool hasAlphaChannel(PixelFormat format) {
    switch (format) {
    case PixelFormat::RGBA8:
    case PixelFormat::RGBA16F:
    case PixelFormat::BGRA8:
    case PixelFormat::DXT5:
        return true;
    default:
        return false;
    }
}

} // namespace graphics

} // namespace reone
