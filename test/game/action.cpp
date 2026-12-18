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

#include <cstdint>
#include <limits>
#include <set>
#include <vector>

#include "../fixtures/engine.h"
#include "reone/game/action/attackobject.h"
#include "reone/game/action/followleader.h"
#include "reone/game/action/movetopoint.h"
#include "reone/game/action/randomwalk.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/usetalentonobject.h"
#include "reone/game/action/wait.h"
#include "reone/game/animations.h"
#include "reone/game/attack.h"
#include "reone/game/effect/modifyattacks.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/resource/2da.h"
#include "reone/resource/types.h"
#include "reone/script/executioncontext.h"
#include "reone/system/randomutil.h"

// Attack animation selection stays internal to the action implementation. The
// variant is rolled inside the action, so calling these helpers is the only way
// to exercise a specific roll.
#include "../../src/libs/game/action/attackanimations.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

TEST(CombatRoundReferences, live_participants_resolve_and_reach_execution_state) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    auto action = game.newAction<AttackObjectAction>(target);

    const CombatRound &round = game.combat().addAction(action, *attacker);
    ASSERT_EQ(1u, round.actions.size());
    EXPECT_EQ(attacker, round.actions.front().attacker.resolve());
    EXPECT_EQ(target, round.actions.front().target.resolve());
    // The round runs from the moment it starts.
    EXPECT_TRUE(round.canExecute(*action));
    // Whoever answers starts a round of its own from the beginning.
    game.combat().update(*attacker, 1.0f);
    game.combat().addAction(game.newAction<AttackObjectAction>(attacker), *target);
    ASSERT_EQ(2u, round.actions.size());
    EXPECT_FLOAT_EQ(0.0f, round.actions.back().time);
    EXPECT_EQ(1u, game.combat().roundCount());
}

TEST(CombatRoundReferences, retired_target_prunes_round_and_cancels_without_damage) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    target->setCurrentHitPoints(12);
    auto action = game.newAction<AttackObjectAction>(target);
    const CombatRound &round = game.combat().addAction(action, *attacker);

    game.destroyRuntimeObjectGraph(target);

    ASSERT_TRUE(target);
    EXPECT_FALSE(target->isRuntimeLive());
    EXPECT_FALSE(round.actions.front().target.resolve());
    game.combat().update(*attacker, 0.0f);

    EXPECT_TRUE(action->isCancelled());
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(12, target->currentHitPoints());
    // The attacker's round runs on to its end.
    game.combat().update(*attacker, 3.1f);
    EXPECT_EQ(0u, game.combat().roundCount());
}

TEST(CombatRoundReferences, retired_attacker_prunes_round_despite_strong_storage) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    auto action = game.newAction<AttackObjectAction>(target);
    game.combat().addAction(action, *attacker);

    game.destroyRuntimeObjectGraph(attacker);

    ASSERT_TRUE(attacker);
    EXPECT_FALSE(attacker->isRuntimeLive());
    EXPECT_TRUE(action->isCancelled());
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(0u, game.combat().roundCount());
}

TEST(CombatRoundReferences, dead_but_live_target_is_a_gameplay_condition) {
    TestEngine engine;
    engine.init();
    // Dying reads the effects death keeps and the body's destroy delay.
    ON_CALL(engine.resourceModule().twoDas(), get("removefxondeath"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"label", "effecttype"})
                                                                   .row({"EFFECT_DISGUISE", "62"})
                                                                   .row({"EFFECT_BEAM", "21"})
                                                                   .build())));
    ON_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"destroyobjectdelay"})
                                                                   .row({""})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // The body's destruction is queued on the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    target->setCurrentHitPoints(1);
    auto action = game.newAction<AttackObjectAction>(target);
    const CombatRound &round = game.combat().addAction(action, *attacker);

    target->damage(std::numeric_limits<int>::max(), attacker);
    ASSERT_TRUE(target->isDead());
    ASSERT_TRUE(target->isRuntimeLive());
    game.combat().update(*attacker, 0.0f);

    EXPECT_EQ(target, round.actions.front().target.resolve());
    EXPECT_FALSE(action->isCancelled());
    EXPECT_EQ(1u, game.combat().roundCount());
}

TEST(CombatRoundReferences, action_dependencies_cancel_attack_and_feat_targets) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto attackTarget = game.newCreature();
    auto featTarget = game.newCreature();
    auto attack = game.newAction<AttackObjectAction>(attackTarget);
    auto feat = game.newAction<UseFeatAction>(FeatType::PowerAttack, featTarget);

    game.destroyRuntimeObjectGraph(attackTarget);
    game.destroyRuntimeObjectGraph(featTarget);
    ASSERT_FALSE(attack->runtimeDependenciesLive());
    ASSERT_FALSE(feat->runtimeDependenciesLive());

    attack->execute(attack, *attacker, 0.0f);
    feat->execute(feat, *attacker, 0.0f);

    EXPECT_TRUE(attack->isCancelled());
    EXPECT_TRUE(feat->isCancelled());
    EXPECT_FALSE(attack->target());
    EXPECT_FALSE(feat->target());
}

