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

#include "reone/graphics/format/tgareader.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"

namespace reone {

namespace graphics {

// The pixels start after a header of this size, its ID and its colour map.
static constexpr size_t kHeaderSize = 18;

// A cube map's stored faces, in order, are these sides of the cube, counted
// as its layers are from positive X, each turned by this many quarter turns
// as it is set.
static constexpr std::array<int, kNumCubeFaces> kCubeFaceSides {1, 0, 2, 3, 4, 5};
static constexpr std::array<int, kNumCubeFaces> kCubeFaceTurns {3, 1, 0, 2, 2, 0};

// A square face \p side pixels across, turned by \p quarters quarter turns.
static ByteBuffer turnFace(const ByteBuffer &face, int side, int quarters) {
    const int turns = quarters % 4;
    if (turns == 0) {
        return face;
    }
    const size_t pixelSize = face.size() / (static_cast<size_t>(side) * side);
    ByteBuffer turned(face.size());
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            int toX, toY;
            switch (turns) {
            case 1:
                toX = side - 1 - y;
                toY = x;
                break;
            case 2:
                toX = side - 1 - x;
                toY = side - 1 - y;
                break;
            default:
                toX = y;
                toY = side - 1 - x;
                break;
            }
            std::memcpy(&turned[(static_cast<size_t>(toY) * side + toX) * pixelSize],
                        &face[(static_cast<size_t>(y) * side + x) * pixelSize],
                        pixelSize);
        }
    }
    return turned;
}

void TgaReader::load() {
    // A file too short for its header is cut off.
    if (_tga.bytesLeft() < kHeaderSize) {
        throw EndOfStreamException();
    }
    auto idLength = _tga.readByte();

    _tga.skipBytes(1);

    _dataType = static_cast<TGADataType>(_tga.readByte());
    switch (_dataType) {
    case TGADataType::ColorMapped:
    case TGADataType::Grayscale:
    case TGADataType::RGBA:
    case TGADataType::ColorMapped_RLE:
    case TGADataType::RGBA_RLE:
        break;
    default:
        throw ValidationException("Unsupported TGA data type: " + std::to_string(static_cast<int>(_dataType)));
    }

    auto colorMapFirst = _tga.readUint16();
    auto colorMapLength = _tga.readUint16();
    auto colorMapEntryBits = _tga.readByte();

    _tga.skipBytes(4);

    auto width = _tga.readUint16();
    auto height = _tga.readUint16();
    if (width == 0 || height == 0) {
        throw ValidationException("Empty image: " + std::to_string(width) + "x" + std::to_string(height));
    }

    uint8_t bpp = _tga.readByte();
    if ((isRGBA() && bpp != 24 && bpp != 32) || (isGrayscale() && bpp != 8)) {
        throw ValidationException("Unsupported bits per pixel: " + std::to_string(bpp));
    }
    // A colour-mapped image is read with an index of a byte to colours of
    // three or four.
    if (isColorMapped() && (bpp != 8 || (colorMapEntryBits != 24 && colorMapEntryBits != 32))) {
        throw ValidationException("Unsupported colour map: " + std::to_string(bpp) + " bits per index, " + std::to_string(colorMapEntryBits) + " per colour");
    }

    // The pixels are read in the order they are stored, whatever order the
    // descriptor gives.
    _tga.skipBytes(1);

    // A cube map is one its TXI names, its faces stacked in a column.
    bool cubemap = _cube && height / width == kNumCubeFaces;
    if (cubemap) {
        _width = width;
        _height = width;
        _numLayers = kNumCubeFaces;
    } else {
        _width = width;
        _height = height;
        _numLayers = 1;
    }
    _alpha = (isRGBA() && bpp == 32) || (isColorMapped() && colorMapEntryBits == 32);

    _tga.skipBytes(idLength);

    // A colour map comes before the pixels, and is passed over in an image
    // that is not colour-mapped.
    const size_t colorMapSize = static_cast<size_t>(colorMapLength) * ((colorMapEntryBits + 7) / 8);
    if (colorMapSize > _tga.bytesLeft()) {
        throw EndOfStreamException();
    }
    if (isColorMapped()) {
        _colorMap = _tga.readBytes(static_cast<int>(colorMapSize));
        _colorMapFirst = colorMapFirst;
        _colorMapEntrySize = colorMapEntryBits / 8;
    } else {
        _tga.skipBytes(static_cast<int>(colorMapSize));
    }

    loadTexture();
}

