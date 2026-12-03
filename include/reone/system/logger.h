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

    void init(LogSeverity minSeverity,
              std::set<LogChannel> enabledChannels,
              std::optional<std::string> filename);

    /** Writes to the given stream rather than a file or the console. */
    void init(LogSeverity minSeverity,
              std::set<LogChannel> enabledChannels,
              std::unique_ptr<std::ostream> stream);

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
        return _enabledChannels.count(channel) > 0;
    }

    /** Whether a message of this channel and severity would be written. */
    bool isEnabled(LogChannel channel, LogSeverity severity) const {
        return _inited && passesFilter(_minSeverity, _enabledChannels, channel, severity);
    }

    /**
     * Whether a message clears a minimum severity and a set of enabled
     * channels. Warnings and errors are written whatever their channel, so
     * the channel set only filters debug and info.
     */
    static bool passesFilter(LogSeverity minSeverity,
                             const std::set<LogChannel> &enabledChannels,
                             LogChannel channel,
                             LogSeverity severity) {
        if (severity < minSeverity) {
            return false;
        }
        return severity >= LogSeverity::Warn || enabledChannels.count(channel) > 0;
    }

    /** Whether messages are written yet; before init they are dropped. */
    bool isInited() const { return _inited; }

    /** The file messages are written to, if init was given one. */
    const std::optional<std::string> &filename() const { return _filename; }

    /** When init ran, in SDL_GetCurrentTime's nanoseconds; lines are stamped relative to it. */
    int64_t initTimeNs() const { return _initTimeNs; }

private:
    LogSeverity _minSeverity {LogSeverity::Warn};
    std::set<LogChannel> _enabledChannels;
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