TEST(CombatRoundReferences, completed_or_dequeued_actions_do_not_keep_rounds_alive) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto queuedAttacker = game.newCreature();
    auto queuedTarget = game.newCreature();
    auto queued = game.newAction<AttackObjectAction>(queuedTarget);
    queuedAttacker->addAction(queued);
    game.combat().addAction(queued, *queuedAttacker);
    ASSERT_EQ(1u, game.combat().roundCount());

    queuedAttacker->clearAllActions(/*force=*/true);
    game.combat().update(*queuedAttacker, 0.0f);

    EXPECT_TRUE(queued->isCancelled());
    EXPECT_TRUE(queued->isCompleted());
    // A cleared command leaves its round running to its normal end.
    EXPECT_EQ(1u, game.combat().roundCount());
    game.combat().update(*queuedAttacker, 3.1f);
    EXPECT_EQ(0u, game.combat().roundCount());

    auto completedAttacker = game.newCreature();
    auto completedTarget = game.newCreature();
    auto completed = game.newAction<AttackObjectAction>(completedTarget);
    game.combat().addAction(completed, *completedAttacker);
    completed->complete();

    game.combat().update(*completedAttacker, 0.0f);
    // A finished command does not end its round early either.
    EXPECT_EQ(1u, game.combat().roundCount());
    game.combat().update(*completedAttacker, 3.1f);

    EXPECT_EQ(0u, game.combat().roundCount());

    auto cancelledAttacker = game.newCreature();
    auto cancelledTarget = game.newCreature();
    auto cancelled = game.newAction<AttackObjectAction>(cancelledTarget);
    game.combat().addAction(cancelled, *cancelledAttacker);
    cancelled->markCancelled();

    game.combat().update(*cancelledAttacker, 0.0f);

    EXPECT_TRUE(cancelled->isCompleted());
    // A cancelled command leaves its round running to its end too.
    EXPECT_EQ(1u, game.combat().roundCount());
    game.combat().update(*cancelledAttacker, 3.1f);
    EXPECT_EQ(0u, game.combat().roundCount());
}

TEST(CombatRoundReferences, the_queue_goes_on_in_the_update_that_ends_the_round) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    attacker->setMaxHitPoints(10);
    attacker->setCurrentHitPoints(10);
    auto target = game.newCreature();
    auto attack = game.newAction<AttackObjectAction>(target);
    game.combat().addAction(attack, *attacker);
    attack->complete();
    // The dispatcher holds the queue until the attack's round ends.
    attacker->addAction(game.newAction<CombatDispatchAction>());
    attacker->addAction(game.newAction<WaitAction>(0.0f));

    attacker->update(2.9f);
    EXPECT_EQ(1u, game.combat().roundCount());
    EXPECT_EQ(2u, attacker->actions().nodes.size());

    attacker->update(0.2f);
    EXPECT_EQ(0u, game.combat().roundCount());
    EXPECT_TRUE(attacker->actions().empty());
}

TEST(CombatRoundReferences, a_master_leaving_the_area_frees_its_partner) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    for (const auto &creature : {attacker, target}) {
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
    }
    auto attack = game.newAction<AttackObjectAction>(target);
    game.combat().addAction(attack, *attacker);
    // The target attacks no one, so the attacker masters it and holds it.
    ASSERT_TRUE(game.combat().engagePhysicalTarget(*attacker, *target, 1500));
    auto answer = game.newAction<AttackObjectAction>(attacker);
    ASSERT_TRUE(game.combat().awaitsRoundPause(*target, *answer));

    game.combat().leaveArea(*attacker);

    EXPECT_FALSE(game.combat().ownsRound(*attacker));
    EXPECT_FALSE(game.combat().awaitsRoundPause(*target, *answer));
}

TEST(CombatRoundReferences, a_partners_own_swing_outlasts_its_masters_round) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto master = game.newCreature();
    auto partner = game.newCreature();
    auto other = game.newCreature();
    for (const auto &creature : {master, partner, other}) {
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
    }
    auto attack = game.newAction<AttackObjectAction>(partner);
    game.combat().addAction(attack, *master);
    ASSERT_TRUE(game.combat().engagePhysicalTarget(*master, *partner, 1500));
    // The partner turns on someone else and swings.
    auto swing = game.newAction<AttackObjectAction>(other);
    game.combat().addAction(swing, *partner);
    game.combat().pauseForSwing(*partner, 1500);

    game.combat().endRound(*master, 0);

    auto next = game.newAction<AttackObjectAction>(other);
    EXPECT_TRUE(game.combat().awaitsRoundPause(*partner, *next));
}

namespace {

// Once its creature owns no round, starts one the way an attack's swing does:
// the attack takes up the round, and the swing holds it for its pause and
// shortens it by as much. Each start records how far the round has already
// run, from what the creature's update had left when it began.
class SwingRoundAction : public reone::game::Action {
public:
    SwingRoundAction(Game &game, ServicesView &services, std::shared_ptr<Creature> target, std::vector<float> &runAtStart) :
        reone::game::Action(game, services, ActionType::Invalid),
        _target(std::move(target)),
        _runAtStart(runAtStart) {
    }

