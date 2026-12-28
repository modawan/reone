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
        _mostAskedForAtOnce = std::max(_mostAskedForAtOnce, len);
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

    /** The most bytes one read has asked it for. */
    int mostAskedForAtOnce() const { return _mostAskedForAtOnce; }

private:
    std::string _opening;
    std::string _ending;
    size_t _endingStart;
    size_t _length;
    size_t _position {0};
    int _mostAskedForAtOnce {0};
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

// Samples stored in more than 16 bits, or as floating point numbers.

namespace {

// A number's bytes, the lowest first.
std::string bytesOf(uint32_t number, int count) {
    std::string bytes;
    for (int i = 0; i < count; ++i) {
        bytes.push_back(static_cast<char>(number >> (8 * i)));
    }
    return bytes;
}

constexpr uint16_t kPcm = 1;
constexpr uint16_t kFloat = 3;
constexpr uint16_t kExtensible = 0xfffe;

constexpr uint32_t kFrontLeft = 0x1;
constexpr uint32_t kFrontRight = 0x2;
constexpr uint32_t kFrontCenter = 0x4;

// What ends the name an extensible format gives a format that has a tag.
const std::string kSubFormatEnd("\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 14);

/** What a WAV's format chunk says. */
struct WavFormat {
    uint16_t tag {kPcm};
    uint16_t channels {1};
    uint16_t bitsPerSample {16};
    /** The size of a sample of every channel, unless it is to say otherwise. */
    std::optional<uint16_t> blockAlign;
    /** What follows the fields every format has. */
    std::string more;
};

// What an extensible format adds: its own size, the bits in use, the
// speakers and the format's name.
std::string extensionOf(uint16_t validBits, uint32_t speakers, uint16_t subFormat, uint16_t size = 22, const std::string &subFormatEnd = kSubFormatEnd) {
    return bytesOf(size, 2) + bytesOf(validBits, 2) + bytesOf(speakers, 4) + bytesOf(subFormat, 2) + subFormatEnd;
}

WavFormat extensibleOf(uint16_t subFormat, uint16_t channels, uint16_t bitsPerSample, uint16_t validBits, uint32_t speakers) {
    return WavFormat {kExtensible, channels, bitsPerSample, std::nullopt, extensionOf(validBits, speakers, subFormat)};
}

// A chunk with the pad byte one of an odd size ends with.
std::string chunkOf(const std::string &id, const std::string &content) {
    return id + bytesOf(static_cast<uint32_t>(content.size()), 4) + content + std::string(content.size() % 2, '\0');
}

// A WAV at 22,050 Hz in the format, holding the data.
std::string wavOf(const WavFormat &format, const std::string &data) {
    const uint16_t blockAlign = format.blockAlign.value_or(format.channels * (format.bitsPerSample / 8));
    return "RIFF" + bytesOf(0, 4) + "WAVE" +
           chunkOf("fmt ", bytesOf(format.tag, 2) + bytesOf(format.channels, 2) + bytesOf(22050, 4) + bytesOf(0, 4) + bytesOf(blockAlign, 2) + bytesOf(format.bitsPerSample, 2) + format.more) +
           "data" + bytesOf(static_cast<uint32_t>(data.size()), 4) + data;
}

// A run's 16-bit samples as numbers.
std::vector<int> samplesOf(const AudioClip::Frame &run) {
    std::vector<int> samples;
    for (size_t i = 0; i + 1 < run.samples.size(); i += 2) {
        const int low = static_cast<uint8_t>(run.samples[i]);
        const int high = static_cast<int8_t>(run.samples[i + 1]);
        samples.push_back(high * 256 + low);
    }
    return samples;
}

// The 16-bit samples of a WAV, read in runs of the size given.
std::vector<int> samplesOfWav(std::string wavBytes, uint32_t runSize = WavReader::kWholeRun) {
    auto wav = MemoryInputStream(wavBytes);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto decoder = WavReader(wav, mp3DecoderFactory, runSize).load();
    std::vector<int> samples;
    while (auto run = decoder->decode()) {
        EXPECT_EQ(static_cast<int>(SampleType::Int16), static_cast<int>(run->format.type));
        EXPECT_EQ(22050, run->format.sampleRate);
        auto more = samplesOf(*run);
        samples.insert(samples.end(), more.begin(), more.end());
    }
    return samples;
}

/** A sample as it is stored and the 16-bit sample it is to be given as. */
struct Sample {
    uint32_t stored;
    int given;
};

std::vector<int> givenOf(const std::vector<Sample> &samples) {
    std::vector<int> given;
    for (const auto &sample : samples) {
        given.push_back(sample.given);
    }
    return given;
}

std::string storedOf(const std::vector<Sample> &samples, int size) {
    std::string stored;
    for (const auto &sample : samples) {
        stored += bytesOf(sample.stored, size);
    }
    return stored;
}

// A signed number as its bits stand.
constexpr uint32_t bitsOf(int64_t number) {
    return static_cast<uint32_t>(number);
}

} // namespace

TEST(WavReader, should_give_24_bit_samples_as_the_nearest_16_bit_ones_and_the_higher_of_two_as_near) {
    // given samples a 16-bit step of which is 256, each next to one unlike it
    const std::vector<Sample> samples {
        {bitsOf(0), 0},
        {bitsOf(1), 0},
        {bitsOf(-1), 0},
        // either side of half a step, and half a step itself
        {bitsOf(127), 0},
        {bitsOf(-127), 0},
        {bitsOf(128), 1},
        {bitsOf(-128), 0},
        {bitsOf(129), 1},
        {bitsOf(-129), -1},
        // and of a step and a half
        {bitsOf(383), 1},
        {bitsOf(-383), -1},
        {bitsOf(384), 2},
        {bitsOf(-384), -1},
        {bitsOf(-385), -2},
        // what is left out matters: 4660 steps and 86 parts in 256, or 160
        {bitsOf(0x123456), 4660},
        {bitsOf(-0x123456), -4660},
        {bitsOf(0x1234a0), 4661},
        {bitsOf(-0x1234a0), -4661},
        // where one byte carries into the next
        {bitsOf(0x00ffff), 256},
        {bitsOf(-0x010000), -256},
        {bitsOf(0x008000), 128},
        {bitsOf(-0x008000), -128},
        // the top: the last sample below half a step from it, then those held to it
        {bitsOf(0x7fff7f), 32767},
        {bitsOf(0x7fff80), 32767},
        {bitsOf(0x7fffff), 32767},
        // the bottom: nothing is held
        {bitsOf(-0x7fff80), -32767},
        {bitsOf(-0x7fff81), -32768},
        {bitsOf(-0x800000), -32768},
    };

    // expect
    EXPECT_EQ(givenOf(samples), samplesOfWav(wavOf(WavFormat {kPcm, 1, 24}, storedOf(samples, 3))));
}

TEST(WavReader, should_give_32_bit_samples_as_the_nearest_16_bit_ones_and_the_higher_of_two_as_near) {
    // given samples a 16-bit step of which is 65,536
    const std::vector<Sample> samples {
        {bitsOf(0), 0},
        {bitsOf(1), 0},
        {bitsOf(-1), 0},
        {bitsOf(32767), 0},
        {bitsOf(-32767), 0},
        {bitsOf(32768), 1},
        {bitsOf(-32768), 0},
        {bitsOf(-32769), -1},
        {bitsOf(98303), 1},
        {bitsOf(98304), 2},
        {bitsOf(-98304), -1},
        {bitsOf(-98305), -2},
        // 4660 steps and 22,136 parts in 65,536, or 43,981
        {bitsOf(0x12345678), 4660},
        {bitsOf(-0x12345678), -4660},
        {bitsOf(0x1234abcd), 4661},
        {bitsOf(-0x1234abcd), -4661},
        {bitsOf(0x0000ffff), 1},
        {bitsOf(-0x00010000), -1},
        {bitsOf(0x00800000), 128},
        {bitsOf(-0x00800000), -128},
        {bitsOf(0x7fff7fff), 32767},
        {bitsOf(0x7fff8000), 32767},
        {bitsOf(0x7fffffff), 32767},
        {bitsOf(-0x7fff8000), -32767},
        {bitsOf(-0x7fff8001), -32768},
        {bitsOf(-0x80000000ll), -32768},
    };

    // expect
    EXPECT_EQ(givenOf(samples), samplesOfWav(wavOf(WavFormat {kPcm, 1, 32}, storedOf(samples, 4))));
}

TEST(WavReader, should_give_floating_point_samples_as_the_nearest_16_bit_ones_held_within_what_16_bits_say) {
    // given numbers as their bits stand; a 16-bit step is one part in 32,768
    const std::vector<Sample> samples {
        {0x00000000, 0},      // 0
        {0x80000000, 0},      // -0
        {0x3f000000, 16384},  // 0.5
        {0xbf000000, -16384}, // -0.5
        {0x3e800000, 8192},   // 0.25
        {0x3dcccccd, 3277},   // 0.1: 3276.8 steps
        {0xbdcccccd, -3277},  // -0.1
        {0x3f333333, 22938},  // 0.7: 22,937.6 steps
        {0x38000000, 1},      // one step
        {0xb8000000, -1},     // one step down
        // half a step, and the numbers next to it on either side
        {0x377fffff, 0},
        {0x37800000, 1},
        {0x37800001, 1},
        {0xb77fffff, 0},
        {0xb7800000, 0},
        {0xb7800001, -1},
        // a step and a half
        {0x38400000, 2},
        {0xb8400000, -1},
        // the top: half a step under the highest sample, half a step over it,
        // the number next below one, one, and the number next above it
        {0x3f7ffd00, 32767},
        {0x3f7fff00, 32767},
        {0x3f7fffff, 32767},
        {0x3f800000, 32767},
        {0x3f800001, 32767},
        // the bottom: the number next above minus one, minus one, and the
        // number next below it
        {0xbf7fffff, -32768},
        {0xbf800000, -32768},
        {0xbf800001, -32768},
        // well past full scale, as far as a number goes, and without end
        {0x40000000, 32767},  // 2
        {0xc0000000, -32768}, // -2
        {0x7f7fffff, 32767},
        {0xff7fffff, -32768},
        {0x7f800000, 32767},
        {0xff800000, -32768},
        // not numbers
        {0x7fc00000, 0},
        {0xffc00000, 0},
        {0x7f800001, 0},
        // too small to be whole numbers of anything
        {0x00000001, 0},
        {0x80000001, 0},
        {0x007fffff, 0},
        {0x807fffff, 0},
    };

    // expect
    EXPECT_EQ(givenOf(samples), samplesOfWav(wavOf(WavFormat {kFloat, 1, 32}, storedOf(samples, 4))));
}

TEST(WavReader, should_give_wide_samples_in_runs_of_whole_frames_left_before_right_and_none_for_bytes_too_few_for_a_frame) {
    // given three frames of 24-bit stereo, the left unlike the right, and two bytes more
    const std::string data = bytesOf(bitsOf(0x010000), 3) + bytesOf(bitsOf(-0x010000), 3) +
                             bytesOf(bitsOf(0x020000), 3) + bytesOf(bitsOf(-0x020000), 3) +
                             bytesOf(bitsOf(0x030000), 3) + bytesOf(bitsOf(-0x030000), 3) +
                             std::string("\x00\x7f", 2);
    auto wavBytes = wavOf(WavFormat {kPcm, 2, 24}, data);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto runsOfSize = [&](uint32_t runSize) {
        auto wav = MemoryInputStream(wavBytes);
        auto decoder = WavReader(wav, mp3DecoderFactory, runSize).load();
        std::vector<std::vector<int>> runs;
        while (auto run = decoder->decode()) {
            EXPECT_EQ(2, run->format.channels);
            runs.push_back(samplesOf(*run));
        }
        return runs;
    };
    using Runs = std::vector<std::vector<int>>;

    // expect a run of 13 bytes at most to be two frames of six, and the last to stop with the last whole frame
    EXPECT_EQ((Runs {{256, -256, 512, -512}, {768, -768}}), runsOfSize(13));
    // and one of less than a frame to be a frame, with no run for the two bytes
    EXPECT_EQ((Runs {{256, -256}, {512, -512}, {768, -768}}), runsOfSize(1));
    // and the whole in one
    EXPECT_EQ((Runs {{256, -256, 512, -512, 768, -768}}), runsOfSize(WavReader::kWholeRun));
}

TEST(WavReader, should_give_the_same_wide_samples_whatever_the_run_and_again_from_the_first_when_rewound) {
    // given a thousand frames of stereo in each kind, no two samples alike
    std::string numbers;
    uint32_t number = 1;
    for (int i = 0; i < 2000; ++i) {
        number = number * 1664525 + 1013904223;
        numbers += bytesOf(number, 4);
    }
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &format : {WavFormat {kPcm, 2, 24}, WavFormat {kPcm, 2, 32}, WavFormat {kFloat, 2, 32}}) {
        SCOPED_TRACE(format.tag);
        SCOPED_TRACE(format.bitsPerSample);
        // 24-bit frames are six bytes: the numbers go in whole
        auto wavBytes = wavOf(format, numbers.substr(0, numbers.size() / 6 * 6));
        auto whole = samplesOfWav(wavBytes);
        // 7,998 bytes of them: of 32 bits, six bytes short of a last frame
        ASSERT_EQ(7998u / (format.bitsPerSample / 8) / 2 * 2, whole.size());

        // expect
        for (uint32_t runSize : {1u, 7u, 100u, 4096u, 16u * 1024}) {
            SCOPED_TRACE(runSize);
            EXPECT_EQ(whole, samplesOfWav(wavBytes, runSize));
        }

        // and when rewound part of the way in, and from the end, twice over
        auto wav = MemoryInputStream(wavBytes);
        auto decoder = WavReader(wav, mp3DecoderFactory, 100).load();
        decoder->decode();
        decoder->decode();
        for (int time = 0; time < 3; ++time) {
            decoder->rewind();
            std::vector<int> again;
            while (auto run = decoder->decode()) {
                auto more = samplesOf(*run);
                again.insert(again.end(), more.begin(), more.end());
            }
            EXPECT_EQ(whole, again);
        }
    }
}

