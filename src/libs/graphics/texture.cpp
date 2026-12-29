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

#include "reone/graphics/texture.h"

#include <algorithm>

#include "reone/graphics/dxtutil.h"
#include "reone/graphics/pixelutil.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/system/exception/notimplemented.h"
#include "reone/system/threadutil.h"

namespace reone {

namespace graphics {

static bool isMipmapFilter(Texture::Filtering filter) {
    switch (filter) {
    case Texture::Filtering::NearestMipmapNearest:
    case Texture::Filtering::LinearMipmapNearest:
    case Texture::Filtering::NearestMipmapLinear:
    case Texture::Filtering::LinearMipmapLinear:
        return true;
    default:
        return false;
    }
}

static uint32_t getPixelFormatGL(PixelFormat format) {
    switch (format) {
    case PixelFormat::R8:
    case PixelFormat::R16F:
        return GL_RED;
    case PixelFormat::RG8:
    case PixelFormat::RG16F:
        return GL_RG;
    case PixelFormat::RGB8:
    case PixelFormat::RGB16F:
        return GL_RGB;
    case PixelFormat::RGBA8:
    case PixelFormat::RGBA16F:
    case PixelFormat::DXT1:
    case PixelFormat::DXT5:
        return GL_RGBA;
    case PixelFormat::BGR8:
        return GL_BGR;
    case PixelFormat::BGRA8:
        return GL_BGRA;
    case PixelFormat::Depth24:
    case PixelFormat::Depth32F:
        return GL_DEPTH_COMPONENT;
    case PixelFormat::Depth32FStencil8:
        return GL_DEPTH_STENCIL;
    default:
        throw std::invalid_argument("Invalid pixel format: " + std::to_string(static_cast<int>(format)));
    }
}

static uint32_t getPixelTypeGL(PixelFormat format) {
    switch (format) {
    case PixelFormat::R8:
    case PixelFormat::RG8:
    case PixelFormat::RGB8:
    case PixelFormat::RGBA8:
    case PixelFormat::BGR8:
    case PixelFormat::BGRA8:
        return GL_UNSIGNED_BYTE;
    case PixelFormat::Depth24:
        return GL_UNSIGNED_INT;
    case PixelFormat::R16F:
    case PixelFormat::RG16F:
    case PixelFormat::RGB16F:
    case PixelFormat::RGBA16F:
    case PixelFormat::Depth32F:
        return GL_FLOAT;
    case PixelFormat::Depth32FStencil8:
        return GL_FLOAT_32_UNSIGNED_INT_24_8_REV;
    default:
        throw std::invalid_argument("Invalid pixel format: " + std::to_string(static_cast<int>(format)));
    }
}

static uint32_t getFilterGL(Texture::Filtering filter) {
    switch (filter) {
    case Texture::Filtering::Nearest:
        return GL_NEAREST;
    case Texture::Filtering::NearestMipmapNearest:
        return GL_NEAREST_MIPMAP_NEAREST;
    case Texture::Filtering::LinearMipmapNearest:
        return GL_LINEAR_MIPMAP_NEAREST;
    case Texture::Filtering::NearestMipmapLinear:
        return GL_NEAREST_MIPMAP_LINEAR;
    case Texture::Filtering::LinearMipmapLinear:
        return GL_LINEAR_MIPMAP_LINEAR;
    case Texture::Filtering::Linear:
    default:
        return GL_LINEAR;
    }
}

int Texture::imageFeatureMask() const {
    return _features.blending == Blending::PunchThrough ? UniformsFeatureFlags::punchthrough : 0;
}

void Texture::init() {
    if (_inited) {
        return;
    }
    checkMainThread();

    glGenTextures(1, &_nameGL);
    glBindTexture(getTargetGL(), _nameGL);
    configure();
    refresh();

    _inited = true;
    for (auto &frame : _cubeFrames) {
        frame->init();
    }
}

void Texture::setAnisotropy(float anisotropy) {
    _properties.anisotropy = anisotropy;
    for (auto &frame : _cubeFrames) {
        frame->setAnisotropy(anisotropy);
    }
}

Texture &Texture::cubeFrame(int index) {
    if (index <= 0 || index > static_cast<int>(_cubeFrames.size())) {
        return *this;
    }
    return *_cubeFrames[index - 1];
}

void Texture::deinit() {
    if (!_inited) {
        return;
    }
    checkMainThread();
    glDeleteTextures(1, &_nameGL);
    _inited = false;
}

void Texture::bind() {
    glBindTexture(getTargetGL(), _nameGL);
}

void Texture::unbind() {
    glBindTexture(getTargetGL(), 0);
}

void Texture::configure() {
    if (isCubeMap() || isCubeMapArray()) {
        configureCubeMap();
    } else if (is2D() || is2DArray()) {
        configure2D();
    } else {
        throw NotImplementedException("Unsupported texture type: " + std::to_string(static_cast<int>(_type)));
    }
}

void Texture::configure2D() {
    auto target = getTargetGL();
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, getFilterGL(_properties.minFilter));
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, getFilterGL(_properties.magFilter));

