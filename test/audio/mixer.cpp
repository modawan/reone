/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include "../fixtures/audio.h"
#include "../fixtures/system.h"

#include "reone/audio/clip.h"
#include "reone/audio/context.h"
#include "reone/audio/mixer.h"
#include "reone/system/framerate.h"
#include "reone/system/threadutil.h"

#include "al.h"

using namespace reone;
using namespace reone::audio;

using testing::_;
using testing::NiceMock;
using testing::Return;

TEST(AudioMixer, missing_or_empty_clip_is_not_started) {
    AudioOptions options;
    MockContext context;
    AudioMixer mixer(options, context);

    EXPECT_FALSE(mixer.play(nullptr, AudioType::Sound, std::nullopt));
    EXPECT_FALSE(mixer.play(
        std::make_shared<AudioClip>(),
        AudioType::Sound,
        std::nullopt));
}

TEST(AudioMixer, mutes_over_half_a_second_of_its_clock) {
    AudioOptions options;
    MockContext context;
    std::chrono::steady_clock::time_point now;
    AudioMixer mixer(options, context, [&now]() { return now; });
    testing::InSequence order;
    EXPECT_CALL(context, setListenerGain(testing::FloatEq(0.5f)));
    EXPECT_CALL(context, setListenerGain(testing::FloatEq(0.0f)));

    mixer.setMuted(true);
    now += std::chrono::milliseconds(250);
    mixer.render();
    now += std::chrono::milliseconds(250);
    mixer.render();
}

TEST(AudioMixer, source_made_for_a_clip_with_no_frames_never_plays) {
    markMainThread();
    AudioSource source(std::make_shared<AudioClip>());

    source.init();
    source.play();

    EXPECT_EQ(0u, source.alSource());
    EXPECT_FALSE(source.isPlaying());
}

namespace {

// Music at the rate of the games' own, whose decoder gives a run for each MP3
// frame.
std::shared_ptr<TestSound> makeMusic(int seconds) {
    TestSound::Script script;
    script.sampleRate = 44100;
    script.length = static_cast<size_t>(script.sampleRate) * seconds;
    script.runLength = 1152;
    return std::make_shared<TestSound>(script);
}

std::shared_ptr<IncrementalClip> clipOf(TestSound &sound, JobService &jobs, MockClock &clock) {
    return std::make_shared<IncrementalClip>("mus", std::vector<IncrementalClip::Source> {sound.source()}, jobs, clock);
}

// What a wet sound sends to the reverb.
float wetSend() {
    return std::pow(0.6f, 5.0f / 3.0f);
}

// Records the send gain the mixer gives each source. Group 1 streams and
// group 2 stays dry. A real context lets the sources play, while the mock
// takes the mixer's calls.
class ReverbSendTest : public testing::Test {
protected:
    ReverbSendTest() :
        mixer(options, context, [this]() { return now; }) {
    }

    void SetUp() override {
        if (!openTestContext(openAL)) {
            GTEST_SKIP() << "no OpenAL device opens";
        }
        ON_CALL(context, setReverbSend(_, _)).WillByDefault([this](AudioSource &, float gain) {
            sends.push_back(gain);
        });
        mixer.setStreamedGroups({1});
        mixer.setDryGroups({2});
    }

    float playPositional(std::optional<int> group) {
        sends.clear();
        mixer.play(silentClip(), AudioType::Sound, group, 1.0f, true, glm::vec3(1.0f, 0.0f, 0.0f));
        EXPECT_EQ(sends.size(), 1u);
        return sends.empty() ? -1.0f : sends.back();
    }

    Context openAL;
    AudioOptions options;
    NiceMock<MockContext> context;
    std::chrono::steady_clock::time_point now;
    AudioMixer mixer;
    std::vector<float> sends;
};

} // namespace

TEST_F(ReverbSendTest, unstreamed_positional_sound_is_wet_only_where_the_room_reverberates) {
    EXPECT_EQ(playPositional(std::nullopt), 0.0f);

    sends.clear();
    mixer.setRoomReverb(true);
    ASSERT_EQ(sends.size(), 1u);
    EXPECT_FLOAT_EQ(sends.back(), wetSend());

    EXPECT_FLOAT_EQ(playPositional(std::nullopt), wetSend());
}

TEST_F(ReverbSendTest, streamed_positional_sound_is_wet_whatever_the_room) {
    EXPECT_FLOAT_EQ(playPositional(1), wetSend());

    sends.clear();
    mixer.setRoomReverb(true);
    EXPECT_TRUE(sends.empty());
}

