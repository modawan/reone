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

#include "reone/graphics/cursor.h"

#include <cstring>

#include "SDL3/SDL.h"

#include "reone/graphics/context.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"

namespace reone {

namespace graphics {

Cursor::~Cursor() {
    releaseSystemCursors();
}

void Cursor::releaseSystemCursors() {
    for (SDL_Cursor **cursor : {&_systemUp, &_systemDown}) {
        if (*cursor) {
            SDL_DestroyCursor(*cursor);
            *cursor = nullptr;
        }
    }
    _systemShown = false;
}

/** The largest side of a system cursor's image, in pixels; a larger pointer is drawn instead. */
static constexpr float kMaxSystemCursorSide = 256.0f;

// The texture's image, \p scale window units per pixel, with a copy
// \p density times as large. The texture's first row is the image's bottom.
static SDL_Cursor *newSystemCursor(Context &context, Texture &texture, glm::vec2 scale, float density) {
    const int width = texture.width();
    const int height = texture.height();
    if (!texture.is2D() || width <= 0 || height <= 0) {
        return nullptr;
    }
    // No image is made larger than a system cursor sensibly is, nor of a
    // size that is not a number.
    const float largest = std::max(1.0f, density);
    if (!(width * scale.x * largest <= kMaxSystemCursorSide && height * scale.y * largest <= kMaxSystemCursorSide)) {
        return nullptr;
    }
    std::vector<uint8_t> pixels(4 * static_cast<size_t>(width) * height);
    context.bindTexture(texture);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    SDL_Surface *image = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    if (!image) {
        return nullptr;
    }
    const size_t rowSize = 4 * static_cast<size_t>(width);
    for (int y = 0; y < height; ++y) {
        std::memcpy(static_cast<uint8_t *>(image->pixels) + static_cast<size_t>(y) * image->pitch,
                    pixels.data() + (height - 1 - y) * rowSize,
                    rowSize);
    }
    auto scaled = [&image, width, height, &scale](float factor) {
        return SDL_ScaleSurface(image,
                                std::max(1, static_cast<int>(std::lround(width * scale.x * factor))),
                                std::max(1, static_cast<int>(std::lround(height * scale.y * factor))),
                                SDL_SCALEMODE_LINEAR);
    };
    SDL_Cursor *cursor = nullptr;
    if (SDL_Surface *base = scaled(1.0f)) {
        if (density > 1.0f) {
            if (SDL_Surface *dense = scaled(density)) {
                SDL_AddSurfaceAlternateImage(base, dense);
                SDL_DestroySurface(dense);
            }
        }
        cursor = SDL_CreateColorCursor(base, 0, 0);
        SDL_DestroySurface(base);
    }
    SDL_DestroySurface(image);
    return cursor;
}

bool Cursor::showAsSystemCursor(glm::vec2 scale, float density) {
    // The cursors are made again only at another scale or density, so a
    // cursor the system cannot show is not tried again every frame.
    if (scale != _systemScale || density != _systemDensity) {
        releaseSystemCursors();
        _systemScale = scale;
        _systemDensity = density;
        _systemUp = newSystemCursor(_context, *_up, scale, density);
        _systemDown = newSystemCursor(_context, *_down, scale, density);
        if (!_systemUp || !_systemDown) {
            releaseSystemCursors();
        }
    }
    if (!_systemUp) {
        return false;
    }
    _systemShown = true;
    selectSystemCursor();
    return true;
}

void Cursor::selectSystemCursor() {
    SDL_Cursor *cursor = _pressed ? _systemDown : _systemUp;
    if (cursor && SDL_GetCursor() != cursor) {
        SDL_SetCursor(cursor);
    }
}

void Cursor::setPressed(bool pressed) {
    _pressed = pressed;
    if (_systemShown) {
        selectSystemCursor();
    }
}

void showDefaultSystemCursor() {
    SDL_Cursor *cursor = SDL_GetDefaultCursor();
    if (cursor && SDL_GetCursor() != cursor) {
        SDL_SetCursor(cursor);
    }
}

void Cursor::render(float scale) {
    std::shared_ptr<Texture> texture(_pressed ? _down : _up);
    _context.bindTexture(*texture);

    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(static_cast<float>(_position.x), static_cast<float>(_position.y), 0.0f));
    transform = glm::scale(transform, glm::vec3(texture->width() * scale, texture->height() * scale, 1.0f));

    _uniforms.setLocals([this, transform](auto &locals) {
        locals.reset();
        locals.model = std::move(transform);
    });
    _context.useProgram(_shaderRegistry.get(ShaderProgramId::mvpIcon));
    _context.withBlendMode(BlendMode::Normal, [this]() {
        _meshRegistry.get(MeshName::quad).draw(_statistic);
    });
}

} // namespace graphics

} // namespace reone
