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

#include <gtest/gtest.h>

#include "reone/resource/format/gffreader.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/system/binarywriter.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"

#include "../../checkutil.h"

using namespace reone;
using namespace reone::resource;

// A GFF whose structs have one field each, which holds the structs numbered,
// as a struct or as a list, or a number for a struct that holds none.
static std::string nestedGff(Gff::FieldType type, const std::vector<std::vector<uint32_t>> &held) {
    const auto count = static_cast<uint32_t>(held.size());
    const uint32_t labels = 56 + 24 * count;
    std::vector<uint32_t> words {
        56, count, 56 + 12 * count, count, labels, 1, labels + 16, 0, labels + 16, 0, labels + 16, 0};
    for (uint32_t i = 0; i < count; ++i) {
        words.insert(words.end(), {0, i, 1});
    }
    std::vector<uint32_t> lists;
    for (const auto &structs : held) {
        const bool list = type == Gff::FieldType::List;
        const auto fieldType = structs.empty() ? Gff::FieldType::Byte : type;
        const auto offset = static_cast<uint32_t>(4 * lists.size());
        words.insert(words.end(), {static_cast<uint32_t>(fieldType), 0, structs.empty() ? 0 : list ? offset : structs[0]});
        lists.push_back(static_cast<uint32_t>(structs.size()));
        lists.insert(lists.end(), structs.begin(), structs.end());
    }
    words.insert(words.end(), {0x656e6f, 0, 0, 0}); // label
    words.insert(words.end(), lists.begin(), lists.end());
    return "RES V3.2" + std::string(reinterpret_cast<const char *>(words.data()), 4 * words.size());
}

static std::shared_ptr<Gff> readGff(std::string bytes) {
    auto stream = MemoryInputStream(bytes);
    auto reader = GffReader(stream);
    reader.load();
    return reader.root();
}

// Why a GFF is refused, or nothing when it is read.
static std::string refusal(std::string bytes) {
    try {
        readGff(std::move(bytes));
    } catch (const ValidationException &e) {
        return e.what();
    }
    return "";
}

