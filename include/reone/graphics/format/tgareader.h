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

#include "reone/system/binaryreader.h"
#include "reone/system/memorybudget.h"
#include "reone/system/stream/input.h"

#include "../texture.h"
#include "../types.h"

namespace reone {

namespace graphics {

class TgaReader : boost::noncopyable {
public:
    /**
     * \p cube is whether the texture's TXI names it a cube map, whose six
     * faces the image holds one under another. \p cubeFrames is the grid of
     * frames, across and down, that each of a cube map's faces holds. With
     * \p memory, the pixels are held against it from before they are
     * allocated, as the file declares them.
     */
    TgaReader(IInputStream &tga, std::string resRef, TextureUsage usage, bool cube = false, glm::ivec2 cubeFrames = glm::ivec2(1), MemoryReservation *memory = nullptr) :
        _tga(BinaryReader(tga)),
        _resRef(std::move(resRef)),
        _usage(usage),
        _cube(cube),
        _cubeFrames(cubeFrames),
        _memory(memory) {
    }

    void load();

    std::shared_ptr<Texture> texture() const { return _texture; }

private:
    BinaryReader _tga;
    std::string _resRef;
    TextureUsage _usage;
    bool _cube;
    glm::ivec2 _cubeFrames;
    MemoryReservation *_memory;

    TGADataType _dataType {TGADataType::RGBA};
    int _width {0};
    int _height {0};
    int _numLayers {0};
    bool _alpha {false};
    /** A colour-mapped image's colours, each entry as its pixels are. */
    ByteBuffer _colorMap;
    int _colorMapFirst {0};
    int _colorMapEntrySize {0};
    /**
     * The packet a compressed image is in: the pixels it has left, whether
     * it repeats one pixel, and that pixel.
     */
    size_t _packetLeft {0};
    bool _packetRepeats {false};
    uint8_t _packetPixel[4] {};

    std::shared_ptr<Texture> _texture;

    void loadTexture();
    /** Makes a cube map, or one that cycles through frames, of its six faces. */
    void loadCubeMap(std::vector<Texture::Layer> faces, PixelFormat format);

    ByteBuffer readPixels(int w, int h);
    ByteBuffer readPixelsRLE(int w, int h);
    /** A colour-mapped image's indices replaced by the colours they name. */
    ByteBuffer mapColors(const ByteBuffer &indices) const;
    /** The bytes a pixel is stored in. */
    int storedPixelSize() const;

    bool isRGBA() const;
    bool isGrayscale() const;
    bool isColorMapped() const;
    bool isRLE() const;
};

} // namespace graphics

} // namespace reone
