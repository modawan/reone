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

#include "reone/resource/container/memory.h"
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

// A resource read by range, from each kind of source.

namespace {

enum class SourceKind {
    Folder,
    KeyBif,
    ErfFile,
    ErfInMemory,
    RimFile,
    RimInMemory,
    Memory
};

// Long enough that a read is of many bytes, and no two resources alike.
std::string patterned(char seed) {
    std::string text(4099, '\0');
    for (size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(seed + i * 31 + i / 251);
    }
    return text;
}

// A source of the kind holding three resources, laid one after another
// where the kind is an archive: "first", "empty" with no bytes, "last".
struct RangedSource {
    explicit RangedSource(SourceKind kind) :
        dir(std::string("reone_test_ranged_") + std::to_string(static_cast<int>(kind))) {
        const std::vector<ArchiveRes> resources {
            {"first", ResType::Txt, patterned('a')},
            {"empty", ResType::Txt, ""},
            {"last", ResType::Txt, patterned('k')}};
        switch (kind) {
        case SourceKind::Folder:
            for (const auto &res : resources) {
                detail::writeFile(dir.path / (res.resRef + ".txt"), res.data);
            }
            lastHeldIn = dir.path / "last.txt";
            container = openFolder(dir.path);
            break;
        case SourceKind::KeyBif:
            writeKeyBif(dir.path, "data\\sample.bif", resources);
            lastHeldIn = dir.path / "data" / "sample.bif";
            container = openKeyBif(dir.path / "chitin.key");
            break;
        case SourceKind::ErfFile:
            lastHeldIn = dir.path / "sample.erf";
            writeErf(lastHeldIn, ErfWriter::FileType::ERF, resources);
            container = openErf(lastHeldIn);
            break;
        case SourceKind::ErfInMemory: {
            writeErf(dir.path / "sample.erf", ErfWriter::FileType::ERF, resources);
            container = openErf(bytesOf(dir.path / "sample.erf"));
            break;
        }
        case SourceKind::RimFile:
            lastHeldIn = dir.path / "sample.rim";
            writeRim(lastHeldIn, resources);
            container = openRim(lastHeldIn);
            break;
        case SourceKind::RimInMemory:
            writeRim(dir.path / "sample.rim", resources);
            container = openRim(bytesOf(dir.path / "sample.rim"));
            break;
        case SourceKind::Memory: {
            auto memory = std::make_unique<MemoryResourceContainer>();
            for (const auto &res : resources) {
                memory->add(ResourceId(res.resRef, res.type), toBytes(res.data));
            }
            container = std::move(memory);
            break;
        }
        }
    }

    static ByteBuffer bytesOf(const std::filesystem::path &path) {
        FileReader file(path);
        ByteBuffer bytes(file.size());
        file.readAt(0, bytes.data(), bytes.size());
        return bytes;
    }

    TmpDir dir;
    /// The file whose last bytes are those of "last"; none for a source held in memory.
    std::filesystem::path lastHeldIn;
    std::shared_ptr<IResourceContainer> container;
};

const ResourceId kFirst("first", ResType::Txt);
const ResourceId kEmpty("empty", ResType::Txt);
const ResourceId kLast("last", ResType::Txt);

ByteBuffer rangeOf(const IResourceBytes &bytes, uint64_t offset, size_t length) {
    ByteBuffer range(length);
    bytes.readAt(offset, range.data(), length);
    return range;
}

ByteBuffer rangeOf(const ByteBuffer &whole, size_t offset, size_t length) {
    return ByteBuffer(whole.begin() + offset, whole.begin() + offset + length);
}

class RangedResource : public testing::TestWithParam<SourceKind> {
};

class RangedResourceOnDisk : public RangedResource {
};

std::string nameOf(const testing::TestParamInfo<SourceKind> &info) {
    switch (info.param) {
    case SourceKind::Folder:
        return "Folder";
    case SourceKind::KeyBif:
        return "KeyBif";
    case SourceKind::ErfFile:
        return "ErfFile";
    case SourceKind::ErfInMemory:
        return "ErfInMemory";
    case SourceKind::RimFile:
        return "RimFile";
    case SourceKind::RimInMemory:
        return "RimInMemory";
    default:
        return "Memory";
    }
}

} // namespace

INSTANTIATE_TEST_SUITE_P(
    EverySource,
    RangedResource,
    testing::Values(SourceKind::Folder, SourceKind::KeyBif, SourceKind::ErfFile, SourceKind::ErfInMemory,
                    SourceKind::RimFile, SourceKind::RimInMemory, SourceKind::Memory),
    nameOf);

INSTANTIATE_TEST_SUITE_P(
    EverySourceOnDisk,
    RangedResourceOnDisk,
    testing::Values(SourceKind::Folder, SourceKind::KeyBif, SourceKind::ErfFile, SourceKind::RimFile),
    nameOf);

