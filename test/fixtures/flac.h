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

#include "reone/system/types.h"

namespace reone {

namespace audio {

/** What a FLAC's samples are: how many channels of how many bits, how many a second. */
struct FlacLayout {
    int channels {1};
    int bits {16};
    int sampleRate {44100};
};

/** A sound's samples by channel, each a signed number of the layout's bits. */
using FlacSamples = std::vector<std::vector<int32_t>>;

// A FLAC is its marker, then metadata blocks, of which the stream's
// description is the first, then frames. These make the parts, so that a
// test can put a FLAC together as it likes: whole, cut, or wrong.

inline constexpr std::string_view kFlacMarker {"fLaC"};

/** A metadata block of \p kind holding \p content; \p last when frames follow it. */
std::string flacMetadataBlock(int kind, const std::string &content, bool last);

/**
 * The block that describes the stream. \p totalSamples is how many samples
 * a channel the stream says it has, where nought says it does not know.
 */
std::string flacDescription(const FlacLayout &layout, bool last = true, uint64_t totalSamples = 0);

/**
 * A frame of \p samples, stored as they are, which says of itself that it
 * is of \p layout. \p firstSample is where in the sound its first sample is.
 * Where the samples of each channel are all \p alike, one of them is stored
 * for all, as an encoder stores them.
 */
std::string flacFrame(const FlacLayout &layout, uint64_t firstSample, const FlacSamples &samples, bool alike = false);

/** The frames of \p samples, \p blockSize samples a channel to a frame. */
std::string flacFrames(const FlacLayout &layout, const FlacSamples &samples, size_t blockSize);

/** A whole FLAC of \p samples, with no metadata but its description. */
std::string flacOf(const FlacLayout &layout, const FlacSamples &samples, size_t blockSize);

/**
 * \p count samples a channel that use every bit a sample has, the lowest
 * among them: a different sound for each \p seed.
 */
FlacSamples flacTestSamples(const FlacLayout &layout, size_t count, uint32_t seed = 1);

/** \p count samples a channel of \p samples from the one at \p first. */
FlacSamples flacSamplesFrom(const FlacSamples &samples, size_t first, size_t count);

/** What a decoder is to give for \p samples, worked out by itself. */
ByteBuffer flacDecoded(const FlacLayout &layout, const FlacSamples &samples);

/** A FLAC the reference encoder made, with the samples it was made from. */
struct EncodedFlac {
    std::string name;
    FlacLayout layout;
    std::string bytes;
    FlacSamples samples;
};

/**
 * Sounds encoded by the reference encoder, with prediction and with the
 * two channels of a stereo sound stored as their sum and difference: what a
 * FLAC made here, which stores samples as they are, does not hold.
 */
std::vector<EncodedFlac> encodedFlacs();

} // namespace audio

} // namespace reone
