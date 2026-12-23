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
using testing::Ref;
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

    size_t mp3Start = 0;
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    EXPECT_CALL(mp3DecoderFactory, create(Ref(wav)))
        .WillOnce([&](IInputStream &mp3) {
            mp3Start = mp3.position();
            return std::move(mp3Decoder);
        });

    auto reader = WavReader(wav, mp3DecoderFactory);

    // when
    auto decoder = reader.load();

    // then the bytes after the header are decoded as an MP3
    EXPECT_EQ(mp3DecoderPtr, decoder.get());
    EXPECT_EQ(wavBytes.size() - 1, mp3Start);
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

// Samples read from the WAV a run at a time.

// A 16-bit stereo PCM WAV whose data chunk says it holds dataSize bytes,
// followed by whatever else is given.
static std::string pcmWav(uint32_t dataSize, const std::string &dataAndWhatFollows) {
    return StringBuilder()
        .append("RIFF")
        .append("\x00\x00\x00\x00", 4)
        .append("WAVE")
        .append("fmt ")
        .append("\x10\x00\x00\x00", 4)
        .append("\x01\x00", 2)         // PCM
        .append("\x02\x00", 2)         // stereo
        .append("\x22\x56\x00\x00", 4) // sample rate
        .append("\x00\x00\x00\x00", 4) // byte rate
        .append("\x04\x00", 2)         // block align
        .append("\x10\x00", 2)         // bits per sample
        .append("data")
        .append(std::string {static_cast<char>(dataSize), '\0', '\0', '\0'})
        .append(dataAndWhatFollows)
        .string();
}

static std::vector<std::string> runsOf(IAudioDecoder &decoder) {
    std::vector<std::string> runs;
    while (auto run = decoder.decode()) {
        runs.emplace_back(run->samples.begin(), run->samples.end());
    }
    return runs;
}

TEST(WavReader, should_give_pcm_in_runs_of_whole_sample_frames_up_to_the_end_of_the_data) {
    // given nine bytes of data and a pad byte, then a chunk that is not samples
    auto wavBytes = pcmWav(9, std::string("012345678\0LIST", 14));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    // a run of six bytes at most: one sample frame of four
    auto reader = WavReader(wav, mp3DecoderFactory, 6);

    // when
    auto decoder = reader.load();

    // then
    EXPECT_EQ((std::vector<std::string> {"0123", "4567", "8"}), runsOf(*decoder));
}

TEST(WavReader, should_give_ima_adpcm_in_runs_of_whole_blocks_with_the_samples_one_run_holds) {
    // given three blocks and a header with two bytes after it
    const std::string blocks("\x00\x00\x03\x00\x12\x34\x56\x78"
                             "\x10\x00\x05\x00\x9a\xbc\xde\xf0"
                             "\x00\x01\x07\x00\x21\x43\x65\x87"
                             "\x34\x12\x00\x00\x9a\xbc",
                             30);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto wholeBytes = imaWav(8, blocks);
    auto wholeWav = MemoryInputStream(wholeBytes);
    auto whole = runsOf(*WavReader(wholeWav, mp3DecoderFactory).load());
    ASSERT_EQ(1ll, whole.size());

    // when a run is of twenty bytes at most: two blocks
    auto wavBytes = imaWav(8, blocks);
    auto wav = MemoryInputStream(wavBytes);
    auto runs = runsOf(*WavReader(wav, mp3DecoderFactory, 20).load());

    // then
    ASSERT_EQ(2ll, runs.size());
    EXPECT_EQ(36ll, runs[0].size());
    EXPECT_EQ(whole[0], runs[0] + runs[1]);
}

TEST(WavReader, should_start_the_samples_over_when_rewound) {
    // given
    auto wavBytes = pcmWav(10, "0123456789");
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto decoder = WavReader(wav, mp3DecoderFactory, 4).load();
    const std::vector<std::string> all {"0123", "4567", "89"};

    // when part of the way in
    decoder->decode();
    decoder->rewind();

    // then
    EXPECT_EQ(all, runsOf(*decoder));
    // and from the end: the first run follows the last
    decoder->rewind();
    EXPECT_EQ(all, runsOf(*decoder));
}

static std::string sizeBytes(uint32_t size) {
    std::string bytes;
    for (int i = 0; i < 4; ++i) {
        bytes.push_back(static_cast<char>(size >> (8 * i)));
    }
    return bytes;
}

// The WAV with its data chunk saying it holds dataSize bytes, whatever it holds.
static std::string withDataSize(std::string wav, uint32_t dataSize) {
    return wav.replace(40, 4, sizeBytes(dataSize));
}

