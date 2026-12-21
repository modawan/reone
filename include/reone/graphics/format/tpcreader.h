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

namespace reone {

namespace graphics {

class TpcReader : boost::noncopyable {
public:
    /**
     * \p cube is whether a TXI found for the texture names it a cube map;
     * without one, the TXI in the TPC says. With \p memory, the pixels are
     * held against it from before they are allocated, as the file declares
     * them.
     */
    TpcReader(IInputStream &tpc, std::string resRef, TextureUsage usage, std::optional<bool> cube = std::nullopt, MemoryReservation *memory = nullptr) :
        _tpc(BinaryReader(tpc)),
        _resRef(std::move(resRef)),
        _usage(usage),
        _cube(cube),
        _memory(memory) {
    }

    void load();
    /**
     * Reads only the TXI that follows the texture's pixels, without reading
     * them; none for an encoding the reader does not know, or a file too
     * short for its header.
     */
    void loadTxi();

    std::shared_ptr<Texture> texture() const { return _texture; }
    const ByteBuffer &txiData() const { return _txiData; }
    const Texture::Features &features() const { return _features; }

private:
    enum class EncodingType {
        Grayscale = 1,
        RGB = 2,
        RGBA = 4
    };

    BinaryReader _tpc;
    std::string _resRef;
    TextureUsage _usage;
    std::optional<bool> _cube;
    MemoryReservation *_memory;

    uint64_t _dataSize {0};
    uint16_t _width {0};
    uint16_t _height {0};
    /** The height the header gives, of every face together. */
    uint16_t _storedHeight {0};
    EncodingType _encoding {EncodingType::Grayscale};
    bool _compressed {false};
    int _numLayers {0};
    uint8_t _numMipMaps {0};
    TextureType _type {TextureType::TwoDim};
    PixelFormat _pixelFormat {PixelFormat::R8};

    std::vector<Texture::Layer> _layers;
    Texture::Features _features;
    float _alphaMean {-1.0f};

    std::shared_ptr<Texture> _texture;
    ByteBuffer _txiData;

    void loadHeader();
    bool hasKnownEncoding() const;
    /** Lays an image six times as high as wide out as six faces or as one. */
    void layOutFaces();
    /** Where the TXI follows every layer's pixels and mip maps; none at or past the file's end. */
    std::optional<size_t> getTxiOffset() const;
    /** Whether the texture's TXI, found for it or in the TPC, names a cube map. */
    bool namesCubeMap();
    void loadLayers();
    void loadFeatures();
    /** Makes each frame of a texture with a grid of frames a layer of its own. */
    void loadFrames();

    void loadTexture();

    /**
     * The data sizes of a layer's mip maps after its largest image, in the
     * order they are stored, down to a pixel at most.
     */
    std::vector<uint64_t> getMipChainSizes() const;
    void getMipMapSize(int index, int &width, int &height) const;
    uint64_t getMipMapDataSize(int width, int height) const;
    /**
     * The next \p size bytes of pixels: EndOfStreamException for more than
     * the file holds.
     */
    ByteBuffer readPixels(uint64_t size);

    PixelFormat getPixelFormat() const;
};

} // namespace graphics

} // namespace reone
