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

#include "reone/system/binarywriter.h"
#include "reone/system/stream/memoryoutput.h"

namespace reone {

namespace test {

/** A model's two files. */
struct ModelFiles {
    ByteBuffer mdl;
    ByteBuffer mdx;
};

/**
 * The files of a small model: a root node, with as many controller values as
 * asked for and no controller that uses them, and under it, when vertices are
 * asked for, one mesh of that many vertices that have a position and nothing
 * else.
 *
 * @param name the name the model gives itself, which need not be its resref
 * @param builtOn the model it is built on, or none
 * @param texture the texture the mesh is drawn with, or none
 */
inline ModelFiles modelFiles(const std::string &name,
                             const std::string &builtOn = "NULL",
                             uint32_t controllerValues = 0,
                             uint16_t vertices = 0,
                             const std::string &texture = "") {
    static constexpr uint32_t kNodeBytes = 80;
    const bool mesh = vertices > 0;
    const uint32_t offNames = 196 + (mesh ? 8 : 4);
    const uint32_t offRoot = offNames + (mesh ? 10 : 5);
    const uint32_t offChildren = offRoot + kNodeBytes;
    const uint32_t offMesh = offChildren + 4;
    const uint32_t offValues = mesh ? offMesh + kNodeBytes + 332 : offChildren;

    const auto arrayDefinition = [](BinaryWriter &writer, uint32_t offset, uint32_t count) {
        writer.writeUint32(offset);
        writer.writeUint32(count);
        writer.writeUint32(count);
    };
    const auto nodeHeader = [&](BinaryWriter &writer, uint16_t flags, uint16_t number, uint32_t children, uint32_t values) {
        writer.writeUint16(flags);
        writer.writeUint16(number);
        writer.writeUint16(number);         // name index
        writer.write(2 + 4 + 4 + 3 * 4, 0); // padding, root and parent offsets, position
        writer.writeFloat(1.0f);            // orientation (W)
        writer.write(3 * 4, 0);             // orientation (X, Y, Z)
        arrayDefinition(writer, children > 0 ? offChildren : 0, children);
        arrayDefinition(writer, 0, 0); // controller keys
        arrayDefinition(writer, values > 0 ? offValues : 0, values);
    };

    ModelFiles files;
    MemoryOutputStream mdlStream(files.mdl);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string(name).append(32 - name.size(), '\0'));
    writer.writeUint32(offRoot);
    writer.writeUint32(mesh ? 2 : 1); // number of nodes
    writer.write(6 * 4 + 4 + 4, 0);   // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);          // classification, fog, number of child models
    arrayDefinition(writer, 0, 0);   // animations
    writer.write(4 + 6 * 4 + 4, 0);  // supermodel reference, bounding box, radius
    writer.writeFloat(1.0f);         // animation scale
    writer.writeString(std::string(builtOn).append(32 - builtOn.size(), '\0'));
    writer.write(4 * 4, 0); // animation root, unknown, MDX size, MDX offset
    arrayDefinition(writer, 196, mesh ? 2 : 1);
    // Name Offsets (196)
    writer.writeUint32(offNames);
    if (mesh) {
        writer.writeUint32(offNames + 5);
    }
    // Names
    writer.writeCString("root");
    if (mesh) {
        writer.writeCString("mesh");
    }
    // Root Node
    nodeHeader(writer, 0x1, 0, mesh ? 1 : 0, controllerValues);
    if (mesh) {
        // Root Node Children
        writer.writeUint32(offMesh);
        // Mesh Node
        nodeHeader(writer, 0x21, 1, 0, 0);
        // Mesh Header
        writer.write(2 * 4, 0);                     // mesh function pointers
        arrayDefinition(writer, 0, 0);              // faces
        writer.write(6 * 4 + 4 + 3 * 3 * 4 + 4, 0); // bounding box, radius, average, diffuse, ambient, transparency
        writer.writeString(texture);                // textures
        writer.write(32 - static_cast<int>(texture.size()) + 32 + 12 + 12, 0);
        arrayDefinition(writer, 0, 0);              // indices count
        arrayDefinition(writer, 0, 0);              // indices offset
        arrayDefinition(writer, 0, 0);              // inverted counter
        writer.write(3 * 4 + 8 + 5 * 4, 0);         // unknown, UV animation
        writer.writeUint32(3 * sizeof(float));      // MDX vertex size
        writer.writeUint32(0);                      // MDX data flags
        writer.writeInt32(0);                       // MDX offset to vertices
        for (int i = 0; i < 7; ++i) {
            writer.writeInt32(-1); // MDX offsets to normals, colors, texture coordinates and tangent space
        }
        writer.write(3 * 4, 0); // unknown
        writer.writeUint16(vertices);
        writer.write(2 + 6 + 2 + 4 + 4 + 4 + 4, 0); // texture count, flags, unknown, area, unknown, MDX and vertex offsets
        files.mdx.resize(size_t {vertices} * 3 * sizeof(float));
    }
    // Root Node Controller Values
    writer.write(static_cast<int>(controllerValues * sizeof(float)), 0);
    return files;
}

} // namespace test

} // namespace reone
