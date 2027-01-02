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
#include "../fixtures/graphics.h"
#include "../fixtures/scene.h"
#include "../fixtures/walkmesh.h"

#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/object.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/placeable.h"
#include "reone/game/room.h"
#include "reone/game/script/routines.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/walkmesh.h"
#include "reone/resource/layout.h"
#include "reone/scene/collision.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/script/executioncontext.h"
#include "reone/system/exception/validation.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

void reone::game::TestGameModule::setDoorClosedWalkmesh(Door &door, std::shared_ptr<scene::WalkmeshSceneNode> walkmesh) {
    door._walkmeshClosed = std::move(walkmesh);
}

void reone::game::TestGameModule::loadAreaARE(Area &area, const resource::generated::ARE &are) {
    area.loadARE(are);
}

bool reone::game::TestGameModule::isSafeLocationPoint(const Area &area, const glm::vec3 &point, const Creature &creature) {
    return area.isSafeLocationPoint(point, creature);
}

glm::vec3 reone::game::TestGameModule::placedCreaturePosition(const Area &area, const glm::vec3 &position, const Creature &creature) {
    return area.placedCreaturePosition(position, creature);
}

void reone::game::TestGameModule::updateReleasedPresentation(Area &area, float dt) {
    area.updateReleasedPresentation(dt);
}

namespace {

// An upright wall across the line y = 0, at x, from y = -2 to 2 and from the
// ground to 3 up.
void addWall(graphics::Walkmesh &walkmesh, float x) {
    graphics::addWall(walkmesh, {x, 2.0f}, {x, -2.0f}, 0.0f, 3.0f, TestGameModule::kWallSurface);
}

/** A game with an area that has nothing in it. */
struct AreaFixture {
    TestEngine engine;
    NiceMock<scene::MockSceneGraph> sceneGraph;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::shared_ptr<Area> area;

    AreaFixture() {
        engine.init();
        ON_CALL(engine.sceneModule().graphs(), get(_))
            .WillByDefault(ReturnRef(sceneGraph));
        game = std::make_unique<Game>(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
        area = game->newArea();
    }

    void load(const resource::generated::ARE &are) {
        TestGameModule::loadAreaARE(*area, are);
    }
};

// A room with a wall across a walk from the origin along x, and a door with
// its own wall across it, each at a distance.
struct WallsFixture : AreaFixture {
    std::shared_ptr<graphics::Walkmesh> doorWalkmesh {std::make_shared<graphics::Walkmesh>()};
    std::shared_ptr<scene::WalkmeshSceneNode> doorNode;
    std::shared_ptr<Door> door;
    std::shared_ptr<Creature> walker;

    WallsFixture(float roomWallAt, float doorWallAt) {
        graphics::Walkmesh room;
        graphics::addFloor(room, {-20.0f, -20.0f}, {20.0f, 20.0f}, 0.0f, TestGameModule::kFloorSurface);
        addWall(room, roomWallAt);
        TestGameModule::layFloor(*area, graphics::asRoomWalkmesh(room, /*floors=*/2));
        addWall(*doorWalkmesh, doorWallAt);
        doorNode = std::make_shared<scene::WalkmeshSceneNode>(
            doorWalkmesh, sceneGraph, engine.services().graphics, engine.services().audio, engine.services().resource);

        door = game->newDoor();
        doorNode->setUser(*door);
        TestGameModule::setDoorClosedWalkmesh(*door, doorNode);
        area->add(door);
        walker = game->newCreature();
    }
};

/** An area that loads a layout of rooms that are all floor, at the origin. */
struct LayoutFixture : AreaFixture {
    /** The rooms' walkmeshes as the scene has them. */
    std::vector<std::shared_ptr<scene::WalkmeshSceneNode>> nodes;

