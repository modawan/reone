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
#include "reone/game/object/placeable.h"
#include "reone/game/room.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/resource/layout.h"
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

namespace {

// Rows of surfacemat.2da: dirt is walked on, and nobody walks on the other.
constexpr uint32_t kDirt = 1;
constexpr uint32_t kNonWalk = 7;

// Arbitrary, but taller than anybody.
constexpr float kWallHeight = 4.0f;
// The rooms' places in the layout.
constexpr int kHall = 1;
constexpr int kYard = 2;

// Rows of the test's placeables.2da.
constexpr int kCrate = 0;

const glm::vec3 kUp {0.0f, 0.0f, 1.0f};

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
 * and the ramp just ends. The ramp rises by 2. A balcony can lie 3 over the
 * yard from x = 11 to 15. The layout's first room is a sky, which has no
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

    explicit Ground(bool balcony = false) {
        markMainThread(); // walkmeshes hand their outlines to the device
        engine.init();
        auto &services = engine.services();
        auto &surfaces = dynamic_cast<MockSurfaces &>(services.game.surfaces);
        ON_CALL(surfaces, getWalkableSurfaces()).WillByDefault(Return(std::set<uint32_t> {kDirt}));
        ON_CALL(surfaces, isWalkable(_)).WillByDefault(Invoke([](int surface) { return std::cmp_equal(surface, kDirt); }));
        graph = std::make_unique<scene::SceneGraph>(
            "test", engine.sceneModule().renderPipelineFactory(), graphicsOptions, services.graphics, services.audio, services.resource);
        graph->setWalkableSurfaces({kDirt});
        graph->setWalkcheckSurfaces({kDirt, kNonWalk});
        ON_CALL(engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(*graph));

        engine.serveTable("placeables", TwoDA::Builder().columns({"modelname"}).row({"crate"}));
        engine.serveTable("placeableobjsnds", TwoDA::Builder().columns({"armortype"}).row({""}));
        ON_CALL(engine.resourceModule().models(), get("crate")).WillByDefault(Return(scene::makeHookedModel("crate", {})));
        serveRooms(balcony);

        game = std::make_unique<Game>(GameID::KotOR, "", engine.options(), services, console);
        area = game->newArea();
        TestGameModule::loadAreaLayout(*area);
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

    void serveRooms(bool balcony) {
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
        serveWalkmesh("hall", ResType::Wok, graphics::asRoomWalkmesh(hall, hallFloors, {{.from = doorwayLow, .to = doorwayHigh, .room = kYard}}));

        graphics::Walkmesh yard;
        graphics::addFloor(yard, doorwayLow, {16.0f, 6.0f}, 0.0f, kDirt);
        graphics::addRamp(yard, {16.0f, 4.0f}, {20.0f, 6.0f}, 0.0f, 2.0f, kDirt);
        if (balcony) {
            graphics::addFloor(yard, {11.0f, 4.0f}, {15.0f, 6.0f}, 3.0f, kDirt);
        }
        serveWalkmesh("yard", ResType::Wok, graphics::asRoomWalkmesh(yard, static_cast<uint32_t>(yard.faces.size()), {{.from = doorwayLow, .to = doorwayHigh, .room = kHall}}));

        auto layout = std::make_shared<Layout>();
        layout->rooms = {{.name = "sky"}, {.name = "hall"}, {.name = "yard"}};
        ON_CALL(engine.resourceModule().layouts(), get(_)).WillByDefault(Return(layout));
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
    Ground ground(/*balcony=*/true);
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
