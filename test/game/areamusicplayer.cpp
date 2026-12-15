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

#include "reone/audio/source.h"
#include "reone/game/areamusicplayer.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/resource/2da.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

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
        // Each track the mixer is asked for plays until it is stopped. The
        // area's ambient loop is a sound too, so a test finds the
        // conversation's track as the sound it adds.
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
