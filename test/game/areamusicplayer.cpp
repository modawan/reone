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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/audio.h"
#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/audio/clip.h"
#include "reone/audio/context.h"
#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/areamusicplayer.h"
#include "reone/game/game.h"
#include "reone/game/musictrack.h"
#include "reone/game/object/area.h"
#include "reone/resource/2da.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/resources.h"
#include "reone/system/jobs.h"
#include "reone/system/stream/memoryoutput.h"

#include "al.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

void reone::game::TestGameModule::updateMusic(Game &game, float frameTime) {
    game.updateMusic(frameTime);
}

namespace {

struct MusicFixture {
    MusicFixture() {
        engine.init();
        game = std::make_unique<Game>(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
        ON_CALL(engine.sceneModule().graphs(), get(_))
            .WillByDefault(ReturnRef(sceneGraph));
        // An area plays row 2 by day unless its ARE says otherwise.
        ON_CALL(engine.resourceModule().twoDas(), get("ambientmusic"))
            .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                       .columns({"resource", "stinger1", "stinger2", "stinger3"})
                                                                       .row({"", "", "", ""})
                                                                       .row({"", "", "", ""})
                                                                       .row({"mus_area", "", "", ""})
                                                                       .build())));
        ON_CALL(engine.resourceModule().twoDas(), get("ambientsound"))
            .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                       .columns({"resource"})
                                                                       .build())));
        // Each track the mixer is asked for plays until it is stopped.
        auto newTrack = [](std::vector<std::shared_ptr<audio::AudioSource>> &list) {
            auto track = std::make_shared<audio::AudioSource>(audio::silentClip());
            track->startPaused();
            list.push_back(track);
            return track;
        };
        ON_CALL(engine.audioModule().mixer(), playPending(_, audio::AudioType::Music, _, _, _, _, _, _))
            .WillByDefault(InvokeWithoutArgs([this, newTrack]() { return newTrack(tracks); }));
        ON_CALL(engine.audioModule().mixer(), play(_, audio::AudioType::Sound, _, _, _, _, _, _))
            .WillByDefault(InvokeWithoutArgs([this, newTrack]() { return newTrack(sounds); }));
    }

    void advanceClock(uint32_t milliseconds) {
        static_cast<MockClock &>(engine.services().system.clock).now += uint64_t {milliseconds} * 1000;
    }

    TestEngine engine;
    StubConsole console;
    std::unique_ptr<Game> game;
    NiceMock<scene::MockSceneGraph> sceneGraph;
    std::vector<std::shared_ptr<audio::AudioSource>> tracks;
    std::vector<std::shared_ptr<audio::AudioSource>> sounds;
};

} // namespace

// Leaving an area ends its track, which nothing would fade while the next
// area loads. Arriving in the next one starts that area's music.
TEST(AreaMusicPlayer, ends_an_area_s_track_when_it_is_left_and_starts_the_next_area_s_on_arrival) {
    // given an area whose music plays
    MusicFixture fixture;
    AreaMusicPlayer player(fixture.engine.services());
    player.init(false);
    player.load(fixture.game->newArea());
    player.start();
    ASSERT_EQ(1u, fixture.tracks.size());

    // when the area is left
    player.unload();

    // then its track ends
    EXPECT_FALSE(fixture.tracks[0]->isPlaying());

    // when the next one is arrived in
    player.load(fixture.game->newArea());
    player.start();

    // then the area's own track starts
    ASSERT_EQ(2u, fixture.tracks.size());
    EXPECT_FALSE(fixture.tracks[0]->isPlaying());
    EXPECT_TRUE(fixture.tracks[1]->isPlaying());
}

// Leaving an area fades the conversation's track out over half a second
// without waiting for it: the fade goes on as the next area loads.
TEST(AreaMusicPlayer, fades_the_conversation_s_track_out_while_the_next_area_loads) {
    // given a conversation's track playing in an area
    MusicFixture fixture;
    AreaMusicPlayer player(fixture.engine.services());
    player.init(false);
    player.load(fixture.game->newArea());
    player.start();
    const size_t soundsBefore = fixture.sounds.size();
    player.playDialogAmbientTrack("dlg_track");
    ASSERT_EQ(soundsBefore + 1, fixture.sounds.size());
    const auto track = fixture.sounds.back();

    // when the area is left, the track still sounds as it fades
    player.unload();
    EXPECT_TRUE(track->isPlaying());
    fixture.advanceClock(250);
    player.updateMusicFade();
    EXPECT_TRUE(track->isPlaying());

    // then it ends once its fade has run
    fixture.advanceClock(250);
    player.updateMusicFade();
    EXPECT_FALSE(track->isPlaying());
}

