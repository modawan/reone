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

#include <thread>

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/audio/format/flacdecoder.h"
#include "reone/audio/format/wavreader.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"

#include "../../fixtures/flac.h"

using namespace reone;
using namespace reone::audio;

namespace {

constexpr FlacLayout kStereo16 {2, 16, 44100};
constexpr FlacLayout kMono16 {1, 16, 22050};

/** What a decoder gave, run by run. */
struct Given {
    ByteBuffer samples;
    std::vector<size_t> runSizes;
};

/** Every run \p decoder gives from where it is to the sound's end. */
Given givenBy(IAudioDecoder &decoder) {
    Given given;
    while (auto run = decoder.decode()) {
        given.samples.insert(given.samples.end(), run->samples.begin(), run->samples.end());
        given.runSizes.push_back(run->samples.size());
    }
    return given;
}

ByteBuffer wholeOf(std::string flac, uint32_t runSize = WavReader::kWholeRun) {
    auto stream = MemoryInputStream(flac);
    return givenBy(*openFlac(stream, runSize)).samples;
}

/** \p count bytes of \p layout that are no sound. */
ByteBuffer silence(const FlacLayout &layout, size_t samples) {
    return flacDecoded(layout, FlacSamples(layout.channels, std::vector<int32_t>(samples, 0)));
}

void append(ByteBuffer &to, const ByteBuffer &what) {
    to.insert(to.end(), what.begin(), what.end());
}

/** Bytes among which the decoder finds nothing that starts a frame. */
std::string noFrames(size_t size) {
    return std::string(size, '\0');
}

/** \p frame with a sample changed, so that its check no longer holds. */
std::string damaged(std::string frame) {
    frame[frame.size() / 2] ^= 0x55;
    return frame;
}

/** Counts what is read from it. */
class CountingStream : public MemoryInputStream {
public:
    explicit CountingStream(std::string &bytes) :
        MemoryInputStream(bytes) {
    }

    int read(char *buf, int length) override {
        mostAskedFor = std::max(mostAskedFor, static_cast<size_t>(length));
        int count = MemoryInputStream::read(buf, length);
        bytesRead += static_cast<size_t>(count);
        return count;
    }

    size_t bytesRead {0};
    size_t mostAskedFor {0};
};

/** Counts how far back it is taken, in all. */
class GoneBackStream : public MemoryInputStream {
public:
    explicit GoneBackStream(std::string &bytes) :
        MemoryInputStream(bytes) {
    }

    void seek(int64_t off, SeekOrigin origin) override {
        if (origin == SeekOrigin::Begin && static_cast<size_t>(off) < _position) {
            goneBack += _position - static_cast<size_t>(off);
        }
        MemoryInputStream::seek(off, origin);
    }

    size_t goneBack {0};
};

/** Gives a few bytes to a read, though more are there. */
class ALittleAtATime : public MemoryInputStream {
public:
    explicit ALittleAtATime(std::string &bytes) :
        MemoryInputStream(bytes) {
    }

    int read(char *buf, int length) override {
        _most = _most % 7 + 1;
        return MemoryInputStream::read(buf, std::min(length, _most));
    }

private:
    int _most {0};
};

struct StreamBroke : std::runtime_error {
    StreamBroke() :
        std::runtime_error("stream broke") {
    }
};

/** A stream one of whose calls throws while the test has it broken. */
class BreakingStream : public MemoryInputStream {
public:
    enum class Call {
        None,
        Read,
        Seek,
        Position,
        Length
    };

    explicit BreakingStream(std::string &bytes) :
        MemoryInputStream(bytes) {
    }

    int read(char *buf, int length) override {
        throwIfBroken(Call::Read);
        return MemoryInputStream::read(buf, length);
    }

    void seek(int64_t off, SeekOrigin origin) override {
        throwIfBroken(Call::Seek);
        MemoryInputStream::seek(off, origin);
    }

    size_t position() override {
        throwIfBroken(Call::Position);
        return MemoryInputStream::position();
    }

    size_t length() override {
        throwIfBroken(Call::Length);
        return MemoryInputStream::length();
    }

    Call broken {Call::None};
    /** Whether the broken call was made. */
    bool threw {false};

private:
    void throwIfBroken(Call call) {
        if (call == broken) {
            threw = true;
            throw StreamBroke();
        }
    }
};

} // namespace

TEST(FlacDecoder, should_give_the_samples_a_flac_from_the_reference_encoder_was_made_from) {
    for (auto &flac : encodedFlacs()) {
        SCOPED_TRACE(flac.name);

        // given
        auto stream = MemoryInputStream(flac.bytes);

        // when
        auto decoder = openFlac(stream, 4096);
        auto run = decoder->decode();

        // then
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ((SampleFormat {flac.layout.channels, flac.layout.sampleRate, SampleType::Int16}), run->format);
        decoder->rewind();
        EXPECT_EQ(flacDecoded(flac.layout, flac.samples), givenBy(*decoder).samples);
    }
}

