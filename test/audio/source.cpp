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

#include <algorithm>
#include <chrono>
#include <random>
#include <thread>

#include <gtest/gtest.h>

#include "al.h"

#include "reone/audio/clip.h"
#include "reone/audio/feed.h"
#include "reone/audio/source.h"
#include "reone/system/jobs.h"

#include "../fixtures/allocations.h"
#include "../fixtures/audio.h"
#include "../fixtures/system.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::test;

// A clip decoded whole has sounded once it is there and lasts any time.
TEST(AudioSource, says_a_clip_decoded_whole_has_started_sounding_once_it_is_there_and_lasts_any_time) {
    EXPECT_TRUE(AudioSource(silentClip()).hasStartedSounding());
    EXPECT_FALSE(AudioSource(std::make_shared<AudioClip>()).hasStartedSounding());
}

TEST(AudioSource, puts_a_clip_in_one_buffer_only_where_its_frames_are_alike_and_come_to_no_more_than_one_holds) {
    // Three frames of ten samples of 16-bit stereo: 120 bytes.
    const SampleFormat format {2, 44100, SampleType::Int16};
    AudioClip clip;
    for (int i = 0; i < 3; ++i) {
        clip.add(AudioClip::Frame {format, ByteBuffer(40, '\0')});
    }

    EXPECT_EQ(120u, sizeInOneBuffer(clip));
    EXPECT_EQ(120u, sizeInOneBuffer(clip, 120));
    EXPECT_EQ(std::nullopt, sizeInOneBuffer(clip, 116));

    clip.add(AudioClip::Frame {SampleFormat {2, 22050, SampleType::Int16}, ByteBuffer(40, '\0')});
    EXPECT_EQ(std::nullopt, sizeInOneBuffer(clip));
}

namespace {

/** A clip of a frame for each of \p channels, which is how many it has. */
std::shared_ptr<AudioClip> clipOfFrames(const std::vector<int> &channels) {
    auto clip = std::make_shared<AudioClip>();
    for (int count : channels) {
        clip->add(AudioClip::Frame {SampleFormat {count, kSilentClipRate, SampleType::Uint8}, ByteBuffer(600)});
    }
    return clip;
}

} // namespace

// OpenAL plays no three channels, so a source cannot be made ready with them.
TEST(AudioSource, leaves_nothing_in_openal_when_it_cannot_be_made_ready) {
    TestDevice::Names made;
    TestDevice device;
    if (!TestDevice::stepsIn() || !device.open()) {
        GTEST_SKIP() << "the names OpenAL gives cannot be had here";
    }
    TestDevice::made = &made;
    const auto held = [&made] {
        // A library can protect these, and then a build that is not position
        // independent does not link their addresses.
        return std::count_if(made.sources.begin(), made.sources.end(), [](ALuint source) { return alIsSource(source); }) +
               std::count_if(made.buffers.begin(), made.buffers.end(), [](ALuint buffer) { return alIsBuffer(buffer); });
    };
    alGetError();

    // Frames that are alike go into one buffer; others are streamed, and here the second fails.
    for (const auto &channels : {std::vector<int> {3, 3}, std::vector<int> {1, 3}}) {
        made = {};
        {
            AudioSource source(clipOfFrames(channels));
            EXPECT_THROW(source.init(), std::invalid_argument);
        }
        EXPECT_FALSE(made.sources.empty() || made.buffers.empty());
        EXPECT_EQ(0, held()) << channels[0] << " channels first";
    }
    made = {};
    {
        auto pending = std::make_shared<TestPendingClip>();
        AudioSource source(pending);
        source.init();
        pending->result = clipOfFrames({3, 3});
        EXPECT_THROW(source.render(), std::invalid_argument);
    }
    EXPECT_FALSE(made.sources.empty() || made.buffers.empty());
    EXPECT_EQ(0, held()) << "a clip that came later";

    // One that plays has a source and a buffer for as long as it is kept.
    made = {};
    {
        AudioSource source(clipOfFrames({1, 1}));
        source.init();
        source.play();
        EXPECT_TRUE(source.isPlaying());
        EXPECT_EQ(2, held());
    }
    EXPECT_EQ(0, held());
    // OpenAL tells of what is let go of twice.
    EXPECT_EQ(AL_NO_ERROR, alGetError());
}

// A sound decoded as it plays, heard on a device that plays only as far as
// the test tells it to. A frame here is a step of what moves the source on,
// taken by the test, after which the device plays for the frame's length:
// the steps the source's feed takes, at moments the test chooses.

namespace {

constexpr int kRate = TestDevice::kRate;
/** A sixtieth of a second, near enough. */
constexpr int kFrame = 128;

int samplesIn(float seconds) {
    return static_cast<int>(seconds * kRate);
}

/** One worker, and room for so many jobs the game waits for beside the one running. */
JobServiceOptions oneWorker(int room) {
    JobServiceOptions options;
    options.workers = 1;
    options.maxPending[static_cast<int>(JobPriority::Demand)] = room;
    return options;
}

/**
 * The device goes on for this many samples after a source runs out before
 * it plays nothing, and fades a source it pauses, stops or goes on with over
 * kFade samples of its sound.
 */
constexpr int kTail = 1200;
constexpr int kFade = 64;

class IncrementalSource : public testing::Test {
protected:
    explicit IncrementalSource(JobServiceOptions workers = oneWorker(1024)) :
        _jobs(std::move(workers)) {
    }

    void SetUp() override {
        if (!_device.open()) {
            GTEST_SKIP() << "this OpenAL has no device a test can drive";
        }
    }

    std::shared_ptr<TestSound> sound(float seconds, std::function<void(TestSound::Script &)> more = nullptr) {
        TestSound::Script script;
        script.length = samplesIn(seconds);
        script.sampleRate = kRate;
        script.runLength = 200;
        if (more) {
            more(script);
        }
        _sound = std::make_shared<TestSound>(std::move(script));
        return _sound;
    }

    void TearDown() override {
        // A worker held in the sound is let go, or the workers never end.
        if (_sound) {
            _sound->hold(false);
        }
    }

    /** A source of the sound, asked to play. */
    AudioSource &play(const std::shared_ptr<TestSound> &sound, bool loop = false) {
        _clip = std::make_shared<IncrementalClip>("mus", std::vector<IncrementalClip::Source> {sound->source()}, _jobs, _clock);
        _source = std::make_unique<AudioSource>(_clip, feed(), 1.0f, loop);
        _source->init();
        _source->play();
        return *_source;
    }

    /** What moves the source on: nothing here, where the test does, a step at a time. */
    virtual std::shared_ptr<IncrementalFeed> feed() { return nullptr; }

    /** Moves the source on by one step, and has it see whether it has ended, as its owner's render does. */
    std::optional<float> moveOn() {
        auto until = _source->service();
        _source->render();
        return until;
    }

    void letWorkersFinish() { audio::letWorkersFinish(_jobs); }

    /** The device plays on with nothing rendered: a frame that takes this long. */
    void stall(int samples) {
        auto played = _device.play(samples);
        _played.insert(_played.end(), played.begin(), played.end());
    }

    void frame(bool workersFinish = true, int samples = kFrame, int renders = 1) {
        if (workersFinish) {
            letWorkersFinish();
        }
        for (int i = 0; i < renders; ++i) {
            moveOn();
        }
        stall(samples);
    }

    void frames(float seconds, bool workersFinish = true, int samples = kFrame, int renders = 1) {
        for (int played = 0; played < samplesIn(seconds); played += samples) {
            frame(workersFinish, samples, renders);
        }
    }

    /** Where in what the device has played the sound is first heard. */
    size_t firstSound(size_t from = 0) const {
        for (size_t i = from; i < _played.size(); ++i) {
            if (_played[i] != 0.0f) {
                return i;
            }
        }
        return _played.size();
    }

    /** Whether the device played \p count samples of the sound, from its \p first, from \p at on, the sound looping. */
    testing::AssertionResult playedSound(const TestSound &sound, size_t at, size_t first, size_t count) const {
        auto samples = sound.samples();
        if (at + count > _played.size()) {
            return testing::AssertionFailure() << "the device played " << _played.size() << " samples, fewer than " << at + count;
        }
        for (size_t i = 0; i < count; ++i) {
            float expected = TestDevice::played(samples[(first + i) % samples.size()]);
            if (std::fabs(_played[at + i] - expected) > 1e-4f) {
                return testing::AssertionFailure() << "sample " << first + i << " of the sound, " << at + i << " of what played, is " << _played[at + i] << ", not " << expected;
            }
        }
        return testing::AssertionSuccess();
    }

    /** How many samples of the sound the device played without a break from \p at on, starting with the sound's \p first. */
    size_t soundRun(const TestSound &sound, size_t at, size_t first) const {
        auto samples = sound.samples();
        size_t count = 0;
        while (at + count < _played.size() && std::fabs(_played[at + count] - TestDevice::played(samples[(first + count) % samples.size()])) <= 1e-4f) {
            ++count;
        }
        return count;
    }

    /** Where, from \p from on, the device first played \p count samples of the sound from its \p first; none if nowhere. */
    std::optional<size_t> whereSound(const TestSound &sound, size_t from, size_t first, size_t count) const {
        auto samples = sound.samples();
        for (size_t at = from; at + count <= _played.size(); ++at) {
            size_t i = 0;
            while (i < count && std::fabs(_played[at + i] - TestDevice::played(samples[(first + i) % samples.size()])) <= 1e-4f) {
                ++i;
            }
            if (i == count) {
                return at;
            }
        }
        return std::nullopt;
    }

    /**
     * Where the device went on with the sound from its \p first, for \p count
     * samples, after having run out. A device that goes on at once is still
     * fading out the last it played, so the first kFade samples are not
     * compared: this is where they would be.
     */
    std::optional<size_t> whereWentOn(const TestSound &sound, size_t from, size_t first, size_t count) const {
        auto at = whereSound(sound, from + kFade, first + kFade, count - kFade);
        return at ? std::optional<size_t>(*at - kFade) : std::nullopt;
    }

    /** Renders frames, the workers going as they will, until one waits in the sound where the sound holds it. */
    void framesUntilHeld(const TestSound &sound) {
        for (int i = 0; i < 5000 && !sound.held(); ++i) {
            frame(false);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ASSERT_TRUE(sound.held());
    }

    /** Whether the device played nothing from \p at to \p to, or to the last it has played. */
    testing::AssertionResult nothingFrom(size_t at, size_t to = std::numeric_limits<size_t>::max()) const {
        for (size_t i = at; i < std::min(to, _played.size()); ++i) {
            if (_played[i] != 0.0f) {
                return testing::AssertionFailure() << "the device played " << _played[i] << " at " << i << " of " << _played.size();
            }
        }
        return testing::AssertionSuccess();
    }

    /** Lets go of the source, and of what the device still plays of it. */
    void finish() {
        _source.reset();
        stall(2 * kFade);
        _played.clear();
    }

    TestDevice _device;
    MockClock _clock;
    std::shared_ptr<TestSound> _sound;
    JobService _jobs;
    std::shared_ptr<IncrementalClip> _clip;
    std::unique_ptr<AudioSource> _source;
    /** Everything the device has played. */
    std::vector<float> _played;
};

class IncrementalSourceWithSeveralWorkers : public IncrementalSource {
protected:
    IncrementalSourceWithSeveralWorkers() :
        IncrementalSource([]() {
            JobServiceOptions options;
            options.workers = 4;
            return options;
        }()) {
    }
};

/** Workers with room for one job the game waits for beside the one running. */
class IncrementalSourceWithLittleRoom : public IncrementalSource {
protected:
    IncrementalSourceWithLittleRoom() :
        IncrementalSource(oneWorker(1)) {
    }