    void execute(std::shared_ptr<reone::game::Action> self, Object &actor, float dt) override {
        auto &attacker = static_cast<Creature &>(actor);
        if (_game.combat().ownsRound(attacker)) {
            return;
        }
        auto attack = _game.newAction<AttackObjectAction>(_target);
        const CombatRound &round = _game.combat().addAction(attack, attacker);
        _game.combat().pauseForSwing(attacker, 1500);
        _game.combat().shortenRounds(attacker, 1500);
        _runAtStart.push_back(1.5f - round.actions.front().pauseRemaining);
        attack->complete();
        complete();
    }

private:
    std::shared_ptr<Creature> _target;
    std::vector<float> &_runAtStart;
};

// When the first two of a creature's back-to-back rounds end, with its first
// update 10 ms long and the rest step seconds each. The first round starts
// between updates, so the rounds end part way through an update.
std::vector<float> backToBackRoundEnds(float step) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    attacker->setMaxHitPoints(10);
    attacker->setCurrentHitPoints(10);
    auto target = game.newCreature();
    std::vector<float> runAtStart;
    auto first = game.newAction<SwingRoundAction>(target, runAtStart);
    first->execute(first, *attacker, 0.0f);
    attacker->addAction(game.newAction<SwingRoundAction>(target, runAtStart));
    attacker->addAction(game.newAction<SwingRoundAction>(target, runAtStart));

    std::vector<float> ends;
    float now = 0.01f;
    attacker->update(now);
    while (ends.size() < 2 && now < 10.0f) {
        const size_t started = runAtStart.size();
        attacker->update(step);
        now += step;
        // A round that starts in the update the last one ended in has run
        // since that end.
        if (runAtStart.size() > started) {
            ends.push_back(now - runAtStart.back());
        }
    }
    return ends;
}

} // namespace

TEST(CombatRoundTiming, back_to_back_rounds_last_as_long_at_any_step) {
    for (const float step : {1.0f / 60.0f, 1.0f / 20.0f}) {
        const auto ends = backToBackRoundEnds(step);
        ASSERT_EQ(2u, ends.size()) << "step " << step;
        // A swing's pause and what is left of its round take 3 s.
        EXPECT_NEAR(3.0f, ends[0], 1e-3f) << "step " << step;
        EXPECT_NEAR(3.0f, ends[1] - ends[0], 1e-3f) << "step " << step;
    }
}

