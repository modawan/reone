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

#include <cstring>
#include <limits>
#include <map>

#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/format/mdlmdxreader.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/system/binarywriter.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/memorybudget.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/system/stringbuilder.h"
#include "reone/system/threadutil.h"

#include "../../fixtures/graphics.h"
#include "../../fixtures/modelfiles.h"

using namespace reone;
using namespace reone::graphics;

TEST(MdlReader, should_load_mdl) {
    // given
    auto mdlBytes = StringBuilder()
                        // File Header (0)
                        .append("\x00\x00\x00\x00", 4) // unknown
                        .append("\x2e\x01\x00\x00", 4) // MDL size
                        .append("\x00\x00\x00\x00", 4) // MDX size
                        // Geometry Header (12)
                        .append("\x00\x00\x00\x00", 4)                                                                                    // model function pointer 1
                        .append("\x00\x00\x00\x00", 4)                                                                                    // model function pointer 2
                        .append("some_model\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 32) // model name
                        .append("\xd2\x00\x00\x00", 4)                                                                                    // offset to root node
                        .append("\x01\x00\x00\x00", 4)                                                                                    // number of nodes
                        .append('\x00', 6 * 4)                                                                                            // unknown
                        .append("\x00\x00\x00\x00", 4)                                                                                    // reference counter
                        .append("\x00\x00\x00\x00", 4)                                                                                    // model type
                        // Model Header (92)
                        .append("\x00", 1)                                                                                                                  // classification
                        .append("\x00", 1)                                                                                                                  // subclassification
                        .append("\x00", 1)                                                                                                                  // unknown
                        .append("\x00", 1)                                                                                                                  // affected by fog
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // number of child models
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // offset to animations
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // number of animations
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // number of animations
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // supermodel reference
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (X min)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Y min)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Z min)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (X max)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Y max)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Z max)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // radius
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // animation scale
                        .append("NULL\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 32) // supermodel name
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // offset to animation root node
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // unknown
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // MDX size
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // offset to MDX
                        .append("\xc4\x00\x00\x00", 4)                                                                                                      // offset to names
                        .append("\x01\x00\x00\x00", 4)                                                                                                      // number of names
                        .append("\x01\x00\x00\x00", 4)                                                                                                      // number of names
                        // Name Offsets (208)
                        .append("\xc8\x00\x00\x00", 4)
                        // Names (212)
                        .append("root_node\x00", 10)
                        // Root Node (222)
                        .append("\x00\x00", 2)         // flags
                        .append("\x00\x00", 2)         // node number
                        .append("\x00\x00", 2)         // name index
                        .append("\x00\x00", 2)         // padding
                        .append("\x00\x00\x00\x00", 4) // offset to root node
                        .append("\x00\x00\x00\x00", 4) // offset to parent node
                        .append("\x00\x00\x00\x00", 4) // position (X)
                        .append("\x00\x00\x00\x00", 4) // position (Y)
                        .append("\x00\x00\x00\x00", 4) // position (Z)
                        .append("\x00\x00\x00\x00", 4) // orientation (W)
                        .append("\x00\x00\x00\x00", 4) // orientation (X)
                        .append("\x00\x00\x00\x00", 4) // orientation (Y)
                        .append("\x00\x00\x00\x00", 4) // orientation (Z)
                        .append("\x00\x00\x00\x00", 4) // offset to children
                        .append("\x00\x00\x00\x00", 4) // number of children
                        .append("\x00\x00\x00\x00", 4) // number of children
                        .append("\x00\x00\x00\x00", 4) // offset to controller keys
                        .append("\x00\x00\x00\x00", 4) // number of controller keys
                        .append("\x00\x00\x00\x00", 4) // number of controller keys
                        .append("\x00\x00\x00\x00", 4) // offset to controller values
                        .append("\x00\x00\x00\x00", 4) // number of controller values
                        .append("\x00\x00\x00\x00", 4) // number of controller values
                        .string();
    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = StringBuilder().string();
    auto mdx = MemoryInputStream(mdxBytes);
    auto reader = MdlMdxReader(mdl, mdx);

    // when
    reader.load();

    // then
    auto model = reader.model();
    EXPECT_TRUE(static_cast<bool>(model));
    EXPECT_EQ(std::string("some_model"), model->name());
    auto rootNode = model->rootNode();
    EXPECT_EQ(std::string("root_node"), rootNode->name());
}