// The square \p side pixels across at \p x, \p y of a face \p width pixels
// across, each pixel \p pixelSize bytes.
static ByteBuffer cutFrame(const ByteBuffer &face, int width, size_t pixelSize, int x, int y, int side) {
    const size_t rowSize = static_cast<size_t>(side) * pixelSize;
    ByteBuffer frame(rowSize * side);
    for (int row = 0; row < side; ++row) {
        auto from = face.begin() + static_cast<std::ptrdiff_t>((static_cast<size_t>(y + row) * width + x) * pixelSize);
        std::copy(from, from + static_cast<std::ptrdiff_t>(rowSize), frame.begin() + static_cast<std::ptrdiff_t>(row * rowSize));
    }
    return frame;
}

// A cube map's faces are stored one after another.
void TgaReader::loadTexture() {
    std::vector<Texture::Layer> layers;
    layers.reserve(_numLayers);
    for (int i = 0; i < _numLayers; ++i) {
        if (_memory) {
            // As the header declares the image, whatever the file holds of it.
            _memory->grow(heapBytes(static_cast<uint64_t>(storedPixelSize()) * _width * _height));
        }
        auto pixels = std::make_shared<ByteBuffer>(readPixels(_width, _height));
        if (isColorMapped()) {
            if (_memory) {
                _memory->grow(heapBytes(static_cast<uint64_t>(pixels->size()) * _colorMapEntrySize));
            }
            *pixels = mapColors(*pixels);
        }
        layers.push_back(Texture::Layer {std::move(pixels)});
    }

    PixelFormat format = isGrayscale() ? PixelFormat::R8 : (_alpha ? PixelFormat::BGRA8 : PixelFormat::BGR8);
    if (_numLayers == kNumCubeFaces) {
        loadCubeMap(std::move(layers), format);
        return;
    }
    _texture = std::make_shared<Texture>(_resRef, TextureType::TwoDim, getTextureProperties(_usage));
    _texture->setPixels(_width, _height, format, std::move(layers));
    _texture->setAlphaMeanFromPixels();
}

// Each face of a cube map can hold a grid of frames, each frame a cube map
// of its own: frame n is the nth square of every face, counted across then
// down, cut from the face before the face is set on its side and turned.
// Frames that are not square cannot be faces, and leave the faces whole.
void TgaReader::loadCubeMap(std::vector<Texture::Layer> faces, PixelFormat format) {
    int side = _width;
    int numFrames = 1;
    const int columns = std::max(1, _cubeFrames.x);
    const int rows = std::max(1, _cubeFrames.y);
    if ((columns > 1 || rows > 1) && _width / columns >= 1 && _width / columns == _width / rows) {
        side = _width / columns;
        numFrames = columns * rows;
    }
    const size_t pixelSize = faces.front().pixels->size() / (static_cast<size_t>(_width) * _width);
    std::vector<std::shared_ptr<Texture>> frames;
    frames.reserve(numFrames);
    for (int frame = 0; frame < numFrames; ++frame) {
        if (_memory) {
            // Each side cut from its face, and then turned.
            _memory->grow(2 * kNumCubeFaces * heapBytes(static_cast<uint64_t>(side) * side * pixelSize));
        }
        std::vector<Texture::Layer> sides(kNumCubeFaces);
        for (int i = 0; i < kNumCubeFaces; ++i) {
            const ByteBuffer &face = *faces[i].pixels;
            ByteBuffer pixels = numFrames == 1 ? face : cutFrame(face, _width, pixelSize, (frame % columns) * side, (frame / columns) * side, side);
            sides[kCubeFaceSides[i]] = Texture::Layer {std::make_shared<ByteBuffer>(turnFace(pixels, side, kCubeFaceTurns[i]))};
        }
        // Every frame has the cube map's name, so what is worked out for a
        // cube map by its name, as its lighting is, is worked out once for
        // all its frames.
        auto texture = std::make_shared<Texture>(_resRef, TextureType::CubeMap, getTextureProperties(_usage));
        texture->setPixels(side, side, format, std::move(sides));
        frames.push_back(std::move(texture));
    }
    _texture = frames.front();
    frames.erase(frames.begin());
    _texture->setCubeFrames(std::move(frames));
}

