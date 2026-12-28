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

#include "reone/system/stream/input.h"

#include "../decoder.h"

namespace reone {

namespace audio {

/**
 * The most metadata blocks a FLAC may open with. Each is passed over by its
 * length, unread, so this is the most looked at before the sound's first
 * frame, whatever the blocks hold. The number is a choice: a FLAC as it is
 * made opens with a handful.
 */
constexpr int kMostFlacMetadataBlocks = 1024;

/**
 * The most of a FLAC read since it last gave samples. A FLAC that has given
 * none by then is given up: it holds that much that is no sound, or a frame
 * that long. What is read over again counts again. The number is a choice:
 * twice the longest frame the reference encoder makes of two channels.
 */
constexpr size_t kMostFlacReadWithoutSamples = 1024 * 1024;

/**
 * The most of a FLAC read over again between its first frame and its end,
 * in lengths of the FLAC. A frame that does not decode is looked through
 * again for the next one, with what was read on beyond it, so a FLAC
 * damaged in every frame is read over again up to about twice. The number
 * is a choice.
 */
constexpr size_t kMostFlacLengthsReadAgain = 4;

/**
 * A decoder for the FLAC \p flac holds from where it stands: one or two
 * channels of samples of 4 to 32 bits.
 *
 * Samples of more than 8 bits are given as 16-bit samples, and those of 8
 * and fewer as unsigned 8-bit samples: what a WAV of the same sound gives.
 *
 * Opening it reads the FLAC's description and passes over what else comes
 * before its first frame. The decoder reads the stream as it is asked for
 * samples. It alone reads the stream from then on, and the stream must
 * outlive it.
 *
 * A stretch that does not decode is passed over, and the sound goes on with
 * the next frame that does. Where frames are missing, silence takes their
 * place, of five seconds or fifty blocks at most. A frame that is not as the
 * description says ends the sound.
 *
 * Two limits hold what a FLAC can make the decoder read. One call reads no
 * more than kMostFlacReadWithoutSamples, since a call ends with samples.
 * And from the first frame to the end, what is read over again, to look
 * through a frame that did not decode, is in all no more than
 * kMostFlacLengthsReadAgain times the FLAC's length. A FLAC that needs more
 * than either ends there.
 *
 * What the decoder holds does not grow with the sound's length. Its
 * inputBytes() is an estimate of the stored sound that waits to be decoded,
 * and of nothing else held. The rest is the library's working room and the
 * block being given out, which go by the longest block there has been, of
 * 65,535 samples a channel at most, and the silence before the block where
 * frames were missing.
 *
 * @param runSize the most of the decoded sound one run holds, in bytes. A
 *        run is of whole sample frames, of one at least, and never of more
 *        than was decoded at once: a block, with any silence before it.
 * @throws ValidationException when the FLAC is not one this decodes; from
 *         decode(), when the sound ends as above
 * @throws EndOfStreamException when it ends before its first frame
 */
std::unique_ptr<IAudioDecoder> openFlac(IInputStream &flac, uint32_t runSize);

} // namespace audio

} // namespace reone