static void writeArrayDefinition(BinaryWriter &writer, uint32_t offset, uint32_t count) {
    writer.writeUint32(offset);
    writer.writeUint32(count);
    writer.writeUint32(count);
}

static void writeNodeHeader(BinaryWriter &writer, uint16_t flags, uint16_t number, uint32_t offChildren, uint32_t numChildren,
                            uint32_t offControllerKeys = 0, uint32_t numControllerKeys = 0,
                            uint32_t offControllerValues = 0, uint32_t numControllerValues = 0) {
    writer.writeUint16(flags);
    writer.writeUint16(number);
    writer.writeUint16(number);         // name index
    writer.write(2 + 4 + 4 + 3 * 4, 0); // padding, root and parent offsets, position
    writer.writeFloat(1.0f);            // orientation (W)
    writer.write(3 * 4, 0);             // orientation (X, Y, Z)
    writeArrayDefinition(writer, offChildren, numChildren);
    writeArrayDefinition(writer, offControllerKeys, numControllerKeys);
    writeArrayDefinition(writer, offControllerValues, numControllerValues);
}

TEST(MdlReader, should_keep_unkeyed_animation_parents_and_sample_child_tracks) {
    ByteBuffer mdlBytes;
    MemoryOutputStream stream(mdlBytes);
    BinaryWriter writer(stream);
    writer.write(12, 0); // offsets start after the file header
    auto geometryHeader = [&](std::string name, uint32_t root) {
        writer.write(8, 0);
        name.resize(32);
        writer.writeString(name);
        writer.writeUint32(root);
        writer.writeUint32(2);
        writer.write(32, 0);
    };

    geometryHeader("body", 213);
    writer.write(8, 0);
    writeArrayDefinition(writer, 377, 1); // animations
    writer.write(84, 0); // bounds, supermodel, animation root and MDX fields
    writeArrayDefinition(writer, 196, 2); // names
    writer.writeUint32(204);
    writer.writeUint32(209);
    writer.writeCString("root");
    writer.writeCString("arm");

    writeNodeHeader(writer, 1, 0, 293, 1);
    writer.writeUint32(297);
    writeNodeHeader(writer, 1, 1, 0, 0);

    writer.writeUint32(381);
    geometryHeader("wave", 517);
    writer.writeFloat(1.0f);
    writer.write(52, 0); // transition, root name, events, padding
    writeNodeHeader(writer, 1, 0, 597, 1);
    writer.writeUint32(601);
    writeNodeHeader(writer, 1, 1, 0, 0, 681, 1, 697, 8);
    writer.writeUint32(ControllerTypes::position);
    writer.writeUint16(0);
    writer.writeUint16(2); // keys
    writer.writeUint16(0); // time index
    writer.writeUint16(2); // value index
    writer.writeByte(3);
    writer.write(3, 0);
    for (float value : {0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 2.0f, 4.0f, 6.0f}) {
        writer.writeFloat(value);
    }

    ByteBuffer mdxBytes;
    MemoryInputStream mdl(mdlBytes);
    MemoryInputStream mdx(mdxBytes);
    MdlMdxReader reader(mdl, mdx);
    reader.load();

    auto clip = reader.model()->getAnimation("wave");
    ASSERT_TRUE(clip);
    ASSERT_TRUE(clip->rootNode());
    ASSERT_EQ(1u, clip->rootNode()->children().size());
    auto arm = clip->getNodeByNumber(1);
    ASSERT_TRUE(arm);
    EXPECT_EQ(arm, clip->rootNode()->children().front());
    EXPECT_EQ(arm, clip->getNodeByName("arm"));
    glm::vec3 position;
    EXPECT_FALSE(clip->rootNode()->positionAtTime(0.5f, position));
    ASSERT_TRUE(reader.model()->getNodeByNumber(1));
    EXPECT_FALSE(reader.model()->getNodeByNumber(1)->positionAtTime(0.5f, position));
    ASSERT_TRUE(arm->positionAtTime(0.5f, position));
    EXPECT_EQ(glm::vec3(1.0f, 2.0f, 3.0f), position);
}