TEST(FlacDecoder, should_give_samples_of_every_width_as_the_nearest_of_16_bits_or_of_8) {
    for (int channels = 1; channels <= 2; ++channels) {
        for (int bits = 4; bits <= 32; ++bits) {
            SCOPED_TRACE(str(boost::format("%d channels of %d bits") % channels % bits));

            // given samples that take in the ends of their range
            const FlacLayout layout {channels, bits, 32000};
            auto samples = flacTestSamples(layout, 200);
            auto flac = flacOf(layout, samples, 64);
            auto stream = MemoryInputStream(flac);

            // when
            auto decoder = openFlac(stream, WavReader::kWholeRun);
            auto run = decoder->decode();

            // then
            ASSERT_TRUE(run.has_value());
            EXPECT_EQ((SampleFormat {channels, 32000, bits <= 8 ? SampleType::Uint8 : SampleType::Int16}), run->format);
            decoder->rewind();
            EXPECT_EQ(flacDecoded(layout, samples), givenBy(*decoder).samples);
        }
    }
}

TEST(FlacDecoder, should_give_a_block_in_runs_of_whole_sample_frames_no_longer_than_the_run_size) {
    // given blocks of 4000 bytes as decoded, of sample frames of four bytes
    auto samples = flacTestSamples(kStereo16, 2000);
    auto flac = flacOf(kStereo16, samples, 1000);
    auto stream = MemoryInputStream(flac);

    // when
    auto given = givenBy(*openFlac(stream, 1022));

    // then
    EXPECT_EQ((std::vector<size_t> {1020, 1020, 1020, 940, 1020, 1020, 1020, 940}), given.runSizes);
    EXPECT_EQ(flacDecoded(kStereo16, samples), given.samples);
}

TEST(FlacDecoder, should_give_no_more_than_a_block_in_a_run_and_a_sample_frame_at_the_least) {
    // given blocks of 400 bytes as decoded
    auto flac = flacOf(kStereo16, flacTestSamples(kStereo16, 250), 100);

    // expect a run to end with its block however long it may be
    {
        auto stream = MemoryInputStream(flac);
        EXPECT_EQ((std::vector<size_t> {400, 400, 200}), givenBy(*openFlac(stream, 16 * 1024)).runSizes);
    }
    {
        auto stream = MemoryInputStream(flac);
        EXPECT_EQ((std::vector<size_t> {400, 400, 200}), givenBy(*openFlac(stream, WavReader::kWholeRun)).runSizes);
    }
    // and a run shorter than a sample frame to hold one
    {
        auto stream = MemoryInputStream(flac);
        auto run = openFlac(stream, 1)->decode();
        ASSERT_TRUE(run.has_value());
        EXPECT_EQ(4ll, run->samples.size());
    }
}

TEST(FlacDecoder, should_decode_blocks_of_every_length_in_one_flac) {
    // given
    const FlacLayout layout {2, 24, 48000};
    const std::vector<size_t> lengths {16, 1000, 65535, 17, 4096, 1};
    auto samples = flacTestSamples(layout, 16 + 1000 + 65535 + 17 + 4096 + 1);
    auto flac = std::string(kFlacMarker) + flacDescription(layout);
    size_t first = 0;
    for (size_t length : lengths) {
        flac += flacFrame(layout, first, flacSamplesFrom(samples, first, length));
        first += length;
    }
    auto stream = MemoryInputStream(flac);

    // when
    auto given = givenBy(*openFlac(stream, WavReader::kWholeRun));

    // then
    EXPECT_EQ((std::vector<size_t> {16 * 4, 1000 * 4, 65535 * 4, 17 * 4, 4096 * 4, 4}), given.runSizes);
    EXPECT_EQ(flacDecoded(layout, samples), given.samples);
}

TEST(FlacDecoder, should_decode_from_where_the_stream_stands_and_start_over_there) {
    // given a FLAC with bytes before it that start like a frame
    auto samples = flacTestSamples(kMono16, 300);
    auto flac = std::string(37, '\xff') + flacOf(kMono16, samples, 100);
    auto stream = MemoryInputStream(flac);
    stream.seek(37, SeekOrigin::Begin);

    // when
    auto decoder = openFlac(stream, WavReader::kWholeRun);

    // then
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(flacDecoded(kMono16, samples), givenBy(*decoder).samples);
        decoder->rewind();
    }
}

