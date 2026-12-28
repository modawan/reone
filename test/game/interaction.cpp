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

#include <algorithm>
#include <limits>

#include "../fixtures/engine.h"

#include "reone/game/action/movetoobject.h"
#include "reone/game/console.h"
#include "reone/game/d20/skill.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/game/saveprovenance.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"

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

// A placeable read from a blueprint record holding \p fields.
std::shared_ptr<Placeable> placeableFrom(Game &game, std::vector<Gff::Field> fields) {
    auto builder = Gff::Builder();
    for (auto &field : fields) {
        builder.field(std::move(field));
    }
    auto placeable = game.newPlaceable();
    placeable->deserialize(*builder.build(), SerializedIdentityContext::templateResource());
    return placeable;
}

constexpr int kHostileStanding = 0;
constexpr int kNeutralStanding = 50;

} // namespace

// Hostility offers a placeable the hostile powers, never the attack, whether
// or not it is plot.
TEST_F(CreatureInteractionTest, hostile_placeable_without_inventory_is_not_offered_the_attack) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kHostileStanding));
    for (bool plot : {true, false}) {
        auto pod = _game->newPlaceable();
        pod->setUsable(true);
        pod->setHostileAppearance(true);
        pod->setPlotFlag(plot);
        // Alive, so being dead can't be what withholds the attack.
        pod->setMaxHitPoints(10);
        pod->setCurrentHitPoints(10);
        pod->setFaction(Faction::Hostile1);

        EXPECT_THAT(contextActionTypesOf(*_module, pod), Not(Contains(ActionType::AttackObject))) << "plot " << plot;
    }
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

// A locked placeable without an inventory, such as a kinrath egg, is offered
// the bash as a locked container is.
TEST_F(CreatureInteractionTest, locked_placeable_without_an_inventory_is_offered_the_bash) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kNeutralStanding));
    auto egg = _game->newPlaceable();
    egg->setUsable(true);
    egg->setLocked(true);
    egg->setMaxHitPoints(1);
    egg->setCurrentHitPoints(1);
    egg->setFaction(Faction::Neutral);

    EXPECT_THAT(contextActionTypesOf(*_module, egg), Contains(ActionType::AttackObject));
}

// While the player character is down, a companion in control is offered a
// container's bash greyed out, and the bash on a placeable without an
// inventory as usual.
TEST_F(CreatureInteractionTest, player_character_down_greys_out_only_a_containers_bash) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kNeutralStanding));
    auto companion = _game->newCreature();
    companion->setFaction(kLeaderFaction);
    _game->party().addAvailableMember(0, companion);
    ASSERT_TRUE(_game->party().addMember(0, companion));
    _leader->setCurrentHitPoints(0);
    ASSERT_TRUE(_leader->isTemporarilyDead());

    auto chest = _game->newPlaceable();
    chest->setUsable(true);
    chest->setHasInventory(true);
    chest->setLocked(true);
    chest->setMaxHitPoints(10);
    chest->setCurrentHitPoints(10);
    chest->setFaction(Faction::Neutral);
    auto egg = _game->newPlaceable();
    egg->setUsable(true);
    egg->setLocked(true);
    egg->setMaxHitPoints(1);
    egg->setCurrentHitPoints(1);
    egg->setFaction(Faction::Neutral);

    auto bashOf = [this, &companion](const std::shared_ptr<Placeable> &placeable) {
        auto actions = _module->getContextActions(companion, placeable);
        auto bash = std::find_if(actions.begin(), actions.end(), [](const ContextAction &action) {
            return action.type == ActionType::AttackObject;
        });
        return bash != actions.end() ? std::make_optional(bash->availability) : std::nullopt;
    };
    auto chestBash = bashOf(chest);
    ASSERT_TRUE(chestBash);
    EXPECT_FALSE(chestBash->available());
    EXPECT_EQ(PowerUnavailableReason::PlayerCharacterDown, chestBash->reason);
    auto eggBash = bashOf(egg);
    ASSERT_TRUE(eggBash);
    EXPECT_TRUE(eggBash->available());
}

TEST_F(CreatureInteractionTest, plot_locked_placeable_is_not_offered_the_bash) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kNeutralStanding));
    auto egg = _game->newPlaceable();
    egg->setUsable(true);
    egg->setLocked(true);
    egg->setPlotFlag(true);
    egg->setFaction(Faction::Neutral);

    EXPECT_THAT(contextActionTypesOf(*_module, egg), Not(Contains(ActionType::AttackObject)));
}

// NotBlastable withholds only the mine kits: a locked container with it is
// still offered the bash.
TEST_F(CreatureInteractionTest, not_blastable_locked_container_is_still_offered_the_bash) {
    auto &reputes = static_cast<MockReputes &>(_engine.services().game.reputes);
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(kNeutralStanding));
    auto chest = placeableFrom(*_game, {Gff::Field::newByte("NotBlastable", 1)});
    chest->setUsable(true);
    chest->setHasInventory(true);
    chest->setLocked(true);
    chest->setMaxHitPoints(10);
    chest->setCurrentHitPoints(10);
    chest->setFaction(Faction::Neutral);

    EXPECT_THAT(contextActionTypesOf(*_module, chest), Contains(ActionType::AttackObject));
}