TEST(MdlReader, should_map_only_skin_bone_map_entries_that_are_bones) {
    // given
    // Offsets in the MDL are relative to the end of the 12-byte file header.
    ByteBuffer mdlBytes;
    MemoryOutputStream mdlStream(mdlBytes);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string("skinned_model").append(32 - 13, '\0'));
    writer.writeUint32(214);        // offset to root node
    writer.writeUint32(2);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);             // classification, fog, number of child models
    writeArrayDefinition(writer, 0, 0); // animations
    writer.write(4 + 6 * 4 + 4 + 4, 0); // supermodel reference, bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(32 - 4, '\0'));
    writer.write(4 * 4, 0);               // animation root, unknown, MDX size, MDX offset
    writeArrayDefinition(writer, 196, 2); // names
    // Name Offsets (196)
    writer.writeUint32(204);
    writer.writeUint32(209);
    // Names (204)
    writer.writeCString("root");
    writer.writeCString("skin");
    // Root Node (214)
    writeNodeHeader(writer, 0x1, 0, 294, 1);
    // Root Node Children (294)
    writer.writeUint32(298);
    // Skin Node (298)
    writeNodeHeader(writer, 0x61, 1, 0, 0);
    // Mesh Header (378)
    writer.write(2 * 4, 0);                     // mesh function pointers
    writeArrayDefinition(writer, 0, 0);         // faces
    writer.write(6 * 4 + 4 + 3 * 3 * 4 + 4, 0); // bounding box, radius, average, diffuse, ambient, transparency
    writer.write(32 + 32 + 12 + 12, 0);         // textures
    writeArrayDefinition(writer, 0, 0);         // indices count
    writeArrayDefinition(writer, 0, 0);         // indices offset
    writeArrayDefinition(writer, 0, 0);         // inverted counter
    writer.write(3 * 4 + 8 + 5 * 4, 0);         // unknown, UV animation
    writer.writeUint32(12);                     // MDX vertex size
    writer.writeUint32(0);                      // MDX data flags
    writer.writeInt32(0);                       // MDX offset to vertices
    for (int i = 0; i < 7; ++i) {
        writer.writeInt32(-1); // MDX offsets to normals, colors, texture coordinates and tangent space
    }
    writer.write(3 * 4 + 2 + 2 + 6 + 2 + 4 + 4 + 4 + 4, 0); // unknown, vertex and texture counts, flags, area, MDX and vertex offsets
    // Skin Header (710)
    writer.write(3 * 4 + 4 + 4, 0);       // unknown, MDX offsets to bone weights and indices
    writer.writeUint32(810);              // offset to bone map
    writer.writeUint32(2);                // number of bones
    writeArrayDefinition(writer, 818, 2); // bone orientations
    writeArrayDefinition(writer, 850, 2); // bone positions
    writer.write(3 * 4 + 16 * 2 + 4, 0);  // unknown, bone node serials, padding
    // Bone Map (810): the root is not a bone, the skin node is bone 0.
    writer.writeFloat(-1.0f);
    writer.writeFloat(0.0f);
    // Bone Orientations (818)
    for (int i = 0; i < 2; ++i) {
        writer.writeFloat(1.0f);
        writer.write(3 * 4, 0);
    }
    // Bone Positions (850)
    writer.write(2 * 3 * 4, 0);

    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    auto reader = MdlMdxReader(mdl, mdx);

    // when
    reader.load();

    // then
    auto model = reader.model();
    auto skinNode = model->getNodeByName("skin");
    ASSERT_TRUE(static_cast<bool>(skinNode));
    const auto &skin = *skinNode->mesh()->skin;
    EXPECT_EQ((std::vector<uint32_t> {1}), skin.boneSerial);
    EXPECT_EQ((std::vector<uint16_t> {1}), skin.boneNodeNumber);
}

