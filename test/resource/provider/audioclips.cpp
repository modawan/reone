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

/**
 * Where a streamed asset is resolved from.
 *
 * The streaming directories are not part of the Odyssey raw lookup order, so
 * this precedence belongs to the streaming subsystem rather than to a bucket.
 */

#include <chrono>
#include <numeric>
#include <thread>

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/replacementresources.h"
#include "reone/resource/resources.h"
#include "reone/resource/typeutil.h"
#include "reone/system/jobs.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/system/stringbuilder.h"

#include "../../fixtures/archive.h"
#include "../../fixtures/flac.h"
#include "../../fixtures/system.h"
#include "../../fixtures/vorbis.h"

using namespace reone;
using namespace reone::resource;
using namespace reone::test;

namespace {

/// A one-sample mono WAV whose sample rate identifies the source it came from.
ByteBuffer wavBytes(uint32_t sampleRate) {
    std::string rate;
    for (int i = 0; i < 4; ++i) {
        rate.push_back(static_cast<char>((sampleRate >> (8 * i)) & 0xff));
    }
    auto data = StringBuilder()
                    .append("RIFF")
                    .append("\x00\x00\x00\x00", 4)
                    .append("WAVE")
                    .append("fmt ")
                    .append("\x10\x00\x00\x00", 4)
                    .append("\x01\x00", 2)
                    .append("\x01\x00", 2)
                    .append(rate.data(), 4)
                    .append("\x00\x00\x00\x00", 4)
                    .append("\x00\x00", 2)
                    .append("\x08\x00", 2)
                    .append("data")
                    .append("\x02\x00\x00\x00", 4)
                    .append("\xff\x7f", 2)
                    .string();
    return ByteBuffer(data.begin(), data.end());
}

ByteBuffer erfWith(const std::string &resRef, ResType type, ByteBuffer data) {
    ErfWriter writer;
    writer.add(ErfWriter::Resource {resRef, type, std::move(data)});
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

constexpr uint32_t kStreamRate = 22050;
constexpr uint32_t kOrdinaryRate = 44100;

} // namespace

TEST(AudioClips, resolves_a_streamed_asset_from_the_streaming_location_first) {
    // A retail K2 installation ships hundreds of voice lines in both the
    // streaming directories and the key tables. The streamed copy is the one
    // that must play, so an ordinary source may not take its place.
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("vo");

    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(kStreamRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, falls_back_to_ordinary_resources_for_anything_not_streamed) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, reports_a_clip_that_neither_location_holds) {
    Resources ordinary;
    Resources streams;

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("missing")));
}

namespace {

/// Writes an archive of one resource into the directory and gives its path.
std::filesystem::path writeStreamArchive(const TmpDir &dir, const std::string &resRef, ResType type, const ByteBuffer &data) {
    auto path = dir.path / "stream.erf";
    writeErf(path, ErfWriter::FileType::ERF, {{resRef, type, std::string(data.begin(), data.end())}});
    return path;
}

/// Cuts the end off an archive: its last resource can no longer be read.
void cutShort(const std::filesystem::path &path) {
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 4);
}

} // namespace

