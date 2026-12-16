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

#include "../effect.h"

namespace reone {

namespace game {

/**
 * Removes one magical temporary or permanent effect group from the target:
 * starting with the one whose creator has the highest level, the first whose
 * roll succeeds: d20 plus the caster level, integer 0, must beat 11 plus the
 * level of the group's creator. The dispel itself is not retained.
 */
class DispelMagicBestEffect : public CopyableEffect<DispelMagicBestEffect> {
public:
    DispelMagicBestEffect(int casterLevel) :
        CopyableEffect(EffectType::DispelMagicBest) {
        setSaveFacingInteger(0, casterLevel);
    }

    EffectApplicationResult onApply(Object &object, EffectInstance &instance) override;
};

} // namespace game

} // namespace reone
