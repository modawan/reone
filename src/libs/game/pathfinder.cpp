/*
 * Copyright (c) 2020-2023 The reone project contributors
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

/**
   == Summary

   Pathfinding is implemented as a collection of algorithms:

   1. Global pathfinding algorithm builds a coarse-grained path from A to B as a
   sequence of walkmesh faces. It ensures that a path exists, but makes no
   effort to make it "natural" from the player perspective.

   2. Funnel algorithm takes a sequence of faces from the global pathfinding,
   and attempts to make a straight-line path through it.

   3. Steering behaviour takes a direction from the funnel algorithm, and turns
      it into a "driving" force. It then calculates and combines other forces:

      - "keepout" force to steer away from borders and corners
      - "stuck" force to recover from pathfinding failures.

     The combined force is then integrated to smooth changes of direction and make
     the path more natural.

   == Data structures

   The primary input for these algorithms is a Uniwalk. It is a combined mesh of
   all room walkmeshes of an area. Walkmeshes are loaded into an area Uniwalk,
   and then combined using uniwalkFinalize. Uniwalk still tracks what faces
   belong to what room, and computes room AABBs to make spatial queries faster.

   Pathfinder struct keeps the Uniwalk, global pathfinding context, and a list
   of active paths. Global pathfinding is expensive, so the implementation puts
   an arbitrary limit on the maximum number of active paths. AStarPath objects
   are re-used to avoid frequent re-allocation.

   == Omissions

   1. Dynamic objects (creatures) are not handled by the global pathfinding.
   A creature met on the way is walked round instead: a way along a hexagon
   around it is spliced into the path as explicit points.

   2. Static objects that do not have a carve-out for them in the room walkmesh
      are not reflected in the Uniwalk yet. Each object has it is own
      "non-walkable" mesh, which must be subtracted from the room mesh.
 */

#include "reone/game/pathfinder.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <map>

#include "reone/game/debug.h"
#include "reone/game/shaperules.h"
#include "reone/scene/drawdebug.h"
#include "reone/system/profilezone.h"

namespace reone {

namespace game {

static const uint32_t kTriangleEdges[3][2] = {{0, 1}, {1, 2}, {2, 0}};

// Import a walkmesh of a single room into Uniwalk structure. Once all rooms are
// imported, call uniwalkFinalize to establish connections between rooms.
void uniwalkLoadRoom(struct Uniwalk &uni, graphics::Walkmesh &data, std::set<uint32_t> &walkableMaterial) {
    // Base of the vertex array for this room.
    uint32_t beginVertex = uni.vertices.size();

    // Copy all vertices without de-duplicating them with the previously loaded
    // meshes. Calculate AABB.
    glm::vec3 min = {FLT_MAX, FLT_MAX, FLT_MAX};
    glm::vec3 max = {FLT_MIN, FLT_MIN, FLT_MIN};
    uni.vertices.reserve(uni.vertices.size() + data.vertices.size());
    for (glm::vec3 v : data.vertices) {
        uni.vertices.push_back(v);
        min = glm::min(min, v);
        max = glm::max(max, v);
    }

    // Expand AABB a bit to avoid rounding errors.
    glm::vec3 expand = {0.1f, 0.1f, 0.1f};
    min -= expand;
    max += expand;

    // Base of the face array for this room.
    uint32_t beginFace = uni.faces.size();

    // Copy all walkable faces.
    uni.faces.reserve(uni.faces.size() + data.faces.size());
    for (uint32_t i = 0; i < data.faces.size(); ++i) {
        uint32_t material = data.materials[i];
        if (!graphics::Walkmesh::hasSurfaceMaterial(walkableMaterial, material)) {
            continue;
        }

        const graphics::Walkmesh::FaceVertices inputFace = data.faces[i];
        Uniface face = {0};
        face.centroid = {0.0f, 0.0f, 0.0f};
        for (uint32_t i = 0; i < 3; ++i) {
            uint32_t index = inputFace.indices[i] + beginVertex;
            face.vertices[i] = index;
            face.adjecent[i] = UINT32_MAX;
            face.centroid += uni.vertices[index];
        }
        face.centroid *= 0.333333f;
        uni.faces.push_back(face);
    }

    uint32_t endFace = uni.faces.size();
    Uniroom room = {
        beginFace,
        endFace,
        min, max};

    uni.rooms.push_back(room);
}

static void drawDebugFace(const Uniwalk &uni, uint32_t index) {
    uint32_t colorAdj = 0x0000FFFF;
    uint32_t colorBorder = 0x9400D3FF;
    float thickness = 0.03f;

    const Uniface &face = uni.faces[index];
    bool isBorderFace = false;
    for (uint32_t i = 0; i < 3; ++i) {
        uint32_t v0 = face.vertices[kTriangleEdges[i][0]];
        uint32_t v1 = face.vertices[kTriangleEdges[i][1]];
        uint32_t color = colorAdj;
        if (face.adjecent[i] == UINT32_MAX) {
            isBorderFace = true;
            color = colorBorder;
        }
        drawdebug::line(uni.vertices[v0], uni.vertices[v1], color, thickness);
    }

    glm::vec3 textOffset(0.0f, 0.0f, 0.5f);
    uint32_t color = isBorderFace ? colorBorder : colorAdj;
    drawdebug::text(std::to_string(index), face.centroid + textOffset, color);
}

static void drawDebugUniwalk(const Uniwalk &uni) {
    drawdebug::pushId("uniwalk");
    drawdebug::clear();

    if (!isShowPathEnabled()) {
        drawdebug::popId();
        return;
    }

    for (uint32_t i = 0; i < uni.faces.size(); ++i) {
        // Draw contour and index of each face.
        drawDebugFace(uni, i);

        // Draw connections to adjecent faces.
        for (uint32_t j = 0; j < 3; ++j) {

            uint32_t adj = uni.faces[i].adjecent[j];
            if (adj == UINT32_MAX) {
                continue;
            }
            glm::vec3 centroidAdj = uni.faces[adj].centroid;
            drawdebug::line(uni.faces[i].centroid, centroidAdj, 0x00ff00ff, 0.02f);
        }
    }

    drawdebug::popId();
}

void uniwalkFinalize(struct Uniwalk &uni) {
    // Deduplicate vertices, so that the same vertex gets the same index in all
    // faces. This way we can compare indices of two vertices instead of
    // calculating distance between them every time. A vertex takes the index
    // of the last vertex before it that is close to it and kept its own.
    const float eps = 0.1f;
    const float eps2 = eps * eps;
    std::vector<uint32_t> dedup(uni.vertices.size(), UINT32_MAX);
    // Vertices that kept their index, by x, so that only those about as far
    // along are looked at. Twice the distance leaves room for rounding.
    std::multimap<float, uint32_t> kept;
    for (uint32_t i = 0; i < uni.vertices.size(); ++i) {
        const glm::vec3 &vertex = uni.vertices[i];
        // A vertex without finite coordinates is close to none, and one that is
        // not a number has no place in the order the others are found by.
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z)) {
            continue;
        }
        const auto end = kept.upper_bound(vertex.x + 2.0f * eps);
        for (auto it = kept.lower_bound(vertex.x - 2.0f * eps); it != end; ++it) {
            const uint32_t j = it->second;
            if (glm::distance2(uni.vertices[j], vertex) < eps2 && (dedup[i] == UINT32_MAX || dedup[i] < j)) {
                dedup[i] = j;
            }
        }
        if (dedup[i] == UINT32_MAX) {
            kept.emplace(vertex.x, i);
        }
    }
    for (Uniface &face : uni.faces) {
        for (uint32_t &v : face.vertices) {
            if (dedup[v] != UINT32_MAX) {
                v = dedup[v];
            }
        }
    }