TEST(FlacDecoder, should_pass_over_the_metadata_before_the_first_frame_without_reading_it_and_start_over_past_it) {
    // given a picture of more than may be read without samples, and more blocks after it
    auto samples = flacTestSamples(kMono16, 300);
    auto flac = std::string(kFlacMarker) +
                flacDescription(kMono16, false) +
                flacMetadataBlock(6, std::string(3 * kMostFlacReadWithoutSamples, '\xff'), false) +
                flacMetadataBlock(4, std::string(5000, 'c'), false) +
                flacMetadataBlock(1, std::string(100000, '\0'), true) +
                flacFrames(kMono16, samples, 100);
    auto stream = CountingStream(flac);

    // when
    auto decoder = openFlac(stream, WavReader::kWholeRun);

    // then
    EXPECT_LE(stream.bytesRead, 16 * 1024ll);
    EXPECT_EQ(flacDecoded(kMono16, samples), givenBy(*decoder).samples);

    // and when
    stream.bytesRead = 0;
    decoder->rewind();

    // then
    EXPECT_EQ(flacDecoded(kMono16, samples), givenBy(*decoder).samples);
    EXPECT_LE(stream.bytesRead, 16 * 1024ll);
}

TEST(FlacDecoder, should_open_a_flac_of_the_most_metadata_blocks_and_refuse_one_of_more) {
    // given
    auto samples = flacTestSamples(kMono16, 100);
    auto opening = std::string(kFlacMarker) + flacDescription(kMono16, false);
    for (int i = 0; i < kMostFlacMetadataBlocks - 2; ++i) {
        opening += flacMetadataBlock(1, std::string(3, '\0'), false);
    }
    auto frames = flacFrames(kMono16, samples, 100);
    auto most = opening + flacMetadataBlock(1, "", true) + frames;
    auto more = opening + flacMetadataBlock(1, "", false) + flacMetadataBlock(1, "", true) + frames;

    // expect
    EXPECT_EQ(flacDecoded(kMono16, samples), wholeOf(most));
    auto stream = MemoryInputStream(more);
    EXPECT_THROW(openFlac(stream, WavReader::kWholeRun), ValidationException);
}

TEST(FlacDecoder, should_refuse_a_flac_that_does_not_open_with_its_description) {
    // given
    auto frames = flacFrames(kMono16, flacTestSamples(kMono16, 100), 100);
    // What a description holds, without the header of its block.
    auto described = flacDescription(kMono16).substr(4);
    const std::vector<std::pair<std::string, std::string>> flacs {
        {"another block first", std::string(kFlacMarker) + flacMetadataBlock(4, described, false) + flacDescription(kMono16) + frames},
        {"description a byte short", std::string(kFlacMarker) + flacMetadataBlock(0, described.substr(0, 33), true) + frames},
        {"description a byte long", std::string(kFlacMarker) + flacMetadataBlock(0, described + '\0', true) + frames},
        {"no marker", std::string("fLaX") + flacDescription(kMono16) + frames}};

    // expect
    for (auto &[name, bytes] : flacs) {
        SCOPED_TRACE(name);
        auto flac = bytes;
        auto stream = MemoryInputStream(flac);
        EXPECT_THROW(openFlac(stream, WavReader::kWholeRun), ValidationException);
    }
}

TEST(FlacDecoder, should_say_a_flac_that_ends_before_its_first_frame_has_ended) {
    // given
    auto whole = std::string(kFlacMarker) + flacDescription(kMono16, false) + flacMetadataBlock(4, std::string(100, 'c'), true);
    const std::vector<std::pair<std::string, size_t>> cuts {
        {"in its marker", 2},
        {"in its description", 20},
        {"in a block's header", 4 + 38 + 2},
        {"in a block", whole.size() - 1}};

    // expect
    for (auto &[name, size] : cuts) {
        SCOPED_TRACE(name);
        auto flac = whole.substr(0, size);
        auto stream = MemoryInputStream(flac);
        EXPECT_THROW(openFlac(stream, WavReader::kWholeRun), EndOfStreamException);
    }
}

TEST(FlacDecoder, should_refuse_a_layout_it_does_not_decode) {
    // given
    const std::vector<std::pair<std::string, FlacLayout>> layouts {
        {"three channels", {3, 16, 44100}},
        {"eight channels", {8, 16, 44100}},
        {"samples of three bits", {1, 3, 44100}},
        {"no sample rate", {1, 16, 0}}};

    // expect
    for (auto &[name, layout] : layouts) {
        SCOPED_TRACE(name);
        auto flac = std::string(kFlacMarker) + flacDescription(layout) + flacFrames(kMono16, flacTestSamples(kMono16, 100), 100);
        auto stream = MemoryInputStream(flac);
        EXPECT_THROW(openFlac(stream, WavReader::kWholeRun), ValidationException);
    }
}

TEST(FlacDecoder, should_give_nothing_for_a_flac_with_no_frames) {
    // given
    auto flac = std::string(kFlacMarker) + flacDescription(kMono16);
    auto stream = MemoryInputStream(flac);

    // when
    auto decoder = openFlac(stream, WavReader::kWholeRun);

    // then
    EXPECT_FALSE(decoder->decode().has_value());
    decoder->rewind();
    EXPECT_FALSE(decoder->decode().has_value());
}