// A load quicker than the conversation's fade does not carry the track into
// the next area: arriving there ends what is left of it.
TEST(AreaMusicPlayer, ends_what_is_left_of_the_conversation_s_fade_on_arrival) {
    // given a conversation's track fading out from the area just left
    MusicFixture fixture;
    AreaMusicPlayer player(fixture.engine.services());
    player.init(false);
    player.load(fixture.game->newArea());
    player.start();
    const size_t soundsBefore = fixture.sounds.size();
    player.playDialogAmbientTrack("dlg_track");
    ASSERT_EQ(soundsBefore + 1, fixture.sounds.size());
    const auto track = fixture.sounds.back();
    player.unload();
    fixture.advanceClock(100);
    player.updateMusicFade();
    ASSERT_TRUE(track->isPlaying());

    // when the next area is arrived in
    player.load(fixture.game->newArea());
    player.start();

    // then the track ends
    EXPECT_FALSE(track->isPlaying());
}

// An area's track is decoded as it plays, from the track opened for it, and
// nothing of it is kept: a track that has ended and plays again is opened
// again.
TEST(AreaMusicPlayer, plays_an_area_s_track_decoded_as_it_plays_and_opens_it_again_to_play_it_again) {
    // given an area whose track can be opened to be decoded as it plays
    MusicFixture fixture;
    auto &system = fixture.engine.services().system;
    EXPECT_CALL(fixture.engine.resourceModule().audioClips(), open("mus_area"))
        .Times(2)
        .WillRepeatedly(InvokeWithoutArgs([&system]() {
            return std::make_shared<audio::IncrementalClip>("mus_area", std::vector<audio::IncrementalClip::Source> {}, system.jobs, system.clock);
        }));
    std::vector<std::shared_ptr<audio::AudioSource>> played;
    EXPECT_CALL(fixture.engine.audioModule().mixer(), playIncremental(NotNull(), audio::AudioType::Music, std::optional<int>(kMusicSoundGroup), _, false, _, _, _))
        .Times(2)
        .WillRepeatedly(InvokeWithoutArgs([&played]() {
            auto track = std::make_shared<audio::AudioSource>(audio::silentClip());
            track->startPaused();
            played.push_back(track);
            return track;
        }));
    AreaMusicPlayer player(fixture.engine.services());
    player.init(false);
    player.load(fixture.game->newArea());

    // when it is arrived in
    player.start();

    // then the track plays from what was opened
    ASSERT_EQ(1u, played.size());

    // when it ends and the area's delay of five seconds passes
    played[0]->stop();
    player.update(0.01f);
    player.update(5.0f);

    // then it is opened again and plays from that
    ASSERT_EQ(2u, played.size());
    EXPECT_TRUE(played[1]->isPlaying());
    EXPECT_TRUE(fixture.tracks.empty());
}

// A track plays as it was asked to: of its kind, in its group, looping or
// not. A track with no name plays nothing and opens nothing.
TEST(MusicTrack, plays_a_track_decoded_as_it_plays_as_it_was_asked_to_and_nothing_for_no_name) {
    // given a track that can be opened to be decoded as it plays
    MusicFixture fixture;
    auto &system = fixture.engine.services().system;
    EXPECT_CALL(fixture.engine.resourceModule().audioClips(), open("mus_loop")).WillOnce(InvokeWithoutArgs([&system]() {
        return std::make_shared<audio::IncrementalClip>("mus_loop", std::vector<audio::IncrementalClip::Source> {}, system.jobs, system.clock);
    }));
    EXPECT_CALL(fixture.engine.resourceModule().audioClips(), open("")).Times(0);
    auto track = std::make_shared<audio::AudioSource>(audio::silentClip());
    EXPECT_CALL(fixture.engine.audioModule().mixer(), playIncremental(NotNull(), audio::AudioType::Movie, std::optional<int>(), _, true, _, _, _))
        .WillOnce(Return(track));

    // when it is played looping as movie audio with no group, and a track with no name is played
    auto played = playMusicTrack(fixture.engine.services(), "mus_loop", audio::AudioType::Movie, std::nullopt, true);
    auto none = playMusicTrack(fixture.engine.services(), "", audio::AudioType::Music, kMusicSoundGroup);

    // then the first plays so, and the second is nothing
    EXPECT_EQ(track, played);
    EXPECT_EQ(nullptr, none);
}