    void loadRooms(const std::vector<std::pair<std::string, const graphics::Walkmesh &>> &rooms) {
        TestGameModule::serveFloorSurfaces(dynamic_cast<MockSurfaces &>(engine.services().game.surfaces));
        ON_CALL(sceneGraph, newWalkmesh(_)).WillByDefault([this](std::shared_ptr<graphics::Walkmesh> walkmesh) {
            return nodes.emplace_back(std::make_shared<scene::WalkmeshSceneNode>(
                std::move(walkmesh), sceneGraph, engine.services().graphics, engine.services().audio, engine.services().resource));
        });
        auto layout = std::make_shared<resource::Layout>();
        for (const auto &[name, walkmesh] : rooms) {
            layout->rooms.push_back({.name = name});
            ON_CALL(engine.resourceModule().walkmeshes(), get(name, resource::ResType::Wok))
                .WillByDefault(Return(graphics::asRoomWalkmesh(walkmesh, static_cast<uint32_t>(walkmesh.faces.size()))));
        }
        ON_CALL(engine.resourceModule().layouts(), get(_)).WillByDefault(Return(layout));
        TestGameModule::loadAreaLayout(*area);
    }
};

TEST(Area, a_released_effect_goes_once_the_last_particle_of_its_emitter_has) {
    AreaFixture fixture;
    scene::TestScene effects;
    auto root = std::make_shared<graphics::ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    scene::addEmitterNode(*root, 1, "OmenEmitter01", graphics::ModelNode::Emitter::UpdateMode::Single, 1.0f);
    scene::ShownModel shown(std::make_shared<graphics::Model>("omen", 0, root, std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f), *effects.scene, glm::mat4(1.0f));
    auto &effect = *shown;
    const std::vector<const scene::ModelSceneNode *> effectAlone {&effect};
    effect.update(0.5f);
    fixture.area->releaseEffectModel(std::move(shown));

    TestGameModule::updateReleasedPresentation(*fixture.area, 0.0f);
    EXPECT_EQ(effectAlone, scene::standingModels(*effects.scene));
    // The particle dies in the first of these, and is taken away in the next.
    effect.update(0.5f);
    TestGameModule::updateReleasedPresentation(*fixture.area, 0.0f);
    EXPECT_EQ(effectAlone, scene::standingModels(*effects.scene));

    effect.update(0.0f);
    TestGameModule::updateReleasedPresentation(*fixture.area, 0.0f);
    EXPECT_TRUE(scene::standingModels(*effects.scene).empty());
}

TEST(Area, get_tagged_object_should_keep_insertion_order) {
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
    NiceMock<scene::MockSceneGraph> sceneGraph;
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault(ReturnRef(sceneGraph));

    std::string tag = "foo";

    auto area = game.newArea();
    // The bodies' destruction is queued on the active module.
    TestGameModule::setActiveModuleArea(game, area);

    auto alive0 = game.newCreature();
    alive0->setTag(tag);

    auto dead1 = game.newCreature();
    dead1->setTag(tag);

    auto alive2 = game.newCreature();
    alive2->setTag(tag);

    auto dead3 = game.newCreature();
    dead3->setTag(tag);

    area->add(alive0);
    area->add(dead1);
    area->add(alive2);
    area->add(dead3);

    dead1->damage(1, nullptr);
    dead3->damage(1, nullptr);

    EXPECT_EQ(alive0, area->getTaggedObject(tag, 0));
    EXPECT_EQ(dead1, area->getTaggedObject(tag, 1));
    EXPECT_EQ(alive2, area->getTaggedObject(tag, 2));
    EXPECT_EQ(dead3, area->getTaggedObject(tag, 3));
}

// A tag finds the area, then the objects made after it and the items they
// hold, in the order they were made, comparing the tag exactly.
TEST(Area, a_tagged_object_is_a_held_item_a_placed_object_or_the_area) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<scene::MockSceneGraph> sceneGraph;
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault(ReturnRef(sceneGraph));
    auto area = game.newArea();
    resource::generated::ARE are;
    are.Tag = "foo";
    TestGameModule::loadAreaARE(*area, are);

