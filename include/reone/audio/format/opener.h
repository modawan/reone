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

#include "reone/system/types.h"

#include "../decoder.h"

namespace reone {

namespace audio {

/** What kind of encoded sound a buffer holds. */
enum class AudioContainer {
    Unknown,
    /** RIFF WAVE, or the games' MP3 wrapper around one. */
    Wav,
    /** An MPEG audio stream, with or without an ID3 tag. */
    Mp3,
    /** Ogg Vorbis. */
    Vorbis,
    /** Ogg Opus, recognised so it can be reported, not decoded. */
    Opus,
    /** FLAC, native or in Ogg. */
    Flac
};

/**
 * What \p data holds, told by its first bytes, never by a file name: mods
 * rename an MP3 or an Ogg to .wav. Unknown when nothing is recognised; a raw
 * MP3 with junk before its first frame is one such.
 */
AudioContainer identifyAudio(const ByteBuffer &data);

/**
 * What a file with extension \p ext ("wav", ".OGG", ...) is taken to hold
 * when its contents are not recognised; Unknown for any other extension.
 */
AudioContainer audioContainerForExtension(std::string ext);

/** The lower-case name of \p container, for messages. */
const char *audioContainerName(AudioContainer container);

/**
 * A decoder for \p data, picked by identifyAudio, or by \p assumed when the
 * contents are not recognised. Nothing when the data holds no samples, as a
 * WAV with no data chunk. Throws ValidationException for data in a format
 * that is not decoded (Opus), or that is not recognised and is assumed
 * Unknown.
 */
std::unique_ptr<IAudioDecoder> openAudio(ByteBuffer data, AudioContainer assumed);

} // namespace audio

} // namespace reone
