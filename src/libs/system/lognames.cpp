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

#include "reone/system/lognames.h"

namespace reone {

namespace {

struct ChannelName {
    LogChannel channel;
    const char *name;
    std::optional<LogChannel> parent;
};

// Indexed by LogChannel, since both come from the same list.
constexpr ChannelName kChannelNames[] {
#define REONE_LOG_CHANNEL_ENTRY(identifier, name, parent) {LogChannel::identifier, name, parent},
    REONE_LOG_CHANNELS(REONE_LOG_CHANNEL_ENTRY)
#undef REONE_LOG_CHANNEL_ENTRY
};

struct SeverityName {
    LogSeverity severity;
    const char *name;
    const char *label;
};

constexpr SeverityName kSeverityNames[] {
    {LogSeverity::Trace, "trace", "TRACE"},
    {LogSeverity::Debug, "debug", "DEBUG"},
    {LogSeverity::Info, "info", "INFO"},
    {LogSeverity::Warn, "warn", "WARN"},
    {LogSeverity::Error, "error", "ERROR"},
    {LogSeverity::Off, "off", "OFF"}};

const SeverityName &severityEntry(LogSeverity severity) {
    auto it = std::find_if(std::begin(kSeverityNames), std::end(kSeverityNames), [severity](const auto &entry) {
        return entry.severity == severity;
    });
    if (it == std::end(kSeverityNames)) {
        throw std::logic_error("Log severity has no name");
    }
    return *it;
}

const ChannelName &channelEntry(LogChannel channel) {
    auto index = static_cast<std::size_t>(channel);
    if (index >= std::size(kChannelNames)) {
        throw std::logic_error("Log channel has no name");
    }
    return kChannelNames[index];
}

} // namespace

const char *logChannelName(LogChannel channel) {
    return channelEntry(channel).name;
}

std::optional<LogChannel> logChannelParent(LogChannel channel) {
    return channelEntry(channel).parent;
}

std::optional<LogChannel> logChannelFromName(std::string_view name) {
    auto it = std::find_if(std::begin(kChannelNames), std::end(kChannelNames), [name](const auto &entry) {
        return boost::iequals(name, entry.name);
    });
    if (it == std::end(kChannelNames)) {
        return std::nullopt;
    }
    return it->channel;
}

const char *logSeverityName(LogSeverity severity) {
    return severityEntry(severity).name;
}

const char *logSeverityLabel(LogSeverity severity) {
    return severityEntry(severity).label;
}

std::optional<LogSeverity> logSeverityFromName(std::string_view name) {
    auto it = std::find_if(std::begin(kSeverityNames), std::end(kSeverityNames), [name](const auto &entry) {
        return boost::iequals(name, entry.name);
    });
    if (it == std::end(kSeverityNames)) {
        return std::nullopt;
    }
    return it->severity;
}

std::vector<LogChannel> logChannels() {
    std::vector<LogChannel> channels;
    std::transform(std::begin(kChannelNames), std::end(kChannelNames), std::back_inserter(channels), [](const auto &entry) {
        return entry.channel;
    });
    return channels;
}

std::vector<LogSeverity> logSeverities() {
    std::vector<LogSeverity> severities;
    std::transform(std::begin(kSeverityNames), std::end(kSeverityNames), std::back_inserter(severities), [](const auto &entry) {
        return entry.severity;
    });
    return severities;
}

std::string logSeverityNames() {
    std::string names;
    for (auto severity : logSeverities()) {
        if (!names.empty()) {
            names += ", ";
        }
        names += logSeverityName(severity);
    }
    return names;
}

} // namespace reone