    // Edges of all faces by the vertex they start at.
    struct Edge {
        uint32_t end;
        uint32_t face;
    };
    std::vector<std::vector<Edge>> edgesFrom(uni.vertices.size());
    for (uint32_t i = 0; i < uni.faces.size(); ++i) {
        for (const auto &edge : kTriangleEdges) {
            edgesFrom[uni.faces[i].vertices[edge[0]]].push_back({uni.faces[i].vertices[edge[1]], i});
        }
    }

    // For each face, find faces that are adjecent to it: an edge they share
    // runs the other way round in the other face. Where more than two faces
    // share an edge, each is joined to the last of the others.
    for (uint32_t i = 0; i < uni.faces.size(); ++i) {
        Uniface &face = uni.faces[i];
        for (uint32_t j = 0; j < 3; ++j) {
            const uint32_t start = face.vertices[kTriangleEdges[j][0]];
            const auto &edges = edgesFrom[face.vertices[kTriangleEdges[j][1]]];
            auto shared = std::find_if(edges.rbegin(), edges.rend(), [start, i](const Edge &edge) {
                return edge.end == start && edge.face != i;
            });
            if (shared != edges.rend()) {
                face.adjecent[j] = shared->face;
            }
        }
    }

    // Faces joined through shared edges form one region; a path exists
    // between two faces exactly when they share a region.
    uni.regions.resize(uni.faces.size());
    for (uint32_t i = 0; i < uni.faces.size(); ++i) {
        uni.regions[i] = i;
    }
    auto root = [&uni](uint32_t face) {
        while (uni.regions[face] != face) {
            uni.regions[face] = uni.regions[uni.regions[face]];
            face = uni.regions[face];
        }
        return face;
    };
    for (uint32_t i = 0; i < uni.faces.size(); ++i) {
        for (uint32_t adj : uni.faces[i].adjecent) {
            if (adj == UINT32_MAX) {
                continue;
            }
            uni.regions[root(adj)] = root(i);
        }
    }
    for (uint32_t i = 0; i < uni.faces.size(); ++i) {
        uni.regions[i] = root(i);
    }

    drawDebugUniwalk(uni);
}

struct CastResult {
    glm::vec3 intersection;
    bool intersects;
};

// How far above a position the downward cast onto a face starts.
static constexpr float kFaceCastLift = 0.1f;

