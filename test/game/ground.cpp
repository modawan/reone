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
#include "../fixtures/gl.h"
#include "../fixtures/scene.h"
#include "../fixtures/walkmesh.h"

#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/room.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/resource/layout.h"
#include "reone/resource/parser/gff/are.h"
#include "reone/scene/collision.h"
#include "reone/scene/graph.h"
#include "reone/system/threadutil.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

void reone::game::TestGameModule::loadAreaLayout(Area &area) {
    area.loadLYT();
}

void reone::game::TestGameModule::loadAreaVisibility(Area &area) {
    area.loadVIS();
}

namespace {

// Rows of surfacemat.2da: dirt is walked on, nobody walks on the second, and
// no walk checks the third. All of them stop sight.
constexpr uint32_t kDirt = 1;
constexpr uint32_t kNonWalk = 7;
constexpr uint32_t kObscuring = 2;

// Tall enough that a line at eye height does not run along the seam between the
// two triangles of a wall.
constexpr float kWallHeight = 4.0f;
// The rooms' places in the layout.
constexpr int kHall = 1;
constexpr int kYard = 2;
constexpr int kGallery = 3;

// Rows of the test's genericdoors.2da.
constexpr int kSolidDoor = 0;
constexpr int kSeeThroughDoor = 1;
// Rows of the test's placeables.2da.
constexpr int kCrate = 0;
constexpr int kKerb = 1;
constexpr int kLocker = 2;

// How wide the placeables are. Arbitrary, but over a metre, which is what a
// voice counts in.
constexpr float kPlaceableWidth = 1.2f;

const glm::vec3 kDoorway {10.0f, 5.0f, 0.0f};
const glm::vec3 kEye {0.0f, 0.0f, Object::kEyeHeight};
const glm::vec3 kUp {0.0f, 0.0f, 1.0f};
// kEdgeClearance of Walkmesh::sweep: a walk ends this far short of the walker
// touching a wall.
constexpr float kWallGap = 0.03f;

/** What lies over the yard of Ground from x = 11 to 15, if anything. */
struct OverYard {
    /** A part of the yard itself, 3 up. */
    bool balcony {false};
    /** A room of its own, this high up. */
    std::optional<float> gallery {};
};

/**
 * An area loaded as the game loads one, in a scene of its own, with walkmeshes
 * read from files. Seen from above:
 *
 *   y=10 +---------------------+
 *        |                     |
 *      6 |                     +------------+--------+
 *        |        hall      doorway  yard   |  ramp  |
 *      4 |      |              +------------+--------+
 *        |      | a wall       |            16       20
 *      0 +------+--------------+
 *        0      3              10
 *
 * The hall has a wall round it but for the doorway, and the ground of the yard
 * and the ramp just ends. The ramp rises by 2. An awning lies over the yard
 * from x = 15 to 16 and rises from 2 to 3. Behind the hall, up to y = 12, is a
 * ledge nobody walks on. The layout's first room is a sky, which has no
 * walkmesh.
 */
struct Ground {
    graphics::VertexSetupGL gl;
    TestEngine engine;
    StubConsole console;
    graphics::GraphicsOptions graphicsOptions;
    std::unique_ptr<scene::SceneGraph> graph;
    std::unique_ptr<Game> game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> walker;
    std::shared_ptr<Creature> speaker;

    explicit Ground(const OverYard &over = {}, GameID gameId = GameID::KotOR) {
        markMainThread(); // walkmeshes hand their outlines to the device
        engine.init();
        auto &services = engine.services();
        auto &surfaces = dynamic_cast<MockSurfaces &>(services.game.surfaces);
        ON_CALL(surfaces, getWalkableSurfaces()).WillByDefault(Return(std::set<uint32_t> {kDirt}));
        ON_CALL(surfaces, getWalkcheckSurfaces()).WillByDefault(Return(std::set<uint32_t> {kDirt, kNonWalk}));
        ON_CALL(surfaces, isWalkable(_)).WillByDefault(Invoke([](int surface) { return std::cmp_equal(surface, kDirt); }));
        graph = std::make_unique<scene::SceneGraph>(
            "test", engine.sceneModule().renderPipelineFactory(), graphicsOptions, services.graphics, services.audio, services.resource);
        graph->setWalkableSurfaces({kDirt});
        graph->setWalkcheckSurfaces({kDirt, kNonWalk});
        graph->setLineOfSightSurfaces({kDirt, kNonWalk, kObscuring});
        ON_CALL(engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(*graph));

        engine.serveTable("genericdoors", TwoDA::Builder().columns({"modelname", "blocksight"}).row({"door", "1"}).row({"door", "0"}));
        engine.serveTable("placeables", TwoDA::Builder().columns({"modelname"}).row({"crate"}).row({"kerb"}).row({"locker"}));
        engine.serveTable("placeableobjsnds", TwoDA::Builder().columns({"armortype"}).row({""}));
        for (const char *name : {"door", "crate", "kerb", "locker"}) {
            ON_CALL(engine.resourceModule().models(), get(name)).WillByDefault(Return(scene::makeHookedModel(name, {})));
        }
        serveRooms(over);
        serveObjects();

        game = std::make_unique<Game>(gameId, "", engine.options(), services, console);
        area = game->newArea();
        TestGameModule::loadAreaLayout(*area);
        walker = game->newCreature();
        speaker = game->newCreature();
    }

