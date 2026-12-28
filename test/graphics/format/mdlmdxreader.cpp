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

#include <bit>
#include <cstring>
#include <limits>
#include <map>

#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/format/mdlmdxreader.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/memorybudget.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"
#include "reone/system/threadutil.h"

#include "../../fixtures/gl.h"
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

namespace {

constexpr uint8_t kCurved = 16; // the flag of a controller whose rows carry handles

std::shared_ptr<Model> readModel(test::ModelFiles files, MemoryReservation *memory = nullptr) {
    MemoryInputStream mdl(files.mdl);
    MemoryInputStream mdx(files.mdx);
    MdlMdxReader reader(mdl, mdx, memory);
    reader.load();
    return reader.model();
}

/** The numbers of a node and of those below it, in brackets after it. */
std::string outline(const Animation &clip, uint32_t index = 0) {
    const auto &nodes = clip.tree().nodes();
    std::string result = std::to_string(nodes[index].number);
    const uint32_t end = index + nodes[index].branchSize;
    for (uint32_t child = index + 1; child < end; child += nodes[child].branchSize) {
        result += (child == index + 1 ? "(" : " ") + outline(clip, child);
    }
    return nodes[index].branchSize > 1 ? result + ")" : result;
}

/** What a clip gives a node at a time, or none where it keys no such value. */
template <class Value>
std::optional<Value> valueAt(const Animation &clip, uint16_t number, ControllerType controller, float time) {
    const auto &tree = clip.tree();
    const auto node = std::ranges::find(tree.nodes(), number, &AnimationTree::Node::number);
    const auto *track = tree.findTrack<Value>(*node, controller);
    Value value;
    return track && tree.valueAtTime(*track, time, value) ? std::make_optional(value) : std::nullopt;
}

} // namespace

TEST(MdlReader, should_keep_unkeyed_animation_parents_and_sample_child_tracks) {
    const test::FileNode arm {1, {{ControllerTypes::position, 3, 2, {0.0f, 1.0f, /* */ 0.0f, 0.0f, 0.0f, /* */ 2.0f, 4.0f, 6.0f}}}, {}};
    const auto model = readModel(test::modelFiles("body", test::FileNode {0, {}, {{1, {}, {}}}}, {{"wave", {0, {}, {arm}}}}));

    const auto clip = model->getAnimation("wave");
    ASSERT_TRUE(clip);
    const auto &tree = clip->tree();
    ASSERT_EQ(2u, tree.nodes().size());
    ASSERT_EQ(1u, tree.findChild(0, 1));
    EXPECT_FALSE(valueAt<glm::vec3>(*clip, 0, ControllerTypes::position, 0.5f));
    EXPECT_EQ(glm::vec3(1.0f, 2.0f, 3.0f), valueAt<glm::vec3>(*clip, 1, ControllerTypes::position, 0.5f));
    glm::vec3 position;
    ASSERT_TRUE(model->getNodeByNumber(1));
    EXPECT_FALSE(model->getNodeByNumber(1)->vectorValueAtTime(ControllerTypes::position, 0.5f, position));
}

