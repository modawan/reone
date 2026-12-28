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

#include "reone/system/binarywriter.h"
#include "reone/tools/lip/audioanalyzer.h"

using namespace reone;
using namespace reone::audio;

TEST(AudioAnalyzer, should_return_silent_spans_given_mono8_audio_with_sound_and_silence_at_end) {
    // given
    unsigned char samples[] = {
        128, 160, 192, 224, 255, 224, 192, 160, //
        128, 96, 64, 32, 0, 32, 64, 96,         //
        128, 128, 128, 128, 128, 128, 128, 128  //
    };
    ByteBuffer samplesBuffer(sizeof(samples));
    std::memcpy(&samplesBuffer[0], samples, sizeof(samples));
    AudioClip clip;
    clip.add(AudioClip::Frame {SampleFormat {1, 24, SampleType::Uint8}, samplesBuffer});
    AudioAnalyzer analyzer;

    // when
    auto spans = analyzer.silentSpans(clip, 0.05f);

    // then
    EXPECT_EQ(spans.size(), 1ll);
    EXPECT_NEAR(spans[0].startInclusive, 0.66f, 0.01f);
    EXPECT_NEAR(spans[0].endExclusive, 1.0f, 0.01f);
}

TEST(AudioAnalyzer, should_return_waveform_given_mono8_audio_with_sound_and_silence_at_end) {
    // given
    unsigned char samples[] = {
        128, 160, 192, 224, 255, 224, 192, 160, //
        128, 96, 64, 32, 0, 32, 64, 96,         //
        128, 128, 128, 128, 128, 128, 128, 128  //
    };
    ByteBuffer samplesBuffer(sizeof(samples));
    std::memcpy(&samplesBuffer[0], samples, sizeof(samples));
    AudioClip clip;
    clip.add(AudioClip::Frame {SampleFormat {1, 24, SampleType::Uint8}, samplesBuffer});
    AudioAnalyzer analyzer;

    // when
    auto waveform = analyzer.waveform(clip, 12);

    // then
    EXPECT_EQ(waveform.size(), 12ll);
    EXPECT_NEAR(waveform[0], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[1], 0.5f, 0.01f);
    EXPECT_NEAR(waveform[2], 1.0f, 0.01f);
    EXPECT_NEAR(waveform[3], 0.5f, 0.01f);
    EXPECT_NEAR(waveform[4], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[5], -0.5f, 0.01f);
    EXPECT_NEAR(waveform[6], -1.0f, 0.01f);
    EXPECT_NEAR(waveform[7], -0.5f, 0.01f);
    EXPECT_NEAR(waveform[8], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[9], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[10], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[11], 0.0f, 0.01f);
}

TEST(AudioAnalyzer, should_return_waveform_given_mono16_audio) {
    // given
    int16_t samples[] = {
        0, 8192, 16384, 24576, 32767, 24576, 16384, 8192,        //
        0, -8192, -16384, -24576, -32768, -24576, -16384, -8192, //
        0, 0, 0, 0, 0, 0, 0, 0                                   //
    };
    ByteBuffer samplesBuffer(sizeof(samples));
    std::memcpy(&samplesBuffer[0], samples, sizeof(samples));
    AudioClip clip;
    clip.add(AudioClip::Frame {SampleFormat {1, 24, SampleType::Int16}, samplesBuffer});
    AudioAnalyzer analyzer;

    // when
    auto waveform = analyzer.waveform(clip, 6);

    // then
    EXPECT_EQ(waveform.size(), 6ll);
    EXPECT_NEAR(waveform[0], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[1], 1.0f, 0.01f);
    EXPECT_NEAR(waveform[2], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[3], -1.0f, 0.01f);
    EXPECT_NEAR(waveform[4], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[5], 0.0f, 0.01f);
}

TEST(AudioAnalyzer, should_return_waveform_of_left_channel_given_stereo16_audio) {
    // given
    // The right channel is the left one inverted.
    int16_t samples[] = {
        0, 0, 16384, -16384, 32767, -32767, 16384, -16384, //
        0, 0, -16384, 16384, -32768, 32767, -16384, 16384, //
        0, 0, 0, 0, 0, 0, 0, 0                             //
    };
    ByteBuffer samplesBuffer(sizeof(samples));
    std::memcpy(&samplesBuffer[0], samples, sizeof(samples));
    AudioClip clip;
    clip.add(AudioClip::Frame {SampleFormat {2, 12, SampleType::Int16}, samplesBuffer});
    AudioAnalyzer analyzer;

    // when
    auto waveform = analyzer.waveform(clip, 6);

    // then
    EXPECT_EQ(waveform.size(), 6ll);
    EXPECT_NEAR(waveform[0], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[1], 1.0f, 0.01f);
    EXPECT_NEAR(waveform[2], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[3], -1.0f, 0.01f);
    EXPECT_NEAR(waveform[4], 0.0f, 0.01f);
    EXPECT_NEAR(waveform[5], 0.0f, 0.01f);
}