TEST(AudioClips, does_not_play_the_ordinary_copy_of_a_streamed_clip_that_cannot_be_read) {
    // The streaming location is the authority for what it holds. A streamed
    // copy that is there and cannot be read is a clip that cannot be played,
    // not one to be looked for among the ordinary sources.
    TmpDir dir("reone_test_audio_clips_unreadable_wav");
    auto archive = writeStreamArchive(dir, "vo", ResType::Wav, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addERF(archive, ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

TEST(AudioClips, does_not_play_an_ordinary_copy_in_the_other_format_either) {
    TmpDir dir("reone_test_audio_clips_unreadable_mp3");
    auto archive = writeStreamArchive(dir, "vo", ResType::Mp3, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addERF(archive, ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

TEST(AudioClips, plays_the_streamed_copy_in_the_other_format_when_one_cannot_be_read) {
    // MP3 and WAV are two formats of one clip: the WAV is still tried when
    // the MP3 gives no clip, within the streaming location.
    TmpDir dir("reone_test_audio_clips_unreadable_mp3_streamed_wav");
    auto archive = writeStreamArchive(dir, "vo", ResType::Mp3, wavBytes(kOrdinaryRate));
    Resources ordinary;
    Resources streams;
    streams.addERF(archive, ResourceOwner::Global);
    streams.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("vo");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kStreamRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, still_falls_back_to_ordinary_resources_when_the_ordinary_copy_is_what_cannot_be_read) {
    // Nothing streamed: the ordinary MP3 cannot be read, and the ordinary
    // WAV is the clip's other format.
    TmpDir dir("reone_test_audio_clips_unreadable_ordinary_mp3");
    auto archive = writeStreamArchive(dir, "sfx", ResType::Mp3, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addERF(archive, ResourceOwner::Global);
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

namespace {

/// Bytes with no MP3 frame in them: an MP3 that decodes to nothing.
ByteBuffer undecodableMp3() {
    return ByteBuffer(64, '\x55');
}

/// WAVs the reader refuses: one that ends before its samples do, and one of an encoding it does not read.
std::vector<std::pair<std::string, ByteBuffer>> refusedWavs() {
    auto cut = wavBytes(kStreamRate);
    cut.pop_back();
    auto floats = wavBytes(kStreamRate);
    floats[20] = '\x03';
    return {{"cut", cut}, {"float", floats}};
}

} // namespace

TEST(AudioClips, plays_the_wav_when_the_mp3_does_not_decode) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Mp3, undecodableMp3()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, does_not_play_the_ordinary_copy_of_a_streamed_mp3_that_does_not_decode) {
    // A streamed MP3 that decodes to nothing has failed to give the clip,
    // as one that cannot be read has.
    Resources ordinary;
    Resources streams;
    streams.addMemERF(erfWith("vo", ResType::Mp3, undecodableMp3()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

namespace {

/// Polls a requested clip as the playing thread would until its decoding ends.
std::shared_ptr<audio::AudioClip> pollUntilEnded(audio::IPendingClip &pending) {
    for (int i = 0; i < 5000; ++i) {
        if (auto clip = pending.poll()) {
            return *clip;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ADD_FAILURE() << "decoding did not end";
    return nullptr;
}

JobServiceOptions oneWorker() {
    JobServiceOptions options;
    options.workers = 1;
    return options;
}

/// A clip by get, by a request decoded on a worker, and by a request where there are no workers.
std::vector<std::pair<std::string, std::shared_ptr<audio::AudioClip>>> askedEachWay(Resources &ordinary, Resources &streams, const std::string &key, size_t mostDecoded = audio::AudioClip::kMostDecodedWhole) {
    JobService jobs(oneWorker());
    MockClock clock;
    AudioClips withWorkers(ordinary, streams, &jobs, &clock, mostDecoded);
    AudioClips withoutWorkers(ordinary, streams, nullptr, nullptr, mostDecoded);
    return {{"get", AudioClips(ordinary, streams, nullptr, nullptr, mostDecoded).get(key)},
            {"request", pollUntilEnded(*withWorkers.request(key))},
            {"request without workers", pollUntilEnded(*withoutWorkers.request(key))}};
}

} // namespace

TEST(AudioClips, decodes_a_requested_clip_on_a_worker_going_on_to_the_wav_when_the_mp3_does_not_decode) {
    JobService jobs(oneWorker());
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Mp3, undecodableMp3()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = pollUntilEnded(*clips.request("mus"));

    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, knows_a_requested_clip_is_missing_at_once) {
    JobService jobs(oneWorker());
    Resources ordinary;
    Resources streams;
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.request("mus")->poll();

    ASSERT_TRUE(clip.has_value());
    EXPECT_FALSE(static_cast<bool>(*clip));
}

TEST(AudioClips, gives_no_clip_for_a_wav_the_reader_refuses_however_it_is_asked_for) {
    for (const auto &[what, wav] : refusedWavs()) {
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("sfx", ResType::Wav, wav), ResourceOwner::Global);

        for (const auto &[way, clip] : askedEachWay(ordinary, streams, "sfx")) {
            EXPECT_FALSE(static_cast<bool>(clip)) << what << ", " << way;
        }
    }
}

TEST(AudioClips, does_not_play_the_ordinary_copy_of_a_streamed_wav_the_reader_refuses) {
    // The streaming location is the authority for what it holds, as it is
    // for a streamed copy that cannot be read.
    for (const auto &[what, wav] : refusedWavs()) {
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
        streams.addMemERF(erfWith("vo", ResType::Wav, wav), ResourceOwner::Global);

        for (const auto &[way, clip] : askedEachWay(ordinary, streams, "vo")) {
            EXPECT_FALSE(static_cast<bool>(clip)) << what << ", " << way;
        }
    }
}

TEST(AudioClips, plays_a_wav_that_takes_the_place_of_one_the_reader_refused) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, refusedWavs().front().second), ResourceOwner::Global);
    AudioClips clips(ordinary, streams);
    ASSERT_FALSE(static_cast<bool>(clips.get("sfx")));

    streams.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kStreamRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, takes_an_mp3_refused_for_what_its_bytes_are_as_one_that_does_not_decode) {
    // The WAV is tried next, but not an ordinary one after a streamed MP3.
    auto mp3s = refusedWavs();
    mp3s.push_back({"Ogg", {'O', 'g', 'g', 'S', 0, 2}});
    for (const auto &[what, mp3] : mp3s) {
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("sfx", ResType::Mp3, mp3), ResourceOwner::Global);
        ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
        streams.addMemERF(erfWith("vo", ResType::Mp3, mp3), ResourceOwner::Global);
        ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

        for (const auto &[way, clip] : askedEachWay(ordinary, streams, "sfx")) {
            ASSERT_TRUE(static_cast<bool>(clip)) << what << ", " << way;
            EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate) << what << ", " << way;
        }
        for (const auto &[way, clip] : askedEachWay(ordinary, streams, "vo")) {
            EXPECT_FALSE(static_cast<bool>(clip)) << what << ", " << way;
        }
    }
}

// A clip is held decoded, so there is a limit to how long one may be.

namespace {

/// A WAV at a thousand frames a second: \p frames frames of 16-bit stereo, four bytes each.
ByteBuffer stereoWav(uint32_t frames) {
    std::string samples;
    for (uint32_t i = 0; i < 4 * frames; ++i) {
        samples.push_back(static_cast<char>(i * 7 + i / 256));
    }
    auto wav = StringBuilder()
                   .append("RIFF")
                   .append("\x00\x00\x00\x00", 4)
                   .append("WAVE")
                   .append("fmt ")
                   .append("\x10\x00\x00\x00", 4)
                   .append("\x01\x00", 2)
                   .append("\x02\x00", 2)
                   .append("\xe8\x03\x00\x00", 4)
                   .append("\x00\x00\x00\x00", 4)
                   .append("\x04\x00", 2)
                   .append("\x10\x00", 2)
                   .append("data")
                   .append(std::string {static_cast<char>(4 * frames), static_cast<char>(4 * frames >> 8), '\0', '\0'})
                   .append(samples)
                   .string();
    return ByteBuffer(wav.begin(), wav.end());
}

/// A mono IMA ADPCM WAV of \p blocks blocks of eight bytes, each of which decodes to 18.
ByteBuffer imaWav(uint32_t blocks) {
    auto wav = StringBuilder()
                   .append("RIFF")
                   .append("\x00\x00\x00\x00", 4)
                   .append("WAVE")
                   .append("fmt ")
                   .append("\x10\x00\x00\x00", 4)
                   .append("\x11\x00", 2)
                   .append("\x01\x00", 2)
                   .append("\xe8\x03\x00\x00", 4)
                   .append("\x00\x00\x00\x00", 4)
                   .append("\x08\x00", 2)
                   .append("\x04\x00", 2)
                   .append("data")
                   .append(std::string {static_cast<char>(8 * blocks), static_cast<char>(8 * blocks >> 8), '\0', '\0'})
                   .append(std::string(8 * blocks, '\0'))
                   .string();
    return ByteBuffer(wav.begin(), wav.end());
}

/// How many bytes each run of a clip holds.
std::vector<size_t> runSizes(const audio::AudioClip &clip) {
    std::vector<size_t> sizes;
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        sizes.push_back(clip.getFrame(i).samples.size());
    }
    return sizes;
}

} // namespace

TEST(AudioClips, gives_no_clip_for_a_sound_that_comes_to_more_than_a_clip_may_decoded_however_it_is_asked_for) {
    // A clip may come to 400 bytes: a hundred frames of the one WAV, or 22
    // blocks of the other, which is stored in far less.
    Resources ordinary;
    Resources streams;
    for (const auto &[name, wav] : std::vector<std::pair<std::string, ByteBuffer>> {
             {"under", stereoWav(99)},
             {"at", stereoWav(100)},
             {"over", stereoWav(101)},
             {"ima", imaWav(22)},
             {"imaover", imaWav(23)}}) {
        ordinary.addMemERF(erfWith(name, ResType::Wav, wav), ResourceOwner::Global);
    }

    for (const auto &[name, size] : std::vector<std::pair<std::string, size_t>> {{"under", 396}, {"at", 400}, {"ima", 396}}) {
        for (const auto &[way, clip] : askedEachWay(ordinary, streams, name, 400)) {
            ASSERT_TRUE(static_cast<bool>(clip)) << name << ", " << way;
            auto sizes = runSizes(*clip);
            EXPECT_EQ(size, std::accumulate(sizes.begin(), sizes.end(), size_t {0})) << name << ", " << way;
        }
    }
    for (const auto &name : {"over", "imaover"}) {
        for (const auto &[way, clip] : askedEachWay(ordinary, streams, name, 400)) {
            EXPECT_FALSE(static_cast<bool>(clip)) << name << ", " << way;
        }
    }
}

TEST(AudioClips, decodes_a_wav_in_runs_none_of_which_can_come_to_more_than_a_clip_may) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("short", ResType::Wav, stereoWav(25)), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("long", ResType::Wav, stereoWav(26)), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("ima", ResType::Wav, imaWav(22)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, nullptr, nullptr, 400);

    // A run is of a quarter of that as it is stored: a WAV of no more is one.
    EXPECT_EQ((std::vector<size_t> {100}), runSizes(*clips.get("short")));
    EXPECT_EQ((std::vector<size_t> {100, 4}), runSizes(*clips.get("long")));
    // Twelve whole blocks of the 22, and then the rest.
    EXPECT_EQ((std::vector<size_t> {216, 180}), runSizes(*clips.get("ima")));
}

TEST(AudioClips, takes_an_mp3_too_long_for_a_clip_as_one_that_does_not_decode) {
    // The WAV is tried next, but not an ordinary one after a streamed MP3.
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Mp3, stereoWav(101)), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, stereoWav(10)), ResourceOwner::Global);
    streams.addMemERF(erfWith("vo", ResType::Mp3, stereoWav(101)), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("vo", ResType::Wav, stereoWav(10)), ResourceOwner::Global);

    for (const auto &[way, clip] : askedEachWay(ordinary, streams, "sfx", 400)) {
        ASSERT_TRUE(static_cast<bool>(clip)) << way;
        EXPECT_EQ((std::vector<size_t> {40}), runSizes(*clip)) << way;
    }
    for (const auto &[way, clip] : askedEachWay(ordinary, streams, "vo", 400)) {
        EXPECT_FALSE(static_cast<bool>(clip)) << way;
    }
}

TEST(AudioClips, keeps_that_a_sound_was_too_long_for_a_clip_and_does_not_decode_it_again) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, stereoWav(101)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock, 400);
    ASSERT_FALSE(static_cast<bool>(pollUntilEnded(*clips.request("mus"))));
    ASSERT_EQ(1u, jobs.stats().failed);

    auto again = clips.request("mus")->poll();

    ASSERT_TRUE(again.has_value());
    EXPECT_FALSE(static_cast<bool>(*again));
    EXPECT_FALSE(static_cast<bool>(clips.get("mus")));
    EXPECT_EQ(1u, jobs.stats().failed);
}

