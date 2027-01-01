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

#include "game.h"

#include "reone/game/object/area.h"
#include "reone/game/room.h"
#include "reone/scene/collision.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/walkmesh.h"

#include "scene.h"
#include "walkmesh.h"

namespace reone {

namespace game {

MockSpells::MockSpells() {
    ON_CALL(*this, range(testing::_)).WillByDefault(testing::ReturnRef(_blankRange));
    ON_CALL(*this, findRange(testing::_)).WillByDefault(testing::Return(std::nullopt));
}

MockSpells::~MockSpells() = default;

MockCameraStyles::MockCameraStyles() = default;
MockCameraStyles::~MockCameraStyles() = default;

MockClasses::MockClasses() = default;
MockClasses::~MockClasses() = default;

MockFeats::MockFeats() = default;
MockFeats::~MockFeats() = default;

MockFootstepSounds::MockFootstepSounds() = default;
MockFootstepSounds::~MockFootstepSounds() = default;

MockGUISounds::MockGUISounds() = default;
MockGUISounds::~MockGUISounds() = default;

MockPortraits::MockPortraits() {
    ON_CALL(*this, portraits()).WillByDefault(::testing::ReturnRef(_portraits));
}
MockPortraits::~MockPortraits() = default;

MockReputes::MockReputes() = default;
MockReputes::~MockReputes() = default;

MockSkills::MockSkills() = default;
MockSkills::~MockSkills() = default;

MockSurfaces::MockSurfaces() {
    ON_CALL(*this, getBlockingSurfaces()).WillByDefault([this] {
        return graphics::SurfaceSet(getWalkcheckSurfaces()).without(graphics::SurfaceSet(getWalkableSurfaces()));
    });
}
MockSurfaces::~MockSurfaces() = default;

MockProjectiles::MockProjectiles() = default;
MockProjectiles::~MockProjectiles() = default;

MockAnimations::MockAnimations() = default;
MockAnimations::~MockAnimations() = default;

MockVisualEffects::MockVisualEffects() = default;
MockVisualEffects::~MockVisualEffects() = default;

void TestGameModule::serveFloorSurfaces(MockSurfaces &surfaces) {
    ON_CALL(surfaces, getWalkableSurfaces()).WillByDefault(testing::Return(std::set<uint32_t> {kFloorSurface}));
    ON_CALL(surfaces, getWalkcheckSurfaces()).WillByDefault(testing::Return(std::set<uint32_t> {kFloorSurface, kWallSurface}));
    ON_CALL(surfaces, isWalkable(kFloorSurface)).WillByDefault(testing::Return(true));
}

std::shared_ptr<graphics::Walkmesh> TestGameModule::makeFloor() {
    static constexpr float kReach = 500.0f; // arbitrary, but farther out than any test stands
    graphics::Walkmesh floor;
    graphics::addFloor(floor, glm::vec2(-kReach), glm::vec2(kReach), 0.0f, kFloorSurface);
    return graphics::asRoomWalkmesh(floor, static_cast<uint32_t>(floor.faces.size()));
}

Room &TestGameModule::layFloor(Area &area, std::shared_ptr<graphics::Walkmesh> walkmesh) {
    if (!area._rooms.empty()) {
        throw std::logic_error("The area has a room already");
    }
    auto &services = area._services;
    serveFloorSurfaces(dynamic_cast<MockSurfaces &>(services.game.surfaces));
    auto &scene = services.scene.graphs.get(area._sceneName);
    auto node = std::make_shared<scene::WalkmeshSceneNode>(std::move(walkmesh), scene, services.graphics, services.audio, services.resource);
    auto room = std::make_shared<Room>("floor", glm::vec3(0.0f), nullptr, node);
    node->setUser(*room);
    area._rooms[room->name()] = room;
    area._roomOrder = {room.get()};
    area._layoutWalkmeshes = {node};

    const auto takeRoom = [&node](scene::ISceneGraph &graph) {
        graph.setWalkableSurfaces({kFloorSurface});
        graph.setWalkcheckSurfaces({kFloorSurface, kWallSurface});
        graph.setRoomWalkmeshes({node});
    };
    auto *mock = dynamic_cast<scene::MockSceneGraph *>(&scene);
    if (!mock) {
        takeRoom(scene);
        return *room;
    }
    // The mock takes its answers about the ground from a scene that has the
    // room. Tests can share a mock, so it forgets the room when the area does.
    auto ground = std::make_shared<scene::TestScene>();
    takeRoom(*ground->scene);
    const auto real = [ground, room = std::weak_ptr<Room>(room)]() -> const scene::SceneGraph * {
        return room.expired() ? nullptr : ground->scene.get();
    };
    ON_CALL(*mock, findRoomWalkmesh).WillByDefault([real](const glm::vec3 &position) {
        return real() ? real()->findRoomWalkmesh(position) : nullptr;
    });
    ON_CALL(*mock, findRoomFace).WillByDefault([real](const scene::WalkmeshSceneNode &each, const glm::vec3 &position, scene::RoomFaceProbe probe) {
        return real() ? real()->findRoomFace(each, position, probe) : std::nullopt;
    });
    ON_CALL(*mock, hasStackedFloors).WillByDefault([real]() { return real() && real()->hasStackedFloors(); });
    ON_CALL(*mock, walkRooms).WillByDefault([real](const glm::vec3 &from, const glm::vec3 &to, std::optional<int> maxRooms, bool withBands, std::vector<scene::RoomStretch> &stretches, scene::Collision &end) {
        return real() ? real()->walkRooms(from, to, maxRooms, withBands, stretches, end) : scene::RoomWalkEnd::OffRooms;
    });
    ON_CALL(*mock, testRoomWalk).WillByDefault([real](const glm::vec3 &from, const glm::vec3 &to, float radius, float height, std::optional<int> maxRooms, std::vector<float> &crossings, scene::Collision &end) {
        return !real() || real()->testRoomWalk(from, to, radius, height, maxRooms, crossings, end);
    });
    return *room;
}

} // namespace game

} // namespace reone