// A WAV whose stream gives fewer bytes than it says it holds, as a file does
// that was cut short after it was opened.
class CutShortWavStream : public MemoryInputStream {
public:
    CutShortWavStream(std::string &given, size_t missing) :
        MemoryInputStream(given),
        _missing(missing) {
    }

    size_t length() override { return MemoryInputStream::length() + _missing; }

private:
    size_t _missing;
};

TEST(WavReader, should_fail_on_wide_samples_the_stream_stops_short_of_and_give_none_for_what_it_read) {
    // given four 24-bit samples said, of which the stream gives two and a byte
    auto wavBytes = withDataSize(wavOf(WavFormat {kPcm, 1, 24}, ""), 12) + std::string(7, '\x01');
    auto wav = CutShortWavStream(wavBytes, 5);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    auto decoder = WavReader(wav, mp3DecoderFactory).load();
    ASSERT_TRUE(static_cast<bool>(decoder));

    // expect
    EXPECT_THROW(decoder->decode(), EndOfStreamException);
}

TEST(WavReader, should_read_wide_samples_a_piece_at_a_time_however_much_a_run_holds) {
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &format : {WavFormat {kPcm, 2, 24}, WavFormat {kPcm, 2, 32}, WavFormat {kFloat, 1, 32}}) {
        SCOPED_TRACE(format.tag);
        SCOPED_TRACE(format.bitsPerSample);
        const uint32_t frameSize = format.channels * format.bitsPerSample / 8;
        // the most read at once: 16 KiB, in whole frames
        const uint32_t pieceSize = 16 * 1024 / frameSize * frameSize;
        const auto header = wavOf(format, "");

        // expect a megabyte and more in one run to be asked for a piece at a time
        constexpr uint32_t kSize = 1200000;
        auto whole = SilentWavStream(withDataSize(header, kSize), kSize);
        auto decoder = WavReader(whole, mp3DecoderFactory).load();
        auto run = decoder->decode();
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ(kSize / (format.bitsPerSample / 8) * 2, run->samples.size());
        EXPECT_EQ(static_cast<int>(pieceSize), whole.mostAskedForAtOnce());
        EXPECT_EQ(pieceSize, decoder->inputBytes());
        EXPECT_FALSE(decoder->decode().has_value());

        // and the most there can be to be read in bounded runs, each of whole frames
        auto all = SilentWavStream(withDataSize(header, kMostSilence), kMostSilence);
        auto bounded = WavReader(all, mp3DecoderFactory, 4096).load();
        ASSERT_TRUE(static_cast<bool>(bounded));
        run = bounded->decode();
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ(44ll + 4096 / frameSize * frameSize, all.position());
        EXPECT_EQ(4096 / frameSize * format.channels * 2, run->samples.size());
        EXPECT_EQ(4096 / frameSize * frameSize, bounded->inputBytes());
    }
}