TEST_F(ReverbSendTest, two_d_and_dry_group_sounds_stay_dry) {
    mixer.setRoomReverb(true);

    EXPECT_EQ(playPositional(2), 0.0f);
    sends.clear();
    mixer.play(silentClip(), AudioType::Sound, std::nullopt, 1.0f, true);
    ASSERT_EQ(sends.size(), 1u);
    EXPECT_EQ(sends.back(), 0.0f);
}

TEST_F(ReverbSendTest, effects_options_turn_their_sends_off) {
    options.streamedReverb = false;
    options.unstreamedReverb = false;
    mixer.setRoomReverb(true);

    EXPECT_EQ(playPositional(1), 0.0f);
    EXPECT_EQ(playPositional(std::nullopt), 0.0f);
}

TEST_F(ReverbSendTest, only_positional_sounds_take_air_absorption) {
    EXPECT_CALL(context, setAirAbsorption(_, 1.0f)).Times(1);

    playPositional(std::nullopt);
    mixer.play(silentClip(), AudioType::Sound, std::nullopt, 1.0f, true);
}

TEST_F(ReverbSendTest, positional_sound_takes_its_first_obstruction_at_once_and_eases_to_later_ones) {
    std::vector<float> obstructions;
    ON_CALL(context, setObstruction(_, _)).WillByDefault([&obstructions](AudioSource &, float obstruction) {
        obstructions.push_back(obstruction);
    });
    ON_CALL(context, rendersObstruction()).WillByDefault(Return(true));
    float blocked = 0.4f;
    mixer.setObstructionTest([&blocked](const glm::vec3 &, const glm::vec3 &) { return blocked; });

    playPositional(std::nullopt);
    mixer.play(silentClip(), AudioType::Sound, std::nullopt, 1.0f, true);
    ASSERT_EQ(obstructions.size(), 1u);
    EXPECT_FLOAT_EQ(obstructions.back(), 0.4f);

    // Nothing moved, so the change only counts once the obstructions are
    // invalidated, as when a door between them shuts.
    blocked = 1.0f;
    mixer.invalidateObstruction();
    mixer.render();
    EXPECT_EQ(obstructions.size(), 1u);

    // Full obstruction takes half a second to come in.
    now += std::chrono::milliseconds(100);
    mixer.render();
    ASSERT_EQ(obstructions.size(), 2u);
    EXPECT_NEAR(obstructions.back(), 0.6f, 1e-4f);

    now += std::chrono::milliseconds(1000);
    mixer.render();
    ASSERT_EQ(obstructions.size(), 3u);
    EXPECT_FLOAT_EQ(obstructions.back(), 1.0f);

    now += std::chrono::milliseconds(100);
    mixer.render();
    EXPECT_EQ(obstructions.size(), 3u);
}

// Off takes the reverb, obstruction and air absorption from a playing
// positional source at once; on gives them back, its obstruction found
// again at the next refresh.
TEST_F(ReverbSendTest, effects_off_and_on_reach_playing_sources) {
    ON_CALL(context, rendersObstruction()).WillByDefault(Return(true));
    std::vector<float> obstructions;
    ON_CALL(context, setObstruction(_, _)).WillByDefault([&obstructions](AudioSource &, float obstruction) {
        obstructions.push_back(obstruction);
    });
    std::vector<float> absorptions;
    ON_CALL(context, setAirAbsorption(_, _)).WillByDefault([&absorptions](AudioSource &, float factor) {
        absorptions.push_back(factor);
    });
    int tests = 0;
    mixer.setObstructionTest([&tests](const glm::vec3 &, const glm::vec3 &) {
        ++tests;
        return 0.4f;
    });
    playPositional(std::nullopt);
    ASSERT_EQ(tests, 1);
    ASSERT_EQ(absorptions, (std::vector<float> {1.0f}));

    EXPECT_CALL(context, setReverbOn(false));
    mixer.setEffectsOn(false);
    EXPECT_EQ(absorptions.back(), 0.0f);
    EXPECT_FLOAT_EQ(obstructions.back(), 0.0f);
    // Nothing is found obstructed while off, however stale.
    mixer.invalidateObstruction();
    now += std::chrono::milliseconds(100);
    mixer.render();
    EXPECT_EQ(tests, 1);

    EXPECT_CALL(context, setReverbOn(true));
    mixer.setEffectsOn(true);
    EXPECT_EQ(absorptions.back(), 1.0f);
    now += std::chrono::milliseconds(100);
    mixer.render();
    EXPECT_EQ(tests, 2);
}

