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
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"

#include "../../fixtures/audio.h"
#include "../../fixtures/audiodata.h"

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
        .append("fmt ")                             // chunk id
        .append("\x10\x00\x00\x00", 4)              // chunk size
        .append("\x11\x00", 2)                      // audio format
        .append(std::string {channelCount, '\x00'}) // number of channels
        .append("\x22\x56\x00\x00", 4)              // sample rate
        .append("\x00\x00\x00\x00", 4)              // byte rate
        .append(blockAlignBytes)                    // block align
        .append("\x04\x00", 2)                      // bits per sample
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

namespace {

void putLE(std::string &out, uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    }
}

/**
 * A RIFF WAV of one fmt chunk and one data chunk. \p fmtExtra follows the
 * sixteen bytes every fmt chunk opens with.
 */
std::string riffWav(uint16_t formatTag, uint16_t channels, uint32_t sampleRate, uint16_t bitsPerSample, const std::string &data, const std::string &fmtExtra = "") {
    uint16_t blockAlign = static_cast<uint16_t>(channels * std::max<int>(bitsPerSample, 8) / 8);
    std::string fmt;
    putLE(fmt, formatTag, 2);
    putLE(fmt, channels, 2);
    putLE(fmt, sampleRate, 4);
    putLE(fmt, sampleRate * blockAlign, 4);
    putLE(fmt, blockAlign, 2);
    putLE(fmt, bitsPerSample, 2);
    fmt += fmtExtra;

    std::string body = "WAVE";
    body += "fmt ";
    putLE(body, static_cast<uint32_t>(fmt.size()), 4);
    body += fmt;
    body += "data";
    putLE(body, static_cast<uint32_t>(data.size()), 4);
    body += data;
    if (data.size() % 2) {
        body.push_back('\0');
    }

    std::string wav = "RIFF";
    putLE(wav, static_cast<uint32_t>(body.size()), 4);
    return wav + body;
}

/** Loads \p wavBytes and decodes all of it. */
std::shared_ptr<AudioClip> loadWav(std::string wavBytes) {
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);
    auto decoder = reader.load();
    return decoder ? AudioClip::decodeWhole(*decoder) : nullptr;
}

} // namespace

TEST(WavReader, should_load_24_bit_pcm) {
    // given full scale up and down, then 1.5 and -0.5 of a 16-bit step
    auto data = std::string("\xff\xff\x7f"
                            "\x00\x00\x80"
                            "\x80\x01\x00"
                            "\x80\xff\xff",
                            12);

    // when
    auto clip = loadWav(riffWav(1, 1, 48000, 24, data));

    // then the low byte is dropped, rounding down
    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_GT(clip->getFrameCount(), 0);
    EXPECT_EQ(SampleFormat({1, 48000, SampleType::Int16}), clip->getFrame(0).format);
    EXPECT_EQ(std::vector<int16_t>({32767, -32768, 1, -1}), int16Samples(*clip));
}

TEST(WavReader, should_load_32_bit_float) {
    // given 0.5, -1.0, 0.25 and 2.0 (out of range)
    std::string data;
    for (float f : {0.5f, -1.0f, 0.25f, 2.0f}) {
        uint32_t bits;
        std::memcpy(&bits, &f, 4);
        putLE(data, bits, 4);
    }

    // when
    auto clip = loadWav(riffWav(3, 1, 44100, 32, data));

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::vector<int16_t>({16384, -32768, 8192, 32767}), int16Samples(*clip));
}

TEST(WavReader, should_load_mu_law) {
    // when
    auto clip = loadWav(riffWav(7, 1, 8000, 8, std::string("\x00\x80\xff\x7f", 4)));

    // then G.711's table: the codes at either end of each half are the
    // loudest and the quietest
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(SampleFormat({1, 8000, SampleType::Int16}), clip->getFrame(0).format);
    EXPECT_EQ(std::vector<int16_t>({-32124, 32124, 0, 0}), int16Samples(*clip));
}

