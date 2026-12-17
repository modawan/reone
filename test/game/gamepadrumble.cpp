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

#include <map>
#include <memory>

#include "reone/game/game.h"
#include "reone/game/gamepadrumble.h"
#include "reone/resource/2da.h"

#include "../fixtures/engine.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

using testing::NiceMock;
using testing::Return;

TEST(GamepadRumble, pattern_goes_in_a_line_between_points_and_ends_at_the_last) {
    // It rises on the left and falls on the right over a second.
    NiceMock<MockTwoDAs> twoDas;
    ON_CALL(twoDas, get("rumble"))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"looping", "lsamples", "rsamples",
                          "lmagnitude1", "ltime1", "rmagnitude1", "rtime1",
                          "lmagnitude2", "ltime2", "rmagnitude2", "rtime2"})
                .row({"0", "2", "2", "0", "0", "1", "0", "1", "1", "0", "1"})
                .build())));
    GamepadRumble rumble(twoDas);

    EXPECT_TRUE(rumble.play(0));

    rumble.update(0.25f);
    EXPECT_FLOAT_EQ(0.25f, rumble.strength().x);
    EXPECT_FLOAT_EQ(0.75f, rumble.strength().y);

    rumble.update(0.75f);
    EXPECT_EQ(glm::vec2(0.0f), rumble.strength());
}

TEST(GamepadRumble, looping_pattern_plays_once_until_stopped) {
    // It holds the right at a fifth.
    NiceMock<MockTwoDAs> twoDas;
    ON_CALL(twoDas, get("rumble"))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"looping", "lsamples", "rsamples",
                          "rmagnitude1", "rtime1", "rmagnitude2", "rtime2"})
                .row({"1", "0", "2", "0.2", "0", "0.2", "1"})
                .build())));
    GamepadRumble rumble(twoDas);

    EXPECT_TRUE(rumble.play(0));
    EXPECT_FALSE(rumble.play(0));
    EXPECT_FALSE(rumble.play(1));

    rumble.update(5.5f);
    EXPECT_FLOAT_EQ(0.2f, rumble.strength().y);

    EXPECT_TRUE(rumble.stop(0));
    EXPECT_FALSE(rumble.stop(0));
    EXPECT_EQ(glm::vec2(0.0f), rumble.strength());
}

TEST(GamepadRumble, a_row_names_a_pattern_and_maybe_a_cutoff) {
    const auto table = TwoDA::Builder()
                           .columns({"rumblepattern", "rumblecutoff"})
                           .row({"17", "20"})
                           .row({"3", ""})
                           .row({"", "20"})
                           .row({"****", "****"})
                           .build();

    const auto both = readRumbleCue(*table, 0);
    ASSERT_TRUE(both);
    EXPECT_EQ(17, both->pattern);
    EXPECT_FLOAT_EQ(20.0f, both->cutoff);
    const auto noCutoff = readRumbleCue(*table, 1);
    ASSERT_TRUE(noCutoff);
    EXPECT_FLOAT_EQ(10.0f, noCutoff->cutoff);
    EXPECT_FALSE(readRumbleCue(*table, 2));
    EXPECT_FALSE(readRumbleCue(*table, 3));
}

namespace {

// A game in play, whose only pattern holds the left motor at full, and a
// party leader at the origin.
struct RumbleInPlay : testing::Test {
    TestEngine engine;
    StubConsole console;
    std::unique_ptr<Game> game;

    void SetUp() override {
        engine.init();
        EXPECT_CALL(engine.resourceModule().twoDas(), get(testing::_)).Times(testing::AnyNumber());
        EXPECT_CALL(engine.resourceModule().twoDas(), get("rumble"))
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
                TwoDA::Builder()
                    .columns({"looping", "lsamples", "rsamples", "lmagnitude1", "ltime1", "lmagnitude2", "ltime2"})
                    .row({"1", "2", "0", "1", "0", "1", "1"})
                    .build())));
        game = std::make_unique<Game>(GameID::KotOR, "", engine.options(), engine.services(), console);
        auto leader = game->newCreature();
        game->party().addAvailableMember(0, leader);
        game->party().addMember(0, leader);
        TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGame));
    }

    float leftMotor() const { return game->rumbleStrength().x; }
};

} // namespace

TEST_F(RumbleInPlay, weakens_over_the_farther_half_of_the_way_to_the_cutoff) {
    // How far it is, of a cutoff of 10 metres, and what is left of it.
    for (const auto &[distance, strength] : std::map<float, float> {{4.0f, 1.0f}, {7.5f, 0.5f}, {10.0f, 0.0f}, {11.0f, 0.0f}}) {
        game->playRumbleNear({0, 10.0f}, glm::vec3(distance, 0.0f, 0.0f));
        EXPECT_FLOAT_EQ(strength, leftMotor()) << distance;
        game->rumble().stopAll();
    }
}

TEST_F(RumbleInPlay, follows_the_option_and_rests_while_the_world_is_held_or_covered) {
    ASSERT_TRUE(game->rumble().play(0));
    EXPECT_FLOAT_EQ(1.0f, leftMotor());

    engine.options().game.rumble = 50;
    EXPECT_FLOAT_EQ(0.5f, leftMotor());

    // A pause takes hold at the end of a frame.
    game->setPaused(true);
    game->update(0.0f);
    EXPECT_FLOAT_EQ(0.0f, leftMotor());
    game->setPaused(false);
    game->update(0.0f);
    EXPECT_FLOAT_EQ(0.5f, leftMotor());

    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGameMenu));
    EXPECT_FLOAT_EQ(0.0f, leftMotor());
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGame));

    game->globalFade().request(GlobalFade::Direction::Out, 0.0f, 1.0f, glm::vec3(0.0f));
    game->globalFade().update(0.5f);
    EXPECT_FLOAT_EQ(0.0f, leftMotor());
}

TEST_F(RumbleInPlay, ends_as_the_module_is_left) {
    TestGameModule::setActiveModule(*game, true);
    ASSERT_TRUE(game->rumble().play(0));

    TestGameModule::retireActiveModule(*game);

    EXPECT_FALSE(game->rumble().stop(0)) << "it no longer plays";
}
