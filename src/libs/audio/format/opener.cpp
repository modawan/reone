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

namespace reone {

namespace audio {

namespace {

/** What a sound's first bytes say it is. */
enum class Content {
    Wav,
    Mp3,
    Ogg,
    Flac,
    Unclear
};

// The games wrap some WAVs behind these four bytes, with the WAV's own RIFF
// header at a fixed place after them. The same four bytes open an MP3 frame,
// 22 kHz mono at 48 kbps, so only the RIFF header tells the wrapper.
constexpr std::string_view kWrapperStart {"\xff\xf3\x60\xc4", 4};
constexpr size_t kWrappedRiff = 0x1d6;
constexpr size_t kWrappedWave = 0x1de;

/** The most of a sound looked at: up to the end of the wrapped WAV's "WAVE". */
constexpr size_t kMostLookedAt = kWrappedWave + 4;

/** The first bytes of a sound, read as far as they are needed. */
class Head {
public:
    explicit Head(IInputStream &sound) :
        _sound(sound) {
    }

    /** Whether the sound holds \p text at \p offset. */
    bool holds(size_t offset, std::string_view text) {
        return has(offset + text.size()) && std::string_view(_bytes.data() + offset, text.size()) == text;
    }

    /**
     * Whether the sound opens with an MPEG audio frame header: the sync
     * bits, then a version, layer, bit rate and sample rate none of which is
     * a value libmad refuses a header for.
     */
    bool opensWithMpegHeader() {
        if (!has(4)) {
            return false;
        }
        auto b = reinterpret_cast<const uint8_t *>(_bytes.data());
        return b[0] == 0xff && (b[1] & 0xe0) == 0xe0 &&
               (b[1] & 0x18) != 0x08 && // version
               (b[1] & 0x06) != 0 &&    // layer
               (b[2] & 0xf0) != 0xf0 && // bit rate
               (b[2] & 0x0c) != 0x0c;   // sample rate
    }

private:
    IInputStream &_sound;
    std::array<char, kMostLookedAt> _bytes;
    size_t _size {0};

    /** Whether the sound is \p size bytes long at least; reads that far, if it has to. */
    bool has(size_t size) {
        // A stream may give less than is asked of it before its end.
        while (_size < size) {
            int read = _sound.read(_bytes.data() + _size, static_cast<int>(size - _size));
            if (read <= 0) {
                return false;
            }
            _size += static_cast<size_t>(read);
        }
        return true;
    }
};

Content contentOf(IInputStream &sound) {
    Head head(sound);
    if (head.holds(0, "RIFF")) {
        return head.holds(8, "WAVE") ? Content::Wav : Content::Unclear;
    }
    if (head.holds(0, kWrapperStart) && head.holds(kWrappedRiff, "RIFF") && head.holds(kWrappedWave, "WAVE")) {
        return Content::Wav;
    }
    if (head.holds(0, "OggS")) {
        return Content::Ogg;
    }
    if (head.holds(0, "fLaC")) {
        return Content::Flac;
    }
    // An ID3 tag is said nothing of: what follows it may be in any format.
    if (head.opensWithMpegHeader()) {
        return Content::Mp3;
    }
    return Content::Unclear;
}

} // namespace

std::unique_ptr<IAudioDecoder> openSound(IInputStream &sound, SoundFormat assumed, uint32_t runSize, IMp3DecoderFactory &mp3DecoderFactory) {
    const size_t start = sound.position();
    auto content = contentOf(sound);
    sound.seek(static_cast<int64_t>(start));

    if (content == Content::Unclear) {
        switch (assumed) {
        case SoundFormat::Mp3:
            content = Content::Mp3;
            break;
        case SoundFormat::Wav:
            content = Content::Wav;
            break;
        case SoundFormat::Flac:
            content = Content::Flac;
            break;
        case SoundFormat::Ogg:
            content = Content::Ogg;
            break;
        }
    }
    switch (content) {
    case Content::Ogg:
        // Of what an Ogg stream may hold, Vorbis is decoded.
        return openVorbis(sound, runSize);
    case Content::Flac:
        // What says it is a FLAC is decoded as one or not at all.
        return openFlac(sound, runSize);
    case Content::Mp3:
        return mp3DecoderFactory.create(sound);
    default:
        return WavReader(sound, mp3DecoderFactory, runSize).load();
    }
}

} // namespace audio

} // namespace reone
