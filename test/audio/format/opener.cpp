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

#include "reone/audio/format/flacdecoder.h"
#include "reone/audio/format/opener.h"
#include "reone/audio/format/vorbisdecoder.h"
#include "reone/system/exception/validation.h"

#include "../../fixtures/audiodata.h"

using namespace reone;
using namespace reone::audio;

namespace {

/** The bytes of a string literal, NULs included, without its terminator. */
template <size_t N>
ByteBuffer bytes(const char (&s)[N]) {
    return ByteBuffer(s, s + N - 1);
}

std::string name(AudioContainer container) {
    return audioContainerName(container);
}

/** How many times the samples of one channel change sign. */
int signChanges(const std::vector<int16_t> &samples, int channels, int channel) {
    int changes = 0;
    for (size_t i = channel + channels; i < samples.size(); i += channels) {
        if ((samples[i - channels] < 0) != (samples[i] < 0)) {
            ++changes;
        }
    }
    return changes;
}

double rms(const std::vector<int16_t> &samples) {
    double sum = 0.0;
    for (auto s : samples) {
        sum += static_cast<double>(s) * s;
    }
    return std::sqrt(sum / samples.size());
}

} // namespace

TEST(AudioOpener, should_identify_by_contents) {
    EXPECT_EQ("wav", name(identifyAudio(bytes("RIFF\x24\x00\x00\x00WAVEfmt "))));
    auto wrapped = bytes("\xff\xf3\x60\xc4");
    wrapped.resize(0x1d6, '\0');
    auto riff = bytes("RIFF\x24\x00\x00\x00WAVEfmt ");
    wrapped.insert(wrapped.end(), riff.begin(), riff.end());
    EXPECT_EQ("wav", name(identifyAudio(wrapped)));
    EXPECT_EQ("flac", name(identifyAudio(bytes("fLaC\x00\x00\x00\x22"))));
    EXPECT_EQ("mp3", name(identifyAudio(bytes("ID3\x04\x00\x00\x00\x00\x00\x00"))));
    EXPECT_EQ("mp3", name(identifyAudio(bytes("\xff\xfb\x90\x64")))); // MPEG-1 Layer III
    EXPECT_EQ("mp3", name(identifyAudio(bytes("\xff\xf3\x48\xc4")))); // MPEG-2 Layer III
    EXPECT_EQ("mp3", name(identifyAudio(bytes("\xff\xfd\x90\x64")))); // MPEG-1 Layer II
    EXPECT_EQ("vorbis", name(identifyAudio(sineMonoVorbis())));
    EXPECT_EQ("opus", name(identifyAudio(sineMonoOpusFirstPage())));
    EXPECT_EQ("flac", name(identifyAudio(triangleStereoOggFlac())));
    EXPECT_EQ("mp3", name(identifyAudio(sineMonoMp3())));
    EXPECT_EQ("flac", name(identifyAudio(triangleStereoFlac())));
}

TEST(AudioOpener, should_not_identify_what_it_does_not_know) {
    EXPECT_EQ("unknown", name(identifyAudio(ByteBuffer())));
    EXPECT_EQ("unknown", name(identifyAudio(bytes("R"))));
    EXPECT_EQ("unknown", name(identifyAudio(bytes("RIFF"))));
    EXPECT_EQ("unknown", name(identifyAudio(bytes("RIFF\x00\x00\x00\x00RMID"))));
    EXPECT_EQ("unknown", name(identifyAudio(bytes("OggS"))));
    EXPECT_EQ("unknown", name(identifyAudio(bytes("\xff\xe8\x00\x00")))); // reserved version
    EXPECT_EQ("unknown", name(identifyAudio(bytes("\xff\xf9\x00\x00")))); // reserved layer
    EXPECT_EQ("unknown", name(identifyAudio(ByteBuffer(64, '\x55'))));
    // An Ogg page whose segment table runs past the data.
    auto ogg = sineMonoVorbis();
    ogg.resize(30);
    EXPECT_EQ("unknown", name(identifyAudio(ogg)));
}