TEST(GffReader, should_read_gff) {
    // given

    auto input = StringBuilder()
                     // header
                     .append("RES V3.2")
                     .append("\x38\x00\x00\x00", 4) // offset to structs
                     .append("\x04\x00\x00\x00", 4) // number of structs
                     .append("\x68\x00\x00\x00", 4) // offset to fields
                     .append("\x13\x00\x00\x00", 4) // number of fields
                     .append("\x4c\x01\x00\x00", 4) // offset to labels
                     .append("\x13\x00\x00\x00", 4) // number of labels
                     .append("\x7c\x02\x00\x00", 4) // offset to field data
                     .append("\x67\x00\x00\x00", 4) // size of field data
                     .append("\xe3\x02\x00\x00", 4) // offset to field indices
                     .append("\x40\x00\x00\x00", 4) // size of field indices
                     .append("\x23\x03\x00\x00", 4) // offset to list indices
                     .append("\x0c\x00\x00\x00", 4) // size of list indices
                     // structs
                     .append("\xff\xff\xff\xff", 4) // 0: type
                     .append("\x00\x00\x00\x00", 4) // 0: data offset
                     .append("\x10\x00\x00\x00", 4) // 0: field count
                     .append("\x01\x00\x00\x00", 4) // 1: type
                     .append("\x10\x00\x00\x00", 4) // 1: data offset
                     .append("\x01\x00\x00\x00", 4) // 1: field count
                     .append("\x02\x00\x00\x00", 4) // 2: type
                     .append("\x11\x00\x00\x00", 4) // 2: data offset
                     .append("\x01\x00\x00\x00", 4) // 2: field count
                     .append("\x03\x00\x00\x00", 4) // 3: type
                     .append("\x12\x00\x00\x00", 4) // 3: data offset
                     .append("\x01\x00\x00\x00", 4) // 3: field count
                     // fields
                     .append("\x00\x00\x00\x00", 4) // 0: type
                     .append("\x00\x00\x00\x00", 4) // 0: label index
                     .append("\x00\x00\x00\x00", 4) // 0: data
                     .append("\x05\x00\x00\x00", 4) // 1: type
                     .append("\x01\x00\x00\x00", 4) // 1: label index
                     .append("\x01\x00\x00\x00", 4) // 1: data
                     .append("\x04\x00\x00\x00", 4) // 2: type
                     .append("\x02\x00\x00\x00", 4) // 2: label index
                     .append("\x02\x00\x00\x00", 4) // 2: data
                     .append("\x07\x00\x00\x00", 4) // 3: type
                     .append("\x03\x00\x00\x00", 4) // 3: label index
                     .append("\x00\x00\x00\x00", 4) // 3: data
                     .append("\x06\x00\x00\x00", 4) // 4: type
                     .append("\x04\x00\x00\x00", 4) // 4: label index
                     .append("\x08\x00\x00\x00", 4) // 4: data
                     .append("\x08\x00\x00\x00", 4) // 5: type
                     .append("\x05\x00\x00\x00", 4) // 5: label index
                     .append("\x00\x00\x80\x3f", 4) // 5: data
                     .append("\x09\x00\x00\x00", 4) // 6: type
                     .append("\x06\x00\x00\x00", 4) // 6: label index
                     .append("\x10\x00\x00\x00", 4) // 6: data
                     .append("\x0a\x00\x00\x00", 4) // 7: type
                     .append("\x07\x00\x00\x00", 4) // 7: label index
                     .append("\x18\x00\x00\x00", 4) // 7: data
                     .append("\x0b\x00\x00\x00", 4) // 8: type
                     .append("\x08\x00\x00\x00", 4) // 8: label index
                     .append("\x20\x00\x00\x00", 4) // 8: data
                     .append("\x0c\x00\x00\x00", 4) // 9: type
                     .append("\x09\x00\x00\x00", 4) // 9: label index
                     .append("\x25\x00\x00\x00", 4) // 9: data
                     .append("\x0d\x00\x00\x00", 4) // 10: type
                     .append("\x0a\x00\x00\x00", 4) // 10: label index
                     .append("\x3d\x00\x00\x00", 4) // 10: data
                     .append("\x10\x00\x00\x00", 4) // 11: type
                     .append("\x0b\x00\x00\x00", 4) // 11: label index
                     .append("\x43\x00\x00\x00", 4) // 11: data
                     .append("\x11\x00\x00\x00", 4) // 12: type
                     .append("\x0c\x00\x00\x00", 4) // 12: label index
                     .append("\x53\x00\x00\x00", 4) // 12: data
                     .append("\x12\x00\x00\x00", 4) // 13: type
                     .append("\x0d\x00\x00\x00", 4) // 13: label index
                     .append("\x5f\x00\x00\x00", 4) // 13: data
                     .append("\x0e\x00\x00\x00", 4) // 14: type
                     .append("\x0e\x00\x00\x00", 4) // 14: label index
                     .append("\x01\x00\x00\x00", 4) // 14: data
                     .append("\x0f\x00\x00\x00", 4) // 15: type
                     .append("\x0f\x00\x00\x00", 4) // 15: label index
                     .append("\x00\x00\x00\x00", 4) // 15: data
                     .append("\x01\x00\x00\x00", 4) // 16: type
                     .append("\x10\x00\x00\x00", 4) // 16: label index
                     .append("\x01\x00\x00\x00", 4) // 16: data
                     .append("\x02\x00\x00\x00", 4) // 17: type
                     .append("\x11\x00\x00\x00", 4) // 17: label index
                     .append("\x02\x00\x00\x00", 4) // 17: data
                     .append("\x03\x00\x00\x00", 4) // 18: type
                     .append("\x12\x00\x00\x00", 4) // 18: label index
                     .append("\x03\x00\x00\x00", 4) // 18: data
                     // labels
                     .append("Byte\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Int\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Uint\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Int64\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Uint64\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Float\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Double\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("CExoString\x00\x00\x00\x00\x00\x00", 16)
                     .append("ResRef\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("CExoLocString\x00\x00\x00", 16)
                     .append("Void\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Orientation\x00\x00\x00\x00\x00", 16)
                     .append("Vector\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("StrRef\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Struct\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("List\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16)
                     .append("Struct1Char\x00\x00\x00\x00\x00", 16)
                     .append("Struct2Word\x00\x00\x00\x00\x00", 16)
                     .append("Struct3Short\x00\x00\x00\x00", 16)
                     // field data
                     .append("\x03\x00\x00\x00\x00\x00\x00\x00", 8)
                     .append("\x04\x00\x00\x00\x00\x00\x00\x00", 8)
                     .append("\x00\x00\x00\x00\x00\x00\xf0\x3f", 8)
                     .append("\x04\x00\x00\x00John", 8)
                     .append("\x04Jane", 5)
                     .append("\x14\x00\x00\x00\xff\xff\xff\xff\x01\x00\x00\x00\x00\x00\x00\x00\x04\x00\x00\x00Jill", 24)
                     .append("\x02\x00\x00\x00\xff\xff", 6)
                     .append("\x00\x00\x80\x3f\x00\x00\x80\x3f\x00\x00\x80\x3f\x00\x00\x80\x3f", 16)
                     .append("\x00\x00\x80\x3f\x00\x00\x80\x3f\x00\x00\x80\x3f", 12)
                     .append("\x04\x00\x00\x00\x01\x00\x00\x00", 8)
                     // field indices
                     .append("\x00\x00\x00\x00", 4)
                     .append("\x01\x00\x00\x00", 4)
                     .append("\x02\x00\x00\x00", 4)
                     .append("\x03\x00\x00\x00", 4)
                     .append("\x04\x00\x00\x00", 4)
                     .append("\x05\x00\x00\x00", 4)
                     .append("\x06\x00\x00\x00", 4)
                     .append("\x07\x00\x00\x00", 4)
                     .append("\x08\x00\x00\x00", 4)
                     .append("\x09\x00\x00\x00", 4)
                     .append("\x0a\x00\x00\x00", 4)
                     .append("\x0b\x00\x00\x00", 4)
                     .append("\x0c\x00\x00\x00", 4)
                     .append("\x0d\x00\x00\x00", 4)
                     .append("\x0e\x00\x00\x00", 4)
                     .append("\x0f\x00\x00\x00", 4)
                     // list indices
                     .append("\x02\x00\x00\x00", 4)
                     .append("\x02\x00\x00\x00", 4)
                     .append("\x03\x00\x00\x00", 4)
                     .string();

    auto stream = MemoryInputStream(input);
    auto reader = GffReader(stream);
    auto expectedData = ByteBuffer {static_cast<char>(0xff), static_cast<char>(0xff)};
    auto expectedOrientation = glm::quat {1.0f, 1.0f, 1.0f, 1.0f};
    auto expectedVector = glm::vec3 {1.0f, 1.0f, 1.0f};

    // when

    reader.load();

    // then

    auto gff = reader.root();
    EXPECT_EQ("RES V3.2", gff->signature());
    EXPECT_EQ(16ll, gff->fields().size());
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Byte), static_cast<int>(gff->fields()[0].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Int), static_cast<int>(gff->fields()[1].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Dword), static_cast<int>(gff->fields()[2].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Int64), static_cast<int>(gff->fields()[3].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Dword64), static_cast<int>(gff->fields()[4].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Float), static_cast<int>(gff->fields()[5].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Double), static_cast<int>(gff->fields()[6].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::CExoString), static_cast<int>(gff->fields()[7].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::ResRef), static_cast<int>(gff->fields()[8].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::CExoLocString), static_cast<int>(gff->fields()[9].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Void), static_cast<int>(gff->fields()[10].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Orientation), static_cast<int>(gff->fields()[11].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Vector), static_cast<int>(gff->fields()[12].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::StrRef), static_cast<int>(gff->fields()[13].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Struct), static_cast<int>(gff->fields()[14].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::List), static_cast<int>(gff->fields()[15].type));
    EXPECT_EQ(1ll, gff->findStruct("Struct")->fields().size());
    EXPECT_EQ(2ll, gff->getList("List").size());
    EXPECT_EQ(1ll, gff->getList("List")[0]->fields().size());
    EXPECT_EQ(1ll, gff->getList("List")[1]->fields().size());
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Char), static_cast<int>(gff->findStruct("Struct")->fields()[0].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Word), static_cast<int>(gff->getList("List")[0]->fields()[0].type));
    EXPECT_EQ(static_cast<int>(Gff::FieldType::Short), static_cast<int>(gff->getList("List")[1]->fields()[0].type));
    EXPECT_EQ(0, gff->getUint("Byte"));
    EXPECT_EQ(1, gff->getInt("Int"));
    int nativeValue = 0;
    int32_t fixedValue = 0;
    EXPECT_TRUE(gff->readInt(nativeValue, "Int"));
    EXPECT_TRUE(gff->readInt(fixedValue, "Int"));
    EXPECT_EQ(1, nativeValue);
    EXPECT_EQ(nativeValue, fixedValue);
    EXPECT_FALSE(gff->readInt(nativeValue, "Missing"));
    EXPECT_EQ(1, nativeValue);
    EXPECT_EQ(2, gff->getUint("Uint"));
    EXPECT_EQ(3, gff->getInt64("Int64"));
    EXPECT_EQ(4, gff->getUint64("Uint64"));
    EXPECT_EQ(1.0f, gff->getFloat("Float"));
    EXPECT_EQ(1.0, gff->getDouble("Double"));
    EXPECT_EQ(std::string("John"), gff->getString("CExoString"));
    EXPECT_EQ(std::string("Jane"), gff->getString("ResRef"));
    EXPECT_EQ(-1, gff->getInt("CExoLocString"));
    EXPECT_EQ(std::string("Jill"), gff->getString("CExoLocString"));
    auto actualData = gff->getData("Void");
    EXPECT_EQ(expectedData, actualData) << notEqualMessage(expectedData, actualData);
    auto actualOrientation = gff->getOrientation("Orientation");
    EXPECT_EQ(expectedOrientation, actualOrientation) << notEqualMessage(expectedOrientation, actualOrientation);
    auto actualVector = gff->getVector("Vector");
    EXPECT_EQ(expectedVector, actualVector) << notEqualMessage(expectedVector, actualVector);
    EXPECT_EQ(1, gff->getInt("StrRef"));
    EXPECT_EQ(1, gff->findStruct("Struct")->getInt("Struct1Char"));
    EXPECT_EQ(2, gff->getList("List")[0]->getUint("Struct2Word"));
    EXPECT_EQ(3, gff->getList("List")[1]->getInt("Struct3Short"));
}

