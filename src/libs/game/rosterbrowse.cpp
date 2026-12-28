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

#include "reone/game/rosterbrowse.h"

#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"

namespace reone::game {

// KotOR's roster browse runs over its companion roster places.
static_assert(RosterBrowse::kLastCompanion + 1 == static_cast<int>(Party::kK1NpcCount));

// A portrait button shows only a creature the game still holds.
static bool heldByGame(const Creature &creature) {
    return creature.game().isRuntimeObjectLive(creature);
}

int availableMemberCount(const Party &party) {
    int count = 0;
    for (int npc = 0; npc <= RosterBrowse::kLastCompanion; ++npc) {
        if (party.isMemberAvailable(npc)) {
            ++count;
        }
    }
    return count;
}

std::shared_ptr<Creature> rosterBrowseCreature(const Party &party, int npc) {
    if (npc == RosterBrowse::kPlayer) {
        return party.getLeader();
    }
    auto creature = party.getAvailableMember(npc);
    return creature && heldByGame(*creature) ? creature : nullptr;
}

RosterBrowse::Showable rosterBrowseShowable(const Party &party) {
    return [&party](int npc) {
        return rosterBrowseCreature(party, npc) != nullptr;
    };
}

void fillRosterButtons(const Party &party, RosterBrowse &browse) {
    browse.fillButtons(rosterBrowseShowable(party), availableMemberCount(party));
}

MenuPortraitButtons rosterButtons(const Party &party, const RosterBrowse &browse) {
    MenuPortraitButtons result;
    for (int index = 0; index < 2; ++index) {
        auto creature = browse.buttonShown(index) ? rosterBrowseCreature(party, browse.button(index)) : nullptr;
        if (creature) {
            result.portraits[index] = creature->portraitResRefForGoodEvil();
        }
    }
    result.arrows = browse.arrowsShown();
    return result;
}

MenuPortraitButtons memberButtons(const Party &party) {
    MenuPortraitButtons result;
    for (int index = 0; index < 2; ++index) {
        auto member = party.getMember(index + 1);
        if (member && heldByGame(*member)) {
            result.portraits[index] = member->portraitResRefForGoodEvil();
            result.arrows = true;
        }
    }
    return result;
}

} // namespace reone::game
