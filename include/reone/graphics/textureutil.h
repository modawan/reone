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

#include "reone/system/memorybudget.h"

#include "modelnode.h"
#include "texture.h"

namespace reone {

namespace graphics {

/**
 * Calls \p visit with the name of each texture \p mesh names to be drawn
 * with, and the use it is drawn for. What makes a mesh's material and what
 * loads its textures ahead of that both ask here, so that they cannot come
 * to differ. The one drawn as MainTex names more: see visitCompanionTextures.
 */
template <class Visit>
void visitMeshTextures(const ModelNode::TriangleMesh &mesh, const Visit &visit) {
    if (!mesh.diffuseMap.empty()) {
        visit(mesh.diffuseMap, TextureUsage::MainTex);
    }
    if (!mesh.lightmap.empty()) {
        visit(mesh.lightmap, TextureUsage::Lightmap);
    }
    if (!mesh.bumpmap.empty()) {
        visit(mesh.bumpmap, TextureUsage::BumpMap);
    }
}

/**
 * Calls \p visit with the name of each texture that a mesh's main texture,
 * by its \p features, names for the mesh to be drawn with as well, and the
 * use it is drawn for. An environment map named as one comes before one
 * named for a bumpy shine.
 */
template <class Visit>
void visitCompanionTextures(const Texture::Features &features, const Visit &visit) {
    if (!features.envmapTexture.empty()) {
        visit(features.envmapTexture, TextureUsage::EnvironmentMap);
    } else if (!features.bumpyShinyTexture.empty()) {
        visit(features.bumpyShinyTexture, TextureUsage::EnvironmentMap);
    }
    if (!features.bumpmapTexture.empty()) {
        visit(features.bumpmapTexture, TextureUsage::BumpMap);
    }
}

/**
 * Makes a texture of one image that holds a grid of frames a texture of
 * those frames. With \p memory, what is about to be allocated for it is held
 * against it first.
 */
void convertGridTextureToArray(Texture &texture, int numX, int numY, MemoryReservation *memory = nullptr);

/** Makes a texture of frames one image, its first frame. */
void keepFirstFrame(Texture &texture);

/**
 * Unpacks the DXT1 or DXT5 \p layer of a \p width by \p height image into
 * RGB8 or RGBA8 pixels, the format of which it stores in \p dstFormat. With
 * \p memory, what is about to be allocated for it is held against it first.
 */
void decompressLayer(int width, int height, Texture::Layer &layer, PixelFormat srcFormat, PixelFormat &dstFormat, MemoryReservation *memory = nullptr);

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
 * The image of the 2D \p texture at four bytes a pixel, alpha last, unpacked
 * where it is compressed. Stores the format of the pixels in \p format. Null
 * when the texture is not 2D or has no alpha or no pixels.
 */
std::shared_ptr<const ByteBuffer> getPixelsWithAlpha(const Texture &texture, PixelFormat &format);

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
