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

#include <gtest/gtest.h>

#include "reone/audio/format/vorbisdecoder.h"

#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"

#include "../../fixtures/vorbis.h"

using namespace reone;
using namespace reone::audio;

namespace {

constexpr uint32_t kNoLimit = std::numeric_limits<uint32_t>::max();

/// Runs the decoder gives with samples in them, up to its end.
std::vector<AudioClip::Frame> runsOf(IAudioDecoder &decoder) {
    std::vector<AudioClip::Frame> runs;
    while (auto run = decoder.decode()) {
        if (!run->samples.empty()) {
            runs.push_back(std::move(*run));
        }
    }
    return runs;
}

std::string samplesOf(const std::vector<AudioClip::Frame> &runs) {
    std::string samples;
    for (auto &run : runs) {
        samples.append(run.samples.begin(), run.samples.end());
    }
    return samples;
}

std::string decoded(std::string ogg, uint32_t runSize = kNoLimit) {
    MemoryInputStream stream(ogg);
    return samplesOf(runsOf(*openVorbis(stream, runSize)));
}

/// Gives a byte or a few at a time, as a stream may.
class Trickle : public MemoryInputStream {
public:
    using MemoryInputStream::MemoryInputStream;

    int read(char *buf, int len) override {
        return MemoryInputStream::read(buf, std::min(len, 1 + _reads++ % 7));
    }

private:
    int _reads {0};
};

} // namespace

TEST(VorbisDecoder, should_give_every_sample_of_each_channel_as_16_bits) {
    for (int channels : {1, 2}) {
        SCOPED_TRACE(channels);
        // given
        auto samples = vorbisTestSamples(channels, 30001);
        auto ogg = joined(vorbisPages({channels, 32000}, samples));
        MemoryInputStream stream(ogg);

        // when
        auto runs = runsOf(*openVorbis(stream, kNoLimit));

        // then
        for (auto &run : runs) {
            ASSERT_EQ((SampleFormat {channels, 32000, SampleType::Int16}), run.format);
        }
        auto given = samplesOf(runs);
        ASSERT_EQ(30001u * channels * 2, given.size());
        int furthest = 0;
        for (size_t i = 0; i < 30001; ++i) {
            for (int channel = 0; channel < channels; ++channel) {
                auto at = reinterpret_cast<const unsigned char *>(&given[2 * (i * channels + channel)]);
                int sample = boost::endian::load_little_s16(at);
                furthest = std::max(furthest, std::abs(sample - static_cast<int>(samples[channel][i] * 32768.0f)));
            }
        }
        // Vorbis does not keep a sound as it was: at this quality it is
        // within a hundredth of full scale.
        EXPECT_LT(furthest, 328);
    }
}

TEST(VorbisDecoder, should_give_the_same_samples_whatever_the_run_size_and_however_the_stream_gives_its_bytes_and_again_when_started_over) {
    // given
    auto ogg = joined(vorbisPages({2, 44100}, vorbisTestSamples(2, 20000)));
    auto whole = decoded(ogg);
    std::string before(100, 'x');
    auto inside = before + ogg;

    for (uint32_t runSize : {1u, 1000u, 16384u}) {
        SCOPED_TRACE(runSize);
        Trickle stream(inside);
        stream.seek(static_cast<int64_t>(before.size()), SeekOrigin::Begin);
        auto decoder = openVorbis(stream, runSize);

        // when, then: part of the way, then from the start
        size_t most = 0;
        std::string first;
        while (first.size() < whole.size() / 2) {
            auto run = decoder->decode();
            ASSERT_TRUE(run.has_value());
            most = std::max(most, run->samples.size());
            first.append(run->samples.begin(), run->samples.end());
        }
        EXPECT_LE(most, std::max(runSize, 4u));
        EXPECT_EQ(whole.substr(0, first.size()), first);
        decoder->rewind();
        EXPECT_EQ(whole, samplesOf(runsOf(*decoder)));
        EXPECT_FALSE(decoder->decode().has_value());
        decoder->rewind();
        EXPECT_EQ(whole, samplesOf(runsOf(*decoder)));
    }
}

TEST(VorbisDecoder, should_pass_over_comments_of_any_size_without_holding_them) {
    // given
    auto samples = vorbisTestSamples(1, 5000);
    auto plain = joined(vorbisPages({1, 44100}, samples));
    // A picture of three times what a packet may be.
    auto pictured = joined(vorbisPages({1, 44100}, samples, 1, 3 * kMostVorbisPacketSize));
    MemoryInputStream stream(pictured);
    auto decoder = openVorbis(stream, kNoLimit);

    // when
    size_t held = 0;
    size_t emptyRuns = 0;
    std::string given;
    while (auto run = decoder->decode()) {
        held = std::max(held, decoder->inputBytes());
        emptyRuns += run->samples.empty();
        given.append(run->samples.begin(), run->samples.end());
    }

    // then
    EXPECT_EQ(decoded(plain), given);
    EXPECT_LT(held, 256u * 1024);
    // The caller gets to stop on the way.
    EXPECT_GE(emptyRuns, 3 * kMostVorbisPacketSize / kMostVorbisReadAtOnce);
}