// A NotBlastable placeable that is not plot still takes damage.
TEST_F(CreatureInteractionTest, not_blastable_placeable_takes_damage) {
    auto placeable = placeableFrom(*_game, {Gff::Field::newByte("NotBlastable", 1)});
    placeable->setMaxHitPoints(10);
    placeable->setCurrentHitPoints(10);

    placeable->damage(3, nullptr);

    EXPECT_EQ(7, placeable->currentHitPoints());
}

// A corpse made with nothing to hold has no inventory and offers no use, so a
// click bashes it.
TEST_F(CreatureInteractionTest, clicking_an_empty_corpse_bag_bashes_it) {
    auto bag = placeableFrom(*_game, {Gff::Field::newByte("IsCorpse", 1)});
    bag->setUsable(true);
    bag->setMaxHitPoints(10);
    bag->setCurrentHitPoints(10);

    TestGameModule::clickPlaceable(*_module, bag);

    EXPECT_EQ(bag->id(), _leader->getAttemptedAttackTarget());
}

// A destroyed corpse waiting to be removed takes no bash.
TEST_F(CreatureInteractionTest, clicking_a_destroyed_corpse_bag_does_not_bash_it) {
    auto bag = placeableFrom(*_game, {Gff::Field::newByte("IsCorpse", 1)});
    bag->setUsable(true);
    bag->setMaxHitPoints(10);
    bag->setCurrentHitPoints(0);
    ASSERT_TRUE(bag->isDead());

    TestGameModule::clickPlaceable(*_module, bag);

    EXPECT_NE(bag->id(), _leader->getAttemptedAttackTarget());
}

// A corpse with an inventory is opened as any other container is.
TEST_F(CreatureInteractionTest, clicking_a_corpse_bag_with_an_inventory_opens_it) {
    auto bag = placeableFrom(*_game, {Gff::Field::newByte("IsCorpse", 1)});
    bag->setUsable(true);
    bag->setHasInventory(true);

    TestGameModule::clickPlaceable(*_module, bag);

    ASSERT_EQ(1ll, _leader->actions().size());
    EXPECT_EQ(ActionType::OpenContainer, _leader->actions().front()->type());
}

// TSL offers a locked object the mine kits the leader carries.
class MineKitTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::TSL, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        TestGameModule::setActiveModuleArea(*_game, _game->newArea());
        _leader = _game->newCreature();
        _game->party().addMember(kNpcPlayer, _leader);
        _game->party().setPlayer(_leader);
        _game->party().setActualPlayer(_leader);

        // The leader can use Demolitions: a trained skill it has a rank in.
        ON_CALL(dynamic_cast<MockSkills &>(_engine.services().game.skills), get(SkillType::Demolitions))
            .WillByDefault(Return(std::make_shared<Skill>()));
        _leader->attributes().setSkillRank(SkillType::Demolitions, 1);

        // A mine kit: base item 0 is a trap kit, and its Trap property sets
        // mine type 3, one of the mines set on an object.
        TwoDA::Builder baseItems;
        baseItems.columns({"itemtype"});
        baseItems.row({std::to_string(Item::kTrapKitItemType)});
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(baseItems.build())));
        auto trap = Gff::Builder()
                        .field(Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::Trap)))
                        .field(Gff::Field::newWord("Subtype", 3))
                        .build();
        auto kit = _game->newItem();
        kit->deserialize(*Gff::Builder()
                              .field(Gff::Field::newInt("BaseItem", 0))
                              .field(Gff::Field::newList("PropertiesList", {std::move(trap)}))
                              .build(),
                         SerializedIdentityContext::templateResource());
        _leader->addItem(kit);
    }

    // The mine kit entries the target menu offers on \p target.
    std::ptrdiff_t mineKitsOffered(const std::shared_ptr<Object> &target) {
        const auto actions = _game->module()->getContextActions(target);
        return std::count_if(actions.begin(), actions.end(), [](const ContextAction &action) {
            return action.type == ActionType::UseSkill && action.skill == SkillType::Demolitions;
        });
    }

    TestEngine _engine;
    game::StubConsole _console;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Creature> _leader;
};

// NotBlastable withholds a locked placeable's mine kits.
TEST_F(MineKitTest, not_blastable_placeable_gets_no_mine_kits) {
    for (bool notBlastable : {false, true}) {
        auto locker = placeableFrom(*_game, {Gff::Field::newByte("NotBlastable", notBlastable ? 1 : 0)});
        locker->setUsable(true);
        locker->setHasInventory(true);
        locker->setLocked(true);
        locker->setMaxHitPoints(10);
        locker->setCurrentHitPoints(10);

        EXPECT_EQ(notBlastable ? 0 : 1, mineKitsOffered(locker)) << "NotBlastable " << notBlastable;
    }
}

// NotBlastable withholds a locked door's mine kits too.
TEST_F(MineKitTest, not_blastable_door_gets_no_mine_kits) {
    // A door of generic type 0 reads its model from genericdoors, which this
    // door needs no rows of.
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    for (bool notBlastable : {false, true}) {
        auto door = _game->newDoor();
        door->deserialize(*Gff::Builder()
                               .field(Gff::Field::newByte("Static", 0))
                               .field(Gff::Field::newByte("Locked", 1))
                               .field(Gff::Field::newByte("NotBlastable", notBlastable ? 1 : 0))
                               .build(),
                          SerializedIdentityContext::templateResource());

        EXPECT_EQ(notBlastable ? 0 : 1, mineKitsOffered(door)) << "NotBlastable " << notBlastable;
    }
}
