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

#include "reone/graphics/format/tpcreader.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <numeric>

#include "reone/graphics/format/txireader.h"
#include "reone/graphics/textureutil.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"

namespace reone {

namespace graphics {

// The pixels start after a header of this size.
static constexpr size_t kHeaderSize = 128;

void TpcReader::load() {
    // A file too short for its header is cut off.
    if (_tpc.length() < kHeaderSize) {
        throw EndOfStreamException();
    }
    loadHeader();
    if (_width == 0 || _height == 0) {
        throw ValidationException("Empty image: " + std::to_string(_width) + "x" + std::to_string(_height));
    }
    _pixelFormat = getPixelFormat();
    layOutFaces();

    loadLayers();
    loadFeatures();
    // A grid of more than one frame is stored as frames, whether or not a
    // procedure moves through them; a cube map's faces are not frames.
    if (_type != TextureType::CubeMap && (_features.numX > 1 || _features.numY > 1)) {
        loadFrames();
    }
    loadTexture();
}

void TpcReader::loadTxi() {
    // A file too short for its header holds no TXI.
    if (_tpc.length() < kHeaderSize) {
        return;
    }
    loadHeader();
    if (!hasKnownEncoding()) {
        return;
    }
    layOutFaces();
    if (auto offset = getTxiOffset()) {
        _tpc.seek(*offset);
        loadFeatures();
    }
}

// An uncompressed image six times as high as wide holds six faces, each with
// its mip maps, only as a cube map; otherwise it is one image with its mip
// maps. A compressed one holds six faces.
void TpcReader::layOutFaces() {
    if (_numLayers != kNumCubeFaces || _compressed || namesCubeMap()) {
        return;
    }
    _type = TextureType::TwoDim;
    _height = _storedHeight;
    _numLayers = 1;
    int w, h;
    getMipMapSize(0, w, h);
    _dataSize = getMipMapDataSize(w, h);
}

std::optional<size_t> TpcReader::getTxiOffset() const {
    const auto chain = getMipChainSizes();
    const uint64_t layerSize = _dataSize + std::accumulate(chain.begin(), chain.end(), uint64_t {0});
    const uint64_t offset = kHeaderSize + _numLayers * layerSize;
    if (offset >= _tpc.length()) {
        return std::nullopt;
    }
    return static_cast<size_t>(offset);
}

static Texture::Features parseTxi(ByteBuffer &data) {
    auto txi = MemoryInputStream(data);
    auto reader = TxiReader();
    reader.load(txi);
    return reader.features();
}

// The TXI of an image of six faces follows their pixels and mip maps. One
// image of their height can declare mip maps past where its faces' would
// end, which puts its TXI further on; the bytes read here are then its mip
// maps, which name no cube map, and the image is read as one. What is read
// here is not kept as the texture's TXI.
bool TpcReader::namesCubeMap() {
    if (_cube) {
        return *_cube;
    }
    auto offset = getTxiOffset();
    if (!offset) {
        return false;
    }
    _tpc.seek(*offset);
    ByteBuffer txi = _tpc.readBytes(static_cast<int>(_tpc.bytesLeft()));
    return parseTxi(txi).cube;
}

void TpcReader::loadHeader() {
    uint32_t dataSize = _tpc.readUint32();

    // The mean of the alpha of the pixels; a file that gives none holds a value out of range.
    _alphaMean = _tpc.readFloat();

    uint16_t width = _tpc.readUint16();
    uint16_t height = _tpc.readUint16();
    _storedHeight = height;
    _encoding = static_cast<EncodingType>(_tpc.readByte());
    _numMipMaps = _tpc.readByte();

    bool cubemap = width > 0 && height / width == kNumCubeFaces;
    if (cubemap) {
        _type = TextureType::CubeMap;
        _width = width;
        _height = width;
        _numLayers = kNumCubeFaces;
    } else {
        _width = width;
        _height = height;
        _numLayers = 1;
    }

    _compressed = dataSize > 0;
    if (_compressed) {
        _dataSize = dataSize;
    } else if (hasKnownEncoding()) {
        int w, h;
        getMipMapSize(0, w, h);
        _dataSize = getMipMapDataSize(w, h);
    }
}

bool TpcReader::hasKnownEncoding() const {
    switch (_encoding) {
    case EncodingType::Grayscale:
        return !_compressed;
    case EncodingType::RGB:
    case EncodingType::RGBA:
        return true;
    default:
        return false;
    }
}

void TpcReader::loadLayers() {
    _tpc.seek(kHeaderSize);

    _layers.reserve(_numLayers);

    const std::vector<uint64_t> levelSizes = getMipChainSizes();
    for (int i = 0; i < _numLayers; ++i) {
        auto pixels = std::make_shared<ByteBuffer>(readPixels(_dataSize));

        // A few tiny textures declare a chain longer than the file holds, so
        // their levels are skipped and the texture generates its own. The
        // file then ends, so a face after them is cut off.
        const uint64_t chainSize = std::accumulate(levelSizes.begin(), levelSizes.end(), uint64_t {0});
        std::vector<std::shared_ptr<ByteBuffer>> mips;
        if (chainSize <= _tpc.bytesLeft()) {
            for (uint64_t size : levelSizes) {
                mips.push_back(std::make_shared<ByteBuffer>(readPixels(size)));
            }
        } else {
            _tpc.seek(_tpc.length());
        }

        _layers.push_back(Texture::Layer {std::move(pixels), std::move(mips)});
    }
}

void TpcReader::loadFeatures() {
    const size_t txiSize = _tpc.bytesLeft();
    if (txiSize == 0) {
        return;
    }
    _txiData = _tpc.readBytes(static_cast<int>(txiSize));
    _features = parseTxi(_txiData);
}

// A texture with a grid of frames stores them one after another, each with
// its own mip maps down to a pixel, and its data size covers them all.
// Each frame's largest image becomes a layer of its own, unpacked like every
// texture of frames.
void TpcReader::loadFrames() {
    int frameWidth = _width / _features.numX;
    int frameHeight = _height / _features.numY;
    // Frames under a pixel across or down leave the texture one image.
    if (frameWidth < 1 || frameHeight < 1) {
        return;
    }
    uint64_t frameDataSize = 0;
    for (int level = 0; (glm::max(frameWidth, frameHeight) >> level) > 0; ++level) {
        frameDataSize += getMipMapDataSize(glm::max(1, frameWidth >> level), glm::max(1, frameHeight >> level));
    }
    const uint64_t imageSize = getMipMapDataSize(frameWidth, frameHeight);
    PixelFormat storedFormat = _pixelFormat;
    const ByteBuffer &data = *_layers.front().pixels;
    // A file holding fewer frames than its TXI asks for keeps the frames it
    // holds; one holding none stays one image.
    const int framesHeld = data.size() < imageSize ? 0 : 1 + static_cast<int>(std::min<uint64_t>((data.size() - imageSize) / frameDataSize, INT_MAX - 1));
    const int numFrames = static_cast<int>(std::min<int64_t>(static_cast<int64_t>(_features.numX) * _features.numY, framesHeld));
    if (numFrames == 0) {
        return;
    }
    std::vector<Texture::Layer> frames;
    frames.reserve(numFrames);
    for (int i = 0; i < numFrames; ++i) {
        auto image = data.begin() + static_cast<std::ptrdiff_t>(i * frameDataSize);
        if (_memory) {
            _memory->grow(heapBytes(imageSize));
        }
        Texture::Layer frame {std::make_shared<ByteBuffer>(image, image + static_cast<std::ptrdiff_t>(imageSize))};
        // Uncompressed frames are kept as they are stored.
        if (_compressed) {
            decompressLayer(frameWidth, frameHeight, frame, storedFormat, _pixelFormat, _memory);
        }
        frames.push_back(std::move(frame));
    }
    _type = TextureType::TwoDimArray;
    _width = frameWidth;
    _height = frameHeight;
    _numLayers = numFrames;
    _layers = std::move(frames);
}

void TpcReader::loadTexture() {
    _texture = std::make_shared<Texture>(_resRef, _type, getTextureProperties(_usage));
    _texture->setPixels(_width, _height, _pixelFormat, _layers);
    _texture->setFeatures(_features);
    // A mean of 1 can be rounded up, and some tools write it whatever the pixels hold.
    if (_alphaMean >= 0.0f && _alphaMean < 1.0f) {
        _texture->setAlphaMean(_alphaMean);
    } else {
        _texture->setAlphaMeanFromPixels();
    }
}

// The chain ends at a pixel, whatever more levels the header declares.
std::vector<uint64_t> TpcReader::getMipChainSizes() const {
    std::vector<uint64_t> sizes;
    int w = _width;
    int h = _height;
    for (int j = 1; j < _numMipMaps && (w > 1 || h > 1); ++j) {
        w = glm::max(1, w >> 1);
        h = glm::max(1, h >> 1);
        sizes.push_back(getMipMapDataSize(w, h));
    }
    return sizes;
}

void TpcReader::getMipMapSize(int index, int &width, int &height) const {
    width = glm::max(1, _width >> index);
    height = glm::max(1, _height >> index);
}

// A size is worked out wide enough for any a header gives.
uint64_t TpcReader::getMipMapDataSize(int width, int height) const {
    const uint64_t blocks = static_cast<uint64_t>((width + 3) / 4) * static_cast<uint64_t>((height + 3) / 4);
    const uint64_t pixels = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
    if (_compressed) {
        switch (_encoding) {
        case EncodingType::RGB:
            return std::max<uint64_t>(8, blocks * 8);
        case EncodingType::RGBA:
            return std::max<uint64_t>(16, blocks * 16);
        default:
            break;
        }
    } else {
        switch (_encoding) {
        case EncodingType::Grayscale:
            return pixels;
        case EncodingType::RGB:
            return 3 * pixels;
        case EncodingType::RGBA:
            return 4 * pixels;
        }
    }

    throw std::logic_error("Unable to compute TPC mip map size");
}

// Pixels the file does not hold are cut off.
ByteBuffer TpcReader::readPixels(uint64_t size) {
    if (size > _tpc.bytesLeft()) {
        throw EndOfStreamException();
    }
    if (size > static_cast<uint64_t>(INT_MAX)) {
        throw ValidationException("TPC image too large: " + std::to_string(size));
    }
    if (_memory) {
        _memory->grow(heapBytes(size));
    }
    return _tpc.readBytes(static_cast<int>(size));
}

PixelFormat TpcReader::getPixelFormat() const {
    if (!_compressed) {
        switch (_encoding) {
        case EncodingType::Grayscale:
            return PixelFormat::R8;
        case EncodingType::RGB:
            return PixelFormat::RGB8;
        case EncodingType::RGBA:
            return PixelFormat::RGBA8;
        default:
            throw ValidationException("Unsupported uncompressed TPC encoding: " + std::to_string(static_cast<int>(_encoding)));
        }
    } else
        switch (_encoding) {
        case EncodingType::RGB:
            return PixelFormat::DXT1;
        case EncodingType::RGBA:
            return PixelFormat::DXT5;
        default:
            throw ValidationException("Unsupported compressed TPC encoding: " + std::to_string(static_cast<int>(_encoding)));
        }
}

} // namespace graphics

} // namespace reone