TEST(WavReader, should_refuse_a_data_chunk_that_says_it_holds_more_than_the_stream_does_before_reading_it) {
    // given PCM and IMA ADPCM with eight bytes of data, saying they hold one
    // byte more, or as many as a size can say
    const std::string data("\x00\x00\x03\x00\x12\x34\x56\x78", 8);
    for (const auto &wav : {pcmWav(8, data), imaWav(8, data)}) {
        for (uint32_t dataSize : {9u, std::numeric_limits<uint32_t>::max()}) {
            for (uint32_t runSize : {WavReader::kWholeRun, 1u}) {
                SCOPED_TRACE(wav.substr(20, 2) == std::string("\x01\x00", 2) ? "PCM" : "IMA ADPCM");
                SCOPED_TRACE(dataSize);
                SCOPED_TRACE(runSize);
                auto wavBytes = withDataSize(wav, dataSize);
                auto stream = MemoryInputStream(wavBytes);
                auto mp3DecoderFactory = MockMp3DecoderFactory();
                auto reader = WavReader(stream, mp3DecoderFactory, runSize);

                // expect
                EXPECT_THROW(reader.load(), EndOfStreamException);
                EXPECT_EQ(44ll, stream.position());
            }
        }
    }
}

namespace {

// A WAV made up as it is read: what it opens with, then as many zero bytes
// as asked for, however many that is, then what it ends with. No zero is held.
//
// It is only read forwards: a reader that goes back over chunks it has read
// could go round them for ever, so that fails instead.
class SilentWavStream : public IInputStream {
public:
    SilentWavStream(std::string opening, uint32_t silence, std::string ending = "") :
        _opening(std::move(opening)),
        _ending(std::move(ending)),
        _endingStart(_opening.size() + silence),
        _length(_endingStart + _ending.size()) {
    }

    void seek(int64_t offset, SeekOrigin origin) override {
        if (origin == SeekOrigin::Current) {
            offset += _position;
        } else if (origin == SeekOrigin::End) {
            offset += _length;
        }
        if (offset < static_cast<int64_t>(_position)) {
            throw std::logic_error("the WAV was read backwards");
        }
        _position = static_cast<size_t>(offset);
    }

    int readByte() override {
        char byte;
        return read(&byte, 1) == 1 ? static_cast<uint8_t>(byte) : -1;
    }

    int read(char *buf, int len) override {
        const size_t count = std::min<size_t>(len, _position < _length ? _length - _position : 0);
        for (size_t i = 0; i < count; ++i, ++_position) {
            if (_position < _opening.size()) {
                buf[i] = _opening[_position];
            } else {
                buf[i] = _position < _endingStart ? '\0' : _ending[_position - _endingStart];
            }
        }
        return static_cast<int>(count);
    }

    size_t position() override { return _position; }
    size_t length() override { return _length; }

private:
    std::string _opening;
    std::string _ending;
    size_t _endingStart;
    size_t _length;
    size_t _position {0};
};

// The most silence such a WAV is given: as much as a chunk's size can say, or
// a little less where a size_t could not then say how long the WAV is. Either
// way it is more than one read can hold, and odd.
constexpr uint32_t kMostSilence = static_cast<uint32_t>(std::min<uint64_t>(
    std::numeric_limits<uint32_t>::max(),
    std::numeric_limits<size_t>::max() - 1024));

} // namespace

TEST(WavReader, should_read_data_larger_than_one_read_can_hold_only_in_bounded_runs) {
    constexpr uint32_t kMostOneReadHolds = std::numeric_limits<int>::max();
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &header : {pcmWav(0, ""), imaWav(8, "")}) {
        SCOPED_TRACE(header.substr(20, 2) == std::string("\x01\x00", 2) ? "PCM" : "IMA ADPCM");

        // expect the most one read holds to be taken as one run
        auto most = SilentWavStream(withDataSize(header, kMostOneReadHolds), kMostOneReadHolds);
        EXPECT_TRUE(static_cast<bool>(WavReader(most, mp3DecoderFactory).load()));

        // and a byte more to be refused as one run, before it is read
        auto more = SilentWavStream(withDataSize(header, kMostOneReadHolds + 1), kMostOneReadHolds + 1);
        EXPECT_THROW(WavReader(more, mp3DecoderFactory).load(), ValidationException);
        EXPECT_EQ(44ll, more.position());

        // and the most there can be to be read in bounded runs
        auto all = SilentWavStream(withDataSize(header, kMostSilence), kMostSilence);
        auto decoder = WavReader(all, mp3DecoderFactory, 16 * 1024).load();
        ASSERT_TRUE(static_cast<bool>(decoder));
        ASSERT_TRUE(decoder->decode().has_value());
        EXPECT_EQ(44ll + 16 * 1024, all.position());
    }
}