TEST(GffReader, should_treat_retail_invalid_offset_as_empty_list) {
    auto input = StringBuilder()
                     // header
                     .append("RES V3.2")
                     .append("\x38\x00\x00\x00", 4) // offset to structs
                     .append("\x01\x00\x00\x00", 4) // number of structs
                     .append("\x44\x00\x00\x00", 4) // offset to fields
                     .append("\x01\x00\x00\x00", 4) // number of fields
                     .append("\x50\x00\x00\x00", 4) // offset to labels
                     .append("\x01\x00\x00\x00", 4) // number of labels
                     .append("\x60\x00\x00\x00", 4) // offset to field data
                     .append("\x00\x00\x00\x00", 4) // size of field data
                     .append("\x60\x00\x00\x00", 4) // offset to field indices
                     .append("\x00\x00\x00\x00", 4) // size of field indices
                     .append("\x60\x00\x00\x00", 4) // offset to list indices
                     .append("\x00\x00\x00\x00", 4) // size of list indices
                     // root struct: one direct field
                     .append("\xff\xff\xff\xff", 4)
                     .append("\x00\x00\x00\x00", 4)
                     .append("\x01\x00\x00\x00", 4)
                     // list field with retail's empty-list sentinel
                     .append("\x0f\x00\x00\x00", 4)
                     .append("\x00\x00\x00\x00", 4)
                     .append("\xff\xff\xff\xff", 4)
                     // label
                     .append("EmptyList\x00\x00\x00\x00\x00\x00\x00", 16)
                     .string();

    auto stream = MemoryInputStream(input);
    auto reader = GffReader(stream);

    EXPECT_NO_THROW(reader.load());
    ASSERT_TRUE(reader.root());
    ASSERT_EQ(1, reader.root()->fields().size());
    EXPECT_TRUE(reader.root()->getList("EmptyList").empty());
}

