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
#include "reone/system/stream/memoryinput.h"

using namespace reone;
using namespace reone::audio;

// A silent MPEG-1 Layer III frame at 128 kbps and 44.1 kHz: a header, then
// side information and main data that are all zero.
static ByteBuffer silentFrame(bool stereo) {
    ByteBuffer frame(417, '\0');
    frame[0] = '\xff';
    frame[1] = '\xfb';                    // MPEG-1, Layer III, no CRC
    frame[2] = '\x90';                    // 128 kbps, 44.1 kHz, no padding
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

TEST(Mp3Decoder, should_stop_decoding_between_frames_when_told_to) {
    // given
    auto decoder = Mp3Decoder(silentFrames(3, false));
    int asked = 0;

    // when decoding is stopped once the first frame is in
    auto clip = AudioClip::decodeWhole(decoder, [&asked]() { return ++asked > 1; });

    // then
    EXPECT_EQ(1, clip->getFrameCount());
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

// An MP3 read from a stream a part at a time.

namespace {

void append(ByteBuffer &data, const ByteBuffer &more) {
    data.insert(data.end(), more.begin(), more.end());
}

// Frames that differ, so that one lost, repeated or out of place shows.
const std::vector<int> kChannelsOfMixedFrames {1, 2, 2, 1, 2};

ByteBuffer mixedFrames() {
    ByteBuffer data;
    for (int channels : kChannelsOfMixedFrames) {
        append(data, silentFrame(channels == 2));
    }
    return data;
}

// Enough of them that the MP3 is read in several parts.
ByteBuffer manyMixedFrames() {
    ByteBuffer data;
    for (int i = 0; i < 8; ++i) {
        append(data, mixedFrames());
    }
    return data;
}

/** The channels of each run of samples a decoder gives, to its end. */
std::vector<int> channelsOfRuns(IAudioDecoder &decoder) {
    std::vector<int> channels;
    while (auto run = decoder.decode()) {
        if (!run->samples.empty()) {
            channels.push_back(run->format.channels);
        }
    }
    return channels;
}

/**
 * The MP3 decodes the same read in parts as given whole, for each of enough
 * part sizes that a part ends at every place in a frame.
 */
void expectTheSameReadInPartsOfManySizes(ByteBuffer data) {
    auto whole = Mp3Decoder(ByteBuffer(data));
    const auto expected = channelsOfRuns(whole);
    for (size_t partSize = Mp3Decoder::kLookAhead + 1; partSize < Mp3Decoder::kLookAhead + 440; ++partSize) {
        MemoryInputStream stream(data);
        auto decoder = Mp3Decoder(stream, partSize);
        ASSERT_EQ(expected, channelsOfRuns(decoder)) << "in parts of " << partSize;
    }
}

/**
 * Headers that leave their frame's length to be worked out, of MPEG-2
 * layer III frames at 22.05 kHz, among frames.
 */
ByteBuffer framesAfterHeadersWithNoLength() {
    const ByteBuffer header {'\xff', '\xf3', '\x00', '\xc4'};
    ByteBuffer data;
    for (int i = 0; i < 16; ++i) {
        append(data, header);
        data.insert(data.end(), 24, '\x55');
        append(data, header);
        data.insert(data.end(), 40, '\x55');
        append(data, silentFrame(false));
        append(data, silentFrame(true));
        append(data, silentFrame(true));
    }
    return data;
}

/** Gives no more than so many bytes to a read, though more are there. */
class ALittleAtATime : public MemoryInputStream {
public:
    ALittleAtATime(ByteBuffer &bytes, int most) :
        MemoryInputStream(bytes), _most(most) {
    }

    int read(char *buf, int length) override {
        return MemoryInputStream::read(buf, std::min(length, _most));
    }

private:
    int _most;
};

} // namespace

TEST(Mp3Decoder, should_give_every_frame_wherever_a_part_of_the_mp3_ends_in_it) {
    auto data = manyMixedFrames();
    auto whole = Mp3Decoder(ByteBuffer(data));
    ASSERT_EQ(40ll, channelsOfRuns(whole).size());

    expectTheSameReadInPartsOfManySizes(data);
}

// After bytes that are no frame libmad looks for the next one, and takes
// a frame it finds while looking only if another follows it. Where a part
// runs out it has to go on in the next as it was: looking, or on a frame.
TEST(Mp3Decoder, should_take_the_same_bytes_for_frames_wherever_a_part_ends_among_bytes_that_are_none) {
    ByteBuffer data;
    for (int i = 0; i < 16; ++i) {
        // a stray byte, then a frame with no frame after it
        data.push_back('\xff');
        append(data, silentFrame(false));
        data.insert(data.end(), 8, '\0');
        append(data, silentFrame(true));
        append(data, silentFrame(true));
    }

    expectTheSameReadInPartsOfManySizes(data);
}

// A header may leave its frame's length to be worked out from where the
// next frame is. libmad has to be given enough of the MP3 to find it in.
TEST(Mp3Decoder, should_work_out_a_frame_length_the_same_wherever_a_part_ends) {
    expectTheSameReadInPartsOfManySizes(framesAfterHeadersWithNoLength());
}

// A stream may give less than it is asked for with more still to come.
TEST(Mp3Decoder, should_work_out_a_frame_length_the_same_from_a_stream_that_gives_a_little_at_a_time) {
    auto data = framesAfterHeadersWithNoLength();
    auto whole = Mp3Decoder(ByteBuffer(data));
    const auto expected = channelsOfRuns(whole);

    for (int most : {1, 100, 417}) {
        auto stream = ALittleAtATime(data, most);
        auto decoder = Mp3Decoder(stream);
        EXPECT_EQ(expected, channelsOfRuns(decoder)) << most << " bytes at a time";
    }
}

// Bytes can pass for the header of a frame longer than a part. No frame of
// an MP3 that plays is, so the decoder looks for the next frame past them.
TEST(Mp3Decoder, should_go_on_to_the_frames_after_what_passes_for_a_frame_too_long_for_a_part) {
    const size_t partSize = 9000;
    // Layer II headers that leave the frame's length to be worked out. Two
    // at 48 kHz, 6,102 bytes apart, give libmad a bit rate. At that rate
    // the frame of the third, at 32 kHz, is 9,153 bytes.
    const ByteBuffer header48 {'\xff', '\xfd', '\x04', '\xc4'};
    const ByteBuffer header32 {'\xff', '\xfd', '\x08', '\xc4'};
    ByteBuffer data;
    for (int i = 0; i < 2; ++i) {
        append(data, header48);
        data.insert(data.end(), 6098, '\x55');
    }
    append(data, header32);
    data.insert(data.end(), 40, '\x55');
    append(data, silentFrames(60, true));
    MemoryInputStream stream(data);
    auto decoder = Mp3Decoder(stream, partSize);

    auto channels = channelsOfRuns(decoder);

    // The bytes before the frames pass for mono ones.
    EXPECT_EQ(60, std::count(channels.begin(), channels.end(), 2));
}

// However many bytes that are no MP3 lie before the next frame, one call
// reads through no more than two parts of them.
TEST(Mp3Decoder, should_give_its_caller_a_run_of_nothing_now_and_then_through_bytes_that_are_no_frame) {
    ByteBuffer data = silentFrames(2, true);
    data.insert(data.end(), 10 * Mp3Decoder::kPartSize, '\x55');
    append(data, silentFrames(3, true));
    MemoryInputStream stream(data);
    auto decoder = Mp3Decoder(stream);

    int frames = 0;
    size_t mostReadInOneCall = 0;
    while (true) {
        size_t before = stream.position();
        auto run = decoder.decode();
        mostReadInOneCall = std::max(mostReadInOneCall, stream.position() - before);
        if (!run) {
            break;
        }
        frames += run->samples.empty() ? 0 : 1;
    }

    EXPECT_EQ(5, frames);
    EXPECT_LE(mostReadInOneCall, 2 * Mp3Decoder::kPartSize);
}

TEST(Mp3Decoder, should_decode_whole_the_frames_either_side_of_bytes_that_are_no_frame) {
    ByteBuffer data = silentFrames(2, true);
    data.insert(data.end(), 10 * Mp3Decoder::kPartSize, '\x55');
    append(data, silentFrames(3, true));
    auto decoder = Mp3Decoder(data);

    auto clip = AudioClip::decodeWhole(decoder);

    ASSERT_EQ(5, clip->getFrameCount());
    for (int i = 0; i < 5; ++i) {
        EXPECT_FALSE(clip->getFrame(i).samples.empty());
    }
}

TEST(Mp3Decoder, should_refuse_a_part_too_short_to_look_ahead_in) {
    ByteBuffer data = silentFrames(2, true);
    MemoryInputStream stream(data);

    EXPECT_THROW(Mp3Decoder(stream, Mp3Decoder::kLookAhead), std::invalid_argument);
}

TEST(Mp3Decoder, should_end_at_a_last_frame_cut_short_wherever_a_part_ends) {
    auto data = manyMixedFrames();
    data.resize(data.size() - 100);
    auto whole = Mp3Decoder(ByteBuffer(data));
    ASSERT_EQ(39ll, channelsOfRuns(whole).size());

    expectTheSameReadInPartsOfManySizes(data);
}

TEST(Mp3Decoder, should_start_over_when_rewound) {
    auto data = mixedFrames();
    MemoryInputStream stream(data);
    auto decoder = Mp3Decoder(stream);
    const auto all = kChannelsOfMixedFrames;

    // part of the way in
    decoder.decode();
    decoder.decode();
    decoder.rewind();
    EXPECT_EQ(all, channelsOfRuns(decoder));

    // and from its end: the first frame follows the last
    decoder.rewind();
    EXPECT_EQ(all, channelsOfRuns(decoder));
}

TEST(Mp3Decoder, should_read_no_more_of_a_long_mp3_than_the_part_it_is_decoding) {
    auto data = silentFrames(2000, false);
    MemoryInputStream stream(data);
    auto decoder = Mp3Decoder(stream);

    ASSERT_TRUE(decoder.decode().has_value());

    EXPECT_LE(stream.position(), Mp3Decoder::kPartSize);
    EXPECT_LT(stream.position(), data.size() / 10);
}