static CastResult castFace(const Uniwalk &uni, uint32_t face, glm::vec3 position) {
    // Offset position slightly to prevent rounding errors.
    glm::vec3 castPosition = position + glm::vec3(0.0f, 0.0f, kFaceCastLift);
    float maxDistance = 100.0f;
    float distance = 0.0f;
    glm::vec2 baryPosition(0.0f);
    glm::vec3 down(0.0f, 0.0f, -1.0f);

    const uint32_t *indices = uni.faces[face].vertices;
    glm::vec3 v0 = uni.vertices[indices[0]];
    glm::vec3 v1 = uni.vertices[indices[1]];
    glm::vec3 v2 = uni.vertices[indices[2]];

    bool intersects = glm::intersectRayTriangle(castPosition, down, v0, v1, v2, baryPosition, distance);
    glm::vec3 intersection = castPosition + down * distance;
    return {intersection, intersects};
}

static uint32_t findFaceAtExactly(const Uniwalk &uni, glm::vec3 position) {
    for (const Uniroom &room : uni.rooms) {
        // Skip the room if the position is not in its AABB, lengthened up and
        // down by the cast's lift: a flat room's box has no height, and a
        // position a hair above or below its floor still lies on it.
        const glm::vec3 lift {0.0f, 0.0f, kFaceCastLift};
        if (glm::any(glm::greaterThan(position, room.max + lift)) || glm::any(glm::lessThan(position, room.min - lift))) {
            continue;
        }

        // Raycast to each face in the room.
        for (uint32_t i = room.begin; i < room.end; ++i) {
            CastResult res = castFace(uni, i, position);
            if (res.intersects) {
                return i;
            }
        }
    }

    return UINT32_MAX;
}

// A position on an edge or corner two faces share, as where a walk stops on a
// path corner (path corners are walkmesh vertices), can miss both faces' ray
// tests. It is looked for again a centimetre off in each of eight directions.
static constexpr float kFaceNudge = 0.01f;

static uint32_t findFaceAt(const Uniwalk &uni, glm::vec3 position) {
    uint32_t face = findFaceAtExactly(uni, position);
    if (face != UINT32_MAX) {
        return face;
    }
    static constexpr glm::vec2 kNudges[] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f},
                                            {1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, -1.0f}, {-1.0f, 1.0f}};
    for (const glm::vec2 &nudge : kNudges) {
        face = findFaceAtExactly(uni, position + glm::vec3(nudge * kFaceNudge, 0.0f));
        if (face != UINT32_MAX) {
            return face;
        }
    }
    return UINT32_MAX;
}

/// Find a face with the minimum cost and remove it from the open list.
static AStarOpenFace popOpenFace(std::vector<AStarOpenFace> &open) {
    assert(open.size() >= 1);
    if (open.size() == 1) {
        AStarOpenFace face = open[0];
        open.resize(0);
        return face;
    }

    float minCost = FLT_MAX;
    uint32_t minIndex = UINT32_MAX;
    for (uint32_t i = 0; i < open.size(); ++i) {
        if (open[i].cost < minCost) {
            minCost = open[i].cost;
            minIndex = i;
        }
    }

    AStarOpenFace face = open[minIndex];

    // Remove the face from the list.
    uint32_t lastIndex = open.size() - 1;
    if (lastIndex != minIndex) {
        std::swap(open[minIndex], open[lastIndex]);
    }
    open.resize(open.size() - 1);

    return face;
}

static bool findPathAStar(AStarPath &path, AStarContext &ctx, const Uniwalk &uni,
                          uint32_t fromFace, uint32_t toFace) {
    // Reset the context.
    ctx.state.assign(uni.faces.size(), AStarFace {AStarFace::Unvisited, UINT32_MAX});
    ctx.open.resize(0);

    // Initialize the algorithm. Find a reverse path - a path from toFace to
    // fromFace. When the algorithm reaches the fromFace, it backtracks and
    // reverses the path, so it transforms to natural order [fromFace, toFace].
    ctx.state[toFace].flag = AStarFace::Open;
    ctx.open.push_back({toFace, 0.0f});

    while (!ctx.open.empty()) {
        // Extract face with least total cost from open list and close it.
        AStarOpenFace current = popOpenFace(ctx.open);
        ctx.state[current.index].flag = AStarFace::Closed;

        if (current.index == fromFace) {
            // Reached the destination face. Now reconstruct the path by
            // following the parents.
            uint32_t index = fromFace;
            path.faces.resize(0);
            while (index != UINT32_MAX) {
                path.faces.push_back(index);
                index = ctx.state[index].parent;
            }
            return true;
        }

        for (uint32_t adj : uni.faces[current.index].adjecent) {
            if (adj == UINT32_MAX) {
                continue;
            }

            // Skip adjacent vertex if it is closed.
            if (ctx.state[adj].flag == AStarFace::Closed) {
                continue;
            }

            glm::vec3 currentCentroid = uni.faces[current.index].centroid;
            glm::vec3 adjCentroid = uni.faces[adj].centroid;
            float distance = glm::distance2(currentCentroid, adjCentroid);
            float heuristic = glm::distance2(adjCentroid, uni.faces[toFace].centroid);
            float cost = current.cost + distance + heuristic;

            if (ctx.state[adj].flag == AStarFace::Open) {
                bool foundOpen = false;
                for (AStarOpenFace &open : ctx.open) {
                    if (open.index != adj) {
                        continue;
                    }
                    foundOpen = true;

                    if (cost < open.cost) {
                        // Adjecent face is "best" reachable from the current face.
                        open.cost = cost;
                        ctx.state[adj].parent = current.index;
                    }
                    break;
                }
                assert(foundOpen);
            } else {
                // Open the adjecent face.
                ctx.open.push_back({adj, cost});
                ctx.state[adj] = {AStarFace::Open, current.index};
            }
        }
    }

    // Path not found.
    return false;
}