TEST_F(ReverbSendTest, obstruction_is_tested_again_only_once_something_has_changed) {
    ON_CALL(context, rendersObstruction()).WillByDefault(Return(true));
    glm::vec3 listener {0.0f};
    ON_CALL(context, listenerPosition()).WillByDefault([&listener]() { return listener; });
    int tests = 0;
    mixer.setObstructionTest([&tests](const glm::vec3 &, const glm::vec3 &) {
        ++tests;
        return 0.0f;
    });
    playPositional(std::nullopt);
    ASSERT_EQ(tests, 1);

    auto renderFor = [this](int renders) {
        for (int i = 0; i < renders; ++i) {
            now += std::chrono::milliseconds(100);
            mixer.render();
        }
    };
    renderFor(10);
    EXPECT_EQ(tests, 1);

    // A step shorter than the move distance changes nothing.
    listener.x = 0.1f;
    renderFor(1);
    EXPECT_EQ(tests, 1);

    listener.x = 0.5f;
    renderFor(1);
    EXPECT_EQ(tests, 2);

    mixer.invalidateObstruction();
    renderFor(1);
    EXPECT_EQ(tests, 3);
}

TEST_F(ReverbSendTest, obstruction_tests_a_second_do_not_grow_with_the_render_rate) {
    ON_CALL(context, rendersObstruction()).WillByDefault(Return(true));
    glm::vec3 listener {0.0f};
    ON_CALL(context, listenerPosition()).WillByDefault([&listener]() { return listener; });
    int tests = 0;
    mixer.setObstructionTest([&tests](const glm::vec3 &, const glm::vec3 &) {
        ++tests;
        return 0.0f;
    });
    playPositional(std::nullopt);
    // The first render starts the mixer's clock.
    mixer.render();

    // The listener keeps walking, so the source is stale at every render.
    auto testsInASecond = [&](int renders) {
        const int before = tests;
        for (int i = 0; i < renders; ++i) {
            now += std::chrono::microseconds(1000000 / renders);
            listener.x += 1.0f;
            mixer.render();
        }
        return tests - before;
    };
    const int atThirty = testsInASecond(30);
    const int atTwoForty = testsInASecond(240);
    EXPECT_NEAR(atThirty, 30, 1);
    EXPECT_NEAR(atTwoForty, atThirty, 1);
}

TEST_F(ReverbSendTest, an_invalidation_spreads_its_tests_over_the_renders_that_follow) {
    ON_CALL(context, rendersObstruction()).WillByDefault(Return(true));
    int tests = 0;
    mixer.setObstructionTest([&tests](const glm::vec3 &, const glm::vec3 &) {
        ++tests;
        return 0.0f;
    });
    for (int i = 0; i < 10; ++i) {
        playPositional(std::nullopt);
    }
    ASSERT_EQ(tests, 10);
    auto render = [this]() {
        now += std::chrono::microseconds(1000000 / 30);
        mixer.render();
    };
    // Standing still saves up no more than the burst.
    for (int i = 0; i < 60; ++i) {
        render();
    }
    ASSERT_EQ(tests, 10);

    mixer.invalidateObstruction();
    render();
    EXPECT_EQ(tests, 14);
    for (int i = 0; i < 10; ++i) {
        render();
    }
    EXPECT_EQ(tests, 20);
}

// With the headphones unplugged and nothing else to play on, a voice line
// still takes its time, and is where it would have been once it is heard again.
TEST(AudioMixer, sounds_keep_their_time_while_the_device_is_gone) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    bool heard = true;
    ON_CALL(context, followDevice()).WillByDefault([&heard]() { return heard; });
    auto now = std::chrono::steady_clock::time_point();
    AudioMixer mixer(options, context, [&now]() { return now; });
    auto clip = std::make_shared<AudioClip>();
    AudioClip::Frame tenSeconds;
    tenSeconds.format = SampleFormat {1, 8000, SampleType::Uint8};
    tenSeconds.samples.assign(80000, 0);
    clip->add(std::move(tenSeconds));
    auto line = mixer.play(clip, AudioType::Voice, std::nullopt);
    auto hum = mixer.play(clip, AudioType::Sound, std::nullopt, 1.0f, true);
    auto renderAfter = [&mixer, &now](int seconds) {
        now += std::chrono::seconds(seconds);
        mixer.render();
    };
    auto secondsInto = [](const AudioSource &source) {
        float seconds = 0.0f;
        alGetSourcef(source.alSource(), AL_SEC_OFFSET, &seconds);
        return seconds;
    };
    mixer.render();

    heard = false;
    renderAfter(1);
    renderAfter(3);
    EXPECT_TRUE(line->isPlaying());
    heard = true;
    renderAfter(1);
    EXPECT_GE(secondsInto(*line), 4.0f);
    EXPECT_LT(secondsInto(*hum), 4.0f);

    // Time without focus is not the line's.
    heard = false;
    renderAfter(1);
    mixer.setFocusLost(true);
    now += std::chrono::seconds(60);
    mixer.setFocusLost(false);
    renderAfter(0);
    EXPECT_TRUE(line->isPlaying());

    renderAfter(7);
    EXPECT_FALSE(line->isPlaying());
    EXPECT_TRUE(hum->isPlaying());
}

