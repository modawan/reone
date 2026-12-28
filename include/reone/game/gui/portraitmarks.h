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

#include <glm/vec2.hpp>

#include "reone/gui/control.h"

namespace reone {

namespace graphics {

class IContext;

}

namespace gui {

class Label;

}

namespace game {

class Creature;

/**
 * The state a party portrait shows, in order of precedence: fallen, able to
 * level up, held helpless. A fallen member shows no mark; a pending level-up
 * shows ahead of being held helpless.
 */
enum class PortraitState {
    Normal,
    Down,
    LevelUp,
    Debilitated
};

PortraitState portraitState(const Creature &member);

/**
 * Draw \p label once for each icon of a stack of \p effects, clipped to the
 * portrait. Beneficial icons are drawn from the top down, harmful ones from the
 * bottom up. The leader's large portrait stacks more icons than another
 * member's; \p scale is the GUI's, which the distance between them follows as
 * the icons do.
 */
void renderEffectStack(
    gui::Label &label,
    const gui::Control::Extent &portrait,
    int effects,
    bool leader,
    bool beneficial,
    float scale,
    const glm::ivec2 &screenSize,
    const glm::ivec2 &controlOffset,
    scene::IRenderPass &pass,
    graphics::IContext &context);

} // namespace game

} // namespace reone
