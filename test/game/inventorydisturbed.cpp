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
#include <optional>

#include "../fixtures/engine.h"

#include "reone/game/action/giveitem.h"
#include "reone/game/action/takeitem.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/placeable.h"
#include "reone/game/script/routines.h"
#include "reone/script/program.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

// Locals the probe script writes what it saw to, on OBJECT_SELF.
constexpr int kLocalDisturber = 40;
constexpr int kLocalItem = 41;
constexpr int kLocalType = 42;

// Probe runs, keyed by resref. Static so the stub registered on the shared
// scripts mock stays valid past the test that installed it.
std::map<std::string, int> &probeRuns() {
    static std::map<std::string, int> runs;
    return runs;
}

// A script that stores, in locals on OBJECT_SELF, whether GetLastDisturbed is
// \p disturber, whether GetInventoryDisturbItem is \p item, and what
// GetInventoryDisturbType returns.
std::shared_ptr<script::ScriptProgram> makeProbe(const Routines &routines, const std::string &resRef, uint32_t disturber, uint32_t item) {
    auto program = std::make_shared<script::ScriptProgram>(resRef);
    const int setLocalNumber = routines.getIndexByName("SetLocalNumber");
    const auto observe = [&](const std::string &routine, std::optional<uint32_t> equals, int local) {
        program->add(script::Instruction::newACTION(routines.getIndexByName(routine), 0));
        if (equals) {
            program->add(script::Instruction::newCONSTO(static_cast<int>(*equals)));
            program->add(script::Instruction(script::InstructionType::EQUALOO));
        }
        // SetLocalNumber(OBJECT_SELF, local, value): the first argument on top.
        program->add(script::Instruction::newCONSTI(local));
        program->add(script::Instruction::newCONSTO(static_cast<int>(script::kObjectSelf)));
        program->add(script::Instruction::newACTION(setLocalNumber, 3));
    };
    observe("GetLastDisturbed", disturber, kLocalDisturber);
    observe("GetInventoryDisturbItem", item, kLocalItem);
    observe("GetInventoryDisturbType", std::nullopt, kLocalType);
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

struct DisturbedFixture {
    TestEngine &engine;
    StubConsole console;
    Game game;
    Routines routines;
    std::shared_ptr<Area> area;

    DisturbedFixture() :
        engine(testEngine()),
        game(GameID::KotOR, "", engine.options(), engine.services(), console),
        routines(GameID::KotOR, &game, &engine.services()) {

        game.initLocalServices();
        routines.init();
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
    }

    std::shared_ptr<Creature> addCreature() {
        auto creature = game.newCreature();
        creature->setPosition(glm::vec3(0.0f));
        return creature;
    }

    std::shared_ptr<Item> addItemTo(Object &owner) {
        auto item = game.newItem();
        item->setTag("disturbed_item");
        owner.addItem(item);
        return item;
    }

    // \p resRef runs the probe; its runs are counted.
    void probe(const std::string &resRef, uint32_t disturber, uint32_t item) {
        probeRuns()[resRef] = 0;
        auto program = makeProbe(routines, resRef, disturber, item);
        EXPECT_CALL(engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([program](const std::string &key) {
                ++probeRuns()[key];
                return program;
            }));
    }

    // \p resRef resolves to nothing; its runs are counted.
    void count(const std::string &resRef) {
        probeRuns()[resRef] = 0;
        EXPECT_CALL(engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &key) {
                ++probeRuns()[key];
                return std::shared_ptr<script::ScriptProgram>();
            }));
    }
};

} // namespace

// Only a placeable's inventory is disturbed: a creature an item is given to,
// or taken from, runs no disturbed script. An item taken into a stack it
// matches merges with it.
TEST(InventoryDisturbed, a_give_or_take_does_not_disturb_a_creature) {
    DisturbedFixture fixture;
    auto owner = fixture.addCreature();
    auto taker = fixture.addCreature();
    auto item = fixture.addItemTo(*owner);
    auto stack = fixture.addItemTo(*taker);
    owner->setOnDisturbed("disturbed_owner");
    taker->setOnDisturbed("disturbed_taker");
    fixture.count("disturbed_owner");
    fixture.count("disturbed_taker");

    auto take = fixture.game.newAction<TakeItemAction>(item, owner);
    take->execute(take, *taker, 0.0f);
    ASSERT_EQ(nullptr, fixture.game.getObjectById(item->id()));
    ASSERT_EQ(2, stack->stackSize());
    auto give = fixture.game.newAction<GiveItemAction>(stack, owner, GiveItemAction::kWholeStack, false);
    give->execute(give, *fixture.game.newPlaceable(), 0.0f);
    ASSERT_EQ(owner->id(), stack->owner());

    EXPECT_EQ(0, probeRuns()["disturbed_owner"]);
    EXPECT_EQ(0, probeRuns()["disturbed_taker"]);
}