// A track that cannot be opened to be decoded as it plays, as where there are
// no workers to decode it on, is asked for whole, as other sounds are.
TEST(AreaMusicPlayer, asks_for_a_track_whole_that_cannot_be_opened_to_be_decoded_as_it_plays) {
    // given an area whose track cannot be opened to be decoded as it plays
    MusicFixture fixture;
    EXPECT_CALL(fixture.engine.resourceModule().audioClips(), open("mus_area")).WillOnce(Return(nullptr));
    EXPECT_CALL(fixture.engine.audioModule().mixer(), playIncremental(_, _, _, _, _, _, _, _)).Times(0);
    AreaMusicPlayer player(fixture.engine.services());
    player.init(false);
    player.load(fixture.game->newArea());

    // when it is arrived in
    player.start();

    // then the track is asked for whole and plays
    ASSERT_EQ(1u, fixture.tracks.size());
    EXPECT_TRUE(fixture.tracks[0]->isPlaying());
}

namespace {

// An area whose ambient loop plays through a real mixer, from clips whose
// decoding a test ends when it likes. By day the loop is "amb_day" at half
// the loudest volume, by night "amb_night".
class AmbientLoopTest : public Test {
protected:
    struct Request {
        std::string resRef;
        // The test keeps no hold on the clip, to see it let go of.
        std::weak_ptr<audio::TestPendingClip> clip;
    };

    void SetUp() override {
        if (!audio::openTestContext(openAL)) {
            GTEST_SKIP() << "no OpenAL device opens";
        }
        auto &resources = fixture.engine.resourceModule();
        ON_CALL(resources.twoDas(), get("ambientsound"))
            .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                       .columns({"resource"})
                                                                       .row({""})
                                                                       .row({"amb_day"})
                                                                       .row({"amb_night"})
                                                                       .row({"amb_other"})
                                                                       .build())));
        ON_CALL(resources.audioClips(), request(_)).WillByDefault(Invoke([this](const std::string &resRef) {
            auto clip = std::make_shared<audio::TestPendingClip>();
            if (resRef.rfind("amb_", 0) == 0) {
                requests.push_back(Request {resRef, clip});
            }
            return clip;
        }));
        ON_CALL(fixture.engine.audioModule().mixer(), playPending(_, audio::AudioType::Sound, _, _, _, _, _, _))
            .WillByDefault(Invoke([this](auto clip, auto type, auto group, float gain, bool loop, auto position, auto distances, auto variance) {
                ambient = mixer.playPending(std::move(clip), type, group, gain, loop, position, distances, variance);
                return ambient;
            }));
        // The loop is never decoded where it is asked for.
        EXPECT_CALL(resources.audioClips(), get(_)).Times(0);

        player.init(false);
        arrive();
    }

    void arrive() {
        area = fixture.game->newArea();
        area->setAmbientSoundDayVolume(50);
        area->setAmbientSoundNightVolume(100);
        player.load(area);
        player.start();
    }

    // A frame: the game's update, then the sounds'.
    void frame(uint32_t milliseconds = 0) {
        fixture.advanceClock(milliseconds);
        player.update(milliseconds / 1000.0f);
        mixer.render();
    }

    void frames(int count) {
        for (int i = 0; i < count; ++i) {
            frame();
        }
    }

    void endDecoding(size_t request, std::shared_ptr<audio::AudioClip> clip) {
        auto pending = requests.at(request).clip.lock();
        ASSERT_TRUE(pending);
        pending->result = std::move(clip);
    }

    bool isHeard() const {
        ALint state = 0;
        alGetSourcei(ambient->alSource(), AL_SOURCE_STATE, &state);
        return state == AL_PLAYING;
    }

    float gain() const {
        ALfloat value = 0.0f;
        alGetSourcef(ambient->alSource(), AL_GAIN, &value);
        return value;
    }

    // Goes first, so that it outlives every source.
    audio::Context openAL;
    MusicFixture fixture;
    audio::AudioOptions options;
    NiceMock<audio::MockContext> context;
    audio::AudioMixer mixer {options, context};
    AreaMusicPlayer player {fixture.engine.services()};
    std::shared_ptr<Area> area;
    std::vector<Request> requests;
    /** The loop the mixer played last. */
    std::shared_ptr<audio::AudioSource> ambient;
};

} // namespace

