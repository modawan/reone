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

#include "reone/game/journal.h"

#include <algorithm>
#include <utility>

#include <boost/algorithm/string/predicate.hpp>

#include "reone/game/twodautil.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/strings.h"
#include "reone/system/logutil.h"

using namespace reone::resource;

namespace reone {

namespace game {

static const char kGlobalJournalResRef[] = "global";

void Journal::init() {
    auto plots = getRequiredTwoDA(_twoDas, "plot");
    _plots.clear();
    for (int row = 0; row < plots->getRowCount(); ++row) {
        _plots.push_back({plots->getString(row, "label"), plots->getInt(row, "xp")});
    }
}

int Journal::plotXP(const std::string &label) const {
    auto plot = std::find_if(_plots.begin(), _plots.end(), [&label](const Plot &row) {
        return boost::iequals(row.label, label);
    });
    return plot != _plots.end() ? plot->xp : 0;
}

int Journal::plotXP(int plotIndex) const {
    return plotIndex >= 0 && plotIndex < static_cast<int>(_plots.size()) ? _plots[plotIndex].xp : 0;
}

void Journal::reset() {
    _quests.clear();
    _jrl.categories.clear();
    _loaded = false;
    _questChanged = false;
}

void Journal::ensureLoaded() {
    if (_loaded) {
        return;
    }
    _loaded = true;

    std::shared_ptr<Gff> jrl(_gffs.get(kGlobalJournalResRef, ResType::Jrl));
    if (!jrl) {
        warn("Journal: global journal resource not found", LogChannel::Resources);
        return;
    }
    _jrl = parseJRL(*jrl);
}

Journal::Quest *Journal::findQuest(const std::string &plotId) {
    for (auto &quest : _quests) {
        if (boost::iequals(quest.plotId, plotId)) {
            return &quest;
        }
    }
    return nullptr;
}

int Journal::questXP(const std::string &plotId) {
    if (plotId.empty()) {
        return 0;
    }
    ensureLoaded();
    for (const auto &category : _jrl.categories) {
        if (category.tag == plotId) {
            return static_cast<int>(category.xp);
        }
    }
    return 0;
}

const JRL::Category *Journal::findCategory(const std::string &plotId) {
    ensureLoaded();
    for (const auto &category : _jrl.categories) {
        if (boost::iequals(category.tag, plotId)) {
            return &category;
        }
    }
    return nullptr;
}

const JRL::Entry *Journal::findEntry(const std::string &plotId, int state) {
    const JRL::Category *category = findCategory(plotId);
    if (!category) {
        return nullptr;
    }
    for (const auto &entry : category->entries) {
        if (entry.id == static_cast<uint32_t>(state)) {
            return &entry;
        }
    }
    return nullptr;
}

bool Journal::addEntry(const std::string &plotId, int state, bool allowOverrideHigher, bool fromScript) {
    if (plotId.empty()) {
        return false;
    }
    Quest *quest = findQuest(plotId);
    const int previousState = quest ? quest->state : 0;
    if (state < 0 || (state <= previousState && !allowOverrideHigher)) {
        return false;
    }
    const JRL::Category *category = findCategory(plotId);
    const JRL::Entry *entry = category ? findEntry(plotId, state) : nullptr;
    if (!category) {
        warn("Journal: plot ID not found in global journal: " + plotId, LogChannel::Game);
    } else if (!entry) {
        warn(str(boost::format("Journal: entry %d not found in category '%s'") % state % plotId), LogChannel::Game);
    }

    // A quest carries the world time it arrived or last moved on.
    const auto [date, time] = _clock ? _clock() : std::pair<uint32_t, uint32_t>(0, 0);
    if (quest) {
        quest->state = state;
        if (entry) {
            quest->shownEntry = state;
        }
        quest->date = date;
        quest->time = time;
        quest->unread = true;
    } else {
        _quests.push_back({plotId, state, date, time, true, state});
    }
    // A quest the global journal does not name is listed unannounced. One
    // given the state it has is announced again, with its experience. The
    // notice says the quest is finished when the entry shown ends it.
    if (category) {
        notifyQuestChanged(category, isCompleted(plotId), entry ? entry->xpPercentage : 0.0f, fromScript);
    }
    return true;
}

bool Journal::losesExperience(const std::string &plotId, int state) {
    const JRL::Category *category = findCategory(plotId);
    if (!category || plotXP(category->plotIndex) <= 0) {
        return false;
    }
    const JRL::Entry *own = findEntry(plotId, state);
    if (own && own->xpPercentage > 0.0f) {
        return false;
    }
    const int current = getEntryState(plotId);
    return std::any_of(category->entries.begin(), category->entries.end(), [current, state](const JRL::Entry &entry) {
        const int id = static_cast<int>(entry.id);
        return id > current && id < state && entry.xpPercentage > 0.0f;
    });
}

bool Journal::hasNewEntries() {
    for (const auto &quest : _quests) {
        if (quest.unread && !isCompleted(quest.plotId)) {
            return true;
        }
    }
    return false;
}

void Journal::markRead(const std::string &plotId) {
    if (Quest *quest = findQuest(plotId)) {
        quest->unread = false;
    }
}

bool Journal::takeQuestChanged() {
    return std::exchange(_questChanged, false);
}

void Journal::notifyQuestChanged(const JRL::Category *category, bool end, float xpPercentage, bool fromScript) {
    _questChanged = true;
    if (_onQuestChanged) {
        EntryChange change;
        if (category) {
            change.plotIndex = category->plotIndex;
            change.name = resolveLocText(category->name);
        }
        change.xpPercentage = xpPercentage;
        change.end = end;
        change.fromScript = fromScript;
        _onQuestChanged(change);
    }
}

bool Journal::removeEntry(const std::string &plotId) {
    for (auto it = _quests.begin(); it != _quests.end(); ++it) {
        if (boost::iequals(it->plotId, plotId)) {
            // A quest taken away is announced as one that moved on, without
            // experience; a completed one as completed.
            const bool completed = isCompleted(it->plotId);
            const JRL::Category *category = findCategory(it->plotId);
            _quests.erase(it);
            notifyQuestChanged(category, completed, 0.0f);
            return true;
        }
    }
    return false;
}

void Journal::restoreEntry(std::string plotId, int state, uint32_t date, uint32_t time, std::optional<int> shownEntry) {
    Quest *quest = findQuest(plotId);
    if (quest) {
        quest->state = state;
        quest->shownEntry = shownEntry.value_or(state);
        quest->date = date;
        quest->time = time;
        return;
    }
    _quests.push_back({std::move(plotId), state, date, time, false, shownEntry.value_or(state)});
}

int Journal::getEntryState(const std::string &plotId) const {
    for (const auto &quest : _quests) {
        if (boost::iequals(quest.plotId, plotId)) {
            return quest.state;
        }
    }
    return 0;
}

bool Journal::isCompleted(const std::string &plotId) {
    const Quest *quest = findQuest(plotId);
    if (!quest) {
        return false;
    }
    const JRL::Entry *entry = findEntry(plotId, quest->shownEntry);
    return entry && entry->end;
}

std::string Journal::resolveLocText(const Gff::LocText &text) {
    return Gff::toLocString(text, _strings).str();
}

std::string Journal::getQuestName(const std::string &plotId) {
    const JRL::Category *category = findCategory(plotId);
    if (!category) {
        return "";
    }
    return resolveLocText(category->name);
}

std::string Journal::getEntryText(const std::string &plotId, int state) {
    const JRL::Entry *entry = findEntry(plotId, state);
    if (!entry) {
        return "";
    }
    return resolveLocText(entry->text);
}

std::string Journal::getShownText(const std::string &plotId) {
    const Quest *quest = findQuest(plotId);
    return quest ? getEntryText(plotId, quest->shownEntry) : "";
}

int Journal::getShownTextStrRef(const std::string &plotId) {
    const Quest *quest = findQuest(plotId);
    const JRL::Entry *entry = quest ? findEntry(plotId, quest->shownEntry) : nullptr;
    return entry ? entry->text.strRef : -1;
}

} // namespace game

} // namespace reone
