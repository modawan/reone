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

// A child comes right after its parent, so lists built from the table keep a
// parent's children under it. Children go one level deep, and a child's name is
// its parent's, a dot and its own.
constexpr ChannelName kChannelNames[] {
    {LogChannel::Global, "global", {}},
    {LogChannel::Resources, "resources", {}},
    {LogChannel::ResourcesLookups, "resources.lookups", LogChannel::Resources},
    {LogChannel::Graphics, "graphics", {}},
    {LogChannel::Audio, "audio", {}},
    {LogChannel::GUI, "gui", {}},
    {LogChannel::Perception, "perception", {}},
    {LogChannel::Conversation, "conversation", {}},
    {LogChannel::Combat, "combat", {}},
    {LogChannel::Script, "script", {}},
    {LogChannel::ScriptActions, "script.actions", LogChannel::Script}};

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
    auto it = std::find_if(std::begin(kChannelNames), std::end(kChannelNames), [channel](const auto &entry) {
        return entry.channel == channel;
    });
    if (it == std::end(kChannelNames)) {
        throw std::logic_error("Log channel has no name");
    }
    return *it;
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

} // namespace reone