    std::shared_ptr<Door> addDoor(DoorState state = DoorState::Closed, int type = kSolidDoor) {
        auto door = game->newDoor();
        door->deserialize(*placedAt(kDoorway)
                               .field(Gff::Field::newByte("GenericType", static_cast<uint32_t>(type)))
                               .field(Gff::Field::newByte("OpenState", static_cast<uint32_t>(state)))
                               .build(),
                          SerializedIdentityContext::templateResource());
        area->add(door);
        return door;
    }

    std::shared_ptr<Placeable> addPlaceable(int appearance, const glm::vec3 &position) {
        auto placeable = game->newPlaceable();
        placeable->deserialize(*placedAt(position)
                                    .field(Gff::Field::newDword("Appearance", static_cast<uint32_t>(appearance)))
                                    .build(),
                               SerializedIdentityContext::templateResource());
        area->add(placeable);
        return placeable;
    }

    Area::DirectLineTest walk(const glm::vec3 &from, const glm::vec3 &to) const {
        return area->testDirectLine(*walker, from, to);
    }

    Area::DirectLineTest step(const glm::vec3 &from, const glm::vec3 &to) const {
        return area->testWalkStep(*walker, from, to);
    }

    /** Whether the walker can go there both straight and as a step of a walk. */
    bool canWalk(const glm::vec3 &from, const glm::vec3 &to) const {
        return walk(from, to).result == Area::DirectLine::Clear &&
               step(from, to).result == Area::DirectLine::Clear;
    }

    bool canSee(const glm::vec3 &from, const glm::vec3 &to, const Object *target = nullptr) const {
        return area->isEyeLineClear(from + kEye, to + kEye, std::nullopt, target ? std::make_optional(std::cref(*target)) : std::nullopt);
    }

    float muffled(const glm::vec3 &from, const glm::vec3 &to) const {
        return area->soundObstruction(from + kEye, to + kEye);
    }

    /** What a voice loses on its way through the hall along y = 8, to a Listen check. */
    int voiceLost() const {
        return area->soundOcclusion(*walker, *speaker, glm::vec3(1.0f, 8.0f, 0.0f) + kEye, glm::vec3(9.0f, 8.0f, 0.0f) + kEye);
    }

private:
    static Gff::Builder placedAt(const glm::vec3 &position) {
        return Gff::Builder()
            .field(Gff::Field::newFloat("X", position.x))
            .field(Gff::Field::newFloat("Y", position.y))
            .field(Gff::Field::newFloat("Z", position.z));
    }

    void serveWalkmesh(const std::string &name, ResType type, std::shared_ptr<graphics::Walkmesh> walkmesh) {
        ON_CALL(engine.resourceModule().walkmeshes(), get(name, type)).WillByDefault(Return(std::move(walkmesh)));
    }

    void serveRooms(const OverYard &over) {
        const glm::vec2 doorwayLow {10.0f, 4.0f};
        const glm::vec2 doorwayHigh {10.0f, 6.0f};

        graphics::Walkmesh hall;
        graphics::addFloor(hall, {0.0f, 0.0f}, doorwayLow, 0.0f, kDirt);
        graphics::addFloor(hall, {0.0f, 4.0f}, doorwayHigh, 0.0f, kDirt);
        graphics::addFloor(hall, {0.0f, 6.0f}, {10.0f, 10.0f}, 0.0f, kDirt);
        const auto hallFloors = static_cast<uint32_t>(hall.faces.size());
        const std::vector<glm::vec2> round {doorwayLow, {10.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 10.0f}, {10.0f, 10.0f}, doorwayHigh};
        for (size_t i = 1; i < round.size(); ++i) {
            graphics::addWall(hall, round[i - 1], round[i], 0.0f, kWallHeight, kNonWalk);
        }
        graphics::addWall(hall, {3.0f, 4.0f}, {3.0f, 0.0f}, 0.0f, kWallHeight, kNonWalk);
        graphics::addFloor(hall, {0.0f, 10.0f}, {10.0f, 12.0f}, 0.0f, kNonWalk);
        serveWalkmesh("hall", ResType::Wok, graphics::asRoomWalkmesh(hall, hallFloors, {{.from = doorwayLow, .to = doorwayHigh, .room = kYard}}));

        graphics::Walkmesh yard;
        graphics::addFloor(yard, doorwayLow, {16.0f, 6.0f}, 0.0f, kDirt);
        graphics::addRamp(yard, {16.0f, 4.0f}, {20.0f, 6.0f}, 0.0f, 2.0f, kDirt);
        const glm::vec2 overLow {11.0f, 4.0f};
        const glm::vec2 overHigh {15.0f, 6.0f};
        if (over.balcony) {
            graphics::addFloor(yard, overLow, overHigh, 3.0f, kDirt);
        }
        const auto yardFloors = static_cast<uint32_t>(yard.faces.size());
        graphics::addRamp(yard, {15.0f, 4.0f}, {16.0f, 6.0f}, 2.0f, 3.0f, kObscuring);
        serveWalkmesh("yard", ResType::Wok, graphics::asRoomWalkmesh(yard, yardFloors, {{.from = doorwayLow, .to = doorwayHigh, .room = kHall}}));

        auto layout = std::make_shared<Layout>();
        layout->rooms = {{.name = "sky"}, {.name = "hall"}, {.name = "yard"}};
        if (over.gallery) {
            graphics::Walkmesh gallery;
            graphics::addFloor(gallery, overLow, overHigh, *over.gallery, kDirt);
            serveWalkmesh("gallery", ResType::Wok, graphics::asRoomWalkmesh(gallery, /*floors=*/2));
            layout->rooms.push_back({.name = "gallery"});
        }
        ON_CALL(engine.resourceModule().layouts(), get(_)).WillByDefault(Return(layout));
    }