TEST(AudioClips, does_not_keep_a_requested_clip_whose_sources_changed_while_it_was_decoded) {
    JobService jobs(oneWorker());
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto pending = clips.request("mus");
    streams.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    auto clip = pollUntilEnded(*pending);

    // What was asked for still plays; the cache holds only what is current.
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
    EXPECT_EQ(kStreamRate, clips.get("mus")->getFrame(0).format.sampleRate);
}

TEST(AudioClips, falls_back_for_a_requested_clip_in_the_sources_it_was_asked_of) {
    JobService jobs(oneWorker());
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addMemERF(erfWith("mus", ResType::Mp3, undecodableMp3()), ResourceOwner::Global);
    streams.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto pending = clips.request("mus");
    streams.clear();
    auto clip = pollUntilEnded(*pending);

    // The streamed WAV it would have fallen back to when asked for, not
    // silence, and the ordinary one for whoever asks now.
    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kStreamRate, clip->getFrame(0).format.sampleRate);
    EXPECT_EQ(kOrdinaryRate, clips.get("mus")->getFrame(0).format.sampleRate);
}

TEST(AudioClips, hands_a_requested_clip_over_again_once_the_workers_have_room_for_it) {
    NoRoom workers;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    MockClock clock;
    AudioClips clips(ordinary, streams, &workers.jobs, &clock);

    // While there is no room the clip waits, and is not handed over again.
    auto pending = clips.request("mus");
    for (int i = 0; i < 1000; ++i) {
        ASSERT_FALSE(pending->poll().has_value());
    }
    EXPECT_EQ(1u, workers.jobs.stats().refused);

    // Room at its priority, with the worker still held: it is taken, and
    // from then on no time spent waiting for the worker gives it up.
    clock.now = 4000000;
    workers.jobs.cancel(workers.queued);
    EXPECT_FALSE(pending->poll().has_value());
    EXPECT_EQ(1u, workers.jobs.stats().refused);
    EXPECT_EQ(1, workers.jobs.stats().pending[static_cast<int>(JobPriority::Demand)]);
    clock.now = 60000000;
    EXPECT_FALSE(pending->poll().has_value());
    workers.release.open();
    auto clip = pollUntilEnded(*pending);

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, gives_up_a_requested_clip_the_workers_have_had_no_room_for_by_the_clock_however_often_it_is_polled) {
    NoRoom workers;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    MockClock clock;
    clock.now = 1000000;
    AudioClips clips(ordinary, streams, &workers.jobs, &clock);

    // Turned away at one second. Any number of polls short of five seconds
    // later leaves it waiting; one poll at five seconds gives it up.
    auto pending = clips.request("mus");
    for (int i = 0; i < 1000; ++i) {
        ASSERT_FALSE(pending->poll().has_value());
    }
    clock.now = 5999999;
    ASSERT_FALSE(pending->poll().has_value());
    clock.now = 6000000;
    auto clip = pending->poll();

    ASSERT_TRUE(clip.has_value());
    EXPECT_FALSE(static_cast<bool>(*clip));
    EXPECT_EQ(1u, workers.jobs.stats().refused);
    // Nothing is kept of it: whoever asks without workers still gets it.
    EXPECT_TRUE(static_cast<bool>(clips.get("mus")));
}

TEST(AudioClips, gives_up_a_requested_clip_that_waits_for_room_at_once_when_the_workers_shut_down) {
    NoRoom workers;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    MockClock clock;
    AudioClips clips(ordinary, streams, &workers.jobs, &clock);

    auto pending = clips.request("mus");
    ASSERT_FALSE(pending->poll().has_value());
    workers.release.open();
    workers.jobs.shutdown();
    auto clip = pending->poll();

    ASSERT_TRUE(clip.has_value());
    EXPECT_FALSE(static_cast<bool>(*clip));
    EXPECT_EQ(1u, workers.jobs.stats().refused);
}

TEST(AudioClips, decodes_a_requested_clip_where_it_is_asked_for_without_workers) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams);

    auto clip = clips.request("mus")->poll();

    ASSERT_TRUE(clip.has_value());
    ASSERT_TRUE(static_cast<bool>(*clip));
    EXPECT_EQ(kOrdinaryRate, (*clip)->getFrame(0).format.sampleRate);
}

TEST(AudioClips, gives_up_a_requested_clip_at_once_when_the_workers_have_shut_down_and_does_not_keep_that) {
    JobService jobs(oneWorker());
    jobs.shutdown();
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto pending = clips.request("mus");
    auto clip = pending->poll();

    ASSERT_TRUE(clip.has_value());
    EXPECT_FALSE(static_cast<bool>(*clip));
    EXPECT_EQ(1u, jobs.stats().refused);
    // Whoever asks without workers still gets it.
    EXPECT_TRUE(static_cast<bool>(clips.get("mus")));
}

// A clip opened to be decoded as it plays.

namespace {

/// Plays an opened clip out with a device that holds nothing: the rate of its sound, none if it gave none.
std::optional<int> rateOfSoundPlayedOut(audio::IncrementalClip &clip) {
    std::optional<int> rate;
    for (int i = 0; i < 5000; ++i) {
        clip.poll();
        while (auto chunk = clip.take()) {
            rate = chunk->format.sampleRate;
        }
        clip.refill(0.0f, 1.0f, false);
        if (clip.ended()) {
            return rate;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ADD_FAILURE() << "the clip did not end";
    return rate;
}

} // namespace

TEST(AudioClips, opens_a_clip_from_the_streaming_location_first_and_ordinary_resources_second) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("amb", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto streamed = clips.open("mus");
    auto fallback = clips.open("amb");

    ASSERT_TRUE(static_cast<bool>(streamed));
    ASSERT_TRUE(static_cast<bool>(fallback));
    EXPECT_EQ(static_cast<int>(kStreamRate), rateOfSoundPlayedOut(*streamed));
    EXPECT_EQ(static_cast<int>(kOrdinaryRate), rateOfSoundPlayedOut(*fallback));
}

TEST(AudioClips, knows_an_opened_clip_is_missing_at_once_and_opens_none_without_workers) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);
    AudioClips clipsWithoutWorkers(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.open("nothing")));
    EXPECT_FALSE(static_cast<bool>(clipsWithoutWorkers.open("mus")));
    EXPECT_EQ(0u, jobs.stats().done);
}

TEST(AudioClips, plays_the_wav_of_an_opened_clip_when_the_mp3_gives_no_sound) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Mp3, ByteBuffer {'n', 'o', 't', ' ', 'a', 'n', ' ', 'm', 'p', '3'}), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.open("mus");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(static_cast<int>(kOrdinaryRate), rateOfSoundPlayedOut(*clip));
}

TEST(AudioClips, does_not_play_the_ordinary_wav_of_an_opened_clip_whose_streamed_mp3_gives_no_sound) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    streams.addMemERF(erfWith("mus", ResType::Mp3, ByteBuffer {'n', 'o', 't', ' ', 'a', 'n', ' ', 'm', 'p', '3'}), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.open("mus");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::nullopt, rateOfSoundPlayedOut(*clip));
}

