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

#include <chrono>
#include <thread>

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/audio/decoder.h"
#include "reone/system/exception/validation.h"
#include "reone/system/jobs.h"

#include "../fixtures/audio.h"
#include "../fixtures/system.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::test;

// A sound decoded whole.

TEST(AudioClip, holds_a_sound_decoded_whole_of_as_many_bytes_as_it_may_and_refuses_one_of_more) {
    // in runs that each come to less than it may, and in one run
    for (size_t runLength : {25, 1000}) {
        for (size_t length : {99, 100, 101, 1000}) {
            SCOPED_TRACE(std::to_string(length) + " bytes in runs of " + std::to_string(runLength));
            TestSound::Script script;
            script.length = length;
            script.runLength = runLength;
            auto sound = std::make_shared<TestSound>(script);
            auto decoder = sound->source().open();

            if (length > 100) {
                EXPECT_THROW(AudioClip::decodeWhole(*decoder, nullptr, 100), ValidationException);
                // no more was decoded than the run that was too much
                EXPECT_LE(sound->decoded(), 100 + runLength);
                continue;
            }
            auto clip = AudioClip::decodeWhole(*decoder, nullptr, 100);
            ByteBuffer held;
            for (int i = 0; i < clip->getFrameCount(); ++i) {
                const auto &samples = clip->getFrame(i).samples;
                held.insert(held.end(), samples.begin(), samples.end());
            }
            EXPECT_EQ(sound->samples(), held);
        }
    }
}

TEST(AudioClip, stopped_before_its_sound_comes_to_more_than_it_may_is_not_refused) {
    TestSound::Script script;
    script.length = 1000;
    auto sound = std::make_shared<TestSound>(script);
    auto decoder = sound->source().open();
    int asked = 0;

    auto clip = AudioClip::decodeWhole(*decoder, [&asked]() { return ++asked > 2; }, 100);

    EXPECT_EQ(2, clip->getFrameCount());
    EXPECT_EQ(50u, sound->decoded());
}

// A sound decoded as it plays, as the thread that plays it drives it.

namespace {

JobServiceOptions workers(int count) {
    JobServiceOptions options;
    options.workers = count;
    return options;
}

/// Polls the clip as the playing thread would until \p reached says so.
template <class Reached>
void pollUntil(IncrementalClip &clip, Reached reached) {
    for (int i = 0; i < 5000; ++i) {
        clip.poll();
        if (reached()) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    FAIL() << "the clip did not get there";
}

/// Everything waiting, taken as the device would take it.
ByteBuffer takeAll(IncrementalClip &clip) {
    ByteBuffer samples;
    while (auto chunk = clip.take()) {
        samples.insert(samples.end(), chunk->samples.begin(), chunk->samples.end());
    }
    return samples;
}

/// Plays the clip out with a device that holds nothing: all its samples.
ByteBuffer playOut(IncrementalClip &clip) {
    ByteBuffer samples;
    pollUntil(clip, [&]() {
        auto more = takeAll(clip);
        samples.insert(samples.end(), more.begin(), more.end());
        clip.refill(0.0f, 1.0f, false);
        return clip.ended();
    });
    return samples;
}

TestSound::Script soundOf(size_t millis) {
    TestSound::Script script;
    script.length = millis;
    return script;
}

} // namespace

TEST(IncrementalClip, gives_the_samples_the_decoder_gives_in_order_and_over_again_from_the_first_when_looping) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(1230));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.setLooping(true, 0);

    // The device takes it as fast as it comes, until two passes and more have gone by.
    ByteBuffer samples;
    pollUntil(clip, [&]() {
        auto more = takeAll(clip);
        samples.insert(samples.end(), more.begin(), more.end());
        clip.refill(0.0f, 1.0f, false);
        return samples.size() >= 3000;
    });

    auto once = sound->samples();
    ByteBuffer expected;
    while (expected.size() < samples.size()) {
        expected.insert(expected.end(), once.begin(), once.end());
    }
    expected.resize(samples.size());
    EXPECT_EQ(expected, samples);
    EXPECT_FALSE(clip.ended());
}