    void serveObjects() {
        // Shut, the door fills the doorway. Open, its leaf stands along the
        // side of the yard, or of the hall.
        graphics::Walkmesh shut;
        graphics::addWall(shut, {0.0f, 1.0f}, {0.0f, -1.0f}, 0.0f, kWallHeight, kNonWalk);
        serveWalkmesh("door0", ResType::Dwk, graphics::asObjectWalkmesh(shut));
        graphics::Walkmesh intoYard;
        graphics::addWall(intoYard, {0.0f, 1.0f}, {2.0f, 1.0f}, 0.0f, kWallHeight, kNonWalk);
        serveWalkmesh("door1", ResType::Dwk, graphics::asObjectWalkmesh(intoYard));
        graphics::Walkmesh intoHall;
        graphics::addWall(intoHall, {0.0f, 1.0f}, {-2.0f, 1.0f}, 0.0f, kWallHeight, kNonWalk);
        serveWalkmesh("door2", ResType::Dwk, graphics::asObjectWalkmesh(intoHall));

        const float half = kPlaceableWidth / 2.0f;
        // An outline on the floor, as nearly every shipped placeable has.
        graphics::Walkmesh crate;
        graphics::addFloor(crate, {-half, -half}, {half, half}, 0.0f, kNonWalk);
        serveWalkmesh("crate", ResType::Pwk, graphics::asObjectWalkmesh(crate));
        // A wall ankle high, which its walkmesh places beside the object.
        graphics::Walkmesh kerb;
        kerb.position = {0.5f, 0.0f, 0.0f};
        graphics::addWall(kerb, {0.5f, half}, {0.5f, -half}, 0.0f, 0.2f, kNonWalk);
        serveWalkmesh("kerb", ResType::Pwk, graphics::asObjectWalkmesh(kerb));
        // Walls taller than an eye on all four sides, as a force cage has.
        const std::vector<glm::vec2> corners {{half, half}, {half, -half}, {-half, -half}, {-half, half}, {half, half}};
        graphics::Walkmesh locker;
        for (size_t i = 1; i < corners.size(); ++i) {
            graphics::addWall(locker, corners[i], corners[i - 1], 0.0f, 2.0f, kNonWalk);
        }
        serveWalkmesh("locker", ResType::Pwk, graphics::asObjectWalkmesh(locker));
    }
};

} // namespace

TEST(AreaGround, a_point_stands_on_the_room_under_it) {
    Ground ground;
    const auto &area = *ground.area;

    const glm::vec3 inHall {5.0f, 5.0f, 0.0f};
    EXPECT_TRUE(area.hasRoomAt(inHall));
    EXPECT_FLOAT_EQ(0.0f, area.groundHeight(inHall, Area::GroundFace::Locating));
    EXPECT_EQ(kUp, area.groundNormal(inHall));

    // Halfway up the ramp, which climbs 1 for every 2.
    const glm::vec3 onRamp {18.0f, 5.0f, 0.0f};
    EXPECT_FLOAT_EQ(1.0f, area.groundHeight(onRamp, Area::GroundFace::Locating));
    EXPECT_FLOAT_EQ(1.0f, area.groundHeight(onRamp, Area::GroundFace::Top));
    EXPECT_LT(glm::distance(glm::normalize(glm::vec3(-1.0f, 0.0f, 2.0f)), area.groundNormal(onRamp)), 1e-5f);
    EXPECT_TRUE(area.isPositionWalkable(onRamp));

    const glm::vec3 outside {15.0f, 1.0f, 0.0f};
    EXPECT_FALSE(area.hasRoomAt(outside));
    EXPECT_FALSE(area.isPositionWalkable(outside));
    EXPECT_FLOAT_EQ(0.0f, area.groundHeight(outside, Area::GroundFace::Locating));
    EXPECT_EQ(kUp, area.groundNormal(outside));
}

TEST(AreaGround, an_object_is_in_the_room_it_stands_over) {
    Ground ground;
    auto crate = ground.addPlaceable(kCrate, {5.0f, 8.0f, 0.0f});
    ASSERT_TRUE(crate->room());
    EXPECT_EQ("hall", crate->room()->name());

    crate->setPosition({13.0f, 5.0f, 0.0f});
    ground.area->determineObjectRoom(*crate);
    ASSERT_TRUE(crate->room());
    EXPECT_EQ("yard", crate->room()->name());
}