/// Portal is an edge between two consecutive faces on a path.
struct Portal {
    uint32_t left;
    uint32_t right;
};

/// Find an edge between \p face and \p nextFace.
static Portal findPortal(const Uniwalk &uni, uint32_t face, uint32_t nextFace) {
    uint32_t found[2];
    uint32_t numFound = 0;

    for (uint32_t vi : uni.faces[face].vertices) {
        for (uint32_t vj : uni.faces[nextFace].vertices) {
            if (vi != vj) {
                continue;
            }
            found[numFound] = vi;
            ++numFound;
            if (numFound == 2) {
                return Portal {found[0], found[1]};
            }
        }
    }
    assert(0 && "faces are not adjecent");
    return Portal {0, 0};
}

/// Funnel is a segment of a path where all portals are reachable in a straight
/// line from the base.
struct Funnel {
    // Apex of the funnel
    glm::vec3 base;

    // Left and right edges of the funnel.
    uint32_t left;
    uint32_t right;

    // Last processed portal
    Portal portal;
};

/// FunnelUpdate describes how a funnel changes with the next portal.

/// A funnel can only narrow, so attempts to expand a funnel should be
/// ignored. A funnel collapses when it has to go around the corner (i.e. when
/// the right edge goes over the left edge and vise versa).
struct FunnelUpdate {
    enum Change {
        Expand,
        Narrow,
        Corner,
    };

    // Direction of Expand or Corner.
    enum Direction {
        Left,
        Right,
    };

    Change change;
    Direction direction;
};

static FunnelUpdate checkFunnelUpdate(Funnel funnel, Portal portal, const Uniwalk &uni) {
    glm::vec3 left = uni.vertices[funnel.left] - funnel.base;
    glm::vec3 right = uni.vertices[funnel.right] - funnel.base;

    glm::vec3 portLeft = uni.vertices[portal.left] - funnel.base;
    glm::vec3 portRight = uni.vertices[portal.right] - funnel.base;

    if (funnel.portal.left != portal.left) {
        float leftToPort = glm::cross(left, portLeft).z;
        float leftToRight = glm::cross(left, right).z;
        if ((leftToPort * leftToRight) >= 0.0f) {
            float rightToPort = glm::cross(right, portLeft).z;
            float portToLeft = glm::cross(portLeft, left).z;
            if ((rightToPort * portToLeft) >= 0) {
                // Portal left narrows the funnel.
                return {FunnelUpdate::Narrow, FunnelUpdate::Left};
            }
            // Portal left went over the right edge - mark the right point as
            // the corner.
            return {FunnelUpdate::Corner, FunnelUpdate::Right};
        }
        // Funnel tries to expand to the left.
        return {FunnelUpdate::Expand, FunnelUpdate::Left};
    }

    float rightToPort = glm::cross(right, portRight).z;
    float rightToLeft = glm::cross(right, left).z;
    if ((rightToPort * rightToLeft) >= 0.0f) {
        float leftToPort = glm::cross(left, portRight).z;
        float portToRight = glm::cross(portRight, right).z;
        if ((leftToPort * portToRight) >= 0) {
            // Portal right narrows the funnel.
            return {FunnelUpdate::Narrow, FunnelUpdate::Right};
        }
        // Portal right went over the right edge - mark left point as the
        // corner and restart the algorithm.
        return {FunnelUpdate::Corner, FunnelUpdate::Left};
    }
    // Funnel tries to expand to the right.
    return {FunnelUpdate::Expand, FunnelUpdate::Right};
}

static void drawDebugFunnel(const Funnel &funnel, const Uniwalk &uni, int32_t id) {
    drawdebug::pushId(id);
    drawdebug::pushId("funnel");
    drawdebug::clear();
    if (isShowPathEnabled()) {
        drawdebug::line(funnel.base, uni.vertices[funnel.left], 0xC0FF3EFF, 0.1f);
        drawdebug::line(funnel.base, uni.vertices[funnel.right], 0xFF7F24FF, 0.1f);
    }
    drawdebug::popId();
    drawdebug::popId();
}