TEST(IncrementalClip, ends_once_the_last_of_a_sound_that_does_not_loop_has_been_taken) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(400));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    // Decoded to its end, and none of it taken: it has not ended.
    pollUntil(clip, [&]() {
        clip.refill(0.0f, 1.0f, false);
        return clip.stats().pendingBytes == 400;
    });
    for (int i = 0; i < 100; ++i) {
        clip.poll();
        clip.refill(0.0f, 1.0f, false);
    }
    EXPECT_FALSE(clip.ended());

    EXPECT_EQ(sound->samples(), takeAll(clip));
    EXPECT_TRUE(clip.ended());
}

TEST(IncrementalClip, turned_from_looping_ends_with_the_time_through_that_is_heard_whatever_was_decoded_past_it) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(330));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.setLooping(true, 0);
    // A job decodes the sound and the start of it over again.
    pollUntil(clip, [&]() {
        clip.refill(0.0f, 1.0f, false);
        return clip.stats().pendingBytes >= 500;
    });
    // The device takes the first of it, and that is what is heard.
    ByteBuffer samples(clip.take()->samples);

    clip.setLooping(false, 0);
    auto rest = playOut(clip);

    samples.insert(samples.end(), rest.begin(), rest.end());
    EXPECT_EQ(sound->samples(), samples);
    EXPECT_EQ(1, clip.stats().jobs);
}

TEST(IncrementalClip, has_its_job_decode_no_further_once_the_workers_shut_down) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(60 * 1000));
    sound->hold(true);
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    clip.refill(0.0f, 1.0f, false);
    while (!sound->held()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    auto decoded = sound->decoded();
    // Shutting down waits for the job, which waits for the sound.
    std::thread shutdown([&jobs]() { jobs.shutdown(); });
    while (jobs.stats().accepting) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    sound->hold(false);
    shutdown.join();
    clip.poll();

    // The job was to decode half a second: it stops at the run it was on.
    EXPECT_LT(sound->decoded() - decoded, static_cast<size_t>(sound->format().sampleRate / 4));
    EXPECT_TRUE(clip.ended());
}

TEST(IncrementalClip, turned_from_looping_takes_nothing_of_the_next_time_through_from_a_job_that_was_decoding) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(600));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.setLooping(true, 0);
    pollUntil(clip, [&]() {
        clip.refill(0.0f, 1.0f, false);
        return clip.stats().pendingBytes >= 500;
    });
    auto samples = takeAll(clip);

    // The next job is to decode the last of the sound and go on from its start.
    sound->hold(true);
    clip.refill(0.0f, 1.0f, false);
    while (!sound->held()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    clip.setLooping(false, 0);
    sound->hold(false);
    auto rest = playOut(clip);

    samples.insert(samples.end(), rest.begin(), rest.end());
    EXPECT_EQ(sound->samples(), samples);
    EXPECT_EQ(2, clip.stats().jobs);
}

TEST(IncrementalClip, turned_from_looping_decodes_no_more_once_the_device_has_taken_of_the_next_time_through) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(330));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.setLooping(true, 0);
    pollUntil(clip, [&]() {
        clip.refill(0.0f, 1.0f, false);
        return clip.stats().pendingBytes >= 500;
    });
    takeAll(clip);

    clip.setLooping(false, 0);
    for (int i = 0; i < 100; ++i) {
        clip.poll();
        clip.refill(0.0f, 1.0f, false);
    }

    EXPECT_TRUE(clip.ended());
    EXPECT_EQ(1, clip.stats().jobs);
}

TEST(IncrementalClip, turned_to_looping_after_its_last_was_decoded_starts_over_from_its_first_sample) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    auto samples = playOut(clip);
    ASSERT_TRUE(clip.ended());

    clip.setLooping(true, 0);
    EXPECT_FALSE(clip.ended());
    pollUntil(clip, [&]() {
        auto more = takeAll(clip);
        samples.insert(samples.end(), more.begin(), more.end());
        clip.refill(0.0f, 1.0f, false);
        return samples.size() >= 700;
    });

    auto once = sound->samples();
    ByteBuffer expected;
    for (int i = 0; i < 3; ++i) {
        expected.insert(expected.end(), once.begin(), once.end());
    }
    expected.resize(samples.size());
    EXPECT_EQ(expected, samples);
}