TEST_P(RangedResource, gives_each_range_as_the_resource_read_whole_holds_it) {
    RangedSource source(GetParam());
    for (const auto &id : {kFirst, kLast}) {
        const auto whole = *source.container->findResourceData(id);
        const auto opened = source.container->openResource(id);
        ASSERT_TRUE(static_cast<bool>(opened)) << id.string();
        ASSERT_EQ(whole.size(), opened->size());

        EXPECT_EQ(whole, rangeOf(*opened, 0, whole.size()));
        EXPECT_EQ(rangeOf(whole, 0, 1), rangeOf(*opened, 0, 1));
        EXPECT_EQ(rangeOf(whole, 1000, 2048), rangeOf(*opened, 1000, 2048));
        EXPECT_EQ(rangeOf(whole, whole.size() - 1, 1), rangeOf(*opened, whole.size() - 1, 1));
    }
    EXPECT_FALSE(static_cast<bool>(source.container->openResource(ResourceId("missing", ResType::Txt))));
}

// The resource next to it in an archive starts where it ends: a range is
// held to the resource, not to what holds the resource.
TEST_P(RangedResource, refuses_a_range_that_leaves_the_resource_and_writes_nothing) {
    RangedSource source(GetParam());
    const auto opened = source.container->openResource(kFirst);
    const auto size = opened->size();
    ByteBuffer buf(16, 'x');
    const ByteBuffer untouched(buf);

    EXPECT_THROW(opened->readAt(size - 8, buf.data(), 16), FileReadException) << "over the end, into what follows";
    EXPECT_THROW(opened->readAt(size, buf.data(), 1), FileReadException) << "at the end";
    EXPECT_THROW(opened->readAt(size + 1, buf.data(), 1), FileReadException) << "past the end";
    // Neither sum would be past the end if it were let wrap.
    EXPECT_THROW(opened->readAt(std::numeric_limits<uint64_t>::max(), buf.data(), 2), FileReadException);
    EXPECT_THROW(opened->readAt(2, buf.data(), std::numeric_limits<size_t>::max()), FileReadException);
    EXPECT_EQ(untouched, buf);
}

TEST_P(RangedResource, gives_no_bytes_anywhere_up_to_its_end_and_none_beyond) {
    RangedSource source(GetParam());
    const auto opened = source.container->openResource(kFirst);
    char untouched = 'x';

    EXPECT_NO_THROW(opened->readAt(0, &untouched, 0));
    EXPECT_NO_THROW(opened->readAt(opened->size(), &untouched, 0)) << "at its end";
    EXPECT_THROW(opened->readAt(opened->size() + 1, &untouched, 0), FileReadException);

    const auto empty = source.container->openResource(kEmpty);
    ASSERT_TRUE(static_cast<bool>(empty));
    EXPECT_EQ(0u, empty->size());
    EXPECT_NO_THROW(empty->readAt(0, &untouched, 0));
    EXPECT_THROW(empty->readAt(0, &untouched, 1), FileReadException);
    EXPECT_EQ('x', untouched);
}

TEST_P(RangedResource, goes_on_reading_after_its_source_is_let_go_of) {
    RangedSource source(GetParam());
    const auto whole = *source.container->findResourceData(kLast);
    const auto opened = source.container->openResource(kLast);

    source.container.reset();

    EXPECT_EQ(rangeOf(whole, 100, 3000), rangeOf(*opened, 100, 3000));
}

// No read has a place another could move: each thread is given the range it
// asked for, whichever of them the source was opened for.
TEST_P(RangedResource, gives_each_of_many_threads_reading_at_once_the_range_it_asked_for) {
    RangedSource source(GetParam());
    const std::vector<std::pair<ByteBuffer, std::shared_ptr<const IResourceBytes>>> resources {
        {*source.container->findResourceData(kFirst), source.container->openResource(kFirst)},
        {*source.container->findResourceData(kLast), source.container->openResource(kLast)}};

    std::atomic<int> wrong {0};
    std::vector<std::thread> threads;
    for (size_t t = 0; t < 8; ++t) {
        threads.emplace_back([&resources, &wrong, t] {
            const auto &[whole, opened] = resources[t % 2];
            for (size_t i = 0; i < 200; ++i) {
                const size_t offset = (t * 509 + i * 37) % (whole.size() - 64);
                if (rangeOf(*opened, offset, 64) != rangeOf(whole, offset, 64)) {
                    ++wrong;
                }
            }
        });
    }
    for (auto &thread : threads) {
        thread.join();
    }
    EXPECT_EQ(0, wrong);
}

// Only the range asked for is read: the part of a resource that is still
// there is given, though the whole of it no longer can be.
TEST_P(RangedResourceOnDisk, gives_a_range_that_is_there_of_a_resource_whose_end_is_gone) {
    RangedSource source(GetParam());
    const auto whole = *source.container->findResourceData(kLast);
    const auto opened = source.container->openResource(kLast);

    std::filesystem::resize_file(source.lastHeldIn, std::filesystem::file_size(source.lastHeldIn) - 100);

    EXPECT_EQ(rangeOf(whole, 0, 2048), rangeOf(*opened, 0, 2048));
    ByteBuffer buf(200);
    EXPECT_THROW(opened->readAt(whole.size() - 200, buf.data(), 200), FileReadException);
}