    auto chest = game.newPlaceable();
    chest->setTag("foo");
    auto item = game.newOwnedItem();
    item->setTag("foo");
    chest->addItem(item);
    area->add(chest);

    EXPECT_EQ(area, area->getTaggedObject("foo", 0));
    EXPECT_EQ(chest, area->getTaggedObject("foo", 1));
    EXPECT_EQ(item, area->getTaggedObject("foo", 2));
    EXPECT_FALSE(area->getTaggedObject("foo", 3));
    EXPECT_FALSE(area->getTaggedObject("Foo", 0));

    // The empty tag finds the player character, under its own tag too.
    auto player = game.newCreature();
    player->setTag(kObjectTagPlayer);
    game.party().setActualPlayer(player);
    area->add(player);
    EXPECT_EQ(player, area->getTaggedObject("", 0));
    EXPECT_EQ(player, area->getTaggedObject(kObjectTagPlayer, 0));
}

// Scripts compare an area's tag: the sonic emitter on the Manaan sea floor
// acts only where GetTag(GetArea(...)) is "manm28ab" or "manm28ad".
TEST(Area, takes_its_tag_from_the_are) {
    AreaFixture fixture;
    resource::generated::ARE are;
    are.Tag = "manm28ab";
    fixture.load(are);

    EXPECT_EQ("manm28ab", fixture.area->tag());
}

// The area file names the quarters of the grass's texture as they lie in the
// picture, and the grass takes them from the lower left.
TEST(Area, gives_grass_the_odds_of_each_quarter_of_its_texture) {
    AreaFixture fixture;
    resource::generated::ARE are;
    are.Grass_Prob_LL = 0.1f;
    are.Grass_Prob_LR = 0.2f;
    are.Grass_Prob_UL = 0.3f;
    are.Grass_Prob_UR = 0.4f;
    fixture.load(are);

    EXPECT_EQ(glm::vec4(0.1f, 0.2f, 0.3f, 0.4f), fixture.area->grass().probabilities);
}

TEST(Area, draws_each_quarter_of_its_grass_texture_as_far_up_as_it_has_grass) {
    AreaFixture fixture;
    // Solid below and clear above.
    ByteBuffer pixels(4 * 2 * 1, '\xff');
    pixels.resize(4 * 2 * 2, '\0');
    const auto texture = graphics::makeTexture(2, 2, graphics::PixelFormat::RGBA8, pixels);
    EXPECT_CALL(fixture.engine.resourceModule().textures(), get("grass", graphics::TextureUsage::Sprite))
        .WillOnce(Return(texture));
    resource::generated::ARE are;
    are.Grass_TexName = "Grass";
    fixture.load(are);

    EXPECT_EQ(texture, fixture.area->grass().texture);
    EXPECT_EQ(glm::vec4(1.0f, 1.0f, 0.0f, 0.0f), fixture.area->grass().tops);
}

TEST(Area, loads_without_the_grass_texture_it_names) {
    AreaFixture fixture;
    EXPECT_CALL(fixture.engine.resourceModule().textures(), get("missing", graphics::TextureUsage::Sprite))
        .WillOnce(Return(nullptr));
    resource::generated::ARE are;
    are.Grass_TexName = "missing";

    EXPECT_NO_THROW(fixture.load(are));

    EXPECT_FALSE(fixture.area->grass().texture);
}

TEST(Area, tells_its_scene_whether_it_lays_floors_over_floors) {
    for (float over : {0.5f, 3.0f}) {
        LayoutFixture fixture;
        graphics::Walkmesh ground;
        graphics::addFloor(ground, {0.0f, 0.0f}, {4.0f, 4.0f}, 0.0f, TestGameModule::kFloorSurface);
        graphics::Walkmesh loft;
        graphics::addFloor(loft, {0.0f, 0.0f}, {4.0f, 4.0f}, over, TestGameModule::kFloorSurface);

        EXPECT_CALL(fixture.sceneGraph, setStackedFloors(over > 1.0f));
        fixture.loadRooms({{"ground", ground}, {"loft", loft}});
    }
}

TEST(Area, of_two_rooms_with_one_name_the_first_has_the_walkmeshes_of_both) {
    LayoutFixture fixture;
    graphics::Walkmesh room;
    graphics::addFloor(room, {0.0f, 0.0f}, {4.0f, 4.0f}, 0.0f, TestGameModule::kFloorSurface);

    fixture.loadRooms({{"twin", room}, {"twin", room}});

    const Room *first = fixture.area->roomUnder({1.0f, 2.0f, 0.0f});
    ASSERT_TRUE(first);
    ASSERT_EQ(2u, fixture.nodes.size());
    for (const auto &node : fixture.nodes) {
        EXPECT_EQ(first, node->user());
    }
}

TEST(Area, an_object_the_scene_fails_to_take_is_in_neither_the_area_nor_a_room) {
    AreaFixture fixture;
    scene::TestScene nodes;
    auto &game = *fixture.game;
    auto &area = *fixture.area;
    Room &room = TestGameModule::layFloor(area);
    auto item = game.newItem();
    TestGameModule::setAreaRuntimeSceneNode(*item, nodes.makeNode<scene::ModelSceneNode>(scene::makeHookedModel("item", {}), scene::ModelUsage::Placeable));
    EXPECT_CALL(fixture.sceneGraph, addRoot(A<std::shared_ptr<scene::ModelSceneNode>>()))
        .WillOnce([&](const auto &) {
            EXPECT_THAT(room.tenants(), ElementsAre(item.get())) << "the room has it by now";
            throw ValidationException("injected attachment failure");
        });
    item->setTag("attachment_failure");
    const size_t registrySize = TestGameModule::objectRegistrySize(game);

    EXPECT_THROW(area.add(item), ValidationException);

    EXPECT_TRUE(item->isRuntimeLive());
    EXPECT_EQ(item, game.getObjectById(item->id()));
    EXPECT_EQ(registrySize, TestGameModule::objectRegistrySize(game));
    EXPECT_TRUE(area.getObjectsByType(ObjectType::Item).empty());
    EXPECT_FALSE(area.getTaggedObject("attachment_failure", 0));
    EXPECT_EQ(nullptr, item->room());
    EXPECT_TRUE(room.tenants().empty());
}

} // namespace

