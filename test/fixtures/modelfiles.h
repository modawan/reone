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

#include <functional>

#include "reone/system/binarywriter.h"
#include "reone/system/stream/memoryoutput.h"

namespace reone {

namespace test {

/** A model's two files. */
struct ModelFiles {
    ByteBuffer mdl;
    ByteBuffer mdx;
};

/** Writes the parts of a model's files that tests put together themselves. */
class ModelFileWriter {
public:
    explicit ModelFileWriter(ModelFiles &files) :
        _files(files),
        _stream(files.mdl),
        _mdl(_stream) {
    }

    BinaryWriter &mdl() { return _mdl; }

    /** Where the next byte of the MDL goes, from the end of the 12-byte file header, as all its offsets are. */
    uint32_t offset() const { return static_cast<uint32_t>(_files.mdl.size()) - 12; }

    /** A text in a field of a fixed size. */
    void writeText(const std::string &text, size_t size);

    /** Where an array is and how long it is. */
    void writeArrayDefinition(uint32_t offset, uint32_t count);

    /** An array of numbers. @return its offset */
    uint32_t writeArray(const std::vector<uint32_t> &values);

    /**
     * The header of a mesh without faces, whose vertices have a position and
     * nothing else, and those vertices, all at the origin. It is marked to be
     * drawn.
     *
     * @param texture the texture it is drawn with, or none
     */
    void writeMesh(uint16_t vertices, const std::string &texture = "");

    /** The header of a mesh without faces or vertices that gives its vertex size and every offset as -1. */
    void writeEmptyMesh();

    /** Changes a number written before, or an array definition. */
    void fill(uint32_t offset, uint32_t value);
    void fillArrayDefinition(uint32_t offset, uint32_t array, uint32_t count);

private:
    ModelFiles &_files;
    MemoryOutputStream _stream;
    BinaryWriter _mdl;

    void writeMeshHeader(uint16_t vertices, const std::string &texture, int32_t vertexSize, int32_t offVertices);
};

/** What a node of a model or of an animation keys: a controller's rows, first their times and then their values. */
struct FileTrack {
    uint32_t controller {0};
    uint8_t columns {0};
    uint16_t rows {0};
    std::vector<float> data {};
};

/** A node of a model or of an animation. */
struct FileNode {
    uint16_t number {0};
    std::vector<FileTrack> tracks {};
    std::vector<FileNode> children {};
    std::string name {};                                 /**< a model's node without one is named after its number, as in "node1" */
    uint16_t flags {0x1};                                /**< MdlNodeFlags */
    std::function<void(ModelFileWriter &)> writeKind {}; /**< writes what follows the header of a node of its kind */
    uint32_t spareValues {0};                            /**< controller values that no track uses */
};

struct FileAnimation {
    std::string name;
    FileNode root;
};

/**
 * The files of a model with the given nodes and animations. The model's nodes
 * are numbered from 0 without gaps.
 *
 * @param name the name the model gives itself, which need not be its resref
 * @param builtOn the model it is built on, or none
 */
ModelFiles modelFiles(const std::string &name,
                      const FileNode &root,
                      const std::vector<FileAnimation> &animations = {},
                      const std::string &builtOn = "NULL");

/**
 * The files of a small model: a root node, with as many controller values as
 * asked for and no controller that uses them, and under it, when vertices are
 * asked for, one mesh of that many vertices.
 *
 * @param texture the texture the mesh is drawn with, or none
 */
ModelFiles modelFiles(const std::string &name,
                      const std::string &builtOn = "NULL",
                      uint32_t controllerValues = 0,
                      uint16_t vertices = 0,
                      const std::string &texture = "");

} // namespace test

} // namespace reone