TEST(WavReader, should_refuse_a_chunk_before_the_data_that_says_it_holds_more_than_the_stream_does) {
    // given WAVs with 28 bytes left after the header of the format chunk,
    // and 16 after that of a LIST chunk
    const auto wav = pcmWav(4, "0123");
    const auto wavWithList = std::string(wav).insert(36, "LIST" + sizeBytes(4) + "info");
    const std::tuple<std::string, size_t, uint32_t> chunks[] {{wav, 16, 28}, {wavWithList, 40, 16}};
    for (const auto &[bytes, sizeAt, left] : chunks) {
        // that say one byte more, or a size that as a signed one is back to
        // the chunk's own header
        for (uint32_t size : {left + 1, 0xfffffff8u}) {
            SCOPED_TRACE(bytes.substr(sizeAt - 4, 4));
            SCOPED_TRACE(size);
            auto stream = SilentWavStream(std::string(bytes).replace(sizeAt, 4, sizeBytes(size)), 0);
            auto mp3DecoderFactory = MockMp3DecoderFactory();

            // expect
            EXPECT_THROW(WavReader(stream, mp3DecoderFactory).load(), EndOfStreamException);
            EXPECT_EQ(sizeAt + 4, stream.position());
        }
    }
}

TEST(WavReader, should_refuse_a_format_chunk_too_small_for_its_fields) {
    // given a format chunk that ends a byte into its last field
    auto stream = SilentWavStream(pcmWav(4, "0123").replace(16, 4, sizeBytes(15)), 0);
    auto mp3DecoderFactory = MockMp3DecoderFactory();

    // expect
    EXPECT_THROW(WavReader(stream, mp3DecoderFactory).load(), ValidationException);
}

TEST(WavReader, should_find_the_data_past_a_format_chunk_of_more_than_its_fields_and_a_chunk_of_more_than_one_read_can_hold) {
    // given a format chunk with two bytes after its fields, and a LIST chunk
    // the stream holds all of, with its pad byte
    const auto wav = pcmWav(4, "0123").replace(16, 4, sizeBytes(18)).insert(36, 2, '\0');
    auto stream = SilentWavStream(wav.substr(0, 38) + "LIST" + sizeBytes(kMostSilence), kMostSilence, wav.substr(38).insert(0, 1, '\0'));
    auto mp3DecoderFactory = MockMp3DecoderFactory();

    // when
    auto decoder = WavReader(stream, mp3DecoderFactory).load();

    // then
    ASSERT_TRUE(static_cast<bool>(decoder));
    EXPECT_EQ((std::vector<std::string> {"0123"}), runsOf(*decoder));
}

TEST(WavReader, should_find_the_data_past_a_chunk_of_an_odd_size_with_its_pad_byte_and_without) {
    // given a format chunk of 17 bytes, and a LIST chunk of five
    const auto wav = pcmWav(4, "0123");
    const auto oddFormat = std::string(wav).replace(16, 4, sizeBytes(17)).insert(36, 1, '\x7f');
    const auto oddList = std::string(wav).insert(36, "LIST" + sizeBytes(5) + "infos");
    const std::pair<std::string, size_t> chunks[] {{oddFormat, 37}, {oddList, 49}};
    for (const auto &[bytes, end] : chunks) {
        for (const auto &pad : {std::string(1, '\0'), std::string()}) {
            SCOPED_TRACE(end);
            SCOPED_TRACE(pad.size());
            auto wavBytes = std::string(bytes).insert(end, pad);
            auto stream = MemoryInputStream(wavBytes);
            auto mp3DecoderFactory = MockMp3DecoderFactory();

            // when
            auto decoder = WavReader(stream, mp3DecoderFactory).load();

            // then
            ASSERT_TRUE(static_cast<bool>(decoder));
            EXPECT_EQ((std::vector<std::string> {"0123"}), runsOf(*decoder));
        }
    }
}

TEST(WavReader, should_give_no_decoder_when_the_stream_ends_at_a_chunk_of_an_odd_size_or_its_pad_byte) {
    const auto wav = pcmWav(4, "0123").substr(0, 36) + "LIST" + sizeBytes(5) + "infos";
    for (const auto &pad : {std::string(), std::string(1, '\0')}) {
        SCOPED_TRACE(pad.size());
        auto wavBytes = wav + pad;
        auto stream = MemoryInputStream(wavBytes);
        auto mp3DecoderFactory = MockMp3DecoderFactory();

        // expect
        EXPECT_FALSE(static_cast<bool>(WavReader(stream, mp3DecoderFactory).load()));
    }
}

TEST(WavReader, should_decode_an_mp3_in_a_wav_from_the_stream_and_start_it_over_at_its_first_frame) {
    // given a WAV whose data chunk has no size, then two MP3 frames
    ByteBuffer frame(417, '\0');
    frame[0] = '\xff';
    frame[1] = '\xfb';
    frame[2] = '\x90';
    frame[3] = '\xc4';
    auto wavBytes = pcmWav(0, std::string(frame.begin(), frame.end()) + std::string(frame.begin(), frame.end()));
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = Mp3DecoderFactory();

    // when
    auto decoder = WavReader(wav, mp3DecoderFactory).load();

    // then
    EXPECT_EQ(2ll, runsOf(*decoder).size());
    decoder->rewind();
    EXPECT_EQ(2ll, runsOf(*decoder).size());
}