TEST(AreaGround, a_point_keeps_to_its_own_floor_where_another_lies_over_it) {
    EXPECT_FALSE(Ground().area->hasStackedFloors());
    Ground ground({.balcony = true});
    const auto &area = *ground.area;
    ASSERT_TRUE(area.hasStackedFloors());

    const glm::vec3 under {13.0f, 5.0f, 0.0f};
    const glm::vec3 over {13.0f, 5.0f, 3.0f};
    EXPECT_FLOAT_EQ(0.0f, area.groundHeight(under, Area::GroundFace::Locating));
    EXPECT_FLOAT_EQ(0.0f, area.groundHeight(under, Area::GroundFace::Top));
    EXPECT_FLOAT_EQ(3.0f, area.groundHeight(over, Area::GroundFace::Locating));
    EXPECT_FLOAT_EQ(3.0f, area.groundHeight(over, Area::GroundFace::Top));
    EXPECT_TRUE(area.isAtLevelOf(under, 0.0f));
    EXPECT_FALSE(area.isAtLevelOf(over, 0.0f));

    scene::Collision highest;
    ASSERT_TRUE(area.testRoomSurface(glm::vec2(under), highest));
    EXPECT_FLOAT_EQ(3.0f, highest.intersection.z);
}

TEST(AreaGround, the_level_of_something_is_that_of_the_floor_found_from_its_height) {
    Ground ground({.balcony = true});
    const auto &area = *ground.area;

    EXPECT_TRUE(area.isAtLevelOf({13.0f, 5.0f, 3.0f}, 1.5f)) << "from between the two floors the upper is found";
    EXPECT_FALSE(area.isAtLevelOf({13.0f, 5.0f, 0.0f}, 1.5f));
    // Over no room.
    EXPECT_TRUE(area.isAtLevelOf({15.0f, 1.0f, 1.0f}, 1.5f));
    EXPECT_FALSE(area.isAtLevelOf({15.0f, 1.0f, 3.0f}, 1.5f));
}

TEST(AreaGround, an_awning_over_the_ground_is_its_surface_and_top_but_nobody_stands_on_it) {
    Ground ground;
    auto &area = *ground.area;
    const glm::vec3 underAwning {15.5f, 5.2f, 0.0f};
    const glm::vec3 inYard {13.0f, 5.0f, 0.0f};
    const glm::vec3 onLedge {5.2f, 11.0f, 0.0f};
    const glm::vec3 outside {15.0f, 1.0f, 0.0f};

    EXPECT_EQ(kObscuring, area.getSurfaceMaterial(underAwning));
    EXPECT_NEAR(2.5f, area.groundHeight(underAwning, Area::GroundFace::Top), 1e-4f);
    EXPECT_FLOAT_EQ(0.0f, area.groundHeight(underAwning, Area::GroundFace::Locating));
    EXPECT_EQ(kUp, area.groundNormal(underAwning));
    EXPECT_TRUE(area.isPositionWalkable(underAwning));

    EXPECT_TRUE(area.stepCreatureTo(ground.walker, underAwning));
    EXPECT_FLOAT_EQ(0.0f, ground.walker->position().z);
    ground.walker->setPosition(underAwning + glm::vec3(0.0f, 0.0f, 0.5f));
    area.groundCreature(*ground.walker);
    EXPECT_FLOAT_EQ(0.0f, ground.walker->position().z);

    EXPECT_EQ(kDirt, area.getSurfaceMaterial(inYard));
    EXPECT_EQ(kNonWalk, area.getSurfaceMaterial(onLedge));
    EXPECT_FALSE(area.isPositionWalkable(onLedge));
    EXPECT_EQ(0, area.getSurfaceMaterial(outside));
}

TEST(AreaGround, a_step_puts_a_creature_on_the_ground_of_the_room_it_enters) {
    Ground ground;
    auto &walker = *ground.walker;
    const glm::vec3 inHall {5.2f, 9.0f, 0.0f};
    ASSERT_TRUE(ground.area->stepCreatureTo(ground.walker, inHall));
    ASSERT_TRUE(walker.room());
    EXPECT_EQ("hall", walker.room()->name());

    // Onto the ledge, and off the rooms.
    EXPECT_FALSE(ground.area->stepCreatureTo(ground.walker, {5.2f, 11.0f, 0.0f}));
    EXPECT_FALSE(ground.area->stepCreatureTo(ground.walker, {15.0f, 1.0f, 0.0f}));
    EXPECT_EQ(inHall, walker.position());
    EXPECT_EQ("hall", walker.room()->name());

    // Halfway up the ramp.
    EXPECT_TRUE(ground.area->stepCreatureTo(ground.walker, {18.0f, 5.0f, 0.0f}));
    EXPECT_FLOAT_EQ(1.0f, walker.position().z);
    EXPECT_EQ("yard", walker.room()->name());
}

TEST(AreaGround, a_creature_stays_on_the_ground_of_the_room_it_was_last_found_in_only_in_tsl) {
    for (GameID gameId : {GameID::KotOR, GameID::TSL}) {
        const bool tsl = gameId == GameID::TSL;
        Ground ground({.gallery = 0.4f}, gameId);
        auto &walker = *ground.walker;
        ASSERT_FALSE(ground.area->hasStackedFloors());

        // On the level of the yard and not of the gallery, which counts only
        // where floors lie over others.
        walker.setGroundRoomHint(kGallery);
        walker.setPosition({13.0f, 5.0f, -0.8f});
        ground.area->groundCreature(walker);
        EXPECT_FLOAT_EQ(tsl ? 0.4f : 0.0f, walker.position().z);
        EXPECT_EQ(tsl ? kGallery : kYard, walker.groundRoomHint());

        walker.setPosition({5.0f, 5.2f, 0.2f});
        ground.area->groundCreature(walker);
        EXPECT_FLOAT_EQ(0.0f, walker.position().z);
        EXPECT_EQ(kHall, walker.groundRoomHint());
    }
}

