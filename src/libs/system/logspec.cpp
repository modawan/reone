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

#include "reone/system/logspec.h"
#include "reone/system/lognames.h"
#include "reone/system/stringutil.h"

namespace reone {

namespace {

std::string levelNames() {
    std::string names;
    for (auto severity : logSeverities()) {
        if (!names.empty()) {
            names += ", ";
        }
        names += logSeverityName(severity);
    }
    return names;
}

void readEntry(std::string_view entry, ParsedLogSpec &parsed) {
    auto equals = entry.find('=');
    if (equals == std::string_view::npos) {
        if (auto severity = logSeverityFromName(entry)) {
            parsed.spec.defaultSeverity = *severity;
        } else if (auto channel = logChannelFromName(entry)) {
            parsed.spec.channelSeverities.insert_or_assign(*channel, LogSeverity::Trace);
        } else {
            parsed.warnings.push_back("'" + std::string(entry) + "' is not a log level or channel; levels are " + levelNames());
        }
        return;
    }
    if (entry.find('=', equals + 1) != std::string_view::npos) {
        parsed.warnings.push_back("'" + std::string(entry) + "' has more than one '='");
        return;
    }
    auto name = string_strip(entry.substr(0, equals));
    auto level = string_strip(entry.substr(equals + 1));
    if (name.empty() && level.empty()) {
        parsed.warnings.push_back("'" + std::string(entry) + "' names no log level or channel");
        return;
    }
    auto severity = level.empty() ? std::make_optional(LogSeverity::Trace) : logSeverityFromName(level);
    if (!severity) {
        parsed.warnings.push_back("'" + std::string(level) + "' in '" + std::string(entry) + "' is not a log level; levels are " + levelNames());
        return;
    }
    if (name.empty()) {
        parsed.spec.defaultSeverity = *severity;
        return;
    }
    auto channel = logChannelFromName(name);
    if (!channel) {
        parsed.warnings.push_back("'" + std::string(name) + "' in '" + std::string(entry) + "' is not a log channel");
        return;
    }
    parsed.spec.channelSeverities.insert_or_assign(*channel, *severity);
}

} // namespace

LogSeverity LogSpec::severityOf(LogChannel channel) const {
    if (auto own = channelSeverities.find(channel); own != channelSeverities.end()) {
        return own->second;
    }
    if (auto parent = logChannelParent(channel)) {
        if (auto inherited = channelSeverities.find(*parent); inherited != channelSeverities.end()) {
            return inherited->second;
        }
    }
    return defaultSeverity;
}

ParsedLogSpec parseLogSpec(std::string_view text) {
    ParsedLogSpec parsed;
    while (true) {
        auto comma = text.find(',');
        auto entry = string_strip(text.substr(0, comma));
        if (!entry.empty()) {
            readEntry(entry, parsed);
        }
        if (comma == std::string_view::npos) {
            return parsed;
        }
        text.remove_prefix(comma + 1);
    }
}

std::string formatLogSpec(const LogSpec &spec) {
    std::string text(logSeverityName(spec.defaultSeverity));
    for (const auto &[channel, severity] : spec.channelSeverities) {
        text += ",";
        text += logChannelName(channel);
        text += "=";
        text += logSeverityName(severity);
    }
    return text;
}

} // namespace reone
