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
#include <string>

#include "SDL3/SDL.h"

#include "reone/input/event.h"

namespace reone {

/**
 * What the buttons of a controller are called on it, by the key each makes:
 * the letters or shapes of its face buttons, and the names its maker gives the
 * others.
 *
 * @param gamepad an open controller
 */
std::map<input::KeyCode, std::string> controllerButtonNames(SDL_Gamepad &gamepad);

} // namespace reone