TEST(AudioClips, counts_what_the_decoder_of_an_opened_clip_holds_of_it_as_stored) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    // Silent MPEG-1 Layer III frames at 128 kbps and 44.1 kHz.
    ByteBuffer mp3;
    for (int i = 0; i < 20; ++i) {
        ByteBuffer frame(417, '\0');
        frame[0] = '\xff';
        frame[1] = '\xfb';
        frame[2] = '\x90';
        frame[3] = '\xc4';
        mp3.insert(mp3.end(), frame.begin(), frame.end());
    }
    ordinary.addMemERF(erfWith("mus", ResType::Mp3, mp3), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.open("mus");
    ASSERT_TRUE(static_cast<bool>(clip));
    for (int i = 0; i < 5000 && clip->stats().pendingBytes == 0; ++i) {
        clip->poll();
        clip->refill(0.0f, 1.0f, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    EXPECT_GT(clip->stats().pendingBytes, 0u);
    EXPECT_GT(clip->stats().inputBytes, 0u);
}

TEST(AudioClips, plays_an_opened_clip_out_however_much_longer_than_a_clip_held_decoded_may_be) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, stereoWav(10000)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock, 400);
    ASSERT_FALSE(static_cast<bool>(clips.get("mus")));

    auto clip = clips.open("mus");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(1000, rateOfSoundPlayedOut(*clip));
    EXPECT_EQ(40000u, clip->stats().takenBytes);
}

TEST(AudioClips, gives_no_sound_from_an_opened_wav_that_holds_no_data) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    auto wav = wavBytes(kOrdinaryRate);
    wav.resize(wav.size() - 10); // all but its data chunk
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wav), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.open("mus");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::nullopt, rateOfSoundPlayedOut(*clip));
}

TEST(AudioClips, gives_no_sound_from_an_opened_wav_whose_chunk_is_said_to_run_past_its_end) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    // A chunk of four thousand bytes, in a file that ends after its header;
    // a sound follows it in the container.
    ByteBuffer wav {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'L', 'I', 'S', 'T', '\xa0', '\x0f', 0, 0};
    ErfWriter writer;
    writer.add(ErfWriter::Resource {"mus", ResType::Wav, wav});
    writer.add(ErfWriter::Resource {"other", ResType::Wav, wavBytes(kOrdinaryRate)});
    ByteBuffer erf;
    {
        MemoryOutputStream stream(erf);
        writer.save(ErfWriter::FileType::ERF, stream);
    }
    ordinary.addMemERF(std::move(erf), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.open("mus");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(std::nullopt, rateOfSoundPlayedOut(*clip));
}

TEST(AudioClips, plays_an_opened_clip_from_what_it_opened_whatever_the_sources_become) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.open("mus");
    ordinary.clear();
    streams.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(static_cast<int>(kOrdinaryRate), rateOfSoundPlayedOut(*clip));
}

