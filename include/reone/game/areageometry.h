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

#pragma once

#include <optional>

#include "reone/graphics/surfaceset.h"
#include "reone/graphics/walkmesh.h"

namespace reone {

namespace game {

/**
 * The rooms of an area as they are walked on: their walkmeshes, whose faces
 * stand where the area has them. A room is known by its place in the layout.
 */
class AreaGeometry {
public:
    /** A face that lies over or under a point, of any surface that was asked for. */
    struct Floor {
        /** Its surface, a row of surfacemat.2da. */
        uint32_t material {0};
        /** How high it lies there, 0 for an upright face. */
        float height {0.0f};
        glm::vec3 normal {0.0f};
    };
    /** The room a point stands in and the floor it stands on there. */
    struct Ground {
        int room {0};
        Floor floor;
    };
    /** Which faces of a room a point can stand on, and where they are looked for. */
    enum class FloorProbe {
        /**
         * Checked faces, from a thousand units above the point to a thousand
         * below it: the faces by which the room under a point is found.
         */
        Locating,
        /**
         * Checked faces, from a height of a thousand units to a thousand
         * below 0, whatever the point's height.
         */
        WalkCheck,
        /** As WalkCheck, faces of every surface. */
        Any
    };

    /** How a level walk over the rooms ends. */
    enum class WalkEnd {
        /** It reaches its end in a room. */
        Dest,
        /** It starts where no room lies. */
        OffRooms,
        /** It crosses a perimeter edge leading into no room. */
        Edge,
        /** It is about to enter one room more than it may. */
        RoomLimit
    };
    /** The part of a walk that lies over one room. */
    struct Stretch {
        int room {0};
        /** How far along the walk it enters the room, from 0 at its start to 1 at its end. */
        float from {0.0f};
        /**
         * The heights the walk spans over the room's floors, from where it
         * enters the room on toward its end (see
         * graphics::Walkmesh::walkFaces); empty when no face lies where it
         * enters or it cannot be followed across the faces, and when the
         * heights were not asked for.
         */
        std::optional<graphics::Walkmesh::HeightBand> heights;
    };
    struct Walk {
        WalkEnd end {WalkEnd::Dest};
        /** Where it ends short of its own end. */
        glm::vec3 point {0.0f};
        /** The level normal there: the crossed edge's for WalkEnd::Edge, otherwise back along the walk. */
        glm::vec3 normal {0.0f};
        /** The rooms it passes over, in order; none for WalkEnd::OffRooms. */
        std::vector<Stretch> stretches;
    };

    /** Without rooms. */
    AreaGeometry() = default;
    /**
     * @param rooms by place in the layout; empty for a room without a walkmesh
     * @param walkable the surfaces that are walked on
     * @param checked those and the ones that stop a walk
     */
    AreaGeometry(std::vector<std::shared_ptr<const graphics::Walkmesh>> rooms,
                 graphics::SurfaceSet walkable, graphics::SurfaceSet checked);

    /**
     * Whether one floor lies over another more than
     * graphics::Walkmesh::kFloorHeadroom apart, within a room or between two
     * (see graphics::Walkmesh::hasFloorOverFloor and
     * graphics::Walkmesh::hasFloorOver).
     */
    bool hasStackedFloors() const { return _stackedFloors; }
    /**
     * The first room in the layout with a floor for a point (see floorOf and
     * FloorProbe::Locating), and that floor. Where floors lie over others, the
     * first room whose floor is on the point's level (see isSameLevel) comes
     * before it. Empty when no room lies there.
     */
    std::optional<Ground> groundAt(const glm::vec3 &point) const;
    /**
     * The face of a room a point stands on (see
     * graphics::Walkmesh::standingFace). A vertical that meets none is tried
     * once more, shifted 0.001 along the diagonal of x and y. Empty when it
     * meets none either, and for a place in the layout without a walkmesh.
     */
    std::optional<Floor> floorOf(int room, const glm::vec3 &point, FloorProbe probe) const;
    /**
     * The topmost face of any room at a point, of every surface but Trigger,
     * from a height of a thousand units to a thousand below 0.
     */
    std::optional<Floor> highestAt(const glm::vec2 &point) const;
    /** Whether two heights belong to one level: no more than graphics::Walkmesh::kFloorHeadroom apart. */
    static bool isSameLevel(float a, float b) { return std::abs(a - b) <= graphics::Walkmesh::kFloorHeadroom; }
    /**
     * How a level walk passes over the rooms. It starts in the room under its
     * start and passes from room to room across the perimeter edges that lead
     * into another: in a room that lays floors over floors, the edge where the
     * walk leaves the faces it crosses from where it enters (see
     * graphics::Walkmesh::walkFaces), when it can be followed across them, at
     * the height of the floor there; otherwise the first edge the level line
     * crosses.
     *
     * @param maxRooms how many rooms the walk may pass over, when limited
     * @param withHeights whether each stretch is given the heights the walk spans there
     */
    Walk walk(const glm::vec3 &from, const glm::vec3 &to, std::optional<int> maxRooms, bool withHeights) const;
    /**
     * Whether a wall of a room with a walkmesh, a checked face that is not
     * walkable, lies within radius of a point between two heights (see
     * graphics::Walkmesh::hasFaceWithin).
     */
    bool hasWallWithin(int room, const glm::vec3 &point, float radius, float minZ, float maxZ) const;
    /**
     * Where a walker of a radius, swept along the level segment between two
     * points, first meets a wall of a room with a walkmesh between two
     * heights (see graphics::Walkmesh::sweep).
     */
    std::optional<graphics::Walkmesh::Contact> findWall(int room, const glm::vec3 &from, const glm::vec3 &to, float radius, float minZ, float maxZ) const;

private:
    struct Room {
        std::shared_ptr<const graphics::Walkmesh> walkmesh;
        /** Whether it lays floors over its own. */
        bool stacked {false};
    };
    std::vector<Room> _rooms;
    graphics::SurfaceSet _walkable;
    graphics::SurfaceSet _checked;
    bool _stackedFloors {false};

    /** Whether the layout has a room at a place that has a walkmesh. */
    bool hasWalkmesh(int room) const;
    /**
     * The face of the given materials a point stands on in a room, going down
     * from \p top over two thousand units (see floorOf).
     */
    std::optional<graphics::Walkmesh::Standing> standingFace(const Room &room, graphics::SurfaceSet materials, const glm::vec3 &point, float top) const;
};

} // namespace game

} // namespace reone