// A door standing in front of a room's wall stops the walk at the door, and
// the door is reported.
TEST(Area, a_door_before_a_room_wall_stops_a_walk_first) {
    WallsFixture fixture(/*roomWallAt=*/4.0f, /*doorWallAt=*/2.0f);

    const auto test = fixture.area->testDirectLine(*fixture.walker, glm::vec3(0.0f), glm::vec3(6.0f, 0.0f, 0.0f));

    EXPECT_EQ(Area::DirectLine::Blocked, test.result);
    EXPECT_LT(test.stopPoint.x, 2.0f - fixture.walker->personalSpace() + 0.01f);
    EXPECT_GT(test.stopPoint.x, 1.0f);
    ASSERT_TRUE(test.door.has_value());
    EXPECT_EQ(fixture.door.get(), &test.door->get());
}

// A room's wall in front of a door stops the walk at the wall, and no door is
// reported.
TEST(Area, a_room_wall_before_a_door_stops_a_walk_first) {
    WallsFixture fixture(/*roomWallAt=*/2.0f, /*doorWallAt=*/4.0f);

    const auto test = fixture.area->testDirectLine(*fixture.walker, glm::vec3(0.0f), glm::vec3(6.0f, 0.0f, 0.0f));

    EXPECT_EQ(Area::DirectLine::Blocked, test.result);
    EXPECT_LT(test.stopPoint.x, 2.0f - fixture.walker->personalSpace() + 0.01f);
    EXPECT_GT(test.stopPoint.x, 1.0f);
    EXPECT_FALSE(test.door.has_value());
}