TEST(AudioClips, gives_the_same_samples_of_a_wav_stored_in_more_than_16_bits_whole_and_as_it_plays) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    // Ten thousand frames of 24-bit stereo, no two alike: more than is read
    // of a WAV at once as it plays.
    std::string samples;
    uint32_t number = 1;
    for (int i = 0; i < 20000; ++i) {
        number = number * 1664525 + 1013904223;
        samples.push_back(static_cast<char>(number >> 8));
        samples.push_back(static_cast<char>(number >> 16));
        samples.push_back(static_cast<char>(number >> 24));
    }
    auto wav = StringBuilder()
                   .append("RIFF")
                   .append("\x00\x00\x00\x00", 4)
                   .append("WAVE")
                   .append("fmt ")
                   .append("\x10\x00\x00\x00", 4)
                   .append("\x01\x00", 2)
                   .append("\x02\x00", 2)
                   .append("\x22\x56\x00\x00", 4)
                   .append("\x00\x00\x00\x00", 4)
                   .append("\x06\x00", 2)
                   .append("\x18\x00", 2)
                   .append("data")
                   .append("\x60\xea\x00\x00", 4)
                   .append(samples)
                   .string();
    ordinary.addMemERF(erfWith("mus", ResType::Wav, ByteBuffer(wav.begin(), wav.end())), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto whole = clips.get("mus");
    auto clip = clips.open("mus");
    ASSERT_TRUE(static_cast<bool>(whole));
    ASSERT_TRUE(static_cast<bool>(clip));
    ByteBuffer played;
    size_t mostHeldAsStored = 0;
    for (int i = 0; i < 5000 && !clip->ended(); ++i) {
        clip->poll();
        mostHeldAsStored = std::max(mostHeldAsStored, clip->stats().inputBytes);
        while (auto chunk = clip->take()) {
            EXPECT_EQ((audio::SampleFormat {2, 22050, audio::SampleType::Int16}), chunk->format);
            played.insert(played.end(), chunk->samples.begin(), chunk->samples.end());
        }
        clip->refill(0.0f, 1.0f, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    ASSERT_EQ(1, whole->getFrameCount());
    EXPECT_EQ(40000u, played.size());
    EXPECT_EQ(whole->getFrame(0).samples, played);
    // As it plays it is read 16 KiB at a time, in whole frames of six bytes.
    EXPECT_EQ(16380u, mostHeldAsStored);
}

TEST(AudioClips, gives_only_the_whole_frames_of_an_extensible_16_bit_wav_whole_and_as_it_plays) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    // Ten thousand frames of 16-bit stereo, no two alike, and three bytes
    // more: more than is read of a WAV at once as it plays.
    std::string samples;
    uint32_t number = 1;
    for (int i = 0; i < 10001; ++i) {
        number = number * 1664525 + 1013904223;
        samples.push_back(static_cast<char>(number >> 24));
        samples.push_back(static_cast<char>(number >> 16));
        samples.push_back(static_cast<char>(number >> 8));
        samples.push_back(static_cast<char>(number));
    }
    samples.resize(40003);
    auto wav = StringBuilder()
                   .append("RIFF")
                   .append("\x00\x00\x00\x00", 4)
                   .append("WAVE")
                   .append("fmt ")
                   .append("\x28\x00\x00\x00", 4)
                   .append("\xfe\xff", 2)                                                          // extensible
                   .append("\x02\x00", 2)                                                          // number of channels
                   .append("\x22\x56\x00\x00", 4)                                                  // sample rate
                   .append("\x00\x00\x00\x00", 4)                                                  // byte rate
                   .append("\x04\x00", 2)                                                          // block align
                   .append("\x10\x00", 2)                                                          // bits per sample
                   .append("\x16\x00", 2)                                                          // extension size
                   .append("\x10\x00", 2)                                                          // bits in use
                   .append("\x03\x00\x00\x00", 4)                                                  // front left and right
                   .append("\x01\x00\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 16) // PCM
                   .append("data")
                   .append("\x43\x9c\x00\x00", 4)
                   .append(samples)
                   .append("\x00", 1)
                   .string();
    ordinary.addMemERF(erfWith("mus", ResType::Wav, ByteBuffer(wav.begin(), wav.end())), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto whole = clips.get("mus");
    auto clip = clips.open("mus");
    ASSERT_TRUE(static_cast<bool>(whole));
    ASSERT_TRUE(static_cast<bool>(clip));
    ByteBuffer played;
    for (int i = 0; i < 5000 && !clip->ended(); ++i) {
        clip->poll();
        while (auto chunk = clip->take()) {
            EXPECT_EQ((audio::SampleFormat {2, 22050, audio::SampleType::Int16}), chunk->format);
            EXPECT_EQ(0u, chunk->samples.size() % 4);
            played.insert(played.end(), chunk->samples.begin(), chunk->samples.end());
        }
        clip->refill(0.0f, 1.0f, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    ASSERT_EQ(1, whole->getFrameCount());
    EXPECT_EQ(ByteBuffer(samples.begin(), samples.begin() + 40000), whole->getFrame(0).samples);
    EXPECT_EQ(whole->getFrame(0).samples, played);
}

namespace {

const audio::FlacLayout kFlacLayout {2, 24, 32000};

/// A FLAC of \p samples in blocks longer than is given of one at once as it plays.
ByteBuffer flacBytes(const audio::FlacSamples &samples) {
    auto flac = audio::flacOf(kFlacLayout, samples, 6000);
    return ByteBuffer(flac.begin(), flac.end());
}

/// A FLAC of six channels, which is not decoded.
ByteBuffer refusedFlac() {
    auto flac = std::string(audio::kFlacMarker) + audio::flacDescription(audio::FlacLayout {6, 16, 48000}) + std::string(600, '\0');
    return ByteBuffer(flac.begin(), flac.end());
}

ByteBuffer samplesOf(const audio::AudioClip &clip) {
    ByteBuffer samples;
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        auto &frame = clip.getFrame(i);
        samples.insert(samples.end(), frame.samples.begin(), frame.samples.end());
    }
    return samples;
}

/// Plays an opened clip out with a device that holds nothing, and gives what it played.
ByteBuffer playedOut(audio::IncrementalClip &clip) {
    ByteBuffer played;
    for (int i = 0; i < 5000 && !clip.ended(); ++i) {
        clip.poll();
        while (auto chunk = clip.take()) {
            played.insert(played.end(), chunk->samples.begin(), chunk->samples.end());
        }
        clip.refill(0.0f, 1.0f, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return played;
}

} // namespace

TEST(AudioClips, decodes_a_flac_under_a_wav_or_an_mp3_name_from_an_archive_or_a_folder_however_it_is_asked_for) {
    auto samples = audio::flacTestSamples(kFlacLayout, 15000);
    auto flac = flacBytes(samples);
    auto expected = audio::flacDecoded(kFlacLayout, samples);
    TmpDir dir("reone_test_audioclips_flac");
    {
        std::ofstream file(dir.path / "loosewav.wav", std::ios::binary);
        file.write(flac.data(), static_cast<std::streamsize>(flac.size()));
    }
    {
        std::ofstream file(dir.path / "loosemp3.mp3", std::ios::binary);
        file.write(flac.data(), static_cast<std::streamsize>(flac.size()));
    }
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("packedwav", ResType::Wav, flac), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("packedmp3", ResType::Mp3, flac), ResourceOwner::Global);
    ordinary.addFolder(dir.path);

    for (auto key : {"packedwav", "packedmp3", "loosewav", "loosemp3"}) {
        SCOPED_TRACE(key);
        for (auto &[how, clip] : askedEachWay(ordinary, streams, key)) {
            SCOPED_TRACE(how);
            ASSERT_TRUE(static_cast<bool>(clip));
            EXPECT_EQ((audio::SampleFormat {2, 32000, audio::SampleType::Int16}), clip->getFrame(0).format);
            EXPECT_EQ(expected, samplesOf(*clip));
        }
        JobService jobs(oneWorker());
        MockClock clock;
        AudioClips clips(ordinary, streams, &jobs, &clock);
        auto opened = clips.open(key);
        ASSERT_TRUE(static_cast<bool>(opened));
        EXPECT_EQ(expected, playedOut(*opened));
    }
}

TEST(AudioClips, decodes_vorbis_under_a_wav_or_an_mp3_name_however_it_is_asked_for_and_goes_on_from_what_is_not_vorbis) {
    auto bytesOf = [](const std::string &data) { return ByteBuffer(data.begin(), data.end()); };
    auto vorbis = bytesOf(audio::joined(audio::vorbisPages({2, 32000}, audio::vorbisTestSamples(2, 100000))));
    auto other = bytesOf(audio::joined(audio::oggPages({"OpusHead", "what is in it"}, 1)));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("wav", ResType::Wav, vorbis), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mp3", ResType::Mp3, vorbis), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("other", ResType::Mp3, other), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("other", ResType::Wav, vorbis), ResourceOwner::Global);

    std::optional<ByteBuffer> expected;
    for (auto key : {"wav", "mp3", "other"}) {
        SCOPED_TRACE(key);
        for (auto &[how, clip] : askedEachWay(ordinary, streams, key)) {
            SCOPED_TRACE(how);
            ASSERT_TRUE(static_cast<bool>(clip));
            EXPECT_EQ((audio::SampleFormat {2, 32000, audio::SampleType::Int16}), clip->getFrame(0).format);
            if (!expected) {
                expected = samplesOf(*clip);
                EXPECT_EQ(400000u, expected->size());
            }
            EXPECT_TRUE(*expected == samplesOf(*clip));
        }
        JobService jobs(oneWorker());
        MockClock clock;
        AudioClips clips(ordinary, streams, &jobs, &clock);
        auto opened = clips.open(key);
        ASSERT_TRUE(static_cast<bool>(opened));
        EXPECT_TRUE(*expected == playedOut(*opened));
    }
}

TEST(AudioClips, gives_no_clip_for_a_flac_that_comes_to_more_than_a_clip_may_whatever_length_it_says_it_is_and_plays_an_opened_one_out) {
    // Blocks of 4,096 frames that are all alike: 16 KiB decoded, and some
    // twenty bytes stored. Four come to as much as a clip may, and one frame
    // more is too much.
    const audio::FlacLayout layout {2, 16, 32000};
    auto frame = [&layout](uint64_t first, size_t blockSize) {
        return audio::flacFrame(layout, first, audio::FlacSamples(2, std::vector<int32_t>(blockSize, 1000)), true);
    };
    std::string frames;
    for (int i = 0; i < 4; ++i) {
        frames += frame(4096 * i, 4096);
    }
    for (uint64_t saysItHas : {uint64_t {0}, uint64_t {1}, uint64_t {16384}, uint64_t {1} << 35}) {
        SCOPED_TRACE(saysItHas);
        auto most = std::string(audio::kFlacMarker) + audio::flacDescription(layout, true, saysItHas) + frames;
        auto over = most + frame(16384, 1);
        ASSERT_LT(over.size(), 200u);
        JobService jobs(oneWorker());
        MockClock clock;
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("most", ResType::Wav, ByteBuffer(most.begin(), most.end())), ResourceOwner::Global);
        ordinary.addMemERF(erfWith("over", ResType::Wav, ByteBuffer(over.begin(), over.end())), ResourceOwner::Global);

        for (const auto &[way, clip] : askedEachWay(ordinary, streams, "most", 65536)) {
            ASSERT_TRUE(static_cast<bool>(clip)) << way;
            EXPECT_EQ((std::vector<size_t>(4, 16384)), runSizes(*clip)) << way;
        }
        for (const auto &[way, clip] : askedEachWay(ordinary, streams, "over", 65536)) {
            EXPECT_FALSE(static_cast<bool>(clip)) << way;
        }
        auto opened = AudioClips(ordinary, streams, &jobs, &clock, 65536).open("over");
        ASSERT_TRUE(static_cast<bool>(opened));
        EXPECT_EQ(65540u, playedOut(*opened).size());
    }
}

TEST(AudioClips, counts_what_the_decoder_of_an_opened_flac_holds_of_it_as_stored) {
    JobService jobs(oneWorker());
    MockClock clock;
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Wav, flacBytes(audio::flacTestSamples(kFlacLayout, 15000))), ResourceOwner::Global);
    AudioClips clips(ordinary, streams, &jobs, &clock);

    auto clip = clips.open("mus");
    ASSERT_TRUE(static_cast<bool>(clip));
    for (int i = 0; i < 5000 && clip->stats().pendingBytes == 0; ++i) {
        clip->poll();
        clip->refill(0.0f, 1.0f, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    EXPECT_GT(clip->stats().pendingBytes, 0u);
    EXPECT_GT(clip->stats().inputBytes, 0u);
}

TEST(AudioClips, plays_the_wav_when_what_is_named_as_an_mp3_is_a_flac_that_is_not_decoded_however_it_is_asked_for) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Mp3, refusedFlac()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    for (auto &[how, clip] : askedEachWay(ordinary, streams, "sfx")) {
        SCOPED_TRACE(how);
        ASSERT_TRUE(static_cast<bool>(clip));
        EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
    }
    JobService jobs(oneWorker());
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);
    auto opened = clips.open("sfx");
    ASSERT_TRUE(static_cast<bool>(opened));
    EXPECT_EQ(static_cast<int>(kOrdinaryRate), rateOfSoundPlayedOut(*opened));
}

TEST(AudioClips, does_not_play_the_ordinary_copy_of_a_streamed_flac_that_is_not_decoded) {
    Resources ordinary;
    Resources streams;
    streams.addMemERF(erfWith("vo", ResType::Wav, refusedFlac()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    for (auto &[how, clip] : askedEachWay(ordinary, streams, "vo")) {
        SCOPED_TRACE(how);
        EXPECT_FALSE(static_cast<bool>(clip));
    }
    JobService jobs(oneWorker());
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);
    auto opened = clips.open("vo");
    ASSERT_TRUE(static_cast<bool>(opened));
    EXPECT_FALSE(rateOfSoundPlayedOut(*opened).has_value());
}

TEST(AudioClips, gives_no_clip_for_a_flac_whose_layout_changes_part_of_the_way_through_and_plays_an_opened_one_up_to_there) {
    // Two blocks as the FLAC says its sound is, then one of another layout.
    auto samples = audio::flacTestSamples(kFlacLayout, 200);
    const audio::FlacLayout other {1, 16, 8000};
    auto flac = audio::flacOf(kFlacLayout, samples, 100) + audio::flacFrame(other, 200, audio::flacTestSamples(other, 100));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("mus", ResType::Mp3, ByteBuffer(flac.begin(), flac.end())), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mus", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    // Decoded whole it gives nothing, and the WAV is the clip.
    for (auto &[how, clip] : askedEachWay(ordinary, streams, "mus")) {
        SCOPED_TRACE(how);
        ASSERT_TRUE(static_cast<bool>(clip));
        EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
    }
    // As it plays its sound has started, and no other sound follows it.
    JobService jobs(oneWorker());
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);
    auto opened = clips.open("mus");
    ASSERT_TRUE(static_cast<bool>(opened));
    EXPECT_EQ(audio::flacDecoded(kFlacLayout, samples), playedOut(*opened));
}

// A clip looked for by a FLAC's name and an Ogg's as well.

namespace {

constexpr int kFlacRate = 32000;
constexpr int kOggRate = 22050;
constexpr int kMp3Rate = 11025;
constexpr int kWavRate = 44100;

/// A short FLAC, known by its rate from the sounds it may be played in place of.
ByteBuffer namedFlac(int rate = kFlacRate) {
    const audio::FlacLayout layout {1, 16, rate};
    auto flac = audio::flacOf(layout, audio::flacTestSamples(layout, 100), 100);
    return ByteBuffer(flac.begin(), flac.end());
}

/// An Ogg of Vorbis, known by its rate as well.
ByteBuffer namedOgg(size_t count = 1000) {
    auto vorbis = audio::joined(audio::vorbisPages({1, kOggRate}, audio::vorbisTestSamples(1, count)));
    return ByteBuffer(vorbis.begin(), vorbis.end());
}

/// The rate of the clip played, none if there is none, however it is asked for.
std::vector<std::pair<std::string, std::optional<int>>> ratesEachWay(IResources &ordinary, IResources &streams, const std::string &key) {
    JobService jobs(oneWorker());
    MockClock clock;
    AudioClips clips(ordinary, streams, &jobs, &clock);
    AudioClips clipsWithoutWorkers(ordinary, streams);
    auto rateOf = [](const std::shared_ptr<audio::AudioClip> &clip) {
        return clip && clip->getFrameCount() > 0 ? std::make_optional(clip->getFrame(0).format.sampleRate) : std::nullopt;
    };
    auto opened = clips.open(key);
    return {{"get", rateOf(clipsWithoutWorkers.get(key))},
            {"request", rateOf(pollUntilEnded(*clips.request(key)))},
            {"open", opened ? rateOfSoundPlayedOut(*opened) : std::nullopt}};
}

/// Where a test puts a sound, the first above the others: in the streaming
/// location, or in one of three ordinary sources.
enum class Place {
    Streams,
    High,
    Middle,
    Low
};

struct Sound {
    ResType type;
    Place place;
    ByteBuffer data;
};

/// Sources with a sound named "snd" in each of the places given.
struct Sources {
    Resources ordinary;
    Resources streams;

    explicit Sources(const std::vector<Sound> &sounds) {
        for (auto place : {Place::Low, Place::Middle, Place::High, Place::Streams}) {
            ErfWriter writer;
            for (auto &sound : sounds) {
                if (sound.place == place) {
                    writer.add(ErfWriter::Resource {"snd", sound.type, sound.data});
                }
            }
            ByteBuffer erf;
            MemoryOutputStream stream(erf);
            writer.save(ErfWriter::FileType::ERF, stream);
            (place == Place::Streams ? streams : ordinary).addMemERF(std::move(erf), ResourceOwner::Global);
        }
    }
};

} // namespace

TEST(AudioClips, plays_a_flac_or_an_ogg_by_its_own_name_from_an_archive_or_a_folder_however_it_is_asked_for) {
    for (auto type : {ResType::Flac, ResType::Ogg}) {
        auto sound = type == ResType::Flac ? flacBytes(audio::flacTestSamples(kFlacLayout, 15000)) : namedOgg(15000);
        TmpDir dir("reone_test_audioclips_named");
        {
            std::ofstream file(dir.path / (type == ResType::Flac ? "Loose.FLAC" : "Loose.OGG"), std::ios::binary);
            file.write(sound.data(), static_cast<std::streamsize>(sound.size()));
        }
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("packed", type, sound), ResourceOwner::Global);
        streams.addMemERF(erfWith("streamed", type, sound), ResourceOwner::Global);
        ordinary.addFolder(dir.path);
        // The same bytes under a name the games know.
        ordinary.addMemERF(erfWith("known", ResType::Wav, sound), ResourceOwner::Global);
        auto known = AudioClips(ordinary, streams).get("known");
        ASSERT_TRUE(static_cast<bool>(known));
        auto expected = samplesOf(*known);

        for (auto key : {"packed", "streamed", "loose"}) {
            SCOPED_TRACE(getExtByResType(type) + ", " + key);
            for (auto &[how, clip] : askedEachWay(ordinary, streams, key)) {
                SCOPED_TRACE(how);
                ASSERT_TRUE(static_cast<bool>(clip));
                EXPECT_TRUE(expected == samplesOf(*clip));
            }
            JobService jobs(oneWorker());
            MockClock clock;
            auto opened = AudioClips(ordinary, streams, &jobs, &clock).open(key);
            ASSERT_TRUE(static_cast<bool>(opened));
            EXPECT_TRUE(expected == playedOut(*opened));
        }
    }
}

TEST(AudioClips, plays_a_flac_in_place_of_the_mp3_or_wav_that_would_play_unless_that_comes_from_a_source_above_it) {
    auto flac = [](Place place) { return Sound {ResType::Flac, place, namedFlac()}; };
    auto mp3 = [](Place place) { return Sound {ResType::Mp3, place, wavBytes(kMp3Rate)}; };
    auto wav = [](Place place) { return Sound {ResType::Wav, place, wavBytes(kWavRate)}; };
    struct Case {
        std::string what;
        std::vector<Sound> sounds;
        int rate;
    };
    const std::vector<Case> cases {
        {"beside a WAV", {flac(Place::Middle), wav(Place::Middle)}, kFlacRate},
        {"beside an MP3", {flac(Place::Middle), mp3(Place::Middle)}, kFlacRate},
        {"beside both", {flac(Place::Middle), mp3(Place::Middle), wav(Place::Middle)}, kFlacRate},
        {"above a WAV", {flac(Place::High), wav(Place::Middle)}, kFlacRate},
        {"above an MP3", {flac(Place::High), mp3(Place::Middle)}, kFlacRate},
        {"below a WAV", {flac(Place::Low), wav(Place::Middle)}, kWavRate},
        {"below an MP3", {flac(Place::Low), mp3(Place::Middle)}, kMp3Rate},
        // The MP3 plays before a WAV above it, so it is the one that counts.
        {"between a WAV above and an MP3 below", {flac(Place::Middle), wav(Place::High), mp3(Place::Low)}, kFlacRate},
        {"between an MP3 above and a WAV below", {flac(Place::Middle), mp3(Place::High), wav(Place::Low)}, kMp3Rate},
        // The streaming location is above every ordinary source.
        {"streamed beside a WAV", {flac(Place::Streams), wav(Place::Streams)}, kFlacRate},
        {"streamed, with an ordinary MP3", {flac(Place::Streams), mp3(Place::High)}, kFlacRate},
        {"ordinary, with a streamed WAV", {flac(Place::High), wav(Place::Streams)}, kWavRate},
        {"ordinary, with a streamed MP3", {flac(Place::High), mp3(Place::Streams)}, kMp3Rate},
        // None: the MP3 and the WAV are as they were.
        {"none, a WAV above an MP3", {wav(Place::High), mp3(Place::Low)}, kMp3Rate},
        {"none, a streamed WAV and an ordinary MP3", {wav(Place::Streams), mp3(Place::Low)}, kMp3Rate}};

    for (auto &[what, sounds, rate] : cases) {
        Sources sources(sounds);
        for (auto &[how, played] : ratesEachWay(sources.ordinary, sources.streams, "snd")) {
            EXPECT_EQ(std::make_optional(rate), played) << what << ", " << how;
        }
    }
}

TEST(AudioClips, plays_an_ogg_as_it_does_a_flac_and_of_the_two_the_one_from_the_source_above_or_the_flac) {
    auto ogg = [](Place place) { return Sound {ResType::Ogg, place, namedOgg()}; };
    auto flac = [](Place place) { return Sound {ResType::Flac, place, namedFlac()}; };
    auto mp3 = [](Place place) { return Sound {ResType::Mp3, place, wavBytes(kMp3Rate)}; };
    auto wav = [](Place place) { return Sound {ResType::Wav, place, wavBytes(kWavRate)}; };
    auto bad = [](ResType type, Place place) { return Sound {type, place, ByteBuffer(64, '\x55')}; };
    auto opus = audio::joined(audio::oggPages({"OpusHead", "what is in it"}, 1));
    struct Case {
        std::string what;
        std::vector<Sound> sounds;
        std::optional<int> rate;
    };
    const std::vector<Case> cases {
        {"beside both", {ogg(Place::Middle), mp3(Place::Middle), wav(Place::Middle)}, kOggRate},
        {"below a WAV", {ogg(Place::Low), wav(Place::Middle)}, kWavRate},
        {"between a WAV above and an MP3 below", {ogg(Place::Middle), wav(Place::High), mp3(Place::Low)}, kOggRate},
        {"ordinary, with a streamed WAV", {ogg(Place::High), wav(Place::Streams)}, kWavRate},
        // Beside, above and below a FLAC, with what the games know anywhere.
        {"beside a FLAC", {ogg(Place::Middle), flac(Place::Middle), mp3(Place::Middle)}, kFlacRate},
        {"above a FLAC", {ogg(Place::High), flac(Place::Middle)}, kOggRate},
        {"below a FLAC", {ogg(Place::Low), flac(Place::Middle)}, kFlacRate},
        {"streamed, with an ordinary FLAC", {ogg(Place::Streams), flac(Place::High)}, kOggRate},
        {"above an MP3 that is above a FLAC", {ogg(Place::High), mp3(Place::Middle), flac(Place::Low)}, kOggRate},
        {"below an MP3 that is below a FLAC", {ogg(Place::Low), mp3(Place::Middle), flac(Place::High)}, kFlacRate},
        {"below a FLAC that is below an MP3", {ogg(Place::Low), mp3(Place::High), flac(Place::Middle)}, kMp3Rate},
        // One that gives no clip goes on to the next in that order.
        {"after a FLAC and an MP3 above it", {ogg(Place::Low), bad(ResType::Flac, Place::High), bad(ResType::Mp3, Place::Middle)}, kOggRate},
        {"before an MP3 below it, after a FLAC beside it", {ogg(Place::High), bad(ResType::Flac, Place::High), mp3(Place::Middle)}, kOggRate},
        {"not decoded, above a FLAC", {bad(ResType::Ogg, Place::High), flac(Place::Middle), mp3(Place::Middle)}, kFlacRate},
        {"of Opus, beside a WAV", {{ResType::Ogg, Place::Middle, ByteBuffer(opus.begin(), opus.end())}, wav(Place::Middle)}, kWavRate},
        {"not decoded, streamed, with an ordinary FLAC", {bad(ResType::Ogg, Place::Streams), flac(Place::High)}, std::nullopt},
        {"ordinary, with a streamed FLAC not decoded", {ogg(Place::High), bad(ResType::Flac, Place::Streams)}, std::nullopt}};

    for (auto &[what, sounds, rate] : cases) {
        Sources sources(sounds);
        for (auto &[how, played] : ratesEachWay(sources.ordinary, sources.streams, "snd")) {
            EXPECT_EQ(rate, played) << what << ", " << how;
        }
    }
}

TEST(AudioClips, goes_on_to_the_next_format_when_a_flac_or_what_plays_before_it_gives_no_clip) {
    auto bad = [](ResType type, Place place) {
        return Sound {type, place, type == ResType::Flac ? refusedFlac() : ByteBuffer(64, '\x55')};
    };
    struct Case {
        std::string what;
        std::vector<Sound> sounds;
        std::optional<int> rate;
    };
    const std::vector<Case> cases {
        {"to the MP3", {bad(ResType::Flac, Place::Middle), {ResType::Mp3, Place::Middle, wavBytes(kMp3Rate)}, {ResType::Wav, Place::Middle, wavBytes(kWavRate)}}, kMp3Rate},
        {"to the WAV", {bad(ResType::Flac, Place::Middle), bad(ResType::Mp3, Place::Middle), {ResType::Wav, Place::Middle, wavBytes(kWavRate)}}, kWavRate},
        {"a FLAC below, after both", {{ResType::Flac, Place::Low, namedFlac()}, bad(ResType::Mp3, Place::High), bad(ResType::Wav, Place::High)}, kFlacRate},
        {"a FLAC below, after the WAV", {{ResType::Flac, Place::Low, namedFlac()}, bad(ResType::Wav, Place::High)}, kFlacRate},
        {"from a streamed FLAC to a streamed WAV", {bad(ResType::Flac, Place::Streams), {ResType::Wav, Place::Streams, wavBytes(kWavRate)}}, kWavRate},
        // What the streaming location holds and fails to give is not answered
        // by an ordinary copy in any format.
        {"not from a streamed FLAC to an ordinary WAV", {bad(ResType::Flac, Place::Streams), {ResType::Wav, Place::High, wavBytes(kWavRate)}}, std::nullopt},
        {"not from a streamed WAV to an ordinary FLAC", {bad(ResType::Wav, Place::Streams), {ResType::Flac, Place::High, namedFlac()}}, std::nullopt},
        {"not from a streamed MP3 to an ordinary FLAC", {bad(ResType::Mp3, Place::Streams), {ResType::Flac, Place::High, namedFlac()}}, std::nullopt}};

    for (auto &[what, sounds, rate] : cases) {
        Sources sources(sounds);
        for (auto &[how, played] : ratesEachWay(sources.ordinary, sources.streams, "snd")) {
            EXPECT_EQ(rate, played) << what << ", " << how;
        }
    }
}

TEST(AudioClips, decodes_what_is_named_as_a_flac_or_an_ogg_as_what_its_bytes_say_it_is_and_takes_none_that_say_nothing) {
    for (auto type : {ResType::Flac, ResType::Ogg}) {
        SCOPED_TRACE(getExtByResType(type));
        Resources ordinary;
        Resources streams;
        ordinary.addMemERF(erfWith("wav", type, wavBytes(kWavRate)), ResourceOwner::Global);
        ordinary.addMemERF(erfWith("unclear", type, ByteBuffer(64, '\x55')), ResourceOwner::Global);

        for (auto &[how, played] : ratesEachWay(ordinary, streams, "wav")) {
            EXPECT_EQ(std::make_optional(kWavRate), played) << how;
        }
        for (auto &[how, played] : ratesEachWay(ordinary, streams, "unclear")) {
            EXPECT_FALSE(played.has_value()) << how;
        }
    }
}

TEST(AudioClips, decodes_a_kept_clip_again_once_the_sources_would_have_another_format_of_it_play) {
    Resources ordinary;
    Resources streams;
    AudioClips clips(ordinary, streams);
    auto rate = [&clips]() {
        auto clip = clips.get("snd");
        return clip ? clip->getFrame(0).format.sampleRate : 0;
    };
    ordinary.addMemERF(erfWith("snd", ResType::Wav, wavBytes(kWavRate)), ResourceOwner::Global);
    ASSERT_EQ(kWavRate, rate());

    // A FLAC above it, then an MP3 above that, and each taken away again.
    auto beforeFlac = ordinary.mountToken();
    ordinary.addMemERF(erfWith("snd", ResType::Flac, namedFlac()), ResourceOwner::Global);
    EXPECT_EQ(kFlacRate, rate());
    auto beforeMp3 = ordinary.mountToken();
    ordinary.addMemERF(erfWith("snd", ResType::Mp3, wavBytes(kMp3Rate)), ResourceOwner::Global);
    EXPECT_EQ(kMp3Rate, rate());
    ordinary.rollbackTo(beforeMp3);
    EXPECT_EQ(kFlacRate, rate());
    ordinary.rollbackTo(beforeFlac);
    EXPECT_EQ(kWavRate, rate());

    // A clip that was not there is one once a FLAC or an Ogg is.
    JobService jobs(oneWorker());
    MockClock clock;
    AudioClips clipsWithWorkers(ordinary, streams, &jobs, &clock);
    for (auto type : {ResType::Flac, ResType::Ogg}) {
        auto key = "late" + getExtByResType(type);
        EXPECT_FALSE(static_cast<bool>(clips.get(key)));
        EXPECT_FALSE(static_cast<bool>(pollUntilEnded(*clipsWithWorkers.request(key))));
        streams.addMemERF(erfWith(key, type, type == ResType::Flac ? namedFlac() : namedOgg()), ResourceOwner::Global);
        EXPECT_TRUE(static_cast<bool>(clips.get(key)));
        EXPECT_TRUE(static_cast<bool>(pollUntilEnded(*clipsWithWorkers.request(key))));
    }
}

TEST(AudioClips, takes_a_replacement_in_any_format_to_be_above_every_source) {
    ResourceReplacements replacements;
    auto backend = std::make_unique<Resources>();
    backend->addMemERF(erfWith("snd", ResType::Flac, namedFlac()), ResourceOwner::Global);
    ReplacementResources ordinary(std::move(backend), replacements);
    Resources streams;
    auto expectRate = [&](int rate) {
        for (auto &[how, played] : ratesEachWay(ordinary, streams, "snd")) {
            EXPECT_EQ(std::make_optional(rate), played) << how;
        }
    };

    replacements.replaceResource(ResourceId("snd", ResType::Wav), wavBytes(kWavRate));
    expectRate(kWavRate);
    replacements.replaceResource(ResourceId("snd", ResType::Flac), namedFlac(8000));
    expectRate(8000);
    replacements.removeResourceReplacement(ResourceId("snd", ResType::Wav));
    expectRate(8000);
}

TEST(AudioClips, takes_a_wav_with_no_samples_for_silence_and_not_for_a_sound_that_is_not_there_however_it_is_asked_for) {
    // As a mod silences a sound: a WAV whose data chunk is empty.
    auto silent = wavBytes(kWavRate);
    silent.resize(silent.size() - 2);
    silent[silent.size() - 4] = 0;
    // One that is there and is not a sound: its data chunk is cut off, or missing.
    auto cutOff = silent;
    cutOff[cutOff.size() - 4] = 2;
    auto withoutData = silent;
    withoutData.resize(withoutData.size() - 8);

    struct Case {
        std::string what;
        std::vector<Sound> sounds;
        std::optional<int> rate;
    };
    const std::vector<Case> cases {
        {"above a FLAC", {{ResType::Wav, Place::High, silent}, {ResType::Flac, Place::Low, namedFlac()}}, std::nullopt},
        {"streamed, after an MP3 that is refused", {{ResType::Wav, Place::Streams, silent}, {ResType::Mp3, Place::Streams, ByteBuffer(64, '\x55')}}, std::nullopt},
        {"below a FLAC", {{ResType::Wav, Place::Low, silent}, {ResType::Flac, Place::High, namedFlac()}}, kFlacRate},
        {"beside an Ogg that is not decoded", {{ResType::Wav, Place::High, silent}, {ResType::Ogg, Place::High, ByteBuffer(64, '\x55')}, {ResType::Flac, Place::Low, namedFlac()}}, std::nullopt},
        // Only a WAV by name is silence. One of any other name that comes to
        // nothing is not decoded, whatever its bytes are.
        {"named as an MP3", {{ResType::Mp3, Place::High, silent}, {ResType::Wav, Place::Low, wavBytes(kWavRate)}}, kWavRate},
        {"named as a FLAC", {{ResType::Flac, Place::High, silent}, {ResType::Wav, Place::Low, wavBytes(kWavRate)}}, kWavRate},
        {"named as an Ogg", {{ResType::Ogg, Place::High, silent}, {ResType::Wav, Place::Low, wavBytes(kWavRate)}}, kWavRate},
        {"cut off, above a FLAC", {{ResType::Wav, Place::High, cutOff}, {ResType::Flac, Place::Low, namedFlac()}}, kFlacRate},
        {"without a data chunk, above a FLAC", {{ResType::Wav, Place::High, withoutData}, {ResType::Flac, Place::Low, namedFlac()}}, kFlacRate}};

    for (auto &[what, sounds, rate] : cases) {
        Sources sources(sounds);
        for (auto &[how, played] : ratesEachWay(sources.ordinary, sources.streams, "snd")) {
            EXPECT_EQ(rate, played) << what << ", " << how;
        }
        for (auto &[how, clip] : askedEachWay(sources.ordinary, sources.streams, "snd")) {
            EXPECT_TRUE(static_cast<bool>(clip)) << what << ", " << how;
        }
    }
}

TEST(AudioClips, does_not_take_a_flac_or_an_ogg_for_an_mp3_that_is_there) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("load", ResType::Flac, namedFlac()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("load", ResType::Ogg, namedOgg()), ResourceOwner::Global);

    EXPECT_FALSE(AudioClips(ordinary, streams).hasMp3("load"));
}
