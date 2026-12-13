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

#include "../clip.h"

namespace reone {

class IOutputStream;

namespace audio {

/**
 * Writes \p clip as a plain PCM WAV, 8-bit unsigned or 16-bit as its runs
 * are, so any decoded sound can be opened by any tool. Throws
 * ValidationException when the clip has no runs, when its runs differ in
 * format (an MP3 that changes rate part-way) or when its samples are too
 * many for a RIFF size.
 */
void writePcmWav(const AudioClip &clip, IOutputStream &out);

} // namespace audio

} // namespace reone