TEST_F(AmbientLoopTest, is_heard_once_its_clip_is_decoded_at_the_volume_the_area_has_by_then) {
    ASSERT_EQ(1u, requests.size());
    EXPECT_EQ("amb_day", requests[0].resRef);
    frames(3);
    EXPECT_TRUE(ambient->isPlaying());
    EXPECT_FALSE(isHeard());
    const float half = gain();

    area->setAmbientSoundDayVolume(100);
    player.ambientDayVolumeChanged(*area);
    endDecoding(0, audio::silentClip());
    frames(3);

    EXPECT_TRUE(isHeard());
    EXPECT_TRUE(ambient->isLooping());
    EXPECT_GT(half, 0.0f);
    EXPECT_FLOAT_EQ(2.0f * half, gain());
    EXPECT_EQ(1u, requests.size());
    // What was decoded from is let go of once the loop has its clip.
    EXPECT_TRUE(requests[0].clip.expired());
}

TEST_F(AmbientLoopTest, a_clip_that_comes_to_nothing_is_not_asked_for_again_until_the_area_asks) {
    for (const auto &nothing : {std::shared_ptr<audio::AudioClip>(), std::make_shared<audio::AudioClip>()}) {
        const size_t asked = requests.size();
        endDecoding(asked - 1, nothing);
        frames(100);
        EXPECT_EQ(asked, requests.size());
        EXPECT_FALSE(ambient && ambient->isPlaying());

        player.playAmbientSound(*area, true);
        EXPECT_EQ(asked + 1, requests.size());
    }
    endDecoding(2, audio::silentClip());
    frames(2);
    EXPECT_TRUE(isHeard());
}

// The decoding ends as the sounds are updated, after the game. What the next
// frame asks for before it updates the music must not be answered with it.
TEST_F(AmbientLoopTest, a_failure_not_yet_noticed_does_not_answer_for_what_is_asked_next) {
    endDecoding(0, nullptr);
    mixer.render();
    player.playAmbientSound(*area, true);
    frames(2);
    ASSERT_EQ(2u, requests.size());
    EXPECT_EQ("amb_day", requests[1].resRef);

    endDecoding(1, nullptr);
    mixer.render();
    player.setNight(true);
    frames(2);
    ASSERT_EQ(3u, requests.size());
    EXPECT_EQ("amb_night", requests[2].resRef);
}

TEST_F(AmbientLoopTest, a_loop_stopped_by_the_mixer_goes_on_from_the_clip_already_asked_for) {
    mixer.stopAll();
    frames(3);
    EXPECT_TRUE(ambient->isPlaying());

    endDecoding(0, audio::silentClip());
    frames(2);

    EXPECT_TRUE(isHeard());
    EXPECT_EQ(1u, requests.size());
}

// A fade runs by the clock from when it was asked for, heard or not, and a
// clip that comes during it is heard from where the fade has got to.
TEST_F(AmbientLoopTest, turned_off_while_its_clip_is_decoded_it_fades_by_the_clock_and_ends) {
    const float full = gain();
    player.playAmbientSound(*area, false);
    frame(3000);
    endDecoding(0, audio::silentClip());
    frame();
    EXPECT_TRUE(isHeard());
    EXPECT_FLOAT_EQ(full / 2.0f, gain());

    frame(2999);
    EXPECT_TRUE(ambient->isPlaying());
    frame(1);
    EXPECT_FALSE(ambient->isPlaying());
    frames(3);
    EXPECT_EQ(1u, requests.size());
}

// While a transition waits, the game only advances fades before the mixer renders.
TEST_F(AmbientLoopTest, a_loop_decoded_while_the_transition_waits_plays_at_its_faded_volume) {
    const float full = gain();
    player.playAmbientSound(*area, false);
    frame();

    fixture.advanceClock(3000);
    endDecoding(0, audio::silentClip());
    player.updateMusicFade();
    mixer.render();
    EXPECT_TRUE(isHeard());
    EXPECT_FLOAT_EQ(full / 2.0f, gain());

    fixture.advanceClock(3000);
    player.updateMusicFade();
    mixer.render();
    EXPECT_FALSE(ambient->isPlaying());
    EXPECT_FALSE(isHeard());
    EXPECT_EQ(1u, requests.size());
}