TEST(AudioMixer, ambient_scale_eases_the_ambient_groups_2d_and_streamed_sources_over_a_second) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    auto now = std::chrono::steady_clock::time_point();
    AudioMixer mixer(options, context, [&now]() { return now; });
    // Groups 4 and 21 are ambient here, and group 4 streams.
    mixer.setAmbientGroups({4, 21});
    mixer.setStreamedGroups({4});
    auto ambient = mixer.play(silentClip(), AudioType::Sound, 4, 1.0f, true);
    auto positionalStream = mixer.play(silentClip(), AudioType::Sound, 4, 1.0f, true, glm::vec3(1.0f, 0.0f, 0.0f));
    auto positionalShot = mixer.play(silentClip(), AudioType::Sound, 21, 1.0f, true, glm::vec3(1.0f, 0.0f, 0.0f));
    auto gainOf = [](const AudioSource &source) {
        float gain = 0.0f;
        alGetSourcef(source.alSource(), AL_GAIN, &gain);
        return gain;
    };
    const float full = gainOf(*ambient);
    const float shotFull = gainOf(*positionalShot);
    ASSERT_GT(full, 0.0f);
    ASSERT_GT(gainOf(*positionalStream), 0.0f);

    mixer.setAmbientScale(0.0f);
    now += std::chrono::milliseconds(500);
    mixer.render();
    EXPECT_NEAR(gainOf(*ambient), 0.5f * full, 1e-4f);

    now += std::chrono::milliseconds(600);
    mixer.render();
    EXPECT_NEAR(gainOf(*ambient), 0.0f, 1e-4f);
    EXPECT_NEAR(gainOf(*positionalStream), 0.0f, 1e-4f);
    // A positional sound that is not streamed is never scaled.
    EXPECT_FLOAT_EQ(gainOf(*positionalShot), shotFull);

    mixer.jumpAmbientScale(1.0f);
    EXPECT_FLOAT_EQ(gainOf(*ambient), full);
}

TEST(AudioMixer, streamed_positional_sound_falls_off_by_its_own_line_and_facing) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    ON_CALL(context, listenerForward()).WillByDefault(Return(glm::vec3(0.0f, 1.0f, 0.0f)));
    AudioMixer mixer(options, context);
    // Group 1 streams and group 2 does not; both fall off from 2 to 10 metres.
    PriorityGroup row;
    row.fullVolumeDistance = 2.0f;
    row.cutoffDistance = 10.0f;
    mixer.setPriorityGroups({row, row, row});
    mixer.setStreamedGroups({1});
    auto at = [&mixer](int group, const glm::vec3 &position) {
        return mixer.play(silentClip(), AudioType::Sound, group, 1.0f, true, position);
    };
    auto gainOf = [](const AudioSource &source) {
        float gain = 0.0f;
        alGetSourcef(source.alSource(), AL_GAIN, &gain);
        return gain;
    };
    std::vector<const AudioSource *> unattenuated;
    ON_CALL(context, stopDistanceAttenuation(_)).WillByDefault([&unattenuated](AudioSource &source) {
        unattenuated.push_back(&source);
    });
    auto attenuatedByOpenAL = [&unattenuated](const AudioSource &source) {
        return std::find(unattenuated.begin(), unattenuated.end(), &source) == unattenuated.end();
    };

    auto near = at(1, glm::vec3(0.0f, 1.0f, 0.0f));
    auto ahead = at(1, glm::vec3(0.0f, 6.0f, 0.0f));
    auto behind = at(1, glm::vec3(0.0f, -6.0f, 0.0f));
    auto unstreamed = at(2, glm::vec3(0.0f, 6.0f, 0.0f));
    const float full = gainOf(*near);

    EXPECT_NEAR(gainOf(*ahead), full * std::pow(0.5f, 0.6f), 1e-4f);
    EXPECT_NEAR(gainOf(*behind), full * std::pow(0.5f * 0.875f, 0.6f), 1e-4f);
    EXPECT_FALSE(attenuatedByOpenAL(*ahead));
    EXPECT_FLOAT_EQ(gainOf(*unstreamed), full);
    EXPECT_TRUE(attenuatedByOpenAL(*unstreamed));

    ahead->setPosition(glm::vec3(0.0f, 1.5f, 0.0f));
    mixer.render();
    EXPECT_FLOAT_EQ(gainOf(*ahead), full);
}

