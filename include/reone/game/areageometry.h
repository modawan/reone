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
