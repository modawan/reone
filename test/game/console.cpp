/* Copyright (c) 2026 The reone project contributors */

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/game/console.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/door.h"

using namespace reone;
using namespace reone::game;

TEST(ConsoleArgs, reads_floating_point_and_integer_arguments_whole) {
    ConsoleArgs args({"warp", "1.5", "-2", "1.5x", "12", "12a", "+1.5"});

    EXPECT_FLOAT_EQ(args.get<float>(1).value(), 1.5f);
    EXPECT_FLOAT_EQ(args.get<float>(2).value(), -2.0f);
    EXPECT_FALSE(args.get<float>(3));
    EXPECT_EQ(args.get<int>(4).value(), 12);
    EXPECT_FALSE(args.get<int>(5));
    EXPECT_FALSE(args.get<float>(6));
    EXPECT_FALSE(args.get<float>(7));
}

// Objects keep the tag lower case, as a script routine looks it up, so the
// console command takes a tag as the game data spells it.
TEST(ConsoleCommand, select_object_by_tag_ignores_case) {
    TestEngine engine;
    engine.init();
    testing::NiceMock<scene::MockSceneGraph> sceneGraph;
    ON_CALL(engine.sceneModule().graphs(), get(testing::_))
        .WillByDefault(testing::ReturnRef(sceneGraph));
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    TestGameModule::initConsole(game);
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto door = game.newDoor();
    door->setTag("medbaydoor");
    area->add(door);

    console.execute("selectobjectbytag", {"MedBayDoor"});

    EXPECT_EQ(door, area->selectedObject());
}
