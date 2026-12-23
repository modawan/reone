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

#include "clip.h"

namespace reone {

namespace audio {

/**
 * Turns one encoded sound into samples, a run at a time. Each run carries its
 * own format, so a sound may change format part-way.
 */
class IAudioDecoder {
public:
    virtual ~IAudioDecoder() = default;

    /**
     * The next run of samples, or nothing once the sound has ended. A run
     * may hold no samples: the decoder has read a good way through the sound
     * without coming to any, and gives its caller the chance to stop.
     */
    virtual std::optional<AudioClip::Frame> decode() = 0;

    /** Starts the sound over: the next run is its first again. */
    virtual void rewind() = 0;

    /** How many bytes of the sound as it is stored the decoder holds to decode from. */
    virtual size_t inputBytes() const { return 0; }
};

} // namespace audio

} // namespace reone
