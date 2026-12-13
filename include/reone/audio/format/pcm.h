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

namespace audio {

/** The most channels a run carries: sources play mono or stereo. */
constexpr int kMaxRunChannels = 2;

/** Where a channel of a multichannel sound is meant to be heard. */
enum class Speaker {
    FrontLeft,
    FrontRight,
    FrontCentre,
    Lfe,
    BackLeft,
    BackRight,
    FrontLeftOfCentre,
    FrontRightOfCentre,
    BackCentre,
    SideLeft,
    SideRight,
    /** A height speaker, or a channel with no agreed place. */
    Other
};

/** The speaker of each channel, in the order the channels are interleaved. */
using ChannelLayout = std::vector<Speaker>;

/**
 * The layout of \p channels WAV channels. A WAVE_FORMAT_EXTENSIBLE channel
 * mask, when there is one, gives a channel to each set bit in bit order;
 * channels past those have no place. Without a mask, the default layouts
 * WAV and FLAC share: L R C, quad, 5.0, 5.1, 6.1, 7.1.
 */
ChannelLayout waveChannelLayout(int channels, uint32_t channelMask = 0);

/** The layout of \p channels Vorbis channels, in the order the Vorbis I specification gives. */
ChannelLayout vorbisChannelLayout(int channels);

/**
 * A run of \p frameCount interleaved 16-bit samples of \p channels channels,
 * stored little-endian. More than two channels are mixed down to stereo by
 * \p layout: a side's own front channels at full level, centre and that
 * side's surrounds at -3 dB, a back centre at -6 dB to both, an unplaced
 * channel at -6 dB to both, and LFE left out. The mix is scaled by the
 * louder side's summed gains, so full-scale input on every channel does not
 * clip.
 */
AudioClip::Frame makeInt16Run(const int16_t *samples, size_t frameCount, int channels, int sampleRate, const ChannelLayout &layout);

/** makeInt16Run with the default WAV layout. */
AudioClip::Frame makeInt16Run(const int16_t *samples, size_t frameCount, int channels, int sampleRate);

} // namespace audio

} // namespace reone
