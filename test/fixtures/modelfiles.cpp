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

#include "modelfiles.h"

#include "reone/graphics/types.h"

using namespace reone::graphics;

namespace reone {

namespace test {

// Where the headers at the start of a model keep what is filled in at the end.
static constexpr uint32_t kOffRootNode = 40;
static constexpr uint32_t kOffAnimations = 88;
static constexpr uint32_t kOffNames = 184;

void ModelFileWriter::writeText(const std::string &text, size_t size) {
    _mdl.writeString(text);
    _mdl.write(static_cast<int>(size - text.size()), 0);
}

void ModelFileWriter::writeArrayDefinition(uint32_t offset, uint32_t count) {
    _mdl.writeUint32(offset);
    _mdl.writeUint32(count);
    _mdl.writeUint32(count);
}

uint32_t ModelFileWriter::writeArray(const std::vector<uint32_t> &values) {
    const uint32_t start = offset();
    for (uint32_t value : values) {
        _mdl.writeUint32(value);
    }
    return start;
}

void ModelFileWriter::fill(uint32_t offset, uint32_t value) {
    std::memcpy(&_files.mdl[12 + offset], &value, sizeof(value));
}

void ModelFileWriter::fillArrayDefinition(uint32_t offset, uint32_t array, uint32_t count) {
    fill(offset, array);
    fill(offset + 4, count);
    fill(offset + 8, count);
}

void ModelFileWriter::writeMesh(uint16_t vertices, const std::string &texture) {
    writeMeshHeader(vertices, texture, 3 * sizeof(float), 0);
    _files.mdx.resize(size_t {vertices} * 3 * sizeof(float));
}

void ModelFileWriter::writeEmptyMesh() {
    writeMeshHeader(0, "", -1, -1);
}

void ModelFileWriter::writeMeshHeader(uint16_t vertices, const std::string &texture, int32_t vertexSize, int32_t offVertices) {
    _mdl.write(2 * 4, 0);                     // mesh function pointers
    writeArrayDefinition(0, 0);               // faces
    _mdl.write(6 * 4 + 4 + 3 * 3 * 4 + 4, 0); // bounding box, radius, average, diffuse, ambient, transparency
    writeText(texture, 32);                   // first texture
    _mdl.write(32 + 12 + 12, 0);              // the other textures
    writeArrayDefinition(0, 0);               // indices count
    writeArrayDefinition(0, 0);               // indices offset
    writeArrayDefinition(0, 0);               // inverted counter
    _mdl.write(3 * 4 + 8 + 5 * 4, 0);         // unknown, UV animation
    _mdl.writeInt32(vertexSize);              // MDX vertex size
    _mdl.writeUint32(0);                      // MDX data flags
    _mdl.writeInt32(offVertices);             // MDX offset to vertices
    for (int i = 0; i < 7; ++i) {
        _mdl.writeInt32(-1); // MDX offsets to normals, colours, texture coordinates and tangent space
    }
    _mdl.write(3 * 4, 0); // unknown
    _mdl.writeUint16(vertices);
    _mdl.write(2 + 5, 0);             // texture count, other flags
    _mdl.writeByte(1);                // whether it is drawn
    _mdl.write(2 + 4 + 4 + 4 + 4, 0); // unknown, area, unknown, MDX and vertex offsets
}

static uint32_t countNodes(const FileNode &node) {
    uint32_t count = 1;
    for (const auto &child : node.children) {
        count += countNodes(child);
    }
    return count;
}

static void collectNames(const FileNode &node, std::vector<std::string> &names) {
    names.at(node.number) = !node.name.empty() ? node.name : "node" + std::to_string(node.number);
    for (const auto &child : node.children) {
        collectNames(child, names);
    }
}

// Writes a node after everything it points to but what its kind adds, and
// returns its offset.
static uint32_t writeNode(ModelFileWriter &file, const FileNode &node) {
    auto &mdl = file.mdl();
    std::vector<uint32_t> childOffsets;
    for (const auto &child : node.children) {
        childOffsets.push_back(writeNode(file, child));
    }
    const uint32_t children = file.writeArray(childOffsets);
    const uint32_t controllers = file.offset();
    uint32_t numValues = 0;
    for (const auto &track : node.tracks) {
        mdl.writeUint32(track.controller);
        mdl.writeUint16(0); // unknown
        mdl.writeUint16(track.rows);
        mdl.writeUint16(static_cast<uint16_t>(numValues));              // time index
        mdl.writeUint16(static_cast<uint16_t>(numValues + track.rows)); // data index
        mdl.writeByte(track.columns);
        mdl.write(3, 0); // padding
        numValues += static_cast<uint32_t>(track.data.size());
    }
    const uint32_t values = file.offset();
    for (const auto &track : node.tracks) {
        for (float value : track.data) {
            mdl.writeFloat(value);
        }
    }
    mdl.write(static_cast<int>(node.spareValues * sizeof(float)), 0);
    numValues += node.spareValues;

    const uint32_t start = file.offset();
    mdl.writeUint16(node.flags);
    mdl.writeUint16(node.number);
    mdl.writeUint16(node.number);    // name index
    mdl.write(2 + 4 + 4 + 3 * 4, 0); // padding, root and parent offsets, position
    mdl.writeFloat(1.0f);            // orientation (W)
    mdl.write(3 * 4, 0);             // orientation (X, Y, Z)
    file.writeArrayDefinition(children, static_cast<uint32_t>(childOffsets.size()));
    file.writeArrayDefinition(controllers, static_cast<uint32_t>(node.tracks.size()));
    file.writeArrayDefinition(values, numValues);
    if (node.writeKind) {
        node.writeKind(file);
    }
    return start;
}

static void writeGeometryHeader(ModelFileWriter &file, const std::string &name, uint32_t offRootNode, uint32_t numNodes) {
    file.mdl().write(2 * 4, 0); // function pointers
    file.writeText(name, 32);
    file.mdl().writeUint32(offRootNode);
    file.mdl().writeUint32(numNodes);
    file.mdl().write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
}

ModelFiles modelFiles(const std::string &name, const FileNode &root, const std::vector<FileAnimation> &animations, const std::string &builtOn) {
    ModelFiles files;
    ModelFileWriter file(files);
    auto &mdl = file.mdl();
    const uint32_t numNodes = countNodes(root);

    mdl.write(12, 0); // file header
    writeGeometryHeader(file, name, 0, numNodes);
    // Model Header (80)
    mdl.write(4 + 4, 0); // classification, fog, number of child models
    file.writeArrayDefinition(0, 0);
    mdl.write(4 + 6 * 4 + 4, 0); // supermodel reference, bounding box, radius
    mdl.writeFloat(1.0f);        // animation scale
    file.writeText(builtOn, 32);
    mdl.write(4 * 4, 0); // animation root, unknown, MDX size, MDX offset
    file.writeArrayDefinition(0, 0);

    std::vector<std::string> names(numNodes);
    collectNames(root, names);
    std::vector<uint32_t> nameOffsets;
    for (const auto &nodeName : names) {
        nameOffsets.push_back(file.offset());
        mdl.writeCString(nodeName);
    }
    file.fillArrayDefinition(kOffNames, file.writeArray(nameOffsets), numNodes);
    file.fill(kOffRootNode, writeNode(file, root));

    std::vector<uint32_t> animationOffsets;
    for (const auto &animation : animations) {
        const uint32_t animationRoot = writeNode(file, animation.root);
        animationOffsets.push_back(file.offset());
        writeGeometryHeader(file, animation.name, animationRoot, countNodes(animation.root));
        mdl.writeFloat(1.0f);            // length
        mdl.write(4 + 32, 0);            // transition time, root name
        file.writeArrayDefinition(0, 0); // events
        mdl.write(4, 0);                 // unknown
    }
    file.fillArrayDefinition(kOffAnimations, file.writeArray(animationOffsets), static_cast<uint32_t>(animations.size()));
    return files;
}

ModelFiles modelFiles(const std::string &name, const std::string &builtOn, uint32_t controllerValues, uint16_t vertices, const std::string &texture) {
    FileNode root {.name = "root", .spareValues = controllerValues};
    if (vertices > 0) {
        root.children.push_back({.number = 1,
                                 .name = "mesh",
                                 .flags = MdlNodeFlags::dummy | MdlNodeFlags::mesh,
                                 .writeKind = [vertices, texture](ModelFileWriter &file) { file.writeMesh(vertices, texture); }});
    }
    return modelFiles(name, root, {}, builtOn);
}

} // namespace test

} // namespace reone
