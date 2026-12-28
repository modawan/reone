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
 * The most codewords one codebook of a Vorbis sound may have, and the most
 * numbers all of its codebooks may stand for. A few bytes can say that a
 * codebook is of millions, and the library makes room for them as it is told
 * to, some of it on the stack. The numbers are a choice: the reference
 * encoder makes codebooks of up to 6,561 codewords.
 */
constexpr int kMostVorbisCodewords = 16384;
constexpr int kMostVorbisCodebookValues = 1024 * 1024;

/**
 * The most bytes one packet of a Vorbis sound may be of, the comments aside.
 * It is held whole until its last byte is read. The number is a choice: a
 * packet as it is made is of a few thousand.
 */
constexpr size_t kMostVorbisPacketSize = 1024 * 1024;

/**
 * The most of the stream read in one go without coming to a sample. The
 * decoder then gives a run of none, so that its caller can stop. The number
 * is a choice.
 */
constexpr size_t kMostVorbisReadAtOnce = 256 * 1024;

/**
 * A decoder for the Vorbis sound that \p ogg, an Ogg stream, holds from where
 * it stands: one or two channels, given as 16-bit samples.
 *
 * Opening it reads up to the header that says how many channels and what
 * rate the sound has. The other headers are read as the first samples are
 * asked for. The comments, which can hold a picture, are passed over and
 * never held. The decoder alone reads the stream from then on, and the
 * stream must outlive it.
 *
 * Of several streams side by side, the first that is Vorbis is decoded. Of
 * several one after another, each is, in its own layout.
 *
 * What is damaged is passed over, and the sound goes on with what follows.
 * A sound that is cut short is decoded up to there.
 *
 * What the decoder holds does not grow with the sound's length.
 *
 * @param runSize the most of the decoded sound one run holds, in bytes. A
 *        run is of whole sample frames, of one at least, and never of more
 *        than a packet gives.
 * @throws ValidationException when it holds no Vorbis sound that this
 *         decodes; from decode(), when that is found further on
 * @throws EndOfStreamException when it ends before its first sample
 */
std::unique_ptr<IAudioDecoder> openVorbis(IInputStream &ogg, uint32_t runSize);

} // namespace audio

} // namespace reone