TEST(WavReader, should_read_an_extensible_format_as_the_format_it_names_whatever_bits_are_in_use) {
    struct Case {
        const char *name;
        WavFormat format;
        std::string data;
        SampleType type;
        /** What is given: the stored bytes, or 16-bit samples. */
        std::string given;
    };
    const std::string plus = bytesOf(4660, 2);
    const std::string minus = bytesOf(bitsOf(-4660), 2);
    const std::vector<Case> cases {
        {"16-bit mono", extensibleOf(kPcm, 1, 16, 16, kFrontCenter), plus, SampleType::Int16, plus},
        {"8-bit stereo", extensibleOf(kPcm, 2, 8, 8, kFrontLeft | kFrontRight), std::string("\x80\xff", 2), SampleType::Uint8, std::string("\x80\xff", 2)},
        {"12 bits in 16", extensibleOf(kPcm, 1, 16, 12, kFrontCenter), bytesOf(0x1230, 2), SampleType::Int16, bytesOf(0x1230, 2)},
        {"24-bit stereo", extensibleOf(kPcm, 2, 24, 24, kFrontLeft | kFrontRight), bytesOf(bitsOf(0x123456), 3) + bytesOf(bitsOf(-0x123456), 3), SampleType::Int16, plus + minus},
        // the bits in use are the highest: 0x123450 and 0x123456 are the samples
        {"20 bits in 24", extensibleOf(kPcm, 1, 24, 20, kFrontCenter), bytesOf(bitsOf(0x123450), 3) + bytesOf(bitsOf(-0x123450), 3), SampleType::Int16, plus + minus},
        {"24 bits in 32", extensibleOf(kPcm, 2, 32, 24, kFrontLeft | kFrontRight), bytesOf(bitsOf(0x12345600), 4) + bytesOf(bitsOf(-0x12345600), 4), SampleType::Int16, plus + minus},
        {"floating point", extensibleOf(kFloat, 1, 32, 32, kFrontCenter), bytesOf(0x3f000000, 4) + bytesOf(0xbf000000, 4), SampleType::Int16, bytesOf(16384, 2) + bytesOf(bitsOf(-16384), 2)},
        {"no speakers named", extensibleOf(kPcm, 2, 24, 24, 0), bytesOf(bitsOf(0x123456), 3) + bytesOf(bitsOf(-0x123456), 3), SampleType::Int16, plus + minus},
        {"more after the format's name", WavFormat {kExtensible, 1, 24, std::nullopt, extensionOf(24, kFrontCenter, kPcm, 24) + "\x01\x02"}, bytesOf(bitsOf(0x123456), 3), SampleType::Int16, plus},
    };
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &c : cases) {
        SCOPED_TRACE(c.name);
        auto wavBytes = wavOf(c.format, c.data);
        auto wav = MemoryInputStream(wavBytes);

        // when
        auto decoder = WavReader(wav, mp3DecoderFactory).load();
        auto run = decoder->decode();

        // then
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ(static_cast<int>(c.type), static_cast<int>(run->format.type));
        EXPECT_EQ(c.format.channels, run->format.channels);
        EXPECT_EQ(c.given, std::string(run->samples.begin(), run->samples.end()));
    }
}