TEST(WavReader, should_load_wave_format_extensible) {
    // given 16-bit stereo PCM behind the extensible header
    std::string extra;
    putLE(extra, 22, 2);                                                                          // extension size
    putLE(extra, 16, 2);                                                                          // valid bits per sample
    putLE(extra, 0x3, 4);                                                                         // channel mask: front left, front right
    extra += std::string("\x01\x00\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 16); // KSDATAFORMAT_SUBTYPE_PCM
    auto data = std::string("\x01\x00\xff\xff\x00\x80\xff\x7f", 8);

    // when
    auto clip = loadWav(riffWav(0xfffe, 2, 44100, 16, data, extra));

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(SampleFormat({2, 44100, SampleType::Int16}), clip->getFrame(0).format);
    EXPECT_EQ(std::vector<int16_t>({1, -1, -32768, 32767}), int16Samples(*clip));
}

TEST(WavReader, should_mix_an_extensible_wav_by_its_channel_mask) {
    // given 2.1 (front left, front right, LFE) with only the third channel sounding
    std::string extra;
    putLE(extra, 22, 2);
    putLE(extra, 16, 2);
    putLE(extra, 0x0b, 4);
    extra += std::string("\x01\x00\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 16);
    std::string data;
    putLE(data, 0, 2);
    putLE(data, 0, 2);
    putLE(data, 20000, 2);

    // when
    auto withMask = loadWav(riffWav(0xfffe, 3, 44100, 16, data, extra));
    auto withoutMask = loadWav(riffWav(1, 3, 44100, 16, data));

    // then the mask makes it the LFE, which is left out; without one it is the centre
    ASSERT_TRUE(static_cast<bool>(withMask));
    EXPECT_EQ(std::vector<int16_t>({0, 0}), int16Samples(*withMask));
    ASSERT_TRUE(static_cast<bool>(withoutMask));
    EXPECT_EQ(std::vector<int16_t>({8284, 8284}), int16Samples(*withoutMask)); // 20000 * 0.7071 / 1.7071
}

TEST(WavReader, should_mix_more_than_two_channels_down_to_stereo) {
    // given one 5.1 frame with only the front left sounding
    std::string data;
    for (int ch = 0; ch < 6; ++ch) {
        putLE(data, ch == 0 ? 10000 : 0, 2);
    }

    // when
    auto clip = loadWav(riffWav(1, 6, 48000, 16, data));

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(SampleFormat({2, 48000, SampleType::Int16}), clip->getFrame(0).format);
    EXPECT_EQ(std::vector<int16_t>({4142, 0}), int16Samples(*clip));
}

TEST(WavReader, should_load_an_encoding_it_does_not_decode_itself_behind_the_games_wrapper) {
    // given the games' wrapper, whose RIFF header starts at 0x1d6, around 24-bit PCM
    auto inner = riffWav(1, 1, 22050, 24, std::string("\x00\x00\x40", 3));
    std::string wrapped("\xff\xf3\x60\xc4", 4);
    wrapped.resize(0x1d6, '\0');
    wrapped += inner;

    // when
    auto clip = loadWav(wrapped);

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(22050, clip->getFrame(0).format.sampleRate);
    EXPECT_EQ(std::vector<int16_t>({16384}), int16Samples(*clip));
}

TEST(WavReader, should_decode_the_mpeg_layer_3_format_tag_as_an_mp3) {
    // given a WAV that says its data is MPEG Layer 3
    auto wavBytes = riffWav(0x55, 1, 22050, 0, std::string("\xff\xfb\x90", 3));
    auto wav = MemoryInputStream(wavBytes);

    auto mp3Decoder = std::make_unique<MockAudioDecoder>();
    auto mp3DecoderPtr = mp3Decoder.get();
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(ByteBuffer {'\xff', '\xfb', '\x90'}))
        .WillOnce(Return(ByMove(std::move(mp3Decoder))));
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then the data chunk, and not its pad byte, is decoded as an MP3
    EXPECT_EQ(mp3DecoderPtr, decoder.get());
}

TEST(WavReader, should_reject_an_encoding_nothing_decodes) {
    // given
    auto wavBytes = riffWav(0x1234, 1, 22050, 16, std::string(4, '\0'));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // expect
    EXPECT_THROW(reader.load(), ValidationException);
}

TEST(WavReader, should_play_what_is_there_of_a_data_chunk_that_claims_more) {
    // given 16-bit stereo PCM whose data size is a streaming writer's 0xffffffff
    auto wavBytes = riffWav(1, 2, 22050, 16, std::string("\x01\x00\x02\x00\x03\x00\x04\x00", 8));
    wavBytes[40] = wavBytes[41] = wavBytes[42] = wavBytes[43] = '\xff';

    // when
    auto clip = loadWav(wavBytes);

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::vector<int16_t>({1, 2, 3, 4}), int16Samples(*clip));
}

