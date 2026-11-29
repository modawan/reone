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

#include <limits>

#include "../fixtures/engine.h"

#include "reone/game/action/movetoobject.h"
#include "reone/game/console.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

void reone::game::TestGameModule::clickCreature(Module &module, const std::shared_ptr<Creature> &creature) {
    module.onCreatureClick(creature);
}

void reone::game::TestGameModule::clickPlaceable(Module &module, const std::shared_ptr<Placeable> &placeable) {
    module.onPlaceableClick(placeable);
}

namespace {

class StubConsole : public IConsole, boost::noncopyable {
public:
    void registerCommand(std::string name, std::string description, CommandHandler handler) override {}
    void printLine(const std::string &text) override {}
};

// Two synthetic factions standing in for "the party leader's" and "the other
// creature's". Nothing here depends on which factions they are.
constexpr Faction kLeaderFaction = Faction::Friendly1;
constexpr Faction kOtherFaction = Faction::Hostile1;

// How a creature is interacted with follows the creature's own view of the
// party leader. These tests set the two directions to opposite values, so a
// query that reverses source and target reads the other cell and fails.
class CreatureInteractionTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        // The context menu is the active module's.
        TestGameModule::setActiveModuleArea(*_game, _game->newArea());
        _module = _game->module();

        _leader = _game->newCreature();
        _leader->setFaction(kLeaderFaction);
        _game->party().addMember(kNpcPlayer, _leader);
        _game->party().setPlayer(_leader);
        _game->party().setActualPlayer(_leader);

        _other = _game->newCreature();
        _other->setFaction(kOtherFaction);
        _other->setConversation("test_conversation");
    }

    // Installs a directed disposition: only `source` regarding `target` as an
    // enemy answers true, so the reverse pairing answers false.
    void hostileOnly(Faction source, Faction target) {
        auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
        EXPECT_CALL(reputes, getIsEnemy(An<const Creature &>(), An<const Creature &>()))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([source, target](const Creature &from, const Creature &to) {
                return from.faction() == source && to.faction() == target;
            }));
    }

    std::vector<ActionType> contextActionTypes() {
        std::vector<ActionType> types;
        for (auto &action : _module->getContextActions(_other)) {
            types.push_back(action.type);
        }
        return types;
    }

    ActionType queuedActionType() {
        TestGameModule::clickCreature(*_module, _other);
        EXPECT_EQ(1ll, _leader->actions().size());
        return _leader->actions().front()->type();
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Module> _module;
    std::shared_ptr<Creature> _leader;
    std::shared_ptr<Creature> _other;
};

} // namespace

// The disguise shape: the party leader still regards the creature as an enemy,
// but the creature has stopped regarding the leader as one.
TEST_F(CreatureInteractionTest, creature_that_is_no_longer_hostile_is_presented_and_treated_as_such) {
    hostileOnly(kLeaderFaction, kOtherFaction);

    EXPECT_FALSE(_module->isHostileToPartyLeader(*_other));
    EXPECT_EQ(ActionType::StartConversation, queuedActionType());
    EXPECT_THAT(contextActionTypes(), Not(Contains(ActionType::AttackObject)));
}

// The reverse shape: the creature regards the leader as an enemy even though
// the leader's own faction does not return the sentiment.
TEST_F(CreatureInteractionTest, creature_that_is_hostile_to_the_leader_is_presented_and_treated_as_hostile) {
    hostileOnly(kOtherFaction, kLeaderFaction);

    EXPECT_TRUE(_module->isHostileToPartyLeader(*_other));
    // The click orders an attack, which waits on the leader's round.
    TestGameModule::clickCreature(*_module, _other);
    SmallVector<Combat::PendingEntry, 4> pending;
    _game->combat().pendingScheduled(*_leader, pending);
    ASSERT_FALSE(pending.empty());
    EXPECT_EQ(1, pending.front().type);
    EXPECT_THAT(contextActionTypes(), Contains(ActionType::AttackObject));
}

// A player's click on a second hostile in combat, while the leader is still on
// its way to the first, retargets: the walk to the first goes, and the new
// target is the one attempted. Before, the click only added a round entry
// behind the stale walk, which went on for good when the first foe was boxed
// in (the leader walked at a Vulkar 5 m off while another hit it from 1 m; every
// click on that one said "no action queued (4 pending)").
TEST_F(CreatureInteractionTest, clicking_another_hostile_in_combat_drops_the_walk_to_the_first) {
    hostileOnly(kOtherFaction, kLeaderFaction);
    auto second = _game->newCreature();
    second->setFaction(kOtherFaction);
    _leader->setCombatState(true, CombatActivation::Direct, false);
    _leader->addAction(_game->newAction<MoveToObjectAction>(_other, true, 1.0f));
    _leader->setAttemptedAttackTarget(_other->id());

    TestGameModule::clickCreature(*_module, second);

    for (const auto &action : _leader->actions()) {
        auto *move = dyn_cast<MoveToObjectAction>(action.get());
        EXPECT_FALSE(move && move->target() == _other) << "the walk to the first foe is still queued";
    }
    EXPECT_EQ(second->id(), _leader->getAttemptedAttackTarget());
}

// A click on the foe the leader is already after keeps the walk: it is not a
// retarget.
TEST_F(CreatureInteractionTest, clicking_the_same_hostile_in_combat_keeps_the_walk) {
    hostileOnly(kOtherFaction, kLeaderFaction);
    _leader->setCombatState(true, CombatActivation::Direct, false);
    auto walk = _game->newAction<MoveToObjectAction>(_other, true, 1.0f);
    _leader->addAction(walk);
    _leader->setAttemptedAttackTarget(_other->id());

    TestGameModule::clickCreature(*_module, _other);

    ASSERT_FALSE(_leader->actions().empty());
    EXPECT_EQ(walk.get(), _leader->actions().front().get());
}