TEST(Action, use_talent_dispatch_to_use_feat) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto sceneGraph = std::make_shared<NiceMock<scene::MockSceneGraph>>();
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault([sceneGraph](const std::string &) -> scene::ISceneGraph & {
            return *sceneGraph;
        });
    auto area = game.newArea();
    auto player = game.newCreature();
    auto target = game.newCreature();
    area->add(player);
    area->add(target);
    auto talent = game.newTalent(TalentType::Feat, static_cast<int>(FeatType::PowerAttack));
    auto action = game.newAction<UseTalentOnObjectAction>(std::move(talent), target, *player);
    auto subAction = action->subAction();
    ASSERT_TRUE(subAction);
    EXPECT_EQ(ActionType::UseFeat, subAction->type());
    EXPECT_EQ(subAction.get(), &action->combatAction());
    EXPECT_TRUE(action->saveFacingState());

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(subAction->isCompleted());

    // Cycle through combat states
    for (int i = 0; i < 10; ++i) {
        action->execute(action, *player, 1.0f);
        game.combat().update(*player, 2.0f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_TRUE(subAction->isCompleted());
}

TEST(Action, use_talent_dispatch_to_cast_spell) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto spell = std::make_shared<Spell>();
    spell->type = SpellType::LightSaberThrow;
    spell->castTime = 1.0f;
    spell->conjTime = 1.0f;

    EXPECT_CALL(engine.gameModule().spells(), get(SpellType::LightSaberThrow))
        .Times(AnyNumber())
        .WillRepeatedly(Return(spell));

    auto sceneGraph = std::make_shared<NiceMock<scene::MockSceneGraph>>();
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault([sceneGraph](const std::string &) -> scene::ISceneGraph & {
            return *sceneGraph;
        });
    auto area = game.newArea();
    auto player = game.newCreature();
    auto target = game.newCreature();
    area->add(player);
    area->add(target);
    auto talent = game.newTalent(TalentType::Spell, static_cast<int>(SpellType::LightSaberThrow));
    auto action = game.newAction<UseTalentOnObjectAction>(std::move(talent), target, *player);
    auto subAction = action->subAction();
    ASSERT_TRUE(subAction);
    EXPECT_EQ(ActionType::CastSpellAtObject, subAction->type());
    EXPECT_EQ(subAction.get(), &action->combatAction());
    auto saved = action->saveFacingState();
    ASSERT_TRUE(saved);
    EXPECT_EQ(15u, saved->actionId);
    ASSERT_TRUE(saved->cast);
    const auto command = SavedSpellCommand::fromAction(*saved);
    ASSERT_TRUE(command);
    EXPECT_EQ(static_cast<int>(SpellType::LightSaberThrow), command->spellId);
    EXPECT_EQ(target->id(), command->target.id);

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(subAction->isCompleted());

    // Cycle through combat states
    for (int i = 0; i < 10; ++i) {
        action->execute(action, *player, 1.0f);
        game.combat().update(*player, 2.0f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_TRUE(subAction->isCompleted());
}

namespace {

constexpr char kScriptedDialog[] = "hk50";

// A conversation-start action queued on a speaker and aimed at a listener, in
// the shape scripts use: a named dialogue, as K2 103PER k_102exit and
// a_hk50forcedlg both do.
//
// The speaker is left with an approach still to make, which is what makes the
// action's fate observable either way: discarded actions complete, whereas an
// honored one stays in progress while its speaker walks over. The guard runs
// before the approach, so it behaves the same whichever start range a script
// asks for.
std::shared_ptr<StartConversationAction> makeScriptedStartConversation(
    Game &game,
    const std::shared_ptr<Object> &listener) {

    return game.newAction<StartConversationAction>(
        listener,
        kScriptedDialog,
        /*privateConversation=*/false,
        resource::ConversationType::Cinematic,
        /*ignoreStartRange=*/false);
}

// Restricted movement keeps that approach unfinished for a whole test, so
// assertions stay on the action rather than on pathfinding.
std::shared_ptr<Creature> makeApproachingSpeaker(Game &game) {
    auto speaker = game.newCreature();
    speaker->setMovementRestricted(true);
    return speaker;
}

void setScreen(Game &game, Game::Screen screen) {
    TestGameModule::setCurrentScreen(game, static_cast<int>(screen));
}

} // namespace

// A. An already-running conversation rejects a newly executed
// ActionStartConversation. The action is dropped outright rather than beginning
// the approach it would otherwise begin, no dialogue is resolved or loaded, and
// the running conversation keeps the screen.
TEST(Action, start_conversation_is_discarded_while_a_conversation_is_active) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().gffs(), get(_, resource::ResType::Dlg)).Times(0);

    auto speaker = makeApproachingSpeaker(game);
    auto listener = game.newCreature();
    setScreen(game, Game::Screen::Conversation);
    ASSERT_TRUE(game.isConversationActive());

    auto action = makeScriptedStartConversation(game, listener);
    action->execute(action, *speaker, 1.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(Game::Screen::Conversation, game.currentScreen());
    EXPECT_TRUE(game.isConversationActive());
}

// B. The rejected action is dropped, not deferred. Once the running
// conversation ends, the action must not come back to life - if it did, K2
// 103PER would answer its own recovery call the instant a_tlkhk50 finished and
// HK-50 would immediately re-greet the player.
TEST(Action, discarded_start_conversation_does_not_run_after_the_conversation_ends) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    // Creatures update in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    EXPECT_CALL(engine.resourceModule().gffs(), get(_, resource::ResType::Dlg)).Times(0);

    auto speaker = makeApproachingSpeaker(game);
    auto listener = game.newCreature();
    setScreen(game, Game::Screen::Conversation);

    auto action = makeScriptedStartConversation(game, listener);
    speaker->addAction(action);

    // Executed while the conversation owns the screen: rejected on the spot.
    speaker->update(1.0f);
    EXPECT_TRUE(action->isCompleted());

    // A completed action is reaped on the following update, leaving the queue
    // empty rather than holding the conversation call open.
    speaker->update(1.0f);
    EXPECT_TRUE(speaker->actions().empty());

    // The conversation ends and the queue is pumped again.
    setScreen(game, Game::Screen::InGame);
    ASSERT_FALSE(game.isConversationActive());
    speaker->update(1.0f);
    speaker->update(1.0f);

    EXPECT_TRUE(speaker->actions().empty());
    EXPECT_EQ(Game::Screen::InGame, game.currentScreen());
}

// C. The complement of A, and the check that the guard rejects nothing it
// should not: with no conversation running, the very same action survives and
// its speaker sets about approaching the listener instead of being discarded.
// The listener stands beyond the speaker's use range, which would end the walk.
TEST(Action, start_conversation_survives_when_no_conversation_is_active) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().gffs(), get(_, resource::ResType::Dlg)).Times(0);

    auto speaker = makeApproachingSpeaker(game);
    auto listener = game.newCreature();
    listener->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));
    setScreen(game, Game::Screen::InGame);
    ASSERT_FALSE(game.isConversationActive());

    auto action = makeScriptedStartConversation(game, listener);
    action->execute(action, *speaker, 1.0f);

    EXPECT_FALSE(action->isCompleted());
}

// D. Routine 701 reports whether a conversation is under way.
TEST(Action, get_is_conversation_active_reports_the_shared_predicate) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    Routines routines(resource::GameID::TSL, &game, &engine.services());
    routines.init();
    script::Routine &routine = routines.get(701);
    ASSERT_EQ("GetIsConversationActive", routine.name());

    script::ExecutionContext ctx;

    game.setDialogUnderWay(false);
    EXPECT_EQ(0, routine.invoke({}, ctx).intValue);

    game.setDialogUnderWay(true);
    EXPECT_EQ(1, routine.invoke({}, ctx).intValue);
}

namespace {

// A leader far enough away that a follower still has ground to cover, so an
// honored FollowLeader stays in progress rather than completing on arrival.
constexpr float kFarFromLeader = 10.0f * kDefaultFollowDistance;

} // namespace