namespace {

/**
 * An MDL of a root node and one Fountain emitter with the given blend, at
 * render order 3, looping, point to point along a straight line.
 */
ByteBuffer emitterModelBytes(const std::string &blend) {
    // Offsets in the MDL are relative to the end of the 12-byte file header.
    ByteBuffer mdlBytes;
    MemoryOutputStream mdlStream(mdlBytes);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string("emitter_model").append(32 - 13, '\0'));
    writer.writeUint32(217);        // offset to root node
    writer.writeUint32(2);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);             // classification, fog, number of child models
    writeArrayDefinition(writer, 0, 0); // animations
    writer.write(4 + 6 * 4 + 4 + 4, 0); // supermodel reference, bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(32 - 4, '\0'));
    writer.write(4 * 4, 0);               // animation root, unknown, MDX size, MDX offset
    writeArrayDefinition(writer, 196, 2); // names
    // Name Offsets (196)
    writer.writeUint32(204);
    writer.writeUint32(209);
    // Names (204)
    writer.writeCString("root");
    writer.writeCString("emitter");
    // Root Node (217)
    writeNodeHeader(writer, 0x1, 0, 297, 1);
    // Root Node Children (297)
    writer.writeUint32(301);
    // Emitter Node (301)
    writeNodeHeader(writer, 0x5, 1, 0, 0);
    // Emitter Header (381)
    writer.write(3 * 4 + 4 + 4, 0); // dead space, blast radius and length, branch count, control point smoothing
    writer.writeUint32(1);          // grid X
    writer.writeUint32(1);          // grid Y
    writer.write(4, 0);             // unknown
    writer.writeString(std::string("Fountain").append(32 - 8, '\0'));
    writer.writeString(std::string("Normal").append(32 - 6, '\0'));
    writer.writeString(std::string(blend).append(32 - blend.size(), '\0'));
    writer.writeString(std::string("fx_smoke").append(32 - 8, '\0'));
    writer.write(16, 0);                                          // chunk name
    writer.writeUint32(0);                                        // two-sided
    writer.writeUint32(1);                                        // loop
    writer.writeUint16(3);                                        // render order
    writer.writeByte(1);                                          // frame blending
    writer.writeString(std::string("NULL").append(32 - 4, '\0')); // depth texture
    writer.write(1, 0);                                           // unknown
    writer.writeUint32(1);                                        // flags: point to point, along a straight line

    return mdlBytes;
}

std::shared_ptr<ModelNode::Emitter> readEmitter(const std::string &blend) {
    auto mdlBytes = emitterModelBytes(blend);
    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    auto reader = MdlMdxReader(mdl, mdx);
    reader.load();
    auto emitterNode = reader.model()->getNodeByName("emitter");
    return emitterNode ? emitterNode->emitter() : nullptr;
}

} // namespace

TEST(MdlReader, should_read_emitter_header_at_its_field_widths) {
    // when
    auto emitter = readEmitter("Normal");

    // then
    ASSERT_TRUE(emitter);
    EXPECT_EQ(3, emitter->renderOrder);
    EXPECT_TRUE(emitter->loop);
    EXPECT_TRUE(emitter->p2p);
    EXPECT_FALSE(emitter->p2pBezier);
}

TEST(MdlReader, should_read_emitter_blend_with_or_without_the_hyphen_in_any_case) {
    const std::vector<std::pair<std::string, ModelNode::Emitter::BlendMode>> blends {
        {"Normal", ModelNode::Emitter::BlendMode::Normal},
        {"Punch-Through", ModelNode::Emitter::BlendMode::PunchThrough},
        {"PunchThrough", ModelNode::Emitter::BlendMode::PunchThrough},
        {"punchthrough", ModelNode::Emitter::BlendMode::PunchThrough},
        {"Lighten", ModelNode::Emitter::BlendMode::Lighten},
        {"Unknown", ModelNode::Emitter::BlendMode::Invalid}};
    for (const auto &[name, blendMode] : blends) {
        SCOPED_TRACE(name);

        auto emitter = readEmitter(name);

        ASSERT_TRUE(emitter);
        EXPECT_EQ(blendMode, emitter->blendMode);
    }
}