TEST(WavReader, should_not_take_an_empty_data_chunk_of_float_samples_for_an_mp3) {
    // given 32-bit float with a placeholder data size of 0 and samples after it
    auto wavBytes = riffWav(3, 1, 44100, 32, std::string(8, '\0'));
    wavBytes[40] = wavBytes[41] = wavBytes[42] = wavBytes[43] = '\0';
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);
    auto reader = WavReader(wav, mp3DecoderFactory);

    // expect
    reader.load();
}

TEST(WavReader, should_reject_a_header_of_too_many_channels) {
    // given 64 channels of 16-bit PCM, one frame
    auto wavBytes = riffWav(1, 64, 44100, 16, std::string(128, '\0'));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto reader = WavReader(wav, mp3DecoderFactory);

    // expect
    EXPECT_THROW(reader.load(), ValidationException);
}

TEST(WavReader, should_still_decode_the_encodings_the_games_ship_itself) {
    // given 8-bit stereo PCM, which dr_wav would widen to 16 bits
    auto clip = loadWav(riffWav(1, 2, 22050, 8, std::string("\x00\x80\xff\x7f", 4)));

    // then it is decoded here, as it was, and stays 8-bit
    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(SampleFormat({2, 22050, SampleType::Uint8}), clip->getFrame(0).format);
    EXPECT_EQ(ByteBuffer({'\x00', '\x80', '\xff', '\x7f'}), clip->getFrame(0).samples);
}

TEST(WavReader, should_leave_out_the_part_frame_at_the_end_of_a_cut_file) {
    // given 16-bit stereo cut after 6 bytes, and 16-bit mono cut after 5,
    // both claiming 100
    auto stereo = riffWav(1, 2, 22050, 16, std::string("\x01\x00\x02\x00\x03\x00", 6));
    auto mono = riffWav(1, 1, 22050, 16, std::string("\x01\x00\x02\x00\x03", 5));
    for (auto *wav : {&stereo, &mono}) {
        (*wav)[40] = '\x64';
        (*wav)[41] = (*wav)[42] = (*wav)[43] = '\0';
        wav->resize(44 + (wav == &stereo ? 6 : 5));
    }

    // when
    auto stereoClip = loadWav(stereo);
    auto monoClip = loadWav(mono);

    // then only whole frames are kept
    ASSERT_TRUE(static_cast<bool>(stereoClip));
    EXPECT_EQ(std::vector<int16_t>({1, 2}), int16Samples(*stereoClip));
    ASSERT_TRUE(static_cast<bool>(monoClip));
    EXPECT_EQ(std::vector<int16_t>({1, 2}), int16Samples(*monoClip));
}

TEST(WavReader, should_step_over_the_pad_byte_of_an_odd_sized_chunk) {
    // given a LIST chunk of 3 bytes and its pad byte between fmt and data
    auto wav = riffWav(1, 1, 22050, 16, std::string("\x05\x00", 2));
    std::string list("LIST\x03\x00\x00\x00"
                     "abc"
                     "\0",
                     12);
    wav.insert(36, list);

    // when
    auto clip = loadWav(wav);

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::vector<int16_t>({5}), int16Samples(*clip));
}

TEST(WavReader, should_not_turn_back_on_a_chunk_size_that_wraps) {
    // given a chunk whose size, read as a signed skip, is -8 (pointing back
    // at its own header), with and without the pad byte, then a data chunk
    for (uint32_t size : {0xfffffff8u, 0xfffffff7u}) {
        auto wavBytes = riffWav(1, 1, 22050, 16, std::string("\x05\x00", 2));
        std::string junk("junk", 4);
        putLE(junk, size, 4);
        wavBytes.insert(36, junk);

        // when the walk passes the end it stops: no data chunk is found
        auto clip = loadWav(wavBytes);

        // then
        EXPECT_FALSE(static_cast<bool>(clip)) << size;
    }
}

TEST(WavReader, should_step_over_the_pad_byte_of_an_odd_sized_fmt_chunk) {
    // given a fmt chunk of 17 bytes, one past the usual 16, and its pad byte
    auto wavBytes = riffWav(1, 1, 22050, 16, std::string("\x05\x00", 2), std::string("\x00", 1));
    wavBytes.insert(37, std::string("\x00", 1));

    // when
    auto clip = loadWav(wavBytes);

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::vector<int16_t>({5}), int16Samples(*clip));
}

