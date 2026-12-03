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

#include "reone/system/logger.h"
#include "reone/system/threadutil.h"

#include <SDL3/SDL_time.h>

namespace reone {

static const std::unordered_map<LogSeverity, std::string> kSeverityToName {
    {LogSeverity::Error, "ERROR"},
    {LogSeverity::Warn, "WARN"},
    {LogSeverity::Info, "INFO"},
    {LogSeverity::Debug, "DEBUG"}};

static const std::unordered_map<LogChannel, std::string> kChannelToName {
    {LogChannel::Global, "global"},
    {LogChannel::Resources, "resources"},
    {LogChannel::Resources2, "resources"},
    {LogChannel::Graphics, "graphics"},
    {LogChannel::Audio, "audio"},
    {LogChannel::GUI, "gui"},
    {LogChannel::Perception, "perception"},
    {LogChannel::Conversation, "conversation"},
    {LogChannel::Combat, "combat"},
    {LogChannel::Script, "script"},
    {LogChannel::Script2, "script"},
    {LogChannel::Script3, "script"}};

static constexpr int kBufferSize = 512;

Logger Logger::instance;

void Logger::init(LogSeverity minSeverity,
                  std::set<LogChannel> enabledChannels,
                  std::optional<std::string> filename) {
    if (filename) {
        // The crash report appends to the same file through a handle of its
        // own, and appending keeps either from overwriting the other.
        std::ofstream truncated(*filename);
        truncated.close();
        init(minSeverity, std::move(enabledChannels), std::make_unique<std::ofstream>(*filename, std::ios::app));
        _filename = std::move(filename);
    } else {
        init(minSeverity, std::move(enabledChannels), std::make_unique<std::ostream>(std::clog.rdbuf()));
    }
}

void Logger::init(LogSeverity minSeverity,
                  std::set<LogChannel> enabledChannels,
                  std::unique_ptr<std::ostream> stream) {
    checkThat(!_inited, "Logger already initialized");
    _minSeverity = minSeverity;
    _enabledChannels = std::move(enabledChannels);
    _stream = std::move(stream);
    SDL_GetCurrentTime(&_initTimeNs);
    _inited = true;
}

void Logger::deinit() {
    if (!_inited) {
        return;
    }
    std::lock_guard<std::mutex> lock {_mutex};
    writeBuffer();
    _inited = false;
}

void Logger::append(std::string message,
                    LogChannel channel,
                    LogSeverity severity) {
    if (!isEnabled(channel, severity)) {
        return;
    }

    // Print time in seconds from the start of the program (from the logger
    // initialization).
    int64_t timeNs = 0;
    SDL_GetCurrentTime(&timeNs);
    int64_t timeMs = (timeNs - _initTimeNs) / 1000000;

    // Formatted before taking the lock, so a line is stamped a moment before
    // it is placed. Two threads' lines can sit slightly out of time order,
    // never out of the order they were placed in.
    auto formatted = str(boost::format("%1%.%2$03d %3$5s [%4%][%5%] %6%\n") %
                         (timeMs / 1000) % (timeMs % 1000) %
                         kSeverityToName.at(severity) %
                         threadName() %
                         kChannelToName.at(channel) %
                         message);
    std::lock_guard<std::mutex> lock {_mutex};
    _buffer.write(&formatted[0], formatted.length());
    // Info and above go out at once, with every line buffered before them
    // from any thread, so they survive a crash that follows. Only debug
    // lines wait in the buffer.
    if (severity >= LogSeverity::Info || _buffer.tellp() >= kBufferSize) {
        writeBuffer();
    }
}

void Logger::flush() {
    if (!_inited) {
        return;
    }
    std::lock_guard<std::mutex> lock {_mutex};
    writeBuffer();
}

// Called with _mutex held.
void Logger::writeBuffer() {
    if (!_stream || _buffer.tellp() == 0) {
        return;
    }
    auto str = _buffer.str();
    _stream->write(&str[0], str.length());
    _stream->flush();
    _buffer.str("");
}

} // namespace reone