TEST_F(CreatureInteractionTest, dead_creatures_are_never_hostile_regardless_of_disposition) {
    hostileOnly(kOtherFaction, kLeaderFaction);
    // Dying reads the effects death keeps and the body's destroy delay.
    ON_CALL(_engine.resourceModule().twoDas(), get("removefxondeath"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"label", "effecttype"})
                                                                   .row({"EFFECT_DISGUISE", "62"})
                                                                   .row({"EFFECT_BEAM", "21"})
                                                                   .build())));
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"destroyobjectdelay"})
                                                                   .row({""})
                                                                   .build())));
    _engine.initCombatTables();
    // The body's destruction is queued on the active module.
    TestGameModule::setActiveModuleArea(*_game, _game->newArea());
    // Dying renames the creature to its authored "remains" string.
    EXPECT_CALL(_engine.resourceModule().strings(), getText(_))
        .Times(AnyNumber())
        .WillRepeatedly(Return(""));
    _other->damage(std::numeric_limits<int>::max(), nullptr);
    ASSERT_TRUE(_other->isDead());

    EXPECT_FALSE(_module->isHostileToPartyLeader(*_other));
    EXPECT_THAT(contextActionTypes(), Not(Contains(ActionType::AttackObject)));
}

TEST_F(CreatureInteractionTest, clicking_a_non_hostile_creature_without_a_conversation_queues_nothing) {
    hostileOnly(kLeaderFaction, kOtherFaction);
    _other->setConversation("");

    TestGameModule::clickCreature(*_module, _other);

    EXPECT_TRUE(_leader->actions().empty());
}

// A placeable with a dialog is used, not talked to; its used script starts
// whichever dialog it means.
TEST_F(CreatureInteractionTest, placeable_with_a_used_script_is_used_not_talked_to) {
    auto placeable = _game->newPlaceable();
    placeable->setConversation("tar05_ff_dlg");
    placeable->setOnUsedScript("k_ptar_startconv");

    TestGameModule::clickPlaceable(*_module, placeable);

    ASSERT_EQ(1ll, _leader->actions().size());
    EXPECT_EQ(ActionType::OpenContainer, _leader->actions().front()->type());
}

TEST_F(CreatureInteractionTest, placeable_with_only_a_dialog_is_used_not_talked_to) {
    auto placeable = _game->newPlaceable();
    placeable->setConversation("tar05_ff_dlg");

    TestGameModule::clickPlaceable(*_module, placeable);

    ASSERT_EQ(1ll, _leader->actions().size());
    EXPECT_EQ(ActionType::OpenContainer, _leader->actions().front()->type());
}

namespace {

std::vector<ActionType> contextActionTypesOf(Module &module, const std::shared_ptr<Object> &object) {
    std::vector<ActionType> types;
    for (auto &action : module.getContextActions(object)) {
        types.push_back(action.type);
    }
    return types;
}

constexpr int kHostileStanding = 0;
constexpr int kNeutralStanding = 50;

} // namespace

// A hostile-appearance placeable with no inventory, in a faction hostile to
// the party, is offered the attack, plot or not: Malak's captive Jedi
// (sta_m45ad) are plot and turn hostile when one of his drain talks ends, and
// their OnMeleeAttacked frees them. Before, only a locked container was.
TEST_F(CreatureInteractionTest, hostile_placeable_without_inventory_is_offered_the_attack_even_when_plot) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kHostileStanding));
    auto pod = _game->newPlaceable();
    pod->setUsable(true);
    pod->setHostileAppearance(true);
    pod->setPlotFlag(true);
    pod->setFaction(Faction::Hostile1);

    EXPECT_THAT(contextActionTypesOf(*_module, pod), Contains(ActionType::AttackObject));
}

// The same placeable while its faction is neutral to the party is no foe.
TEST_F(CreatureInteractionTest, hostile_appearance_placeable_in_a_neutral_faction_is_not_offered_the_attack) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kNeutralStanding));
    auto pod = _game->newPlaceable();
    pod->setUsable(true);
    pod->setHostileAppearance(true);
    pod->setPlotFlag(true);
    pod->setFaction(Faction::Neutral);

    EXPECT_THAT(contextActionTypesOf(*_module, pod), Not(Contains(ActionType::AttackObject)));
}

// A placeable whose appearance is not hostile is no one's foe, whatever its
// faction.
TEST_F(CreatureInteractionTest, placeable_without_a_hostile_appearance_is_not_offered_the_attack) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kHostileStanding));
    auto plc = _game->newPlaceable();
    plc->setUsable(true);
    plc->setFaction(Faction::Hostile1);

    EXPECT_THAT(contextActionTypesOf(*_module, plc), Not(Contains(ActionType::AttackObject)));
}

// A locked, breakable container is still offered the bash, in any faction.
TEST_F(CreatureInteractionTest, locked_container_is_still_offered_the_bash) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kNeutralStanding));
    auto chest = _game->newPlaceable();
    chest->setUsable(true);
    chest->setHasInventory(true);
    chest->setLocked(true);
    chest->setMaxHitPoints(10);
    chest->setCurrentHitPoints(10);
    chest->setFaction(Faction::Neutral);

    EXPECT_THAT(contextActionTypesOf(*_module, chest), Contains(ActionType::AttackObject));
}
