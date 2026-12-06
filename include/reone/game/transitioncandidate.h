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

namespace reone {

namespace game {

/** How far ahead of the leader, along the camera's view across the ground, a transition is found. */
constexpr float kTransitionSightLength = 8.0f;

/// World-space presentation geometry of one module transition.
struct TransitionPortal {
    uint32_t objectId {0};
    std::string destination;
    std::vector<glm::vec3> points; /**< polygon vertices, world space */
    /** A door's position; none for a trigger. */
    std::optional<glm::vec3> doorPosition;
    /** The line across a door's model where it stands, end to end; none without a model. */
    std::optional<std::pair<glm::vec3, glm::vec3>> doorSpan;
};

/** Where the banner looks from: the leader, and the camera's view across the ground. */
struct TransitionSight {
    glm::vec3 leaderPosition {0.0f};
    /** The camera's view across the ground, of unit length. */
    glm::vec2 direction {0.0f, 1.0f};
};

/** Whether a point lies inside a polygon in the XY plane (even-odd rule). */
bool isInPolygon2D(const glm::vec2 &point, const std::vector<glm::vec3> &points);

/**
 * Where the sight finds \p portal, on the ground: a trigger where the line
 * from the leader to kTransitionSightLength ahead first crosses its outline;
 * a door ahead of the leader where that line crosses the line across its
 * model, or one without a model the door itself when it stands within the
 * sight's length, measured straight, and within 30 degrees of the sight.
 * None when it isn't found.
 */
std::optional<glm::vec3> findTransitionPortal(const TransitionPortal &portal, const TransitionSight &sight);

/**
 * Convert an authored transition destination into the concise banner label.
 * K1 commonly prefixes a place with its planet using " - "; K2 generally
 * stores the concise label already. Unprefixed labels are returned unchanged.
 */
std::string transitionDestinationDisplayName(const std::string &destination);

/**
 * The transition whose banner shows: of those the sight finds where
 * \p visible holds, or doors without a model, the one found nearest the
 * leader, the lower object id on a tie. Purely observational: no game state
 * is touched.
 *
 * @param visible whether the leader sees the point where a portal was found
 */
std::optional<TransitionPortal> pickTransitionPortal(
    std::vector<TransitionPortal> portals,
    const TransitionSight &sight,
    const std::function<bool(const TransitionPortal &, const glm::vec3 &)> &visible);

} // namespace game

} // namespace reone
