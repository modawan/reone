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

#include "reone/game/portraits.h"

#include "reone/resource/2da.h"
#include "reone/resource/provider/2das.h"

#include "reone/game/portrait.h"

using namespace reone::resource;

namespace reone {

namespace game {

void Portraits::init() {
    std::shared_ptr<TwoDA> portraits(_twoDas.get("portraits"));
    if (!portraits) {
        return;
    }

    for (int row = 0; row < portraits->getRowCount(); ++row) {
        std::string resRef(boost::to_lower_copy(portraits->getString(row, "baseresref")));

        Portrait portrait;
        portrait.resRef = resRef;
        portrait.resRefE = boost::to_lower_copy(portraits->getString(row, "baseresrefe"));
        portrait.resRefVE = boost::to_lower_copy(portraits->getString(row, "baseresrefve"));
        portrait.resRefVVE = boost::to_lower_copy(portraits->getString(row, "baseresrefvve"));
        portrait.resRefVVVE = boost::to_lower_copy(portraits->getString(row, "baseresrefvvve"));
        portrait.appearanceNumber = portraits->getInt(row, "appearancenumber");
        portrait.appearanceS = portraits->getInt(row, "appearance_s");
        portrait.appearanceL = portraits->getInt(row, "appearance_l");
        portrait.forPC = portraits->getInt(row, "forpc");
        portrait.sex = portraits->getInt(row, "sex");

        _portraits.push_back(std::move(portrait));
    }
}

/** The sex column of portraits.2da. */
static constexpr int kMalePortraitSex = 0;
static constexpr int kFemalePortraitSex = 1;

std::vector<int> playerPortraitRows(const std::vector<Portrait> &portraits, Gender gender, bool portraitList) {
    std::vector<int> rows;
    int sex = gender == Gender::Female ? kFemalePortraitSex : kMalePortraitSex;
    for (int row = 0; row < static_cast<int>(portraits.size()); ++row) {
        const int forPC = portraits[row].forPC;
        const bool offered = portraitList ? forPC == 1 : forPC != 0;
        if (offered && portraits[row].sex == sex) {
            rows.push_back(row);
        }
    }
    return rows;
}

int portraitAppearance(const Portrait &portrait, ClassType clazz) {
    switch (clazz) {
    case ClassType::Soldier:
    case ClassType::JediGuardian:
        return portrait.appearanceL;
    case ClassType::Scoundrel:
    case ClassType::JediConsular:
        return portrait.appearanceS;
    default:
        return portrait.appearanceNumber;
    }
}

} // namespace game

} // namespace reone