TEST(MdlReader, should_read_compressed_orientation_keys) {
    // given
    // Offsets in the MDL are relative to the end of the 12-byte file header.
    ByteBuffer mdlBytes;
    MemoryOutputStream mdlStream(mdlBytes);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string("turning_model").append(32 - 13, '\0'));
    writer.writeUint32(205);        // offset to root node
    writer.writeUint32(1);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);             // classification, fog, number of child models
    writeArrayDefinition(writer, 0, 0); // animations
    writer.write(4 + 6 * 4 + 4 + 4, 0); // supermodel reference, bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(32 - 4, '\0'));
    writer.write(4 * 4, 0);               // animation root, unknown, MDX size, MDX offset
    writeArrayDefinition(writer, 196, 1); // names
    // Name Offsets (196)
    writer.writeUint32(200);
    // Names (200)
    writer.writeCString("root");
    // Root Node (205)
    writeNodeHeader(writer, 0x1, 0, 0, 0, 285, 1, 301, 4);
    // Controller Keys (285)
    writer.writeUint32(ControllerTypes::orientation);
    writer.writeUint16(0); // unknown
    writer.writeUint16(2); // number of rows
    writer.writeUint16(0); // time index
    writer.writeUint16(2); // data index
    writer.writeByte(2);   // number of columns, where 2 marks packed orientations
    writer.write(3, 0);    // padding
    // Controller Values (301)
    writer.writeFloat(0.0f);
    writer.writeFloat(1.0f);
    // A packed orientation keeps x and y in 11 bits each and z in the top 10.
    // Each decodes as 1 - field / 1023, or 1 - field / 511 for z.
    writer.writeUint32(0 | (1023 << 11) | (511 << 22));   // x = 1, y = 0, z = 0
    writer.writeUint32(512 | (1534 << 11) | (383 << 22)); // x = 0.5, y = -0.5, z = 0.25

    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    auto reader = MdlMdxReader(mdl, mdx);

    // when
    reader.load();

    // then
    const auto &keyframes = reader.model()->rootNode()->quaternionTracks().at(ControllerTypes::orientation).keyframes();
    ASSERT_EQ(2ll, keyframes.size());
    // The format leaves w out, and the reader takes its negative root. Packing
    // rounds each field to within one step of its 10 or 11 bits.
    const float tolerance = 0.002f;
    EXPECT_EQ(0.0f, keyframes[0].time);
    EXPECT_NEAR(0.0f, keyframes[0].value.w, tolerance);
    EXPECT_NEAR(1.0f, keyframes[0].value.x, tolerance);
    EXPECT_NEAR(0.0f, keyframes[0].value.y, tolerance);
    EXPECT_NEAR(0.0f, keyframes[0].value.z, tolerance);
    EXPECT_EQ(1.0f, keyframes[1].time);
    EXPECT_NEAR(-0.6614f, keyframes[1].value.w, tolerance); // -sqrt(1 - x^2 - y^2 - z^2)
    EXPECT_NEAR(0.5f, keyframes[1].value.x, tolerance);
    EXPECT_NEAR(-0.5f, keyframes[1].value.y, tolerance);
    EXPECT_NEAR(0.25f, keyframes[1].value.z, tolerance);
}

namespace {

// A fake driver that counts vertex attributes given a negative stride, which
// GL refuses.
struct VertexSetupGL {
    static int negativeStrides;

    decltype(glad_glGenBuffers) genBuffers {glad_glGenBuffers};
    decltype(glad_glGenVertexArrays) genVertexArrays {glad_glGenVertexArrays};
    decltype(glad_glBindVertexArray) bindVertexArray {glad_glBindVertexArray};
    decltype(glad_glBindBuffer) bindBuffer {glad_glBindBuffer};
    decltype(glad_glBufferData) bufferData {glad_glBufferData};
    decltype(glad_glEnableVertexAttribArray) enableAttribute {glad_glEnableVertexAttribArray};
    decltype(glad_glVertexAttribPointer) attributePointer {glad_glVertexAttribPointer};
    decltype(glad_glDeleteVertexArrays) deleteVertexArrays {glad_glDeleteVertexArrays};
    decltype(glad_glDeleteBuffers) deleteBuffers {glad_glDeleteBuffers};

