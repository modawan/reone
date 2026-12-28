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

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace reone::game {

class Creature;
class Party;

/** What KotOR's in-game menus show on their two portrait buttons and the arrows beside them. */
struct MenuPortraitButtons {
    /** Each button's portrait: none for a hidden button, an empty name for a creature without one. */
    std::array<std::optional<std::string>, 2> portraits;
    bool arrows {false};
};

/**
 * KotOR's roster browse. In the modules that turn it on, the equipment,
 * inventory, character and abilities screens show the roster's companions,
 * and the player character, without passing control on. Each screen keeps
 * its own browse: the roster place it shows, and the roster places its two
 * portrait buttons show; the arrows beside the buttons page through the
 * others.
 */
class RosterBrowse {
public:
    /** The roster place of the player character. */
    static constexpr int kPlayer = -1;
    /** The roster place of a portrait button not filled since the screen opened. */
    static constexpr int kUnfilled = -2;
    /** The last companion roster place; the first is 0. */
    static constexpr int kLastCompanion = 8;

    /**
     * Whether the character at a roster place can be shown: for a companion,
     * it is available and its creature is in the world.
     */
    using Showable = std::function<bool(int npc)>;

    /** The screen opens: it shows the player character, and no button is filled. */
    void reset() {
        _shown = kPlayer;
        _buttons = {kUnfilled, kUnfilled};
        _buttonsShown = {false, false};
        _arrowsShown = false;
    }

    /** The roster place the screen shows. */
    int shown() const { return _shown; }
    /** The roster place portrait button \p index (0 or 1) shows. */
    int button(int index) const { return _buttons[index]; }
    /** Whether portrait button \p index (0 or 1) is shown. */
    bool buttonShown(int index) const { return _buttonsShown[index]; }
    /** Whether the arrows beside the portrait buttons are shown. */
    bool arrowsShown() const { return _arrowsShown; }

    /**
     * Fills the portrait buttons with the two roster places that follow: from
     * the first button's place, or after the shown place when it is unfilled,
     * up to the last companion, then the player character unless shown, then
     * the companions before; a place shown on the screen is skipped. A button
     * left without a place is hidden and keeps the place it had. The arrows
     * show while more than two companions are available.
     *
     * @param availableCount how many companion roster places are available
     */
    void fillButtons(const Showable &showable, int availableCount) {
        const int start = _buttons[0] == kUnfilled ? _shown + 1 : _buttons[0];
        int filled = 0;
        auto take = [&](int npc) {
            _buttons[filled++] = npc;
        };
        for (int npc = std::max(start, 0); npc <= kLastCompanion && filled < 2; ++npc) {
            if (npc != _shown && showable(npc)) {
                take(npc);
            }
        }
        if (filled < 2 && _shown != kPlayer) {
            take(kPlayer);
        }
        for (int npc = 0; npc < start && filled < 2; ++npc) {
            if (npc != _shown && showable(npc)) {
                take(npc);
            }
        }
        _buttonsShown = {filled > 0, filled > 1};
        _arrowsShown = availableCount > 2;
    }

    /**
     * Portrait button \p index (0 or 1) is chosen, and the screen shows its
     * roster place, when that can be shown. With the arrows shown the first
     * button takes the second's place when it is the one chosen; without them
     * it is unfilled, so the next filling starts after the shown place.
     * @return whether the screen shows the button's roster place
     */
    bool choose(int index, const Showable &showable) {
        const int chosen = _buttons[index];
        if (!showable(chosen)) {
            return false;
        }
        if (!_arrowsShown) {
            _buttons[0] = kUnfilled;
        } else if (index == 0) {
            _buttons[0] = _buttons[1];
        }
        _shown = chosen;
        return true;
    }

    /** An arrow pages the portrait buttons: to the right (pageRight) or to the left (pageLeft). */
    void page(bool right, const Showable &showable) {
        if (right) {
            pageRight(showable);
        } else {
            pageLeft(showable);
        }
    }

    /**
     * The change-character key: the screen shows the next companion after the
     * shown place that can be shown, or the player character after the last.
     * @return whether the screen shows another roster place than before
     */
    bool showNext(const Showable &showable) {
        const int before = _shown;
        for (int npc = _shown + 1; npc <= kLastCompanion; ++npc) {
            if (showable(npc)) {
                _shown = npc;
                return true;
            }
        }
        _shown = kPlayer;
        return _shown != before;
    }

private:
    int _shown {kPlayer};
    std::array<int, 2> _buttons {kUnfilled, kUnfilled};
    std::array<bool, 2> _buttonsShown {false, false};
    bool _arrowsShown {false};

    /**
     * The left arrow: the second button takes the first's place, and the
     * first the place before it, the player character before the first
     * companion unless shown, the last companions after it, a place shown on
     * the screen skipped. Nothing pages before the first button is filled.
     */
    void pageLeft(const Showable &showable) {
        const int first = _buttons[0];
        if (first == kUnfilled) {
            return;
        }
        _buttons[1] = first;
        for (int npc = first - 1; npc >= 0; --npc) {
            if (npc != _shown && showable(npc)) {
                _buttons[0] = npc;
                return;
            }
        }
        if (_shown != kPlayer && first != kPlayer) {
            _buttons[0] = kPlayer;
            return;
        }
        for (int npc = kLastCompanion; npc > first; --npc) {
            if (npc != _shown && showable(npc)) {
                _buttons[0] = npc;
                return;
            }
        }
    }

    /**
     * The right arrow: the first button takes the second's place, and the
     * second the place after it, the player character after the last
     * companion unless shown, the first companions after it, a place shown on
     * the screen skipped. Nothing pages before the second button is filled.
     */
    void pageRight(const Showable &showable) {
        const int second = _buttons[1];
        if (second == kUnfilled) {
            return;
        }
        _buttons[0] = second;
        for (int npc = second + 1; npc <= kLastCompanion; ++npc) {
            if (npc != _shown && showable(npc)) {
                _buttons[1] = npc;
                return;
            }
        }
        if (_shown != kPlayer) {
            _buttons[1] = kPlayer;
            return;
        }
        for (int npc = 0; npc < second; ++npc) {
            if (npc != _shown && showable(npc)) {
                _buttons[1] = npc;
                return;
            }
        }
    }
};

/** How many of KotOR's companion roster places are available to \p party. */
int availableMemberCount(const Party &party);
/**
 * The creature a roster browse shows for roster place \p npc: the leader for
 * the player character, otherwise the available companion's creature while
 * the game holds it; null when there is none.
 */
std::shared_ptr<Creature> rosterBrowseCreature(const Party &party, int npc);
/** The roster browse's test of a roster place: its creature is held by the game. */
RosterBrowse::Showable rosterBrowseShowable(const Party &party);
/** Fills \p browse's portrait buttons from the roster as \p party has it. */
void fillRosterButtons(const Party &party, RosterBrowse &browse);
/**
 * KotOR's portrait buttons as \p browse has them: a shown button's roster
 * place's creature's portrait, none for a hidden button or a place without a
 * creature, and the browse's arrows.
 */
MenuPortraitButtons rosterButtons(const Party &party, const RosterBrowse &browse);
/**
 * KotOR's portrait buttons outside a roster browse: the portraits of the
 * members after the leader that the game holds, none where no member is
 * there, and the arrows while a button shows.
 */
MenuPortraitButtons memberButtons(const Party &party);

} // namespace reone::game