TEST(FlacDecoder, should_give_what_its_frames_hold_whatever_the_description_says_it_has) {
    // given
    auto samples = flacTestSamples(kMono16, 300);
    auto frames = flacFrames(kMono16, samples, 100);

    // expect
    for (uint64_t claimed : {uint64_t(0), uint64_t(150), uint64_t(1) << 35}) {
        SCOPED_TRACE(claimed);
        EXPECT_EQ(flacDecoded(kMono16, samples), wholeOf(std::string(kFlacMarker) + flacDescription(kMono16, true, claimed) + frames));
    }
}

TEST(FlacDecoder, should_give_the_frames_before_one_the_flac_ends_in) {
    // given
    auto samples = flacTestSamples(kStereo16, 300);
    auto flac = flacOf(kStereo16, samples, 100);
    flac.resize(flac.size() - 150);

    // expect
    EXPECT_EQ(flacDecoded(kStereo16, flacSamplesFrom(samples, 0, 200)), wholeOf(flac));
}

TEST(FlacDecoder, should_give_the_same_from_a_stream_that_gives_a_little_at_a_time) {
    // given
    auto samples = flacTestSamples(kStereo16, 3000);
    auto flac = std::string(kFlacMarker) +
                flacDescription(kStereo16, false) +
                flacMetadataBlock(4, std::string(50, 'c'), true) +
                flacFrames(kStereo16, samples, 1000);
    auto stream = ALittleAtATime(flac);

    // when
    auto given = givenBy(*openFlac(stream, WavReader::kWholeRun));

    // then
    EXPECT_EQ(flacDecoded(kStereo16, samples), given.samples);
}

TEST(FlacDecoder, should_pass_over_a_frame_that_does_not_decode_and_give_silence_in_its_place) {
    // given
    auto samples = flacTestSamples(kStereo16, 500);
    auto flac = std::string(kFlacMarker) + flacDescription(kStereo16);
    for (size_t first = 0; first < 500; first += 100) {
        auto frame = flacFrame(kStereo16, first, flacSamplesFrom(samples, first, 100));
        flac += first == 200 ? damaged(frame) : frame;
    }
    auto expected = flacDecoded(kStereo16, flacSamplesFrom(samples, 0, 200));
    append(expected, silence(kStereo16, 100));
    append(expected, flacDecoded(kStereo16, flacSamplesFrom(samples, 300, 200)));
    auto stream = MemoryInputStream(flac);
    auto decoder = openFlac(stream, WavReader::kWholeRun);

    // expect the same once started over
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(expected, givenBy(*decoder).samples);
        decoder->rewind();
    }
}

TEST(FlacDecoder, should_give_silence_for_missing_frames_in_runs_no_longer_than_the_run_size) {
    // given a FLAC without the three blocks between its second and its last
    auto samples = flacTestSamples(kMono16, 600);
    auto flac = std::string(kFlacMarker) + flacDescription(kMono16) +
                flacFrames(kMono16, flacSamplesFrom(samples, 0, 200), 100) +
                flacFrame(kMono16, 500, flacSamplesFrom(samples, 500, 100));
    auto expected = flacDecoded(kMono16, flacSamplesFrom(samples, 0, 200));
    append(expected, silence(kMono16, 300));
    append(expected, flacDecoded(kMono16, flacSamplesFrom(samples, 500, 100)));
    auto stream = MemoryInputStream(flac);

    // when
    auto given = givenBy(*openFlac(stream, 500));

    // then the silence comes with the block after it
    EXPECT_EQ((std::vector<size_t> {200, 200, 500, 300}), given.runSizes);
    EXPECT_EQ(expected, given.samples);
}

TEST(FlacDecoder, should_give_no_more_than_fifty_blocks_of_silence_for_missing_frames) {
    // given a FLAC whose second block says it comes an hour after the first
    auto samples = flacTestSamples(kMono16, 200);
    auto flac = std::string(kFlacMarker) + flacDescription(kMono16) +
                flacFrame(kMono16, 0, flacSamplesFrom(samples, 0, 100)) +
                flacFrame(kMono16, 3600ull * 22050, flacSamplesFrom(samples, 100, 100));
    auto expected = flacDecoded(kMono16, flacSamplesFrom(samples, 0, 100));
    append(expected, silence(kMono16, 50 * 100));
    append(expected, flacDecoded(kMono16, flacSamplesFrom(samples, 100, 100)));

    // expect
    EXPECT_EQ(expected, wholeOf(flac));
}

