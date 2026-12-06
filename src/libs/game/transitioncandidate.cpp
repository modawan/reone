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

#include "reone/game/transitioncandidate.h"

namespace reone {

namespace game {

/** A door without a model is found within 30 degrees of the sight: the cosine of that angle. */
static constexpr float kModellessDoorCosine = 0.866f;

/** Where two segments in the XY plane cross, at the first segment's height; none when they don't. */
static std::optional<glm::vec3> crossing2D(const glm::vec3 &from, const glm::vec3 &to, const glm::vec3 &a, const glm::vec3 &b) {
    const glm::vec2 p(from);
    const glm::vec2 r(glm::vec2(to) - p);
    const glm::vec2 q(a);
    const glm::vec2 e(glm::vec2(b) - q);
    const float denominator = r.x * e.y - r.y * e.x;
    if (denominator == 0.0f) {
        return std::nullopt;
    }
    const glm::vec2 offset(q - p);
    const float t = (offset.x * e.y - offset.y * e.x) / denominator;
    const float u = (offset.x * r.y - offset.y * r.x) / denominator;
    if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f) {
        return std::nullopt;
    }
    return glm::vec3(p + t * r, from.z);
}

bool isInPolygon2D(const glm::vec2 &point, const std::vector<glm::vec3> &points) {
    bool inside = false;
    size_t count = points.size();
    for (size_t i = 0, j = count - 1; i < count; j = i++) {
        glm::vec2 a(points[i]);
        glm::vec2 b(points[j]);
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

std::optional<glm::vec3> findTransitionPortal(const TransitionPortal &portal, const TransitionSight &sight) {
    const glm::vec3 from(sight.leaderPosition);
    const glm::vec3 to(from + glm::vec3(sight.direction * kTransitionSightLength, 0.0f));
    if (portal.doorPosition) {
        const glm::vec2 across(*portal.doorPosition - from);
        const float ahead = glm::dot(across, sight.direction);
        if (ahead <= 0.0f) {
            return std::nullopt;
        }
        // A door without a model is measured straight, its height included.
        if (!portal.doorSpan) {
            const glm::vec3 offset(*portal.doorPosition - from);
            if (glm::dot(offset, offset) <= kTransitionSightLength * kTransitionSightLength &&
                ahead >= kModellessDoorCosine * glm::length(across)) {
                return *portal.doorPosition;
            }
            return std::nullopt;
        }
        return crossing2D(from, to, portal.doorSpan->first, portal.doorSpan->second);
    }
    // A trigger is found where the sight first crosses its outline.
    std::optional<glm::vec3> nearest;
    float nearestDistance2 = std::numeric_limits<float>::max();
    const size_t count = portal.points.size();
    for (size_t i = 0; i < count; ++i) {
        if (auto point = crossing2D(from, to, portal.points[i], portal.points[(i + 1) % count])) {
            const glm::vec2 offset(glm::vec2(*point) - glm::vec2(from));
            const float distance2 = glm::dot(offset, offset);
            if (distance2 < nearestDistance2) {
                nearestDistance2 = distance2;
                nearest = point;
            }
        }
    }
    return nearest;
}

std::string transitionDestinationDisplayName(const std::string &destination) {
    static const std::string separator(" - ");
    size_t separatorPosition = destination.rfind(separator);
    if (separatorPosition == std::string::npos ||
        separatorPosition == 0 ||
        separatorPosition + separator.size() == destination.size()) {
        return destination;
    }
    return destination.substr(separatorPosition + separator.size());
}

std::optional<TransitionPortal> pickTransitionPortal(
    std::vector<TransitionPortal> portals,
    const TransitionSight &sight,
    const std::function<bool(const TransitionPortal &, const glm::vec3 &)> &visible) {
    std::optional<TransitionPortal> best;
    float bestDistance2 = std::numeric_limits<float>::max();
    for (auto &portal : portals) {
        // A door without a model is found where it stands, with no test of
        // the leader's sight.
        const auto point = findTransitionPortal(portal, sight);
        const bool modelless = portal.doorPosition && !portal.doorSpan;
        if (!point || (!modelless && !visible(portal, *point))) {
            continue;
        }
        const glm::vec2 offset(glm::vec2(*point) - glm::vec2(sight.leaderPosition));
        const float distance2 = glm::dot(offset, offset);
        const bool closer = distance2 < bestDistance2;
        const bool tieBreak = distance2 == bestDistance2 && best && portal.objectId < best->objectId;
        if (closer || tieBreak) {
            bestDistance2 = distance2;
            best = std::move(portal);
        }
    }
    return best;
}

} // namespace game

} // namespace reone
