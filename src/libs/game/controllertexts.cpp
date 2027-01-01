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

#include "reone/game/controllertexts.h"

#include <unordered_map>

namespace reone {

namespace game {

// The pairs say the same but for how it is done. Where a controller's text
// explains in one line what the other does in two, the second takes the next
// that belongs there.
static const std::unordered_map<int, int> kTextsK1 {
    // Tutorial windows
    {48366, 41870}, // setting a mine
    {48367, 41871}, // friendly powers
    {48370, 41874}, // pausing
    {48371, 41875}, // the menus
    {48372, 41876}, // targets
    {48373, 41877}, // racing
    {48374, 41879}, // equipping
    {48375, 42137}, // an enemy in sight
    {48377, 42461}, // queueing an action
    {48378, 42462}, // clearing one
    {48559, 41868}, // combat feats
    {48560, 41869}, // grenades
    {48563, 41872}, // hostile powers
    {48564, 41873}, // a menu of several entries
    {48565, 42174}, // bashing
    {48566, 42457}, // attacking
    {48567, 42459}, // attacking over and over
    {48568, 42460}, // the menus in combat
    // Hints of the loading screen
    {48404, 38028},
    {48405, 38029},
    {48406, 38039},
    {48407, 38040},
    {48408, 38051},
    {48409, 38055},
    {48410, 38066},
    {48411, 38102},
    {48412, 42626},
    {48558, 38039},
    // Message boxes
    {38635, 38642}, // playing a pazaak card
    {48217, 41816}, // points left to spend
    {48394, 41816},
    // Conversations: the camera and the first locker
    {48344, 10309},
    {48345, 10312},
    {48552, 10310},
    // The equipment and the other menus
    {48324, 39455},
    {48330, 39474},
    {48331, 39475},
    {48332, 39476},
    {48347, 39475},
    {48348, 10303},
    {48353, 10295},
    {48354, 10296},
    // The party's leader, and a door for another to open
    {48350, 10291},
    {48351, 10292},
    {48355, 10277},
    {48356, 41873},
    {48359, 10291},
    {48441, 41876},
    {48446, 10279},
    {48553, 10277},
    {48554, 41873},
    {48555, 10279},
    // The action menu, which has the target menu's entries too
    {48325, 39458},
    {48326, 39460},
    {48327, 39461},
    {48328, 39462},
    {48329, 39465},
    {48336, 39460},
    {48337, 39461},
    {48338, 39462},
    {48339, 39465},
    {48357, 39460},
    {48360, 39460},
    {48442, 39465},
    {48542, 39459},
    {48543, 39466},
    {48544, 39465},
    {48545, 39510},
    {48546, 39512},
    {48547, 39461},
    {48548, 39511},
    {48550, 39465},
    {48585, 39469},
    {48586, 39460},
    {48587, 39465},
    {48588, 39510},
    {48589, 39512},
    {48590, 39461},
    {48591, 39511},
    {48592, 39465},
    {48594, 39469},
    {48597, 39460},
    {48598, 39465},
    {48599, 39510},
    {48600, 39512},
    {48601, 39460},
    {48602, 39465},
    {48603, 39510},
    {48604, 39512},
    {48605, 39461},
    {48606, 39511},
    {48607, 39465},
    {48610, 39469},
    // Combat while paused, and healing
    {48333, 39482},
    {48334, 39483},
    {48335, 39484},
    {48362, 39505},
    {48363, 39507},
    {48551, 39483},
    {48556, 39505},
    // Stealth
    {48417, 39591},
    {48557, 39591},
    // Replies that tell how to take them
    {48340, 10328},
    {48341, 10330},
    {48342, 10329},
    {48343, 10327},
    {48349, 39543},
    {48352, 39542},
    {48525, 39742},
    {48526, 40489},
    {48527, 40526},
    {48528, 40778},
    {48529, 41012},
    {48530, 40806},
    {48540, 40807}};

// The tutorial windows and the loading screen's hints have a controller's
// texts in their own tables.
static const std::unordered_map<int, int> kTextsTSL {
    {48729, 41816},   // points left to spend
    {74999, 126839},  // the armour from the locker
    {123744, 123743}, // new quests
    {123746, 123747}, // taking the spike
    {124181, 130508}, // changing the character
    {124183, 124184}, // choosing a reply
    {124781, 124782}, // fighting
    {124783, 124784}, // the two sets of weapons
    {124786, 124787}, // pausing
    {124789, 124788}, // grenades
    {124793, 124794}, // equipping a weapon
    {124798, 74969},  // the first console
    {124803, 74979},
    {124804, 124805}, // solo mode
    {125712, 125713},
    {126827, 126828}, // the droid's weapon
    {126840, 126839},
    {126841, 126828},
    {127991, 127990}, // the second droid
    {128196, 128197}, // repair kits
    {128553, 123737}, // bashing
    {130029, 74970},  // computer spikes
    {130030, 132456}, // the galaxy map
    {130036, 130037}, // the map
    {130047, 130048},
    {130507, 130508},
    {130726, 130727},  // moving
    {130735, 130736}}; // targets

std::optional<int> controllerTextOf(int strRef, bool tsl) {
    const auto &texts = tsl ? kTextsTSL : kTextsK1;
    const auto text = texts.find(strRef);
    return text != texts.end() ? std::optional(text->second) : std::nullopt;
}

} // namespace game

} // namespace reone
