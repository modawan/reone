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

#include "reone/movie/movie.h"

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"

#include <algorithm>
#include <cmath>

using namespace reone::audio;
using namespace reone::graphics;

namespace reone {

namespace movie {

void Movie::init() {
    if (_inited) {
        return;
    }
    if (!_texture && _videoStream) {
        _width = _videoStream->width();
        _height = _videoStream->height();
        _texture = std::make_shared<Texture>(
            "video",
            TextureType::TwoDim,
            getTextureProperties(TextureUsage::Movie));
        _texture->clear(1, 1, PixelFormat::RGB8);
        _texture->init();
    }
    _inited = true;
}

void Movie::deinit() {
    if (!_inited) {
        return;
    }
    if (_audioSource) {
        _audioSource.reset();
    }
    if (_audioStream) {
        _audioStream.reset();
    }
    if (_texture) {
        _texture.reset();
    }
    if (_videoStream) {
        _videoStream.reset();
    }
    _inited = false;
}

// The sound starts with the picture, on the first update, however long the
// movie waited after it was loaded.
void Movie::update(float dt) {
    if (!_videoStream || _finished) {
        return;
    }
    if (!_audioSource && _audioStream) {
        _audioSource = _audioPlayer.play(_audioStream, AudioType::Movie, std::nullopt);
    }
    _time += dt;
    _videoStream->seek(_time);
    if (_videoStream->hasEnded()) {
        _finished = true;
    }
}

// A movie that has not been updated yet has no sound to stop.
void Movie::finish() {
    _finished = true;
    if (_audioSource) {
        _audioSource->stop();
    }
}

void Movie::mute() {
    if (_audioSource) {
        _audioSource->stop();
        _audioSource.reset();
    }
    _audioStream.reset();
}

void Movie::render() {
    if (!_videoStream) {
        return;
    }
    // Other passes bind their own textures between frames, so the movie's
    // is bound every frame, whether or not a new picture came.
    _graphicsSvc.context.bindTexture(*_texture);
    auto &frame = _videoStream->frame();
    if (frame.pixels) {
        _texture->setPixels(_width, _height, PixelFormat::RGB8, Texture::Layer {frame.pixels}, true);
    }
    _graphicsSvc.uniforms.setLocals([](auto &locals) {
        locals.reset();
        locals.uv = glm::mat3x4(
            glm::vec4(1.0f, 0.0f, 0.0f, 0.0f),
            glm::vec4(0.0f, -1.0f, 0.0f, 0.0f),
            glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
    });
    _graphicsSvc.context.useProgram(_graphicsSvc.shaderRegistry.get(ShaderProgramId::ndcTexture));
    const glm::ivec4 &viewport = _graphicsSvc.context.viewport();
    float factor = std::min(
        viewport.z / static_cast<float>(_width),
        viewport.w / static_cast<float>(_height));
    int width = static_cast<int>(std::lround(_width * factor));
    int height = static_cast<int>(std::lround(_height * factor));
    glm::ivec4 movieViewport {
        viewport.x + (viewport.z - width) / 2,
        viewport.y + (viewport.w - height) / 2,
        width,
        height};
    _graphicsSvc.context.withViewport(movieViewport, [this]() {
        _graphicsSvc.meshRegistry.get(MeshName::quadNDC).draw(_graphicsSvc.statistic);
    });
}

} // namespace movie

} // namespace reone