/// Find a straight line path from the current point through a complete path.
/// If there is a corner that makes a straight path imposible, return a midpoint
/// of the farthest edge on the path that we can reach with a straight line.
static glm::vec3 funnelPath(AStarPath &path, const Uniwalk &uni, const glm::vec3 &current) {
    Funnel funnel;
    funnel.base = current;

    bool initialized = false;
    for (; path.next + 1 < path.faces.size(); ++path.next) {
        Portal portal = findPortal(uni, path.faces[path.next], path.faces[path.next + 1]);
        if (!initialized) {
            funnel.left = portal.left;
            funnel.right = portal.right;
            funnel.portal = portal;
            initialized = true;
            continue;
        }

        // Keep left/right consistent.
        if ((funnel.portal.left == portal.right) || funnel.portal.right == portal.left) {
            std::swap(portal.left, portal.right);
        }

        FunnelUpdate upd = checkFunnelUpdate(funnel, portal, uni);
        funnel.portal = portal;
        switch (upd.change) {
        case FunnelUpdate::Expand: {
            // Never expand the funnel.
            break;
        }
        case FunnelUpdate::Narrow: {
            switch (upd.direction) {
            case FunnelUpdate::Left: {
                funnel.left = portal.left;
                break;
            }
            case FunnelUpdate::Right: {
                funnel.right = portal.right;
                break;
            }
            }
            break;
        }
        case FunnelUpdate::Corner: {
            // Path goes around a corner. Pick a midpoint between funnel edges
            // to avoid getting stuck at a corner.
            glm::vec3 left = uni.vertices[funnel.left];
            glm::vec3 right = uni.vertices[funnel.right];
            drawDebugFunnel(funnel, uni, path.index);
            return (left + right) * 0.5f;
        }
        }
    }

    if (!initialized) {
        // Trivial path between two points.
        return path.to;
    }

    // Check that the destination is within the funnel. Otherwise move to the
    // funnel edge, same as when we hit a corner.
    glm::vec3 left = uni.vertices[funnel.left] - funnel.base;
    glm::vec3 right = uni.vertices[funnel.right] - funnel.base;
    glm::vec3 last = path.to - funnel.base;

    float leftToLast = glm::cross(left, last).z;
    float leftToRight = glm::cross(left, right).z;
    float rightToLast = glm::cross(right, last).z;
    float rightToLeft = glm::cross(right, left).z;

    drawDebugFunnel(funnel, uni, path.index);

    if ((leftToLast * leftToRight) < 0.0f || (rightToLast * rightToLeft) < 0.0f) {
        // Hit a corner.
        return (uni.vertices[funnel.left] + uni.vertices[funnel.right]) * 0.5f;
    }

    return path.to;
}

static bool findPath(AStarPath &path, AStarContext &astar, const Uniwalk &uni,
                     const glm::vec3 &from, const glm::vec3 &to) {
    uint32_t fromFace = findFaceAt(uni, from);
    uint32_t toFace = findFaceAt(uni, to);

    if (fromFace == UINT32_MAX || toFace == UINT32_MAX) {
        return false;
    }

    bool found = findPathAStar(path, astar, uni, fromFace, toFace);
    if (!found) {
        return false;
    }

    drawdebug::pushId(path.index);
    drawdebug::pushId("findPath");
    drawdebug::clear();
    if (isShowPathEnabled()) {
        for (uint32_t i = 1; i < path.faces.size(); ++i) {
            glm::vec3 from = uni.faces[path.faces[i - 1]].centroid;
            glm::vec3 to = uni.faces[path.faces[i]].centroid;
            drawdebug::line(from, to, 0xCD2626FF, 0.1);
        }
    }
    drawdebug::popId();
    drawdebug::popId();

    path.from = from;
    path.to = to;
    path.next = 0;
    path.active = true;
    const glm::vec3 first = funnelPath(path, uni, from);
    path.points = {from, first};
    path.pointNext = 1;
    path.followsFaces = true;
    return true;
}

bool pathExists(const Pathfinder &pf, const glm::vec3 &from, const glm::vec3 &to) {
    const uint32_t fromFace = findFaceAt(pf.uni, from);
    const uint32_t toFace = findFaceAt(pf.uni, to);
    if (fromFace == UINT32_MAX || toFace == UINT32_MAX) {
        return false;
    }
    return pf.uni.regions[fromFace] == pf.uni.regions[toFace];
}

static glm::vec3 nearestPointOnSegment(const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &point) {
    const glm::vec3 side {b - a};
    const float length2 = glm::dot(side, side);
    return length2 > 0.0f ? a + glm::clamp(glm::dot(point - a, side) / length2, 0.0f, 1.0f) * side : a;
}

static glm::vec3 nearestPointOnFace(const Uniwalk &uni, const Uniface &face, const glm::vec3 &point) {
    const glm::vec3 &a = uni.vertices[face.vertices[0]];
    const glm::vec3 &b = uni.vertices[face.vertices[1]];
    const glm::vec3 &c = uni.vertices[face.vertices[2]];
    const glm::vec3 normal {glm::cross(b - a, c - a)};
    const float length2 = glm::dot(normal, normal);
    if (length2 > 0.0f) {
        const glm::vec3 below {point - glm::dot(point - a, normal) / length2 * normal};
        if (glm::dot(glm::cross(b - a, below - a), normal) >= 0.0f &&
            glm::dot(glm::cross(c - b, below - b), normal) >= 0.0f &&
            glm::dot(glm::cross(a - c, below - c), normal) >= 0.0f) {
            return below;
        }
    }
    glm::vec3 nearest {nearestPointOnSegment(a, b, point)};
    for (const glm::vec3 &candidate : {nearestPointOnSegment(b, c, point), nearestPointOnSegment(c, a, point)}) {
        if (glm::distance2(candidate, point) < glm::distance2(nearest, point)) {
            nearest = candidate;
        }
    }
    return nearest;
}

