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

// Leaving an area fades its track out over most of a second. Arriving in the
// next one before the fade ends starts that area's music all the same.
TEST(AreaMusicPlayer, starts_an_area_s_music_on_arrival_while_the_last_area_s_track_is_still_fading) {
    // given an area whose music plays; the clock stands still, so a fade
    // never ends
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<scene::MockSceneGraph> sceneGraph;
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
    std::vector<std::shared_ptr<audio::AudioSource>> tracks;
    ON_CALL(engine.audioModule().mixer(), playPending(_, audio::AudioType::Music, _, _, _, _, _, _))
        .WillByDefault(InvokeWithoutArgs([&tracks]() {
            auto track = std::make_shared<audio::AudioSource>(audio::silentClip());
            track->startPaused();
            tracks.push_back(track);
            return track;
        }));
    AreaMusicPlayer player(engine.services());
    player.init(false);
    player.load(game.newArea());
    player.start();
    ASSERT_EQ(1u, tracks.size());

    // when the area is left and the next one arrived in while the track fades
    player.unload();
    ASSERT_TRUE(tracks[0]->isPlaying());
    player.load(game.newArea());
    player.start();

    // then the fading track ends and the area's own starts
    ASSERT_EQ(2u, tracks.size());
    EXPECT_FALSE(tracks[0]->isPlaying());
    EXPECT_TRUE(tracks[1]->isPlaying());
}
