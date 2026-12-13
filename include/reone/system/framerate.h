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

namespace reone {

// Behaviour given per frame runs at any frame rate as it does at this one, a
// common display refresh rate. A figure per frame becomes one per second at
// this rate.
inline constexpr float kReferenceFrameRate = 60.0f;

// A frame at kReferenceFrameRate, in seconds. A fixed step lasts this long.
inline constexpr float kReferenceFrameTime = 1.0f / kReferenceFrameRate;

} // namespace reone