TEST(WavReader, should_find_the_next_chunk_when_a_writer_left_the_pad_byte_out) {
    // given a LIST chunk of 3 bytes with no pad byte before the data chunk
    auto wavBytes = riffWav(1, 1, 22050, 16, std::string("\x05\x00", 2));
    wavBytes.insert(36, std::string("LIST\x03\x00\x00\x00"
                                    "abc",
                                    11));

    // when
    auto clip = loadWav(wavBytes);

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::vector<int16_t>({5}), int16Samples(*clip));
}

TEST(WavReader, should_decode_the_whole_blocks_of_a_cut_ima_file) {
    // given mono IMA ADPCM in 8-byte blocks claiming 16 bytes, cut after 12:
    // a whole block, then a header alone
    auto wavBytes = imaWav(8, std::string("\x00\x00\x00\x00\x00\x00\x00\x00"
                                          "\x00\x00\x00\x00",
                                          12));
    wavBytes[40] = '\x10';

    // when
    auto clip = loadWav(wavBytes);

    // then a header's sample and eight nibbles, then the last header's sample
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(10u, int16Samples(*clip).size());
}

TEST(WavReader, should_keep_the_games_empty_data_chunk_rule_for_every_header_it_applied_to) {
    // given a 4-bit PCM header, one the rule took for MP3-in-WAV before
    auto wavBytes = riffWav(1, 1, 22050, 4, "");
    wavBytes += std::string("\xff\xfb", 2);
    auto wav = MemoryInputStream(wavBytes);
    auto mp3Decoder = std::make_unique<MockAudioDecoder>();
    auto mp3DecoderPtr = mp3Decoder.get();
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(ByteBuffer {'\xff', '\xfb'}))
        .WillOnce(Return(ByMove(std::move(mp3Decoder))));
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then
    EXPECT_EQ(mp3DecoderPtr, decoder.get());
}

TEST(WavReader, should_find_an_unpadded_chunk_whose_size_reads_as_text) {
    // given a LIST chunk of 3 bytes with no pad byte, then a data chunk of
    // 0x140 bytes: one byte on, "ata@" reads as a chunk id too
    std::string samples(0x140, '\0');
    samples[0] = '\x05';
    auto wavBytes = riffWav(1, 1, 22050, 16, samples);
    wavBytes.insert(36, std::string("LIST\x03\x00\x00\x00"
                                    "abc",
                                    11));

    // when
    auto clip = loadWav(wavBytes);

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(0xa0u, int16Samples(*clip).size());
    EXPECT_EQ(5, int16Samples(*clip)[0]);
}

TEST(WavReader, should_honour_a_zero_pad_byte_before_an_unknown_chunk) {
    // given a padded odd chunk followed by a chunk this reader does not know,
    // then the data chunk
    auto wavBytes = riffWav(1, 1, 22050, 16, std::string("\x05\x00", 2));
    wavBytes.insert(36, std::string("abcd\x01\x00\x00\x00"
                                    "x\0"
                                    "wxyz\x02\x00\x00\x00"
                                    "zz",
                                    20));

    // when
    auto clip = loadWav(wavBytes);

    // then
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::vector<int16_t>({5}), int16Samples(*clip));
}

TEST(WavReader, should_take_an_empty_data_chunk_with_no_fmt_chunk_for_an_mp3) {
    // given
    auto wavBytes = std::string("RIFF\x00\x00\x00\x00WAVEdata\x00\x00\x00\x00\xff\xfb", 22);
    auto wav = MemoryInputStream(wavBytes);
    auto mp3Decoder = std::make_unique<MockAudioDecoder>();
    auto mp3DecoderPtr = mp3Decoder.get();
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(ByteBuffer {'\xff', '\xfb'}))
        .WillOnce(Return(ByMove(std::move(mp3Decoder))));
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then
    EXPECT_EQ(mp3DecoderPtr, decoder.get());
}

TEST(WavReader, should_not_take_a_data_chunk_cut_before_its_samples_for_an_mp3) {
    // given a data chunk that claims 10 bytes, with none after its header
    auto wavBytes = riffWav(1, 1, 22050, 16, std::string(10, '\0'));
    wavBytes.resize(44);
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(_)).Times(0);
    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then nothing plays
    ASSERT_TRUE(static_cast<bool>(decoder));
    EXPECT_EQ(0, AudioClip::decodeWhole(*decoder)->getFrameCount());
}
