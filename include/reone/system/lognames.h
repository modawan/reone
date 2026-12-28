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

#include "types.h"

namespace reone {

/** The name a channel goes by in log lines and in options, such as "script". */
const char *logChannelName(LogChannel channel);

/**
 * The channel whose level a channel follows when it has none of its own, such
 * as script for script.actions, or none for a channel at the top. Throws
 * std::logic_error for a channel the name table doesn't list.
 */
std::optional<LogChannel> logChannelParent(LogChannel channel);

/**
 * The channel a name stands for, whatever its case, or none when no channel
 * goes by it.
 */
std::optional<LogChannel> logChannelFromName(std::string_view name);

/** The name a severity goes by in options, such as "debug". */
const char *logSeverityName(LogSeverity severity);

/** The label a severity has in log lines, such as "DEBUG". */
const char *logSeverityLabel(LogSeverity severity);

/**
 * The severity a name stands for, whatever its case, or none when no severity
 * goes by it.
 */
std::optional<LogSeverity> logSeverityFromName(std::string_view name);

/** Every log channel, in the order the name table lists them. */
std::vector<LogChannel> logChannels();

/** Every log severity, lowest first. */
std::vector<LogSeverity> logSeverities();

/** Every severity's name, lowest first, as "trace, debug, ..., off". */
std::string logSeverityNames();

} // namespace reone
