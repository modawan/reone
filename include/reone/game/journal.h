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

#include <functional>
#include <optional>
#include <utility>

#include "reone/resource/parser/gff/jrl.h"

namespace reone {

namespace resource {

class IGffs;
class IStrings;
class ITwoDAs;

} // namespace resource

namespace game {

/**
 * Tracks quest journal state. Static quest definitions (categories and their
 * entries) come from the global journal resource, while dynamic state is a
 * list of quests keyed by plot ID, each holding the ID of its current entry.
 */
class Journal {
public:
    struct EntryChange {
        int plotIndex {-1};
        float xpPercentage {0.0f};
        /** The entry ends its quest. */
        bool end {false};
        /** A script set the quest, not a conversation. */
        bool fromScript {false};
        /** The quest's name; empty for a plot the global journal does not name. */
        std::string name;
    };

    struct Quest {
        std::string plotId;
        int state {0};
        uint32_t date {0};
        uint32_t time {0};
        /** The quest arrived or moved on, and the player has not read it in the journal since. Not saved. */
        bool unread {false};
        /** The entry the journal shows: the state's own, or the last shown before it when the quest has none for it. */
        int shownEntry {0};
    };

    Journal(resource::IGffs &gffs, resource::IStrings &strings, resource::ITwoDAs &twoDas) :
        _gffs(gffs),
        _strings(strings),
        _twoDas(twoDas) {
    }

    /** Read the experience each plot awards (plot.2da). */
    void init();

    /** Clear quest state and force a reload of the global journal. */
    void reset();

    /**
     * Add a quest, or advance an existing one to a higher state. A quest not
     * yet given counts as at state 0, and a negative state is never given. A
     * lower or equal state is only applied when allowOverrideHigher is true;
     * the quest is then stamped, announced and gives its experience again. A
     * state the quest has no entry for leaves the entry shown as it was.
     *
     * @param state ID of a journal entry within the quest category
     * @param fromScript whether a script sets the quest, not a conversation
     * @return true if the quest was given the state
     */
    bool addEntry(const std::string &plotId, int state, bool allowOverrideHigher = false, bool fromScript = false);

    /**
     * Whether giving a quest the state would only lose experience: the
     * state's own entry gives none, and one between the state the quest has
     * and \p state does.
     */
    bool losesExperience(const std::string &plotId, int state);

    /** @return true if a quest with the given plot ID was removed */
    bool removeEntry(const std::string &plotId);

    /**
     * Set quest state verbatim, e.g. when restoring from a savegame.
     *
     * @param shownEntry ID of the entry shown, the state's own when none
     */
    void restoreEntry(std::string plotId, int state, uint32_t date, uint32_t time, std::optional<int> shownEntry = std::nullopt);

    /** The player has read the quest with the given plot ID in the journal. */
    void markRead(const std::string &plotId);

    /** @return state of the quest with the given plot ID, or 0 if not present */
    int getEntryState(const std::string &plotId) const;

    /** @return true if the entry shown of the quest ends it */
    bool isCompleted(const std::string &plotId);

    /** @return true if a quest still under way has not been read since it arrived or moved on */
    bool hasNewEntries();
    /**
     * Whether a quest arrived or moved on since this was last asked; asking
     * clears it. Not saved.
     */
    bool takeQuestChanged();

    /** How many sorts the journal's screen offers. */
    static constexpr int kSortOrderCount = 4;
    /**
     * The journal's sort, as its screen numbers them: the one last chosen,
     * kept from one session to the next and saved with the game.
     */
    int sortOrder() const { return _sortOrder; }
    void setSortOrder(int sortOrder) { _sortOrder = sortOrder; }
    /** Whether the journal shows its completed quests; kept from one session to the next, not saved. */
    bool showsCompleted() const { return _showsCompleted; }
    void setShowsCompleted(bool completed) { _showsCompleted = completed; }

    std::string getQuestName(const std::string &plotId);
    std::string getEntryText(const std::string &plotId, int state);
    /** @return text of the entry shown of the quest, or none if not present */
    std::string getShownText(const std::string &plotId);
    /** @return string reference of that text, or -1 if the quest is not present or its text has none */
    int getShownTextStrRef(const std::string &plotId);

    /** Quests in the order they were received. */
    const std::vector<Quest> &quests() const { return _quests; }

    /**
     * Set a listener invoked whenever addEntry gives a quest the global
     * journal names a state, and whenever removeEntry takes a quest away.
     * Not invoked by restoreEntry.
     */
    void setOnQuestChanged(std::function<void(const EntryChange &)> fn) { _onQuestChanged = std::move(fn); }
    /**
     * Set the world clock, the calendar day and time of day, that stamps a
     * quest as it arrives or moves on. Without one, quests are stamped with
     * day 0 at time 0.
     */
    void setClock(std::function<std::pair<uint32_t, uint32_t>()> clock) { _clock = std::move(clock); }

    const resource::JRL::Category *findCategory(const std::string &plotId);
    const resource::JRL::Entry *findEntry(const std::string &plotId, int state);

    /**
     * The experience the plot labelled \p label awards, matched ignoring
     * case; 0 for a plot the table does not name.
     */
    int plotXP(const std::string &label) const;
    /** The experience the plot at \p plotIndex awards; 0 for a plot outside the table. */
    int plotXP(int plotIndex) const;
    /**
     * The experience the global journal's category tagged \p plotId, matched
     * case for case, is worth; 0 for a tag it does not name.
     */
    int questXP(const std::string &plotId);

private:
    struct Plot {
        std::string label;
        int xp {0};
    };

    resource::IGffs &_gffs;
    resource::IStrings &_strings;
    resource::ITwoDAs &_twoDas;

    bool _loaded {false};
    resource::JRL _jrl;
    std::vector<Quest> _quests;
    /** The plots, by plot index. */
    std::vector<Plot> _plots;
    std::function<void(const EntryChange &)> _onQuestChanged;
    std::function<std::pair<uint32_t, uint32_t>()> _clock;
    bool _questChanged {false};
    /** Neither is cleared by reset. */
    int _sortOrder {0};
    bool _showsCompleted {false};

    void ensureLoaded();
    void notifyQuestChanged(const resource::JRL::Category *category, bool end, float xpPercentage, bool fromScript = false);
    Quest *findQuest(const std::string &plotId);
    std::string resolveLocText(const resource::Gff::LocText &text);
};

} // namespace game

} // namespace reone