TEST(IncrementalClip, turned_from_looping_and_back_starts_over_from_its_first_sample_and_not_from_what_was_dropped) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(330));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.setLooping(true, 0);
    pollUntil(clip, [&]() {
        clip.refill(0.0f, 1.0f, false);
        return clip.stats().pendingBytes >= 500;
    });

    // The decoder is two hundred samples into the second time through.
    clip.setLooping(false, 0);
    clip.setLooping(true, 0);
    ByteBuffer samples;
    pollUntil(clip, [&]() {
        auto more = takeAll(clip);
        samples.insert(samples.end(), more.begin(), more.end());
        clip.refill(0.0f, 1.0f, false);
        return samples.size() >= 700;
    });

    auto once = sound->samples();
    ByteBuffer expected;
    for (int i = 0; i < 3; ++i) {
        expected.insert(expected.end(), once.begin(), once.end());
    }
    expected.resize(samples.size());
    EXPECT_EQ(expected, samples);
}

TEST(IncrementalClip, turned_from_looping_and_back_before_its_end_was_decoded_goes_on_into_the_next_time_through) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(600));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.setLooping(true, 0);
    pollUntil(clip, [&]() {
        clip.refill(0.0f, 1.0f, false);
        return clip.stats().pendingBytes >= 500;
    });
    auto samples = takeAll(clip);

    // The decoder is a hundred samples short of the end of the first time
    // through: nothing of the next has been decoded, and nothing is dropped.
    clip.setLooping(false, 0);
    clip.setLooping(true, 0);
    std::vector<int> passes;
    pollUntil(clip, [&]() {
        while (auto chunk = clip.take()) {
            samples.insert(samples.end(), chunk->samples.begin(), chunk->samples.end());
            if (passes.empty() || passes.back() != chunk->pass) {
                passes.push_back(chunk->pass);
            }
        }
        clip.refill(0.0f, 1.0f, false);
        return samples.size() >= 1300;
    });

    auto once = sound->samples();
    ByteBuffer expected;
    while (expected.size() < samples.size()) {
        expected.insert(expected.end(), once.begin(), once.end());
    }
    expected.resize(samples.size());
    EXPECT_EQ(expected, samples);
    // A time through that was decoded and thrown away would be missing here.
    EXPECT_EQ((std::vector<int> {0, 1, 2}), passes);
}

TEST(IncrementalClip, does_not_start_a_looping_sound_over_again_once_it_has_started_over_and_given_nothing) {
    JobService jobs(workers(1));
    MockClock clock;
    auto script = soundOf(300);
    script.timesWithSound = 1;
    auto sound = std::make_shared<TestSound>(std::move(script));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.setLooping(true, 0);

    auto samples = playOut(clip);

    EXPECT_EQ(sound->samples(), samples);
    EXPECT_EQ(1, clip.stats().jobs);
}

TEST(IncrementalClip, counts_what_the_decoder_a_job_and_the_clip_each_hold_once_and_nothing_once_closed) {
    JobService jobs(workers(1));
    MockClock clock;
    auto script = soundOf(60 * 1000);
    script.inputBytes = 4096;
    auto sound = std::make_shared<TestSound>(std::move(script));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    // A job has made two hundred samples and not handed them over.
    sound->holdAt(200);
    clip.refill(0.0f, 1.0f, false);
    while (!sound->held()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    clip.poll();
    EXPECT_EQ(4096u, clip.stats().inputBytes);
    EXPECT_EQ(200u, clip.stats().decodingBytes);
    EXPECT_EQ(0u, clip.stats().pendingBytes);

    // Handed over, they wait; the device says what it holds.
    sound->hold(false);
    pollUntil(clip, [&]() { return clip.stats().pendingBytes > 0; });
    clip.deviceHolds(1000);
    EXPECT_EQ(4096u, clip.stats().inputBytes);
    EXPECT_EQ(0u, clip.stats().decodingBytes);
    EXPECT_EQ(500u, clip.stats().pendingBytes);
    EXPECT_EQ(4096u + 500u + 1000u, clip.stats().heldBytes());

    // The device's buffers are the source's, to let go of.
    clip.close();
    EXPECT_EQ(1000u, clip.stats().heldBytes());
}

TEST(IncrementalClip, holds_no_more_than_one_job_decodes_however_long_the_sound_and_asks_for_no_more_until_it_is_taken) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(10 * 60 * 1000));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    clip.refill(0.0f, 1.0f, false);
    pollUntil(clip, [&]() { return clip.pendingSeconds() > 0.0f; });
    for (int i = 0; i < 1000; ++i) {
        clip.poll();
        clip.refill(0.0f, 1.0f, false);
    }

    EXPECT_GE(clip.pendingSeconds(), IncrementalClip::kJobSeconds);
    EXPECT_LT(clip.pendingSeconds(), IncrementalClip::kJobSeconds + IncrementalClip::kChunkSeconds);
    EXPECT_EQ(1, clip.stats().jobs);
    // The decoder went no further into the ten minutes than that.
    EXPECT_EQ(clip.stats().pendingBytes, sound->decoded());
}

