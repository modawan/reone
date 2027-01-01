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

#include "reone/game/areageometry.h"

#include "reone/game/surfaces.h"
#include "reone/system/profilezone.h"

using namespace reone::graphics;

namespace reone {

namespace game {

namespace {

// Faces are looked for from this high down to as far below.
constexpr float kReach = 1000.0f;

// What a room is compared with every other by, worked out once.
struct Floors {
    const Walkmesh &walkmesh;
    Walkmesh::FloorNormals normals;
    AABB bounds;
};

bool anyOverAnother(const std::vector<Floors> &rooms) {
    for (size_t i = 0; i < rooms.size(); ++i) {
        for (size_t j = i + 1; j < rooms.size(); ++j) {
            const Floors &a = rooms[i];
            const Floors &b = rooms[j];
            const bool apart = a.bounds.max().x < b.bounds.min().x || b.bounds.max().x < a.bounds.min().x ||
                               a.bounds.max().y < b.bounds.min().y || b.bounds.max().y < a.bounds.min().y;
            if (!apart && a.walkmesh.hasFloorOver(a.normals, b.walkmesh, b.normals, glm::mat4(1.0f))) {
                return true;
            }
        }
    }
    return false;
}

// The height is that of the face's plane at the point itself, though a
// vertical a little aside of it may have met the face.
AreaGeometry::Floor floorAt(const Walkmesh::Face &face, const glm::vec3 &point) {
    return AreaGeometry::Floor {
        .material = face.material,
        .height = face.normal.z != 0.0f ? Walkmesh::planeHeight(face, point) : 0.0f,
        .normal = face.normal};
}

} // namespace

AreaGeometry::AreaGeometry(std::vector<std::shared_ptr<const Walkmesh>> rooms, SurfaceSet walkable, SurfaceSet checked) :
    _walkable(walkable), _checked(checked) {

    std::vector<Floors> floors;
    for (auto &walkmesh : rooms) {
        Room &room = _rooms.emplace_back(Room {.walkmesh = std::move(walkmesh)});
        if (room.walkmesh) {
            floors.push_back({.walkmesh = *room.walkmesh, .normals = room.walkmesh->floorNormals(walkable), .bounds = room.walkmesh->bounds()});
            room.stacked = room.walkmesh->hasFloorOverFloor(floors.back().normals);
            _stackedFloors = _stackedFloors || room.stacked;
        }
    }
    _stackedFloors = _stackedFloors || anyOverAnother(floors);
}

bool AreaGeometry::hasWalkmesh(int room) const {
    return room >= 0 && std::cmp_less(room, _rooms.size()) && _rooms[room].walkmesh;
}

std::optional<Walkmesh::Standing> AreaGeometry::standingFace(const Room &room, SurfaceSet materials, const glm::vec3 &point, float top) const {
    static const glm::vec3 kAside {0.001f * glm::normalize(glm::vec3 {1.0f, 1.0f, 0.0f})};
    auto standing = room.walkmesh->standingFace(materials, _walkable, point, top, 2.0f * kReach, room.stacked);
    if (!standing) {
        standing = room.walkmesh->standingFace(materials, _walkable, point + kAside, top, 2.0f * kReach, room.stacked);
    }
    return standing;
}

std::optional<AreaGeometry::Ground> AreaGeometry::groundAt(const glm::vec3 &point) const {
    R_PROFILE_ZONE("AreaGeometry::groundAt");
    std::optional<Ground> ground;
    for (int i = 0; std::cmp_less(i, _rooms.size()); ++i) {
        if (!_rooms[i].walkmesh) {
            continue;
        }
        const auto standing = standingFace(_rooms[i], _checked, point, point.z + kReach);
        if (!standing) {
            continue;
        }
        const bool atLevel = isSameLevel(standing->height, point.z);
        if (!ground || atLevel) {
            ground = Ground {.room = i, .floor = floorAt(_rooms[i].walkmesh->getFace(standing->face), point)};
        }
        if (!_stackedFloors || atLevel) {
            break;
        }
    }
    return ground;
}

std::optional<AreaGeometry::Floor> AreaGeometry::floorOf(int room, const glm::vec3 &point, FloorProbe probe) const {
    if (!hasWalkmesh(room)) {
        return std::nullopt;
    }
    const auto standing = standingFace(_rooms[room], probe == FloorProbe::Any ? SurfaceSet::all() : _checked, point,
                                       probe == FloorProbe::Locating ? point.z + kReach : kReach);
    return standing ? std::make_optional(floorAt(_rooms[room].walkmesh->getFace(standing->face), point)) : std::nullopt;
}

std::optional<AreaGeometry::Floor> AreaGeometry::highestAt(const glm::vec2 &point) const {
    static constexpr SurfaceSet kSurfaces {SurfaceSet::all().without({kTriggerSurface})};
    static constexpr glm::vec3 kDown {0.0f, 0.0f, -1.0f};
    std::optional<Floor> highest;
    for (const Room &room : _rooms) {
        if (!room.walkmesh) {
            continue;
        }
        const auto hit = room.walkmesh->raycast(kSurfaces, {point, kReach}, kDown, 2.0f * kReach, /*ignoreBackface=*/true);
        const float height = kReach - hit.distance;
        if (hit.fail == RAYCAST_OK && (!highest || height > highest->height)) {
            highest = Floor {.material = room.walkmesh->materials[hit.face], .height = height, .normal = room.walkmesh->normals[hit.face]};
        }
    }
    return highest;
}

} // namespace game

} // namespace reone