namespace {

ALint stateOf(const AudioSource &source) {
    ALint state = 0;
    alGetSourcei(source.alSource(), AL_SOURCE_STATE, &state);
    return state;
}

} // namespace

// The arbiter has let a sound in before the mixer starts it. One that then
// fails to start leaves its room: a loop that gave way to it plays again.
TEST(AudioMixer, sound_that_fails_to_start_leaves_its_room_to_others) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    bool failing = false;
    ON_CALL(context, setReverbSend(_, _)).WillByDefault([&failing](AudioSource &, float) {
        if (failing) {
            throw std::bad_alloc();
        }
    });
    AudioMixer mixer(options, context);
    PriorityGroup row;
    row.maxPlaying = 1;
    mixer.setPriorityGroups({row});
    auto loop = mixer.play(silentClip(), AudioType::Sound, 0, 1.0f, true);
    ASSERT_EQ(AL_PLAYING, stateOf(*loop));

    // As the source is made ready.
    auto unplayable = std::make_shared<AudioClip>();
    unplayable->add(AudioClip::Frame {SampleFormat {3, kSilentClipRate, SampleType::Uint8}, ByteBuffer(3)});
    EXPECT_THROW(mixer.play(unplayable, AudioType::Sound, 0), std::invalid_argument);
    EXPECT_EQ(AL_PAUSED, stateOf(*loop));
    mixer.render();
    EXPECT_EQ(AL_PLAYING, stateOf(*loop));

    // Once it is ready, as the mixer sets it up.
    failing = true;
    EXPECT_THROW(mixer.play(silentClip(), AudioType::Sound, 0), std::bad_alloc);
    failing = false;
    EXPECT_EQ(AL_PAUSED, stateOf(*loop));
    mixer.render();
    EXPECT_EQ(AL_PLAYING, stateOf(*loop));

    // One that starts keeps its room.
    auto started = mixer.play(silentClip(), AudioType::Sound, 0, 1.0f, true);
    mixer.render();
    EXPECT_EQ(AL_PLAYING, stateOf(*started));
    EXPECT_EQ(AL_PAUSED, stateOf(*loop));
}

TEST(AudioMixer, source_of_a_clip_being_decoded_counts_as_playing_and_is_heard_once_the_clip_comes) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    AudioMixer mixer(options, context);
    auto pending = std::make_shared<TestPendingClip>();

    auto source = mixer.playPending(pending, AudioType::Music, std::nullopt, 1.0f, true);
    ASSERT_TRUE(source);
    mixer.render();
    EXPECT_TRUE(source->isPlaying());
    EXPECT_NE(AL_PLAYING, stateOf(*source));

    pending->result = silentClip();
    mixer.render();
    EXPECT_TRUE(source->isPlaying());
    EXPECT_EQ(AL_PLAYING, stateOf(*source));
}

TEST(AudioMixer, source_paused_while_its_clip_is_decoded_waits_for_resume) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    AudioMixer mixer(options, context);
    auto pending = std::make_shared<TestPendingClip>();
    auto source = mixer.playPending(pending, AudioType::Music, std::nullopt, 1.0f, true);
    ASSERT_TRUE(source);

    source->pause();
    pending->result = silentClip();
    mixer.render();
    EXPECT_NE(AL_PLAYING, stateOf(*source));

    source->resume();
    EXPECT_EQ(AL_PLAYING, stateOf(*source));
}

TEST(AudioMixer, source_whose_decoding_gives_nothing_to_play_ends) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    AudioMixer mixer(options, context);
    auto pending = std::make_shared<TestPendingClip>();
    auto source = mixer.playPending(pending, AudioType::Music, std::nullopt);
    ASSERT_TRUE(source);

    pending->result = std::shared_ptr<AudioClip>();
    mixer.render();

    EXPECT_FALSE(source->isPlaying());
}