    /** Holds the worker and takes the one place: the next job is turned away. */
    void takeTheRoom() {
        letWorkersFinish();
        // The job keeps the gates: it may still be at one when the test is gone.
        _held = submitJob(_jobs, {}, [started = _started, letGo = _letGo](const JobContext &) {
            started->open();
            letGo->wait();
        });
        _started->wait();
        JobRequest demand;
        demand.priority = JobPriority::Demand;
        _queued = submitJob(_jobs, demand, [](const JobContext &) {});
    }

    void giveTheRoomBack() {
        _letGo->open();
    }

    void TearDown() override {
        _letGo->open();
        IncrementalSource::TearDown();
    }

    std::shared_ptr<Gate> _started {std::make_shared<Gate>()};
    std::shared_ptr<Gate> _letGo {std::make_shared<Gate>()};
    std::shared_ptr<JobOf<void>> _held;
    std::shared_ptr<JobOf<void>> _queued;
};

} // namespace

TEST_F(IncrementalSource, plays_the_samples_the_sound_has_in_order_and_over_again_without_a_gap_when_looping) {
    auto mus = sound(0.73f);
    play(mus, true);

    frames(3.0f);

    auto start = firstSound();
    EXPECT_TRUE(playedSound(*mus, start, 0, samplesIn(2.3f)));
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSource, set_to_loop_after_its_last_was_decoded_plays_over_again_without_a_gap) {
    auto mus = sound(3.0f);
    play(mus);
    // All of it is decoded by now, a second before its end is heard.
    frames(2.0f);
    ASSERT_EQ(static_cast<size_t>(samplesIn(3.0f)), mus->decoded());
    ASSERT_TRUE(_source->isPlaying());

    _source->setLooping(true);
    frames(5.0f);

    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(6.5f)));
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSource, set_not_to_loop_ends_with_the_time_through_that_is_heard_though_the_device_holds_the_next) {
    auto mus = sound(3.0f);
    play(mus, true);
    // The device holds the end of the sound and the start of it over again.
    frames(2.0f);
    auto start = firstSound();
    ASSERT_GT(_source->deviceBytes(), start + samplesIn(3.0f) - _played.size());

    // And a frame goes by before it is next rendered.
    _source->setLooping(false);
    auto set = _played.size();
    stall(kFrame);
    frames(3.0f);

    // The device is given again what it keeps, and fades what it had into
    // it; but for that, every sample of the sound once, and then nothing.
    auto place = set - start;
    EXPECT_TRUE(playedSound(*mus, start, 0, place));
    EXPECT_TRUE(playedSound(*mus, set + kFade, place + kFade, samplesIn(3.0f) - place - kFade));
    EXPECT_TRUE(nothingFrom(start + samplesIn(3.0f) + kTail));
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSource, set_not_to_loop_after_a_frame_that_took_long_ends_with_the_time_through_the_device_has_come_to) {
    auto mus = sound(0.73f);
    play(mus, true);
    frames(1.0f);
    auto start = firstSound();

    // The device has played into a later time through than the one it was
    // on when it was last rendered.
    stall(samplesIn(1.0f));
    auto place = _played.size() - start;
    _source->setLooping(false);
    auto set = _played.size();
    frames(2.0f);

    auto ends = (place / samplesIn(0.73f) + 1) * samplesIn(0.73f);
    ASSERT_GT(place / samplesIn(0.73f), static_cast<size_t>(1));
    EXPECT_TRUE(playedSound(*mus, start, 0, place));
    EXPECT_TRUE(playedSound(*mus, set + kFade, place + kFade, ends - place - kFade));
    EXPECT_TRUE(nothingFrom(start + ends + kTail));
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSource, set_not_to_loop_while_paused_goes_on_from_its_place_to_the_end_of_that_time_through) {
    auto mus = sound(3.0f);
    play(mus, true);
    frames(2.0f);
    auto start = firstSound();
    auto place = _played.size() - start;
    _source->pause();
    frames(0.5f);

    _source->setLooping(false);
    _source->resume();
    auto wentOn = _played.size();
    frames(3.0f);

    // It is faded out where it paused and in where it went on; past that,
    // every sample to the end of the sound, and then nothing.
    size_t end = 0;
    for (size_t sample = place; sample <= place + 2 * kFade; ++sample) {
        if (playedSound(*mus, wentOn + kFade, sample, samplesIn(3.0f) - sample)) {
            end = wentOn + kFade + samplesIn(3.0f) - sample;
        }
    }
    ASSERT_NE(0u, end);
    EXPECT_TRUE(nothingFrom(end + kTail));
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSource, plays_a_sound_that_changes_format_on_in_the_new_one_once_the_device_has_played_out_the_old) {
    auto mus = sound(3.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(1.0f))}; });
    play(mus);

    frames(5.0f);

    // The first second as it is. The device takes one format at a time, so
    // the two seconds in the other come after it has run out: none lost.
    auto start = firstSound();
    EXPECT_EQ(static_cast<size_t>(samplesIn(1.0f)), soundRun(*mus, start, 0));
    auto second = whereWentOn(*mus, start + samplesIn(1.0f), samplesIn(1.0f), samplesIn(2.0f));
    ASSERT_TRUE(second.has_value());
    EXPECT_TRUE(nothingFrom(start + samplesIn(1.0f) + kTail, *second));
    EXPECT_TRUE(nothingFrom(*second + samplesIn(2.0f) + kTail));
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_EQ(1, _clip->stats().underruns);
}

TEST_F(IncrementalSource, plays_out_a_stretch_in_one_format_shorter_than_the_floor_and_goes_on_in_the_next) {
    auto mus = sound(3.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(0.2f))}; });
    play(mus);

    frames(5.0f);

    auto start = firstSound();
    EXPECT_EQ(static_cast<size_t>(samplesIn(0.2f)), soundRun(*mus, start, 0));
    auto rest = whereWentOn(*mus, start + samplesIn(0.2f), samplesIn(0.2f), samplesIn(2.8f));
    ASSERT_TRUE(rest.has_value());
    EXPECT_TRUE(nothingFrom(start + samplesIn(0.2f) + kTail, *rest));
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSource, counts_a_chunk_that_waits_for_the_device_in_another_format_as_held) {
    auto mus = sound(3.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(0.2f))}; });
    play(mus);

    // The first job's sound is taken: a fifth of a second for the device,
    // and the first chunk of the rest, which waits.
    frame();
    frame();

    EXPECT_EQ(static_cast<size_t>(samplesIn(0.2f)), _source->deviceBytes());
    EXPECT_LT(static_cast<size_t>(samplesIn(0.2f)), _clip->stats().takenBytes);
    EXPECT_EQ(_clip->stats().takenBytes, _clip->stats().deviceBytes);
}

TEST_F(IncrementalSource, plays_stretch_after_stretch_shorter_than_the_floor_each_in_its_format_and_in_order) {
    const std::vector<size_t> changes {1600, 2800, 4000};
    auto mus = sound(2.0f, [&changes](TestSound::Script &script) { script.widthChangesAt = changes; });
    play(mus);

    frames(6.0f);

    // Each stretch whole, after the one before it, with nothing of the sound between them.
    const std::vector<size_t> stretches {0, 1600, 2800, 4000, static_cast<size_t>(samplesIn(2.0f))};
    size_t from = 0;
    for (size_t i = 0; i + 1 < stretches.size(); ++i) {
        auto at = i == 0 ? whereSound(*mus, from, 0, stretches[1]) : whereWentOn(*mus, from, stretches[i], stretches[i + 1] - stretches[i]);
        ASSERT_TRUE(at.has_value()) << "the stretch from sample " << stretches[i];
        if (i > 0) {
            EXPECT_TRUE(nothingFrom(from + kTail, *at));
        }
        from = *at + stretches[i + 1] - stretches[i];
    }
    EXPECT_TRUE(nothingFrom(from + kTail));
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSource, goes_on_after_running_out_with_a_stretch_in_one_format_shorter_than_the_floor) {
    auto mus = sound(60.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(3.2f))}; });
    mus->holdAt(samplesIn(3.0f));
    play(mus);
    framesUntilHeld(*mus);
    frames(4.0f, false);
    auto start = firstSound();
    ASSERT_EQ(static_cast<size_t>(samplesIn(3.0f)), soundRun(*mus, start, 0));
    ASSERT_EQ(1, _clip->stats().underruns);

    // A fifth of a second more in the first format, and then the other.
    mus->hold(false);
    frames(3.0f);

    auto fifth = whereWentOn(*mus, start + samplesIn(3.0f), samplesIn(3.0f), samplesIn(0.2f));
    ASSERT_TRUE(fifth.has_value());
    auto rest = whereWentOn(*mus, *fifth + samplesIn(0.2f), samplesIn(3.2f), samplesIn(1.0f));
    ASSERT_TRUE(rest.has_value());
    EXPECT_TRUE(nothingFrom(*fifth + samplesIn(0.2f) + kTail, *rest));
}

