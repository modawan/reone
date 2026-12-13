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

#include "reone/audio/format/pcm.h"
#include "reone/system/exception/validation.h"

#include "../../fixtures/audiodata.h"

using namespace reone;
using namespace reone::audio;

TEST(Pcm, should_store_mono_and_stereo_samples_little_endian) {
    // given
    const int16_t stereo[] {1, -2, 0x1234, -32768};

    // when
    auto run = makeInt16Run(stereo, 2, 2, 22050);

    // then
    EXPECT_EQ(SampleFormat({2, 22050, SampleType::Int16}), run.format);
    EXPECT_EQ(ByteBuffer({'\x01', '\x00', '\xfe', '\xff', '\x34', '\x12', '\x00', '\x80'}), run.samples);
}

TEST(Pcm, should_mix_five_point_one_down_to_stereo_without_the_lfe) {
    // given one frame per channel, each sounding alone at 10000, in WAV order
    // FL FR FC LFE BL BR
    std::vector<int16_t> samples(6 * 6, 0);
    for (int ch = 0; ch < 6; ++ch) {
        samples[ch * 6 + ch] = 10000;
    }

    // when
    auto run = makeInt16Run(samples.data(), 6, 6, 48000);

    // then
    ASSERT_EQ(SampleFormat({2, 48000, SampleType::Int16}), run.format);
    auto out = int16Samples(run);
    ASSERT_EQ(12u, out.size());
    // The gains sum to 1 + 0.7071 + 0.7071 a side, so a lone front channel
    // gives 10000 / 2.4142.
    EXPECT_EQ(4142, out[0]); // FL: left only
    EXPECT_EQ(0, out[1]);
    EXPECT_EQ(0, out[2]); // FR: right only
    EXPECT_EQ(4142, out[3]);
    EXPECT_EQ(2929, out[4]); // FC: both sides at -3 dB
    EXPECT_EQ(2929, out[5]);
    EXPECT_EQ(0, out[6]); // LFE: left out
    EXPECT_EQ(0, out[7]);
    EXPECT_EQ(2929, out[8]); // BL: left at -3 dB
    EXPECT_EQ(0, out[9]);
    EXPECT_EQ(0, out[10]); // BR: right at -3 dB
    EXPECT_EQ(2929, out[11]);
}

TEST(Pcm, should_not_clip_when_every_channel_sounds_at_once) {
    // given
    for (int channels = 3; channels <= 10; ++channels) {
        std::vector<int16_t> loud(channels, 20000);
        std::vector<int16_t> quiet(channels, -20000);

        // when
        auto loudOut = int16Samples(makeInt16Run(loud.data(), 1, channels, 44100));
        auto quietOut = int16Samples(makeInt16Run(quiet.data(), 1, channels, 44100));

        // then the mix is scaled by its gains, so equal channels come out at
        // their own level; a mix that only clamped would give 32767
        EXPECT_EQ(std::vector<int16_t>({20000, 20000}), loudOut) << channels;
        EXPECT_EQ(std::vector<int16_t>({-20000, -20000}), quietOut) << channels;
    }
}

TEST(Pcm, should_lay_vorbis_channels_out_by_the_vorbis_order) {
    using S = Speaker;
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontCentre, S::FrontRight}), vorbisChannelLayout(3));
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontCentre, S::FrontRight, S::BackLeft, S::BackRight, S::Lfe}), vorbisChannelLayout(6));
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontCentre, S::FrontRight, S::SideLeft, S::SideRight, S::BackLeft, S::BackRight, S::Lfe}), vorbisChannelLayout(8));
    EXPECT_EQ(ChannelLayout(9, S::Other), vorbisChannelLayout(9));
}

TEST(Pcm, should_lay_wav_channels_out_by_the_channel_mask) {
    using S = Speaker;
    // 2.1: front left, front right, LFE
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontRight, S::Lfe}), waveChannelLayout(3, 0x0b));
    // A mask of fewer speakers than channels leaves the rest unplaced.
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontRight, S::Other}), waveChannelLayout(3, 0x03));
    // A height speaker has no place in a stereo mix either.
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontRight, S::Other}), waveChannelLayout(3, 0x803));
    // No mask, and SPEAKER_ALL, are the defaults.
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontRight, S::FrontCentre}), waveChannelLayout(3, 0));
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontRight, S::FrontCentre}), waveChannelLayout(3, 0x80000000));
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontRight, S::FrontCentre, S::Lfe, S::BackLeft, S::BackRight}), waveChannelLayout(6, 0x80000000));
    EXPECT_EQ(ChannelLayout({S::FrontLeft, S::FrontRight, S::FrontCentre}), waveChannelLayout(3, 0x00040000)); // reserved only
}

TEST(Pcm, should_mix_by_the_layout_given) {
    // given one 2.1 frame with only the LFE sounding, then one with only the
    // third channel sounding as Vorbis' front right
    const int16_t lfe[] {0, 0, 20000};

    // when
    auto lfeOut = int16Samples(makeInt16Run(lfe, 1, 3, 44100, waveChannelLayout(3, 0x0b)));
    auto vorbisOut = int16Samples(makeInt16Run(lfe, 1, 3, 44100, vorbisChannelLayout(3)));

    // then
    EXPECT_EQ(std::vector<int16_t>({0, 0}), lfeOut);
    EXPECT_EQ(0, vorbisOut[0]);
    EXPECT_EQ(11716, vorbisOut[1]); // 20000 / (1 + 0.7071)
}

TEST(Pcm, should_reject_a_run_of_no_channels) {
    // expect
    EXPECT_THROW(makeInt16Run(nullptr, 0, 0, 44100), ValidationException);
}
