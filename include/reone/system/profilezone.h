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

// Marks for the Tracy profiler's timeline. In a build without ENABLE_TRACY the
// macros compile to nothing and ProfileSection does nothing.

#ifdef TRACY_ENABLE

#include <tracy/Tracy.hpp>

// Times the rest of the enclosing scope as a zone called name, which must be
// a string literal.
#define R_PROFILE_ZONE(name) ZoneScopedN(name)

// Shows this run of the enclosing scope's zone under name, a std::string that
// Tracy copies. Statistics still group it under the zone's own name.
#define R_PROFILE_ZONE_NAME(name) ZoneName((name).data(), (name).size())

// Ends the current frame.
#define R_PROFILE_FRAME_MARK() FrameMark

// Adds value, a whole number, to the plot called name, which must be a string
// literal.
#define R_PROFILE_PLOT(name, value) TracyPlot(name, static_cast<int64_t>(value))

// Names the calling thread, which Tracy does for the system's tools as well.
// The main thread goes without: Tracy already knows it, and on Linux its name
// is also the process's.
#define R_PROFILE_THREAD_NAME(name) tracy::SetThreadName(name)

#else

#define R_PROFILE_ZONE(name)
#define R_PROFILE_ZONE_NAME(name)
#define R_PROFILE_FRAME_MARK()
#define R_PROFILE_PLOT(name, value)
#define R_PROFILE_THREAD_NAME(name)

#endif

namespace reone {

// Marks a stretch of the profiler's timeline while it lives. Unlike a zone, it
// can span frames. One that begins before a profiler connects isn't shown.
class ProfileSection : boost::noncopyable {
public:
#ifdef TRACY_ENABLE
    explicit ProfileSection(const std::string &name) :
        _id(TracySectionEnter("%s", name.c_str())) {
    }

    ~ProfileSection() {
        TracySectionLeave(_id);
    }

private:
    uint32_t _id;
#else
    explicit ProfileSection(const std::string &) {
    }
#endif
};

} // namespace reone
