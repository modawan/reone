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

#pragma once

#include "reone/graphics/animationtree.h"
#include "reone/graphics/modelnode.h"
#include "reone/system/binaryreader.h"
#include "reone/system/memorybudget.h"
#include "reone/system/stream/input.h"

namespace reone {

class IInputStream;

namespace graphics {

class Animation;
class Model;

/**
 * Reads a model from its MDL and MDX. It makes the model and nothing else: no
 * graphics object is made or touched, so a model can be read on any thread
 * and set up later on the one that draws.
 */
class MdlMdxReader : boost::noncopyable {
public:
    /**
     * @param memory when given, what the model is read into is held against
     *        it: each part of the model is added to it, at the size the file
     *        declares, before that part is allocated. A part the file is too
     *        short for is neither held nor allocated.
     */
    MdlMdxReader(IInputStream &mdl,
                 IInputStream &mdx,
                 MemoryReservation *memory = nullptr) :
        _mdl(BinaryReader(mdl)),
        _mdx(BinaryReader(mdx)),
        _memory(memory) {
    }

    /**
     * @throws MemoryBudgetExceededException when the memory given has no
     *         room for the model; what was read of it is let go
     * @throws EndOfStreamException when a file ends before what it declares
     */
    void load();

    std::shared_ptr<Model> model() const { return _model; }

private:
    struct ArrayDefinition {
        uint32_t offset {0};
        uint32_t count {0};
        uint32_t count2 {0};
    };

    /** What a model's node and an animation's alike begin with in the file. */
    struct NodeHeader {
        uint16_t flags {0};
        uint16_t number {0};
        uint16_t nameIndex {0};
        glm::vec3 position {0.0f};
        glm::quat orientation {1.0f, 0.0f, 0.0f, 0.0f};
        ArrayDefinition children;
        ArrayDefinition controllers;
        ArrayDefinition controllerData;
    };

    struct ControllerKey {
        uint32_t type {0};
        uint16_t numRows {0};
        uint16_t timeIndex {0};
        uint16_t dataIndex {0};
        uint8_t numColumns {0};
    };

    using MaterialMap = std::unordered_map<uint32_t, std::vector<uint32_t>>;

    BinaryReader _mdl;
    BinaryReader _mdx;
    MemoryReservation *_memory;

    bool _tsl {false};
    std::vector<std::string> _nodeNames;
    std::vector<std::shared_ptr<ModelNode>> _nodes; /**< nodes in depth-first order */
    std::shared_ptr<Model> _model;
    std::string _modelName;
    uint32_t _offAnimRoot {0};
    /** Tracks whose rows are of a width not known, which the model goes without. */
    int _numTracksLeftOut {0};

    /** Holds the bytes about to be allocated, where the reader was given something to hold them against. */
    void hold(std::uint64_t bytes) {
        if (_memory) {
            _memory->grow(bytes);
        }
    }

    ArrayDefinition readArrayDefinition();
    void ensureInModel(const ArrayDefinition &array, std::uint64_t elementBytes) const;
    void readNodeNames(const std::vector<uint32_t> &offsets);
    NodeHeader readNodeHeader(uint32_t offset);
    std::shared_ptr<ModelNode> readNodes(uint32_t offset, ModelNode *parent, bool animated);
    /** Adds the node at \p offset and all below it to \p tree. */
    void readAnimationNodes(uint32_t offset, AnimationTree &tree);
    std::vector<std::shared_ptr<Animation>> readAnimations(const std::vector<uint32_t> &offsets);
    std::unique_ptr<Animation> readAnimation(uint32_t offset);
    /** Reads a node's controllers and hands \p keep the type and the track of each. */
    template <class Keep>
    void readControllers(const NodeHeader &node, Keep keep);
    std::vector<uint32_t> readChildOffsets(const NodeHeader &node);

    std::shared_ptr<ModelNode::Reference> readReference();
    std::shared_ptr<ModelNode::Light> readLight();
    std::shared_ptr<ModelNode::Emitter> readEmitter();
    std::shared_ptr<ModelNode::TriangleMesh> readMesh(int flags);

    std::shared_ptr<ModelNode::AABBTree> readAABBTree(uint32_t offset);

    void prepareSkinMeshes();

    // Controllers

    static void readFloatController(const ControllerKey &key,
                                    const std::vector<float> &data,
                                    KeyframeTrack<float> &track);

    static void readVectorController(const ControllerKey &key,
                                     const std::vector<float> &data,
                                     KeyframeTrack<glm::vec3> &track);

    static void readQuaternionController(const ControllerKey &key,
                                         const std::vector<float> &data,
                                         KeyframeTrack<glm::quat> &track);

    // END Controllers
};

} // namespace graphics

} // namespace reone