TEST(IncrementalClip, decodes_more_only_when_the_device_and_what_waits_hold_less_than_the_refill_level) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(60 * 1000));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    clip.refill(IncrementalClip::kRefillBelowSeconds, 1.0f, true);
    EXPECT_EQ(0, clip.stats().jobs);

    // Just short of the level: a job, for what a job decodes.
    clip.refill(IncrementalClip::kRefillBelowSeconds - 0.01f, 1.0f, true);
    EXPECT_EQ(1, clip.stats().jobs);
    pollUntil(clip, [&]() { return clip.pendingSeconds() > 0.0f; });
    EXPECT_NEAR(IncrementalClip::kJobSeconds, clip.pendingSeconds(), 0.03f);

    // What waits counts with what the device holds: a chunk of it taken
    // and the device a little lower, the two are still over the level.
    ASSERT_TRUE(clip.take().has_value());
    clip.refill(IncrementalClip::kRefillBelowSeconds - 0.3f, 1.0f, true);
    EXPECT_EQ(1, clip.stats().jobs);
}

TEST(IncrementalClip, decodes_further_ahead_for_a_sound_played_at_a_higher_pitch) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(60 * 1000));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    // Two seconds of samples are two seconds of play, and enough.
    clip.refill(2.0f, 1.0f, true);
    EXPECT_EQ(0, clip.stats().jobs);

    // At half as fast again they are a second and a third, and a job is
    // asked for: half a second of play, which is three quarters of samples.
    clip.refill(2.0f, 1.5f, true);
    EXPECT_EQ(1, clip.stats().jobs);
    pollUntil(clip, [&]() { return clip.pendingSeconds() > 0.0f; });
    EXPECT_NEAR(0.75f, clip.pendingSeconds(), 0.03f);
}

TEST(IncrementalClip, closed_while_a_job_decodes_takes_nothing_of_it_and_holds_nothing_afterwards) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(60 * 1000));
    sound->hold(true);
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    clip.refill(0.0f, 1.0f, false);
    while (!sound->held()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    clip.close();
    sound->hold(false);
    // The job lets go of the decoder, and with it the sound, when it ends.
    std::weak_ptr<TestSound> kept = sound;
    sound.reset();
    // The workers count the job a little after it has let go.
    for (int i = 0; i < 5000 && !(kept.expired() && jobs.stats().running == 0); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    EXPECT_TRUE(kept.expired());
    clip.poll();
    EXPECT_FALSE(clip.take().has_value());
    EXPECT_TRUE(clip.ended());
    EXPECT_EQ(1u, jobs.stats().cancelled);
}

TEST(IncrementalClip, turned_away_is_handed_over_again_only_once_the_workers_have_room_and_loses_nothing) {
    NoRoom workers;
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, workers.jobs, clock);

    clip.refill(0.0f, 1.0f, false);
    for (int i = 0; i < 1000; ++i) {
        clip.poll();
        clip.refill(0.0f, 1.0f, false);
    }
    EXPECT_EQ(1u, workers.jobs.stats().refused);
    EXPECT_EQ(1, clip.stats().jobs);

    workers.jobs.cancel(workers.queued);
    clip.poll();
    EXPECT_EQ(2, clip.stats().jobs);
    EXPECT_EQ(1u, workers.jobs.stats().refused);
    workers.release.open();

    EXPECT_EQ(sound->samples(), playOut(clip));
}

