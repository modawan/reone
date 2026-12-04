/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include "checkutil.h"
#include "types.h"

namespace reone {

class Logger : boost::noncopyable {
public:
    static Logger instance;

    ~Logger() {
        deinit();
    }

    /**
     * Writes warnings and errors from minSeverity up on any channel, and
     * trace, debug and info on the enabled channels from minSeverity up.
     * setChannelSeverity gives a channel a severity of its own.
     */
    void init(LogSeverity minSeverity,
              const std::set<LogChannel> &enabledChannels,
              std::optional<std::string> filename);

    /** Writes to the given stream rather than a file or the console. */
    void init(LogSeverity minSeverity,
              const std::set<LogChannel> &enabledChannels,
              std::unique_ptr<std::ostream> stream);

    /**
     * Writes a channel's lines from the given severity up, warnings and errors
     * included, and enables the channel if it wasn't. Call it after init and
     * before other threads log, since the filter reads the severities without
     * a lock.
     */
    void setChannelSeverity(LogChannel channel, LogSeverity severity) {
        _channelSeverities.insert_or_assign(channel, severity);
    }

    void append(std::string message,
                LogChannel channel,
                LogSeverity severity);

    /**
     * Formats a message with boost::format and appends it, but only when the
     * channel and severity would be written, so a line that's off builds
     * nothing. The caller still evaluates the arguments. Throws what
     * boost::format throws when the arguments don't match the format.
     */
    template <typename... Args>
    void appendFormatted(LogChannel channel, LogSeverity severity, const char *format, const Args &...args) {
        if (!isEnabled(channel, severity)) {
            return;
        }
        boost::format message(format);
        static_cast<void>((message % ... % args));
        append(message.str(), channel, severity);
    }

    /** Writes out every line buffered so far, from any thread. */
    void flush();

    bool isChannelEnabled(LogChannel channel) const {
        return _channelSeverities.count(channel) > 0;
    }

    /** Whether a message of this channel and severity would be written. */
    bool isEnabled(LogChannel channel, LogSeverity severity) const {
        return _inited && passesFilter(_minSeverity, _channelSeverities, channel, severity);
    }

    /**
     * Whether a message clears its channel's own severity. That decides
     * everything on an enabled channel, warnings and errors included. Any
     * other channel writes only warnings and errors, from minSeverity up.
     */
    static bool passesFilter(LogSeverity minSeverity,
                             const std::map<LogChannel, LogSeverity> &channelSeverities,
                             LogChannel channel,
                             LogSeverity severity) {
        auto it = channelSeverities.find(channel);
        if (it != channelSeverities.end()) {
            return severity >= it->second;
        }
        return severity >= LogSeverity::Warn && severity >= minSeverity;
    }

    /** Whether messages are written yet; before init they are dropped. */
    bool isInited() const { return _inited; }

    /** The file messages are written to, if init was given one. */
    const std::optional<std::string> &filename() const { return _filename; }

    /** When init ran, in SDL_GetCurrentTime's nanoseconds; lines are stamped relative to it. */
    int64_t initTimeNs() const { return _initTimeNs; }

private:
    LogSeverity _minSeverity {LogSeverity::Warn};
    std::map<LogChannel, LogSeverity> _channelSeverities;
    std::unique_ptr<std::ostream> _stream;
    std::optional<std::string> _filename;
    bool _inited {false};

    // Lines from every thread go into one buffer in the order they are
    // appended, so the file reads in that order.
    std::ostringstream _buffer;
    // Guards _buffer and _stream together, so a line can't land in the
    // buffer while another thread is writing the buffer out.
    std::mutex _mutex;

    int64_t _initTimeNs {0};

    void deinit();
    void writeBuffer();
};

} // namespace reone
