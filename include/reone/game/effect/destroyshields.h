/*
 * Copyright (c) 2026 The reone project contributors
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

#include <vector>

#include "../effect.h"
#include "../object.h"

namespace reone {

namespace game {

/**
 * Strips every Force shield from the object: each damage resistance a Force
 * shield generated (marked in its fifth integer) takes its whole shield with
 * it. The effect itself is not kept.
 */
class DestroyShieldsEffect : public CopyableEffect<DestroyShieldsEffect> {
public:
    DestroyShieldsEffect() :
        CopyableEffect(EffectType::DestroyShields) {
    }

    EffectApplicationResult onApply(Object &object, EffectInstance &) override {
        std::vector<EffectId> shields;
        for (const auto &effect : object.effects()) {
            if (effect.serializedType == SavedEffectTypes::damageResistance && effect.integerParameter(4) == 1) {
                shields.push_back(effect.id);
            }
        }
        for (const auto id : shields) {
            object.removeEffectsById(id);
        }
        return EffectApplicationResult::Applied;
    }
};

} // namespace game

} // namespace reone
