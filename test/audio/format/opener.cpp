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

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/audio/format/mp3decoder.h"
#include "reone/audio/format/opener.h"
#include "reone/audio/format/wavreader.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"

#include "../../fixtures/audio.h"

using namespace reone;
using namespace reone::audio;

using testing::_;

namespace {

// A mono 8-bit PCM WAV at 11,025 Hz holding the given samples.
std::string pcmWav(const std::string &samples) {
    return StringBuilder()
        .append("RIFF")
        .append("\x00\x00\x00\x00", 4)
        .append("WAVE")
        .append("fmt ")
        .append("\x10\x00\x00\x00", 4)
        .append("\x01\x00", 2)         // PCM
        .append("\x01\x00", 2)         // mono
        .append("\x11\x2b\x00\x00", 4) // sample rate
        .append("\x00\x00\x00\x00", 4) // byte rate
        .append("\x01\x00", 2)         // block align
        .append("\x08\x00", 2)         // bits per sample
        .append("data")
        .append(std::string {static_cast<char>(samples.size()), '\0', '\0', '\0'})
        .append(samples)
        .string();
}

// The games' wrapped WAV: the four bytes that open it, then the WAV's own
// RIFF header at 0x1d6.
std::string wrappedWav(const std::string &samples) {
    return StringBuilder()
        .append("\xff\xf3\x60\xc4", 4)
        .append('\x00', 0x1d6 - 4)
        .append(pcmWav(samples))
        .string();
}

// Silent MPEG-2 Layer III frames, 22,050 Hz mono at 48 kbps: they open with
// the same four bytes as the wrapped WAV.
std::string silentMpegFrames(int count) {
    std::string frames;
    for (int i = 0; i < count; ++i) {
        frames.append("\xff\xf3\x60\xc4", 4);
        frames.append(156 - 4, '\0');
    }
    return frames;
}

/** Counts the bytes read from it. */
class CountingStream : public MemoryInputStream {
public:
    explicit CountingStream(std::string &bytes) :
        MemoryInputStream(bytes) {
    }

    int read(char *buf, int length) override {
        int count = MemoryInputStream::read(buf, length);
        bytesRead += std::max(count, 0);
        return count;
    }

    size_t bytesRead {0};
};

} // namespace

TEST(SoundOpener, should_decode_a_wav_named_as_an_mp3_as_a_wav) {
    // given
    auto bytes = pcmWav("\x10\x20");
    auto sound = MemoryInputStream(bytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);

    // when
    auto decoder = openSound(sound, SoundFormat::Mp3, WavReader::kWholeRun, mp3DecoderFactory);

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto clip = AudioClip::decodeWhole(*decoder);
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(11025, clip->getFrame(0).format.sampleRate);
}

TEST(SoundOpener, should_decode_an_mp3_that_opens_as_the_wrapped_wav_does_as_an_mp3_looking_no_further_than_the_wrapper_would_need) {
    // given MPEG frames named as a WAV, longer than the wrapper's header
    auto bytes = silentMpegFrames(5);
    auto sound = CountingStream(bytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    size_t readBeforeDecoder = 0;
    EXPECT_CALL(mp3DecoderFactory, create(_)).WillOnce([&](IInputStream &mp3) {
        readBeforeDecoder = sound.bytesRead;
        EXPECT_EQ(0ll, mp3.position());
        return Mp3DecoderFactory().create(mp3);
    });

    // when
    auto decoder = openSound(sound, SoundFormat::Wav, WavReader::kWholeRun, mp3DecoderFactory);

    // then
    EXPECT_LE(readBeforeDecoder, 0x1e2ll);
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto clip = AudioClip::decodeWhole(*decoder);
    ASSERT_EQ(5, clip->getFrameCount());
    EXPECT_EQ(22050, clip->getFrame(0).format.sampleRate);
}

TEST(SoundOpener, should_take_the_wrapped_wav_only_with_both_its_riff_and_its_wave) {
    // given
    auto whole = wrappedWav("\x10\x20");
    auto cut = whole.substr(0, 0x1e1);
    auto noRiff = whole;
    noRiff[0x1d6] = 'X';
    auto mp3DecoderFactory = MockMp3DecoderFactory();

    // expect the whole one to be the WAV
    {
        auto sound = MemoryInputStream(whole);
        EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);
        auto decoder = openSound(sound, SoundFormat::Wav, WavReader::kWholeRun, mp3DecoderFactory);
        ASSERT_TRUE(static_cast<bool>(decoder));
        EXPECT_EQ(11025, AudioClip::decodeWhole(*decoder)->getFrame(0).format.sampleRate);
        testing::Mock::VerifyAndClearExpectations(&mp3DecoderFactory);
    }
    // and one cut inside "WAVE", or without "RIFF", to be what its first bytes are, an MP3
    for (auto *bytes : {&cut, &noRiff}) {
        auto sound = MemoryInputStream(*bytes);
        EXPECT_CALL(mp3DecoderFactory, create(_)).Times(1);
        openSound(sound, SoundFormat::Wav, WavReader::kWholeRun, mp3DecoderFactory);
        testing::Mock::VerifyAndClearExpectations(&mp3DecoderFactory);
    }
}