// Running out is seen at the first look after it, however late that is. The
// time the sound was not heard is counted from when the device was due to run
// out, so a late look does not hide it.
TEST_F(IncrementalSource, counts_the_time_not_heard_after_running_out_from_when_the_device_was_due_to_run_out) {
    auto mus = sound(60.0f);
    mus->holdAt(samplesIn(3.0f));
    play(mus);
    // The clock keeps time with what the device has played.
    auto keepTime = [this]() { _clock.now = static_cast<uint64_t>(_played.size()) * 1000000 / kRate; };
    for (int i = 0; i < 5000 && !mus->held(); ++i) {
        keepTime();
        frame(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(mus->held());

    // The device plays out all it holds and goes on for seconds with no look.
    stall(samplesIn(5.0f));
    keepTime();
    moveOn();
    ASSERT_LE(1, _clip->stats().underruns);
    mus->hold(false);
    for (int played = 0; played < samplesIn(3.0f); played += kFrame) {
        keepTime();
        frame();
    }

    // What was counted is the time the device played nothing of the sound,
    // the five seconds' stall included: every stretch of nothing longer than
    // the device's fades, from the first sound on.
    float silent = 0.0f;
    size_t zeros = 0;
    for (size_t i = firstSound(); i <= _played.size(); ++i) {
        if (i < _played.size() && _played[i] == 0.0f) {
            ++zeros;
            continue;
        }
        if (zeros > 2 * kFade && i < _played.size()) {
            silent += zeros / static_cast<float>(kRate);
        }
        zeros = 0;
    }
    EXPECT_LT(2.0f, silent);
    EXPECT_NEAR(silent, _clip->stats().silentSeconds, kTail / static_cast<float>(kRate));
}

// A sound decoded as it plays has no length, so whether it has been heard is
// asked of its source: not until the device has started on it, and still so
// once it is stopped.
TEST_F(IncrementalSource, says_it_has_started_sounding_once_the_device_plays_it_though_it_has_no_length) {
    auto mus = sound(4.0f);
    auto &source = play(mus);
    EXPECT_FALSE(source.hasStartedSounding());

    frames(1.0f);

    EXPECT_TRUE(source.isPlaying());
    EXPECT_TRUE(source.hasStartedSounding());
    EXPECT_EQ(0.0f, source.duration());

    source.stop();
    EXPECT_TRUE(source.hasStartedSounding());
}

TEST_F(IncrementalSource, set_not_to_loop_plays_nothing_of_the_next_time_through_that_waited_for_the_device_in_another_format) {
    // The second half is in another format than the first, so the sound
    // changes format again where it starts over.
    auto mus = sound(1.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(0.5f))}; });
    play(mus, true);
    // The first half plays out, and the device is a tenth of a second into the second.
    std::optional<size_t> secondHalf;
    for (int i = 0; i < 2000 && !secondHalf; ++i) {
        frame();
        if (firstSound() < _played.size()) {
            secondHalf = whereWentOn(*mus, firstSound() + samplesIn(0.5f), samplesIn(0.5f), samplesIn(0.1f));
        }
    }
    ASSERT_TRUE(secondHalf.has_value());

    _source->setLooping(false);
    frames(3.0f);

    // The second half, and nothing of the sound's start after it.
    EXPECT_TRUE(playedSound(*mus, *secondHalf + kFade, samplesIn(0.5f) + kFade, samplesIn(0.5f) - kFade));
    EXPECT_FALSE(whereSound(*mus, *secondHalf + samplesIn(0.5f), 0, samplesIn(0.05f)).has_value());
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSource, set_not_to_loop_once_the_device_has_played_out_one_format_ends_with_the_time_through_that_waits_in_the_next) {
    // The last tenth of a second is in another format: one chunk, which
    // waits for the device while the next time through waits behind it.
    auto mus = sound(1.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(0.9f))}; });
    play(mus, true);
    while (firstSound() == _played.size()) {
        frame();
    }
    auto start = firstSound();
    frames(0.3f);
    stall(samplesIn(1.0f));

    _source->setLooping(false);
    frames(3.0f);

    auto last = whereWentOn(*mus, start + samplesIn(0.9f), samplesIn(0.9f), samplesIn(0.1f));
    ASSERT_TRUE(last.has_value());
    EXPECT_FALSE(whereSound(*mus, *last + samplesIn(0.1f), 0, samplesIn(0.05f)).has_value());
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSourceWithSeveralWorkers, plays_the_samples_the_sound_has_whichever_worker_decodes_each_part) {
    auto mus = sound(0.73f);
    play(mus, true);

    frames(3.0f);

    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(2.3f)));
    EXPECT_EQ(0, _clip->stats().underruns);
    EXPECT_GT(_clip->stats().jobs, 4);
}

TEST_F(IncrementalSource, holds_no_more_on_the_device_or_waiting_than_its_levels_however_long_the_sound) {
    auto mus = sound(600.0f);
    play(mus);

    size_t mostOnDevice = 0;
    size_t mostWaiting = 0;
    size_t mostHeld = 0;
    for (int i = 0; i < samplesIn(6.0f); i += kFrame) {
        frame();
        mostOnDevice = std::max(mostOnDevice, _source->deviceBytes());
        mostWaiting = std::max(mostWaiting, _clip->stats().pendingBytes);
        mostHeld = std::max(mostHeld, _clip->stats().heldBytes());
    }

    const float chunk = IncrementalClip::kChunkSeconds;
    // All that is held: the device's buffers, played ones not yet filled
    // again among them, and what waits.
    EXPECT_GE(mostHeld, mostOnDevice);
    EXPECT_LE(mostHeld, static_cast<size_t>(samplesIn(IncrementalClip::kDeviceSeconds + IncrementalClip::kJobSeconds + 4 * chunk)));
    EXPECT_GE(mostOnDevice, static_cast<size_t>(samplesIn(IncrementalClip::kDeviceSeconds - chunk)));
    EXPECT_LE(mostOnDevice, static_cast<size_t>(samplesIn(IncrementalClip::kDeviceSeconds + chunk)));
    EXPECT_LE(mostWaiting, static_cast<size_t>(samplesIn(IncrementalClip::kJobSeconds + chunk)));
    // Six seconds played of ten minutes: decoded that far and what is held, no further.
    EXPECT_LE(mus->decoded(), static_cast<size_t>(samplesIn(6.0f + IncrementalClip::kDeviceSeconds + IncrementalClip::kJobSeconds + 2 * chunk)));
}

TEST_F(IncrementalSource, counts_as_playing_and_is_not_heard_until_the_device_holds_the_floor) {
    // The first job comes back with a fifth of a second.
    auto mus = sound(60.0f);
    mus->giveNothingAt(samplesIn(0.2f));
    play(mus);

    frame();
    frame();
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(static_cast<size_t>(samplesIn(0.2f)), _source->deviceBytes());
    EXPECT_EQ(_played.size(), firstSound());

    // Paused and gone on with before then, it still waits for the floor.
    _source->pause();
    _source->resume();
    stall(kFrame);
    EXPECT_EQ(_played.size(), firstSound());

    // The next brings it over the floor.
    frame();
    frame();
    EXPECT_LT(firstSound(), _played.size());
    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, kFrame));
}

TEST_F(IncrementalSource, starts_on_a_sound_shorter_than_the_floor_once_it_holds_all_of_it) {
    auto mus = sound(0.2f);
    play(mus);

    frames(0.5f);

    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.2f)));
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSource, ends_only_when_the_last_sample_has_played) {
    auto mus = sound(1.2f);
    play(mus);

    // Decoded to its end long before then, and playing all the while.
    while (firstSound() + samplesIn(1.2f) > _played.size()) {
        ASSERT_TRUE(_source->isPlaying());
        ASSERT_LT(_played.size(), static_cast<size_t>(samplesIn(5.0f)));
        frame();
    }
    frame();

    EXPECT_FALSE(_source->isPlaying());
    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(1.2f)));
    EXPECT_EQ(0, _clip->stats().underruns);
    // The buffers it played from still hold what they held.
    EXPECT_GT(_clip->stats().deviceBytes, 0u);
}

TEST_F(IncrementalSource, plays_on_from_the_device_while_the_worker_is_held_runs_out_once_and_starts_again_only_at_the_floor) {
    auto mus = sound(60.0f);
    play(mus);
    frames(1.0f);
    auto start = firstSound();

    // The worker is held in the next job, before it decodes anything.
    letWorkersFinish();
    mus->hold(true);
    auto jobs = _clip->stats().jobs;
    while (_clip->stats().jobs == jobs) {
        ASSERT_LT(_played.size(), static_cast<size_t>(samplesIn(10.0f)));
        frame(false);
    }
    // The device plays by the test's count and the worker by the machine's:
    // nothing more plays until the worker has come to the job.
    while (!mus->held()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    auto decoded = mus->decoded();

    // Everything decoded before then plays, and then nothing.
    frames(4.0f, false);
    EXPECT_EQ(decoded, soundRun(*mus, start, 0));
    EXPECT_TRUE(nothingFrom(start + decoded + kTail));
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(1, _clip->stats().underruns);

    // The job comes back with a fifth of a second: under the floor, it is not started on.
    mus->giveNothingAt(decoded + samplesIn(0.2f));
    mus->hold(false);
    auto quiet = _played.size();
    frame();
    EXPECT_EQ(static_cast<size_t>(samplesIn(0.2f)), _source->deviceBytes());
    EXPECT_TRUE(nothingFrom(quiet));

    // More comes, and it goes on from the sample it stopped at.
    frames(1.0f);
    auto again = firstSound(quiet);
    EXPECT_TRUE(playedSound(*mus, again, decoded, samplesIn(0.5f)));
    EXPECT_EQ(1, _clip->stats().underruns);
}

TEST_F(IncrementalSource, plays_what_the_device_holds_through_a_frame_that_takes_long_just_after_it_starts_and_no_more) {
    auto mus = sound(60.0f);
    play(mus);
    while (firstSound() == _played.size()) {
        frame();
    }
    auto start = firstSound();
    auto held = _source->deviceBytes();

    // Three seconds with nothing rendered. What had been decoded and not
    // yet given to the device is not heard.
    stall(samplesIn(3.0f));
    EXPECT_EQ(held, soundRun(*mus, start, 0));
    EXPECT_TRUE(nothingFrom(start + held + kTail));

    frames(1.0f);
    EXPECT_EQ(1, _clip->stats().underruns);
    EXPECT_TRUE(playedSound(*mus, firstSound(start + held + kTail), held, samplesIn(0.5f)));
}

TEST_F(IncrementalSourceWithLittleRoom, turned_away_plays_on_from_the_device_and_waits_by_the_clock_only_once_the_device_is_empty) {
    auto mus = sound(60.0f);
    play(mus);
    frames(3.0f);
    auto start = firstSound();

    // No room from here: what the device holds plays out, however long
    // the clock says that took, and then nothing.
    takeTheRoom();
    _clock.now = 60000000;
    frames(3.0f, false);
    auto heard = soundRun(*mus, start, 0);
    EXPECT_GE(heard, static_cast<size_t>(samplesIn(3.0f + IncrementalClip::kRefillBelowSeconds - 0.2f)));
    EXPECT_TRUE(nothingFrom(start + heard + kTail));
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(1, _clip->stats().underruns);
    EXPECT_EQ(1u, _jobs.stats().refused);

    // Empty since a minute on the clock: it waits five seconds from then.
    _clock.now = 64999999;
    frame(false);
    EXPECT_TRUE(_source->isPlaying());
    _clock.now = 65000000;
    frame(false);
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSourceWithLittleRoom, turned_away_before_it_is_heard_ends_by_the_clock_with_nothing_played) {
    takeTheRoom();
    auto mus = sound(60.0f);
    play(mus);

    frames(1.0f, false);
    EXPECT_TRUE(_source->isPlaying());
    _clock.now = 5000000;
    frame(false);

    EXPECT_FALSE(_source->isPlaying());
    EXPECT_EQ(_played.size(), firstSound());
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSourceWithLittleRoom, turned_away_with_less_than_the_floor_on_the_device_ends_by_the_clock_and_plays_out_what_it_has) {
    auto mus = sound(60.0f);
    mus->giveNothingAt(samplesIn(0.2f));
    play(mus);
    frame(false);
    // The first job comes back with a fifth of a second, and there is no room for a second.
    takeTheRoom();
    _clock.now = 60000000;
    frames(1.0f, false);
    EXPECT_EQ(static_cast<size_t>(samplesIn(0.2f)), _source->deviceBytes());
    EXPECT_EQ(_played.size(), firstSound());

    // It is not heard, so the clock counts from when it was turned away.
    _clock.now = 64999999;
    frame(false);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(_played.size(), firstSound());
    _clock.now = 65000000;
    frames(1.0f, false);

    auto start = firstSound();
    EXPECT_TRUE(playedSound(*mus, start, 0, samplesIn(0.2f)));
    EXPECT_TRUE(nothingFrom(start + samplesIn(0.2f) + kTail));
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSourceWithLittleRoom, turned_away_after_running_out_with_less_than_the_floor_ends_by_the_clock_and_plays_out_what_it_has) {
    auto mus = sound(60.0f);
    mus->holdAt(samplesIn(3.0f));
    mus->giveNothingAt(samplesIn(3.2f));
    play(mus);
    framesUntilHeld(*mus);
    frames(4.0f, false);
    ASSERT_EQ(1, _clip->stats().underruns);

    // The held job comes back with a fifth of a second, and there is no room for another.
    mus->hold(false);
    takeTheRoom();
    _clock.now = 60000000;
    auto quiet = _played.size();
    frames(1.0f, false);
    EXPECT_EQ(static_cast<size_t>(samplesIn(0.2f)), _source->deviceBytes());
    EXPECT_TRUE(nothingFrom(quiet));

    _clock.now = 64999999;
    frame(false);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_TRUE(nothingFrom(quiet));
    _clock.now = 65000000;
    frames(1.0f, false);

    auto again = whereWentOn(*mus, quiet, samplesIn(3.0f), samplesIn(0.2f));
    ASSERT_TRUE(again.has_value());
    EXPECT_TRUE(nothingFrom(*again + samplesIn(0.2f) + kTail));
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_EQ(1, _clip->stats().underruns);
}

TEST_F(IncrementalSourceWithLittleRoom, paused_and_gone_on_with_between_two_renders_while_turned_away_before_it_is_heard_waits_its_five_seconds_from_then) {
    auto mus = sound(60.0f);
    mus->giveNothingAt(samplesIn(0.2f));
    play(mus);
    frame(false);
    takeTheRoom();
    _clock.now = 60000000;
    frames(1.0f, false);
    ASSERT_EQ(_played.size(), firstSound());

    // Ten seconds paused, with no render before it is gone on with.
    _source->pause();
    _clock.now = 70000000;
    _source->resume();
    frame(false);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(_played.size(), firstSound());

    _clock.now = 74999999;
    frame(false);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(_played.size(), firstSound());
    _clock.now = 75000000;
    frames(1.0f, false);

    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.2f)));
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSourceWithLittleRoom, paused_and_gone_on_with_between_two_renders_while_turned_away_after_running_out_waits_its_five_seconds_from_then) {
    auto mus = sound(60.0f);
    mus->holdAt(samplesIn(3.0f));
    mus->giveNothingAt(samplesIn(3.2f));
    play(mus);
    framesUntilHeld(*mus);
    frames(4.0f, false);
    ASSERT_EQ(1, _clip->stats().underruns);
    mus->hold(false);
    takeTheRoom();
    _clock.now = 60000000;
    auto quiet = _played.size();
    frames(1.0f, false);
    ASSERT_TRUE(nothingFrom(quiet));

    _source->pause();
    _clock.now = 70000000;
    _source->resume();
    frame(false);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_TRUE(nothingFrom(quiet));

    _clock.now = 74999999;
    frame(false);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_TRUE(nothingFrom(quiet));
    _clock.now = 75000000;
    frames(1.0f, false);

    EXPECT_TRUE(whereWentOn(*mus, quiet, samplesIn(3.0f), samplesIn(0.2f)).has_value());
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSourceWithLittleRoom, turned_away_goes_on_where_it_ran_out_once_the_workers_have_room) {
    auto mus = sound(60.0f);
    play(mus);
    frames(3.0f);
    auto start = firstSound();
    takeTheRoom();
    frames(4.0f, false);
    auto heard = soundRun(*mus, start, 0);
    ASSERT_EQ(1, _clip->stats().underruns);

    // Room at its priority again, and then the worker.
    _jobs.cancel(_queued);
    frame(false);
    giveTheRoomBack();
    frames(2.0f);

    auto again = firstSound(start + heard + kTail);
    EXPECT_TRUE(playedSound(*mus, again, heard, samplesIn(1.0f)));
    EXPECT_EQ(1u, _jobs.stats().refused);
    EXPECT_EQ(1, _clip->stats().underruns);
}