TEST(AudioOpener, should_decode_an_mp3_whose_first_frame_header_matches_the_games_wrapper) {
    // given LAME's 22 kHz mono 48 kbps, whose frames open FF F3 60 C4, as
    // the games' wrapper does
    auto mp3 = sineMono22kMp3();
    ASSERT_EQ(bytes("\xff\xf3\x60\xc4"), ByteBuffer(mp3.begin(), mp3.begin() + 4));

    // when
    auto container = identifyAudio(mp3);
    auto decoder = openAudio(std::move(mp3), AudioContainer::Wav);

    // then it is an MP3, not a wrapper with nothing at 0x1d6
    EXPECT_EQ("mp3", name(container));
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto clip = AudioClip::decodeWhole(*decoder);
    ASSERT_GT(clip->getFrameCount(), 0);
    EXPECT_EQ(SampleFormat({1, 22050, SampleType::Int16}), clip->getFrame(0).format);
    // With no Info frame nothing records the encoder delay, so the clip is
    // whole frames of 576 samples, the source's 2205 among them.
    auto samples = int16Samples(*clip);
    EXPECT_EQ(0u, samples.size() % 576);
    EXPECT_GE(samples.size(), 2205u);
    EXPECT_GT(rms(samples), 5000.0);
}

TEST(AudioOpener, should_take_the_container_from_an_extension) {
    EXPECT_EQ("wav", name(audioContainerForExtension(".WAV")));
    EXPECT_EQ("mp3", name(audioContainerForExtension("mp3")));
    EXPECT_EQ("vorbis", name(audioContainerForExtension(".ogg")));
    EXPECT_EQ("flac", name(audioContainerForExtension("Flac")));
    EXPECT_EQ("unknown", name(audioContainerForExtension(".opus")));
    EXPECT_EQ("unknown", name(audioContainerForExtension("")));
}

TEST(AudioOpener, should_decode_ogg_vorbis) {
    // when
    auto decoder = openAudio(sineMonoVorbis(), AudioContainer::Unknown);

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto clip = AudioClip::decodeWhole(*decoder);
    ASSERT_GT(clip->getFrameCount(), 0);
    EXPECT_EQ(SampleFormat({1, 44100, SampleType::Int16}), clip->getFrame(0).format);
    auto samples = int16Samples(*clip);
    // Vorbis keeps the source's length exactly.
    EXPECT_EQ(4410u, samples.size());
    EXPECT_NEAR(0.1f, clip->duration(), 1e-6f);
    // 0.1 s of a 441 Hz sine changes sign 88 times; its RMS at half scale is
    // 16384 / sqrt(2).
    EXPECT_NEAR(88, signChanges(samples, 1, 0), 2);
    EXPECT_NEAR(11585.0, rms(samples), 600.0);
}

TEST(AudioOpener, should_decode_a_flac_with_an_id3_tag_as_flac) {
    // given a ten-byte ID3v2.4 tag in front of the FLAC, as some taggers write
    auto data = bytes("ID3\x04\x00\x00\x00\x00\x00\x0a"
                      "0123456789");
    auto flac = triangleStereoFlac();
    data.insert(data.end(), flac.begin(), flac.end());

    // when
    auto container = identifyAudio(data);
    auto decoder = openAudio(std::move(data), AudioContainer::Unknown);

    // then
    EXPECT_EQ("flac", name(container));
    ASSERT_TRUE(static_cast<bool>(decoder));
    EXPECT_EQ(triangleStereoPcm(), int16Samples(*AudioClip::decodeWhole(*decoder)));
}