TEST(FlacDecoder, should_end_the_sound_at_a_frame_that_is_not_as_the_description_says) {
    // given
    const std::vector<std::pair<std::string, FlacLayout>> others {
        {"another number of channels", {1, 16, 44100}},
        {"another sample rate", {2, 16, 48000}},
        {"samples of other bits", {2, 24, 44100}}};
    auto samples = flacTestSamples(kStereo16, 200);

    for (auto &[name, other] : others) {
        SCOPED_TRACE(name);
        auto flac = flacOf(kStereo16, samples, 100) +
                    flacFrame(other, 200, flacTestSamples(other, 100)) +
                    flacFrame(kStereo16, 300, flacSamplesFrom(samples, 0, 100));
        auto stream = MemoryInputStream(flac);
        auto decoder = openFlac(stream, WavReader::kWholeRun);

        // expect what came before it, and nothing after
        for (int i = 0; i < 2; ++i) {
            SCOPED_TRACE(i);
            ByteBuffer given;
            for (int block = 0; block < 2; ++block) {
                auto run = decoder->decode();
                ASSERT_TRUE(run.has_value());
                append(given, run->samples);
            }
            EXPECT_EQ(flacDecoded(kStereo16, samples), given);
            EXPECT_THROW(decoder->decode(), ValidationException);
            EXPECT_THROW(decoder->decode(), ValidationException);
            // and the same once started over
            decoder->rewind();
        }
    }
}

TEST(FlacDecoder, should_end_the_sound_at_a_second_flac_of_another_layout_that_follows_it) {
    // given
    auto samples = flacTestSamples(kStereo16, 200);
    const FlacLayout other {1, 8, 11025};
    auto flac = flacOf(kStereo16, samples, 100) + flacOf(other, flacTestSamples(other, 200), 100);
    auto stream = MemoryInputStream(flac);

    // when
    auto decoder = openFlac(stream, 16 * 1024);

    // then
    ByteBuffer given;
    EXPECT_THROW(
        while (auto run = decoder->decode()) {
            append(given, run->samples);
        },
        ValidationException);
    EXPECT_EQ(flacDecoded(kStereo16, samples), given);
}

TEST(FlacDecoder, should_decode_a_frame_that_ends_where_the_most_read_without_samples_does_and_none_that_ends_later) {
    // given
    auto samples = flacTestSamples(kMono16, 100);
    auto frame = flacFrame(kMono16, 0, samples);
    auto opening = std::string(kFlacMarker) + flacDescription(kMono16);
    const size_t most = kMostFlacReadWithoutSamples - frame.size();

    // expect
    EXPECT_EQ(flacDecoded(kMono16, samples), wholeOf(opening + noFrames(most - 1) + frame));
    EXPECT_EQ(flacDecoded(kMono16, samples), wholeOf(opening + noFrames(most) + frame));
    auto beyond = opening + noFrames(most + 1) + frame;
    auto stream = MemoryInputStream(beyond);
    auto decoder = openFlac(stream, WavReader::kWholeRun);
    EXPECT_THROW(decoder->decode(), ValidationException);
}

TEST(FlacDecoder, should_decode_a_flac_longer_than_it_may_read_without_samples) {
    // given
    const FlacLayout layout {2, 32, 48000};
    auto samples = flacTestSamples(layout, 80 * 4096);
    auto flac = flacOf(layout, samples, 4096);
    ASSERT_GT(flac.size(), 2 * kMostFlacReadWithoutSamples);

    // expect
    EXPECT_EQ(flacDecoded(layout, samples), wholeOf(flac));
}

TEST(FlacDecoder, should_have_all_it_may_read_without_samples_again_once_started_over) {
    // given a frame as far in as may be read without samples, and after it
    // half as much again that is no sound
    auto samples = flacTestSamples(kMono16, 100);
    auto frame = flacFrame(kMono16, 0, samples);
    auto flac = std::string(kFlacMarker) + flacDescription(kMono16) +
                noFrames(kMostFlacReadWithoutSamples - frame.size()) + frame +
                noFrames(kMostFlacReadWithoutSamples / 2);
    auto stream = MemoryInputStream(flac);
    auto decoder = openFlac(stream, WavReader::kWholeRun);

    // expect
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(flacDecoded(kMono16, samples), givenBy(*decoder).samples);
        decoder->rewind();
    }
}

TEST(FlacDecoder, should_read_no_further_than_the_most_read_without_samples_in_one_call) {
    // given a frame after many times what may be read without samples
    auto flac = std::string(kFlacMarker) + flacDescription(kMono16) +
                noFrames(8 * kMostFlacReadWithoutSamples) +
                flacFrame(kMono16, 0, flacTestSamples(kMono16, 100));
    auto stream = CountingStream(flac);
    auto decoder = openFlac(stream, WavReader::kWholeRun);
    stream.bytesRead = 0;

    // expect
    EXPECT_THROW(decoder->decode(), ValidationException);
    EXPECT_EQ(kMostFlacReadWithoutSamples, stream.bytesRead);
}

