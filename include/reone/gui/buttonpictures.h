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

#include <memory>

#include <glm/vec2.hpp>

#include "reone/input/event.h"

namespace reone {

namespace graphics {

class Texture;

}

namespace gui {

/** Pictures of the buttons of the controller in use. */
class IButtonPictures {
public:
    virtual ~IButtonPictures() = default;

    /**
     * The picture of \p button, a controller's button, trigger or stick, in
     * the middle of an image of \p size, in pixels; null when there is none.
     * It changes with the controller, so a caller asks again each frame.
     */
    virtual std::shared_ptr<graphics::Texture> get(input::KeyCode button, const glm::ivec2 &size) = 0;
};

} // namespace gui

} // namespace reone