TEST(AudioOpener, should_mix_surround_vorbis_down_by_the_vorbis_order) {
    for (auto data : {frontRightOnly51Vorbis(), frontRightOnly71Vorbis()}) {
        // when
        auto decoder = openAudio(std::move(data), AudioContainer::Unknown);

        // then the front right channel is heard on the right only
        ASSERT_TRUE(static_cast<bool>(decoder));
        auto clip = AudioClip::decodeWhole(*decoder);
        ASSERT_GT(clip->getFrameCount(), 0);
        EXPECT_EQ(SampleFormat({2, 44100, SampleType::Int16}), clip->getFrame(0).format);
        auto samples = int16Samples(*clip);
        std::vector<int16_t> left;
        std::vector<int16_t> right;
        for (size_t i = 0; i + 1 < samples.size(); i += 2) {
            left.push_back(samples[i]);
            right.push_back(samples[i + 1]);
        }
        EXPECT_LT(rms(left), 100.0);
        EXPECT_GT(rms(right), 2000.0);
    }
}

TEST(AudioOpener, should_decode_flac_exactly) {
    // given
    auto expected = triangleStereoPcm();

    for (auto data : {triangleStereoFlac(), triangleStereoOggFlac()}) {
        // when
        auto decoder = openAudio(std::move(data), AudioContainer::Unknown);

        // then FLAC is lossless: every sample comes back
        ASSERT_TRUE(static_cast<bool>(decoder));
        auto clip = AudioClip::decodeWhole(*decoder);
        ASSERT_GT(clip->getFrameCount(), 0);
        EXPECT_EQ(SampleFormat({2, kTriangleSampleRate, SampleType::Int16}), clip->getFrame(0).format);
        EXPECT_EQ(expected, int16Samples(*clip));
    }
}

TEST(AudioOpener, should_decode_an_mp3_without_its_encoder_delay_and_padding) {
    // when
    auto decoder = openAudio(sineMonoMp3(), AudioContainer::Unknown);

    // then the LAME tag's delay and padding are taken off, so the clip is
    // as long as the source and a loop of it has no gap
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto clip = AudioClip::decodeWhole(*decoder);
    ASSERT_GT(clip->getFrameCount(), 0);
    EXPECT_EQ(SampleFormat({1, 44100, SampleType::Int16}), clip->getFrame(0).format);
    auto samples = int16Samples(*clip);
    EXPECT_EQ(4410u, samples.size());
    EXPECT_NEAR(88, signChanges(samples, 1, 0), 4);
}

TEST(AudioOpener, should_decode_by_contents_whatever_the_name_says) {
    // given an Ogg that a mod named .wav
    auto decoder = openAudio(sineMonoVorbis(), AudioContainer::Wav);

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    EXPECT_EQ(4410u, int16Samples(*AudioClip::decodeWhole(*decoder)).size());
}

TEST(AudioOpener, should_fall_back_on_the_assumed_container) {
    // given an MP3 with junk before its first frame
    auto data = ByteBuffer(100, '\0');
    auto mp3 = sineMonoMp3();
    data.insert(data.end(), mp3.begin(), mp3.end());
    ASSERT_EQ(AudioContainer::Unknown, identifyAudio(data));

    // when
    auto decoder = openAudio(std::move(data), AudioContainer::Mp3);

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    EXPECT_GT(AudioClip::decodeWhole(*decoder)->getFrameCount(), 0);
}

TEST(AudioOpener, should_report_opus_and_unrecognised_data) {
    // expect
    EXPECT_THROW(openAudio(sineMonoOpusFirstPage(), AudioContainer::Vorbis), ValidationException);
    EXPECT_THROW(openAudio(ByteBuffer(64, '\x55'), AudioContainer::Unknown), ValidationException);
}

TEST(AudioOpener, should_give_no_runs_for_damaged_ogg_or_flac) {
    // given the first bytes of each, the rest lost
    auto ogg = sineMonoVorbis();
    ogg.resize(200);
    auto flac = triangleStereoFlac();
    flac.resize(20);

    // expect
    VorbisDecoder vorbis(ogg);
    EXPECT_FALSE(vorbis.decode().has_value());
    FlacDecoder flacDecoder(flac);
    EXPECT_FALSE(flacDecoder.decode().has_value());
    VorbisDecoder empty {ByteBuffer()};
    EXPECT_FALSE(empty.decode().has_value());
}
