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

#include "reone/game/game.h"
#include "reone/input/event.h"

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/movie.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

namespace {

class MovieQueue : public Test {
protected:
    TestEngine engine;
    StubConsole console;
    std::unique_ptr<Game> game;

    void SetUp() override {
        engine.init();
        ON_CALL(engine.resourceModule().movies(), exists(_)).WillByDefault(Return(true));
        game = std::make_unique<Game>(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    }

    // The movies folder plays \p name as the returned movie.
    std::shared_ptr<NiceMock<movie::MockMovie>> supply(const std::string &name) {
        auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
        EXPECT_CALL(engine.resourceModule().movies(), get(name)).WillOnce(Return(movie));
        return movie;
    }

    // \p movie ends, and the next frame starts the movie queued after it.
    void end(NiceMock<movie::MockMovie> &movie) {
        ON_CALL(movie, isFinished()).WillByDefault(Return(true));
        game->update(0.1f);
    }

    void pressEscape(bool repeat) {
        game->handle(input::Event::newKeyDown({true, input::KeyCode::Escape, 0, repeat}));
    }
};

TEST_F(MovieQueue, script_movies_play_before_a_transitions_movies) {
    auto first = supply("script1");
    auto second = supply("script2");
    auto transition = supply("transit");

    // A transition scheduled with a movie leaves it waiting for its load.
    game->scheduleModuleTransitionWithMovies("nextmodule", "", {"Transit"});
    EXPECT_FALSE(game->movie());

    // The script's queue plays ahead of it, in the order queued.
    game->queueMovie("Script1", true);
    game->queueMovie("Script2", true);
    EXPECT_TRUE(game->playMovieQueue());
    EXPECT_EQ(first, game->movie());
    end(*first);
    EXPECT_EQ(second, game->movie());
    end(*second);
    EXPECT_EQ(transition, game->movie());
}

TEST_F(MovieQueue, unskippable_movie_plays_to_its_end_and_held_escape_skips_one_movie) {
    auto locked = supply("locked");
    auto first = supply("open1");
    auto second = supply("open2");
    game->queueMovie("locked", false);
    game->queueMovie("open1", true);
    game->queueMovie("open2", true);
    ASSERT_TRUE(game->playMovieQueue());
    ASSERT_EQ(locked, game->movie());

    // Neither Escape nor a click ends the movie queued as unskippable.
    EXPECT_CALL(*locked, finish()).Times(0);
    pressEscape(false);
    game->handle(input::Event::newMouseButtonDown({input::MouseButton::Left, true, 1, 10, 10}));
    game->handle(input::Event::newMouseButtonUp({input::MouseButton::Left, false, 1, 10, 10}));
    EXPECT_EQ(locked, game->movie());
    end(*locked);
    ASSERT_EQ(first, game->movie());

    // Escape ends the next one; held down, it ends no more of them.
    EXPECT_CALL(*first, finish()).Times(1);
    pressEscape(false);
    end(*first);
    ASSERT_EQ(second, game->movie());
    EXPECT_CALL(*second, finish()).Times(0);
    pressEscape(true);
    pressEscape(true);
    EXPECT_EQ(second, game->movie());
    Mock::VerifyAndClearExpectations(second.get());
    EXPECT_CALL(*second, finish()).Times(1);
    pressEscape(false);
}

} // namespace
