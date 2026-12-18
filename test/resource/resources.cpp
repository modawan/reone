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

#include "reone/resource/container/utils.h"
#include "reone/resource/decodedcache.h"
#include "reone/resource/exception/readfailed.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/fileread.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/fileoutput.h"
#include "reone/system/stream/memoryoutput.h"

#include "../checkutil.h"
#include "../fixtures/archive.h"

using namespace reone;
using namespace reone::resource;
using namespace reone::test;

TEST(Resources, should_index_providers_and_get_resources_without_caching) {
    // given

    auto tmpDirPath = std::filesystem::temp_directory_path();
    tmpDirPath.append("reone_test_resources");
    std::filesystem::create_directory(tmpDirPath);

    auto keyPath = tmpDirPath;
    keyPath.append("sample.key");
    auto key = FileOutputStream(keyPath);
    key.write("KEY V1  ", 8);
    key.write("\x00\x00\x00\x00", 4);
    key.write("\x00\x00\x00\x00", 4);
    key.write("\x00\x00\x00\x00", 4);
    key.write("\x00\x00\x00\x00", 4);
    key.write("\x00\x00\x00\x00", 4);
    key.write("\x00\x00\x00\x00", 4);
    auto keyPadding = ByteBuffer(32, '\0');
    key.write(&keyPadding[0], keyPadding.size());
    key.close();

    auto erfPath = tmpDirPath;
    erfPath.append("sample.erf");
    auto erf = FileOutputStream(erfPath);
    erf.write("ERF V1.0", 8);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    erf.write("\x00\x00\x00\x00", 4);
    auto erfPadding = ByteBuffer(116, '\0');
    erf.write(&erfPadding[0], erfPadding.size());
    erf.close();

    auto rimPath = tmpDirPath;
    rimPath.append("sample.rim");
    auto rim = FileOutputStream(rimPath);
    rim.write("RIM V1.0", 8);
    rim.write("\x00\x00\x00\x00", 4);
    rim.write("\x00\x00\x00\x00", 4);
    rim.write("\x00\x00\x00\x00", 4);
    rim.close();

    auto overridePath = tmpDirPath;
    overridePath.append("override");
    std::filesystem::create_directory(overridePath);

    auto resPath = overridePath;
    resPath.append("sample.txt");
    auto res = FileOutputStream(resPath);
    res.write("Hello, world!", 13);
    res.close();

    auto resources = Resources();

    auto expectedResData = ByteBuffer {'H', 'e', 'l', 'l', 'o', ',', ' ', 'w', 'o', 'r', 'l', 'd', '!'};

    // when

    resources.addKEY(keyPath);
    resources.addERF(erfPath);
    resources.addFolder(overridePath);
    resources.addRIM(rimPath);

    auto numProviders = resources.containers().size();
    auto actualRes1 = resources.find(ResourceId("sample", ResType::Txt));
    resources.clear();
    auto actualRes2 = resources.find(ResourceId("sample", ResType::Txt));

    // then

    EXPECT_EQ(4ll, numProviders);
    EXPECT_TRUE(static_cast<bool>(actualRes1));
    EXPECT_EQ(expectedResData, actualRes1->data) << notEqualMessage(expectedResData, actualRes1->data);
    EXPECT_TRUE(!static_cast<bool>(actualRes2));

    // cleanup

    std::filesystem::remove_all(tmpDirPath);
}

TEST(Resources, should_not_index_folder_files_with_unknown_resource_extensions) {
    auto tmpDirPath = std::filesystem::temp_directory_path() / "reone_test_resources_unknown_extension";
    std::filesystem::remove_all(tmpDirPath);
    std::filesystem::create_directory(tmpDirPath);

    auto file = FileOutputStream(tmpDirPath / "foo.bar");
    file.write("ignored", 7);
    file.close();

    auto resources = Resources();
    resources.addFolder(tmpDirPath);

    EXPECT_FALSE(resources.find(ResourceId("foo", ResType::Invalid)));

    std::filesystem::remove_all(tmpDirPath);
}

TEST(Storage, reads_an_archive_held_in_memory_by_offset_and_says_where_a_read_fell_short) {
    Storage storage(toBytes("0123456789"));
    ByteBuffer buf(4, 'x');

    storage.readAt(6, buf.data(), 4);
    EXPECT_EQ(toBytes("6789"), buf);
    EXPECT_NO_THROW(storage.readAt(10, buf.data(), 0));

    try {
        storage.readAt(8, buf.data(), 4);
        FAIL() << "the read was not refused";
    } catch (const FileReadException &e) {
        std::string message = e.what();
        EXPECT_NE(std::string::npos, message.find("4 bytes at 8")) << message;
        EXPECT_NE(std::string::npos, message.find("held in memory")) << message;
        EXPECT_NE(std::string::npos, message.find("holds 10")) << message;
    }
    // A refused read writes nothing.
    EXPECT_EQ(toBytes("6789"), buf);
}

