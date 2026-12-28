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

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

void reone::game::TestGameModule::updateDeferredAutoPause(Game &game, float dt) {
    game.updateDeferredAutoPause(dt);
}

void reone::game::TestGameModule::setPartyCombatMode(Game &game, bool combatMode) {
    game._partyCombatMode = combatMode;
}

std::shared_ptr<Object> reone::game::TestGameModule::takeSightedTarget(
    Game &game,
    const std::vector<std::shared_ptr<Object>> &enemiesInView,
    const Creature &leader,
    const Area &area) {

    // Each enemy is listed as seen, the first nearest.
    game._nearestObjects.clear();
    for (size_t i = 0; i < enemiesInView.size(); ++i) {
        Game::NearestObject entry;
        entry.object = RuntimeObjectRef<Object>(enemiesInView[i]);
        entry.inCone = true;
        entry.hostile = true;
        entry.seen = true;
        entry.distance2 = static_cast<float>(i + 1);
        game._nearestObjects.push_back(std::move(entry));
    }
    Game::TargetPass pass;
    game.takeSightedTarget(pass, !enemiesInView.empty(), false, leader, area, 0.1f);
    return pass.target;
}

namespace {

class AutoPauseTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        EXPECT_CALL(_engine.sceneModule().graphs(), get(_)).Times(AnyNumber()).WillRepeatedly(ReturnRef(_sceneGraph));
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);
        _leader = _game->newCreature();
        _game->party().addMember(kNpcPlayer, _leader);
        _game->party().setPlayer(_leader);
        _game->party().setActualPlayer(_leader);
        _enemy = _game->newCreature();
        _area->add(_enemy);
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));

        AutoPauseOptions options;
        options.enemySighted = true;
        options.endOfCombatRound = true;
        options.actionMenu = true;
        options.partyKilled = true;
        options.mineSighted = true;
        options.newTargetSelected = true;
        _game->setAutoPauseOptions(options);
    }

    std::shared_ptr<Object> pass(bool enemyInView) {
        std::vector<std::shared_ptr<Object>> inView;
        if (enemyInView) {
            inView.push_back(_enemy);
        }
        return TestGameModule::takeSightedTarget(*_game, inView, *_leader, *_area);
    }

    TestEngine _engine;
    StubConsole _console;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Area> _area;
    std::shared_ptr<Creature> _leader;
    std::shared_ptr<Creature> _enemy;
};

TEST_F(AutoPauseTest, after_a_door_an_enemy_sightings_autopause_waits_a_second) {
    _game->delayNextEnemyAutoPause();
    _game->requestAutoPause(AutoPauseReason::EnemySighted);
    EXPECT_FALSE(_game->isPausedAtFrameEnd());

    TestGameModule::updateDeferredAutoPause(*_game, 0.5f);
    EXPECT_FALSE(_game->isPausedAtFrameEnd());

    TestGameModule::updateDeferredAutoPause(*_game, 0.5f);
    EXPECT_TRUE(_game->isPausedAtFrameEnd());
}

TEST_F(AutoPauseTest, after_a_door_other_autopauses_pause_at_once_and_leave_the_wait_for_a_sighting) {
    _game->delayNextEnemyAutoPause();
    _game->requestAutoPause(AutoPauseReason::EndOfCombatRound);
    EXPECT_TRUE(_game->isPausedAtFrameEnd());
    _game->setPausedNow(false);

    // The window is still open for the sighting that follows.
    _game->requestAutoPause(AutoPauseReason::EnemySighted);
    EXPECT_FALSE(_game->isPausedAtFrameEnd());
    TestGameModule::updateDeferredAutoPause(*_game, 1.0f);
    EXPECT_TRUE(_game->isPausedAtFrameEnd());
}

TEST_F(AutoPauseTest, five_seconds_after_a_door_an_enemy_sighting_pauses_at_once) {
    _game->delayNextEnemyAutoPause();
    TestGameModule::updateDeferredAutoPause(*_game, 5.0f);

    _game->requestAutoPause(AutoPauseReason::EnemySighted);

    EXPECT_TRUE(_game->isPausedAtFrameEnd());
}

TEST_F(AutoPauseTest, a_sighting_held_back_by_a_door_is_dropped_if_a_fight_has_started) {
    _game->delayNextEnemyAutoPause();
    _game->requestAutoPause(AutoPauseReason::EnemySighted);
    TestGameModule::setPartyCombatMode(*_game, true);

    TestGameModule::updateDeferredAutoPause(*_game, 1.0f);

    EXPECT_FALSE(_game->isPausedAtFrameEnd());
}

TEST_F(AutoPauseTest, an_enemy_coming_into_view_takes_the_target_and_pauses_play_once) {
    EXPECT_EQ(_enemy, pass(true));
    EXPECT_TRUE(_game->isPausedAtFrameEnd());
    _game->setPausedNow(false);

    // While it stays in view, it is not sighted again.
    EXPECT_EQ(nullptr, pass(true));
    EXPECT_FALSE(_game->isPausedAtFrameEnd());
}

TEST_F(AutoPauseTest, an_enemy_seen_while_paused_is_sighted_when_play_goes_on_without_pausing_it_again) {
    _game->setPausedNow(true);
    EXPECT_EQ(nullptr, pass(true));

    _game->setPausedNow(false);
    EXPECT_EQ(_enemy, pass(true));
    EXPECT_FALSE(_game->isPausedAtFrameEnd());
}

TEST_F(AutoPauseTest, an_enemy_seen_while_paused_that_leaves_view_pauses_play_when_it_comes_back) {
    _game->setPausedNow(true);
    pass(true);
    pass(false);

    _game->setPausedNow(false);
    EXPECT_EQ(_enemy, pass(true));
    EXPECT_TRUE(_game->isPausedAtFrameEnd());
}

} // namespace