TEST(FlacDecoder, should_count_what_it_reads_over_again_as_read_without_samples) {
    // given frames that do not decode, each too long to be looked through
    // again without being read again, and together short of what may be
    // read without samples
    const FlacLayout layout {2, 32, 48000};
    auto flac = std::string(kFlacMarker) + flacDescription(layout);
    for (int i = 0; i < 4; ++i) {
        flac += damaged(flacFrame(layout, i * 25000ull, FlacSamples(2, std::vector<int32_t>(25000, 0))));
    }
    ASSERT_LT(flac.size(), kMostFlacReadWithoutSamples);
    auto stream = CountingStream(flac);
    auto decoder = openFlac(stream, WavReader::kWholeRun);
    stream.bytesRead = 0;

    // expect
    EXPECT_THROW(decoder->decode(), ValidationException);
    EXPECT_EQ(kMostFlacReadWithoutSamples, stream.bytesRead);
}

namespace {

/**
 * A FLAC of \p padding bytes of padding before its first frame, made to be
 * read over again: after a frame come the starts of six more, each of which
 * says it is longer than it is and runs out over those after it, with
 * \p shift bytes that are no frame before the last of them; then a frame
 * that decodes.
 */
std::string flacReadOverAgain(size_t padding, size_t shift, const FlacSamples &samples) {
    const auto longFrame = flacFrame(kMono16, 100, FlacSamples(1, std::vector<int32_t>(10000, 0)));
    const auto start = longFrame.substr(0, longFrame.size() - 2 * 10000 - 2);
    return std::string(kFlacMarker) + flacDescription(kMono16, false) + flacMetadataBlock(1, std::string(padding, '\0'), true) +
           flacFrame(kMono16, 0, samples) + start + start + start + start + start + noFrames(shift) + start +
           noFrames(2 * 10000) + flacFrame(kMono16, 100, samples);
}

} // namespace

TEST(FlacDecoder, should_go_back_over_so_many_lengths_of_a_flac_and_no_more) {
    auto samples = flacTestSamples(kMono16, 100);
    auto expected = flacDecoded(kMono16, samples);
    append(expected, expected);
    bool aByteUnder = false;
    bool atTheMost = false;
    bool aByteOver = false;
    for (size_t shift = 0; shift < kMostFlacLengthsReadAgain; ++shift) {
        // given how far back a FLAC takes the decoder, which the padding
        // before its first frame does not change
        auto roomy = flacReadOverAgain(1000000, shift, samples);
        auto roomyStream = GoneBackStream(roomy);
        auto roomyDecoder = openFlac(roomyStream, WavReader::kWholeRun);
        roomyStream.goneBack = 0;
        ASSERT_EQ(expected, givenBy(*roomyDecoder).samples);
        const size_t goneBack = roomyStream.goneBack;
        const size_t unpadded = flacReadOverAgain(0, shift, samples).size();
        const size_t beyondWholeLengths = goneBack % kMostFlacLengthsReadAgain;

        if (beyondWholeLengths == 0 || beyondWholeLengths == kMostFlacLengthsReadAgain - 1) {
            // expect a FLAC of the length that lets it go back just that
            // far, or a byte further, to give the whole sound
            const size_t length = (goneBack + kMostFlacLengthsReadAgain - 1) / kMostFlacLengthsReadAgain;
            ASSERT_GT(length, unpadded);
            EXPECT_EQ(expected, wholeOf(flacReadOverAgain(length - unpadded, shift, samples)));
            (beyondWholeLengths == 0 ? atTheMost : aByteUnder) = true;
        } else if (beyondWholeLengths == 1) {
            // and one of the length that lets it go back a byte less to
            // end before its last frame
            const size_t length = goneBack / kMostFlacLengthsReadAgain;
            ASSERT_GT(length, unpadded);
            auto shorter = flacReadOverAgain(length - unpadded, shift, samples);
            auto stream = MemoryInputStream(shorter);
            auto decoder = openFlac(stream, WavReader::kWholeRun);
            ASSERT_TRUE(decoder->decode().has_value());
            EXPECT_THROW(decoder->decode(), ValidationException);
            aByteOver = true;
        }
    }
    EXPECT_TRUE(aByteUnder);
    EXPECT_TRUE(atTheMost);
    EXPECT_TRUE(aByteOver);
}

TEST(FlacDecoder, should_go_back_as_far_again_once_started_over) {
    // given a FLAC that takes the decoder back more than half as far as it
    // may go
    auto samples = flacTestSamples(kMono16, 100);
    auto expected = flacDecoded(kMono16, samples);
    append(expected, expected);
    auto flac = flacReadOverAgain(30000, 0, samples);
    auto stream = GoneBackStream(flac);
    auto decoder = openFlac(stream, WavReader::kWholeRun);
    stream.goneBack = 0;

    // when
    auto first = givenBy(*decoder).samples;
    const size_t goneBack = stream.goneBack;
    decoder->rewind();
    auto second = givenBy(*decoder).samples;

    // then
    ASSERT_GT(2 * goneBack, kMostFlacLengthsReadAgain * flac.size());
    EXPECT_EQ(expected, first);
    EXPECT_EQ(expected, second);
}