TEST_F(IncrementalSource, found_to_have_run_out_as_it_is_set_to_loop_counts_that_once_and_goes_on_from_where_it_ran_out) {
    auto mus = sound(60.0f);
    mus->holdAt(samplesIn(3.0f));
    play(mus);
    framesUntilHeld(*mus);
    while (firstSound() == _played.size()) {
        frame(false);
    }
    auto start = firstSound();

    // The device plays out all it holds between two renders.
    stall(samplesIn(3.0f));
    _source->setLooping(true);
    mus->hold(false);
    frames(2.0f);

    EXPECT_EQ(static_cast<size_t>(samplesIn(3.0f)), soundRun(*mus, start, 0));
    EXPECT_TRUE(whereWentOn(*mus, start + samplesIn(3.0f), samplesIn(3.0f), samplesIn(1.0f)).has_value());
    EXPECT_EQ(1, _clip->stats().underruns);
}

// The device plays on while a source is rendered. Here it plays out all it
// holds just before one of the calls the render makes of it.

class IncrementalSourceAsTheDevicePlaysOut : public IncrementalSource, public testing::WithParamInterface<TestDevice::Call> {
protected:
    /** Has the device play out what it holds, once, before the source's next call \p call of it. */
    void playOutBefore(TestDevice::Call call, int samples) {
        TestDevice::beforeCall = [this, call, samples](TestDevice::Call made) {
            if (made == call) {
                TestDevice::beforeCall = nullptr;
                stall(samples);
            }
        };
    }

    /**
     * Has the device play out what it holds, once, as the source asks its
     * state for the second time in one step: after it has given the device
     * what it would take, and kept back what comes in another format.
     */
    void playOutBeforeSecondLook(int samples) {
        auto looks = std::make_shared<int>(0);
        TestDevice::beforeCall = [this, looks, samples](TestDevice::Call made) {
            if (made == TestDevice::Call::State && ++*looks == 2) {
                // Letting go of this lets go of what it holds.
                auto *self = this;
                const int count = samples;
                TestDevice::beforeCall = nullptr;
                self->stall(count);
            }
        };
    }

    /**
     * Plays the first three seconds of the sound, held where they end, until
     * the device is 300 samples short of their end; then lets the sound go
     * on to \p holdAgainAt, or to its end, and the job decoding it finish.
     * @return where the sound is first heard
     */
    size_t playToNearTheEndOfThreeSeconds(TestSound &mus, size_t holdAgainAt = 0) {
        framesUntilHeld(mus);
        while (firstSound() == _played.size()) {
            frame(false);
        }
        const auto start = firstSound();
        const auto end = start + samplesIn(3.0f);
        while (_played.size() + 1500 < end) {
            frame(false);
        }
        stall(static_cast<int>(end - _played.size()) - 300);
        if (holdAgainAt) {
            mus.holdAt(holdAgainAt);
        } else {
            mus.hold(false);
        }
        letWorkersFinish();
        return start;
    }

    /**
     * Moves the source on only when it says it next needs it, as its feed
     * would, for \p seconds of play at most; and, if \p jobsFrom is given,
     * when a job handed over since that many were finishes, as the job
     * would wake its feed. Stops when nothing would move it on.
     */
    void playAsItSays(std::optional<float> until, float seconds, std::optional<int> jobsFrom = std::nullopt) {
        for (int played = 0; played < samplesIn(seconds);) {
            while (jobsFrom && _clip->stats().jobs != *jobsFrom) {
                jobsFrom = _clip->stats().jobs;
                letWorkersFinish();
                until = moveOn();
            }
            if (!until) {
                return;
            }
            const int samples = std::max(1, static_cast<int>(*until * kRate));
            stall(samples);
            played += samples;
            until = moveOn();
        }
    }
};

TEST_P(IncrementalSourceAsTheDevicePlaysOut, during_a_render_that_has_more_for_it_plays_that_next_and_none_of_it_twice) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no stepping in between the source's calls here";
    }
    auto mus = sound(60.0f);
    mus->holdAt(samplesIn(3.0f));
    play(mus);
    framesUntilHeld(*mus);
    while (firstSound() == _played.size()) {
        frame(false);
    }
    auto start = firstSound();
    // The device holds the three seconds decoded. It plays to 300 samples
    // short of their end, the last of that with no render, so that it has
    // buffers to give back.
    auto end = start + samplesIn(3.0f);
    while (_played.size() + 1500 < end) {
        frame(false);
    }
    stall(static_cast<int>(end - _played.size()) - 300);
    mus->hold(false);
    letWorkersFinish();

    playOutBefore(GetParam(), 300 + kTail);
    frames(2.0f);

    EXPECT_EQ(static_cast<size_t>(samplesIn(3.0f)), soundRun(*mus, start, 0));
    auto again = whereWentOn(*mus, end, samplesIn(3.0f), samplesIn(1.0f));
    ASSERT_TRUE(again.has_value());
    EXPECT_TRUE(nothingFrom(end + kTail, *again));
    EXPECT_EQ(1, _clip->stats().underruns);
}

INSTANTIATE_TEST_SUITE_P(
    BeforeTheCall,
    IncrementalSourceAsTheDevicePlaysOut,
    testing::Values(TestDevice::Call::State, TestDevice::Call::Processed, TestDevice::Call::Unqueue, TestDevice::Call::Queue),
    [](const testing::TestParamInfo<TestDevice::Call> &info) {
        switch (info.param) {
        case TestDevice::Call::State:
            return "that_asks_its_state";
        case TestDevice::Call::Processed:
            return "that_asks_what_it_has_played";
        case TestDevice::Call::Unqueue:
            return "that_takes_buffers_back";
        default:
            return "that_gives_it_a_buffer";
        }
    });

TEST_F(IncrementalSourceAsTheDevicePlaysOut, as_the_source_is_set_not_to_loop_plays_nothing_over_again) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no stepping in between the source's calls here";
    }
    // The device holds several times through the sound.
    auto mus = sound(0.73f);
    play(mus, true);
    frames(1.0f);
    letWorkersFinish();

    // It plays them all out as it is asked where it is.
    playOutBefore(TestDevice::Call::Offset, samplesIn(2.5f));
    _source->setLooping(false);
    ASSERT_FALSE(TestDevice::beforeCall);
    auto after = _played.size();
    frames(1.0f);

    EXPECT_TRUE(nothingFrom(after));
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSourceAsTheDevicePlaysOut, as_the_source_is_set_not_to_loop_having_come_to_the_next_time_through_stops_there_and_plays_nothing_over_again) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no stepping in between the source's calls here";
    }
    auto mus = sound(0.73f);
    play(mus, true);
    frames(1.0f);
    letWorkersFinish();

    // It plays on, into the next time through and not to the end of what
    // it holds, as it is asked where it is.
    playOutBefore(TestDevice::Call::Offset, samplesIn(0.8f));
    _source->setLooping(false);
    ASSERT_FALSE(TestDevice::beforeCall);
    auto after = _played.size();
    frames(1.0f);

    EXPECT_TRUE(nothingFrom(after + kFade));
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_EQ(0, _clip->stats().underruns);
}

// The device comes to the end of a stretch in one format in the step that
// keeps back what comes next in another: between its first look at the
// device and its second. What waits is given to it then, in that step, and
// not left for something else to move the sound on.

TEST_F(IncrementalSourceAsTheDevicePlaysOut, out_of_one_format_as_the_last_of_the_sound_waits_in_the_next_plays_that_last_and_ends_after_it) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no stepping in between the source's calls here";
    }
    auto mus = sound(3.05f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(3.0f))}; });
    mus->holdAt(samplesIn(3.0f));
    play(mus);
    const auto start = playToNearTheEndOfThreeSeconds(*mus);
    const auto end = start + samplesIn(3.0f);

    playOutBeforeSecondLook(300 + kTail);
    frames(2.0f);

    ASSERT_FALSE(TestDevice::beforeCall);
    EXPECT_EQ(static_cast<size_t>(samplesIn(3.0f)), soundRun(*mus, start, 0));
    auto last = whereWentOn(*mus, end, samplesIn(3.0f), samplesIn(0.05f));
    ASSERT_TRUE(last.has_value());
    EXPECT_TRUE(nothingFrom(end + kTail, *last));
    EXPECT_TRUE(nothingFrom(*last + samplesIn(0.05f) + kTail));
    EXPECT_FALSE(_source->isPlaying());
    // As when the device plays out one format before it is looked at.
    EXPECT_EQ(1, _clip->stats().underruns);
}