// It is refused as soon as it is come to again: reading it over to the limit
// on nesting would hold that many copies of all that is before it.
TEST(GffReader, should_refuse_a_struct_inside_itself_when_it_is_come_to_again) {
    for (auto type : {Gff::FieldType::Struct, Gff::FieldType::List}) {
        EXPECT_EQ("GFF struct 0 is inside itself", refusal(nestedGff(type, {{0}})));
        EXPECT_EQ("GFF struct 1 is inside itself", refusal(nestedGff(type, {{1}, {1}})));
        EXPECT_EQ("GFF struct 0 is inside itself", refusal(nestedGff(type, {{1}, {2}, {0}})));
    }
}

TEST(GffReader, should_read_a_file_after_the_same_reader_refused_one) {
    auto file = nestedGff(Gff::FieldType::Struct, {{1}, {1}, {}});
    const auto mended = nestedGff(Gff::FieldType::Struct, {{1}, {2}, {}});
    ASSERT_EQ(file.size(), mended.size());
    MemoryInputStream stream(file);
    GffReader reader(stream);
    EXPECT_THROW(reader.load(), ValidationException);

    std::copy(mended.begin(), mended.end(), file.begin());
    stream.seek(0, SeekOrigin::Begin);

    EXPECT_NO_THROW(reader.load());
}