// E. FollowLeader has no leader to follow while the party is empty - before it
// is first populated, after a module transition resets it, and once the last
// member is removed. The action is dropped there instead of dereferencing the
// absent leader, and nothing else is promoted in its place.
TEST(Action, follow_leader_is_discarded_when_the_party_has_no_leader) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto follower = makeApproachingSpeaker(game);
    ASSERT_TRUE(game.party().isEmpty());
    ASSERT_FALSE(game.party().getLeader());

    auto action = game.newAction<FollowLeaderAction>();
    action->execute(action, *follower, 1.0f);

    EXPECT_TRUE(action->isCompleted());
}

// F. The complement of E, and the check that the guard drops nothing it should
// not: with a leader in the party the action survives and its follower (a
// party member, as only members follow) sets about the approach instead of
// being discarded.
TEST(Action, follow_leader_survives_when_the_party_has_a_leader) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto leader = game.newCreature();
    leader->setPosition(glm::vec3(kFarFromLeader, 0.0f, 0.0f));
    game.party().addMember(kNpcPlayer, leader);
    ASSERT_EQ(leader, game.party().getLeader());

    auto follower = makeApproachingSpeaker(game);
    ASSERT_TRUE(game.party().addAvailableMember(0, follower));
    ASSERT_TRUE(game.party().addMember(0, follower));
    // A follower standing still glances at the leader within its head arc.
    ON_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(
            resource::TwoDA::Builder().columns({"head_arc_h"}).row({"40"}).build())));

    auto action = game.newAction<FollowLeaderAction>();
    action->execute(action, *follower, 1.0f);

    EXPECT_FALSE(action->isCompleted());
}

// G. Following does not finish on arrival: a party member already within
// following distance of the leader keeps the action running, as the follow
// command stays in progress while the member stands with the leader.
TEST(Action, follow_leader_keeps_running_once_the_follower_is_with_the_leader) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto leader = game.newCreature();
    game.party().addMember(kNpcPlayer, leader);
    auto follower = game.newCreature();
    ASSERT_TRUE(game.party().addAvailableMember(0, follower));
    ASSERT_TRUE(game.party().addMember(0, follower));
    ASSERT_EQ(leader->position(), follower->position());

    auto action = game.newAction<FollowLeaderAction>();
    action->execute(action, *follower, 1.0f);

    EXPECT_FALSE(action->isCompleted());
}

// H. Following never ends of itself, so an action queued behind it takes its
// place: a conversation a script queues on a follower starts.
TEST(Action, follow_leader_gives_way_to_an_action_queued_behind_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto leader = game.newCreature();
    game.party().addMember(kNpcPlayer, leader);
    auto follower = game.newCreature();
    ASSERT_TRUE(game.party().addAvailableMember(0, follower));
    ASSERT_TRUE(game.party().addMember(0, follower));
    ASSERT_EQ(leader->position(), follower->position());

    auto follow = game.newAction<FollowLeaderAction>();
    follower->addAction(follow);
    follower->addAction(game.newAction<WaitAction>(1.0f));
    follow->execute(follow, *follower, 1.0f);

    EXPECT_TRUE(follow->isCompleted());
}

// F. "All commands will remove a RandomWalk() from the action queue if there
// is one in place" (nwscript.nss, ActionRandomWalk).
TEST(Action, a_queued_action_removes_a_random_walk_with_its_moves_and_pauses) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto walker = game.newCreature();
    auto walk = game.newAction<RandomWalkAction>(glm::vec3(0.0f));
    walker->addAction(walk);
    // The pause a walk queues before itself while it runs.
    ASSERT_TRUE(walker->addActionBefore(*walk, game.newAction<WaitAction>(3.0f)));
    ASSERT_EQ(2u, walker->actions().size());

    walker->addAction(game.newAction<MoveToPointAction>(glm::vec3(5.0f, 0.0f, 0.0f), false));

    ASSERT_EQ(1u, walker->actions().size());
    EXPECT_EQ(ActionType::MoveToPoint, walker->actions().front()->type());
    EXPECT_TRUE(walk->isCancelled());
}

TEST(Action, an_action_queued_on_top_removes_a_random_walk) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto walker = game.newCreature();
    walker->addAction(game.newAction<RandomWalkAction>(glm::vec3(0.0f)));

    walker->addActionOnTop(game.newAction<WaitAction>(1.0f));

    ASSERT_EQ(1u, walker->actions().size());
    EXPECT_EQ(ActionType::Wait, walker->actions().front()->type());
}

TEST(Action, a_new_random_walk_replaces_the_queued_one_and_keeps_other_actions) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto walker = game.newCreature();
    auto wait = game.newAction<WaitAction>(1.0f);
    walker->addAction(wait);
    auto first = game.newAction<RandomWalkAction>(glm::vec3(0.0f));
    walker->addAction(first);
    auto second = game.newAction<RandomWalkAction>(glm::vec3(1.0f, 0.0f, 0.0f));

    walker->addAction(second);

    ASSERT_EQ(2u, walker->actions().size());
    EXPECT_EQ(wait, walker->actions()[0]);
    EXPECT_EQ(second, walker->actions()[1]);
    EXPECT_FALSE(wait->isCancelled());
}

