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

#include "reone/audio/format/opener.h"

#include "reone/audio/format/flacdecoder.h"
#include "reone/audio/format/mp3decoder.h"
#include "reone/audio/format/vorbisdecoder.h"
#include "reone/audio/format/wavreader.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"

namespace reone {

namespace audio {

namespace {

bool startsWith(const ByteBuffer &data, size_t offset, std::string_view magic) {
    return data.size() >= offset + magic.size() &&
           std::equal(magic.begin(), magic.end(), data.begin() + offset);
}

// An Ogg page header is 27 bytes, then a segment table of as many bytes as
// its last byte gives. The first page holds the first packet of the stream,
// which names the codec.
constexpr size_t kOggPageHeaderSize = 27;

constexpr size_t kId3HeaderSize = 10;

} // namespace

AudioContainer identifyAudio(const ByteBuffer &data) {
    // The games' wrapper starts with an MPEG frame header, one that LAME also
    // writes for 22 kHz mono at 48 kbps. It is the wrapper only when the
    // wrapped RIFF header's "WAVE" follows at 0x1de; otherwise it is an MP3.
    if (startsWith(data, 0, "\xff\xf3\x60\xc4") && startsWith(data, 0x1de, "WAVE")) {
        return AudioContainer::Wav;
    }
    if (startsWith(data, 0, "RIFF") && startsWith(data, 8, "WAVE")) {
        return AudioContainer::Wav;
    }
    if (startsWith(data, 0, "fLaC")) {
        return AudioContainer::Flac;
    }
    if (startsWith(data, 0, "OggS")) {
        if (data.size() < kOggPageHeaderSize) {
            return AudioContainer::Unknown;
        }
        size_t packet = kOggPageHeaderSize + static_cast<uint8_t>(data[kOggPageHeaderSize - 1]);
        if (startsWith(data, packet, "\x01vorbis")) {
            return AudioContainer::Vorbis;
        }
        if (startsWith(data, packet, "OpusHead")) {
            return AudioContainer::Opus;
        }
        if (startsWith(data, packet, "\x7f"
                                     "FLAC")) {
            return AudioContainer::Flac;
        }
        return AudioContainer::Unknown;
    }
    if (startsWith(data, 0, "ID3") && data.size() >= kId3HeaderSize) {
        // An ID3v2 tag can open an MP3 or, from some taggers, a FLAC. Its
        // size is four 7-bit bytes, a footer flag adds ten more.
        size_t size = 0;
        for (int i = 6; i < 10; ++i) {
            size = (size << 7) | (static_cast<uint8_t>(data[i]) & 0x7f);
        }
        size += kId3HeaderSize;
        if (static_cast<uint8_t>(data[5]) & 0x10) {
            size += kId3HeaderSize;
        }
        if (startsWith(data, size, "fLaC")) {
            return AudioContainer::Flac;
        }
        return AudioContainer::Mp3;
    }
    // An MPEG audio frame header: eleven set sync bits, then a version other
    // than the reserved one and a layer other than the reserved one.
    if (data.size() >= 2) {
        auto b0 = static_cast<uint8_t>(data[0]);
        auto b1 = static_cast<uint8_t>(data[1]);
        if (b0 == 0xff && (b1 & 0xe0) == 0xe0 && (b1 & 0x18) != 0x08 && (b1 & 0x06) != 0) {
            return AudioContainer::Mp3;
        }
    }
    return AudioContainer::Unknown;
}

AudioContainer audioContainerForExtension(std::string ext) {
    if (!ext.empty() && ext[0] == '.') {
        ext.erase(0, 1);
    }
    boost::to_lower(ext);
    if (ext == "wav") {
        return AudioContainer::Wav;
    }
    if (ext == "mp3") {
        return AudioContainer::Mp3;
    }
    if (ext == "ogg") {
        return AudioContainer::Vorbis;
    }
    if (ext == "flac") {
        return AudioContainer::Flac;
    }
    return AudioContainer::Unknown;
}

const char *audioContainerName(AudioContainer container) {
    switch (container) {
    case AudioContainer::Wav:
        return "wav";
    case AudioContainer::Mp3:
        return "mp3";
    case AudioContainer::Vorbis:
        return "vorbis";
    case AudioContainer::Opus:
        return "opus";
    case AudioContainer::Flac:
        return "flac";
    default:
        return "unknown";
    }
}

std::unique_ptr<IAudioDecoder> openAudio(ByteBuffer data, AudioContainer assumed) {
    auto container = identifyAudio(data);
    if (container == AudioContainer::Unknown) {
        container = assumed;
    }
    switch (container) {
    case AudioContainer::Wav: {
        auto stream = MemoryInputStream(data);
        auto mp3DecoderFactory = Mp3DecoderFactory();
        return WavReader(stream, mp3DecoderFactory).load();
    }
    case AudioContainer::Mp3:
        return std::make_unique<Mp3Decoder>(std::move(data));
    case AudioContainer::Vorbis:
        return std::make_unique<VorbisDecoder>(std::move(data));
    case AudioContainer::Flac:
        return std::make_unique<FlacDecoder>(std::move(data));
    case AudioContainer::Opus:
        throw ValidationException("Audio: Opus is not supported");
    default:
        throw ValidationException("Audio: unrecognised format");
    }
}

} // namespace audio

} // namespace reone