namespace {

// A face the line from the sound meets: one it enters faces back towards the
// sound, along -x, and one it leaves faces on, along +x.
struct Blocker {
    scene::IUser *user {nullptr};
    bool entering {true};
};

// Answers each line-of-sight test with the next blocker in turn, two metres
// apart along the x axis, then with a clear line.
void blockInTurn(scene::MockSceneGraph &sceneGraph, const std::vector<Blocker> &blockers) {
    auto &calls = EXPECT_CALL(sceneGraph, testLineOfSight(_, _, _));
    for (size_t i = 0; i < blockers.size(); ++i) {
        scene::Collision collision;
        collision.user = blockers[i].user;
        collision.intersection = glm::vec3(2.0f * static_cast<float>(i + 1), 0.0f, 0.0f);
        collision.normal = glm::vec3(blockers[i].entering ? -1.0f : 1.0f, 0.0f, 0.0f);
        calls.WillOnce(DoAll(SetArgReferee<2>(collision), Return(true)));
    }
    calls.WillRepeatedly(Return(false));
}

float obstructionThrough(const std::vector<Blocker> &blockers) {
    scene::MockSceneGraph sceneGraph;
    blockInTurn(sceneGraph, blockers);
    return Area::soundObstruction(sceneGraph, glm::vec3(0.0f), glm::vec3(10.0f, 0.0f, 0.0f));
}

// Room walls crossing the x axis at \p wallsAt, met as real geometry is: a
// line meets the first wall at or past where it starts.
float obstructionBetweenWalls(const std::vector<float> &wallsAt) {
    scene::MockSceneGraph sceneGraph;
    EXPECT_CALL(sceneGraph, testLineOfSight(_, _, _))
        .WillRepeatedly([wallsAt](const glm::vec3 &from, const glm::vec3 &to, scene::Collision &collision) {
            for (float x : wallsAt) {
                if (x >= from.x && x <= to.x) {
                    collision.intersection = glm::vec3(x, 0.0f, 0.0f);
                    collision.normal = glm::vec3(-1.0f, 0.0f, 0.0f);
                    return true;
                }
            }
            return false;
        });
    return Area::soundObstruction(sceneGraph, glm::vec3(0.0f), glm::vec3(10.0f, 0.0f, 0.0f));
}

} // namespace

TEST(Area, sound_obstruction_leaves_out_what_the_sound_or_the_listener_touches) {
    // The floor a sound sits on, or a wall it is set a little into.
    EXPECT_FLOAT_EQ(obstructionBetweenWalls({0.0f}), 0.0f);
    EXPECT_FLOAT_EQ(obstructionBetweenWalls({0.05f}), 0.0f);
    // A wall the listener stands against.
    EXPECT_FLOAT_EQ(obstructionBetweenWalls({9.95f}), 0.0f);
    // Walls between them still count.
    EXPECT_FLOAT_EQ(obstructionBetweenWalls({0.0f, 5.0f, 9.95f}), 0.4f);
    EXPECT_FLOAT_EQ(obstructionBetweenWalls({0.5f, 9.5f}), 0.8f);
}

TEST(Area, sound_obstruction_sums_walls_placeables_and_doors_up_to_all) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = game.newDoor();
    auto placeable = game.newPlaceable();
    auto creature = game.newCreature();

    EXPECT_FLOAT_EQ(obstructionThrough({}), 0.0f);
    EXPECT_FLOAT_EQ(obstructionThrough({{}, {placeable.get()}}), 0.8f);
    EXPECT_FLOAT_EQ(obstructionThrough({{door.get()}}), 0.55f);
    EXPECT_FLOAT_EQ(obstructionThrough({{creature.get()}, {}}), 0.4f);
    EXPECT_FLOAT_EQ(obstructionThrough({{}, {door.get()}, {}}), 1.0f);
}

