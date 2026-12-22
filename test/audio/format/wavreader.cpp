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
#include "reone/audio/format/wavreader.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"

#include "../../fixtures/audio.h"

using namespace reone;
using namespace reone::audio;

using testing::_;
using testing::ByMove;
using testing::Return;

TEST(WavReader, should_load_plain_wav) {
    // given
    auto wavBytes = StringBuilder()
                        // Header
                        .append("RIFF")                // signature
                        .append("\x00\x00\x00\x00", 4) // chunk size
                        .append("WAVE")                // format
                        // Fmt Chunk
                        .append("fmt ")                // chunk id
                        .append("\x10\x00\x00\x00", 4) // chunk size
                        .append("\x01\x00", 2)         // audio format
                        .append("\x01\x00", 2)         // number of channels
                        .append("\x22\x56\x00\x00", 4) // sample rate
                        .append("\x00\x00\x00\x00", 4) // byte rate
                        .append("\x00\x00", 2)         // block align
                        .append("\x08\x00", 2)         // bits per sample
                        // Data Chunk
                        .append("data")                // chunk id
                        .append("\x02\x00\x00\x00", 4) // chunk size
                        // Samples
                        .append("\xff\x7f", 2)
                        .string();
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto stream = AudioClip::decodeWhole(*decoder);
    EXPECT_EQ(1, stream->getFrameCount());
    auto &frame = stream->getFrame(0);
    EXPECT_EQ(1, frame.format.channels);
    EXPECT_EQ(static_cast<int>(SampleType::Uint8), static_cast<int>(frame.format.type));
    EXPECT_EQ(22050, frame.format.sampleRate);
    auto samples = reinterpret_cast<const int16_t *>(frame.samples.data());
    EXPECT_EQ(32767, samples[0]);
}

TEST(WavReader, should_load_obfuscated_wav) {
    // given
    auto wavBytes = StringBuilder()
                        // Header
                        .append("\xff\xf3\x60\xc4", 4) // fake signature
                        .append('\x00', 466)           // padding
                        .append("RIFF")                // real signature
                        .append("\x00\x00\x00\x00", 4) // chunk size
                        .append("WAVE")                // format
                        // Fmt Chunk
                        .append("fmt ")                // chunk id
                        .append("\x10\x00\x00\x00", 4) // chunk size
                        .append("\x11\x00", 2)         // audio format
                        .append("\x01\x00", 2)         // number of channels
                        .append("\x22\x56\x00\x00", 4) // sample rate
                        .append("\x00\x00\x00\x00", 4) // byte rate
                        .append("\x08\x00", 2)         // block align
                        .append("\x04\x00", 2)         // bits per sample
                        // Data Chunk
                        .append("data")                // chunk id
                        .append("\x08\x00\x00\x00", 4) // chunk size
                        // IMA Blocks
                        .append("\x00\x00\x03\x00\x12\x34\x56\x78", 8)
                        .string();
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto stream = AudioClip::decodeWhole(*decoder);
    EXPECT_EQ(1, stream->getFrameCount());
    auto &frame = stream->getFrame(0);
    EXPECT_EQ(1, frame.format.channels);
    EXPECT_EQ(static_cast<int>(SampleType::Int16), static_cast<int>(frame.format.type));
    EXPECT_EQ(22050, frame.format.sampleRate);
    // The block header's predictor leads, then eight decoded samples.
    // Expected values come from an independent reference decoder.
    EXPECT_EQ(18ll, frame.samples.size());
    auto samples = reinterpret_cast<const int16_t *>(frame.samples.data());
    const int16_t expected[] {0, 6, 9, 18, 26, 40, 62, 60, 98};
    for (int i = 0; i < 9; ++i) {
        EXPECT_EQ(expected[i], samples[i]) << "sample " << i;
    }
}

// An IMA ADPCM WAV with the given block align and data, mono unless told
// otherwise. The data chunk's size is the data's own.
static std::string imaWav(uint16_t blockAlign, const std::string &data, char channelCount = 1) {
    auto blockAlignBytes = std::string {static_cast<char>(blockAlign & 0xff), static_cast<char>(blockAlign >> 8)};
    auto dataSize = static_cast<uint32_t>(data.size());
    auto dataSizeBytes = std::string {
        static_cast<char>(dataSize & 0xff),
        static_cast<char>((dataSize >> 8) & 0xff),
        static_cast<char>((dataSize >> 16) & 0xff),
        static_cast<char>(dataSize >> 24)};
    return StringBuilder()
        // Header
        .append("RIFF")                // signature
        .append("\x00\x00\x00\x00", 4) // chunk size
        .append("WAVE")                // format
        // Fmt Chunk
        .append("fmt ")                // chunk id
        .append("\x10\x00\x00\x00", 4) // chunk size
        .append("\x11\x00", 2)         // audio format
        .append(std::string {channelCount, '\x00'}) // number of channels
        .append("\x22\x56\x00\x00", 4)              // sample rate
        .append("\x00\x00\x00\x00", 4)              // byte rate
        .append(blockAlignBytes)                    // block align
        .append("\x04\x00", 2)         // bits per sample
        // Data Chunk
        .append("data") // chunk id
        .append(dataSizeBytes)
        .append(data)
        .string();
}