// A placeable keeps who last disturbed its inventory, so GetLastDisturbed
// answers in a later script of its own as well as in OnInvDisturbed, and does
// so with no OnInvDisturbed script.
TEST(InventoryDisturbed, a_placeable_keeps_its_last_disturber_for_later_scripts) {
    DisturbedFixture fixture;
    auto container = fixture.game.newPlaceable();
    auto taker = fixture.addCreature();
    auto item = fixture.addItemTo(*container);
    EXPECT_EQ(script::kObjectInvalid, container->lastDisturbed());

    container->runOnInvDisturbed(taker->id(), InventoryDisturbType::Removed, item->id());

    EXPECT_EQ(taker->id(), container->lastDisturbed());
    fixture.probe("disturbed_later", taker->id(), script::kObjectInvalid);
    fixture.game.scriptRunner().run("disturbed_later", container->id());
    EXPECT_EQ(1, probeRuns()["disturbed_later"]);
    EXPECT_EQ(1, container->getLocalNumber(kLocalDisturber));
}

// A placeable's OnInvDisturbed names the disturber, and the placeable keeps it
// after the script.
TEST(InventoryDisturbed, a_disturbed_placeable_names_and_keeps_its_disturber) {
    DisturbedFixture fixture;
    auto giver = fixture.addCreature();
    auto container = fixture.game.newPlaceable();
    auto item = fixture.addItemTo(*container);
    container->setOnInvDisturbed("disturbed_container");
    fixture.probe("disturbed_container", giver->id(), item->id());

    container->runOnInvDisturbed(giver->id(), InventoryDisturbType::Added, item->id());

    EXPECT_EQ(1, probeRuns()["disturbed_container"]);
    EXPECT_EQ(1, container->getLocalNumber(kLocalDisturber));
    EXPECT_EQ(1, container->getLocalNumber(kLocalItem));
    EXPECT_EQ(static_cast<int>(InventoryDisturbType::Added), container->getLocalNumber(kLocalType));
    EXPECT_EQ(giver->id(), container->lastDisturbed());
}

// Before any disturbance, GetLastDisturbed is invalid for a placeable and for
// a creature.
TEST(InventoryDisturbed, last_disturbed_is_invalid_before_any_disturbance) {
    DisturbedFixture fixture;
    auto container = fixture.game.newPlaceable();
    auto creature = fixture.addCreature();
    fixture.probe("disturbed_none", script::kObjectInvalid, script::kObjectInvalid);
    fixture.game.scriptRunner().run("disturbed_none", container->id());
    fixture.game.scriptRunner().run("disturbed_none", creature->id());
    EXPECT_EQ(2, probeRuns()["disturbed_none"]);
    EXPECT_EQ(1, container->getLocalNumber(kLocalDisturber));
    EXPECT_EQ(1, creature->getLocalNumber(kLocalDisturber));
}

// K1CP reads the Therangen obelisk's inventory disturbance in OnClosed
// (k_pkor_therangen, korr_m37aa). A subsequent take must replace the give,
// including its type, since Added is also the default when no argument exists.
TEST(InventoryDisturbed, on_closed_reports_the_most_recent_inventory_disturbance) {
    DisturbedFixture fixture;
    auto container = fixture.game.newPlaceable();
    auto giver = fixture.addCreature();
    auto taker = fixture.addCreature();
    auto item = fixture.addItemTo(*container);
    container->setOnClosed("disturbed_closed");

    auto checkClosed = [&](uint32_t disturber, InventoryDisturbType type) {
        container->runOnInvDisturbed(disturber, type, item->id());
        fixture.probe("disturbed_closed", disturber, item->id());
        container->onClosed(giver->id());

        EXPECT_EQ(1, probeRuns()["disturbed_closed"]);
        EXPECT_EQ(1, container->getLocalNumber(kLocalDisturber));
        EXPECT_EQ(1, container->getLocalNumber(kLocalItem));
        EXPECT_EQ(static_cast<int>(type), container->getLocalNumber(kLocalType));
    };

    checkClosed(giver->id(), InventoryDisturbType::Added);
    checkClosed(taker->id(), InventoryDisturbType::Removed);
}
