/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "reone/game/statussummary.h"

#include <algorithm>
#include <iterator>
#include <limits>

namespace reone {

namespace game {

// The running totals stop at the ends of int range.
static int totalInRange(int64_t total) {
    return static_cast<int>(std::clamp<int64_t>(total, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
}

static size_t categoryIndex(StatusSummaryCategory category) {
    return static_cast<size_t>(category);
}

bool StatusSummaryBatch::empty() const {
    return !requested;
}

const StatusSummaryEntry &StatusSummaryBatch::entry(StatusSummaryCategory category) const {
    return entries.at(categoryIndex(category));
}

std::vector<StatusSummaryCategory> StatusSummaryBatch::activeCategories() const {
    std::vector<StatusSummaryCategory> result;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].active) {
            result.push_back(static_cast<StatusSummaryCategory>(i));
        }
    }
    return result;
}

bool StatusSummaryBatch::flashes(StatusSummaryCategory category) const {
    const int dark = entry(StatusSummaryCategory::DarkSideShift).amount;
    const int light = entry(StatusSummaryCategory::LightSideShift).amount;
    switch (category) {
    case StatusSummaryCategory::NetShift:
        return false;
    case StatusSummaryCategory::DarkSideShift:
        return light < dark;
    case StatusSummaryCategory::LightSideShift:
        return dark < light;
    default:
        return true;
    }
}

bool StatusSummaryAccumulator::submit(
    StatusSummaryCategory category,
    int amount,
    std::vector<std::string> items) {

    // A suppressed report is swallowed whole.
    if (swallowedBySuppression()) {
        return false;
    }
    auto &entry = _pending.entries.at(categoryIndex(category));
    switch (category) {
    case StatusSummaryCategory::Credits:
        // A change against the running total's sign marks gains and losses as
        // mixed.
        if (amount == 0) {
            return true;
        }
        if ((entry.amount > 0 && amount < 0) || (entry.amount < 0 && amount > 0)) {
            entry.mixed = true;
        }
        entry.amount = totalInRange(static_cast<int64_t>(entry.amount) + amount);
        entry.active = true;
        break;
    case StatusSummaryCategory::PlotXP:
    case StatusSummaryCategory::StealthXP:
        if (amount == 0) {
            return true;
        }
        entry.amount = totalInRange(static_cast<int64_t>(entry.amount) + amount);
        entry.active = entry.amount != 0;
        break;
    case StatusSummaryCategory::DarkSideShift:
    case StatusSummaryCategory::LightSideShift: {
        if (amount == 0) {
            return true;
        }
        entry.amount = totalInRange(static_cast<int64_t>(entry.amount) + amount);
        entry.active = entry.amount != 0;
        // Both sides moved by different totals: the net shift shows too.
        const int dark = _pending.entry(StatusSummaryCategory::DarkSideShift).amount;
        const int light = _pending.entry(StatusSummaryCategory::LightSideShift).amount;
        auto &net = _pending.entries.at(categoryIndex(StatusSummaryCategory::NetShift));
        net.amount = totalInRange(static_cast<int64_t>(light) - dark);
        net.active = dark != 0 && light != 0 && dark != light;
        break;
    }
    case StatusSummaryCategory::InfluenceGained:
    case StatusSummaryCategory::InfluenceLost:
        // Only the named party NPCs show; any other index still asks for the
        // summary.
        if (amount >= 0 && amount < kStatusSummaryInfluenceMemberCount) {
            entry.npcs.insert(amount);
            entry.active = true;
        }
        break;
    case StatusSummaryCategory::MaxForcePointsGained:
    case StatusSummaryCategory::MaxForcePointsLost:
        entry.amount = totalInRange(static_cast<int64_t>(entry.amount) + amount);
        entry.active = entry.amount != 0;
        break;
    default:
        entry.active = true;
        entry.amount = totalInRange(static_cast<int64_t>(entry.amount) + amount);
        entry.items.insert(entry.items.end(),
                           std::make_move_iterator(items.begin()),
                           std::make_move_iterator(items.end()));
        break;
    }
    _pending.requested = true;
    return true;
}

bool StatusSummaryAccumulator::submitLevelUpSound() {
    // A suppression swallows the chime like any other report.
    if (swallowedBySuppression()) {
        return false;
    }
    _pending.levelUpSound = true;
    return true;
}

bool StatusSummaryAccumulator::submitQuestSound(bool complete) {
    // A suppression swallows the notice like any other report.
    if (swallowedBySuppression()) {
        return false;
    }
    if (complete) {
        _pending.questCompleteSound = true;
    } else {
        _pending.questNewSound = true;
    }
    return true;
}

bool StatusSummaryAccumulator::swallowedBySuppression() {
    if (_suppressed <= 0) {
        return false;
    }
    --_suppressed;
    return true;
}

std::optional<StatusSummaryBatch> StatusSummaryAccumulator::takeSoundBatch() {
    if (_displayed || _pending.requested ||
        !(_pending.levelUpSound || _pending.questNewSound || _pending.questCompleteSound)) {
        return std::nullopt;
    }
    auto batch = std::move(_pending);
    _pending = StatusSummaryBatch();
    return batch;
}

void StatusSummaryAccumulator::suppress(int count) {
    if (count >= 0) {
        _suppressed = count;
    }
}

bool StatusSummaryAccumulator::beginPresentation() {
    if (_displayed || _pending.empty()) {
        return false;
    }
    _displayed = std::move(_pending);
    _pending = StatusSummaryBatch();
    return true;
}

void StatusSummaryAccumulator::acknowledge() {
    _displayed.reset();
}

void StatusSummaryAccumulator::discardPending() {
    _pending = StatusSummaryBatch();
}

void StatusSummaryAccumulator::reset() {
    _pending = StatusSummaryBatch();
    _displayed.reset();
    _suppressed = 0;
}

std::vector<resource::Gff::Field> StatusSummaryAccumulator::savedFields(bool tsl) const {
    using resource::Gff;
    auto entry = [this](StatusSummaryCategory category) -> const StatusSummaryEntry & {
        return _pending.entry(category);
    };
    // Each influence row keeps its party NPCs as bits.
    auto npcBits = [&entry](StatusSummaryCategory category) {
        int bits = 0;
        for (int npc : entry(category).npcs) {
            bits |= 1 << npc;
        }
        return bits;
    };
    // TSL's alignment sting waits for the side that shifted more.
    const int dark = entry(StatusSummaryCategory::DarkSideShift).amount;
    const int light = entry(StatusSummaryCategory::LightSideShift).amount;
    const bool soundPending = _pending.levelUpSound || _pending.questNewSound || _pending.questCompleteSound ||
                              (tsl && dark != light);
    std::vector<Gff::Field> fields {
        Gff::Field::newByte("DISPLAYSPENDING", _pending.requested),
        Gff::Field::newByte("ITEMRECEIVED", entry(StatusSummaryCategory::ItemsReceived).active),
        Gff::Field::newByte("ITEMLOST", entry(StatusSummaryCategory::ItemsLost).active),
        Gff::Field::newByte("JOURNAL", entry(StatusSummaryCategory::Journal).active),
        Gff::Field::newByte("LIGHTSHIFT", entry(StatusSummaryCategory::LightSideShift).amount & 0xff),
        Gff::Field::newByte("DARKSHIFT", entry(StatusSummaryCategory::DarkSideShift).amount & 0xff),
        Gff::Field::newInt("CREDITS", entry(StatusSummaryCategory::Credits).amount),
        Gff::Field::newByte("CREDITSNET", entry(StatusSummaryCategory::Credits).mixed),
        Gff::Field::newInt("XP", entry(StatusSummaryCategory::PlotXP).amount),
        Gff::Field::newInt("STEALTHXP", entry(StatusSummaryCategory::StealthXP).amount),
        Gff::Field::newByte("SOUNDPENDING", soundPending),
        Gff::Field::newByte("LEVELUPSOUND", _pending.levelUpSound),
        Gff::Field::newByte("NEWQUESTSOUND", _pending.questNewSound),
        Gff::Field::newByte("COMPLETESOUND", _pending.questCompleteSound)};
    if (tsl) {
        fields.push_back(Gff::Field::newByte("DARKALIGNSOUND", dark > light));
        fields.push_back(Gff::Field::newByte("LIGHTALIGNSOUND", light > dark));
    }
    fields.push_back(Gff::Field::newInt("SUPPRESSED", _suppressed));
    if (tsl) {
        fields.push_back(Gff::Field::newInt("INFGAIN", npcBits(StatusSummaryCategory::InfluenceGained)));
        fields.push_back(Gff::Field::newInt("INFLOST", npcBits(StatusSummaryCategory::InfluenceLost)));
        fields.push_back(Gff::Field::newInt("MAXFPGAIN", entry(StatusSummaryCategory::MaxForcePointsGained).amount));
        fields.push_back(Gff::Field::newInt("MAXFPLOST", entry(StatusSummaryCategory::MaxForcePointsLost).amount));
    }
    return fields;
}

void StatusSummaryAccumulator::restore(const resource::Gff &record) {
    StatusSummaryBatch batch;
    auto entry = [&batch](StatusSummaryCategory category) -> StatusSummaryEntry & {
        return batch.entries.at(categoryIndex(category));
    };
    auto setAmount = [&entry](StatusSummaryCategory category, int amount) {
        entry(category).amount = amount;
        entry(category).active = amount != 0;
    };
    batch.requested = record.getBool("DISPLAYSPENDING");
    batch.levelUpSound = record.getBool("LEVELUPSOUND");
    batch.questNewSound = record.getBool("NEWQUESTSOUND");
    batch.questCompleteSound = record.getBool("COMPLETESOUND");
    entry(StatusSummaryCategory::ItemsReceived).active = record.getBool("ITEMRECEIVED");
    entry(StatusSummaryCategory::ItemsLost).active = record.getBool("ITEMLOST");
    entry(StatusSummaryCategory::Journal).active = record.getBool("JOURNAL");
    setAmount(StatusSummaryCategory::LightSideShift, record.getInt("LIGHTSHIFT"));
    setAmount(StatusSummaryCategory::DarkSideShift, record.getInt("DARKSHIFT"));
    const int dark = entry(StatusSummaryCategory::DarkSideShift).amount;
    const int light = entry(StatusSummaryCategory::LightSideShift).amount;
    entry(StatusSummaryCategory::NetShift).amount = light - dark;
    entry(StatusSummaryCategory::NetShift).active = dark != 0 && light != 0 && dark != light;
    auto &credits = entry(StatusSummaryCategory::Credits);
    credits.amount = record.getInt("CREDITS");
    credits.mixed = record.getBool("CREDITSNET");
    credits.active = credits.amount != 0 || credits.mixed;
    setAmount(StatusSummaryCategory::PlotXP, record.getInt("XP"));
    setAmount(StatusSummaryCategory::StealthXP, record.getInt("STEALTHXP"));
    for (auto category : {StatusSummaryCategory::InfluenceGained, StatusSummaryCategory::InfluenceLost}) {
        const int bits = record.getInt(category == StatusSummaryCategory::InfluenceGained ? "INFGAIN" : "INFLOST");
        for (int npc = 0; npc < kStatusSummaryInfluenceMemberCount; ++npc) {
            if (bits & (1 << npc)) {
                entry(category).npcs.insert(npc);
                entry(category).active = true;
            }
        }
    }
    setAmount(StatusSummaryCategory::MaxForcePointsGained, record.getInt("MAXFPGAIN"));
    setAmount(StatusSummaryCategory::MaxForcePointsLost, record.getInt("MAXFPLOST"));
    _pending = std::move(batch);
    _suppressed = record.getInt("SUPPRESSED");
}

void StatusSummaryIndicator::activate() {
    _timer.reset(kStatusSummaryIndicatorDuration);
    _visible = true;
    _starting = true;
}

bool StatusSummaryIndicator::update(float dt) {
    if (!_visible) {
        return false;
    }
    const bool started = _starting && dt > 0.0f;
    if (started) {
        _starting = false;
    }
    _timer.update(dt);
    if (_timer.elapsed()) {
        _visible = false;
    }
    return started;
}

void StatusSummaryIndicator::reset() {
    _timer.reset(0.0f);
    _visible = false;
    _starting = false;
}

void StatusSummaryIndicator::continueFrom(const StatusSummaryIndicator &other) {
    _timer.reset(other._timer.remaining());
    _visible = other._visible;
    _starting = other._starting;
}

} // namespace game

} // namespace reone