namespace {

// Authored attack animations this selector may choose from. Variant 0 is not
// authored in any family, in either game. K2 authors further non-cinematic
// variants for some families, which this selector deliberately leaves unused.
const std::set<std::string> kAuthoredAttackAnims {
    "g1a1", "g1a2",                               // stun baton
    "g2a1", "g2a2", "m2a1", "m2a2",               // single sword
    "g3a1", "g3a2", "m3a1", "m3a2",               // double bladed sword
    "g4a1", "g4a2", "m4a1", "m4a2",               // dual swords
    "g8a1", "g8a2",                               // unarmed
    "c2a1", "c2a2", "c2a3", "c2a4", "c2a5",       // single sword duel
    "c3a1", "c3a2", "c3a3", "c3a4", "c3a5",       // double bladed duel
    "c4a1", "c4a2", "c4a3", "c4a4", "c4a5",       // dual swords duel
    "c10a1", "c10a2", "c10a3", "c10a4", "c10a5"}; // complex unarmed duel

constexpr int kFirstVariantRoll = 1;
constexpr int kLastVariantRoll = 5;

} // namespace

TEST(AttackAnimation, non_cinematic_melee_attacks_never_request_variant_zero) {
    const CreatureWieldType wields[] {
        CreatureWieldType::SingleSword,
        CreatureWieldType::DoubleBladedSword,
        CreatureWieldType::DualSwords};

    for (auto wield : wields) {
        for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
            // A door or a placeable has no wield of its own.
            std::string generic = getMeleeAttackAnim(wield, CreatureWieldType::None, roll, /*duel=*/false);
            // A creature attacked outside a duel.
            std::string monster = getMeleeAttackAnim(wield, CreatureWieldType::SingleSword, roll, /*duel=*/false);
            std::string stunBaton = getStunBatonAttackAnim(roll);
            std::string unarmed = getUnarmedAttackAnim(
                CreatureWieldType::HandToHand, CreatureWieldType::None, roll, /*duel=*/false);

            for (const std::string &anim : {generic, monster, stunBaton, unarmed}) {
                EXPECT_THAT(anim, Not(EndsWith("a0"))) << "roll " << roll;
                EXPECT_EQ(1u, kAuthoredAttackAnims.count(anim)) << anim << " is not an authored animation";
            }
        }
    }
}

TEST(AttackAnimation, a_roll_of_three_selects_an_authored_variant) {
    // A roll of 3 used to reduce to variant 0, which exists in no animation
    // family, so the attacker played nothing at all.
    EXPECT_EQ("g1a1", getStunBatonAttackAnim(3));
    EXPECT_EQ("g2a1", getMeleeAttackAnim(CreatureWieldType::SingleSword, CreatureWieldType::None, 3, /*duel=*/false));
    EXPECT_EQ("m2a1", getMeleeAttackAnim(CreatureWieldType::SingleSword, CreatureWieldType::SingleSword, 3, /*duel=*/false));
    EXPECT_EQ("g8a1", getUnarmedAttackAnim(CreatureWieldType::HandToHand, CreatureWieldType::None, 3, /*duel=*/false));
}

TEST(AttackAnimation, stun_baton_attacks_select_authored_variants) {
    // Every roll has to land on an animation the models author.
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getStunBatonAttackAnim(roll));
    }

    EXPECT_EQ((std::set<std::string> {"g1a1", "g1a2"}), selected);
}

TEST(AttackAnimation, generic_single_sword_attacks_select_authored_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getMeleeAttackAnim(
            CreatureWieldType::SingleSword, CreatureWieldType::None, roll, /*duel=*/false));
    }

    EXPECT_EQ((std::set<std::string> {"g2a1", "g2a2"}), selected);
}

TEST(AttackAnimation, non_duel_creature_attacks_select_authored_monster_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getMeleeAttackAnim(
            CreatureWieldType::SingleSword, CreatureWieldType::SingleSword, roll, /*duel=*/false));
    }

    EXPECT_EQ((std::set<std::string> {"m2a1", "m2a2"}), selected);
}

TEST(AttackAnimation, unarmed_attacks_select_authored_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getUnarmedAttackAnim(
            CreatureWieldType::HandToHand, CreatureWieldType::None, roll, /*duel=*/false));
        // A complex unarmed attacker outside a duel falls back to the same set.
        selected.insert(getUnarmedAttackAnim(
            CreatureWieldType::HandToHandComplex, CreatureWieldType::SingleSword, roll, /*duel=*/false));
    }

    EXPECT_EQ((std::set<std::string> {"g8a1", "g8a2"}), selected);
}

TEST(AttackAnimation, duels_still_select_all_five_cinematic_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getMeleeAttackAnim(
            CreatureWieldType::SingleSword, CreatureWieldType::DualSwords, roll, /*duel=*/true));
    }

    EXPECT_EQ((std::set<std::string> {"c2a1", "c2a2", "c2a3", "c2a4", "c2a5"}), selected);

    // Complex unarmed duels keep their own cinematic variants.
    std::set<std::string> unarmed;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        unarmed.insert(getUnarmedAttackAnim(
            CreatureWieldType::HandToHandComplex, CreatureWieldType::HandToHandComplex, roll, /*duel=*/true));
    }

    EXPECT_EQ((std::set<std::string> {"c10a1", "c10a2", "c10a3", "c10a4", "c10a5"}), unarmed);
}