    switch (_properties.wrap) {
    case Wrapping::ClampToBorder:
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        glTexParameterfv(target, GL_TEXTURE_BORDER_COLOR, &_properties.borderColor[0]);
        break;
    case Wrapping::ClampToEdge:
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        break;
    case Wrapping::Repeat:
    default:
        // Wrap is GL_REPEAT by default in OpenGL
        break;
    }
}

void Texture::configureCubeMap() {
    auto target = getTargetGL();
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, getFilterGL(_properties.minFilter));
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, getFilterGL(_properties.magFilter));

    switch (_properties.wrap) {
    case Wrapping::ClampToBorder:
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_BORDER);
        glTexParameterfv(target, GL_TEXTURE_BORDER_COLOR, &_properties.borderColor[0]);
        break;
    case Wrapping::ClampToEdge:
        glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        break;
    case Wrapping::Repeat:
    default:
        // Wrap is GL_REPEAT by default in OpenGL
        break;
    }
}

void Texture::refresh() {
    int levels = 1;
    if (isCubeMapArray()) {
        refreshCubeMapArray();
    } else if (isCubeMap()) {
        levels = refreshCubeMap();
    } else if (is2DArray()) {
        refresh2DArray();
    } else if (is2D()) {
        levels = refresh2D();
    } else {
        throw NotImplementedException("Unsupported texture type: " + std::to_string(static_cast<int>(_type)));
    }
    if (isMipmapFilter(_properties.minFilter)) {
        auto target = getTargetGL();
        if (levels > 1) {
            // Sampling stops at the last level the file shipped, so a chain
            // that ends before 1x1 still leaves the texture complete.
            glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, levels - 1);
        } else {
            glGenerateMipmap(target);
        }
        if (_properties.anisotropy > 1.0f) {
            glTexParameterf(target, GL_TEXTURE_MAX_ANISOTROPY_EXT, _properties.anisotropy);
        }
    }
}

int Texture::refresh2D() {
    return uploadLayer(GL_TEXTURE_2D, _layers.empty() ? nullptr : &_layers.front());
}

void Texture::refresh2DArray() {
    int numLayers = static_cast<int>(_layers.size());
    glTexImage3D(
        GL_TEXTURE_2D_ARRAY,
        0,
        getInternalPixelFormatGL(_pixelFormat),
        _width, _height, numLayers,
        0,
        getPixelFormatGL(_pixelFormat),
        getPixelTypeGL(_pixelFormat),
        nullptr);
    for (size_t i = 0; i < numLayers; ++i) {
        const auto &layer = _layers[i];
        if (!layer.pixels || layer.pixels->empty()) {
            continue;
        }
        glTexSubImage3D(
            GL_TEXTURE_2D_ARRAY,
            0,
            0, 0, i,
            _width, _height, 1,
            getPixelFormatGL(_pixelFormat),
            getPixelTypeGL(_pixelFormat),
            layer.pixels->data());
    }
}

int Texture::refreshCubeMap() {
    int levels = 0;
    for (int i = 0; i < kNumCubeFaces; ++i) {
        const Layer *layer = _layers.size() > i ? &_layers[i] : nullptr;
        int faceLevels = uploadLayer(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, layer);
        levels = i == 0 ? faceLevels : std::min(levels, faceLevels);
    }
    return levels;
}

int Texture::uploadLayer(uint32_t target, const Layer *layer) {
    const ByteBuffer *base = layer ? layer->pixels.get() : nullptr;
    uploadLevel(target, 0, _width, _height, base);
    int level = 1;
    if (layer) {
        for (const auto &mip : layer->mips) {
            uploadLevel(target, level, std::max(1, _width >> level), std::max(1, _height >> level), mip.get());
            ++level;
        }
    }
    return level;
}

void Texture::uploadLevel(uint32_t target, int level, int width, int height, const ByteBuffer *pixels) {
    const void *pixelsData = pixels ? pixels->data() : nullptr;
    size_t pixelsSize = pixels ? pixels->size() : 0;
    switch (_pixelFormat) {
    case PixelFormat::DXT1:
    case PixelFormat::DXT5:
        glCompressedTexImage2D(
            target,
            level,
            getInternalPixelFormatGL(_pixelFormat),
            width, height,
            0,
            pixelsSize, pixelsData);
        break;
    default:
        glTexImage2D(
            target,
            level,
            getInternalPixelFormatGL(_pixelFormat),
            width, height,
            0,
            getPixelFormatGL(_pixelFormat),
            getPixelTypeGL(_pixelFormat),
            pixelsData);
        break;
    }
}

