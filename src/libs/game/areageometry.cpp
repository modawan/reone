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

AreaGeometry::Walk AreaGeometry::walk(const glm::vec3 &from, const glm::vec3 &to, std::optional<int> maxRooms, bool withHeights) const {
    // A perimeter crossing this close to where the walk entered a room, or to
    // where it ends, is that point itself.
    static constexpr float kPerimeterTolerance = 1e-4f;

    const glm::vec3 line {to - from};
    const glm::vec2 level {line};
    const float length = glm::length(level);
    Walk walk;
    const auto stop = [&walk](WalkEnd end, const glm::vec3 &point, const glm::vec3 &normal) {
        walk.end = end;
        walk.point = point;
        walk.normal = normal;
    };
    const glm::vec3 back {length > 0.0f ? glm::vec3(-level / length, 0.0f) : glm::vec3(0.0f)};
    const auto ground = groundAt(from);
    if (!ground) {
        stop(WalkEnd::OffRooms, from, back);
        return walk;
    }
    int room = ground->room;
    const float tolerance = length > kPerimeterTolerance ? kPerimeterTolerance / length : 1.0f;
    float entered = 0.0f;
    // The height of the floor at the perimeter edge the walk last crossed,
    // where the faces it walked across give it.
    std::optional<float> edgeHeight;
    for (int rooms = 1;; ++rooms) {
        glm::vec3 entry {from + line * entered};
        if (edgeHeight) {
            entry.z = *edgeHeight;
        }
        if (maxRooms && rooms > *maxRooms) {
            stop(WalkEnd::RoomLimit, entry, back);
            return walk;
        }
        const Walkmesh &walkmesh = *_rooms[room].walkmesh;
        // In a room that lays floors over floors, the walk leaves it where it
        // leaves the faces it crosses, not where its level line first meets
        // the perimeter of any.
        const bool stacked = _rooms[room].stacked;
        std::optional<Walkmesh::FaceWalk> faceWalk;
        if (withHeights || stacked) {
            faceWalk = walkmesh.walkFaces(_checked, _walkable, entry, to, stacked);
        }
        walk.stretches.push_back({.room = room, .from = entered, .heights = withHeights && faceWalk ? std::make_optional(faceWalk->band) : std::nullopt});
        if (length <= kPerimeterTolerance) {
            return walk;
        }
        // A face walk that leaves the faces no further on than where it
        // entered the room gives way to the level line.
        std::optional<Walkmesh::PerimeterCrossing> crossing;
        bool walked = stacked && faceWalk;
        edgeHeight.reset();
        if (walked && faceWalk->exit) {
            crossing = faceWalk->exit;
            crossing->fraction = entered + (1.0f - entered) * crossing->fraction;
            if (crossing->fraction > entered + tolerance) {
                edgeHeight = faceWalk->exitHeight;
            } else {
                crossing.reset();
                walked = false;
            }
        }
        if (!walked) {
            crossing = walkmesh.findPerimeterCrossing(from, to, entered + tolerance);
        }
        if (!crossing || crossing->fraction >= 1.0f - tolerance) {
            return walk;
        }
        if (!hasWalkmesh(crossing->transition)) {
            glm::vec3 exit {from + line * crossing->fraction};
            if (edgeHeight) {
                exit.z = *edgeHeight;
            }
            stop(WalkEnd::Edge, exit, glm::vec3(crossing->normal, 0.0f));
            return walk;
        }
        room = crossing->transition;
        entered = crossing->fraction;
    }
}

bool AreaGeometry::hasWallWithin(int room, const glm::vec3 &point, float radius, float minZ, float maxZ) const {
    return _rooms[room].walkmesh->hasFaceWithin(_checked.without(_walkable), point, point, radius, minZ, maxZ);
}

std::optional<Walkmesh::Contact> AreaGeometry::findWall(int room, const glm::vec3 &from, const glm::vec3 &to, float radius, float minZ, float maxZ) const {
    return _rooms[room].walkmesh->sweep(_checked.without(_walkable), from, to, radius, minZ, maxZ);
}

} // namespace game

} // namespace reone
