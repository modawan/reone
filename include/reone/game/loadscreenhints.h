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

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "reone/resource/2da.h"
#include "reone/resource/parser/gff/nfo.h"

namespace reone {

namespace game {

/**
 * The hints of the loading screen, each kind taken in turn. Gameplay hints
 * are the GamePlayHint column of loadscreenhints.2da, or for a player with a
 * controller its GamePlayHintXbox column, if it has one. Story hints follow
 * the area, the first digit of the module's name: TSL takes the area's rows of
 * loadstoryhints.2da, ten areas each with a turn of its own; KotOR takes
 * the StoryHint column of loadscreenhints.2da in one turn. Saved games keep
 * where each turn stands.
 */
class LoadScreenHints {
public:
    /** The areas a TSL story hint can belong to, each with a turn a save keeps. */
    static constexpr int kAreas = 10;
    static_assert(static_cast<size_t>(kAreas) == resource::NFO::kSavedStoryHints);

    /** TSL passes its story hints table; KotOR keeps its story hints in the first. */
    void load(const resource::TwoDA &screenHints,
              std::optional<std::reference_wrapper<const resource::TwoDA>> storyHints) {
        static const std::string kHints {"gameplayhint"};
        static const std::string kControllerHints {"gameplayhintxbox"};
        _gameplayHints = readColumn(screenHints, kHints);
        _controllerHints = readColumn(screenHints, screenHints.getColumnIndex(kControllerHints) != -1 ? kControllerHints : kHints);
        _areaStories = storyHints.has_value();
        if (_areaStories) {
            _storyHints = readColumn(*storyHints, "storyhint");
            _storyAreas = readColumn(*storyHints, "areanumber");
        } else {
            _storyHints = readColumn(screenHints, "storyhint");
            _storyAreas.clear();
        }
    }

    /** The next gameplay hint; past the column's end, or at an empty row, the turn starts again. */
    int nextGameplayHint(bool forController = false) {
        return nextInTurn(forController ? _controllerHints : _gameplayHints, _gameplayTurn);
    }

    /** The next story hint for the module's area; 0 when there is none. */
    int nextStoryHint(const std::string &moduleName) {
        if (!_areaStories) {
            return nextInTurn(_storyHints, _storyTurns[0]);
        }
        // The area is the module name's first digit; a module named otherwise
        // has no story hints.
        const int area = moduleName.empty() ? -1 : moduleName[0] - '0';
        if (area < 0 || area >= kAreas) {
            return 0;
        }
        // From the area's turn, look through the rows for the next one of the
        // area, starting again from the first row once past the last. It gives
        // up after looking at two more rows than the table has.
        int &turn = _storyTurns[area];
        const int rows = static_cast<int>(_storyAreas.size());
        for (int looked = 0; looked < rows + 2; ++looked) {
            const auto rowArea = turn < rows ? _storyAreas[turn] : std::nullopt;
            if (!rowArea) {
                turn = 0;
                continue;
            }
            if (*rowArea == area) {
                const auto hint = _storyHints[turn];
                ++turn;
                return hint.value_or(0);
            }
            ++turn;
        }
        return 0;
    }

    /** The row the next gameplay hint is taken from. */
    int gameplayTurn() const { return _gameplayTurn; }
    /** The row an area's next story hint is looked for from. KotOR has one story turn, the first. */
    int storyTurn(int area) const { return _storyTurns.at(area); }

    /**
     * Writes where the turns stand into a save's fields, a byte each: the
     * gameplay turn, KotOR's one story turn and TSL's ten.
     */
    void saveTurns(uint8_t &gameplay, uint8_t &story, std::array<uint8_t, kAreas> &stories) const {
        gameplay = static_cast<uint8_t>(_gameplayTurn);
        story = static_cast<uint8_t>(_storyTurns[0]);
        for (int area = 0; area < kAreas; ++area) {
            stories[area] = static_cast<uint8_t>(_storyTurns[area]);
        }
    }

    /** Carries on where a saved game left the turns: TSL's ten story turns, or KotOR's one. */
    void restoreTurns(const resource::NFO &nfo) {
        _gameplayTurn = static_cast<int>(nfo.gameplayHint);
        if (_areaStories) {
            for (int area = 0; area < kAreas; ++area) {
                _storyTurns[area] = static_cast<int>(nfo.storyHints[area]);
            }
        } else {
            _storyTurns[0] = static_cast<int>(nfo.storyHint);
        }
    }

private:
    bool _areaStories {false};
    std::vector<std::optional<int>> _gameplayHints;
    /** The same for a player with a controller. */
    std::vector<std::optional<int>> _controllerHints;
    std::vector<std::optional<int>> _storyHints;
    std::vector<std::optional<int>> _storyAreas;
    /** The rows the turns stand at; a save keeps each in a byte. */
    int _gameplayTurn {0};
    std::array<int, kAreas> _storyTurns {};

    static std::vector<std::optional<int>> readColumn(const resource::TwoDA &table, const std::string &column) {
        std::vector<std::optional<int>> result;
        for (int row = 0; row < table.getRowCount(); ++row) {
            result.push_back(table.getIntOpt(row, column));
        }
        return result;
    }

    /**
     * A hint of the column at the turn; past the column's end, or at an empty
     * row, the turn starts again from the first row.
     */
    static int nextInTurn(const std::vector<std::optional<int>> &column, int &turn) {
        auto at = [&column](int row) { return row < static_cast<int>(column.size()) ? column[row] : std::nullopt; };
        auto hint = at(turn);
        if (!hint) {
            turn = 0;
            hint = at(0);
            if (!hint) {
                return 0;
            }
        }
        ++turn;
        return *hint;
    }
};

} // namespace game

} // namespace reone