    VertexSetupGL() {
        negativeStrides = 0;
        glad_glGenBuffers = [](GLsizei, GLuint *names) { *names = 1; };
        glad_glGenVertexArrays = [](GLsizei, GLuint *names) { *names = 1; };
        glad_glBindVertexArray = [](GLuint) {};
        glad_glBindBuffer = [](GLenum, GLuint) {};
        glad_glBufferData = [](GLenum, GLsizeiptr, const void *, GLenum) {};
        glad_glEnableVertexAttribArray = [](GLuint) {};
        glad_glVertexAttribPointer = [](GLuint, GLint, GLenum, GLboolean, GLsizei stride, const void *) {
            if (stride < 0) {
                ++negativeStrides;
            }
        };
        glad_glDeleteVertexArrays = [](GLsizei, const GLuint *) {};
        glad_glDeleteBuffers = [](GLsizei, const GLuint *) {};
    }

    ~VertexSetupGL() {
        glad_glGenBuffers = genBuffers;
        glad_glGenVertexArrays = genVertexArrays;
        glad_glBindVertexArray = bindVertexArray;
        glad_glBindBuffer = bindBuffer;
        glad_glBufferData = bufferData;
        glad_glEnableVertexAttribArray = enableAttribute;
        glad_glVertexAttribPointer = attributePointer;
        glad_glDeleteVertexArrays = deleteVertexArrays;
        glad_glDeleteBuffers = deleteBuffers;
    }
};

int VertexSetupGL::negativeStrides = 0;

} // namespace

// Some room models have a mesh with no vertices or faces, which gives its MDX
// vertex size and every MDX offset as -1.
TEST(MdlReader, should_set_up_a_mesh_with_no_vertices_without_a_negative_stride) {
    // given
    VertexSetupGL gl;
    markMainThread(); // GL objects are made on the main thread
    ByteBuffer mdlBytes;
    MemoryOutputStream mdlStream(mdlBytes);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string("room_model").append(32 - 10, '\0'));
    writer.writeUint32(214);        // offset to root node
    writer.writeUint32(2);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);             // classification, fog, number of child models
    writeArrayDefinition(writer, 0, 0); // animations
    writer.write(4 + 6 * 4 + 4 + 4, 0); // supermodel reference, bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(32 - 4, '\0'));
    writer.write(4 * 4, 0);               // animation root, unknown, MDX size, MDX offset
    writeArrayDefinition(writer, 196, 2); // names
    // Name Offsets (196)
    writer.writeUint32(204);
    writer.writeUint32(209);
    // Names (204)
    writer.writeCString("root");
    writer.writeCString("mesh");
    // Root Node (214)
    writeNodeHeader(writer, 0x1, 0, 294, 1);
    // Root Node Children (294)
    writer.writeUint32(298);
    // Mesh Node (298)
    writeNodeHeader(writer, 0x21, 1, 0, 0);
    // Mesh Header (378)
    writer.write(2 * 4, 0);                     // mesh function pointers
    writeArrayDefinition(writer, 0, 0);         // faces
    writer.write(6 * 4 + 4 + 3 * 3 * 4 + 4, 0); // bounding box, radius, average, diffuse, ambient, transparency
    writer.write(32 + 32 + 12 + 12, 0);         // textures
    writeArrayDefinition(writer, 0, 0);         // indices count
    writeArrayDefinition(writer, 0, 0);         // indices offset
    writeArrayDefinition(writer, 0, 0);         // inverted counter
    writer.write(3 * 4 + 8 + 5 * 4, 0);         // unknown, UV animation
    writer.writeInt32(-1);                      // MDX vertex size
    writer.writeUint32(0);                      // MDX data flags
    for (int i = 0; i < 8; ++i) {
        writer.writeInt32(-1); // MDX offsets to vertices, normals, colors, texture coordinates and tangent space
    }
    writer.write(3 * 4 + 2 + 2 + 6 + 2 + 4 + 4 + 4 + 4, 0); // unknown, vertex and texture counts, flags, area, MDX and vertex offsets

    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    auto reader = MdlMdxReader(mdl, mdx);
    reader.load();
    auto model = reader.model();
    auto meshNode = model->getNodeByName("mesh");
    ASSERT_TRUE(static_cast<bool>(meshNode));

    // when
    meshNode->mesh()->mesh->init();

    // then
    EXPECT_EQ(0, VertexSetupGL::negativeStrides);
}