TEST_F(AmbientLoopTest, a_loop_decoded_after_its_fade_ends_does_not_start_while_the_transition_waits) {
    player.playAmbientSound(*area, false);
    frame();

    fixture.advanceClock(6001);
    endDecoding(0, audio::silentClip());
    player.updateMusicFade();
    mixer.render();
    EXPECT_FALSE(ambient->isPlaying());
    EXPECT_FALSE(isHeard());
    EXPECT_EQ(1u, requests.size());
}

TEST_F(AmbientLoopTest, a_track_replaced_while_it_is_decoded_gives_way_to_the_new_one) {
    const float half = gain();
    // given the day's track replaced, then night falling over its successor
    area->setAmbientSoundDayTrack(3);
    player.ambientDayTrackChanged(*area);
    frame(5999);
    EXPECT_EQ(1u, requests.size());
    frame(1);
    ASSERT_EQ(2u, requests.size());
    EXPECT_EQ("amb_other", requests[1].resRef);
    EXPECT_TRUE(requests[0].clip.expired());

    player.setNight(true);
    frame(6000);

    // then only the night's is decoded, and heard at the night's volume
    ASSERT_EQ(3u, requests.size());
    EXPECT_EQ("amb_night", requests[2].resRef);
    EXPECT_TRUE(requests[1].clip.expired());
    endDecoding(2, audio::silentClip());
    frames(2);
    EXPECT_TRUE(isHeard());
    EXPECT_FLOAT_EQ(2.0f * half, gain());
}

TEST_F(AmbientLoopTest, leaving_the_area_lets_go_of_the_clip_being_decoded) {
    const auto left = ambient;
    player.unload();
    EXPECT_FALSE(left->isPlaying());
    EXPECT_TRUE(requests[0].clip.expired());
    frames(3);
    EXPECT_EQ(1u, requests.size());

    arrive();
    ASSERT_EQ(2u, requests.size());
    endDecoding(1, audio::silentClip());
    frames(2);
    EXPECT_TRUE(isHeard());
    EXPECT_FALSE(left->isPlaying());
}

// Workers that have no room for the loop's clip are offered it for as long as
// a clip waits for room. It is then given up, and they are not offered it
// again until the area asks again.
TEST_F(AmbientLoopTest, a_clip_the_workers_have_no_room_for_is_given_up_once) {
    player.unload();
    JobServiceOptions full;
    full.maxPending = {0, 0, 0};
    JobService jobs(full);
    resource::ErfWriter erf;
    erf.add(resource::ErfWriter::Resource {"amb_day", resource::ResType::Wav, ByteBuffer(1)});
    ByteBuffer bytes;
    MemoryOutputStream stream(bytes);
    erf.save(resource::ErfWriter::FileType::ERF, stream);
    resource::Resources ordinary;
    ordinary.addMemERF(std::move(bytes), resource::ResourceOwner::Global);
    resource::Resources streams;
    resource::AudioClips clips(ordinary, streams, &jobs, &fixture.engine.services().system.clock);
    ON_CALL(fixture.engine.resourceModule().audioClips(), request("amb_day"))
        .WillByDefault(Invoke([&clips](const std::string &resRef) { return clips.request(resRef); }));

    arrive();
    frame(4999);
    EXPECT_TRUE(ambient->isPlaying());
    for (int second = 0; second < 60; ++second) {
        frame(1000);
    }
    EXPECT_FALSE(ambient);
    EXPECT_EQ(1u, jobs.stats().refused);

    player.playAmbientSound(*area, true);
    EXPECT_TRUE(ambient->isPlaying());
    EXPECT_EQ(2u, jobs.stats().refused);

    // The clip goes before the workers it was asked of.
    player.unload();
}

namespace {

// A track decoded as it plays that the device never starts on, as when the
// device has dropped out. It plays until it is stopped.
std::shared_ptr<audio::AudioSource> unheardTrack(const std::string &name, SystemServices &system) {
    auto clip = std::make_shared<audio::IncrementalClip>(name, std::vector<audio::IncrementalClip::Source> {}, system.jobs, system.clock);
    auto track = std::make_shared<audio::AudioSource>(clip, nullptr);
    track->startPaused();
    return track;
}

std::shared_ptr<audio::IncrementalClip> openedTrack(const std::string &name, SystemServices &system) {
    return std::make_shared<audio::IncrementalClip>(name, std::vector<audio::IncrementalClip::Source> {}, system.jobs, system.clock);
}

} // namespace

