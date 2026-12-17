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

#include "logspec.h"
#include "types.h"

namespace reone {

class Logger : boost::noncopyable {
public:
    /** Takes a line's channel, severity and message, on the thread that logged it. */
    using Listener = void (*)(LogChannel channel, LogSeverity severity, const std::string &message);

    static Logger instance;

    ~Logger() {
        deinit();
    }

    /**
     * Writes each channel's lines from the level the spec gives it: its own,
     * or else its parent's, or else the default. A file, when given, is
     * emptied and then appended to; without one, lines go to std::clog. Call
     * it before other threads log, since they read what it sets up without a
     * lock. Throws ValidationException when the logger is already initialized.
     */
    void init(const LogSpec &spec, std::optional<std::string> filename);

    /** Writes to the given stream rather than a file or the console. */
    void init(const LogSpec &spec, std::unique_ptr<std::ostream> stream);

    /**
     * Sets every channel's level from a new spec, as init does, replacing
     * the old one whole. Other threads can log meanwhile; a line logged while
     * it runs is checked against its channel's old level or its new one.
     */
    void setSpec(const LogSpec &spec);

    /** The spec the levels come from, as init or setSpec last set it. */
    LogSpec spec() const;

    /**
     * Sets the least severe level whose lines carry a backtrace after their
     * message, error until it's called. A line logged inside a catch block
     * carries where the exception was thrown, where the build records that,
     * and any other line the stack it was logged from. Other threads can log
     * meanwhile.
     */
    void setBacktraceSeverity(LogSeverity severity);

    /**
     * Passes every line written from here on to the listener as well, without
     * its time or backtrace. The listener must not log. Call it before other
     * threads log, since they read it without a lock.
     */
    void setListener(Listener listener) { _listener = listener; }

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

    /** Whether a message of this channel and severity would be written. */
    bool isEnabled(LogChannel channel, LogSeverity severity) const {
        return _inited && severity >= _levels[static_cast<std::size_t>(channel)].load(std::memory_order_relaxed);
    }

    /** Whether messages are written yet; before init they are dropped. */
    bool isInited() const { return _inited; }

    /** The file messages are written to, if init was given one. */
    const std::optional<std::string> &filename() const { return _filename; }

    /** When init ran, in SDL_GetCurrentTime's nanoseconds; lines are stamped relative to it. */
    int64_t initTimeNs() const { return _initTimeNs; }

private:
    // Each channel's level, parents already applied, indexed by channel.
    // setSpec stores them and isEnabled loads them, both relaxed, since a
    // level is read on its own and nothing else is published with it.
    std::array<std::atomic<LogSeverity>, kLogChannelCount> _levels {};
    // The spec the levels come from. Guarded by _specMutex, which setSpec
    // also holds while it stores the levels, so two setSpec calls can't
    // interleave.
    LogSpec _spec;
    mutable std::mutex _specMutex;
    // setBacktraceSeverity stores it and append loads it, both relaxed, as
    // the levels are.
    std::atomic<LogSeverity> _backtraceSeverity {LogSeverity::Error};
    Listener _listener {nullptr};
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