namespace {

ByteBuffer memErfOf(const std::string &resRef, ResType type, const std::string &text) {
    ErfWriter writer;
    writer.add(ErfWriter::Resource {resRef, type, toBytes(text)});
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

} // namespace

// A source that answers a lookup and cannot give the bytes fails the lookup.
// The source under it does not answer in its place: which source wins must
// not depend on whether a file happened to be readable.

TEST(Resources, fails_a_lookup_whose_winning_archive_was_cut_short_and_does_not_fall_through) {
    TmpDir dir("reone_test_resources_cut_archive");
    auto erfPath = dir.path / "winner.erf";
    writeErf(erfPath, ErfWriter::FileType::ERF, {{"sample", ResType::Txt, "from the archive on top"}});
    const auto id = ResourceId("sample", ResType::Txt);

    Resources resources;
    resources.addMemERF(memErfOf("sample", ResType::Txt, "from underneath"), ResourceOwner::Global, ResourceSourceBucket::KeyBif);
    resources.addERF(erfPath, ResourceOwner::Global, ResourceSourceBucket::EncapsulatedClass1);

    // The archive on disk answers while it can be read.
    auto before = resources.find(id);
    ASSERT_TRUE(static_cast<bool>(before));
    ASSERT_EQ(toBytes("from the archive on top"), before->data);
    const auto winner = resources.locate(id);
    ASSERT_TRUE(static_cast<bool>(winner));
    ASSERT_EQ(erfPath, winner->path);

    // It loses the resource's bytes; its table, read when it was mounted,
    // still names the resource.
    std::filesystem::resize_file(erfPath, std::filesystem::file_size(erfPath) - 4);

    try {
        auto after = resources.find(id);
        FAIL() << "the lookup gave " << (after ? std::string(after->data.begin(), after->data.end()) : "nothing");
    } catch (const ResourceReadException &e) {
        // The failure names the resource, the source, and what the read was.
        EXPECT_EQ(id, e.id());
        EXPECT_EQ(*winner, e.source());
        std::string message = e.what();
        EXPECT_NE(std::string::npos, message.find("sample")) << message;
        EXPECT_NE(std::string::npos, message.find("winner.erf")) << message;
        EXPECT_NE(std::string::npos, message.find(" bytes at ")) << message;
    }
    EXPECT_THROW(resources.get(id), ResourceReadException);
    // The same source still answers for the resource.
    EXPECT_EQ(winner, resources.locate(id));
}

TEST(Resources, fails_a_lookup_whose_winning_loose_file_is_gone_and_does_not_fall_through) {
    TmpDir dir("reone_test_resources_gone_file");
    auto filePath = dir.path / "sample.txt";
    detail::writeFile(filePath, "from the folder");
    const auto id = ResourceId("sample", ResType::Txt);

    Resources resources;
    resources.addMemERF(memErfOf("sample", ResType::Txt, "from underneath"), ResourceOwner::Global, ResourceSourceBucket::KeyBif);
    resources.addFolder(dir.path, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);
    ASSERT_EQ(toBytes("from the folder"), resources.get(id).data);
    const auto winner = resources.locate(id);

    std::filesystem::remove(filePath);

    try {
        resources.find(id);
        FAIL() << "the lookup did not fail";
    } catch (const ResourceReadException &e) {
        EXPECT_EQ(id, e.id());
        EXPECT_EQ(*winner, e.source());
        EXPECT_NE(std::string::npos, std::string(e.what()).find("sample.txt")) << e.what();
    }
}

TEST(Resources, tells_a_resources_size_without_reading_it) {
    TmpDir folder("reone_test_resources_size");
    detail::writeFile(folder.path / "loose.txt", "from the folder");
    detail::writeFile(folder.path / "both.txt", "from the folder too");
    Resources resources;
    resources.addMemERF(memErfOf("packed", ResType::Txt, "packed"), ResourceOwner::Global);
    resources.addMemERF(memErfOf("both", ResType::Txt, "packed"), ResourceOwner::Global);
    resources.addFolder(folder.path, ResourceOwner::Global);

    EXPECT_EQ(std::optional<std::uint64_t>(6), resources.size(ResourceId("packed", ResType::Txt)));
    EXPECT_EQ(std::optional<std::uint64_t>(15), resources.size(ResourceId("loose", ResType::Txt)));
    EXPECT_FALSE(resources.size(ResourceId("missing", ResType::Txt)));
    // Of the source a read would be answered from, where several hold it.
    EXPECT_EQ(resources.find(ResourceId("both", ResType::Txt))->data.size(), resources.size(ResourceId("both", ResType::Txt)));
}

// What a provider is told of a lookup.

TEST(ResourceReads, tells_a_missing_resource_from_one_that_cannot_be_read) {
    TmpDir dir("reone_test_resources_reads");
    auto erfPath = dir.path / "winner.erf";
    writeErf(erfPath, ErfWriter::FileType::ERF, {{"cut", ResType::Txt, "0123456789"}});

    Resources resources;
    resources.addERF(erfPath, ResourceOwner::Global);
    resources.addMemERF(memErfOf("whole", ResType::Txt, "whole"), ResourceOwner::Global);
    std::filesystem::resize_file(erfPath, std::filesystem::file_size(erfPath) - 4);

    ResourceReads reads;
    auto whole = reads.read(resources, ResourceId("whole", ResType::Txt));
    auto missing = reads.read(resources, ResourceId("missing", ResType::Txt));
    auto cut = reads.read(resources, ResourceId("cut", ResType::Txt));

    ASSERT_TRUE(static_cast<bool>(whole.resource));
    EXPECT_EQ(toBytes("whole"), whole.resource->data);
    EXPECT_FALSE(whole.unreadable);

    EXPECT_FALSE(static_cast<bool>(missing.resource));
    EXPECT_FALSE(missing.unreadable);

    EXPECT_FALSE(static_cast<bool>(cut.resource));
    EXPECT_TRUE(cut.unreadable);

    // For a caller with nowhere else to look, both give nothing.
    EXPECT_FALSE(static_cast<bool>(reads.find(resources, ResourceId("missing", ResType::Txt))));
    EXPECT_FALSE(static_cast<bool>(reads.find(resources, ResourceId("cut", ResType::Txt))));
}

TEST(ResourceReads, are_taken_on_by_another_list_only_where_it_answers_from_the_same_sources) {
    Resources game;
    game.addMemERF(memErfOf("shared", ResType::Txt, "shared"), ResourceOwner::Global);
    auto view = game.detached({});
    ResourceReads readThere;
    readThere.read(*view, ResourceId("shared", ResType::Txt));
    readThere.read(*view, ResourceId("missing", ResType::Txt));
    auto records = readThere.records();
    view.reset();

    ResourceReads readHere;
    ASSERT_TRUE(readHere.adopt(game, records)) << "the list it was detached from answers each as it did";
    EXPECT_TRUE(readHere.current()) << "and the reads rest on nothing of the list they were made through";

    // What was missing there is found here now.
    game.addMemERF(memErfOf("missing", ResType::Txt, "now here"), ResourceOwner::Global);
    ResourceReads readLater;
    EXPECT_FALSE(readLater.adopt(game, records));
    EXPECT_TRUE(readLater.records().empty()) << "none is taken on";
}

TEST(ResourceReads, are_current_in_another_list_only_where_it_answers_from_the_same_sources) {
    Resources game;
    game.addMemERF(memErfOf("shared", ResType::Txt, "shared"), ResourceOwner::Global);
    ResourceReads reads;
    reads.read(game, ResourceId("shared", ResType::Txt));
    reads.read(game, ResourceId("missing", ResType::Txt));
    auto destination = game.detached({});
    EXPECT_TRUE(reads.currentIn(*destination));

    destination->addMemERF(memErfOf("missing", ResType::Txt, "there"), ResourceOwner::Global);
    EXPECT_FALSE(reads.currentIn(*destination)) << "it answers a lookup the game did not";
    EXPECT_TRUE(reads.current()) << "while the game answers each as it did";
}

TEST(ResourceReads, stays_current_after_an_unreadable_resource_until_another_source_answers) {
    TmpDir dir("reone_test_resources_reads_current");
    auto erfPath = dir.path / "winner.erf";
    writeErf(erfPath, ErfWriter::FileType::ERF, {{"cut", ResType::Txt, "0123456789"}});
    const auto id = ResourceId("cut", ResType::Txt);

    Resources resources;
    resources.addERF(erfPath, ResourceOwner::Global, ResourceSourceBucket::EncapsulatedClass1);
    std::filesystem::resize_file(erfPath, std::filesystem::file_size(erfPath) - 4);

    ResourceReads reads;
    ASSERT_TRUE(reads.read(resources, id).unreadable);

    // The unreadable source is the one recorded as having answered.
    EXPECT_TRUE(reads.current());

    TmpDir folder("reone_test_resources_reads_current_folder");
    detail::writeFile(folder.path / "cut.txt", "from the folder");
    resources.addFolder(folder.path, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);

    EXPECT_FALSE(reads.current());
}
