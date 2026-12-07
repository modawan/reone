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

/**
 * The severities a log writes from: a default, and the channels that have one
 * of their own. A child channel without one follows its parent's.
 */
struct LogSpec {
    LogSeverity defaultSeverity {LogSeverity::Info};
    std::map<LogChannel, LogSeverity> channelSeverities {};

    /**
     * The level a channel logs from: its own, or else its parent's, or else the
     * default. Throws std::logic_error for a channel the name table doesn't
     * list.
     */
    LogSeverity severityOf(LogChannel channel) const;
};

/** A spec read from text, and why any of its entries were skipped. */
struct ParsedLogSpec {
    LogSpec spec;
    std::vector<std::string> warnings;
};

/**
 * Reads a spec like "info,script=trace". Entries are separated by commas, and
 * whitespace around an entry or its '=' doesn't matter. A bare level is the
 * default for every channel, "channel=level" gives a channel its own level,
 * and a bare channel, or one with nothing after its '=', logs from trace. An
 * entry with nothing before its '=' sets the default. A later entry for the
 * same channel wins, and names match whatever their case. Without a bare level
 * the default stays info. An entry is skipped, with a warning saying why, when
 * it names no known level or channel, '=' on its own included, or has more
 * than one '='. Throws only if memory runs out.
 */
ParsedLogSpec parseLogSpec(std::string_view text);

/**
 * Writes a spec as parseLogSpec reads it, such as "info,script=trace": the
 * default level, then each channel that has a level of its own, in the order
 * logChannels() lists them. Throws std::logic_error for a channel or severity
 * outside its enum, as the name lookups do.
 */
std::string formatLogSpec(const LogSpec &spec);

} // namespace reone