namespace {

constexpr uint32_t kD20SeedSearchLimit = 1'000'000;

uint32_t findD20Seed(int firstRoll, int secondRoll = 0) {
    for (uint32_t seed = 0; seed < kD20SeedSearchLimit; ++seed) {
        setRandomSeed(seed);
        if (randomInt(1, 20) != firstRoll) {
            continue;
        }
        if (secondRoll == 0 || randomInt(1, 20) == secondRoll) {
            return seed;
        }
    }
    return std::numeric_limits<uint32_t>::max();
}

AttackResultType rollUnarmedAttack(
    Creature &attacker,
    Object &target,
    int firstRoll,
    int secondRoll = 0) {

    // std::default_random_engine and uniform_int_distribution do not provide a
    // portable seed-to-roll mapping, so locate a suitable seed for this STL.
    uint32_t seed = findD20Seed(firstRoll, secondRoll);
    if (seed == std::numeric_limits<uint32_t>::max()) {
        ADD_FAILURE() << "Could not find seed for d20 sequence "
                      << firstRoll << ", " << secondRoll;
        return AttackResultType::Invalid;
    }

    setRandomSeed(seed);
    AttackBuffer attacks;
    attacks.addPhysicalAttacks(attacker, target);
    return attacks.result();
}

std::shared_ptr<resource::TwoDA> retailImpactAnimations() {
    resource::TwoDA::Builder builder;
    builder.columns({"name", "attack"});
    const std::map<int, std::string> attacks {
        {87, "g1a1"},   // stun baton
        {114, "f2a2"},  // Flurry
        {122, "g2a1"},  // single weapon
        {204, "g4a1"},  // dual wield
        {247, "g8a1"},  // unarmed
    };
    for (int row = 0; row <= 247; ++row) {
        auto found = attacks.find(row);
        builder.row({
            found == attacks.end()
                ? "anim" + std::to_string(row)
                : found->second,
            found == attacks.end() ? "0" : "1",
        });
    }
    return builder.build();
}

std::shared_ptr<resource::TwoDA> retailImpactTimes() {
    resource::TwoDA::Builder builder;
    builder.columns({"hits", "hit1", "hit2", "hit3", "parry0"});
    builder.row("87", {"1", "500", "", "", ""});
    builder.row("114", {"1", "767", "", "", ""});
    builder.row("122", {"1", "500", "", "", "200"});
    builder.row("204", {"1", "500", "", "", ""});
    builder.row("247", {"1", "500", "", "", ""});
    return builder.build();
}

Animations loadRetailImpactFixture(TestEngine &engine) {
    auto animations = retailImpactAnimations();
    auto combatAnimations = retailImpactTimes();
    EXPECT_CALL(engine.resourceModule().twoDas(), get("animations"))
        .WillOnce(Return(animations));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("combatanimations"))
        .WillOnce(Return(combatAnimations));
    Animations result(engine.resourceModule().twoDas());
    result.init();
    return result;
}

} // namespace

TEST(PhysicalAttackResolution, natural_one_and_twenty_override_totals) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    target->setObjectSeen(attacker, true);

    attacker->attributes().setAbilityScore(Ability::Strength, 100);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    EXPECT_EQ(
        AttackResultType::Miss,
        rollUnarmedAttack(*attacker, *target, 1));

    attacker->attributes().setAbilityScore(Ability::Strength, 3);
    target->attributes().setAbilityScore(Ability::Dexterity, 100);
    EXPECT_EQ(
        AttackResultType::HitSuccessful,
        rollUnarmedAttack(*attacker, *target, 20, 1));
}

TEST(PhysicalAttackResolution, ordinary_rolls_compare_against_defense) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->attributes().setAbilityScore(Ability::Strength, 10);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->setObjectSeen(attacker, true);

    EXPECT_EQ(
        AttackResultType::Miss,
        rollUnarmedAttack(*attacker, *target, 9));
    EXPECT_EQ(
        AttackResultType::HitSuccessful,
        rollUnarmedAttack(*attacker, *target, 10));
}

TEST(PhysicalAttackResolution, critical_threat_requires_confirmation) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // A confirmed critical hit checks whether the leader hears the attacker in the active area.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->attributes().setAbilityScore(Ability::Strength, 10);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->setObjectSeen(attacker, true);

    EXPECT_EQ(
        AttackResultType::CriticalHit,
        rollUnarmedAttack(*attacker, *target, 20, 10));
    EXPECT_EQ(
        AttackResultType::HitSuccessful,
        rollUnarmedAttack(*attacker, *target, 20, 9));
}

TEST(AttackImpactTiming, uses_retail_combat_animation_hit_columns) {
    TestEngine engine;
    engine.init();
    Animations animations = loadRetailImpactFixture(engine);

    // These values are shared by the shipped K1/K2 tables. The special feat
    // row demonstrates that the animation, not the weapon base item, owns the
    // timing authority.
    EXPECT_EQ(500, animations.getMeleeImpactTime("g2a1", 0));
    EXPECT_EQ(500, animations.getMeleeImpactTime("g4a1", 0));
    EXPECT_EQ(500, animations.getMeleeImpactTime("g8a1", 0));
    EXPECT_EQ(767, animations.getMeleeImpactTime("f2a2", 0));
}