TEST(WavReader, should_refuse_an_extensible_format_that_names_no_format_it_reads_or_says_what_cannot_be) {
    struct Case {
        const char *name;
        WavFormat format;
    };
    auto with = [](std::string more) {
        return WavFormat {kExtensible, 2, 24, std::nullopt, std::move(more)};
    };
    auto changed = [](std::string bytes, size_t at) {
        bytes[at] ^= 1;
        return bytes;
    };
    const uint32_t stereo = kFrontLeft | kFrontRight;
    const std::vector<Case> cases {
        // the format's name
        {"A-law", with(extensionOf(24, stereo, 6))},
        {"IMA ADPCM", with(extensionOf(24, stereo, 0x11))},
        {"a name that ends otherwise", with(extensionOf(24, stereo, kPcm, 22, changed(kSubFormatEnd, 13)))},
        {"a name that goes on otherwise", with(extensionOf(24, stereo, kPcm, 22, changed(kSubFormatEnd, 0)))},
        // the bits in use
        {"no bits in use", with(extensionOf(0, stereo, kPcm))},
        {"more bits in use than there are", with(extensionOf(25, stereo, kPcm))},
        {"a floating point number in part", extensibleOf(kFloat, 2, 32, 24, stereo)},
        {"room for a sample that is not whole bytes", extensibleOf(kPcm, 2, 4, 4, stereo)},
        // the extension's size
        {"an extension smaller than its fields", with(extensionOf(24, stereo, kPcm, 21))},
        {"no extension", with(extensionOf(24, stereo, kPcm, 0))},
        {"an extension larger than the chunk", with(extensionOf(24, stereo, kPcm, 23))},
        {"a chunk cut short of the format's name", with(extensionOf(24, stereo, kPcm).substr(0, 22))},
        {"a chunk with no extension", with("")},
    };
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &c : cases) {
        SCOPED_TRACE(c.name);
        auto wavBytes = wavOf(c.format, std::string(12, '\0'));
        auto wav = MemoryInputStream(wavBytes);

        // expect
        EXPECT_THROW(WavReader(wav, mp3DecoderFactory).load(), ValidationException);
    }
}

