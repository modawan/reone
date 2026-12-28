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

#include "reone/system/stream/input.h"

#include "../decoder.h"

namespace reone {

namespace audio {

class IMp3DecoderFactory;

/** What a sound is taken to be where its bytes do not say. */
enum class SoundFormat {
    Mp3,
    Wav,
    Flac,
    Ogg
};

/**
 * A decoder for the sound \p sound holds from where it stands, chosen by what
 * its first bytes say it is: a WAV, the games' wrapped WAV, a FLAC, an Ogg
 * stream, of which Vorbis is decoded, or an MP3. Where they say nothing
 * clear, it is taken to be \p assumed.
 *
 * No more than its first 482 bytes are looked at to choose, and the stream is
 * then put back where it stood. Making the decoder may read on from there, as
 * a WAV is read up to its samples, so where the stream stands on return
 * depends on the decoder. The decoder alone reads the stream from then on,
 * and the stream must outlive it.
 *
 * @param runSize the most one run holds, in bytes: of a WAV's PCM or IMA
 *        ADPCM data, as WavReader takes it, and of the decoded samples of a
 *        FLAC or of Vorbis, as openFlac and openVorbis take it.
 *        WavReader::kWholeRun for no limit: a WAV's whole sound in one
 *        run, the others a block at a time
 * @return the decoder; null for a WAV with no data chunk
 * @throws ValidationException when the bytes are of a kind no decoder here reads
 */
std::unique_ptr<IAudioDecoder> openSound(IInputStream &sound, SoundFormat assumed, uint32_t runSize, IMp3DecoderFactory &mp3DecoderFactory);

} // namespace audio

} // namespace reone