TEST(WavReader, should_read_ima_step_index_as_one_byte) {
    // given a block with step index 3, then a nonzero reserved byte
    auto wavBytes = imaWav(8, std::string("\x00\x00\x03\xff\x12\x34\x56\x78", 8));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then the reserved byte is ignored: the same samples as a zero byte gives
    ASSERT_TRUE(static_cast<bool>(decoder));
    auto stream = AudioClip::decodeWhole(*decoder);
    auto &frame = stream->getFrame(0);
    EXPECT_EQ(18ll, frame.samples.size());
    auto samples = reinterpret_cast<const int16_t *>(frame.samples.data());
    const int16_t expected[] {0, 6, 9, 18, 26, 40, 62, 60, 98};
    for (int i = 0; i < 9; ++i) {
        EXPECT_EQ(expected[i], samples[i]) << "sample " << i;
    }
}

// The header of such a WAV is looked for at a fixed place past the prefix.
TEST(WavReader, should_fail_on_a_prefixed_wav_cut_short_of_its_header) {
    // given
    auto wavBytes = ByteBuffer {'\xff', '\xf3', '\x60', '\xc4', 0x00, 0x00, 0x00, 0x00};
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // expect
    EXPECT_THROW(reader.load(), EndOfStreamException);
}

TEST(WavReader, should_load_obfuscated_mp3) {
    // given
    auto wavBytes = StringBuilder()
                        // Header
                        .append("RIFF")                // signature
                        .append("\x00\x00\x00\x00", 4) // chunk size
                        .append("WAVE")                // format
                        // Fmt Chunk
                        .append("fmt ")                // chunk id
                        .append("\x10\x00\x00\x00", 4) // chunk size
                        .append("\x01\x00", 2)         // audio format
                        .append("\x01\x00", 2)         // number of channels
                        .append("\x22\x56\x00\x00", 4) // sample rate
                        .append("\x00\x00\x00\x00", 4) // byte rate
                        .append("\x00\x00", 2)         // block align
                        .append("\x08\x00", 2)         // bits per sample
                        // Data Chunk
                        .append("data")                // chunk id
                        .append("\x00\x00\x00\x00", 4) // chunk size
                        // MP3
                        .append("\x00", 1)
                        .string();
    auto wav = MemoryInputStream(wavBytes);

    auto mp3Decoder = std::make_unique<MockAudioDecoder>();
    auto mp3DecoderPtr = mp3Decoder.get();

    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(ByteBuffer {'\x00'}))
        .WillOnce(Return(ByMove(std::move(mp3Decoder))));

    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then the bytes after the header are decoded as an MP3
    EXPECT_EQ(mp3DecoderPtr, decoder.get());
}

TEST(WavReader, should_decode_only_the_header_of_a_last_block_too_short_for_a_group) {
    // given a whole block, then a header with two bytes after it
    auto wavBytes = imaWav(8, std::string("\x00\x00\x03\x00\x12\x34\x56\x78"
                                          "\x34\x12\x00\x00\x9a\xbc",
                                          14));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto stream = AudioClip::decodeWhole(*reader.load());

    // then the last block gives its predictor and the two bytes give nothing
    auto &frame = stream->getFrame(0);
    EXPECT_EQ(20ll, frame.samples.size());
    auto samples = reinterpret_cast<const int16_t *>(frame.samples.data());
    const int16_t expected[] {0, 6, 9, 18, 26, 40, 62, 60, 98, 0x1234};
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(expected[i], samples[i]) << "sample " << i;
    }
}

TEST(WavReader, should_ignore_a_last_block_too_short_for_a_header) {
    // given a whole block, then two bytes
    auto wavBytes = imaWav(8, std::string("\x00\x00\x03\x00\x12\x34\x56\x78"
                                          "\x34\x12",
                                          10));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto stream = AudioClip::decodeWhole(*reader.load());

    // then
    auto &frame = stream->getFrame(0);
    EXPECT_EQ(18ll, frame.samples.size());
}

TEST(WavReader, should_give_no_frames_for_a_mono_ima_chunk_too_short_for_a_header) {
    // given
    auto wavBytes = imaWav(8, std::string("\x00\x00\x03", 3));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto stream = AudioClip::decodeWhole(*reader.load());

    // then
    EXPECT_EQ(0, stream->getFrameCount());
}

TEST(WavReader, should_give_no_frames_for_a_stereo_ima_chunk_too_short_for_a_header) {
    // given the left channel's header and three bytes of the right's
    auto wavBytes = imaWav(16, std::string("\x00\x00\x03\x00\x00\x00\x03", 7), 2);
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto stream = AudioClip::decodeWhole(*reader.load());

    // then
    EXPECT_EQ(0, stream->getFrameCount());
}

TEST(WavReader, should_reject_an_ima_block_align_smaller_than_a_header) {
    // given
    auto wavBytes = imaWav(0, std::string("\x00\x00\x03\x00\x12\x34\x56\x78", 8));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // expect
    EXPECT_THROW(reader.load(), ValidationException);
}
