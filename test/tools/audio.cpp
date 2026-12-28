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

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/resource/typeutil.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/tools/legacy/audio.h"

#include "../fixtures/flac.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::resource;

namespace {

ByteBuffer pcmWavOf(const AudioClip &clip) {
    ByteBuffer bytes;
    MemoryOutputStream stream(bytes);
    AudioTool::toPcmWav(clip, stream);
    return bytes;
}

} // namespace

TEST(AudioTool, should_know_a_sound_by_the_type_of_its_resource) {
    for (auto type : {ResType::Wav, ResType::Mp3, ResType::Flac, ResType::Ogg}) {
        EXPECT_TRUE(AudioTool::isSound(type)) << getExtByResType(type);
    }
    EXPECT_FALSE(AudioTool::isSound(ResType::Lip));

    // Bytes that do not say what they are are taken as the name says, and are
    // not a FLAC or an Ogg.
    ByteBuffer unclear(64, '\x55');
    for (auto type : {ResType::Flac, ResType::Ogg}) {
        MemoryInputStream sound(unclear);
        EXPECT_THROW(AudioTool::decode(sound, type), ValidationException) << getExtByResType(type);
    }
}

TEST(AudioTool, should_decode_a_sound_by_its_bytes_whatever_its_name) {
    const FlacLayout layout {2, 24, 48000};
    auto samples = flacTestSamples(layout, 1000);
    auto flac = flacOf(layout, samples, 400);

    for (auto type : {ResType::Wav, ResType::Mp3, ResType::Flac, ResType::Ogg}) {
        MemoryInputStream sound(flac);
        auto clip = AudioTool::decode(sound, type);

        ASSERT_TRUE(static_cast<bool>(clip));
        ByteBuffer given;
        for (int i = 0; i < clip->getFrameCount(); ++i) {
            const auto &frame = clip->getFrame(i);
            EXPECT_EQ((SampleFormat {2, 48000, SampleType::Int16}), frame.format);
            given.insert(given.end(), frame.samples.begin(), frame.samples.end());
        }
        EXPECT_EQ(flacDecoded(layout, samples), given);
    }
}

TEST(AudioTool, should_say_that_a_sound_is_cut_off) {
    std::string cutOff("RIFF\x24\0\0\0WAVEfmt ", 16);
    MemoryInputStream sound(cutOff);

    try {
        AudioTool::decode(sound, ResType::Wav);
        FAIL() << "a WAV that is cut off was decoded";
    } catch (const ValidationException &e) {
        EXPECT_STREQ("Sound is cut off", e.what());
    }
}

TEST(AudioTool, should_write_a_pcm_wav_that_gives_the_clip_back) {
    const std::vector<std::vector<AudioClip::Frame>> cases {
        {{{2, 44100, SampleType::Int16}, {1, 2, 3, 4}}, {{2, 44100, SampleType::Int16}, {5, 6, 7, 8, 9, 10, 11, 12}}},
        // The data comes to an odd number of bytes, and takes one of padding.
        {{{1, 8000, SampleType::Uint8}, {1, 2, 3}}}};
    for (const auto &frames : cases) {
        AudioClip clip;
        ByteBuffer expected;
        for (auto frame : frames) {
            expected.insert(expected.end(), frame.samples.begin(), frame.samples.end());
            clip.add(std::move(frame));
        }

        auto wav = pcmWavOf(clip);

        EXPECT_EQ(44 + expected.size() + expected.size() % 2, wav.size());
        uint32_t riffSize;
        std::memcpy(&riffSize, &wav[4], sizeof(riffSize));
        EXPECT_EQ(wav.size() - 8, boost::endian::little_to_native(riffSize));
        MemoryInputStream stream(wav);
        auto back = AudioTool::decode(stream, ResType::Wav);
        ASSERT_TRUE(static_cast<bool>(back));
        ASSERT_EQ(1, back->getFrameCount());
        EXPECT_EQ(frames.front().format, back->getFrame(0).format);
        EXPECT_EQ(expected, back->getFrame(0).samples);
    }
}

TEST(AudioTool, should_write_no_wav_of_a_clip_with_no_samples_or_of_more_than_one_layout) {
    AudioClip none;
    AudioClip mixed;
    mixed.add({{1, 44100, SampleType::Int16}, {1, 2}});
    mixed.add({{2, 44100, SampleType::Int16}, {1, 2, 3, 4}});

    for (auto *clip : {&none, &mixed}) {
        EXPECT_THROW(pcmWavOf(*clip), ValidationException);
    }
}