// How far in from the edge of its face the end of a walk lies. A step onto the
// very edge can count as one onto the wall beside the ground, and is refused.
static constexpr float kWalkEndInset = 0.01f;

std::optional<glm::vec3> nearestReachablePoint(const Pathfinder &pf, const glm::vec3 &from, const glm::vec3 &to) {
    const uint32_t fromFace = findFaceAt(pf.uni, from);
    if (fromFace == UINT32_MAX) {
        return std::nullopt;
    }
    std::optional<glm::vec3> nearest;
    for (size_t i = 0; i < pf.uni.faces.size(); ++i) {
        if (pf.uni.regions[i] != pf.uni.regions[fromFace]) {
            continue;
        }
        const Uniface &face = pf.uni.faces[i];
        glm::vec3 candidate {nearestPointOnFace(pf.uni, face, to)};
        const glm::vec3 inward {face.centroid - candidate};
        const float length = glm::length(inward);
        if (length > kWalkEndInset) {
            candidate += inward * (kWalkEndInset / length);
        }
        // No path is found to a point on an upright face, or to one under
        // another part of the ground.
        if ((!nearest || glm::distance2(candidate, to) < glm::distance2(*nearest, to)) && pathExists(pf, from, candidate)) {
            nearest = candidate;
        }
    }
    return nearest;
}

std::optional<Path> createPath(Pathfinder &pf, const glm::vec3 &from, const glm::vec3 &to) {
    R_PROFILE_ZONE("createPath");
    for (int32_t i = 0; i < pf.paths.size(); ++i) {
        AStarPath &path = pf.paths[i];
        if (path.active) {
            continue;
        }

        bool found = findPath(path, pf.astar, pf.uni, from, to);
        if (!found) {
            return std::nullopt;
        }
        path.index = i;
        return Path {i};
    }

    return std::nullopt;
}

void releasePath(Pathfinder &pf, Path path) {
    pf.paths[path.index].active = false;

    if (isShowPathEnabled()) {
        drawdebug::pushId(path.index);

        drawdebug::pushId("findPath");
        drawdebug::clear();
        drawdebug::popId();

        drawdebug::pushId("funnel");
        drawdebug::clear();
        drawdebug::popId();

        drawdebug::pushId("updatePath");
        drawdebug::clear();
        drawdebug::popId();

        drawdebug::popId();
    }
}

// Explicit points are walked in order and never planned again. A point
// counts as reached from above, whatever its height, and points reached
// together are passed together.
static void updatePathPoints(AStarPath &path, const glm::vec3 &current) {
    const float eps2 = 0.01f;
    while (path.pointNext + 1 < path.points.size() &&
           glm::distance2(glm::vec2(path.points[path.pointNext]), glm::vec2(current)) < eps2) {
        ++path.pointNext;
    }
}

bool updatePath(Pathfinder &pf, Path p, const glm::vec3 &current) {
    AStarPath &path = pf.paths[p.index];

    if (!path.followsFaces) {
        updatePathPoints(path, current);
        return true;
    }

    uint32_t checkFrom = (path.next == 0) ? path.next : path.next - 1;
    uint32_t checkTo = path.next + 1;

    bool isOnPath = false;
    uint32_t currentFace = UINT32_MAX;
    for (uint32_t i = checkFrom; i < checkTo; ++i) {
        CastResult res = castFace(pf.uni, path.faces[i], current);
        if (res.intersects) {
            isOnPath = true;
            break;
        }
    }
    if (!isOnPath) {
        // Wandered off the path, recalculate.
        bool foundNewPath = findPath(path, pf.astar, pf.uni, current, path.to);
        if (!foundNewPath) {
            return false;
        }
    }

    float eps2 = 0.01f;
    if (path.next < path.faces.size()) {
        if (glm::distance2(path.points[path.pointNext], current) < eps2) {
            // Reached an intermediate point, move to the next.
            const glm::vec3 reached = path.points[path.pointNext];
            path.points = {reached, funnelPath(path, pf.uni, current)};
            path.pointNext = 1;
        }
    }

    drawdebug::pushId(p.index);
    drawdebug::pushId("updatePath");
    drawdebug::clear();

    if (isShowPathEnabled()) {
        drawdebug::line(current, path.points[path.pointNext], 0xF0E68CFF, 0.05);
    }

    drawdebug::popId();
    drawdebug::popId();

    return true;
}

glm::vec3 getNextPathPoint(Pathfinder &pf, Path p) {
    AStarPath &path = pf.paths[p.index];
    return path.points[path.pointNext];
}

glm::vec3 getLastPathPoint(Pathfinder &pf, Path p) {
    const AStarPath &path = pf.paths[p.index];
    return path.followsFaces ? path.to : path.points.back();
}

