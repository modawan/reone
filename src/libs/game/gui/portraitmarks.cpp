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

#include "reone/game/gui/portraitmarks.h"

#include <algorithm>
#include <cmath>

#include "reone/game/object/creature.h"
#include "reone/graphics/context.h"
#include "reone/gui/control/label.h"

using namespace reone::gui;

namespace reone {

namespace game {

PortraitState portraitState(const Creature &member) {
    if (member.isDead() || member.isTemporarilyDead()) {
        return PortraitState::Down;
    }
    if (member.isLevelUpPending()) {
        return PortraitState::LevelUp;
    }
    if (member.isDebilitated()) {
        return PortraitState::Debilitated;
    }
    return PortraitState::Normal;
}

// Each portrait shows one icon for every beneficial effect on its member and
// one for every harmful effect, stacked over the portrait. A member who is
// fallen, able to level up or held helpless shows no stacks. The icons are
// laid out by the rules below, in pixels before scaling.

/** The leader's portrait stacks at most nine icons of a kind; another member's at most five. */
static constexpr int kLeaderEffectStackMax = 9;
static constexpr int kMemberEffectStackMax = 5;
/** A stack of up to four icons is centred on the portrait's effect icon. */
static constexpr int kCentredEffectStackMax = 4;
/** A longer stack starts this far inside the portrait's top or bottom edge. */
static constexpr int kEffectStackMargin = 1;

/** The distance between the icons of a stack, before scaling. */
static int effectStackSpacing(int count, bool leader) {
    if (!leader) {
        return 5;
    }
    switch (count) {
    case 6:
        return 8;
    case 7:
        return 7;
    case 8:
        return 6;
    case 9:
        return 5;
    default:
        return 10;
    }
}

/** In a stack of seven or eight icons, the gaps after the first and the third icon are a pixel narrower. */
static bool isEffectStackGapNarrowed(int count, int index) {
    return (count == 7 || count == 8) && (index == 0 || index == 2);
}

void renderEffectStack(
    Label &label,
    const Control::Extent &portrait,
    int effects,
    bool leader,
    bool beneficial,
    float scale,
    const glm::ivec2 &screenSize,
    const glm::ivec2 &controlOffset,
    scene::IRenderPass &pass,
    graphics::IContext &context) {

    const int count = std::min(effects, leader ? kLeaderEffectStackMax : kMemberEffectStackMax);
    if (count == 0) {
        return;
    }
    const auto scaled = [scale](int pixels) { return static_cast<int>(std::lround(pixels * scale)); };
    const int spacing = effectStackSpacing(count, leader);
    const int direction = beneficial ? 1 : -1;
    int first;
    if (count <= kCentredEffectStackMax) {
        first = label.extent().top - direction * scaled((count - 1) * (spacing / 2));
    } else if (beneficial) {
        first = portrait.top + scaled(kEffectStackMargin);
    } else {
        first = portrait.top + portrait.height - label.extent().height - scaled(kEffectStackMargin);
    }

    const glm::ivec4 clip {controlOffset.x + portrait.left, controlOffset.y + portrait.top, portrait.width, portrait.height};

    bool wasVisible = label.isVisible();
    label.setVisible(true);
    graphics::withScissorRect(context, screenSize, clip, [&]() {
        // Each icon is placed from the first, so its rounding does not add up
        // along the stack.
        int fromFirst = 0;
        for (int index = 0; index < count; ++index) {
            glm::ivec2 offset = controlOffset;
            offset.y += first + direction * scaled(fromFirst) - label.extent().top;
            label.render(screenSize, offset, pass);
            fromFirst += spacing - (isEffectStackGapNarrowed(count, index) ? 1 : 0);
        }
    });
    label.setVisible(wasVisible);
}

} // namespace game

} // namespace reone