TEST_F(IncrementalSourceAsTheDevicePlaysOut, out_of_one_format_as_more_waits_in_the_next_and_no_job_is_to_finish_goes_on_in_that_next_at_once) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no stepping in between the source's calls here";
    }
    auto mus = sound(60.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(3.0f))}; });
    mus->holdAt(samplesIn(3.0f));
    play(mus);
    // The job after the one that brings the next format is held, so no job finishes from here on.
    const auto start = playToNearTheEndOfThreeSeconds(*mus, samplesIn(3.5f));
    const auto end = start + samplesIn(3.0f);

    playOutBeforeSecondLook(300 + kTail);
    const auto until = moveOn();

    ASSERT_FALSE(TestDevice::beforeCall);
    EXPECT_GT(_source->deviceBytes(), 0u);
    ASSERT_TRUE(until.has_value());
    playAsItSays(until, 1.0f);
    // The job it has asked for since comes, in its own time, to where the
    // sound holds it, and stays there.
    for (int i = 0; i < 5000 && !mus->held(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_TRUE(mus->held());
    EXPECT_EQ(static_cast<size_t>(samplesIn(3.0f)), soundRun(*mus, start, 0));
    EXPECT_TRUE(whereWentOn(*mus, end, samplesIn(3.0f), samplesIn(0.4f)).has_value());
}

TEST_F(IncrementalSourceAsTheDevicePlaysOut, out_of_one_format_as_the_last_of_a_time_through_waits_in_the_next_plays_it_and_goes_on_with_the_next_time_through) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no stepping in between the source's calls here";
    }
    auto mus = sound(3.05f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(3.0f))}; });
    mus->holdAt(samplesIn(3.0f));
    play(mus, true);
    const auto start = playToNearTheEndOfThreeSeconds(*mus);
    const auto end = start + samplesIn(3.0f);
    const auto jobs = _clip->stats().jobs;

    playOutBeforeSecondLook(300 + kTail);
    const auto until = moveOn();

    ASSERT_FALSE(TestDevice::beforeCall);
    ASSERT_TRUE(until.has_value());
    playAsItSays(until, 2.0f, jobs);
    auto last = whereWentOn(*mus, end, samplesIn(3.0f), samplesIn(0.05f));
    ASSERT_TRUE(last.has_value());
    // The next time through starts in the first format again, once the device has played that out.
    EXPECT_TRUE(whereWentOn(*mus, *last + samplesIn(0.05f), 0, samplesIn(0.5f)).has_value());
    EXPECT_TRUE(_source->isPlaying());
}

TEST_F(IncrementalSource, paused_before_it_is_heard_is_not_started_until_it_is_gone_on_with) {
    auto mus = sound(60.0f);
    play(mus);
    _source->pause();
    frames(2.0f);
    EXPECT_EQ(_played.size(), firstSound());
    EXPECT_TRUE(_source->isPlaying());

    _source->resume();
    frames(1.0f);

    EXPECT_LT(firstSound(), _played.size());
    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.5f)));
}

TEST_F(IncrementalSource, paused_before_its_first_render_has_nothing_decoded_until_it_is_gone_on_with) {
    auto mus = sound(60.0f);
    play(mus);
    _source->pause();
    frames(2.0f);
    EXPECT_EQ(0, _clip->stats().jobs);

    _source->resume();
    frames(1.0f);

    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.5f)));
}

TEST_F(IncrementalSource, paused_and_then_played_is_decoded_and_heard_as_one_gone_on_with_is) {
    auto mus = sound(60.0f);
    play(mus);
    _source->pause();
    frames(0.5f);

    _source->play();
    frames(1.0f);

    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.5f)));
}

TEST_F(IncrementalSource, paused_part_way_through_and_then_played_goes_on_from_its_place) {
    auto mus = sound(60.0f);
    play(mus);
    frames(1.0f);
    auto start = firstSound();

    _source->pause();
    auto paused = _played.size();
    frames(1.0f);
    EXPECT_TRUE(nothingFrom(paused + kFade));

    _source->play();
    auto played = _played.size();
    frames(1.0f);

    // Once it has faded in, the sound goes on from a sample no further on
    // than the two fades.
    size_t wentOnFrom = 0;
    for (size_t sample = paused - start; sample <= paused - start + 2 * kFade; ++sample) {
        if (playedSound(*mus, played + kFade, sample, samplesIn(0.9f))) {
            wentOnFrom = sample;
        }
    }
    EXPECT_NE(0u, wentOnFrom);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSource, paused_while_its_first_job_decodes_takes_what_that_job_decodes_and_has_no_more_decoded) {
    auto mus = sound(60.0f);
    mus->holdAt(samplesIn(0.2f));
    play(mus);
    framesUntilHeld(*mus);

    _source->pause();
    mus->hold(false);
    frames(2.0f);
    EXPECT_EQ(1, _clip->stats().jobs);
    EXPECT_EQ(static_cast<size_t>(samplesIn(IncrementalClip::kJobSeconds)), _source->deviceBytes());
    EXPECT_EQ(_played.size(), firstSound());

    _source->resume();
    frames(1.0f);

    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.9f)));
    EXPECT_LT(1, _clip->stats().jobs);
}

TEST_F(IncrementalSource, paused_after_running_out_has_no_more_decoded_and_goes_on_from_where_it_ran_out) {
    auto mus = sound(60.0f);
    mus->holdAt(samplesIn(3.0f));
    play(mus);
    framesUntilHeld(*mus);
    frames(4.0f, false);
    auto start = firstSound();
    ASSERT_EQ(1, _clip->stats().underruns);
    auto jobs = _clip->stats().jobs;

    // The job that was held decodes its half second, and that is all.
    _source->pause();
    mus->hold(false);
    auto quiet = _played.size();
    frames(2.0f);
    EXPECT_EQ(jobs, _clip->stats().jobs);
    EXPECT_EQ(static_cast<size_t>(samplesIn(3.0f + IncrementalClip::kJobSeconds)), mus->decoded());
    EXPECT_TRUE(nothingFrom(quiet));

    _source->resume();
    frames(1.0f);

    auto again = whereWentOn(*mus, quiet, samplesIn(3.0f), samplesIn(0.9f));
    ASSERT_TRUE(again.has_value());
    EXPECT_TRUE(nothingFrom(start + samplesIn(3.0f) + kTail, *again));
    EXPECT_EQ(1, _clip->stats().underruns);
}

TEST_F(IncrementalSourceWithLittleRoom, paused_while_turned_away_is_not_handed_over_again_nor_given_up_until_it_is_gone_on_with) {
    auto mus = sound(60.0f);
    play(mus);
    frames(3.0f);
    auto start = firstSound();
    takeTheRoom();
    while (_jobs.stats().refused == 0) {
        ASSERT_LT(_played.size(), static_cast<size_t>(samplesIn(10.0f)));
        frame(false);
    }
    auto jobs = _clip->stats().jobs;

    // Paused, with room again and a minute gone by on the clock.
    _source->pause();
    auto paused = _played.size();
    giveTheRoomBack();
    _clock.now = 60000000;
    frames(1.0f);
    EXPECT_EQ(jobs, _clip->stats().jobs);
    EXPECT_TRUE(_source->isPlaying());

    _source->resume();
    auto resumed = _played.size();
    frames(4.0f);

    EXPECT_LT(jobs, _clip->stats().jobs);
    EXPECT_TRUE(_source->isPlaying());
    EXPECT_EQ(0, _clip->stats().underruns);
    // It goes on from where it was, no further on than the two fades.
    EXPECT_TRUE(whereSound(*mus, resumed + kFade, paused - start, samplesIn(3.5f)).has_value() || whereSound(*mus, resumed, paused - start + kFade, samplesIn(3.5f)).has_value());
}

TEST_F(IncrementalSource, holds_its_place_while_paused_decodes_no_further_and_goes_on_from_it) {
    auto mus = sound(60.0f);
    play(mus);
    frames(1.0f);
    auto start = firstSound();

    // The device fades it out over the next of its samples.
    // And nothing more is decoded than the job under way was decoding.
    _source->pause();
    auto paused = _played.size();
    letWorkersFinish();
    auto decoded = mus->decoded();
    frames(3.0f);
    EXPECT_TRUE(nothingFrom(paused + kFade));
    EXPECT_EQ(decoded, mus->decoded());
    EXPECT_TRUE(_source->isPlaying());

    // And fades it in from where it left off: once it has, the sound goes
    // on from a sample no further on than the two fades.
    _source->resume();
    auto resumed = _played.size();
    frames(1.0f);
    size_t wentOnFrom = 0;
    for (size_t sample = paused - start; sample <= paused - start + 2 * kFade; ++sample) {
        if (playedSound(*mus, resumed + kFade, sample, samplesIn(0.9f))) {
            wentOnFrom = sample;
        }
    }
    EXPECT_NE(0u, wentOnFrom);
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSource, stopped_closes_the_sound_and_plays_no_more_of_it) {
    auto mus = sound(60.0f);
    play(mus);
    frames(1.0f);

    _source->stop();
    auto stopped = _played.size();
    frames(1.0f);

    EXPECT_FALSE(_source->isPlaying());
    EXPECT_TRUE(_clip->ended());
    EXPECT_EQ(0u, _clip->stats().pendingBytes);
    EXPECT_EQ(0, _clip->stats().underruns);
    EXPECT_TRUE(nothingFrom(stopped + kFade));
    // Its buffers are the device's until the source is gone.
    EXPECT_GT(_clip->stats().heldBytes(), 0u);
    _source.reset();
    EXPECT_EQ(0u, _clip->stats().heldBytes());
}

TEST_F(IncrementalSource, keeps_more_samples_on_the_device_for_a_sound_played_at_a_higher_pitch) {
    auto mus = sound(60.0f);
    play(mus);
    _source->setPitch(1.5f);

    size_t mostOnDevice = 0;
    for (int i = 0; i < samplesIn(4.0f); i += kFrame) {
        frame();
        mostOnDevice = std::max(mostOnDevice, _source->deviceBytes());
    }

    // Two seconds of play are three of samples.
    const float chunk = IncrementalClip::kChunkSeconds;
    EXPECT_GE(mostOnDevice, static_cast<size_t>(samplesIn(1.5f * IncrementalClip::kDeviceSeconds - chunk)));
    EXPECT_LE(mostOnDevice, static_cast<size_t>(samplesIn(1.5f * IncrementalClip::kDeviceSeconds + chunk)));
    EXPECT_EQ(0, _clip->stats().underruns);
}