// One half of a stereo sound split in two comes as one channel that names
// the left speaker or the right.
TEST(WavReader, should_read_an_extensible_format_whatever_speakers_it_names_one_channel_as_one_and_two_left_before_right) {
    struct Case {
        const char *name;
        uint16_t channels;
        uint32_t speakers;
    };
    const std::vector<Case> cases {
        {"one channel on the left", 1, kFrontLeft},
        {"one channel on the right", 1, kFrontRight},
        {"one channel, two speakers", 1, kFrontLeft | kFrontRight},
        {"two channels, one speaker", 2, kFrontCenter},
        {"two channels, three speakers", 2, kFrontLeft | kFrontRight | kFrontCenter},
        {"two channels behind", 2, 0x10 | 0x20},
    };
    const std::string data = bytesOf(bitsOf(0x123456), 3) + bytesOf(bitsOf(-0x123456), 3);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &c : cases) {
        SCOPED_TRACE(c.name);
        auto wavBytes = wavOf(extensibleOf(kPcm, c.channels, 24, 24, c.speakers), data);
        auto wav = MemoryInputStream(wavBytes);

        // when
        auto decoder = WavReader(wav, mp3DecoderFactory).load();
        auto run = decoder->decode();

        // then the samples in the order they are stored
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ(c.channels, run->format.channels);
        EXPECT_EQ((std::vector<int> {4660, -4660}), samplesOf(*run));
    }
}