// The model's root holds 4096 controller values, which are read as floats
// and made into keyframes.
TEST(MdlReader, should_hold_what_a_model_is_read_into_and_give_up_when_there_is_no_room) {
    auto files = test::modelFiles("room", "NULL", 4096);

    MemoryReservation held(std::make_shared<MemoryBudget>(1024 * 1024));
    {
        auto mdl = MemoryInputStream(files.mdl);
        auto mdx = MemoryInputStream(files.mdx);
        auto reader = MdlMdxReader(mdl, mdx, &held);
        reader.load();
        EXPECT_TRUE(reader.model());
    }
    EXPECT_GE(held.bytes(), 4096 * sizeof(float));

    auto tight = std::make_shared<MemoryBudget>(held.bytes() - 1);
    MemoryReservation refused(tight);
    auto mdl = MemoryInputStream(files.mdl);
    auto mdx = MemoryInputStream(files.mdx);
    auto reader = MdlMdxReader(mdl, mdx, &refused);

    EXPECT_THROW(reader.load(), MemoryBudgetExceededException);
    EXPECT_FALSE(reader.model());
    EXPECT_LE(tight->reserved(), tight->limit());
}

namespace {

// Where the files of a model with one mesh keep a count, and what it counts.
enum class Counted {
    Names,
    Animations,
    Children,
    Controllers,
    ControllerValues,
    Faces,
    VertexBytes
};

class MdlReaderMalformed : public testing::TestWithParam<std::tuple<Counted, uint32_t>> {};

} // namespace

// A file that is too short for what it declares is given up before memory is
// held or made for it: above what an int counts to, and where the bytes pass
// what 32 bits count to, as below.
TEST_P(MdlReaderMalformed, should_hold_nothing_for_more_than_the_file_has) {
    auto files = test::modelFiles("room", "NULL", 16, 64);
    const auto offsetAt = [&files](size_t at) {
        uint32_t offset;
        std::memcpy(&offset, &files.mdl[at], sizeof(offset));
        return 12 + size_t {offset};
    };
    const size_t root = offsetAt(52);
    const size_t mesh = offsetAt(root + 80);
    const std::map<Counted, size_t> counts {
        {Counted::Names, 200},
        {Counted::Animations, 104},
        {Counted::Children, root + 48},
        {Counted::Controllers, root + 60},
        {Counted::ControllerValues, root + 72},
        {Counted::Faces, mesh + 92},
        {Counted::VertexBytes, mesh + 332}};
    const auto [counted, count] = GetParam();
    std::memcpy(&files.mdl[counts.at(counted)], &count, sizeof(count));
    auto budget = std::make_shared<MemoryBudget>(std::numeric_limits<std::uint64_t>::max());
    MemoryReservation held(budget);
    auto mdl = MemoryInputStream(files.mdl);
    auto mdx = MemoryInputStream(files.mdx);
    auto reader = MdlMdxReader(mdl, mdx, &held);

    EXPECT_THROW(reader.load(), EndOfStreamException);
    EXPECT_FALSE(reader.model());
    EXPECT_LT(budget->takePeak(), 16u * 1024) << "the parts before it";
}

INSTANTIATE_TEST_SUITE_P(
    Counts,
    MdlReaderMalformed,
    testing::Combine(
        testing::Values(Counted::Names, Counted::Animations, Counted::Children, Counted::Controllers, Counted::ControllerValues, Counted::Faces, Counted::VertexBytes),
        testing::Values(4000000u, 0x20000000u, 0xf3400000u)));