TEST_F(IncrementalSource, plays_the_same_however_often_it_is_rendered) {
    auto mus = sound(0.9f);

    // A render a frame; a render every other frame; five renders a frame.
    play(mus, true);
    frames(4.0f);
    auto each = std::vector<float>(_played.begin() + firstSound(), _played.end());
    auto jobsEach = _clip->stats().jobs;

    finish();
    play(mus, true);
    frames(4.0f, true, 2 * kFrame);
    auto everyOther = std::vector<float>(_played.begin() + firstSound(), _played.end());

    finish();
    play(mus, true);
    frames(4.0f, true, kFrame, 5);
    auto five = std::vector<float>(_played.begin() + firstSound(), _played.end());

    auto count = samplesIn(3.0f);
    ASSERT_GE(each.size(), static_cast<size_t>(count));
    ASSERT_GE(everyOther.size(), static_cast<size_t>(count));
    ASSERT_GE(five.size(), static_cast<size_t>(count));
    each.resize(count);
    everyOther.resize(count);
    five.resize(count);
    EXPECT_EQ(each, everyOther);
    EXPECT_EQ(each, five);
    // Rendering more often decodes no more.
    EXPECT_EQ(jobsEach, _clip->stats().jobs);
}

// When a sound next needs moving on. Whoever moves it on waits that long, so
// what is said here is what keeps the device in sound.

namespace {

/** A sound whose runs each last a second, so that each is a buffer of the device's: what a sound at a low rate gives. */
constexpr float kLongRun = 1.0f;

class IncrementalSourceInLongBuffers : public IncrementalSource {
protected:
    std::shared_ptr<TestSound> longRuns(float seconds) {
        return sound(seconds, [](TestSound::Script &script) { script.runLength = samplesIn(kLongRun); });
    }

    /** Moves the source on, the workers finishing between, until the device holds \p buffers of its buffers. */
    void serviceUntilDeviceHolds(size_t buffers) {
        for (int i = 0; i < 20 && _source->deviceBytes() < buffers * samplesIn(kLongRun); ++i) {
            letWorkersFinish();
            _source->service();
        }
        ASSERT_EQ(buffers * samplesIn(kLongRun), _source->deviceBytes());
    }
};

} // namespace

TEST_F(IncrementalSourceInLongBuffers, asks_for_more_by_what_the_device_has_yet_to_play_and_says_when_it_next_needs_moving_on) {
    auto mus = longRuns(30.0f);
    play(mus);
    serviceUntilDeviceHolds(2);
    ASSERT_EQ(2, _clip->stats().jobs);

    // Of the two seconds it holds, the device has a second and six tenths to play.
    stall(samplesIn(0.4f));
    auto until = _source->service();

    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.1f, *until, 0.01f);
    EXPECT_EQ(2, _clip->stats().jobs);

    // It still holds both buffers when it has less than the level to play.
    stall(samplesIn(0.15f));
    until = _source->service();

    EXPECT_EQ(3, _clip->stats().jobs);
    EXPECT_EQ(static_cast<size_t>(2 * samplesIn(kLongRun)), _source->deviceBytes());
    // With a job in hand, it is the end of what the device holds.
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(1.45f, *until, 0.01f);

    // The device has room for what the job decoded, though it holds two
    // buffers already: it is well into the first of them.
    letWorkersFinish();
    until = _source->service();

    EXPECT_FLOAT_EQ(0.0f, _clip->pendingSeconds());
    EXPECT_EQ(static_cast<size_t>(3 * samplesIn(kLongRun)), _source->deviceBytes());
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.95f, *until, 0.01f);
}

TEST_F(IncrementalSourceInLongBuffers, says_when_the_device_comes_to_the_end_of_a_sound_with_no_more_to_come) {
    auto mus = longRuns(1.3f);
    play(mus);
    for (int i = 0; i < 20 && !_clip->ended(); ++i) {
        letWorkersFinish();
        _source->service();
    }
    ASSERT_TRUE(_clip->ended());

    // On its first buffer, with the short last one to follow.
    stall(samplesIn(0.9f));
    auto until = _source->service();
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.4f, *until, 0.01f);

    // A little before its end.
    stall(samplesIn(0.37f));
    until = _source->service();
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.03f, *until, 0.01f);
    EXPECT_TRUE(_source->isPlaying());

    stall(samplesIn(0.03f) + kTail);
    until = moveOn();
    EXPECT_FALSE(until.has_value());
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(IncrementalSourceInLongBuffers, says_sooner_for_a_sound_played_faster_and_asks_for_more_at_once_when_it_is_made_to) {
    auto mus = longRuns(30.0f);
    play(mus);
    serviceUntilDeviceHolds(2);
    stall(samplesIn(0.4f));
    auto until = _source->service();
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.1f, *until, 0.01f);
    ASSERT_EQ(2, _clip->stats().jobs);

    // At twice the rate the second and six tenths are eight tenths of play.
    _source->setPitch(2.0f);
    until = _source->service();

    EXPECT_EQ(3, _clip->stats().jobs);
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.8f, *until, 0.01f);

    // At half the rate they are three seconds and two tenths.
    letWorkersFinish();
    _source->setPitch(0.5f);
    until = _source->service();
    ASSERT_TRUE(until.has_value());
    // The third buffer waits for room, which comes when the device has two seconds left to play.
    EXPECT_FLOAT_EQ(kLongRun, _clip->pendingSeconds());
    EXPECT_NEAR(1.2f, *until, 0.02f);
}

TEST_F(IncrementalSource, says_the_end_of_what_the_device_holds_while_the_sound_waits_to_go_on_in_another_format) {
    auto mus = sound(3.0f, [](TestSound::Script &script) { script.widthChangesAt = {static_cast<size_t>(samplesIn(1.0f))}; });
    play(mus);
    for (int i = 0; i < 20 && _source->deviceBytes() < static_cast<size_t>(samplesIn(1.0f)); ++i) {
        letWorkersFinish();
        _source->service();
    }
    letWorkersFinish();
    _source->service();
    ASSERT_EQ(static_cast<size_t>(samplesIn(1.0f)), _source->deviceBytes());

    stall(samplesIn(0.3f));
    letWorkersFinish();
    auto until = _source->service();

    // Not the end of each buffer on the way: nothing can be given to the device until it has played them all.
    ASSERT_TRUE(until.has_value());
    EXPECT_NEAR(0.7f, *until, 0.01f);
}

TEST_F(IncrementalSource, says_there_is_nothing_to_be_in_time_for_while_it_waits_to_start_is_paused_or_is_stopped) {
    auto mus = sound(30.0f);
    mus->hold(true);
    play(mus);

    // Its first job is in hand: it is moved on when that has finished.
    EXPECT_FALSE(_source->service().has_value());
    while (!mus->held()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_FALSE(_source->service().has_value());

    mus->hold(false);
    while (firstSound() == _played.size()) {
        frame();
    }
    EXPECT_TRUE(_source->service().has_value());

    _source->pause();
    letWorkersFinish();
    _source->service();
    EXPECT_FALSE(_source->service().has_value());

    _source->resume();
    EXPECT_TRUE(_source->service().has_value());

    _source->stop();
    EXPECT_FALSE(_source->service().has_value());
}

TEST_F(IncrementalSourceWithLittleRoom, turned_away_says_to_be_moved_on_again_soon_and_not_while_it_is_paused) {
    auto mus = sound(30.0f);
    takeTheRoom();
    play(mus);

    auto until = _source->service();
    ASSERT_TRUE(until.has_value());
    EXPECT_FLOAT_EQ(0.05f, *until);

    _source->pause();
    EXPECT_FALSE(_source->service().has_value());

    _source->resume();
    until = _source->service();
    ASSERT_TRUE(until.has_value());
    EXPECT_FLOAT_EQ(0.05f, *until);
}

// Whoever moves a sound on waits as long as it says and for a job of its
// to finish, and for nothing else. Here the test does exactly that, by the
// device's count: if what the sound says were ever too late, it would run
// out.
class IncrementalSourceMovedOnWhenItSays : public IncrementalSourceInLongBuffers,
                                           public testing::WithParamInterface<std::tuple<float, float>> {
};

TEST_P(IncrementalSourceMovedOnWhenItSays, plays_without_a_break) {
    const float run = std::get<0>(GetParam());
    const float pitch = std::get<1>(GetParam());
    auto mus = sound(600.0f, [&](TestSound::Script &script) { script.runLength = samplesIn(run); });
    play(mus);
    _source->setPitch(pitch);

    int looks = 0;
    while (_played.size() < static_cast<size_t>(samplesIn(20.0f))) {
        auto jobs = _clip->stats().jobs;
        auto until = _source->service();
        ++looks;
        // A job was handed over: its finishing is the next thing it is moved on for.
        while (_clip->stats().jobs != jobs) {
            jobs = _clip->stats().jobs;
            letWorkersFinish();
            until = _source->service();
            ++looks;
        }
        ASSERT_TRUE(until.has_value());
        // The device's count of the time said, at the rate it plays the sound at.
        stall(std::max(1, static_cast<int>(*until * kRate)));
    }

    EXPECT_EQ(0, _clip->stats().underruns);
    if (pitch == 1.0f) {
        const auto start = firstSound();
        EXPECT_TRUE(playedSound(*mus, start, 0, _played.size() - start));
    }
    // And it is not looked at more often than its refills and buffers call for.
    EXPECT_LE(looks, static_cast<int>(20.0f * pitch / std::min(run, IncrementalClip::kJobSeconds) * 6));
}

INSTANTIATE_TEST_SUITE_P(RunsAndRates, IncrementalSourceMovedOnWhenItSays,
                         testing::Combine(testing::Values(0.025f, 0.3f, 1.0f, 1.486f), testing::Values(1.0f, 2.0f, 0.5f)));

TEST_F(IncrementalSource, ends_a_sound_the_device_does_not_start_after_a_few_tries_and_decodes_no_more_for_it) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no test steps in between a source and the device here";
    }
    auto mus = sound(600.0f);
    TestDevice::startsNothing = true;
    play(mus);

    frames(1.0f);

    EXPECT_FALSE(_source->isPlaying());
    EXPECT_TRUE(_clip->ended());
    // No more than fills the device once.
    EXPECT_LE(_clip->stats().jobs, 4);
    EXPECT_EQ(0, _clip->stats().underruns);
    EXPECT_TRUE(nothingFrom(0));
    const auto decoded = mus->decoded();
    frames(1.0f);
    EXPECT_EQ(decoded, mus->decoded());
}

TEST_F(IncrementalSource, started_once_the_device_plays_again_goes_on_as_if_it_had_not_failed) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no test steps in between a source and the device here";
    }
    auto mus = sound(600.0f);
    TestDevice::startsNothing = true;
    play(mus);
    // Two tries, one short of giving the sound up.
    for (int i = 0; i < 20 && _source->deviceBytes() < static_cast<size_t>(samplesIn(0.5f)); ++i) {
        frame();
    }
    frame();

    TestDevice::startsNothing = false;
    frames(1.0f);

    EXPECT_TRUE(_source->isPlaying());
    auto start = firstSound();
    ASSERT_LT(start, _played.size());
    EXPECT_TRUE(playedSound(*mus, start, 0, _played.size() - start));
}

// A source its feed moves on. Once it is played the test does nothing but
// let the device play by the clock: it takes no step, wakes nothing and
// asks nothing of the source that could move it on. Whatever keeps the
// device in sound here is what keeps it in sound in the engine.

namespace {

class FedIncrementalSource : public IncrementalSource {
protected:
    using IncrementalSource::IncrementalSource;

    std::shared_ptr<IncrementalFeed> feed() override { return _feed; }