TEST(AttackImpactTiming, missing_rows_and_shots_use_retail_zero_fallback) {
    TestEngine engine;
    engine.init();
    Animations animations = loadRetailImpactFixture(engine);

    EXPECT_EQ(0, animations.getMeleeImpactTime("not_authored", 0));
    EXPECT_EQ(0, animations.getMeleeImpactTime("g2a1", 1));
    // An attack past the hit columns has no time, whatever the next column holds.
    EXPECT_EQ(0, animations.getMeleeImpactTime("g2a1", 3));
}

TEST(AttackImpactTiming, melee_damage_waits_for_the_authored_impact) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->applyAssuredHit();
    target->setCurrentHitPoints(20);

    AttackBuffer attacks;
    attacks.addPhysicalAttacks(*attacker, *target);
    attacks.resolve(*attacker, *target);
    NiceMock<MockAnimations> animations;
    ON_CALL(animations, getMeleeImpactTime("g8a1", 0))
        .WillByDefault(Return(500));
    attacks.prepareMeleeSequence(animations, {"g8a1"});

    // The released hit's damage is an event of the module, due at once.
    EXPECT_EQ(0u, attacks.signalReadyMelee(
                      499, false, game, engine.services(), *attacker, *target));
    game.module()->dispatchDueSavedEvents();
    EXPECT_EQ(20, target->currentHitPoints());
    EXPECT_EQ(0u, attacks.signalReadyMelee(
                      500, false, game, engine.services(), *attacker, *target));
    game.module()->dispatchDueSavedEvents();
    EXPECT_EQ(20, target->currentHitPoints());
    EXPECT_EQ(1u, attacks.signalReadyMelee(
                      501, false, game, engine.services(), *attacker, *target));
    game.module()->dispatchDueSavedEvents();
    EXPECT_LT(target->currentHitPoints(), 20);
}

TEST(AttackImpactTiming, every_hit_due_within_one_long_step_lands_in_it) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    target->setCurrentHitPoints(20);
    // An extra attack makes the swing two hits.
    attacker->applyEffect(std::make_shared<ModifyAttacksEffect>(1), DurationType::Permanent);

    AttackBuffer attacks;
    attacks.addPhysicalAttacks(*attacker, *target);
    ASSERT_EQ(2u, attacks.attackCount());
    attacks.resolve(*attacker, *target);
    NiceMock<MockAnimations> animations;
    ON_CALL(animations, getMeleeImpactTime("g8a1", 0))
        .WillByDefault(Return(500));
    ON_CALL(animations, getMeleeImpactTime("g8a2", 1))
        .WillByDefault(Return(767));
    attacks.prepareMeleeSequence(animations, {"g8a1", "g8a2"});

    // One step runs the swing past both impacts: both hits land in it, as
    // they would over the shorter steps of a higher frame rate.
    EXPECT_EQ(2u, attacks.signalReadyMelee(
                      1000, false, game, engine.services(), *attacker, *target));
}

namespace {

std::shared_ptr<Creature> addStanding(Game &game, Area &area, const glm::vec3 &position) {
    auto creature = game.newCreature();
    creature->setPC(false);
    creature->setMaxHitPoints(10);
    creature->setCurrentHitPoints(10);
    creature->setPosition(position);
    area.add(creature);
    return creature;
}

} // namespace

// After a kill the leader looks first among the enemies the fallen creature
// saw, and takes the one nearest to itself wherever it stands. Before, the
// search walked out from the fallen creature along X and stopped at the first
// object further off that way than the best so far: here the crate, so the
// enemy 4 m away behind it was missed for the one 13 m away.
TEST(CombatTargets, after_a_kill_the_nearest_enemy_the_fallen_saw_is_taken) {
    TestEngine engine;
    engine.init();
    // Everyone is everyone else's enemy.
    auto &reputes = static_cast<MockReputes &>(engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(0));
    // Nothing blocks a line of sight.
    auto sceneGraph = std::make_shared<NiceMock<scene::MockSceneGraph>>();
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault([sceneGraph](const std::string &) -> scene::ISceneGraph & {
            return *sceneGraph;
        });
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);

    auto leader = addStanding(game, *area, glm::vec3(0.0f));
    auto fallen = addStanding(game, *area, glm::vec3(10.0f, 0.0f, 0.0f));
    auto farEnemy = addStanding(game, *area, glm::vec3(13.0f, 0.0f, 0.0f));
    auto nearEnemy = addStanding(game, *area, glm::vec3(-4.0f, 0.0f, 0.0f));
    auto crate = game.newPlaceable();
    crate->setPosition(glm::vec3(-3.5f, 0.0f, 0.0f));
    area->add(crate);
    // The nearest of all, which only the leader saw.
    auto unseen = addStanding(game, *area, glm::vec3(1.0f, 0.0f, 0.0f));
    for (const auto &enemy : {farEnemy, nearEnemy, unseen}) {
        leader->setObjectSeen(enemy, true);
    }
    fallen->setObjectSeen(farEnemy, true);
    fallen->setObjectSeen(nearEnemy, true);

    const float blasterRange = 22.0f;
    EXPECT_EQ(nearEnemy, Combat::findNearestEnemy(*area, *leader, blasterRange, std::nullopt, std::cref(*fallen)));
    // Without the fallen creature's sight to go by, the nearest is taken.
    EXPECT_EQ(unseen, Combat::findNearestEnemy(*area, *leader, blasterRange));
}