TEST(IncrementalClip, turned_away_with_nothing_on_the_device_ends_by_the_clock_however_often_it_is_rendered) {
    NoRoom workers;
    MockClock clock;
    clock.now = 1000000;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, workers.jobs, clock);

    // Turned away at one second. Any number of renders short of five
    // seconds later leaves it waiting; one at five seconds ends it.
    clip.refill(0.0f, 1.0f, false);
    for (int i = 0; i < 1000; ++i) {
        clip.poll();
        clip.refill(0.0f, 1.0f, false);
    }
    clock.now = 5999999;
    clip.poll();
    clip.refill(0.0f, 1.0f, false);
    ASSERT_FALSE(clip.ended());
    clock.now = 6000000;
    clip.poll();
    clip.refill(0.0f, 1.0f, false);

    EXPECT_TRUE(clip.ended());
    EXPECT_FALSE(clip.take().has_value());
}

TEST(IncrementalClip, turned_away_while_it_is_heard_waits_and_the_clock_counts_only_once_it_is_not) {
    NoRoom workers;
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, workers.jobs, clock);

    // The device has a second of sound; however long that lasts, the sound waits.
    clip.refill(1.0f, 1.0f, true);
    for (uint64_t now : {60000000, 70000000}) {
        clock.now = now;
        clip.poll();
        clip.refill(1.0f, 1.0f, true);
        ASSERT_FALSE(clip.ended());
    }

    // At seventy seconds the device is no longer playing, though it holds a
    // little, too little to start on: five seconds from then.
    clip.poll();
    clip.refill(0.2f, 1.0f, false);
    clock.now = 74999999;
    clip.poll();
    clip.refill(0.2f, 1.0f, false);
    ASSERT_FALSE(clip.ended());
    clock.now = 75000000;
    clip.poll();
    clip.refill(0.2f, 1.0f, false);

    EXPECT_TRUE(clip.ended());
}

TEST(IncrementalClip, paused_takes_in_what_the_job_under_way_decodes_and_hands_over_no_more_until_it_is_gone_on_with) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(60000));
    sound->hold(true);
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    clip.refill(0.0f, 1.0f, false);

    clip.setPaused(true);
    sound->hold(false);
    pollUntil(clip, [&]() { return clip.stats().pendingBytes > 0; });
    EXPECT_EQ(static_cast<size_t>(IncrementalClip::kJobSeconds * 1000), takeAll(clip).size());
    clip.refill(0.0f, 1.0f, false);
    EXPECT_EQ(1, clip.stats().jobs);

    clip.setPaused(false);
    clip.refill(0.0f, 1.0f, false);

    EXPECT_EQ(2, clip.stats().jobs);
}

TEST(IncrementalClip, paused_while_turned_away_is_not_handed_over_again_and_the_clock_counts_only_from_when_it_is_gone_on_with) {
    NoRoom workers;
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, workers.jobs, clock);
    clip.refill(0.0f, 1.0f, false);
    ASSERT_EQ(1u, workers.jobs.stats().refused);

    // Paused for a minute, the workers with room for it all the while.
    clip.setPaused(true);
    workers.jobs.cancel(workers.queued);
    clock.now = 60000000;
    clip.poll();
    clip.refill(0.0f, 1.0f, false);
    EXPECT_EQ(1, clip.stats().jobs);
    EXPECT_FALSE(clip.ended());

    // Gone on with: its five seconds start here, and it is handed over again.
    clip.setPaused(false);
    clip.refill(0.0f, 1.0f, false);
    clock.now = 64999999;
    clip.refill(0.0f, 1.0f, false);
    EXPECT_FALSE(clip.ended());
    clip.poll();
    EXPECT_EQ(2, clip.stats().jobs);
    workers.release.open();

    EXPECT_EQ(sound->samples(), playOut(clip));
}

TEST(IncrementalClip, paused_while_turned_away_ends_when_the_workers_shut_down) {
    NoRoom workers;
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, workers.jobs, clock);
    clip.refill(0.0f, 1.0f, false);
    clip.setPaused(true);

    workers.release.open();
    workers.jobs.shutdown();
    clip.poll();

    EXPECT_TRUE(clip.ended());
}