namespace {

/**
 * A FLAC made to be read over again between frames that decode: a thousand
 * times over, a frame that decodes and after it the starts of two frames
 * that each run out over what follows. No one of them takes the decoder
 * back far, and all of them many times the FLAC's length.
 */
std::string flacReadOverAgainBetweenFrames() {
    auto samples = flacTestSamples(kMono16, 16);
    const auto longFrame = flacFrame(kMono16, 0, FlacSamples(1, std::vector<int32_t>(10000, 0)));
    const auto start = longFrame.substr(0, longFrame.size() - 2 * 10000 - 2);
    auto flac = std::string(kFlacMarker) + flacDescription(kMono16);
    for (int i = 0; i < 1000; ++i) {
        flac += flacFrame(kMono16, 16 * i, samples) + start + start;
    }
    return flac + noFrames(2 * 10000);
}

} // namespace

TEST(FlacDecoder, should_read_a_flac_made_to_be_read_over_again_between_frames_that_decode_so_many_times_and_no_more) {
    // given
    auto flac = flacReadOverAgainBetweenFrames();
    auto stream = CountingStream(flac);

    // when
    auto decoder = openFlac(stream, WavReader::kWholeRun);

    // then it gives some of the frames that decode before it ends
    ASSERT_TRUE(decoder->decode().has_value());
    ASSERT_TRUE(decoder->decode().has_value());
    EXPECT_THROW(givenBy(*decoder), ValidationException);
    EXPECT_LE(stream.bytesRead, (kMostFlacLengthsReadAgain + 1) * flac.size() + 16 * 1024);
}

TEST(FlacDecoder, should_go_back_by_the_length_of_a_flac_and_not_of_the_stream_it_starts_part_of_the_way_into) {
    // given the same FLAC after many times its length of other bytes
    auto flac = flacReadOverAgainBetweenFrames();
    auto bytes = noFrames(50 * flac.size()) + flac;
    auto stream = CountingStream(bytes);
    stream.seek(static_cast<int64_t>(50 * flac.size()), SeekOrigin::Begin);

    // when
    auto decoder = openFlac(stream, WavReader::kWholeRun);

    // then
    EXPECT_THROW(givenBy(*decoder), ValidationException);
    EXPECT_LE(stream.bytesRead, (kMostFlacLengthsReadAgain + 1) * flac.size() + 16 * 1024);
}

TEST(FlacDecoder, should_start_over_from_the_first_sample_wherever_it_has_come_to) {
    // given blocks of four runs each
    auto samples = flacTestSamples(kStereo16, 1000);
    auto flac = flacOf(kStereo16, samples, 400);
    auto whole = flacDecoded(kStereo16, samples);

    // expect: before the first run, part of the way through a block, at a
    // block's end, and after the sound's end
    for (int runsFirst : {0, 1, 4, 9, 100}) {
        SCOPED_TRACE(runsFirst);
        auto stream = MemoryInputStream(flac);
        auto decoder = openFlac(stream, 400);
        for (int i = 0; i < runsFirst; ++i) {
            decoder->decode();
        }
        decoder->rewind();
        decoder->rewind();
        EXPECT_EQ(whole, givenBy(*decoder).samples);
    }
}

TEST(FlacDecoder, should_throw_what_the_stream_threw_and_decode_from_the_start_again_once_the_stream_works) {
    // given a FLAC whose second frame does not decode, and is too long to
    // be looked through again without a seek
    const FlacLayout layout {2, 32, 48000};
    auto first = flacTestSamples(layout, 100);
    auto flac = std::string(kFlacMarker) + flacDescription(layout) +
                flacFrame(layout, 0, first) +
                damaged(flacFrame(layout, 100, FlacSamples(2, std::vector<int32_t>(25000, 0)))) +
                flacFrame(layout, 25100, first);
    // In its place comes silence as long as fifty of the block after it.
    auto expected = flacDecoded(layout, first);
    append(expected, silence(layout, 50 * 100));
    append(expected, flacDecoded(layout, first));

    using Call = BreakingStream::Call;
    for (auto [name, call] : std::vector<std::pair<std::string, Call>> {{"read", Call::Read}, {"seek", Call::Seek}, {"position", Call::Position}, {"length", Call::Length}}) {
        SCOPED_TRACE(name);
        auto stream = BreakingStream(flac);
        auto decoder = openFlac(stream, WavReader::kWholeRun);
        ASSERT_TRUE(decoder->decode().has_value());

        // when
        stream.broken = call;

        // then
        EXPECT_THROW(givenBy(*decoder), StreamBroke);
        EXPECT_TRUE(stream.threw);
        EXPECT_THROW(decoder->decode(), StreamBroke);

        // and when
        stream.broken = Call::None;
        decoder->rewind();

        // then
        EXPECT_EQ(expected, givenBy(*decoder).samples);
    }
}