// An extensible format says how big a frame is. Bytes too few for one, where
// the data stops short, are no samples: no run is given for them, and none
// that holds nothing.
TEST(WavReader, should_give_only_the_whole_frames_of_extensible_8_and_16_bit_samples_whatever_the_run_and_again_when_rewound) {
    struct Case {
        const char *name;
        WavFormat format;
        std::string data;
        /** How many of the bytes are whole frames. */
        size_t whole;
    };
    const std::string bytes("\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b", 11);
    const auto mono16 = extensibleOf(kPcm, 1, 16, 16, kFrontCenter);
    const auto stereo8 = extensibleOf(kPcm, 2, 8, 8, kFrontLeft | kFrontRight);
    const auto stereo16 = extensibleOf(kPcm, 2, 16, 16, kFrontLeft | kFrontRight);
    const std::vector<Case> cases {
        {"16-bit mono and a byte", mono16, bytes.substr(0, 5), 4},
        {"8-bit stereo and a byte", stereo8, bytes.substr(0, 5), 4},
        {"16-bit stereo and a byte", stereo16, bytes.substr(0, 9), 8},
        {"16-bit stereo and two bytes", stereo16, bytes.substr(0, 10), 8},
        {"16-bit stereo and three bytes", stereo16, bytes.substr(0, 11), 8},
        {"16-bit stereo, less than a frame", stereo16, bytes.substr(0, 3), 0},
        {"16-bit mono, less than a sample", mono16, bytes.substr(0, 1), 0},
    };
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &c : cases) {
        SCOPED_TRACE(c.name);
        const uint32_t frameSize = c.format.channels * c.format.bitsPerSample / 8;
        auto wavBytes = wavOf(c.format, c.data);
        // in one run, and in runs of a frame, of two, and of a frame and a half
        for (uint32_t runSize : {WavReader::kWholeRun, 1u, 2 * frameSize, frameSize + frameSize / 2}) {
            SCOPED_TRACE(runSize);
            auto wav = MemoryInputStream(wavBytes);
            auto decoder = WavReader(wav, mp3DecoderFactory, runSize).load();
            ASSERT_TRUE(static_cast<bool>(decoder));

            // expect, and the same when rewound from the end
            for (int time = 0; time < 2; ++time) {
                std::string given;
                while (auto run = decoder->decode()) {
                    EXPECT_FALSE(run->samples.empty());
                    EXPECT_EQ(0u, run->samples.size() % frameSize);
                    if (runSize != WavReader::kWholeRun) {
                        EXPECT_LE(run->samples.size(), std::max(runSize / frameSize, 1u) * frameSize);
                    }
                    given.append(run->samples.begin(), run->samples.end());
                }
                EXPECT_EQ(c.data.substr(0, c.whole), given);
                decoder->rewind();
            }
        }
    }
}