TEST(IncrementalClip, turned_away_ends_at_once_when_the_workers_shut_down) {
    NoRoom workers;
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, workers.jobs, clock);
    clip.refill(1.0f, 1.0f, true);

    workers.release.open();
    workers.jobs.shutdown();
    clip.poll();

    EXPECT_TRUE(clip.ended());
}

TEST(IncrementalClip, goes_on_to_the_next_format_when_one_gives_no_sound_or_cannot_be_opened) {
    JobService jobs(workers(1));
    MockClock clock;
    auto silent = std::make_shared<TestSound>(soundOf(0));
    auto sound = std::make_shared<TestSound>(soundOf(300));
    std::vector<IncrementalClip::Source> sources {
        {[]() -> std::unique_ptr<IAudioDecoder> { throw std::runtime_error("not a sound"); }},
        silent->source(),
        sound->source()};
    IncrementalClip clip("mus", std::move(sources), jobs, clock);

    EXPECT_EQ(sound->samples(), playOut(clip));
}

TEST(IncrementalClip, ends_without_trying_the_next_format_after_one_that_is_silence_when_empty) {
    JobService jobs(workers(1));
    MockClock clock;
    auto nothing = soundOf(0);
    // More than a job takes, so the end comes in a later one.
    nothing.emptyRunsFirst = 50;
    auto silence = std::make_shared<TestSound>(std::move(nothing))->source();
    silence.silentWhenEmpty = true;
    bool openedNext = false;
    IncrementalClip::Source next {[&openedNext]() -> std::unique_ptr<IAudioDecoder> {
        openedNext = true;
        return nullptr;
    }};
    IncrementalClip clip("mus", {silence, next}, jobs, clock);
    clip.setLooping(true, 0);

    EXPECT_TRUE(playOut(clip).empty());

    EXPECT_TRUE(clip.ended());
    EXPECT_FALSE(openedNext);
}

TEST(IncrementalClip, goes_on_to_the_next_format_after_one_that_gave_run_after_run_of_nothing_and_then_ended) {
    JobService jobs(workers(1));
    MockClock clock;
    auto nothing = soundOf(0);
    nothing.emptyRunsFirst = 50;
    auto noSound = std::make_shared<TestSound>(std::move(nothing));
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {noSound->source(), sound->source()}, jobs, clock);
    clip.setLooping(true, 0);

    ByteBuffer samples;
    pollUntil(clip, [&]() {
        auto more = takeAll(clip);
        samples.insert(samples.end(), more.begin(), more.end());
        clip.refill(0.0f, 1.0f, false);
        return samples.size() >= 300;
    });

    samples.resize(300);
    EXPECT_EQ(sound->samples(), samples);
}

TEST(IncrementalClip, ends_a_looping_sound_no_format_of_which_gives_any_sound) {
    JobService jobs(workers(1));
    MockClock clock;
    auto nothing = soundOf(0);
    nothing.emptyRunsFirst = 50;
    auto noSound = std::make_shared<TestSound>(std::move(nothing));
    IncrementalClip clip("mus", {noSound->source()}, jobs, clock);
    clip.setLooping(true, 0);

    EXPECT_TRUE(playOut(clip).empty());
    // Fifty runs of nothing, eight to a job, and the job that finds the end.
    EXPECT_EQ(7, clip.stats().jobs);
}

TEST(IncrementalClip, keeps_what_was_decoded_of_a_sound_that_fails_part_way_and_ends_there) {
    JobService jobs(workers(1));
    MockClock clock;
    auto script = soundOf(900);
    script.failsAt = 700;
    auto sound = std::make_shared<TestSound>(std::move(script));
    auto other = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source(), other->source()}, jobs, clock);

    auto samples = playOut(clip);

    auto expected = sound->samples();
    expected.resize(700);
    EXPECT_EQ(expected, samples);
}

TEST(IncrementalClip, gives_the_worker_back_from_a_sound_that_goes_on_giving_no_samples) {
    JobService jobs(workers(1));
    MockClock clock;
    auto script = soundOf(300);
    script.emptyRunsFirst = 1000;
    auto sound = std::make_shared<TestSound>(std::move(script));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    auto samples = playOut(clip);

    EXPECT_EQ(sound->samples(), samples);
    // A thousand runs of nothing took many jobs, none of them long.
    EXPECT_GE(clip.stats().jobs, 100);
}