bool followsPathPoints(Pathfinder &pf, Path p) {
    return !pf.paths[p.index].followsFaces;
}

std::vector<glm::vec3> pathPoints(Pathfinder &pf, Path p, uint32_t &next) {
    const AStarPath &path = pf.paths[p.index];
    if (!path.followsFaces) {
        next = path.pointNext;
        return path.points;
    }
    // The funnel is walked ahead on a copy of the path, each point taken from
    // the one before, until it yields the destination. Every step either
    // passes a portal or yields the destination, so this ends.
    AStarPath ahead = path;
    std::vector<glm::vec3> points = path.points;
    while (points.back() != path.to) {
        points.push_back(funnelPath(ahead, pf.uni, points.back()));
    }
    next = 1;
    return points;
}

void setPathPoints(Pathfinder &pf, Path p, std::vector<glm::vec3> points, uint32_t next) {
    AStarPath &path = pf.paths[p.index];
    assert(next < points.size());
    path.points = std::move(points);
    path.pointNext = next;
    path.followsFaces = false;
}

// An edge's distance from the centre of a hexagon over a corner's.
static constexpr float kHexLineFactor = 0.866025f;
// A sixth of a turn, clockwise seen from above.
static constexpr float kHexStep = -1.0471976f;
// A path point this near a corner, squared, lies on it.
static constexpr float kHexCornerEps2 = 0.001f;

AvoidanceHex computeAvoidanceHex(const glm::vec3 &center, const glm::vec3 &moverDir, float inradius,
                                 const std::function<float(const glm::vec2 &)> &height) {
    const glm::quat step = glm::angleAxis(kHexStep, glm::vec3(0.0f, 0.0f, 1.0f));
    glm::vec3 offset = glm::normalize(-moverDir) * (inradius / kHexLineFactor);
    AvoidanceHex hex;
    hex.v[0] = center + offset;
    for (int k = 1; k < 6; ++k) {
        offset = step * offset;
        hex.v[k] = center + offset;
        hex.v[k].z = height(glm::vec2(hex.v[k]));
    }
    return hex;
}

bool isPointInAvoidanceHex(const AvoidanceHex &hex, const glm::vec3 &point) {
    for (int e = 0; e < 6; ++e) {
        const glm::vec3 &corner = hex.v[e];
        const glm::vec3 edge = hex.v[(e + 1) % 6] - corner;
        // The right-hand normal of an edge of a clockwise hexagon points in.
        const glm::vec2 inward {edge.y, -edge.x};
        if (glm::dot(inward, glm::vec2(point - corner)) < 0.0f) {
            return false;
        }
    }
    return true;
}

int closestAvoidanceHexCorner(const AvoidanceHex &hex, const glm::vec3 &point) {
    int closest = 0;
    float closestDistance2 = FLT_MAX;
    for (int i = 0; i < 6; ++i) {
        // Seen from above, as the rest of the hexagon is: the corners stand on
        // the ground (the first at the blocker's own height) while the point
        // is taken flat, so a distance in three dimensions picked the lowest
        // corner, not the nearest, anywhere off zero height.
        const float distance2 = glm::distance2(glm::vec2(hex.v[i]), glm::vec2(point));
        if (distance2 < closestDistance2) {
            closest = i;
            closestDistance2 = distance2;
        }
    }
    return closest;
}

bool findAvoidanceEntryAndExit(const AvoidanceHex &hex, const std::vector<glm::vec3> &points, uint32_t next,
                               AvoidanceCrossing &entry, AvoidanceCrossing &exit) {
    entry = AvoidanceCrossing();
    exit = AvoidanceCrossing();
    if (points.empty()) {
        return false;
    }

    // Path points are taken on the ground plane.
    const auto flat = [](const glm::vec3 &p) { return glm::vec3(p.x, p.y, 0.0f); };
    const auto nearCorner = [](const glm::vec3 &p, const glm::vec3 &corner) {
        return glm::distance2(p, corner) < kHexCornerEps2;
    };
    int found = 0;
    glm::vec3 a = flat(points[0]);
    for (int k = 1; k < static_cast<int>(points.size()); ++k) {
        const glm::vec3 b = flat(points[k]);
        for (int e = 0; e < 6; ++e) {
            const glm::vec3 &corner = hex.v[e];
            const glm::vec3 &nextCorner = hex.v[(e + 1) % 6];
            const bool a0 = nearCorner(a, corner);
            const bool a1 = nearCorner(a, nextCorner);
            const bool b0 = nearCorner(b, corner);
            const bool b1 = nearCorner(b, nextCorner);
            if (a0 + a1 + b0 + b1 >= 2) {
                // The segment runs along this edge.
                if (found == 0 && (a0 || a1)) {
                    exit = {e, k, a};
                    found = 1;
                }
                if (b0 || b1) {
                    exit = {e, k, b};
                    ++found;
                }
            }
            if (auto along = shape::meetSegments(glm::vec2(a), glm::vec2(b), glm::vec2(corner), glm::vec2(nextCorner))) {
                if (found > 0) {
                    entry = exit;
                }
                exit = {e, k, glm::vec3(glm::vec2(a) + glm::vec2(b - a) * *along, 0.0f)};
                ++found;
                break;
            }
        }
        a = b;
    }
    if (entry.edge == -1) {
        if (exit.edge == -1) {
            return false;
        }
        const int left = next > 0 ? static_cast<int>(next) - 1 : 0;
        entry.edge = closestAvoidanceHexCorner(hex, flat(points[left]));
        entry.index = left;
        entry.point = hex.v[entry.edge];
        ++found;
    }
    return found > 1;
}