TEST(AreaGround, a_creature_on_the_level_of_another_room_leaves_the_one_it_was_last_found_in) {
    Ground ground({.gallery = 3.0f}, GameID::TSL);
    auto &walker = *ground.walker;
    ASSERT_TRUE(ground.area->hasStackedFloors());

    walker.setGroundRoomHint(kGallery);
    walker.setPosition({13.0f, 5.0f, 1.5f});
    ground.area->groundCreature(walker);
    EXPECT_FLOAT_EQ(3.0f, walker.position().z) << "on the level of neither";
    EXPECT_EQ(kGallery, walker.groundRoomHint());

    walker.setPosition({13.0f, 5.0f, 0.5f});
    ground.area->groundCreature(walker);
    EXPECT_FLOAT_EQ(0.0f, walker.position().z);
    EXPECT_EQ(kYard, walker.groundRoomHint());
}

TEST(AreaGround, the_force_rating_of_a_place_is_that_of_the_room_under_it_in_tsl) {
    resource::generated::ARE are;
    are.Rooms = {{.ForceRating = 3, .RoomName = "Yard"}};
    for (GameID gameId : {GameID::KotOR, GameID::TSL}) {
        Ground ground({}, gameId);
        TestGameModule::loadAreaARE(*ground.area, are);

        EXPECT_EQ(gameId == GameID::TSL ? 3 : 0, ground.area->getRoomForceRating({13.0f, 5.0f, 0.0f}));
        EXPECT_EQ(0, ground.area->getRoomForceRating({5.0f, 5.0f, 0.0f}));
        EXPECT_EQ(0, ground.area->getRoomForceRating({15.0f, 1.0f, 0.0f}));
    }
}

TEST(AreaGround, the_room_shown_around_is_the_first_until_the_leader_stands_in_another) {
    Ground ground;
    auto &area = *ground.area;
    const auto isShown = [&area](const glm::vec3 &point) { return area.roomUnder(point)->isVisible(); };
    const glm::vec3 inHall {5.0f, 5.2f, 0.0f};
    const glm::vec3 inYard {13.0f, 5.0f, 0.0f};
    // Neither room sees the other.
    ON_CALL(ground.engine.resourceModule().visibilities(), get(_)).WillByDefault(Return(std::make_shared<Visibility>()));
    TestGameModule::loadAreaVisibility(area);

    area.updateRoomVisibility();
    EXPECT_TRUE(isShown(inHall));
    EXPECT_FALSE(isShown(inYard));

    ground.game->party().addMember(kNpcPlayer, ground.walker);
    ground.walker->setPosition(inYard);
    area.updateRoomVisibility();
    EXPECT_FALSE(isShown(inHall));
    EXPECT_TRUE(isShown(inYard));

    // Off the rooms the last one stays.
    ground.walker->setPosition({15.0f, 1.0f, 0.0f});
    area.updateRoomVisibility();
    EXPECT_TRUE(isShown(inYard));
    EXPECT_FALSE(isShown(inHall));
}