TEST(IncrementalClip, tells_that_a_job_has_finished_only_once_what_it_decoded_is_there_to_take) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(60 * 1000));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    std::mutex mutex;
    std::condition_variable changed;
    int told = 0;
    clip.tellWhenJobFinished([&]() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            ++told;
        }
        changed.notify_all();
    });

    // Often enough to come between a worker's last run and its job being finished, were it told then.
    for (int job = 1; job <= 100; ++job) {
        clip.refill(0.0f, 1.0f, true);
        {
            std::unique_lock<std::mutex> lock(mutex);
            ASSERT_TRUE(changed.wait_for(lock, std::chrono::seconds(10), [&]() { return told == job; }));
        }
        // One look is enough: nothing more will say that there is something.
        clip.poll();
        ASSERT_FALSE(takeAll(clip).empty()) << "job " << job;
    }
}

TEST(IncrementalClip, tells_of_a_job_the_workers_cancel_as_they_shut_down_which_never_ran) {
    JobService jobs(workers(1));
    MockClock clock;
    auto started = std::make_shared<Gate>();
    auto letGo = std::make_shared<Gate>();
    auto held = submitJob(jobs, {}, [started, letGo](const JobContext &) {
        started->open();
        letGo->wait();
    });
    started->wait();
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);
    Gate told;
    clip.tellWhenJobFinished([&told]() { told.open(); });
    clip.refill(0.0f, 1.0f, false);

    // Shutting down waits for the worker, which is held.
    std::thread shutdown([&jobs]() { jobs.shutdown(); });
    EXPECT_TRUE(told.waitFor(std::chrono::seconds(10)));
    clip.poll();

    EXPECT_TRUE(clip.ended());
    EXPECT_EQ(0u, sound->decoded());
    letGo->open();
    shutdown.join();
}

TEST(IncrementalClip, tells_of_a_job_that_failed_and_not_of_one_turned_away_as_it_is_handed_over) {
    {
        JobService jobs(workers(1));
        MockClock clock;
        Gate told;
        // What a decoder is not to throw: it ends the job, not the worker.
        IncrementalClip clip("mus", {{[]() -> std::unique_ptr<IAudioDecoder> { throw 1; }}}, jobs, clock);
        clip.tellWhenJobFinished([&told]() { told.open(); });

        clip.refill(0.0f, 1.0f, false);
        EXPECT_TRUE(told.waitFor(std::chrono::seconds(10)));
        clip.poll();

        EXPECT_TRUE(clip.ended());
    }
    NoRoom workers;
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(300));
    IncrementalClip clip("mus", {sound->source()}, workers.jobs, clock);
    int told = 0;
    clip.tellWhenJobFinished([&told]() { ++told; });

    clip.refill(1.0f, 1.0f, true);

    // Whoever handed it over sees for itself that it was turned away.
    EXPECT_EQ(0, told);
    EXPECT_FALSE(clip.ended());
    workers.release.open();
}

TEST(IncrementalClip, says_how_much_play_is_left_before_it_asks_for_more_and_nothing_once_it_has_or_never_will) {
    JobService jobs(workers(1));
    MockClock clock;
    auto sound = std::make_shared<TestSound>(soundOf(60 * 1000));
    IncrementalClip clip("mus", {sound->source()}, jobs, clock);

    auto until = clip.refill(1.8f, 1.0f, true);
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.3f, *until, 1e-4f);
    // Played at twice its rate, what the device holds lasts half as long.
    until = clip.refill(3.2f, 2.0f, true);
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.1f, *until, 1e-4f);
    EXPECT_EQ(0, clip.stats().jobs);

    EXPECT_FALSE(clip.refill(1.4f, 1.0f, true).has_value());
    EXPECT_EQ(1, clip.stats().jobs);
    // A job is in hand.
    EXPECT_FALSE(clip.refill(1.8f, 1.0f, true).has_value());

    pollUntil(clip, [&]() { return clip.pendingSeconds() > 0.0f; });
    // Enough waits to go to the device: it is the device's turn.
    EXPECT_FALSE(clip.refill(0.0f, 1.0f, true).has_value());
    clip.setPaused(true);
    takeAll(clip);
    EXPECT_FALSE(clip.refill(1.8f, 1.0f, true).has_value());
}
