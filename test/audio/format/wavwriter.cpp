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

#include "reone/audio/format/opener.h"
#include "reone/audio/format/wavreader.h"
#include "reone/audio/format/wavwriter.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stream/memoryoutput.h"

#include "../../fixtures/audio.h"
#include "../../fixtures/audiodata.h"

using namespace reone;
using namespace reone::audio;

namespace {

ByteBuffer write(const AudioClip &clip) {
    ByteBuffer bytes;
    MemoryOutputStream out(bytes);
    writePcmWav(clip, out);
    return bytes;
}

std::shared_ptr<AudioClip> read(ByteBuffer bytes) {
    auto decoder = openAudio(std::move(bytes), AudioContainer::Unknown);
    return decoder ? AudioClip::decodeWhole(*decoder) : nullptr;
}

uint32_t u32(const ByteBuffer &bytes, size_t offset) {
    return static_cast<uint8_t>(bytes[offset]) |
           (static_cast<uint8_t>(bytes[offset + 1]) << 8) |
           (static_cast<uint8_t>(bytes[offset + 2]) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(bytes[offset + 3])) << 24);
}

} // namespace

TEST(WavWriter, should_write_a_wav_that_reads_back_the_same) {
    // given a FLAC decoded in several runs
    auto flac = read(triangleStereoFlac());
    ASSERT_TRUE(static_cast<bool>(flac));

    // when
    auto bytes = write(*flac);

    // then
    EXPECT_EQ(44u + kTriangleFrames * 4, bytes.size());
    EXPECT_EQ(bytes.size() - 8, u32(bytes, 4));
    auto back = read(bytes);
    ASSERT_TRUE(static_cast<bool>(back));
    EXPECT_EQ(SampleFormat({2, kTriangleSampleRate, SampleType::Int16}), back->getFrame(0).format);
    EXPECT_EQ(triangleStereoPcm(), int16Samples(*back));
}

TEST(WavWriter, should_write_8_bit_samples_with_a_pad_byte) {
    // given three 8-bit mono samples
    AudioClip clip;
    clip.add(AudioClip::Frame {SampleFormat {1, 11025, SampleType::Uint8}, ByteBuffer {'\x00', '\x80', '\xff'}});

    // when
    auto bytes = write(clip);

    // then the data chunk keeps its size, the RIFF counts the pad
    ASSERT_EQ(44u + 4, bytes.size());
    EXPECT_EQ(40u, u32(bytes, 4));
    EXPECT_EQ(3u, u32(bytes, 40));
    auto back = read(bytes);
    ASSERT_TRUE(static_cast<bool>(back));
    EXPECT_EQ(SampleFormat({1, 11025, SampleType::Uint8}), back->getFrame(0).format);
    EXPECT_EQ(ByteBuffer({'\x00', '\x80', '\xff'}), back->getFrame(0).samples);
}

TEST(WavWriter, should_reject_a_clip_with_no_samples_or_mixed_formats) {
    // given
    AudioClip empty;
    AudioClip mixed;
    mixed.add(AudioClip::Frame {SampleFormat {1, 22050, SampleType::Int16}, ByteBuffer(4, '\0')});
    mixed.add(AudioClip::Frame {SampleFormat {1, 44100, SampleType::Int16}, ByteBuffer(4, '\0')});

    // expect
    EXPECT_THROW(write(empty), ValidationException);
    EXPECT_THROW(write(mixed), ValidationException);
}
