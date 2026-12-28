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

struct VorbisLayout {
    int channels {1};
    int sampleRate {44100};
};

/** A sound's samples by channel, full scale being one. */
using VorbisSamples = std::vector<std::vector<float>>;

/** \p count samples a channel, a tone of its own in each. */
VorbisSamples vorbisTestSamples(int channels, size_t count);

/**
 * The pages of an Ogg stream of \p samples as Vorbis, first those of its
 * three headers and then one for each packet. \p commentsSize is about how many bytes of comments it has.
 */
std::vector<std::string> vorbisPages(const VorbisLayout &layout, const VorbisSamples &samples, int serial = 1, size_t commentsSize = 0);

/** \p pages one after another, from the one at \p first. */
std::string joined(const std::vector<std::string> &pages, size_t first = 0);

/** The pages of an Ogg stream of \p packets, each opening a page. */
std::vector<std::string> oggPages(const std::vector<std::string> &packets, int serial);

/** A Vorbis identification header, and one with comments that say nothing. */
std::string vorbisFirstHeader(const VorbisLayout &layout);
std::string vorbisNoComments();

/**
 * A Vorbis setup header as far as its codebooks go: \p codebooks of them,
 * each of \p codewords codewords, a power of two, of \p dimensions values.
 */
std::string vorbisSetupOfCodebooks(int codebooks, int codewords, int dimensions);

} // namespace audio

} // namespace reone
