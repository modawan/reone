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

#include <string>

#include "reone/gui/controllerlayout.h"

namespace reone {

namespace game {

/**
 * The layout for a controller that takes the place of the one named \p resRef,
 * or null when there is none: TSL's end in _x, and carry the screens but for
 * the settings a controller's layout has no place for. KotOR's files have one
 * for play alone. A screen that keeps its own layout has one without a name,
 * which gives a controller's buttons their work there.
 */
const gui::ControllerLayout *controllerLayoutFor(const std::string &resRef, bool tsl);

} // namespace game

} // namespace reone