// What the list of sources gives of a resource opened through it.

TEST(Resources, opens_a_resource_from_the_source_a_read_of_it_is_answered_from) {
    TmpDir folder("reone_test_resources_open");
    detail::writeFile(folder.path / "both.txt", "from the folder on top");
    Resources resources;
    resources.addMemERF(memErfOf("both", ResType::Txt, "from underneath"), ResourceOwner::Global, ResourceSourceBucket::KeyBif);
    resources.addFolder(folder.path, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);
    const auto id = ResourceId("both", ResType::Txt);

    const auto read = resources.find(id);
    const auto opened = resources.open(id);

    ASSERT_TRUE(static_cast<bool>(opened));
    EXPECT_EQ(read->source, opened->source);
    EXPECT_EQ(read->data, rangeOf(*opened->bytes, 0, opened->bytes->size()));
    EXPECT_FALSE(static_cast<bool>(resources.open(ResourceId("missing", ResType::Txt))));
}

TEST(Resources, an_opened_resource_reads_on_from_its_source_whatever_answers_for_it_since) {
    TmpDir folder("reone_test_resources_open_shadowed");
    detail::writeFile(folder.path / "sample.txt", "from the folder mounted later");
    Resources resources;
    resources.addMemERF(memErfOf("sample", ResType::Txt, "from the module"), ResourceOwner::ActiveModule, ResourceSourceBucket::EncapsulatedClass1);
    const auto id = ResourceId("sample", ResType::Txt);
    const auto opened = resources.open(id);

    // Another source answers for it.
    resources.addFolder(folder.path, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);
    EXPECT_EQ(toBytes("from the module"), rangeOf(*opened->bytes, 0, opened->bytes->size()));
    EXPECT_EQ(toBytes("from the folder mounted later"), resources.find(id)->data);

    // Its own source is unmounted, and then every source.
    resources.clearOwner(ResourceOwner::ActiveModule);
    EXPECT_EQ(toBytes("from the module"), rangeOf(*opened->bytes, 0, opened->bytes->size()));
    resources.clear();
    EXPECT_EQ(toBytes("module"), rangeOf(*opened->bytes, 9, 6));
}

TEST(Resources, fails_to_open_a_winning_loose_file_that_is_gone_and_does_not_fall_through) {
    TmpDir dir("reone_test_resources_open_gone_file");
    detail::writeFile(dir.path / "sample.txt", "from the folder");
    Resources resources;
    resources.addMemERF(memErfOf("sample", ResType::Txt, "from underneath"), ResourceOwner::Global, ResourceSourceBucket::KeyBif);
    resources.addFolder(dir.path, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);
    const auto id = ResourceId("sample", ResType::Txt);
    const auto winner = resources.locate(id);

    std::filesystem::remove(dir.path / "sample.txt");

    try {
        resources.open(id);
        FAIL() << "the resource was opened";
    } catch (const ResourceReadException &e) {
        EXPECT_EQ(id, e.id());
        EXPECT_EQ(*winner, e.source());
        EXPECT_NE(std::string::npos, std::string(e.what()).find("sample.txt")) << e.what();
    }
}

TEST(ResourceReads, rest_on_the_source_of_a_resource_opened_as_on_that_of_one_read) {
    Resources resources;
    resources.addMemERF(memErfOf("sample", ResType::Txt, "from underneath"), ResourceOwner::Global, ResourceSourceBucket::KeyBif);
    const auto id = ResourceId("sample", ResType::Txt);

    ResourceReads reads;
    auto opening = reads.open(resources, id);
    ASSERT_TRUE(static_cast<bool>(opening.resource));
    EXPECT_FALSE(opening.unreadable);
    EXPECT_FALSE(static_cast<bool>(reads.open(resources, ResourceId("missing", ResType::Txt)).resource));
    EXPECT_TRUE(reads.current());

    TmpDir folder("reone_test_resources_reads_open");
    detail::writeFile(folder.path / "sample.txt", "from the folder");
    resources.addFolder(folder.path, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);

    EXPECT_FALSE(reads.current()) << "another source answers for what was opened";
}

TEST(ResourceReads, tells_a_missing_resource_from_one_that_cannot_be_opened) {
    TmpDir dir("reone_test_resources_reads_unopenable");
    detail::writeFile(dir.path / "gone.txt", "from the folder");
    Resources resources;
    resources.addFolder(dir.path, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);
    std::filesystem::remove(dir.path / "gone.txt");

    ResourceReads reads;
    auto gone = reads.open(resources, ResourceId("gone", ResType::Txt));
    auto missing = reads.open(resources, ResourceId("missing", ResType::Txt));

    EXPECT_FALSE(static_cast<bool>(gone.resource));
    EXPECT_TRUE(gone.unreadable);
    EXPECT_FALSE(static_cast<bool>(missing.resource));
    EXPECT_FALSE(missing.unreadable);
    // The source that could not open it is the one recorded as having answered.
    EXPECT_TRUE(reads.current());
}