TEST(AreaGround, a_straight_walk_goes_from_room_to_room_and_ends_where_the_ground_does) {
    Ground ground;
    const float reach = ground.walker->personalSpace() + kWallGap;

    EXPECT_EQ(Area::DirectLine::Clear, ground.walk({5.0f, 5.0f, 0.0f}, {18.0f, 5.0f, 1.0f}).result);

    const auto offTheYard = ground.walk({13.0f, 5.0f, 0.0f}, {13.0f, 9.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::LeavesRooms, offTheYard.result);
    EXPECT_LT(glm::distance(glm::vec3(13.0f, 6.0f, 0.0f), offTheYard.stopPoint), 1e-4f);
    EXPECT_LT(glm::distance(glm::vec3(0.0f, -1.0f, 0.0f), offTheYard.normal), 1e-5f);

    const auto intoTheWall = ground.walk({1.0f, 2.0f, 0.0f}, {6.0f, 2.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::Blocked, intoTheWall.result);
    EXPECT_LT(glm::distance(glm::vec3(3.0f - reach, 2.0f, 0.0f), intoTheWall.stopPoint), 1e-4f);
    EXPECT_LT(glm::distance(glm::vec3(-1.0f, 0.0f, 0.0f), intoTheWall.normal), 1e-5f);
    EXPECT_FALSE(intoTheWall.door);
}

TEST(AreaGround, a_door_stops_a_walk_as_it_stands) {
    const glm::vec3 inHall {5.0f, 5.0f, 0.0f};
    const glm::vec3 inYard {13.0f, 5.0f, 0.0f};
    {
        Ground ground;
        auto door = ground.addDoor();
        const auto test = ground.walk(inHall, inYard);
        EXPECT_EQ(Area::DirectLine::Blocked, test.result);
        EXPECT_LT(glm::distance(kDoorway - glm::vec3(ground.walker->personalSpace() + kWallGap, 0.0f, 0.0f), test.stopPoint), 1e-4f);
        ASSERT_TRUE(test.door);
        EXPECT_EQ(door.get(), &test.door->get());
        EXPECT_TRUE(ground.area->isClosedDoorBetween(inHall, inYard));
    }
    // By the open leaf, in the yard or in the hall.
    const glm::vec3 leafInYard {11.0f, 5.9f, 0.0f};
    const glm::vec3 leafInHall {9.0f, 5.9f, 0.0f};
    for (DoorState state : {DoorState::Opened1, DoorState::Opened2}) {
        Ground ground;
        ground.addDoor(state);
        EXPECT_EQ(Area::DirectLine::Clear, ground.walk(inHall, inYard).result);
        EXPECT_FALSE(ground.area->isClosedDoorBetween(inHall, inYard));
        EXPECT_EQ(state != DoorState::Opened1, ground.area->isSafeLocationPoint(leafInYard, *ground.walker));
        EXPECT_EQ(state != DoorState::Opened2, ground.area->isSafeLocationPoint(leafInHall, *ground.walker));
    }
}

TEST(AreaGround, a_door_opened_and_shut_in_play_leaves_the_way_and_takes_it_again) {
    Ground ground;
    const glm::vec3 inHall {5.0f, 5.0f, 0.0f};
    const glm::vec3 inYard {13.0f, 5.0f, 0.0f};
    auto door = ground.addDoor();

    door->open();
    ground.area->update(0.0f);
    EXPECT_EQ(Area::DirectLine::Clear, ground.walk(inHall, inYard).result);

    door->close();
    ground.area->update(0.0f);
    EXPECT_EQ(Area::DirectLine::Blocked, ground.walk(inHall, inYard).result);
}

TEST(AreaGround, a_step_is_stopped_by_walls_on_a_line_just_above_the_ground) {
    Ground ground;
    auto door = ground.addDoor();
    const auto step = [&ground](const glm::vec3 &from, const glm::vec3 &to) {
        const auto test = ground.step(from, to);
        EXPECT_EQ(test.result == Area::DirectLine::Blocked, ground.area->isWalkLineBlocked(*ground.walker, from, to));
        return test;
    };

    EXPECT_EQ(Area::DirectLine::Clear, step({4.0f, 5.0f, 0.0f}, {8.0f, 5.0f, 0.0f}).result);

    const auto intoTheWall = step({1.0f, 2.0f, 0.0f}, {6.0f, 2.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::Blocked, intoTheWall.result);
    EXPECT_LT(glm::distance(glm::vec3(3.0f, 2.0f, 0.0f), intoTheWall.stopPoint), 1e-4f);
    EXPECT_FALSE(intoTheWall.door);

    const auto intoTheDoor = step({8.0f, 5.0f, 0.0f}, {12.0f, 5.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::Blocked, intoTheDoor.result);
    ASSERT_TRUE(intoTheDoor.door);
    EXPECT_EQ(door.get(), &intoTheDoor.door->get());

    ground.addPlaceable(kKerb, {13.0f, 5.0f, 0.0f});
    const auto overTheKerb = step({11.0f, 5.0f, 0.0f}, {15.0f, 5.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::Blocked, overTheKerb.result);
    EXPECT_LT(glm::distance(glm::vec3(13.5f, 5.0f, 0.0f), overTheKerb.stopPoint), 1e-4f);
    EXPECT_FALSE(overTheKerb.door);
}

TEST(AreaGround, a_step_ends_where_the_ground_does_unless_it_meets_a_wall_there) {
    Ground ground;
    const glm::vec3 south {0.0f, -1.0f, 0.0f};
    const glm::vec3 inYard {12.0f, 5.0f, 0.0f};
    const glm::vec3 pastYard {12.0f, 9.0f, 0.0f};
    const glm::vec3 yardsEdge {12.0f, 6.0f, 0.0f};

    const auto offTheYard = ground.step(inYard, pastYard);
    EXPECT_EQ(Area::DirectLine::LeavesRooms, offTheYard.result);
    EXPECT_LT(glm::distance(yardsEdge, offTheYard.stopPoint), 1e-4f);
    EXPECT_LT(glm::distance(south, offTheYard.normal), 1e-5f);

    // Past the edge, but within the walker's personal space of it.
    ground.addPlaceable(kLocker, {12.0f, 6.7f, 0.0f});
    const auto intoTheLocker = ground.step(inYard, pastYard);
    EXPECT_EQ(Area::DirectLine::Blocked, intoTheLocker.result);
    EXPECT_LT(glm::distance(yardsEdge, intoTheLocker.stopPoint), 1e-4f);

    const auto intoTheHallsWall = ground.step({8.0f, 2.0f, 0.0f}, {12.0f, 2.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::Blocked, intoTheHallsWall.result);
    EXPECT_LT(glm::distance(glm::vec3(10.0f, 2.0f, 0.0f), intoTheHallsWall.stopPoint), 1e-4f);

    const glm::vec3 outside {15.0f, 1.0f, 0.0f};
    const auto fromNowhere = ground.step(outside, outside - south);
    EXPECT_EQ(Area::DirectLine::LeavesRooms, fromNowhere.result);
    EXPECT_EQ(outside, fromNowhere.stopPoint);
    EXPECT_LT(glm::distance(south, fromNowhere.normal), 1e-5f);
}

TEST(AreaGround, a_creature_in_the_way_stops_a_straight_walk) {
    Ground ground;
    ground.area->add(ground.speaker);
    ground.speaker->setPosition({8.5f, 5.0f, 0.0f});

    const auto stopped = ground.walk({6.0f, 5.0f, 0.0f}, {13.0f, 5.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::CreatureBlocked, stopped.result);
    ASSERT_TRUE(stopped.blocker);
    EXPECT_EQ(ground.speaker.get(), &stopped.blocker->get());
    EXPECT_LT(stopped.stopPoint.x, 8.5f);
    EXPECT_GT(stopped.stopPoint.x, 6.0f);
}

TEST(AreaGround, a_creature_stops_a_step_before_a_wall_only_from_an_earlier_room) {
    Ground ground;
    ground.addPlaceable(kKerb, {13.0f, 5.0f, 0.0f});
    ground.area->add(ground.speaker);
    const glm::vec3 from {6.0f, 5.0f, 0.0f};
    const glm::vec3 to {15.0f, 5.0f, 0.0f};

    ground.speaker->setPosition({8.5f, 5.0f, 0.0f});
    const auto inTheHall = ground.step(from, to);
    EXPECT_EQ(Area::DirectLine::CreatureBlocked, inTheHall.result);
    ASSERT_TRUE(inTheHall.blocker);
    EXPECT_EQ(ground.speaker.get(), &inTheHall.blocker->get());

    ground.speaker->setPosition({12.0f, 5.0f, 0.0f});
    EXPECT_EQ(Area::DirectLine::Blocked, ground.step(from, to).result);
}

TEST(AreaGround, an_outline_on_the_floor_is_in_the_way_of_a_body) {
    Ground ground;
    const glm::vec3 place {5.0f, 8.0f, 0.0f};
    const glm::vec3 from {2.0f, 8.0f, 0.0f};
    const glm::vec3 to {8.0f, 8.0f, 0.0f};
    auto crate = ground.addPlaceable(kCrate, place);

    EXPECT_EQ(Area::DirectLine::Blocked, ground.walk(from, to).result);
    EXPECT_FALSE(ground.area->isSafeLocationPoint(place, *ground.walker));
    const auto found = ground.area->findStaticWallAlong(from, to, *ground.walker, 0.0f, 1.0f);
    ASSERT_TRUE(found);
    EXPECT_EQ(crate.get(), &found->get());
}

TEST(AreaGround, a_creature_walks_through_a_door_it_is_told_to_ignore) {
    Ground ground;
    auto door = ground.addDoor();
    EXPECT_FALSE(ground.canWalk({8.0f, 5.0f, 0.0f}, {12.0f, 5.0f, 0.0f}));

    ground.walker->setIgnoredObject(door->id());
    EXPECT_TRUE(ground.canWalk({8.0f, 5.0f, 0.0f}, {12.0f, 5.0f, 0.0f}));
}

TEST(AreaGround, a_shut_door_hides_what_is_behind_it_and_not_itself) {
    const glm::vec3 inHall {5.0f, 5.0f, 0.0f};
    const glm::vec3 inYard {13.0f, 5.0f, 0.0f};
    for (DoorState state : {DoorState::Closed, DoorState::Opened1, DoorState::Opened2}) {
        Ground ground;
        auto door = ground.addDoor(state);
        EXPECT_EQ(state != DoorState::Closed, ground.canSee(inHall, inYard));
        EXPECT_TRUE(ground.canSee(inHall, inYard, door.get()));
    }
}

TEST(AreaGround, an_archer_sees_through_a_door_that_lets_sight_through) {
    const glm::vec3 from {5.0f, 5.0f, Object::kEyeHeight};
    const glm::vec3 to {13.0f, 5.0f, Object::kEyeHeight};
    for (int type : {kSolidDoor, kSeeThroughDoor}) {
        Ground ground;
        ground.addDoor(DoorState::Closed, type);
        EXPECT_FALSE(ground.area->isEyeLineClear(from, to, std::nullopt, std::nullopt));
        EXPECT_EQ(type == kSeeThroughDoor, ground.area->isEyeLineClear(from, to, std::nullopt, std::nullopt, /*pastSeeThroughDoor=*/true));
    }
}

TEST(AreaGround, a_placeables_walls_turn_move_and_go_with_it) {
    Ground ground;
    const glm::vec3 place {5.0f, 8.0f, 0.0f};
    const glm::vec3 west {2.0f, 8.0f, 0.0f};
    const glm::vec3 east {8.0f, 8.0f, 0.0f};
    // Passes the locker by 0.7: clear of its side, not of a corner turned that way.
    const glm::vec3 aside {0.0f, 0.7f, 0.0f};
    auto locker = ground.addPlaceable(kLocker, place);
    EXPECT_FALSE(ground.canSee(west, east));
    EXPECT_TRUE(ground.canSee(west + aside, east + aside));

    locker->setFacing(glm::quarter_pi<float>());
    EXPECT_FALSE(ground.canSee(west + aside, east + aside));

    locker->setPosition({5.0f, 2.0f, 0.0f});
    EXPECT_TRUE(ground.canSee(west, east));
    EXPECT_FALSE(ground.canSee({4.0f, 2.0f, 0.0f}, {6.0f, 2.0f, 0.0f}));

    ground.area->destroyObject(*locker);
    ground.area->update(0.0f);
    EXPECT_TRUE(ground.canSee({4.0f, 2.0f, 0.0f}, {6.0f, 2.0f, 0.0f}));
}

TEST(AreaGround, an_outline_on_the_floor_hides_and_muffles_nothing) {
    Ground ground;
    const glm::vec3 from {2.0f, 8.0f, 0.0f};
    const glm::vec3 to {8.0f, 8.0f, 0.0f};
    ground.addPlaceable(kCrate, {5.0f, 8.0f, 0.0f});

    EXPECT_TRUE(ground.canSee(from, to));
    EXPECT_FLOAT_EQ(0.0f, ground.muffled(from, to));
}

TEST(AreaGround, what_a_creature_sees_is_hidden_by_rooms_and_not_by_placeables) {
    Ground ground;
    ground.walker->setPosition({1.0f, 2.0f, 0.0f});
    auto behindTheWall = ground.addPlaceable(kCrate, {6.0f, 2.0f, 0.0f});
    auto besideIt = ground.addPlaceable(kCrate, {6.0f, 8.0f, 0.0f});
    ground.addPlaceable(kLocker, {3.5f, 5.0f, 0.0f});

    EXPECT_FALSE(ground.area->isObjectSeen(*ground.walker, *behindTheWall));
    EXPECT_TRUE(ground.area->isObjectSeen(*ground.walker, *besideIt));
}

TEST(AreaGround, a_sound_is_muffled_by_a_wall_and_more_by_a_door) {
    Ground ground;
    ground.addDoor();

    EXPECT_FLOAT_EQ(0.0f, ground.muffled({4.0f, 5.0f, 0.0f}, {9.0f, 5.0f, 0.0f}));
    EXPECT_FLOAT_EQ(0.4f, ground.muffled({1.0f, 2.0f, 0.0f}, {6.0f, 2.0f, 0.0f}));
    EXPECT_FLOAT_EQ(0.55f, ground.muffled({5.0f, 5.0f, 0.0f}, {13.0f, 5.0f, 0.0f}));
}

TEST(AreaGround, a_voice_goes_round_a_placeable_indoors) {
    Ground ground;
    resource::generated::ARE are;
    are.Flags = 1; // the bit of an interior
    TestGameModule::loadAreaARE(*ground.area, are);
    EXPECT_EQ(0, ground.voiceLost());

    ground.addPlaceable(kLocker, {5.0f, 8.0f, 0.0f});
    EXPECT_EQ(-2, ground.voiceLost());
}

// A line that meets a placeable's wall knows whose it is.

TEST(AreaGround, a_placeable_is_not_hidden_by_its_own_walls) {
    Ground ground;
    const glm::vec3 place {5.0f, 8.0f, 0.0f};
    const glm::vec3 before {2.0f, 8.0f, 0.0f};
    const glm::vec3 behind {7.0f, 8.0f, 0.0f};
    auto locker = ground.addPlaceable(kLocker, place);
    auto other = ground.addPlaceable(kLocker, behind);

    EXPECT_TRUE(ground.canSee(before, place, locker.get()));
    EXPECT_FALSE(ground.canSee(before, behind, other.get())) << "the first stands before it";
    EXPECT_FALSE(ground.canSee(before, place));
}

TEST(AreaGround, a_creature_walks_through_a_placeable_it_is_told_to_ignore) {
    Ground ground;
    auto locker = ground.addPlaceable(kLocker, {5.0f, 8.0f, 0.0f});
    EXPECT_FALSE(ground.canWalk({2.0f, 8.0f, 0.0f}, {8.0f, 8.0f, 0.0f}));

    ground.walker->setIgnoredObject(locker->id());
    EXPECT_TRUE(ground.canWalk({2.0f, 8.0f, 0.0f}, {8.0f, 8.0f, 0.0f}));
}

TEST(AreaGround, a_sound_is_muffled_once_by_a_placeable_and_not_by_the_one_it_comes_from) {
    Ground ground;
    const glm::vec3 place {5.0f, 8.0f, 0.0f};
    ground.addPlaceable(kLocker, place);

    EXPECT_FLOAT_EQ(0.4f, ground.muffled({2.0f, 8.0f, 0.0f}, {8.0f, 8.0f, 0.0f})) << "in through one wall and out through another";
    EXPECT_FLOAT_EQ(0.0f, ground.muffled(place, {8.0f, 8.0f, 0.0f}));
}

TEST(AreaGround, a_voice_outdoors_loses_nothing_to_one_placeable_and_five_a_metre_between_two) {
    Ground ground;
    EXPECT_EQ(0, ground.voiceLost());

    ground.addPlaceable(kLocker, {4.0f, 8.0f, 0.0f});
    EXPECT_EQ(0, ground.voiceLost());

    ground.addPlaceable(kLocker, {7.0f, 8.0f, 0.0f});
    EXPECT_EQ(-15, ground.voiceLost());
}
