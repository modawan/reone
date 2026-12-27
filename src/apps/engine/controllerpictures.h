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

#include <map>
#include <optional>
#include <tuple>

#include <boost/noncopyable.hpp>

#include "SDL3/SDL.h"

#include "reone/gui/buttonpictures.h"

struct ControllerImage_Device;

namespace reone {

/** Draws the buttons of the controller in use with ControllerImage. */
class ControllerPictures : public gui::IButtonPictures, boost::noncopyable {
public:
    ~ControllerPictures() override;

    /** The controller whose buttons are drawn, if any. */
    const std::optional<SDL_JoystickID> &gamepad() const { return _gamepad; }
    /** Draws the buttons of another controller, which need not be open, from now on. */
    void setGamepad(SDL_JoystickID gamepad);

    std::shared_ptr<graphics::Texture> get(input::KeyCode button, const glm::ivec2 &size) override;

private:
    /** Whether the art is loaded; none until it is first needed. */
    std::optional<bool> _loaded;
    std::optional<SDL_JoystickID> _gamepad;
    ControllerImage_Device *_device {nullptr};
    /** The pictures drawn for the controller, by button, width and height. */
    std::map<std::tuple<input::KeyCode, int, int>, std::shared_ptr<graphics::Texture>> _drawn;

    bool load();
    void forgetGamepad();
};

} // namespace reone
