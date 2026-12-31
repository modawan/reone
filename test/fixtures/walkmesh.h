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

#include "reone/graphics/walkmesh.h"

namespace reone {

namespace graphics {

/** Adds two triangles facing up that share a diagonal: a level floor over the box from \p low to \p high, at height z. */
void addFloor(Walkmesh &walkmesh, const glm::vec2 &low, const glm::vec2 &high, float z, uint32_t material);

/** As addFloor, for a floor that rises along x, from \p lowZ to \p highZ. */
void addRamp(Walkmesh &walkmesh, const glm::vec2 &low, const glm::vec2 &high, float lowZ, float highZ, uint32_t material);

/** Adds an upright wall between two points, from \p lowZ to \p highZ. Its front is on the right of the way from the first to the second. */
void addWall(Walkmesh &walkmesh, const glm::vec2 &from, const glm::vec2 &to, float lowZ, float highZ, uint32_t material);

/**
 * A room's walkmesh, written to a file and read from it as the game reads one,
 * with a box tree. It has no floors, so no neighbours or perimeter either.
 */
std::shared_ptr<Walkmesh> asRoomWalkmesh(const Walkmesh &made);

/** A door's or placeable's walkmesh, written to a file and read from it. */
std::shared_ptr<Walkmesh> asObjectWalkmesh(const Walkmesh &made);

} // namespace graphics

} // namespace reone