// A PCM format of 8 or 16 bits is read whatever its block align says, as it
// always was. An extensible one says more of itself, and is held to it.
TEST(WavReader, should_refuse_an_extensible_format_of_8_or_16_bits_whose_block_align_is_not_the_size_of_its_frames) {
    struct Case {
        const char *name;
        uint16_t channels;
        uint16_t bitsPerSample;
        uint16_t blockAlign;
    };
    const std::vector<Case> cases {
        {"8-bit stereo, none", 2, 8, 0},
        {"8-bit stereo, a sample's", 2, 8, 1},
        {"8-bit stereo, two frames'", 2, 8, 4},
        {"16-bit mono, none", 1, 16, 0},
        {"16-bit mono, a byte's", 1, 16, 1},
        {"16-bit mono, two frames'", 1, 16, 4},
        {"16-bit stereo, a sample's", 2, 16, 2},
    };
    const std::string data("\x01\x02\x03\x04", 4);
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &c : cases) {
        SCOPED_TRACE(c.name);
        auto extensible = extensibleOf(kPcm, c.channels, c.bitsPerSample, c.bitsPerSample, 0);
        extensible.blockAlign = c.blockAlign;
        auto extensibleBytes = wavOf(extensible, data);
        auto extensibleWav = MemoryInputStream(extensibleBytes);
        auto ordinaryBytes = wavOf(WavFormat {kPcm, c.channels, c.bitsPerSample, c.blockAlign}, data);
        auto ordinaryWav = MemoryInputStream(ordinaryBytes);

        // expect
        EXPECT_THROW(WavReader(extensibleWav, mp3DecoderFactory).load(), ValidationException);

        // and the same said by a format that is not extensible to be read
        auto decoder = WavReader(ordinaryWav, mp3DecoderFactory).load();
        ASSERT_TRUE(static_cast<bool>(decoder));
        auto run = decoder->decode();
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ(data, std::string(run->samples.begin(), run->samples.end()));
    }
}

TEST(WavReader, should_refuse_samples_it_does_not_read_and_wide_ones_not_laid_out_by_their_size) {
    struct Case {
        const char *name;
        WavFormat format;
    };
    const std::vector<Case> cases {
        // compressed, and never read as PCM
        {"MS ADPCM", WavFormat {2, 1, 4}},
        {"A-law", WavFormat {6, 1, 8}},
        {"mu-law", WavFormat {7, 1, 8}},
        {"MPEG Layer III with data", WavFormat {0x55, 1, 16}},
        // sizes of sample
        {"64-bit floating point", WavFormat {kFloat, 1, 64}},
        {"16-bit floating point in blocks of four", WavFormat {kFloat, 1, 16, 4}},
        {"64-bit PCM", WavFormat {kPcm, 1, 64}},
        {"20-bit PCM", WavFormat {kPcm, 1, 20, 3}},
        // 24 bits kept in four bytes, and frames that are not a sample of every channel
        {"24-bit PCM in blocks of four", WavFormat {kPcm, 1, 24, 4}},
        {"32-bit stereo PCM in blocks of four", WavFormat {kPcm, 2, 32, 4}},
        {"floating point with no block align", WavFormat {kFloat, 1, 32, 0}},
        {"extensible 24-bit PCM in blocks of eight", WavFormat {kExtensible, 2, 24, 8, extensionOf(24, kFrontLeft | kFrontRight, kPcm)}},
        // more channels than are played
        {"three channels", WavFormat {kPcm, 3, 24}},
        {"six channels", WavFormat {kExtensible, 6, 24, std::nullopt, extensionOf(24, 0x3f, kPcm)}},
    };
    auto mp3DecoderFactory = MockMp3DecoderFactory();
    for (const auto &c : cases) {
        SCOPED_TRACE(c.name);
        auto wavBytes = wavOf(c.format, std::string(48, '\0'));
        auto wav = MemoryInputStream(wavBytes);

        // expect
        EXPECT_THROW(WavReader(wav, mp3DecoderFactory).load(), ValidationException);
    }
}