TEST(VorbisDecoder, should_decode_the_first_vorbis_stream_of_several_side_by_side) {
    // given: a stream of something else, and a second Vorbis one, laid between
    auto pages = vorbisPages({1, 44100}, vorbisTestSamples(1, 30000), 7);
    auto others = oggPages({"OpusHead", "what is in it", "and more"}, 8);
    auto second = vorbisPages({1, 22050}, vorbisTestSamples(1, 3000), 9);
    ASSERT_GE(pages.size(), 4u);
    std::string ogg = others[0] + pages[0] + second[0] + others[1] + pages[1] + joined(second, 1) + others[2] + joined(pages, 2);

    // expect
    EXPECT_EQ(decoded(joined(pages)), decoded(ogg));
}

TEST(VorbisDecoder, should_decode_streams_one_after_another_each_in_its_own_layout) {
    // given
    auto first = joined(vorbisPages({1, 44100}, vorbisTestSamples(1, 9000), 1));
    auto second = joined(vorbisPages({2, 22050}, vorbisTestSamples(2, 7000), 2));
    auto both = first + second;
    MemoryInputStream stream(both);
    auto decoder = openVorbis(stream, kNoLimit);

    for (int time = 0; time < 2; ++time) {
        SCOPED_TRACE(time);
        // when
        auto runs = runsOf(*decoder);

        // then
        EXPECT_EQ(decoded(first) + decoded(second), samplesOf(runs));
        EXPECT_EQ((SampleFormat {1, 44100, SampleType::Int16}), runs.front().format);
        EXPECT_EQ((SampleFormat {2, 22050, SampleType::Int16}), runs.back().format);
        decoder->rewind();
    }
}

TEST(VorbisDecoder, should_go_on_past_damage_and_play_a_sound_that_is_cut_short_up_to_there) {
    // given
    auto pages = vorbisPages({1, 44100}, vorbisTestSamples(1, 200000));
    ASSERT_GE(pages.size(), 40u);
    auto whole = decoded(joined(pages));

    // A page whose sum is wrong is no page.
    auto damaged = pages;
    auto &page = damaged[damaged.size() / 2];
    page[page.size() - 1] ^= 0x55;
    auto given = decoded(joined(damaged));
    EXPECT_LT(given.size(), whole.size());
    EXPECT_GT(given.size(), whole.size() / 2);
    EXPECT_EQ(whole.substr(0, 4000), given.substr(0, 4000));
    EXPECT_EQ(whole.substr(whole.size() - 4000), given.substr(given.size() - 4000));

    auto cut = joined(pages);
    cut.resize(cut.size() / 2);
    given = decoded(cut);
    EXPECT_GT(given.size(), whole.size() / 4);
    EXPECT_EQ(whole.substr(0, given.size()), given);
}

TEST(VorbisDecoder, should_refuse_a_sound_that_ends_before_its_first_sample_can) {
    // given: up to somewhere in each header
    auto pages = vorbisPages({1, 44100}, vorbisTestSamples(1, 5000));
    auto ogg = joined(pages);

    for (size_t size : {size_t(3), pages[0].size() - 1, pages[0].size(), pages[0].size() + 40, pages[0].size() + pages[1].size() / 2}) {
        SCOPED_TRACE(size);
        EXPECT_THROW(decoded(ogg.substr(0, size)), EndOfStreamException);
    }
}

TEST(VorbisDecoder, should_refuse_what_it_does_not_decode_before_the_first_sample) {
    auto setup = vorbisSetupOfCodebooks(1, 16, 1);
    auto withSetup = [](const std::string &header) {
        return joined(oggPages({vorbisFirstHeader({}), vorbisNoComments(), header}, 1));
    };
    const std::vector<std::pair<std::string, std::string>> cases {
        {"no Vorbis stream", joined(oggPages({"OpusHead", "what is in it"}, 1))},
        {"no page in all that is looked at", std::string(2 * kMostVorbisReadAtOnce, 'O')},
        {"six channels", joined(vorbisPages({6, 44100}, vorbisTestSamples(6, 1000)))},
        {"no sample rate", joined(oggPages({vorbisFirstHeader({1, 0}), vorbisNoComments(), setup}, 1))},
        {"a sample rate past what a rate may be", joined(oggPages({vorbisFirstHeader({1, -1}), vorbisNoComments(), setup}, 1))},
        {"a setup header with nothing after its codebooks", withSetup(setup)},
        {"a setup header cut among its codebooks", withSetup(setup.substr(0, 12))},
        {"a packet that never ends", withSetup("\x05vorbis" + std::string(kMostVorbisPacketSize + 100000, 'x'))}};
    for (auto &[what, ogg] : cases) {
        EXPECT_THROW(decoded(ogg), ValidationException) << what;
    }
}

// A few bytes say how large a codebook is. The library makes room for as much
// as it is told to, on the stack as well, so what it is not to be given is
// refused before it is asked.
TEST(VorbisDecoder, should_refuse_codebooks_too_large_before_any_room_is_made_for_them) {
    struct Case {
        int codebooks;
        int codewords;
        int dimensions;
    };
    for (auto &[codebooks, codewords, dimensions] : {Case {1, 1 << 22, 1}, Case {1, 1 << 17, 63}, Case {200, 1 << 14, 63}}) {
        SCOPED_TRACE(codewords);
        auto setup = vorbisSetupOfCodebooks(codebooks, codewords, dimensions);
        ASSERT_LT(setup.size(), 4096u);
        auto ogg = joined(oggPages({vorbisFirstHeader({}), vorbisNoComments(), setup}, 1));
        try {
            decoded(ogg);
            FAIL() << "not refused";
        } catch (const ValidationException &e) {
            EXPECT_NE(std::string::npos, std::string(e.what()).find("codebook too large")) << e.what();
        }
    }
}