void Texture::refreshCubeMapArray() {
    // TODO: fill with pixel data
    int numLayers = static_cast<int>(_layers.size());
    glTexImage3D(
        GL_TEXTURE_CUBE_MAP_ARRAY,
        0,
        getInternalPixelFormatGL(_pixelFormat),
        _width, _height, numLayers,
        0,
        getPixelFormatGL(_pixelFormat),
        getPixelTypeGL(_pixelFormat),
        nullptr);
}

void Texture::clear(int w, int h, PixelFormat format, int numLayers, bool refresh) {
    _width = w;
    _height = h;
    _pixelFormat = format;

    _layers.clear();
    _layers.resize(numLayers);

    if (refresh) {
        this->refresh();
    }
}

void Texture::setAlphaMeanFromPixels() {
    const size_t numPixels = static_cast<size_t>(_width) * static_cast<size_t>(_height);
    size_t count = 0;
    uint64_t sum = 0;
    for (const auto &layer : _layers) {
        if (!layer.pixels) {
            continue;
        }
        const auto &pixels = *layer.pixels;
        if (_pixelFormat == PixelFormat::DXT5) {
            sum += sumDXT5Alpha(_width, _height, {reinterpret_cast<const uint8_t *>(pixels.data()), pixels.size()});
            count += numPixels;
        } else if (_pixelFormat == PixelFormat::RGBA8 || _pixelFormat == PixelFormat::BGRA8) {
            const size_t numStored = std::min(pixels.size() / 4, numPixels);
            for (size_t i = 0; i < numStored; ++i) {
                sum += static_cast<uint8_t>(pixels[4 * i + 3]);
            }
            count += numStored;
        }
    }
    if (count == 0) {
        return;
    }
    _alphaMean = static_cast<float>(sum) / (255.0f * static_cast<float>(count));
}

void Texture::setPixels(int w, int h, PixelFormat format, Layer layer, bool refresh) {
    setPixels(w, h, format, std::vector<Layer> {std::move(layer)}, refresh);
}

void Texture::setPixels(int w, int h, PixelFormat format, std::vector<Layer> layers, bool refresh) {
    if (layers.empty()) {
        throw std::invalid_argument("layers is empty");
    }
    _width = w;
    _height = h;
    _pixelFormat = format;
    _layers = std::move(layers);

    if (refresh) {
        this->refresh();
    }
}

uint32_t Texture::getTargetGL() const {
    if (isCubeMapArray()) {
        return GL_TEXTURE_CUBE_MAP_ARRAY;
    } else if (isCubeMap()) {
        return GL_TEXTURE_CUBE_MAP;
    } else if (is2DArray()) {
        return GL_TEXTURE_2D_ARRAY;
    } else {
        return GL_TEXTURE_2D;
    }
}

void Texture::flushGPUToCPU() {
    if (!is2D()) {
        throw NotImplementedException("Flushing is only supported for 2D textures");
    }
    if (_layers.empty()) {
        _layers.push_back(Texture::Layer());
    }
    auto &layer = _layers.front();
    if (!layer.pixels) {
        layer.pixels = std::make_shared<ByteBuffer>();
    }
    int bpp;
    switch (_pixelFormat) {
    case PixelFormat::R8:
        bpp = 1;
        break;
    case PixelFormat::R16F:
        bpp = 1 * 4;
        break;
    case PixelFormat::RG8:
        bpp = 2 * 1;
        break;
    case PixelFormat::RG16F:
        bpp = 2 * 4;
        break;
    case PixelFormat::RGB8:
    case PixelFormat::BGR8:
        bpp = 3 * 1;
        break;
    case PixelFormat::RGB16F:
        bpp = 3 * 4;
        break;
    case PixelFormat::RGBA8:
    case PixelFormat::BGRA8:
        bpp = 4 * 1;
        break;
    case PixelFormat::RGBA16F:
        bpp = 4 * 4;
        break;
    default:
        throw NotImplementedException(str(boost::format("Flushing texture of pixel format %d not implemented") % static_cast<int>(_pixelFormat)));
    }
    layer.pixels->resize(bpp * _width * _height);

    glGetTexImage(GL_TEXTURE_2D, 0, getPixelFormatGL(_pixelFormat), getPixelTypeGL(_pixelFormat), &(*layer.pixels)[0]);
}

} // namespace graphics

} // namespace reone