TEST(Area, sound_obstruction_counts_an_object_once_where_the_line_enters_it) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = game.newDoor();
    auto placeable = game.newPlaceable();

    // In through the door's front and out through its back.
    EXPECT_FLOAT_EQ(obstructionThrough({{door.get()}, {door.get(), false}}), 0.55f);
    // A sound inside its own placeable only leaves it.
    EXPECT_FLOAT_EQ(obstructionThrough({{placeable.get(), false}}), 0.0f);
}

// A mine and most Force powers that spread ask for only what can be seen from
// where they go off, and hurt no one behind a wall.
TEST(Area, a_search_for_what_can_be_seen_leaves_out_what_a_wall_hides) {
    AreaFixture fixture;
    TestGameModule::setActiveModuleArea(*fixture.game, fixture.area);
    const auto addCreature = [&fixture](float x) {
        auto creature = fixture.game->newCreature();
        creature->setPosition(glm::vec3(x, 0.0f, 0.0f));
        fixture.area->add(creature);
        return creature->id();
    };
    const uint32_t shown = addCreature(1.0f);
    const uint32_t hidden = addCreature(3.0f);
    static constexpr float kWallAt = 2.0f;
    ON_CALL(fixture.sceneGraph, testLineOfSight(_, _, _))
        .WillByDefault(Invoke([](const glm::vec3 &from, const glm::vec3 &to, scene::Collision &collision) {
            if ((from.x < kWallAt) == (to.x < kWallAt)) {
                return false;
            }
            collision.user = nullptr;
            collision.intersection = glm::mix(from, to, (kWallAt - from.x) / (to.x - from.x));
            return true;
        }));
    Routines routines(resource::GameID::KotOR, fixture.game.get(), &fixture.engine.services());
    routines.init();
    // What a script finds that goes through everyone around the origin.
    const auto find = [&routines](bool firstAsksForSight, bool nextAsksForSight) {
        script::ExecutionContext execution;
        execution.routines = &routines;
        execution.instructionsRun = std::make_shared<int>(0);
        std::vector<uint32_t> found;
        const auto search = [&](const std::string &name, bool asksForSight) {
            const std::vector<script::Variable> args {
                script::Variable::ofInt(static_cast<int>(Shape::Sphere)),
                script::Variable::ofFloat(5.0f),
                script::Variable::ofLocation(std::make_shared<Location>(glm::vec3(0.0f), 0.0f)),
                script::Variable::ofInt(asksForSight ? 1 : 0),
                script::Variable::ofInt(static_cast<int>(ObjectType::Creature))};
            return routines.get(routines.getIndexByName(name)).invoke(args, execution).objectId;
        };
        for (uint32_t id = search("GetFirstObjectInShape", firstAsksForSight); id != script::kObjectInvalid && found.size() < 3;
             id = search("GetNextObjectInShape", nextAsksForSight)) {
            found.push_back(id);
        }
        return found;
    };

    EXPECT_THAT(find(true, true), ElementsAre(shown));
    EXPECT_THAT(find(false, false), ElementsAre(shown, hidden));
    // A search keeps to what it was begun with.
    EXPECT_THAT(find(false, true), ElementsAre(shown, hidden));
}

TEST(Area, a_placed_creature_keeps_a_walkable_spot_near_a_wall) {
    WallsFixture fixture(10.0f, 5.0f);
    // Inside the creature's personal space of the door's wall, which a safe
    // spot keeps clear, but not inside the wall itself.
    const glm::vec3 spot {4.7f, 0.0f, 0.0f};
    ASSERT_FALSE(TestGameModule::isSafeLocationPoint(*fixture.area, spot, *fixture.walker));

    EXPECT_EQ(spot, TestGameModule::placedCreaturePosition(*fixture.area, spot, *fixture.walker));
}