// Two clips of one model: each keeps its own nodes, nested as the file has
// them, and each node its own tracks, whatever the nodes around it key.
TEST(MdlReader, should_read_each_clip_with_its_own_nodes_and_tracks) {
    // The values are arbitrary and all differ, so that no track passes for
    // another.
    // A place takes three numbers, so one that has a single number is none.
    const test::FileNode finger {3,
                                 {{ControllerTypes::position, 1, 1, {0.0f, /* */ 1.0f}},
                                  {ControllerTypes::orientation, 4, 2, {0.0f, 1.0f, /* */ 0.0f, 0.0f, 0.0f, 1.0f, /* */ 1.0f, 0.0f, 0.0f, 0.0f}}},
                                 {}};
    const test::FileNode hand {2, {}, {finger}};
    const test::FileNode arm {1, {{ControllerTypes::position, 3, 2, {0.0f, 1.0f, /* */ 0.0f, 2.0f, 4.0f, /* */ 2.0f, 4.0f, 8.0f}}}, {hand}};
    const test::FileNode leg {4,
                              {{ControllerTypes::alpha, 1, 3, {0.0f, 0.5f, 1.0f, /* */ 1.0f, 0.25f, 0.75f}},
                               {ControllerTypes::selfIllumColor, 3 | kCurved, 1, {0.0f, /* */ 0.1f, 0.2f, 0.3f, 6.0f, 6.0f, 6.0f, 6.0f, 6.0f, 6.0f}},
                               {ControllerTypes::position, 3 | kCurved, 2, {0.0f, 1.0f, /* */ 0.0f, 0.0f, 0.0f, 9.0f, 9.0f, 9.0f, 0.0f, 4.0f, 0.0f, /* */ 8.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f, 9.0f, 9.0f, 9.0f}}},
                              {}};
    const test::FileNode otherLeg {4, {{ControllerTypes::position, 3, 1, {0.0f, /* */ 5.0f, 6.0f, 7.0f}}}, {}};
    const test::FileNode bare {0, {}, {{1, {}, {{2, {}, {{3, {}, {}}}}}}, {4, {}, {}}}};
    const auto model = readModel(test::modelFiles("body", bare, {{"wave", {0, {}, {arm, leg}}}, {"kick", {0, {}, {otherLeg}}}}));
    const auto wave = model->getAnimation("wave");
    const auto kick = model->getAnimation("kick");
    ASSERT_TRUE(wave);
    ASSERT_TRUE(kick);

    EXPECT_EQ("0(1(2(3)) 4)", outline(*wave));
    EXPECT_EQ("0(4)", outline(*kick));

    EXPECT_EQ(glm::vec3(1.0f, 3.0f, 6.0f), valueAt<glm::vec3>(*wave, 1, ControllerTypes::position, 0.5f));
    EXPECT_FALSE(valueAt<glm::quat>(*wave, 1, ControllerTypes::orientation, 0.5f));
    EXPECT_FALSE(valueAt<glm::vec3>(*wave, 2, ControllerTypes::position, 0.5f));
    EXPECT_FALSE(valueAt<glm::vec3>(*wave, 3, ControllerTypes::position, 0.5f));
    const auto turn = valueAt<glm::quat>(*wave, 3, ControllerTypes::orientation, 0.5f);
    ASSERT_TRUE(turn);
    EXPECT_NEAR(std::sqrt(0.5f), turn->x, 1e-5f); // half way from no turn to half a turn about x
    EXPECT_NEAR(std::sqrt(0.5f), turn->w, 1e-5f);

    EXPECT_EQ(0.625f, valueAt<float>(*wave, 4, ControllerTypes::alpha, 0.25f));
    // Half way along the curve from (0, 0, 0) to (8, 0, 0), three eighths of
    // the way to each handle: the first key's outgoing and the last one's
    // incoming.
    EXPECT_EQ(glm::vec3(4.0f, 1.5f, 1.5f), valueAt<glm::vec3>(*wave, 4, ControllerTypes::position, 0.5f));

    EXPECT_EQ(glm::vec3(5.0f, 6.0f, 7.0f), valueAt<glm::vec3>(*kick, 4, ControllerTypes::position, 0.5f));
    EXPECT_FALSE(valueAt<float>(*kick, 4, ControllerTypes::alpha, 0.5f));
}

TEST(MdlReader, should_map_only_skin_bone_map_entries_that_are_bones) {
    // given
    const auto writeSkin = [](test::ModelFileWriter &file) {
        file.writeMesh(0);
        auto &mdl = file.mdl();
        // The skin header takes 100 bytes, and its arrays follow it.
        const uint32_t boneMap = file.offset() + 100;
        const uint32_t orientations = boneMap + 2 * 4;
        const uint32_t positions = orientations + 2 * 4 * 4;
        mdl.write(3 * 4 + 4 + 4, 0); // unknown, MDX offsets to bone weights and indices
        mdl.writeUint32(boneMap);
        mdl.writeUint32(2); // number of bones
        file.writeArrayDefinition(orientations, 2);
        file.writeArrayDefinition(positions, 2);
        mdl.write(3 * 4 + 16 * 2 + 4, 0); // unknown, bone node serials, padding
        // The root is not a bone, the skin node is bone 0.
        mdl.writeFloat(-1.0f);
        mdl.writeFloat(0.0f);
        for (int i = 0; i < 2; ++i) {
            mdl.writeFloat(1.0f); // bone orientation (W)
            mdl.write(3 * 4, 0);  // bone orientation (X, Y, Z)
        }
        mdl.write(2 * 3 * 4, 0); // bone positions
    };
    const test::FileNode skinned {.number = 1,
                                  .name = "skin",
                                  .flags = MdlNodeFlags::dummy | MdlNodeFlags::mesh | MdlNodeFlags::skin,
                                  .writeKind = writeSkin};

    // when
    const auto model = readModel(test::modelFiles("skinned_model", test::FileNode {0, {}, {skinned}}));

    // then
    auto skinNode = model->getNodeByName("skin");
    ASSERT_TRUE(static_cast<bool>(skinNode));
    const auto &skin = *skinNode->mesh()->skin;
    EXPECT_EQ((std::vector<uint32_t> {1}), skin.boneSerial);
    EXPECT_EQ(1u, skinNode->index());
}