// More than the device holds, played faster than real time.
TEST(AudioMixer, keeps_a_stepped_sound_decoded_as_it_plays_in_sound) {
#ifndef R_ENABLE_EFX
    GTEST_SKIP() << "only OpenAL Soft has a stepped device";
#endif
    Context openAL;
    if (!openTestContext(openAL, /*stepped=*/true)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    options.stepped = true;
    NiceMock<MockContext> context;
    JobServiceOptions workers;
    workers.workers = 1;
    JobService jobs(workers);
    MockClock clock;
    AudioMixer mixer(options, context);
    constexpr int kSeconds = 3 * static_cast<int>(IncrementalClip::kDeviceSeconds);
    auto sound = makeMusic(kSeconds);
    auto clip = clipOf(*sound, jobs, clock);
    auto source = mixer.playIncremental(clip, AudioType::Music, std::nullopt, 0.0f);
    ASSERT_TRUE(source);

    const int length = static_cast<int>(kSeconds * kReferenceFrameRate);
    int frames = 0;
    while (source->isPlaying() && frames < 2 * length) {
        openAL.advance(kReferenceFrameTime);
        mixer.render();
        ++frames;
        letWorkersFinish(jobs);
    }

    EXPECT_EQ(0, source->incrementalStats().underruns);
    // The first frames have it decoded and started, and the last learns that it has ended.
    EXPECT_GE(frames, length);
    EXPECT_LE(frames, length + 4);
}

TEST(AudioMixer, ends_a_stepped_source_kept_past_it) {
    Context openAL;
    if (!openTestContext(openAL, /*stepped=*/true)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    options.stepped = true;
    NiceMock<MockContext> context;
    JobService jobs;
    MockClock clock;
    auto mixer = std::make_unique<AudioMixer>(options, context);
    auto sound = makeMusic(1);
    auto source = mixer->playIncremental(clipOf(*sound, jobs, clock), AudioType::Music, std::nullopt);
    ASSERT_TRUE(source->isPlaying());

    mixer.reset();

    EXPECT_FALSE(source->isPlaying());
}

TEST(AudioMixer, stopping_a_source_lets_go_of_the_clip_being_decoded) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    AudioMixer mixer(options, context);
    auto pending = std::make_shared<TestPendingClip>();
    std::weak_ptr<TestPendingClip> watched = pending;
    auto source = mixer.playPending(std::move(pending), AudioType::Music, std::nullopt);
    ASSERT_TRUE(source);

    source->stop();

    EXPECT_TRUE(watched.expired());
}

// The device here plays by itself, in its own time. Once the sound is
// heard, nothing is asked of the mixer or of the source until the time is
// up: what keeps the device in sound is the mixer's feed and nothing else.
TEST(AudioMixer, sound_decoded_as_it_plays_stays_in_sound_while_the_mixer_is_not_rendered_and_ends_at_a_render) {
    Context openAL;
    if (!openTestContext(openAL)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioOptions options;
    NiceMock<MockContext> context;
    JobServiceOptions workers;
    workers.workers = 1;
    JobService jobs(workers);
    MockClock clock;
    AudioMixer mixer(options, context);
    auto sound = makeMusic(4);
    auto clip = clipOf(*sound, jobs, clock);

    auto source = mixer.playIncremental(clip, AudioType::Music, std::nullopt, 0.0f);
    ASSERT_TRUE(source);
    for (int i = 0; i < 2000 && stateOf(*source) != AL_PLAYING; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_EQ(AL_PLAYING, stateOf(*source));
    const auto before = source->incrementalStats();

    std::this_thread::sleep_for(std::chrono::milliseconds(2500));

    EXPECT_EQ(AL_PLAYING, stateOf(*source));
    EXPECT_EQ(0, source->incrementalStats().underruns);

    // The mixer has yet to look as its four seconds end. They end by the
    // device's time, which falls behind the clock's on a busy machine.
    for (int i = 0; i < 20000 && stateOf(*source) == AL_PLAYING; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_NE(AL_PLAYING, stateOf(*source));
    EXPECT_GE(source->incrementalStats().jobs - before.jobs, 3);
    EXPECT_EQ(0, source->incrementalStats().underruns);
    EXPECT_TRUE(source->isPlaying());
    // The feed sees that the device has stopped a little after it has. The
    // render after that is the one it ends at.
    for (int i = 0; i < 20000 && source->isPlaying(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        mixer.render();
    }
    EXPECT_FALSE(source->isPlaying());
}

namespace {

// A mixer of sounds decoded as they play, on a device that plays by itself.
// The sounds are long: nothing ends them but the test.
class MixerOfSoundsDecodedAsTheyPlay : public testing::Test {
protected:
    void SetUp() override {
        markMainThread();
        if (!openTestContext(openAL)) {
            GTEST_SKIP() << "no OpenAL device opens";
        }
        ON_CALL(context, listenerPosition()).WillByDefault([this]() { return listener; });
        JobServiceOptions workers;
        workers.workers = 1;
        jobs = std::make_unique<JobService>(workers);
        mixer = std::make_unique<AudioMixer>(options, context);
    }

    void TearDown() override {
        // A worker held in the sound is let go, or the workers never end.
        if (sound) {
            sound->hold(false);
        }
    }

    std::shared_ptr<IncrementalClip> clip() {
        sound = makeMusic(60);
        return clipOf(*sound, *jobs, clock);
    }

    /**
     * Moves each source the mixer starts on once, as its feed may at any
     * time after it has it: before the mixer has set it up and said whether
     * it plays. Records how many jobs it had handed over by then.
     */
    void lookAtEachSourceAsItIsStarted() {
        ON_CALL(context, setReverbSend(_, _)).WillByDefault([this](AudioSource &source, float) {
            source.service();
            jobsAsItWasStarted = source.incrementalStats().jobs;
        });
    }

    /** Whether nothing has been decoded for the source, given time for its feed to have looked at it again. */
    testing::AssertionResult nothingDecoded(const AudioSource &source) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto jobsSoFar = source.incrementalStats().jobs;
        if (jobsSoFar != 0 || sound->decoded() != 0) {
            return testing::AssertionFailure() << jobsSoFar << " jobs handed over, " << sound->decoded() << " samples decoded";
        }
        return testing::AssertionSuccess();
    }

    static testing::AssertionResult heard(const AudioSource &source) {
        for (int i = 0; i < 4000 && stateOf(source) != AL_PLAYING; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (stateOf(source) != AL_PLAYING) {
            return testing::AssertionFailure() << "not playing after four seconds";
        }
        return testing::AssertionSuccess();
    }

    /** Whether nothing more is decoded for the source, nor asked for, over \p ms. */
    testing::AssertionResult nothingMoreDecoded(const AudioSource &source, int ms = 1500) {
        const auto jobsThen = source.incrementalStats().jobs;
        const auto decodedThen = sound->decoded();
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        const auto jobsNow = source.incrementalStats().jobs;
        if (jobsNow != jobsThen || sound->decoded() != decodedThen) {
            return testing::AssertionFailure() << jobsNow - jobsThen << " more jobs, " << sound->decoded() - decodedThen << " more samples decoded";
        }
        return testing::AssertionSuccess();
    }

    void letWorkersFinish() { audio::letWorkersFinish(*jobs); }

    AudioOptions options;
    Context openAL;
    NiceMock<MockContext> context;
    MockClock clock;
    glm::vec3 listener {0.0f};
    std::unique_ptr<JobService> jobs;
    std::shared_ptr<TestSound> sound;
    std::unique_ptr<AudioMixer> mixer;
    int jobsAsItWasStarted {-1};
};

} // namespace

// The mixer prepares a source, sets it up, and then plays it or starts it
// paused. Its feed has it from when it is prepared. Nothing is decoded for
// it before the mixer has said it plays, and nothing while it waits.

TEST_F(MixerOfSoundsDecodedAsTheyPlay, sound_looked_at_as_it_is_started_has_nothing_decoded_before_it_is_played) {
    lookAtEachSourceAsItIsStarted();

    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);

    ASSERT_TRUE(source);
    EXPECT_EQ(0, jobsAsItWasStarted);
    EXPECT_TRUE(heard(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, sound_started_while_the_window_has_no_focus_has_nothing_decoded_until_it_has) {
    lookAtEachSourceAsItIsStarted();
    mixer->setFocusLost(true);

    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(source);
    EXPECT_TRUE(nothingDecoded(*source));

    mixer->setFocusLost(false);
    mixer->render();
    EXPECT_TRUE(heard(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, sound_started_while_a_movie_holds_sounds_has_nothing_decoded_until_it_is_over) {
    lookAtEachSourceAsItIsStarted();
    mixer->setSoundsHeldForMovie(true, nullptr);

    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(source);
    EXPECT_TRUE(nothingDecoded(*source));

    mixer->setSoundsHeldForMovie(false, nullptr);
    mixer->render();
    EXPECT_TRUE(heard(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, sound_started_while_a_mode_pauses_sounds_has_nothing_decoded_until_they_are_resumed) {
    lookAtEachSourceAsItIsStarted();
    mixer->pauseSources({});

    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(source);
    EXPECT_TRUE(nothingDecoded(*source));

    mixer->resumeSources();
    mixer->render();
    EXPECT_TRUE(heard(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, looping_sound_started_out_of_hearing_has_nothing_decoded_until_the_listener_comes_within_it) {
    lookAtEachSourceAsItIsStarted();
    listener = glm::vec3(100.0f, 0.0f, 0.0f);

    auto source = mixer->playIncremental(clip(), AudioType::Sound, std::nullopt, 1.0f, true, glm::vec3(0.0f), SoundDistances {1.0f, 10.0f});
    ASSERT_TRUE(source);
    EXPECT_TRUE(nothingDecoded(*source));

    listener = glm::vec3(0.0f);
    mixer->render();
    EXPECT_TRUE(heard(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, sound_stopped_before_it_was_ever_heard_has_nothing_decoded_and_ends) {
    lookAtEachSourceAsItIsStarted();
    mixer->setFocusLost(true);
    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(source);

    source->stop();
    mixer->render();
    mixer->setFocusLost(false);
    mixer->render();

    EXPECT_TRUE(nothingDecoded(*source));
    EXPECT_FALSE(source->isPlaying());
}

// Whoever plays a sound may keep its source for as long as it likes. Its
// mixer's feed is stopped with the mixer all the same: nothing moves a kept
// source on once the mixer has gone, nothing more is asked of the workers
// or the device for it, and nothing is decoded for it once a job it had
// running as the mixer went has stopped, whatever is asked of it. That job
// is cancelled as the mixer goes and stops once the run it is decoding is
// done.

TEST_F(MixerOfSoundsDecodedAsTheyPlay, kept_source_of_a_sound_playing_as_its_mixer_goes_ends_with_it) {
    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(heard(*source));

    mixer.reset();
    letWorkersFinish();

    source->render();
    EXPECT_FALSE(source->isPlaying());
    EXPECT_NE(AL_PLAYING, stateOf(*source));
    EXPECT_TRUE(nothingMoreDecoded(*source));
    source->play();
    source->setPitch(1.5f);
    EXPECT_TRUE(nothingMoreDecoded(*source, 200));
    EXPECT_NE(AL_PLAYING, stateOf(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, kept_source_of_a_sound_paused_as_its_mixer_goes_ends_and_is_not_gone_on_with) {
    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(heard(*source));
    source->pause();

    mixer.reset();
    letWorkersFinish();

    source->render();
    EXPECT_FALSE(source->isPlaying());
    source->resume();
    EXPECT_TRUE(nothingMoreDecoded(*source, 1000));
    EXPECT_NE(AL_PLAYING, stateOf(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, kept_source_of_a_sound_stopped_before_its_mixer_goes_stays_ended) {
    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(heard(*source));
    source->stop();
    mixer->render();

    mixer.reset();
    letWorkersFinish();

    source->render();
    EXPECT_FALSE(source->isPlaying());
    EXPECT_TRUE(nothingMoreDecoded(*source, 500));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, kept_source_whose_job_is_held_as_its_mixer_goes_has_nothing_more_decoded_once_the_job_is_let_go) {
    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(heard(*source));
    // The next job waits in the sound, on its worker.
    sound->hold(true);
    for (int i = 0; i < 4000 && !sound->held(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(sound->held());
    const auto jobsThen = source->incrementalStats().jobs;

    mixer.reset();
    sound->hold(false);
    letWorkersFinish();

    source->render();
    EXPECT_FALSE(source->isPlaying());
    EXPECT_TRUE(nothingMoreDecoded(*source));
    EXPECT_EQ(jobsThen, source->incrementalStats().jobs);
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, kept_source_of_a_sound_playing_as_the_workers_shut_down_and_then_its_mixer_goes_ends_with_the_mixer) {
    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(heard(*source));

    // As the engine goes: its workers first, then its audio.
    jobs->shutdown();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    mixer.reset();

    source->render();
    EXPECT_FALSE(source->isPlaying());
    EXPECT_NE(AL_PLAYING, stateOf(*source));
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, kept_source_asks_nothing_of_the_workers_once_its_mixer_and_they_have_gone) {
    auto source = mixer->playIncremental(clip(), AudioType::Music, std::nullopt);
    ASSERT_TRUE(heard(*source));

    mixer.reset();
    jobs.reset();

    // Its device would have run out and been given more by now.
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    source->resume();
    source->setPitch(1.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    source->render();
    EXPECT_FALSE(source->isPlaying());
    // Let go, it has no job to cancel with workers that are gone.
    source.reset();
}

TEST_F(MixerOfSoundsDecodedAsTheyPlay, kept_sources_of_mixer_after_mixer_each_end_with_their_own) {
    std::vector<std::shared_ptr<AudioSource>> kept;
    for (int i = 0; i < 20; ++i) {
        auto shortLived = std::make_unique<AudioMixer>(options, context);
        kept.push_back(shortLived->playIncremental(clip(), AudioType::Music, std::nullopt));
        ASSERT_TRUE(kept.back());
        // Some go as soon as they are started, their first job in hand; others once they are heard.
        if (i % 2 == 1) {
            ASSERT_TRUE(heard(*kept.back()));
        }
    }
    std::vector<int> jobsThen;
    for (auto &source : kept) {
        source->render();
        EXPECT_FALSE(source->isPlaying());
        jobsThen.push_back(source->incrementalStats().jobs);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    for (size_t i = 0; i < kept.size(); ++i) {
        EXPECT_EQ(jobsThen[i], kept[i]->incrementalStats().jobs) << "source " << i;
        EXPECT_NE(AL_PLAYING, stateOf(*kept[i])) << "source " << i;
    }
}