// An area's track that ends without ever sounding could not play, and is tried
// again after ten seconds, not after the area's delay of five.
TEST(AreaMusicPlayer, tries_a_track_that_ended_without_sounding_again_after_ten_seconds_and_not_after_the_area_s_delay) {
    // given an area whose track plays but does not sound
    MusicFixture fixture;
    auto &system = fixture.engine.services().system;
    ON_CALL(fixture.engine.resourceModule().audioClips(), open("mus_area")).WillByDefault(InvokeWithoutArgs([&system]() {
        return openedTrack("mus_area", system);
    }));
    std::vector<std::shared_ptr<audio::AudioSource>> played;
    ON_CALL(fixture.engine.audioModule().mixer(), playIncremental(_, audio::AudioType::Music, _, _, _, _, _, _))
        .WillByDefault(InvokeWithoutArgs([&system, &played]() {
            played.push_back(unheardTrack("mus_area", system));
            return played.back();
        }));
    AreaMusicPlayer player(fixture.engine.services());
    player.init(false);
    player.load(fixture.game->newArea());
    player.start();
    ASSERT_EQ(1u, played.size());

    // when it ends unheard and the area's delay passes
    played[0]->stop();
    player.update(0.01f);
    player.update(5.0f);

    // then it has not been tried again
    EXPECT_EQ(1u, played.size());

    // when ten seconds have passed
    player.update(5.0f);

    // then it is tried again
    EXPECT_EQ(2u, played.size());
}

// Menu music whose track ends without ever sounding, as when the device has
// dropped out, is tried again after ten seconds and not at every frame.
TEST(MenuMusic, tries_a_track_that_ended_without_sounding_again_after_ten_seconds_and_not_at_every_frame) {
    // given menu music whose track plays but does not sound
    MusicFixture fixture;
    auto &system = fixture.engine.services().system;
    ON_CALL(fixture.engine.resourceModule().audioClips(), open("mus_menu")).WillByDefault(InvokeWithoutArgs([&system]() {
        return openedTrack("mus_menu", system);
    }));
    std::vector<std::shared_ptr<audio::AudioSource>> played;
    ON_CALL(fixture.engine.audioModule().mixer(), playIncremental(_, audio::AudioType::Music, _, _, _, _, _, _))
        .WillByDefault(InvokeWithoutArgs([&system, &played]() {
            played.push_back(unheardTrack("mus_menu", system));
            return played.back();
        }));
    fixture.game->playMusic("mus_menu");
    TestGameModule::updateMusic(*fixture.game, 0.0f);
    ASSERT_EQ(1u, played.size());

    // when it ends unheard and frames go by for nine and a half seconds
    played[0]->stop();
    for (int i = 0; i < 19; ++i) {
        TestGameModule::updateMusic(*fixture.game, 0.5f);
    }

    // then it has not been tried again
    EXPECT_EQ(1u, played.size());

    // when another second goes by
    TestGameModule::updateMusic(*fixture.game, 0.5f);
    TestGameModule::updateMusic(*fixture.game, 0.5f);

    // then it is tried again
    EXPECT_EQ(2u, played.size());
}

// Menu music that was heard starts again as soon as it ends.
TEST(MenuMusic, starts_a_track_that_was_heard_again_as_soon_as_it_ends) {
    // given menu music that plays and is heard
    MusicFixture fixture;
    auto &system = fixture.engine.services().system;
    ON_CALL(fixture.engine.resourceModule().audioClips(), open("mus_menu")).WillByDefault(InvokeWithoutArgs([&system]() {
        return openedTrack("mus_menu", system);
    }));
    std::vector<std::shared_ptr<audio::AudioSource>> played;
    ON_CALL(fixture.engine.audioModule().mixer(), playIncremental(_, audio::AudioType::Music, _, _, _, _, _, _))
        .WillByDefault(InvokeWithoutArgs([&played]() {
            auto track = std::make_shared<audio::AudioSource>(audio::silentClip());
            track->startPaused();
            played.push_back(track);
            return track;
        }));
    fixture.game->playMusic("mus_menu");
    TestGameModule::updateMusic(*fixture.game, 0.0f);
    ASSERT_EQ(1u, played.size());

    // when it ends
    played[0]->stop();
    TestGameModule::updateMusic(*fixture.game, 0.016f);

    // then it starts again at once
    EXPECT_EQ(2u, played.size());
}