namespace {

/**
 * Reads a Fountain emitter with the given blend, at render order 3, looping,
 * point to point along a straight line.
 */
std::shared_ptr<ModelNode::Emitter> readEmitter(const std::string &blend) {
    const auto writeEmitter = [&blend](test::ModelFileWriter &file) {
        auto &mdl = file.mdl();
        mdl.write(3 * 4 + 4 + 4, 0); // dead space, blast radius and length, branch count, control point smoothing
        mdl.writeUint32(1);          // grid X
        mdl.writeUint32(1);          // grid Y
        mdl.write(4, 0);             // unknown
        file.writeText("Fountain", 32);
        file.writeText("Normal", 32);
        file.writeText(blend, 32);
        file.writeText("fx_smoke", 32);
        mdl.write(16, 0);           // chunk name
        mdl.writeUint32(0);         // two-sided
        mdl.writeUint32(1);         // loop
        mdl.writeUint16(3);         // render order
        mdl.writeByte(1);           // frame blending
        file.writeText("NULL", 32); // depth texture
        mdl.write(1, 0);            // unknown
        mdl.writeUint32(1);         // flags: point to point, along a straight line
    };
    const test::FileNode emitter {.number = 1,
                                  .name = "emitter",
                                  .flags = MdlNodeFlags::dummy | MdlNodeFlags::emitter,
                                  .writeKind = writeEmitter};
    const auto model = readModel(test::modelFiles("emitter_model", test::FileNode {0, {}, {emitter}}));
    const auto emitterNode = model->getNodeByName("emitter");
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
    // A packed orientation keeps x and y in 11 bits each and z in the top 10.
    // Each decodes as 1 - field / 1023, or 1 - field / 511 for z.
    const float first = std::bit_cast<float>(uint32_t {0 | (1023 << 11) | (511u << 22)});    // x = 1, y = 0, z = 0
    const float second = std::bit_cast<float>(uint32_t {512 | (1534 << 11) | (383u << 22)}); // x = 0.5, y = -0.5, z = 0.25
    // Two columns mark packed orientations.
    const test::FileNode root {0, {{ControllerTypes::orientation, 2, 2, {0.0f, 1.0f, /* */ first, second}}}, {}};

    // when
    const auto model = readModel(test::modelFiles("turning_model", root));

    // then
    const auto &keyframes = model->rootNode()->quaternionTracks().at(ControllerTypes::orientation).keyframes();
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

// Some room models have a mesh with no vertices or faces, which gives its MDX
// vertex size and every MDX offset as -1.
TEST(MdlReader, should_set_up_a_mesh_with_no_vertices_without_a_negative_stride) {
    // given
    VertexSetupGL gl;
    markMainThread(); // GL objects are made on the main thread
    const test::FileNode empty {.number = 1,
                                .name = "mesh",
                                .flags = MdlNodeFlags::dummy | MdlNodeFlags::mesh,
                                .writeKind = [](test::ModelFileWriter &file) { file.writeEmptyMesh(); }};
    const auto model = readModel(test::modelFiles("room_model", test::FileNode {0, {}, {empty}}));
    const auto meshNode = model->getNodeByName("mesh");
    ASSERT_TRUE(static_cast<bool>(meshNode));

    // when
    meshNode->mesh()->mesh->init();

    // then
    EXPECT_TRUE(std::ranges::all_of(gl.attributes, [](const auto &attribute) { return attribute.stride >= 0; }));
}

TEST(MdlReader, should_not_draw_a_mesh_without_faces) {
    const test::FileNode mesh {.number = 1,
                               .name = "mesh",
                               .flags = MdlNodeFlags::dummy | MdlNodeFlags::mesh,
                               .writeKind = [](test::ModelFileWriter &file) { file.writeMesh(3); }};

    const auto model = readModel(test::modelFiles("room_model", test::FileNode {0, {}, {mesh}}));

    EXPECT_FALSE(model->getNodeByName("mesh")->mesh()->render);
}

// The model's root holds 4096 controller values, which are read as floats
// and made into keyframes.
TEST(MdlReader, should_hold_what_a_model_is_read_into_and_give_up_when_there_is_no_room) {
    auto files = test::modelFiles("room", "NULL", 4096);

    MemoryReservation held(std::make_shared<MemoryBudget>(1024 * 1024));
    EXPECT_TRUE(readModel(files, &held));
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

TEST(MdlReader, should_hold_the_keys_of_an_animation_too) {
    constexpr uint16_t kKeys = 1000; // enough to outweigh the rest of the model
    const auto measure = [](const std::vector<test::FileTrack> &tracks) {
        auto budget = std::make_shared<MemoryBudget>(1024 * 1024);
        MemoryReservation reservation(budget);
        EXPECT_TRUE(readModel(test::modelFiles("body", test::FileNode {}, {{"wave", {0, tracks, {}}}}), &reservation));
        return std::pair(reservation.bytes(), budget->takePeak());
    };
    const auto bare = measure({}).first;

    // A key of a curved place is a time, a place and two handles.
    constexpr size_t kCurvedKey = 1 + 3 * 3;
    const auto curved = measure({{ControllerTypes::position, 3 | kCurved, kKeys, std::vector<float>(kKeys * kCurvedKey)}}).first - bare;
    EXPECT_GE(curved, kKeys * kCurvedKey * sizeof(float));
    // What reading them took for a while is given back.
    EXPECT_LT(curved, 2 * kKeys * kCurvedKey * sizeof(float));

    // Meanwhile an array that grows is there three times over.
    const auto turns = measure({{ControllerTypes::orientation, 2, kKeys, std::vector<float>(kKeys * 2)}}).second;
    EXPECT_GE(turns, 3 * kKeys * (sizeof(float) + sizeof(glm::quat)));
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
    const size_t mesh = offsetAt(offsetAt(root + 44)); // the first of its children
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