    /**
     * Has the device play for \p seconds as a clock goes, and calls
     * \p eachTime after each stretch. A test thread that was held up does
     * not have the device make that up: no device plays faster than the
     * clock its feed goes by.
     */
    void playByTheClock(float seconds, const std::function<void()> &eachTime = nullptr) {
        using Clock = std::chrono::steady_clock;
        const int most = samplesIn(0.02f);
        auto last = Clock::now();
        for (int played = 0; played < samplesIn(seconds);) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            const auto now = Clock::now();
            int due = static_cast<int>(std::chrono::duration<float>(now - last).count() * kRate);
            last = now;
            due = std::min({due, most, samplesIn(seconds) - played});
            if (due > 0) {
                stall(due);
                played += due;
                if (eachTime) {
                    eachTime();
                }
            }
        }
    }

    /** Plays by the clock until \p reached says so, for ten seconds at most. */
    testing::AssertionResult playUntil(const std::function<bool()> &reached) {
        for (int i = 0; i < 500; ++i) {
            if (reached()) {
                return testing::AssertionSuccess();
            }
            playByTheClock(0.02f);
        }
        return testing::AssertionFailure() << "not reached in ten seconds of play";
    }

    bool heard() const { return firstSound() < _played.size(); }

    std::shared_ptr<IncrementalFeed> _feed {std::make_shared<IncrementalFeed>()};
};

class FedIncrementalSourceWithLittleRoom : public FedIncrementalSource {
protected:
    FedIncrementalSourceWithLittleRoom() :
        FedIncrementalSource(oneWorker(1)) {
    }

    void TearDown() override {
        _letGo->open();
        FedIncrementalSource::TearDown();
    }

    std::shared_ptr<Gate> _started {std::make_shared<Gate>()};
    std::shared_ptr<Gate> _letGo {std::make_shared<Gate>()};
};

} // namespace

// A source whose feed fails to take it, its thread not started or its list
// not grown, is let go of as one never fed. The feed must not have kept it,
// and takes the next one as ever.
TEST_F(FedIncrementalSource, is_not_kept_by_a_feed_that_could_not_take_it) {
    size_t before = 0;
    for (bool taken = false; !taken; ++before) {
        ASSERT_LT(before, 100u);
        auto mus = sound(1.0f);
        auto clip = std::make_shared<IncrementalClip>("mus", std::vector<IncrementalClip::Source> {mus->source()}, _jobs, _clock);
        AudioSource source(clip, nullptr, 1.0f, false);
        allocationsBeforeFailure = before;
        try {
            taken = _feed->add(source);
        } catch (const std::bad_alloc &) {
        }
        allocationsBeforeFailure.reset();
        const auto kept = _feed->sources();
        _feed->remove(source);
        ASSERT_EQ(taken ? 1u : 0u, kept) << before;
    }
    // At the least the thread's start and the list each failed once.
    EXPECT_GT(before, 2u);

    play(sound(600.0f));
    EXPECT_TRUE(playUntil([this]() { return heard(); }));
}

TEST_F(FedIncrementalSource, plays_on_in_order_refill_after_refill_with_nothing_but_its_feed_to_move_it_on) {
    auto mus = sound(600.0f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));
    const auto before = _source->incrementalStats();

    // What the device holds is asked, which moves nothing on.
    size_t least = std::numeric_limits<size_t>::max();
    playByTheClock(3.0f, [&]() { least = std::min(least, _source->deviceBytes()); });

    const auto after = _source->incrementalStats();
    const auto start = firstSound();
    ASSERT_GE(_played.size() - start, static_cast<size_t>(samplesIn(3.0f)));
    EXPECT_TRUE(playedSound(*mus, start, 0, _played.size() - start));
    EXPECT_EQ(0, after.underruns);
    // Each of several refills was asked for when it was due and taken when it was done.
    EXPECT_GE(after.jobs - before.jobs, 4);
    EXPECT_GE(least, static_cast<size_t>(samplesIn(0.75f)));
    EXPECT_TRUE(_source->isPlaying());
}

TEST_F(FedIncrementalSource, runs_out_while_its_worker_is_held_and_goes_on_from_there_by_itself_when_the_worker_is_let_go) {
    auto mus = sound(600.0f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));

    mus->hold(true);
    ASSERT_TRUE(playUntil([this]() { return _source->incrementalStats().underruns == 1; }));
    const auto start = firstSound();
    const auto ranOutAt = soundRun(*mus, start, 0);
    playByTheClock(0.3f);
    mus->hold(false);
    playByTheClock(1.5f);

    EXPECT_EQ(1, _source->incrementalStats().underruns);
    EXPECT_TRUE(whereWentOn(*mus, start + ranOutAt, ranOutAt, samplesIn(0.5f)).has_value());
    EXPECT_TRUE(_source->isPlaying());
}

TEST_F(FedIncrementalSourceWithLittleRoom, turned_away_is_handed_over_again_by_itself_once_the_workers_have_room) {
    auto mus = sound(600.0f);
    letWorkersFinish();
    auto held = submitJob(_jobs, {}, [started = _started, letGo = _letGo](const JobContext &) {
        started->open();
        letGo->wait();
    });
    _started->wait();
    JobRequest demand;
    demand.priority = JobPriority::Demand;
    auto queued = submitJob(_jobs, demand, [](const JobContext &) {});
    play(mus);

    const auto passes = _feed->passes();
    playByTheClock(0.3f);
    ASSERT_FALSE(heard());
    ASSERT_GE(_jobs.stats().refused, 1u);
    // It asks again every twentieth of a second, not without a pause.
    EXPECT_LE(_feed->passes() - passes, 12u);
    EXPECT_GE(_feed->passes() - passes, 3u);

    _letGo->open();

    EXPECT_TRUE(playUntil([this]() { return heard(); }));
    const auto start = firstSound();
    playByTheClock(0.5f);
    EXPECT_TRUE(playedSound(*mus, start, 0, _played.size() - start));
}

TEST_F(FedIncrementalSource, plays_a_sound_to_its_last_sample_once_and_counts_as_playing_until_its_owner_renders) {
    auto mus = sound(1.2f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));

    playByTheClock(2.0f);

    const auto start = firstSound();
    EXPECT_TRUE(playedSound(*mus, start, 0, samplesIn(1.2f)));
    EXPECT_TRUE(nothingFrom(start + samplesIn(1.2f) + kTail));
    // Its owner has not looked.
    EXPECT_TRUE(_source->isPlaying());
    _source->render();
    EXPECT_FALSE(_source->isPlaying());
}

TEST_F(FedIncrementalSource, is_not_looked_at_while_it_is_paused_or_stopped_or_there_is_none) {
    EXPECT_EQ(0u, _feed->passes());

    auto mus = sound(600.0f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));

    // Paused, it is looked at once more, and when a job it had in hand has finished, and then left.
    _source->pause();
    letWorkersFinish();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    auto passes = _feed->passes();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(passes, _feed->passes());

    _source->resume();
    playByTheClock(0.3f);
    EXPECT_GT(_feed->passes(), passes);

    _source->stop();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    passes = _feed->passes();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(passes, _feed->passes());
}

TEST_F(FedIncrementalSource, keeps_two_sounds_in_sound_each_by_its_own_levels_one_of_them_begun_while_the_feed_slept) {
    auto mus = sound(600.0f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));
    // The feed sleeps until the first sound's next refill is due.
    auto otherSound = std::make_shared<TestSound>([]() {
        TestSound::Script script;
        script.length = samplesIn(600.0f);
        script.sampleRate = kRate;
        script.runLength = 200;
        return script;
    }());
    auto otherClip = std::make_shared<IncrementalClip>("amb", std::vector<IncrementalClip::Source> {otherSound->source()}, _jobs, _clock);
    auto other = std::make_unique<AudioSource>(otherClip, _feed, 1.0f, true);
    other->init();
    // Twice as fast: it comes due twice as often.
    other->setPitch(2.0f);
    other->play();

    size_t least = std::numeric_limits<size_t>::max();
    size_t otherLeast = std::numeric_limits<size_t>::max();
    playByTheClock(0.5f);
    playByTheClock(2.5f, [&]() {
        least = std::min(least, _source->deviceBytes());
        otherLeast = std::min(otherLeast, other->deviceBytes());
    });

    EXPECT_EQ(0, _source->incrementalStats().underruns);
    EXPECT_EQ(0, other->incrementalStats().underruns);
    EXPECT_GE(least, static_cast<size_t>(samplesIn(0.75f)));
    EXPECT_GE(otherLeast, static_cast<size_t>(samplesIn(1.5f)));
    EXPECT_GE(other->incrementalStats().jobs, 6);
    other.reset();
}

TEST_F(FedIncrementalSource, lives_through_being_played_paused_changed_stopped_and_let_go_at_any_moment) {
    std::mt19937 random(7);
    for (int life = 0; life < 60; ++life) {
        auto mus = sound(600.0f, [&](TestSound::Script &script) {
            if (random() % 5 == 0) {
                script.failsAt = samplesIn(0.3f);
            }
        });
        play(mus, random() % 2 == 0);
        const int changes = static_cast<int>(random() % 8);
        for (int change = 0; change < changes; ++change) {
            switch (random() % 8) {
            case 0:
                _source->pause();
                break;
            case 1:
                _source->resume();
                break;
            case 2:
                _source->setLooping(random() % 2 == 0);
                break;
            case 3:
                _source->setPitch(0.5f + (random() % 4) * 0.5f);
                break;
            case 4:
                _source->stop();
                break;
            case 5:
                _source->play();
                break;
            case 6:
                _source->render();
                break;
            default:
                mus->hold(random() % 2 == 0);
                break;
            }
            stall(static_cast<int>(random() % 400));
            if (random() % 3 == 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(random() % 2000));
            }
        }
        // Let go with a job decoding, waiting or finished, as it falls.
        mus->hold(false);
        _source.reset();
        _clip.reset();
    }
    SUCCEED();
}

TEST_F(FedIncrementalSource, is_let_go_safely_after_the_workers_have_shut_down_as_the_engine_ends) {
    auto mus = sound(600.0f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));
    mus->hold(true);
    ASSERT_TRUE(playUntil([&]() { return mus->held(); }));

    // The workers go first, with a job of the sound's running and the feed waiting on the device.
    std::thread shutdown([this]() { _jobs.shutdown(); });
    while (_jobs.stats().accepting) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    mus->hold(false);
    shutdown.join();

    // The sound ends by itself: there is nothing to decode it.
    ASSERT_TRUE(playUntil([this]() {
        _source->render();
        return !_source->isPlaying();
    }));
    _source.reset();
    _feed.reset();
}

// Played faster or slower, the device makes new samples of the sound, so
// what it plays is not the sound's own samples. It is held against the same
// sound given to the device whole and played at the same rate.
TEST_F(FedIncrementalSource, played_faster_and_slower_is_heard_as_the_same_sound_given_to_the_device_whole_is) {
    for (float pitch : {2.0f, 0.5f}) {
        SCOPED_TRACE(pitch);
        auto mus = sound(600.0f);
        _clip = std::make_shared<IncrementalClip>("mus", std::vector<IncrementalClip::Source> {mus->source()}, _jobs, _clock);
        _source = std::make_unique<AudioSource>(_clip, _feed, 1.0f, false);
        _source->init();
        _source->setPitch(pitch);
        _source->play();
        ASSERT_TRUE(playUntil([this]() { return heard(); }));
        playByTheClock(2.0f);
        EXPECT_EQ(0, _source->incrementalStats().underruns);
        EXPECT_GE(_source->incrementalStats().jobs, pitch > 1.0f ? 6 : 2);
        std::vector<float> fed(_played.begin() + firstSound(), _played.end());
        finish();

        auto whole = std::make_shared<AudioClip>();
        AudioClip::Frame all;
        all.format = SampleFormat {1, kRate, SampleType::Uint8};
        // As much of it as was heard, and what the device looks ahead at.
        all.samples = mus->samples();
        all.samples.resize(static_cast<size_t>(fed.size() * pitch) + samplesIn(1.0f));
        whole->add(std::move(all));
        AudioSource reference(whole, 1.0f, false);
        reference.init();
        reference.setPitch(pitch);
        reference.play();
        stall(static_cast<int>(fed.size()));
        std::vector<float> expected(_played.begin() + firstSound(), _played.end());
        reference.stop();
        stall(2 * kFade);
        _played.clear();

        const size_t compared = std::min(fed.size(), expected.size());
        ASSERT_GE(compared, static_cast<size_t>(samplesIn(1.9f)));
        size_t differ = 0;
        for (size_t i = 0; i < compared; ++i) {
            if (std::fabs(fed[i] - expected[i]) > 1e-4f) {
                ++differ;
            }
        }
        EXPECT_EQ(0u, differ) << "of " << compared;
    }
}