TEST(GffReader, should_read_a_struct_held_twice) {
    auto gff = readGff(nestedGff(Gff::FieldType::List, {{1, 2, 1}, {2}, {}}));

    auto list = gff->getList("one");
    ASSERT_EQ(3, list.size());
    EXPECT_EQ(1, list[0]->getList("one").size());
    EXPECT_EQ(1, list[2]->getList("one").size());
}

// On a thread of its own, whose stack is smaller than the main thread's.
TEST(GffReader, should_read_structs_nested_to_the_limit_and_no_deeper) {
    std::vector<std::vector<uint32_t>> held;
    for (uint32_t i = 1; i < GffReader::kMaxNesting; ++i) {
        held.push_back({i});
    }
    held.push_back({});
    const auto deepest = nestedGff(Gff::FieldType::Struct, held);
    held.back() = {static_cast<uint32_t>(held.size())};
    held.push_back({});
    const auto deeper = nestedGff(Gff::FieldType::Struct, held);

    std::thread reader([&]() {
        size_t depth = 1;
        for (auto gff = readGff(deepest); !gff->fields()[0].children.empty(); gff = gff->fields()[0].children[0]) {
            ++depth;
        }
        EXPECT_EQ(GffReader::kMaxNesting, depth);
        EXPECT_NE("", refusal(deeper));
    });
    reader.join();
}

TEST(GffReader, should_refuse_a_size_the_file_cannot_hold) {
    // The word a header offset leads to is the size of what is there first.
    auto oversized = [](Gff::Field field, size_t headerOffset) {
        auto bytes = GffWriter(ResType::Res, *Gff::Builder().field(std::move(field)).build()).toBytes();
        uint32_t offset;
        std::memcpy(&offset, &bytes[headerOffset], 4);
        std::memset(&bytes[offset], 0xff, 4);
        return std::string(bytes.begin(), bytes.end());
    };
    EXPECT_EQ("CExoString extends beyond GFF data", refusal(oversized(Gff::Field::newCExoString("Text", "abc"), 32)));
    EXPECT_EQ("Void data extends beyond GFF data", refusal(oversized(Gff::Field::newVoid("Data", ByteBuffer(3)), 32)));
    EXPECT_EQ("GFF list extends beyond GFF data", refusal(oversized(Gff::Field::newList("List", {Gff::Builder().build()}), 48)));

    auto manyFields = nestedGff(Gff::FieldType::Struct, {{}});
    std::memset(&manyFields[56 + 8], 0xff, 4);
    EXPECT_EQ("GFF struct extends beyond GFF data", refusal(manyFields));
}
