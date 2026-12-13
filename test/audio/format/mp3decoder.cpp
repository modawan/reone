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

#include "reone/audio/format/mp3decoder.h"

using namespace reone;
using namespace reone::audio;

// A silent MPEG-1 Layer III frame at 128 kbps and 44.1 kHz: a header, then
// side information and main data that are all zero.
static ByteBuffer silentFrame(bool stereo) {
    ByteBuffer frame(417, '\0');
    frame[0] = '\xff';
    frame[1] = '\xfb';                   // MPEG-1, Layer III, no CRC
    frame[2] = '\x90';                   // 128 kbps, 44.1 kHz, no padding
    frame[3] = stereo ? '\x04' : '\xc4'; // stereo or mono
    return frame;
}

static ByteBuffer silentFrames(int count, bool stereo) {
    ByteBuffer data;
    for (int i = 0; i < count; ++i) {
        auto frame = silentFrame(stereo);
        data.insert(data.end(), frame.begin(), frame.end());
    }
    return data;
}

TEST(Mp3Decoder, should_decode_one_run_per_mp3_frame) {
    // given
    auto decoder = Mp3Decoder(silentFrames(3, false));

    // when
    auto clip = AudioClip::decodeWhole(decoder);

    // then every frame is decoded, the last one too
    ASSERT_EQ(3, clip->getFrameCount());
    for (int i = 0; i < 3; ++i) {
        auto &run = clip->getFrame(i);
        EXPECT_EQ(1, run.format.channels);
        EXPECT_EQ(44100, run.format.sampleRate);
        EXPECT_EQ(static_cast<int>(SampleType::Int16), static_cast<int>(run.format.type));
        ASSERT_EQ(1152ll * 2, run.samples.size());
        EXPECT_EQ(ByteBuffer(1152 * 2, '\0'), run.samples);
    }
}

TEST(Mp3Decoder, should_interleave_the_channels_of_a_stereo_frame) {
    // given
    auto decoder = Mp3Decoder(silentFrames(2, true));

    // when
    auto run = decoder.decode();

    // then
    ASSERT_TRUE(run.has_value());
    EXPECT_EQ(2, run->format.channels);
    EXPECT_EQ(1152ll * 2 * 2, run->samples.size());
}

TEST(Mp3Decoder, should_give_nothing_for_data_that_is_not_an_mp3) {
    // given
    auto decoder = Mp3Decoder(ByteBuffer(1024, '\x55'));

    // expect
    EXPECT_FALSE(decoder.decode().has_value());
}

TEST(Mp3Decoder, should_skip_an_id3_tag) {
    // given an ID3v2.4 tag whose body is a whole MP3 frame (417 bytes,
    // synchsafe 0x03 0x21), then two frames: only a decoder that skips the
    // tag gives two frames rather than three
    auto data = ByteBuffer {'I', 'D', '3', '\x04', '\x00', '\x00', '\x00', '\x00', '\x03', '\x21'};
    auto tagBody = silentFrame(false);
    data.insert(data.end(), tagBody.begin(), tagBody.end());
    auto frames = silentFrames(2, false);
    data.insert(data.end(), frames.begin(), frames.end());
    auto decoder = Mp3Decoder(std::move(data));

    // when
    auto clip = AudioClip::decodeWhole(decoder);

    // then both frames are decoded and nothing of the tag
    int frameCount = 0;
    for (int i = 0; i < clip->getFrameCount(); ++i) {
        frameCount += static_cast<int>(clip->getFrame(i).samples.size()) / 2;
    }
    EXPECT_EQ(2 * 1152, frameCount);
}

TEST(Mp3Decoder, should_give_nothing_for_no_data) {
    // given
    auto decoder = Mp3Decoder(ByteBuffer());

    // expect
    EXPECT_FALSE(decoder.decode().has_value());
}