TEST_F(FedIncrementalSourceWithLittleRoom, turned_away_before_it_is_heard_ends_five_seconds_on_by_the_clock_not_counting_the_time_it_was_paused) {
    auto mus = sound(600.0f);
    letWorkersFinish();
    auto held = submitJob(_jobs, {}, [started = _started, letGo = _letGo](const JobContext &) {
        started->open();
        letGo->wait();
    });
    _started->wait();
    JobRequest demand;
    demand.priority = JobPriority::Demand;
    auto queued = submitJob(_jobs, demand, [](const JobContext &) {});
    _clock.now = 60000000;
    play(mus);
    const auto lookedAt = [this]() {
        const auto passes = _feed->passes();
        for (int i = 0; i < 2000 && _feed->passes() < passes + 2; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        _source->render();
    };
    lookedAt();
    ASSERT_GE(_jobs.stats().refused, 1u);

    // Ten seconds paused: the feed has nothing to look at it for.
    _source->pause();
    _clock.now = 70000000;
    _source->resume();
    lookedAt();
    _clock.now = 74999999;
    lookedAt();
    EXPECT_TRUE(_source->isPlaying());

    _clock.now = 75000000;
    lookedAt();
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_TRUE(nothingFrom(0));
}

TEST_F(FedIncrementalSource, a_job_that_finishes_after_its_source_and_the_feed_are_gone_tells_nobody) {
    auto mus = sound(600.0f);
    mus->hold(true);
    play(mus);
    for (int i = 0; i < 5000 && !mus->held(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(mus->held());

    _source.reset();
    _clip.reset();
    _feed.reset();
    mus->hold(false);
    letWorkersFinish();

    SUCCEED();
}

// The feed is woken while it looks at its sources: a job of the first has
// finished while it is at the second. It is not to sleep on that.
TEST_F(FedIncrementalSource, woken_while_it_looks_at_another_source_looks_again_before_it_sleeps) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no test steps in between a source and the device here";
    }
    // The feed asks the device for a source's state first of all when it
    // looks at it. At the second time it asks in one look, which is for the
    // second of two sources, the first one's job finishes and the feed is
    // woken. Set before there is a feed thread to read it.
    const auto testThread = std::this_thread::get_id();
    std::atomic_bool armed {false};
    std::atomic_bool wokenInALook {false};
    uint64_t look = std::numeric_limits<uint64_t>::max();
    int calls = 0;
    std::shared_ptr<TestSound> first;
    TestDevice::beforeCall = [&](TestDevice::Call call) {
        if (call != TestDevice::Call::State || std::this_thread::get_id() == testThread || !armed) {
            return;
        }
        if (_feed->passes() != look) {
            look = _feed->passes();
            calls = 0;
        }
        if (++calls == 2 && !wokenInALook.exchange(true)) {
            first->hold(false);
            for (int i = 0; i < 5000 && _jobs.stats().running != 0; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            // The job has told the feed by now; this tells it once more, in case.
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            _feed->wake();
        }
    };
    first = sound(600.0f);
    first->hold(true);
    play(first);
    for (int i = 0; i < 5000 && !first->held(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(first->held());

    // A second source, of a sound that is over: once it is played the feed
    // looks at it after the first, and finds it over; nothing about it
    // wakes the feed again.
    auto otherSound = std::make_shared<TestSound>([]() {
        TestSound::Script script;
        script.length = samplesIn(1.0f);
        script.sampleRate = kRate;
        script.runLength = 200;
        return script;
    }());
    auto otherClip = std::make_shared<IncrementalClip>("amb", std::vector<IncrementalClip::Source> {otherSound->source()}, _jobs, _clock);
    otherClip->close();
    auto other = std::make_unique<AudioSource>(otherClip, _feed, 1.0f, false);
    armed = true;
    other->init();
    other->play();

    // Nothing but the wake that came while it looked can bring the feed back to the first source.
    EXPECT_TRUE(playUntil([this]() { return heard(); }));
    EXPECT_TRUE(wokenInALook);
    TestDevice::beforeCall = nullptr;
    other.reset();
}

// The feed takes a source as it is prepared, before whoever owns it has set
// it up and said whether it plays: the mixer sets its gain, pitch and
// distances in between, and plays it or starts it paused only then. Until
// it does one or the other, nothing is decoded for the source and nothing
// is asked of the device for it.

namespace {

class FedIncrementalSourceNotYetPlayed : public FedIncrementalSource {
protected:
    /** Prepares a source of the sound, and has the feed look at it before anything else is done with it. */
    void prepare(const std::shared_ptr<TestSound> &sound, bool loop = false) {
        _clip = std::make_shared<IncrementalClip>("mus", std::vector<IncrementalClip::Source> {sound->source()}, _jobs, _clock);
        _source = std::make_unique<AudioSource>(_clip, _feed, 1.0f, loop);
        const auto before = _feed->passes();
        _source->init();
        // The source is the feed's first: its thread starts with it, so the first look it finishes takes it in.
        ASSERT_TRUE(lookedSince(before));
    }

    /** Has the feed look at its sources, and waits until it has. */
    testing::AssertionResult lookAgain() {
        const auto before = _feed->passes();
        _feed->wake();
        return lookedSince(before);
    }

    testing::AssertionResult lookedSince(uint64_t before) {
        for (int i = 0; i < 10000; ++i) {
            if (_feed->passes() > before) {
                return testing::AssertionSuccess();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return testing::AssertionFailure() << "the feed did not look in ten seconds";
    }
};

} // namespace

TEST_F(FedIncrementalSourceNotYetPlayed, has_nothing_decoded_until_it_is_played) {
    auto mus = sound(60.0f);
    prepare(mus);
    letWorkersFinish();
    EXPECT_EQ(0, _source->incrementalStats().jobs);
    EXPECT_EQ(0u, mus->decoded());

    _source->play();

    ASSERT_TRUE(playUntil([this]() { return heard(); }));
    playByTheClock(0.6f);
    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.5f)));
}

TEST_F(FedIncrementalSourceNotYetPlayed, started_paused_has_nothing_decoded_until_it_is_gone_on_with) {
    auto mus = sound(60.0f);
    // Looping, as a sound that starts out of hearing does.
    prepare(mus, true);
    _source->startPaused();
    ASSERT_TRUE(lookAgain());
    letWorkersFinish();
    EXPECT_EQ(0, _source->incrementalStats().jobs);
    EXPECT_EQ(0u, mus->decoded());
    EXPECT_TRUE(_source->isPlaying());

    _source->resume();

    ASSERT_TRUE(playUntil([this]() { return heard(); }));
    playByTheClock(0.6f);
    EXPECT_TRUE(playedSound(*mus, firstSound(), 0, samplesIn(0.5f)));
}

TEST_F(FedIncrementalSourceNotYetPlayed, stopped_before_it_was_played_has_nothing_decoded_and_ends) {
    auto mus = sound(60.0f);
    prepare(mus);

    _source->stop();
    _source->render();

    letWorkersFinish();
    EXPECT_EQ(0, _source->incrementalStats().jobs);
    EXPECT_EQ(0u, mus->decoded());
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_TRUE(_clip->ended());
}

TEST_F(FedIncrementalSourceNotYetPlayed, set_to_a_pitch_before_it_is_played_has_its_first_job_decoded_for_that_pitch) {
    auto mus = sound(60.0f);
    // A job for the sound at twice its speed decodes a second of it: one
    // that comes to half a second is held there, before its end.
    mus->holdAt(samplesIn(0.5f));
    prepare(mus);

    _source->setPitch(2.0f);
    _source->play();

    for (int i = 0; i < 10000 && !mus->held(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(mus->held());
    EXPECT_EQ(1, _source->incrementalStats().jobs);
}

// A source that is stopped is not looked at again, however long whoever
// stopped it keeps it.
TEST_F(FedIncrementalSource, stopped_has_nothing_asked_of_the_device_for_it_by_its_feed_however_long_it_is_kept) {
    if (!TestDevice::stepsIn()) {
        GTEST_SKIP() << "no test steps in between a source and the device here";
    }
    auto mus = sound(60.0f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));
    const auto test = std::this_thread::get_id();
    std::atomic_int asked {0};

    _source->stop();
    TestDevice::beforeCall = [&](TestDevice::Call) {
        if (std::this_thread::get_id() != test) {
            ++asked;
        }
    };
    const auto before = _feed->passes();
    _feed->wake();
    for (int i = 0; i < 10000 && _feed->passes() == before; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    EXPECT_GT(_feed->passes(), before);
    EXPECT_EQ(0, asked);
    TestDevice::beforeCall = nullptr;
}

TEST_F(FedIncrementalSource, stopped_or_ended_is_out_of_its_feed_however_long_it_is_kept) {
    auto mus = sound(60.0f);
    play(mus);
    EXPECT_EQ(1u, _feed->sources());

    _source->stop();
    EXPECT_EQ(0u, _feed->sources());

    // One that ends leaves the feed as its owner learns that it has.
    auto blip = sound(0.3f);
    play(blip);
    EXPECT_EQ(1u, _feed->sources());
    ASSERT_TRUE(playUntil([this]() {
        _source->render();
        return !_source->isPlaying();
    }));
    EXPECT_EQ(0u, _feed->sources());
}

TEST_F(FedIncrementalSource, whose_feed_has_stopped_is_moved_on_no_more_and_ends) {
    auto mus = sound(60.0f);
    play(mus);
    ASSERT_TRUE(playUntil([this]() { return heard(); }));

    _feed->stop();

    _source->render();
    EXPECT_FALSE(_source->isPlaying());
    EXPECT_TRUE(_clip->ended());
    EXPECT_EQ(0u, _feed->sources());
    letWorkersFinish();
    const auto decoded = mus->decoded();
    const auto passes = _feed->passes();
    playByTheClock(0.5f);
    EXPECT_EQ(decoded, mus->decoded());
    EXPECT_EQ(passes, _feed->passes());

    // A stopped feed takes no source: one prepared now is not moved on, and ends.
    auto later = sound(60.0f);
    play(later);
    EXPECT_EQ(0u, _feed->sources());
    playByTheClock(0.2f);
    letWorkersFinish();
    EXPECT_EQ(0, _clip->stats().jobs);
    EXPECT_EQ(passes, _feed->passes());
    _source->render();
    EXPECT_FALSE(_source->isPlaying());
}