TEST(FlacDecoder, should_look_through_a_long_frame_again_in_a_flac_that_starts_part_of_the_way_into_the_stream) {
    // given a FLAC whose second frame does not decode, and is too long to
    // be looked through again without a seek, after a little more than that
    // frame's length of other bytes
    const FlacLayout layout {2, 32, 48000};
    auto first = flacTestSamples(layout, 100);
    auto flac = flacOf(layout, first, 100) +
                damaged(flacFrame(layout, 100, FlacSamples(2, std::vector<int32_t>(25000, 0)))) +
                flacFrame(layout, 25100, first) +
                flacFrame(layout, 25200, first);
    auto expected = flacDecoded(layout, first);
    append(expected, silence(layout, 50 * 100));
    append(expected, flacDecoded(layout, first));
    append(expected, flacDecoded(layout, first));
    auto bytes = noFrames(201000) + flac;
    auto stream = MemoryInputStream(bytes);
    stream.seek(201000, SeekOrigin::Begin);

    // when
    auto given = givenBy(*openFlac(stream, WavReader::kWholeRun));

    // then
    EXPECT_EQ(expected, given.samples);
}

TEST(FlacDecoder, should_give_nothing_it_held_once_starting_over_has_failed) {
    // given a decoder that holds most of a block still
    auto samples = flacTestSamples(kStereo16, 1000);
    auto flac = flacOf(kStereo16, samples, 400);
    auto stream = BreakingStream(flac);
    auto decoder = openFlac(stream, 400);
    ASSERT_TRUE(decoder->decode().has_value());

    // when
    stream.broken = BreakingStream::Call::Seek;

    // then
    EXPECT_THROW(decoder->rewind(), StreamBroke);
    EXPECT_THROW(decoder->decode(), StreamBroke);

    // and when
    stream.broken = BreakingStream::Call::None;
    decoder->rewind();

    // then
    EXPECT_EQ(flacDecoded(kStereo16, samples), givenBy(*decoder).samples);
}

TEST(FlacDecoder, should_not_open_on_a_stream_that_throws_and_throw_what_it_threw) {
    // given
    auto flac = flacOf(kMono16, flacTestSamples(kMono16, 100), 100);

    using Call = BreakingStream::Call;
    for (auto [name, call] : std::vector<std::pair<std::string, Call>> {{"read", Call::Read}, {"seek", Call::Seek}, {"position", Call::Position}, {"length", Call::Length}}) {
        SCOPED_TRACE(name);
        auto stream = BreakingStream(flac);
        stream.broken = call;

        // expect
        EXPECT_THROW(openFlac(stream, WavReader::kWholeRun), StreamBroke);
    }
}

TEST(FlacDecoder, should_say_it_holds_as_much_of_the_stored_sound_as_it_reads_at_once) {
    // given
    auto flac = flacOf(kStereo16, flacTestSamples(kStereo16, 50000), 4096);
    auto stream = CountingStream(flac);

    // when
    auto decoder = openFlac(stream, 16 * 1024);

    // then it says so from the first, and of no more as it goes on
    EXPECT_GT(decoder->inputBytes(), 0ll);
    EXPECT_EQ(stream.mostAskedFor, decoder->inputBytes());
    const size_t atFirst = decoder->inputBytes();
    givenBy(*decoder);
    EXPECT_EQ(atFirst, decoder->inputBytes());
    EXPECT_EQ(stream.mostAskedFor, decoder->inputBytes());
}

TEST(FlacDecoder, should_stop_between_blocks_when_decoded_whole) {
    // given
    auto flac = flacOf(kMono16, flacTestSamples(kMono16, 1000), 100);
    auto stream = MemoryInputStream(flac);
    auto decoder = openFlac(stream, WavReader::kWholeRun);
    int asked = 0;

    // when
    auto clip = AudioClip::decodeWhole(*decoder, [&]() { return ++asked > 3; });

    // then
    EXPECT_EQ(3, clip->getFrameCount());
}

TEST(FlacDecoder, should_decode_on_many_threads_at_once_each_its_own_flac) {
    // given
    const FlacLayout layout {2, 24, 48000};
    auto samples = flacTestSamples(layout, 20000);
    auto expected = flacDecoded(layout, samples);
    auto encoded = encodedFlacs();
    const int count = 8;
    std::vector<std::string> flacs(count, flacOf(layout, samples, 1000));
    std::vector<ByteBuffer> given(count);
    std::vector<ByteBuffer> givenOfEncoded(count);

    // when
    std::vector<std::thread> threads;
    for (int i = 0; i < count; ++i) {
        threads.emplace_back([&, i]() {
            auto stream = MemoryInputStream(flacs[i]);
            given[i] = givenBy(*openFlac(stream, 4096)).samples;
            auto bytes = encoded[0].bytes;
            givenOfEncoded[i] = wholeOf(bytes, 4096);
        });
    }
    for (auto &thread : threads) {
        thread.join();
    }

    // then
    for (int i = 0; i < count; ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(expected, given[i]);
        EXPECT_EQ(flacDecoded(encoded[0].layout, encoded[0].samples), givenOfEncoded[i]);
    }
}