std::vector<glm::vec3> findAvoidanceWay(const AvoidanceHex &hex, const AvoidanceCrossing &entry,
                                        const AvoidanceCrossing &exit, bool left) {
    std::vector<glm::vec3> way {entry.point};
    if (entry.edge == exit.edge) {
        way.push_back(exit.point);
        return way;
    }
    if (left) {
        const int last = (exit.edge + 1) % 6;
        int corner = entry.edge;
        way.push_back(hex.v[corner]);
        while (corner != last) {
            corner = (corner + 5) % 6;
            way.push_back(hex.v[corner]);
        }
    } else {
        int corner = (entry.edge + 1) % 6;
        way.push_back(hex.v[corner]);
        while (corner != exit.edge) {
            corner = (corner + 1) % 6;
            way.push_back(hex.v[corner]);
        }
    }
    way.push_back(exit.point);
    return way;
}

void insertAvoidanceWay(std::vector<glm::vec3> &points, uint32_t &next, int entryIndex, int exitIndex,
                        const std::vector<glm::vec3> &way) {
    const int rejoin = exitIndex + (entryIndex == exitIndex ? 1 : 0);
    std::vector<glm::vec3> spliced(points.begin(), points.begin() + entryIndex);
    spliced.insert(spliced.end(), way.begin(), way.end());
    spliced.insert(spliced.end(), points.begin() + rejoin, points.end());
    points = std::move(spliced);
    next = std::min(next, static_cast<uint32_t>(entryIndex));
}

std::optional<float> walkmeshElevationAt(const Uniwalk &uni, const glm::vec2 &xy, float nearZ) {
    std::optional<float> best;
    for (const Uniroom &room : uni.rooms) {
        if (xy.x > room.max.x || xy.y > room.max.y || xy.x < room.min.x || xy.y < room.min.y) {
            continue;
        }
        glm::vec3 top(xy, room.max.z + 1.0f);
        for (uint32_t i = room.begin; i < room.end; ++i) {
            CastResult res = castFace(uni, i, top);
            if (!res.intersects) {
                continue;
            }
            float z = res.intersection.z;
            if (!best || std::fabs(z - nearZ) < std::fabs(*best - nearZ)) {
                best = z;
            }
        }
    }
    return best;
}
// Keepout vector points away from a border edge or a corner vertex.
glm::vec3 computeKeepoutForce(const Uniwalk &uni, const glm::vec3 &position) {
    float keepoutDistance2 = 4.0f;
    float keepoutCornerDistance2 = 2.0f;
    glm::vec3 keepout = {0.0f, 0.0f, 0.0f};

    for (const Uniroom &room : uni.rooms) {
        if (glm::any(glm::greaterThan(position, room.max)) || glm::any(glm::lessThan(position, room.min))) {
            // Not in this room.
            continue;
        }
        for (uint32_t i = room.begin; i < room.end; ++i) {
            const Uniface &face = uni.faces[i];
            for (uint32_t j = 0; j < 3; ++j) {
                if (face.adjecent[j] != UINT32_MAX) {
                    // Edges to other walkable faces do not contribute to
                    // keepout.
                    continue;
                }
                glm::vec3 v0 = uni.vertices[face.vertices[kTriangleEdges[j][0]]];
                glm::vec3 v1 = uni.vertices[face.vertices[kTriangleEdges[j][1]]];
                glm::vec3 edge = v0 - v1;
                float edgeLen2 = glm::length2(edge);
                float projRatio = glm::dot(edge, position - v1) / edgeLen2;
                if (projRatio > 0.0f && projRatio < 1.0f) {
                    // Current position projects to the edge.
                    glm::vec3 proj = v1 + edge * projRatio;
                    glm::vec3 fromEdge = position - proj;
                    float fromEdgeLength2 = glm::length2(fromEdge);
                    if (fromEdgeLength2 < keepoutDistance2) {
                        keepout += fromEdge / fromEdgeLength2;
                    }
                }

                // Corner points push outside.
                glm::vec3 fromCorner0 = position - v0;
                float fromCorner0Len2 = glm::length2(fromCorner0);
                if (fromCorner0Len2 < keepoutCornerDistance2) {
                    keepout += fromCorner0 / fromCorner0Len2;
                }

                glm::vec3 fromCorner1 = position - v1;
                float fromCorner1Len2 = glm::length2(fromCorner1);
                if (fromCorner1Len2 < keepoutCornerDistance2) {
                    keepout += fromCorner1 / fromCorner1Len2;
                }
            }
        }
    }

    return keepout;
}

} // namespace game

} // namespace reone
