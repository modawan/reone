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

#include "walkmesh.h"

#include "reone/graphics/format/bwmreader.h"
#include "reone/system/binarywriter.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stream/memoryoutput.h"

namespace reone {

namespace graphics {

// Adds a triangle, its front on the side its corners go round counter-clockwise.
static void addTriangle(Walkmesh &walkmesh, const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c, uint32_t material) {
    const auto first = static_cast<uint32_t>(walkmesh.vertices.size());
    walkmesh.vertices.insert(walkmesh.vertices.end(), {a, b, c});
    walkmesh.faces.push_back({first, first + 1, first + 2});
    walkmesh.normals.push_back(glm::normalize(glm::cross(b - a, c - a)));
    walkmesh.materials.push_back(material);
}

void addFloor(Walkmesh &walkmesh, const glm::vec2 &low, const glm::vec2 &high, float z, uint32_t material) {
    addRamp(walkmesh, low, high, z, z, material);
}

void addRamp(Walkmesh &walkmesh, const glm::vec2 &low, const glm::vec2 &high, float lowZ, float highZ, uint32_t material) {
    addTriangle(walkmesh, glm::vec3(low, lowZ), glm::vec3(high.x, low.y, highZ), glm::vec3(high, highZ), material);
    addTriangle(walkmesh, glm::vec3(low, lowZ), glm::vec3(high, highZ), glm::vec3(low.x, high.y, lowZ), material);
}

void addWall(Walkmesh &walkmesh, const glm::vec2 &from, const glm::vec2 &to, float lowZ, float highZ, uint32_t material) {
    addTriangle(walkmesh, glm::vec3(from, lowZ), glm::vec3(to, lowZ), glm::vec3(to, highZ), material);
    addTriangle(walkmesh, glm::vec3(from, lowZ), glm::vec3(to, highZ), glm::vec3(from, highZ), material);
}

namespace {

// What the parts of a walkmesh file take, in bytes.
constexpr uint32_t kHeaderSize = 136;
constexpr uint32_t kVectorSize = 3 * sizeof(float);
constexpr uint32_t kFaceSize = 3 * sizeof(uint32_t);
constexpr uint32_t kTreeNodeSize = 2 * kVectorSize + 5 * sizeof(uint32_t);
constexpr uint32_t kPerimeterEdgeSize = 2 * sizeof(uint32_t);
// Stands for no face, neighbour or child in it.
constexpr uint32_t kNone = 0xffffffff;

struct TreeNode {
    AABB box;
    uint32_t face {kNone};
    uint32_t left {kNone};
    uint32_t right {kNone};
};

// Adds the node that holds some of a walkmesh's faces, and what lies under it,
// and returns its place.
uint32_t addTreeNode(std::vector<TreeNode> &tree, const Walkmesh &walkmesh, uint32_t first, uint32_t count) {
    const auto place = static_cast<uint32_t>(tree.size());
    TreeNode node;
    for (uint32_t face = first; face < first + count; ++face) {
        for (uint32_t vertex : walkmesh.faces[face].indices) {
            node.box.expand(walkmesh.vertices[vertex]);
        }
    }
    tree.push_back(node);
    if (count == 1) {
        tree[place].face = first;
    } else {
        const uint32_t left = addTreeNode(tree, walkmesh, first, count / 2);
        const uint32_t right = addTreeNode(tree, walkmesh, first + count / 2, count - count / 2);
        tree[place].left = left;
        tree[place].right = right;
    }
    return place;
}

// The ends of an edge, given as three times its face plus its place in it.
std::pair<glm::vec3, glm::vec3> edgeEnds(const Walkmesh &walkmesh, uint32_t edge) {
    const auto &corners = walkmesh.faces[edge / 3].indices;
    return {walkmesh.vertices[corners[edge % 3]], walkmesh.vertices[corners[(edge + 1) % 3]]};
}

bool liesAlong(const glm::vec2 &point, const RoomExit &exit) {
    static constexpr float kTolerance = 1e-4f; // arbitrary, for the rounding of three distances
    return std::abs(glm::distance(point, exit.from) + glm::distance(point, exit.to) - glm::distance(exit.from, exit.to)) < kTolerance;
}

std::shared_ptr<Walkmesh> writeAndRead(const Walkmesh &made, bool room, uint32_t floors, const std::vector<RoomExit> &exits) {
    std::vector<TreeNode> tree;
    std::vector<uint32_t> neighbours(3 * floors, kNone);
    std::vector<std::pair<uint32_t, int>> perimeter;
    if (room) {
        addTreeNode(tree, made, 0, static_cast<uint32_t>(made.faces.size()));
        for (uint32_t edge = 0; edge < 3 * floors; ++edge) {
            const auto [from, to] = edgeEnds(made, edge);
            for (uint32_t other = 0; other < 3 * floors; ++other) {
                if (edgeEnds(made, other) == std::make_pair(to, from)) {
                    neighbours[edge] = other;
                }
            }
            if (neighbours[edge] == kNone) {
                const auto exit = std::ranges::find_if(exits, [&](const RoomExit &each) {
                    return liesAlong(glm::vec2(from), each) && liesAlong(glm::vec2(to), each);
                });
                perimeter.emplace_back(edge, exit != exits.end() ? exit->room : -1);
            }
        }
    }

    ByteBuffer bytes;
    MemoryOutputStream stream(bytes);
    BinaryWriter writer(stream);
    const auto writeVector = [&writer](const glm::vec3 &value) {
        writer.writeFloat(value.x);
        writer.writeFloat(value.y);
        writer.writeFloat(value.z);
    };
    // What follows the header, in order: each array starts where the one before it ends.
    uint32_t end = kHeaderSize;
    const auto writeArray = [&writer, &end](size_t count, uint32_t size) {
        writer.writeUint32(end);
        end += static_cast<uint32_t>(count) * size;
    };
    writer.writeString("BWM V1.0");
    writer.writeUint32(room ? 1 : 0);
    writer.write(4 * kVectorSize, 0); // use points: none
    writeVector(made.position);
    writer.writeUint32(static_cast<uint32_t>(made.vertices.size()));
    writeArray(made.vertices.size(), kVectorSize);
    writer.writeUint32(static_cast<uint32_t>(made.faces.size()));
    writeArray(made.faces.size(), kFaceSize);
    writeArray(made.materials.size(), sizeof(uint32_t));
    writeArray(made.normals.size(), kVectorSize);
    writer.writeUint32(0); // planar distances, which are not read
    writer.writeUint32(static_cast<uint32_t>(tree.size()));
    writeArray(tree.size(), kTreeNodeSize);
    writer.writeUint32(0); // unknown
    writer.writeUint32(floors);
    writeArray(neighbours.size(), sizeof(uint32_t));
    writer.writeUint32(static_cast<uint32_t>(perimeter.size()));
    writeArray(perimeter.size(), kPerimeterEdgeSize);
    writer.writeUint32(0); // the loops of the perimeter, which are not read
    writer.writeUint32(0);
    // An object's vertices are kept without its position, which reading adds.
    for (const auto &vertex : made.vertices) {
        writeVector(room ? vertex : vertex - made.position);
    }
    for (const auto &face : made.faces) {
        for (uint32_t vertex : face.indices) {
            writer.writeUint32(vertex);
        }
    }
    for (uint32_t material : made.materials) {
        writer.writeUint32(material);
    }
    for (const auto &normal : made.normals) {
        writeVector(normal);
    }
    for (const auto &node : tree) {
        writeVector(node.box.min());
        writeVector(node.box.max());
        writer.writeUint32(node.face);
        writer.writeUint32(0); // unknown
        writer.writeUint32(0); // most significant plane
        writer.writeUint32(node.left);
        writer.writeUint32(node.right);
    }
    for (uint32_t neighbour : neighbours) {
        writer.writeUint32(neighbour);
    }
    for (const auto &[edge, leadsTo] : perimeter) {
        writer.writeUint32(edge);
        writer.writeInt32(leadsTo);
    }

    MemoryInputStream input(bytes);
    BwmReader reader(input);
    reader.load();
    return reader.walkmesh();
}

} // namespace

std::shared_ptr<Walkmesh> asRoomWalkmesh(const Walkmesh &made, uint32_t floors, const std::vector<RoomExit> &exits) {
    return writeAndRead(made, true, floors, exits);
}

std::shared_ptr<Walkmesh> asObjectWalkmesh(const Walkmesh &made) {
    return writeAndRead(made, false, 0, {});
}

} // namespace graphics

} // namespace reone