TEST(SoundOpener, should_decode_a_wrapped_wav_from_where_the_stream_stands_and_start_it_over_there) {
    // given a wrapped WAV with sixteen bytes before it
    auto bytes = std::string(16, '\x7f') + wrappedWav("\x10\x20\x30");
    auto sound = MemoryInputStream(bytes);
    sound.seek(16, SeekOrigin::Begin);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);

    // when
    auto decoder = openSound(sound, SoundFormat::Wav, WavReader::kWholeRun, mp3DecoderFactory);

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        auto run = decoder->decode();
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ("\x10\x20\x30", std::string(run->samples.begin(), run->samples.end()));
        EXPECT_FALSE(decoder->decode().has_value());
        decoder->rewind();
    }
}

TEST(SoundOpener, should_refuse_ogg_and_flac_whatever_the_format_assumed) {
    // given
    auto ogg = std::string("OggS") + std::string(60, '\0');
    auto flac = std::string("fLaC") + std::string(60, '\0');
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);

    // expect
    auto oggSound = MemoryInputStream(ogg);
    EXPECT_THROW(openSound(oggSound, SoundFormat::Mp3, WavReader::kWholeRun, mp3DecoderFactory), ValidationException);
    auto flacSound = MemoryInputStream(flac);
    EXPECT_THROW(openSound(flacSound, SoundFormat::Wav, WavReader::kWholeRun, mp3DecoderFactory), ValidationException);
}

TEST(SoundOpener, should_take_a_sound_that_opens_with_an_id3_tag_to_be_in_the_format_assumed) {
    // given
    auto bytes = std::string("ID3\x04\x00\x00\x00\x00\x00\x00", 10) + silentMpegFrames(2);
    auto mp3DecoderFactory = MockMp3DecoderFactory();

    // expect a WAV to be read as one
    {
        auto sound = MemoryInputStream(bytes);
        EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);
        EXPECT_THROW(openSound(sound, SoundFormat::Wav, WavReader::kWholeRun, mp3DecoderFactory), ValidationException);
        testing::Mock::VerifyAndClearExpectations(&mp3DecoderFactory);
    }
    // and an MP3 as one
    {
        auto sound = MemoryInputStream(bytes);
        EXPECT_CALL(mp3DecoderFactory, create(_)).Times(1);
        openSound(sound, SoundFormat::Mp3, WavReader::kWholeRun, mp3DecoderFactory);
    }
}

TEST(SoundOpener, should_give_a_wavs_samples_in_runs_of_the_size_asked_for) {
    // given
    auto bytes = pcmWav("\x10\x20\x30\x40");
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto runsOf = [&](uint32_t runSize) {
        auto sound = MemoryInputStream(bytes);
        auto decoder = openSound(sound, SoundFormat::Wav, runSize, mp3DecoderFactory);
        int runs = 0;
        while (decoder->decode()) {
            ++runs;
        }
        return runs;
    };

    // expect
    EXPECT_EQ(1, runsOf(WavReader::kWholeRun));
    EXPECT_EQ(2, runsOf(2));
}

TEST(SoundOpener, should_decode_a_floating_point_wav_named_as_an_mp3_past_the_chunks_it_comes_with_in_runs_of_whole_frames) {
    // given two frames of stereo at 11,025 Hz, with the chunks such a WAV is
    // written with: a format chunk that says it adds nothing, how many frames
    // there are, and one of an odd size
    auto bytes = StringBuilder()
                     .append("RIFF")
                     .append("\x00\x00\x00\x00", 4)
                     .append("WAVE")
                     .append("fmt ")
                     .append("\x12\x00\x00\x00", 4)
                     .append("\x03\x00", 2)         // floating point
                     .append("\x02\x00", 2)         // stereo
                     .append("\x11\x2b\x00\x00", 4) // sample rate
                     .append("\x00\x00\x00\x00", 4) // byte rate
                     .append("\x08\x00", 2)         // block align
                     .append("\x20\x00", 2)         // bits per sample
                     .append("\x00\x00", 2)         // nothing added
                     .append("fact")
                     .append("\x04\x00\x00\x00", 4)
                     .append("\x02\x00\x00\x00", 4)
                     .append("PEAK")
                     .append("\x03\x00\x00\x00", 4)
                     .append("\x01\x02\x03\x00", 4) // and its pad byte
                     .append("data")
                     .append("\x10\x00\x00\x00", 4)
                     .append("\x00\x00\x00\x3f", 4) // 0.5
                     .append("\x00\x00\x00\xbf", 4) // -0.5
                     .append("\x00\x00\x80\x3e", 4) // 0.25
                     .append("\x00\x00\x80\xbf", 4) // -1
                     .string();
    auto sound = MemoryInputStream(bytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);

    // when asked for runs of twelve bytes at most: one frame of eight
    auto decoder = openSound(sound, SoundFormat::Mp3, 12, mp3DecoderFactory);

    // then each is that frame as 16-bit samples, the left before the right
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto first = decoder->decode();
    auto second = decoder->decode();
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_FALSE(decoder->decode().has_value());
    EXPECT_EQ((SampleFormat {2, 11025, SampleType::Int16}), first->format);
    EXPECT_EQ(std::string("\x00\x40\x00\xc0", 4), std::string(first->samples.begin(), first->samples.end()));
    EXPECT_EQ(std::string("\x00\x20\x00\x80", 4), std::string(second->samples.begin(), second->samples.end()));
}
