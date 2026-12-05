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

#include "logger.h"
#include "types.h"

namespace reone {

inline void error(const char *message, LogChannel channel = LogChannel::Global) {
    Logger::instance.append(message, channel, LogSeverity::Error);
}

inline void error(const std::string &message, LogChannel channel = LogChannel::Global) {
    error(message.c_str(), channel);
}

inline void warn(const char *message, LogChannel channel = LogChannel::Global) {
    Logger::instance.append(message, channel, LogSeverity::Warn);
}

inline void warn(const std::string &message, LogChannel channel = LogChannel::Global) {
    warn(message.c_str(), channel);
}

inline void info(const char *message, LogChannel channel = LogChannel::Global) {
    Logger::instance.append(message, channel, LogSeverity::Info);
}

inline void info(const std::string &message, LogChannel channel = LogChannel::Global) {
    info(message.c_str(), channel);
}

inline void debug(const char *message, LogChannel channel = LogChannel::Global) {
    Logger::instance.append(message, channel, LogSeverity::Debug);
}

inline void debug(const std::string &message, LogChannel channel = LogChannel::Global) {
    debug(message.c_str(), channel);
}

inline void trace(const char *message, LogChannel channel = LogChannel::Global) {
    Logger::instance.append(message, channel, LogSeverity::Trace);
}

inline void trace(const std::string &message, LogChannel channel = LogChannel::Global) {
    trace(message.c_str(), channel);
}

// The format overloads build their message only when the line will be written.
// Their arguments are still evaluated, so anything costly to compute needs its
// own Logger::instance.isEnabled check.

template <typename... Args>
void error(LogChannel channel, const char *format, const Args &...args) {
    Logger::instance.appendFormatted(channel, LogSeverity::Error, format, args...);
}

template <typename... Args>
void warn(LogChannel channel, const char *format, const Args &...args) {
    Logger::instance.appendFormatted(channel, LogSeverity::Warn, format, args...);
}

template <typename... Args>
void info(LogChannel channel, const char *format, const Args &...args) {
    Logger::instance.appendFormatted(channel, LogSeverity::Info, format, args...);
}

template <typename... Args>
void debug(LogChannel channel, const char *format, const Args &...args) {
    Logger::instance.appendFormatted(channel, LogSeverity::Debug, format, args...);
}

template <typename... Args>
void trace(LogChannel channel, const char *format, const Args &...args) {
    Logger::instance.appendFormatted(channel, LogSeverity::Trace, format, args...);
}

} // namespace reone
