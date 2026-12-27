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

#include "controllerpictures.h"

#include <algorithm>

#include "controllerimage.h"

#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/system/logutil.h"

using namespace reone::graphics;

namespace reone {

static constexpr char kArtFilename[] = "controllerimage-standard.bin";
static constexpr int kBytesPerPixel = 4;

static std::optional<SDL_GamepadAxis> axisOfKey(input::KeyCode key) {
    switch (key) {
    case input::KeyCode::GamepadLeftTrigger:
        return SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
    case input::KeyCode::GamepadRightTrigger:
        return SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    case input::KeyCode::GamepadLeftStickLeft:
    case input::KeyCode::GamepadLeftStickRight:
        return SDL_GAMEPAD_AXIS_LEFTX;
    case input::KeyCode::GamepadLeftStickUp:
    case input::KeyCode::GamepadLeftStickDown:
        return SDL_GAMEPAD_AXIS_LEFTY;
    case input::KeyCode::GamepadRightStickUp:
    case input::KeyCode::GamepadRightStickDown:
        return SDL_GAMEPAD_AXIS_RIGHTY;
    default:
        return std::nullopt;
    }
}

// The keys of the buttons are in the order of SDL's buttons.
static std::optional<SDL_GamepadButton> buttonOfKey(input::KeyCode key) {
    if (key < input::KeyCode::GamepadSouth || key > input::KeyCode::GamepadDPadRight) {
        return std::nullopt;
    }
    return static_cast<SDL_GamepadButton>(static_cast<int>(key) - static_cast<int>(input::KeyCode::GamepadSouth));
}

static SDL_Surface *drawKey(ControllerImage_Device *device, input::KeyCode key, int side) {
    if (auto axis = axisOfKey(key)) {
        return ControllerImage_CreateSurfaceForAxis(device, *axis, side);
    }
    if (auto button = buttonOfKey(key)) {
        return ControllerImage_CreateSurfaceForButton(device, *button, side);
    }
    return nullptr;
}

ControllerPictures::~ControllerPictures() {
    forgetGamepad();
    if (_loaded) {
        ControllerImage_Quit();
    }
}

// The art is beside the engine, or else in the current directory.
static std::string artPath() {
    const char *engineDirectory = SDL_GetBasePath();
    const std::string path = std::string(engineDirectory ? engineDirectory : "") + kArtFilename;
    return SDL_GetPathInfo(path.c_str(), nullptr) ? path : kArtFilename;
}

bool ControllerPictures::load() {
    if (!_loaded) {
        _loaded = ControllerImage_Init() && ControllerImage_AddDataFromFile(artPath().c_str());
        if (!*_loaded) {
            warn("Pictures of controller buttons unavailable: " + std::string(SDL_GetError()));
        }
    }
    return *_loaded;
}

void ControllerPictures::forgetGamepad() {
    _drawn.clear();
    ControllerImage_DestroyDevice(_device);
    _device = nullptr;
    _gamepad.reset();
}

void ControllerPictures::setGamepad(SDL_JoystickID gamepad) {
    if (_gamepad == gamepad || !load()) {
        return;
    }
    forgetGamepad();
    _gamepad = gamepad;
    _device = ControllerImage_CreateGamepadDeviceByInstance(gamepad);
}

std::shared_ptr<Texture> ControllerPictures::get(input::KeyCode button, const glm::ivec2 &size) {
    const int side = std::min(size.x, size.y);
    if (!_device || side <= 0) {
        return nullptr;
    }
    const std::tuple<input::KeyCode, int, int> key {button, size.x, size.y};
    const auto [drawn, added] = _drawn.try_emplace(key);
    if (!added) {
        return drawn->second;
    }
    SDL_Surface *surface = drawKey(_device, button, side);
    if (!surface) {
        return nullptr;
    }
    // The picture is square and its first row the top one; a texture's first
    // row is the bottom one.
    auto pixels = std::make_shared<ByteBuffer>(static_cast<size_t>(kBytesPerPixel) * size.x * size.y);
    const int left = (size.x - side) / 2;
    const int top = (size.y - side) / 2;
    const auto *from = static_cast<const char *>(surface->pixels);
    for (int row = 0; row < side; ++row) {
        const size_t to = static_cast<size_t>(kBytesPerPixel) * (static_cast<size_t>(size.y - 1 - top - row) * size.x + left);
        const auto *start = from + static_cast<size_t>(row) * surface->pitch;
        std::copy(start, start + static_cast<size_t>(kBytesPerPixel) * side, pixels->begin() + static_cast<std::ptrdiff_t>(to));
    }
    SDL_DestroySurface(surface);

    auto texture = std::make_shared<Texture>("controller_button", TextureType::TwoDim, getTextureProperties(TextureUsage::GUI));
    texture->setPixels(size.x, size.y, PixelFormat::RGBA8, Texture::Layer {std::move(pixels)});
    texture->init();
    drawn->second = texture;
    return texture;
}

} // namespace reone
