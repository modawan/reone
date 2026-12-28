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

void markMainThread();
void checkMainThread();

bool isMainThread();

void setThreadName(std::string name);
const std::string &threadName();

/**
 * Starts a thread that runs body, named name in the log, in crash reports and
 * in the system's own tools, which may shorten it. Once installCrashReport has
 * run, a thread started here is set up for it, so a stack overflow on it is
 * reported too. An exception that escapes body ends the process, as on any
 * std::thread, and is reported like any other exception nothing caught.
 */
std::thread startThread(std::string name, std::function<void()> body);

} // namespace reone
