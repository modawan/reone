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

namespace reone {

enum class SeekOrigin {
    Begin,
    Current,
    End
};

enum class LogSeverity {
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    // A level above every line's severity, so nothing is written.
    Off
};

// Declared in the order of the name table in lognames.cpp, since a spec is
// written out in this order.
enum class LogChannel {
    Global,
    Resources,
    ResourcesLookups,
    Graphics,
    Audio,
    GUI,
    Perception,
    Conversation,
    Combat,
    Script,
    ScriptActions
};

using ByteBuffer = std::vector<char>;

} // namespace reone