ByteBuffer TgaReader::readPixels(int w, int h) {
    if (isRLE()) {
        return readPixelsRLE(w, h);
    }
    // The pixels' size is worked out wide enough for any size a header
    // gives, and a file too short for it is cut off.
    const uint64_t dataSize = static_cast<uint64_t>(storedPixelSize()) * w * h;
    if (dataSize > _tga.bytesLeft()) {
        throw EndOfStreamException();
    }
    return _tga.readBytes(static_cast<int>(dataSize));
}

// A packet may run on from one face of a cube map into the next, so the
// pixels a packet holds past a face's end begin the next face. A packet that
// runs past the file's end leaves the image cut off.
ByteBuffer TgaReader::readPixelsRLE(int w, int h) {
    const size_t pixelSize = storedPixelSize();
    size_t count = static_cast<size_t>(w) * h;

    // A packet's header and one pixel give at most 128 pixels, so the file
    // bounds what is reserved however large its header says the image is.
    ByteBuffer result;
    const uint64_t reserved = std::min<uint64_t>(static_cast<uint64_t>(count) * pixelSize,
                                                 static_cast<uint64_t>(_tga.bytesLeft()) * 128);
    result.reserve(static_cast<size_t>(std::min<uint64_t>(reserved, result.max_size())));
    while (count > 0) {
        if (_packetLeft == 0) {
            if (_tga.bytesLeft() == 0) {
                throw EndOfStreamException();
            }
            uint8_t code = _tga.readByte();
            _packetLeft = (code & 0x7f) + 1;
            // A packet repeats one pixel, or holds pixels of their own.
            _packetRepeats = (code & 0x80) != 0;
            if (_packetRepeats) {
                if (pixelSize > _tga.bytesLeft()) {
                    throw EndOfStreamException();
                }
                for (size_t i = 0; i < pixelSize; ++i) {
                    _packetPixel[i] = _tga.readByte();
                }
            }
        }
        const size_t length = std::min(_packetLeft, count);
        count -= length;
        _packetLeft -= length;
        if (_packetRepeats) {
            for (size_t i = 0; i < length; ++i) {
                result.insert(result.end(), _packetPixel, _packetPixel + pixelSize);
            }
        } else {
            if (length * pixelSize > _tga.bytesLeft()) {
                throw EndOfStreamException();
            }
            for (size_t i = 0; i < length * pixelSize; ++i) {
                result.push_back(_tga.readByte());
            }
        }
    }

    return result;
}

// An index outside the colour map leaves the image unreadable.
ByteBuffer TgaReader::mapColors(const ByteBuffer &indices) const {
    const int numColors = static_cast<int>(_colorMap.size()) / _colorMapEntrySize;
    ByteBuffer colors;
    colors.reserve(indices.size() * _colorMapEntrySize);
    for (char index : indices) {
        const int entry = static_cast<uint8_t>(index) - _colorMapFirst;
        if (entry < 0 || entry >= numColors) {
            throw ValidationException("Colour index out of the colour map: " + std::to_string(static_cast<uint8_t>(index)));
        }
        auto color = _colorMap.begin() + static_cast<std::ptrdiff_t>(entry) * _colorMapEntrySize;
        colors.insert(colors.end(), color, color + _colorMapEntrySize);
    }
    return colors;
}

int TgaReader::storedPixelSize() const {
    if (isColorMapped() || isGrayscale()) {
        return 1;
    }
    return _alpha ? 4 : 3;
}

bool TgaReader::isGrayscale() const {
    return _dataType == TGADataType::Grayscale;
}

bool TgaReader::isRGBA() const {
    return _dataType == TGADataType::RGBA || _dataType == TGADataType::RGBA_RLE;
}

bool TgaReader::isColorMapped() const {
    return _dataType == TGADataType::ColorMapped || _dataType == TGADataType::ColorMapped_RLE;
}

bool TgaReader::isRLE() const {
    return _dataType == TGADataType::RGBA_RLE || _dataType == TGADataType::ColorMapped_RLE;
}

} // namespace graphics

} // namespace reone
