/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <new>
#include <optional>
#include <set>

#include <boost/algorithm/string.hpp>

#include "reone/graphics/format/tgawriter.h"
#include "reone/game/savedgame.h"
#include "reone/game/saveslotpublisher.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/resource/gff.h"
#include "reone/system/stream/fileoutput.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

/** How many more allocations of this thread succeed before one fails; none is made to fail while empty. */
thread_local std::optional<size_t> allocationsBeforeFailure;

} // namespace

void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
    if (allocationsBeforeFailure && (*allocationsBeforeFailure)-- == 0) {
        allocationsBeforeFailure.reset();
        return nullptr;
    }
    return std::malloc(size > 0 ? size : 1);
}

void *operator new(std::size_t size) {
    if (void *memory = operator new(size, std::nothrow)) {
        return memory;
    }
    throw std::bad_alloc();
}

void operator delete(void *memory) noexcept {
    std::free(memory);
}

void operator delete(void *memory, std::size_t) noexcept {
    std::free(memory);
}

namespace {

ByteBuffer encode(const std::string &signature, const Gff &root) {
    return GffWriter(GffFileFormat::v32(signature), root).toBytes();
}

std::shared_ptr<Gff> root(std::vector<Gff::Field> fields = {}) {
    return std::make_shared<Gff>(0xffffffff, std::move(fields));
}

ByteBuffer structured(
    const std::string &signature, std::vector<Gff::Field> fields = {}) {
    return encode(signature, *root(std::move(fields)));
}

std::shared_ptr<Gff> decode(const ByteBuffer &bytes) {
    ByteBuffer copy(bytes);
    MemoryInputStream stream(copy);
    GffReader reader(stream);
    reader.load();
    return reader.root();
}

ByteBuffer moduleBytes(
    const std::string &area, uint32_t areaId, uint32_t nextId,
    const std::string &tag) {
    auto areaEntry = Gff::Builder().type(6)
                         .field(Gff::Field::newResRef("Area_Name", area))
                         .field(Gff::Field::newDword("ObjectId", areaId))
                         .build();
    auto player = Gff::Builder().type(4)
                      .field(Gff::Field::newDword("ObjectId", areaId + 1))
                      .field(Gff::Field::newByte("Mod_IsPrimaryPlr", 1))
                      .build();
    auto ifo = root({
        Gff::Field::newResRef("Mod_Entry_Area", area),
        Gff::Field::newDword("Mod_Area", areaId),
        Gff::Field::newDword("Mod_NextObjId0", nextId),
        Gff::Field::newDword64("Mod_Effect_NxtId", 2),
        Gff::Field::newCExoString("TestTag", tag),
        Gff::Field::newList("Mod_Area_list", {areaEntry}),
        Gff::Field::newList("Mod_PlayerList", {player}),
        Gff::Field::newList("Creature List", {}),
    });
    auto are = root({Gff::Field::newCExoString("TestTag", tag)});
    auto git = root({
        Gff::Field::newCExoString("TestTag", tag),
        Gff::Field::newList("Creature List", {}),
        Gff::Field::newList("Door List", {
            Gff::Builder().type(8)
                .field(Gff::Field::newDword("ObjectId", areaId + 2))
                .field(Gff::Field::newByte("OpenState", 1))
                .build()}),
        Gff::Field::newList("Placeable List", {}),
        Gff::Field::newList("TriggerList", {}),
        Gff::Field::newList("Encounter List", {}),
        Gff::Field::newList("StoreList", {}),
        Gff::Field::newList("WaypointList", {}),
        Gff::Field::newList("SoundList", {}),
        Gff::Field::newList("List", {}),
    });
    ErfWriter writer;
    writer.add({"module", ResType::Ifo, encode("IFO ", *ifo)});
    writer.add({area, ResType::Are, encode("ARE ", *are)});
    writer.add({area, ResType::Git, encode("GIT ", *git)});
    return writer.toBytes(ErfWriter::FileType::MOD);
}

ByteBuffer outerBytes(const ByteBuffer &active, const std::string &tag) {
    ErfWriter writer;
    writer.add({"module_a", ResType::Sav,
                moduleBytes("area_a", 10, 20, "inactive-a")});
    writer.add({"module_b", ResType::Sav, active});
    writer.add({"module_c", ResType::Sav,
                moduleBytes("area_c", 30, 40, "inactive-c")});
    writer.add({"module_b", ResType::Rsv, {'o', 'l', 'd'}});
    writer.add({"module_c", ResType::Rsv, {'k', 'e', 'e', 'p'}});
    writer.add({"inventory", ResType::Res,
                structured("INV ", {Gff::Field::newCExoString("Tag", tag)})});
    writer.add({"repute", ResType::Fac,
                structured("FAC ", {Gff::Field::newCExoString("Tag", tag)})});
    writer.add({"pc", ResType::Utc,
                structured("UTC ", {Gff::Field::newCExoString("Tag", tag)})});
    writer.add({"extension", ResType::Txt, {'p', 'r', 'e', 's', 'e', 'r', 'v', 'e'}});
    return writer.toBytes(ErfWriter::FileType::MOD);
}

ByteBuffer tga() {
    return graphics::TgaWriter(
        1, 1, graphics::PixelFormat::RGB8,
        ByteBuffer {1, 2, 3}).toBytes();
}

void writeBytes(const std::filesystem::path &path, const ByteBuffer &bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(stream.is_open());
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    ASSERT_TRUE(stream.good());
}

ByteBuffer readBytes(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    EXPECT_TRUE(stream.is_open());
    auto size = stream.tellg();
    ByteBuffer bytes(static_cast<size_t>(size));
    stream.seekg(0);
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

struct TempRoot {
    std::filesystem::path path;

    TempRoot() {
        static std::atomic<uint64_t> sequence {0};
        path = std::filesystem::temp_directory_path() /
               ("reone_slot_publisher_publisher_" + std::to_string(++sequence));
        std::filesystem::remove_all(path);
        std::filesystem::create_directory(path);
    }

    ~TempRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

SaveSlotDescriptor descriptor(const std::filesystem::path &directory) {
    return {directory, directory / "SAVEGAME.sav"};
}

ByteBuffer partyTable(GameID gameId) {
    auto npcCount = gameId == GameID::TSL ? 12u : 9u;
    std::vector<std::shared_ptr<Gff>> npcs;
    for (size_t index = 0; index < npcCount; ++index) {
        npcs.push_back(Gff::Builder().type(0)
                           .field(Gff::Field::newByte(
                               "PT_NPC_AVAIL",
                               gameId == GameID::TSL && index == 0))
                           .field(Gff::Field::newByte("PT_NPC_SELECT", 0))
                           .build());
    }
    std::vector<Gff::Field> fields {
        Gff::Field::newInt("PT_CONTROLLED_NP", -1),
        Gff::Field::newList("PT_AVAIL_NPCS", std::move(npcs)),
        Gff::Field::newList("PT_MEMBERS", {}),
        Gff::Field::newByte("PT_NUM_MEMBERS", 0),
    };
    if (gameId == GameID::TSL) {
        std::vector<std::shared_ptr<Gff>> puppets;
        for (size_t index = 0; index < 3; ++index) {
            puppets.push_back(Gff::Builder().type(0)
                                  .field(Gff::Field::newByte(
                                      "PT_PUP_AVAIL", index == 0))
                                  .field(Gff::Field::newByte("PT_PUP_SELECT", 0))
                                  .build());
        }
        fields.push_back(Gff::Field::newList(
            "PT_AVAIL_PUPS", std::move(puppets)));
    }
    return structured("PT  ", std::move(fields));
}

std::map<std::string, ByteBuffer> looseFiles(
    GameID gameId = GameID::KotOR,
    const std::string &lastModule = "module_b") {
    return {
        {"GLOBALVARS.res", structured("GVT ")},
        {"PARTYTABLE.res", partyTable(gameId)},
        {"savenfo.res", structured("NFO ", {
            Gff::Field::newCExoString("LASTMODULE", lastModule),
            Gff::Field::newCExoString("AREANAME", "Human-readable area")})},
    };
}

void makeSlot(
    const SaveSlotDescriptor &slot, const ByteBuffer &archive,
    bool screenshot = false, bool targetOnlyJunk = false) {
    std::filesystem::create_directory(slot.directory);
    writeBytes(slot.archive, archive);
    for (const auto &[name, bytes] : looseFiles()) {
        writeBytes(slot.directory / name, bytes);
    }
    if (screenshot) {
        writeBytes(slot.directory / "Screen.tga", tga());
    }
    if (targetOnlyJunk) {
        writeBytes(slot.directory / "target-only.bin", {'n', 'o'});
    }
}

struct PreparedSave {
    TempRoot rootDirectory;
    std::filesystem::path sourceArchive;
    std::shared_ptr<const SaveWorkingState> source;
    SavedModuleSnapshot module;
    SaveWideSnapshot wide;

    explicit PreparedSave(GameID gameId = GameID::KotOR) {
        sourceArchive = rootDirectory.path / "source.sav";
        writeBytes(
            sourceArchive,
            outerBytes(moduleBytes("area_b", 20, 30, "old-active"), "old-wide"));
        source = std::make_shared<const SaveWorkingState>(sourceArchive);

        module.target = {"module_b", ResType::Sav};
        module.archiveBytes = moduleBytes("area_b", 20, 31, "new-active");
        auto archive = openErf(ByteBuffer(module.archiveBytes));
        module.ifoBytes = *archive->findResourceData({"module", ResType::Ifo});
        module.areBytes = *archive->findResourceData({"area_b", ResType::Are});
        module.gitBytes = *archive->findResourceData({"area_b", ResType::Git});
        module.ifo = decode(module.ifoBytes);
        module.are = decode(module.areBytes);
        module.git = decode(module.gitBytes);

        wide.gameId = gameId;
        wide.moduleName = "module_b";
        wide.areaName = "area_b";
        wide.managedOuterResources = {
            {"inventory", ResType::Res}, {"repute", ResType::Fac},
            {"pc", ResType::Utc}, {"availnpc0", ResType::Utc},
            {"availpup0", ResType::Utc}};
        wide.outerWorkingResources.emplace(
            ResourceId("inventory", ResType::Res),
            structured("INV ", {Gff::Field::newCExoString("Tag", "new-wide")}));
        wide.outerWorkingResources.emplace(
            ResourceId("repute", ResType::Fac),
            structured("FAC ", {Gff::Field::newCExoString("Tag", "new-wide")}));
        if (gameId == GameID::TSL) {
            wide.outerWorkingResources.emplace(
                ResourceId("pc", ResType::Utc), structured("UTC "));
            wide.outerWorkingResources.emplace(
                ResourceId("availnpc0", ResType::Utc), structured("UTC "));
            wide.outerWorkingResources.emplace(
                ResourceId("availpup0", ResType::Utc), structured("UTC "));
        }
        auto loose = looseFiles(gameId);
        wide.looseSlotResources.emplace(
            ResourceId("globalvars", ResType::Res), loose.at("GLOBALVARS.res"));
        wide.looseSlotResources.emplace(
            ResourceId("partytable", ResType::Res), loose.at("PARTYTABLE.res"));
        wide.looseSlotResources.emplace(
            ResourceId("savenfo", ResType::Res), loose.at("savenfo.res"));
        for (const auto &[id, bytes] : wide.looseSlotResources) {
            wide.semanticResources.emplace(id, decode(bytes));
        }
        for (const auto &[id, bytes] : wide.outerWorkingResources) {
            wide.semanticResources.emplace(id, decode(bytes));
        }
    }

    SaveSlotPackageInput input(
        const SaveSlotDescriptor &target,
        std::optional<ByteBuffer> screenshot = std::nullopt) const {
        SaveSlotPackageInput result;
        result.committedWorkingState = source;
        result.currentModule = module;
        result.saveWide = wide;
        result.target = target;
        result.screenshot = std::move(screenshot);
        return result;
    }

    /** An autosave on the way into a module: no state for it, and the player in the player info given, if any. */
    SaveSlotPackageInput autosave(
        const SaveSlotDescriptor &target,
        const std::optional<ByteBuffer> &info,
        const std::string &lastModule = "module_b") const {
        auto result = input(target);
        result.currentModule.reset();
        result.saveWide.moduleName = lastModule;
        auto params = Gff::Builder()
                          .field(Gff::Field::newCExoString("STARTWAYPOINT", "*"))
                          .build();
        auto nfo = structured("NFO ", {
            Gff::Field::newCExoString("LASTMODULE", lastModule),
            Gff::Field::newCExoString("AREANAME", "Human-readable area"),
            Gff::Field::newStruct("AUTOSAVEPARAMS", params)});
        result.saveWide.looseSlotResources[ResourceId("savenfo", ResType::Res)] = nfo;
        result.saveWide.semanticResources[ResourceId("savenfo", ResType::Res)] = decode(nfo);
        if (info) {
            result.saveWide.looseSlotResources.emplace(ResourceId("pifo", ResType::Ifo), *info);
            result.saveWide.semanticResources.emplace(ResourceId("pifo", ResType::Ifo), decode(*info));
        }
        return result;
    }
};

ByteBuffer playerInfo(bool primary = true) {
    auto player = Gff::Builder().type(0xbead)
                      .field(Gff::Field::newCExoString("Tag", "player"))
                      .field(Gff::Field::newByte("Mod_IsPrimaryPlr", primary))
                      .build();
    return encode("IFO ", *root({Gff::Field::newList("Mod_PlayerList", {player})}));
}

bool hasTransactionArtifact(const std::filesystem::path &parent) {
    for (const auto &entry : std::filesystem::directory_iterator(parent)) {
        if (entry.path().filename().string().find(".save-") != std::string::npos) {
            return true;
        }
    }
    return false;
}

/** A change to a file of a save, made while the save is being written. */
struct Damage {
    std::string what;
    std::string file;
    /**
     * The bytes to look for in the file, and those to look for from there on,
     * whose first is changed. With none of the latter the file gains a byte.
     */
    ByteBuffer within;
    std::string text;

    ByteBuffer applied(ByteBuffer bytes) const {
        if (text.empty()) {
            bytes.push_back('X');
            return bytes;
        }
        auto from = std::search(bytes.begin(), bytes.end(), within.begin(), within.end());
        auto place = std::search(from, bytes.end(), text.begin(), text.end());
        if (place == bytes.end()) {
            ADD_FAILURE() << "nothing to change: " << what;
            return bytes;
        }
        *place = 'X';
        return bytes;
    }
};

// A module's GIT without its signature can't be parsed. The rest load as well
// as they did before.
std::vector<Damage> damages() {
    return {
        {"inactive module", "SAVEGAME.sav", moduleBytes("area_a", 10, 20, "inactive-a"), "GIT V3.2"},
        {"active module", "SAVEGAME.sav", moduleBytes("area_b", 20, 31, "new-active"), "GIT V3.2"},
        {"unknown resource", "SAVEGAME.sav", {}, "preserve"},
        {"passthrough file", "journal.log", {}, "ok"},
        {"end of a large file", "large.log", {}, "end"},
        {"longer file", "SAVEGAME.sav", {}, ""},
    };
}

/** What came of a save with a file changed while it was written. */
struct DamagedSave {
    PreparedSave prepared;
    SaveSlotDescriptor target;
    std::optional<ByteBuffer> oldArchive;
    SaveSlotPublishResult result;
    /** Whether the save had as many steps as the damage waited for. */
    bool damaged {false};
    /** Whether the save had taken its place by then. */
    bool inPlace {false};

    // The file is changed at the given step, counted from 1, and put right
    // again at the step after it if so told.
    DamagedSave(GameID gameId, bool overwrite, const Damage &damage, int atStep, bool putRight, bool parsedBefore = false) :
        prepared(gameId), target(descriptor(prepared.rootDirectory.path / "slot")) {
        if (overwrite) {
            oldArchive = outerBytes(moduleBytes("area_b", 20, 30, "old"), "old");
            makeSlot(target, *oldArchive);
        }
        auto input = prepared.input(target);
        input.loosePassthrough.emplace("journal.log", ByteBuffer {'o', 'k'});
        if (parsedBefore) {
            input.parsedWorkingState = prepared.source;
        }
        ByteBuffer large(200 * 1024, '.');
        large.insert(large.end(), {'e', 'n', 'd'});
        input.loosePassthrough.emplace("large.log", std::move(large));
        int step = 0;
        std::filesystem::path file;
        ByteBuffer whole;
        input.onStep = [&]() {
            ++step;
            if (step == atStep) {
                auto directory = target.directory;
                inPlace = true;
                for (const auto &entry : std::filesystem::directory_iterator(prepared.rootDirectory.path)) {
                    if (entry.path().filename().string().find(".save-staging-") != std::string::npos) {
                        directory = entry.path();
                        inPlace = false;
                    }
                }
                file = directory / damage.file;
                whole = readBytes(file);
                writeBytes(file, damage.applied(whole));
                damaged = true;
            } else if (step == atStep + 1 && putRight) {
                writeBytes(std::filesystem::exists(file) ? file : target.directory / damage.file, whole);
            }
        };
        result = SaveSlotPublisher().publish(std::move(input));
    }

    // A save that is refused leaves the slot as it was.
    void expectRefused() const {
        EXPECT_FALSE(result);
        EXPECT_FALSE(result.committedWorkingState);
        if (inPlace) {
            EXPECT_EQ(result.error, SaveSlotPublishError::PublishedValidationFailure);
        }
        EXPECT_EQ(std::filesystem::exists(target.directory), oldArchive.has_value());
        if (oldArchive) {
            EXPECT_TRUE(readBytes(target.archive) == *oldArchive);
        }
        EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
    }

    // What the game goes on with is what is on disk, to the byte.
    void expectKept() const {
        ASSERT_TRUE(result) << result.message;
        const SaveWorkingState onDisk(target.archive);
        ASSERT_EQ(result.committedWorkingState->resourceIds(), onDisk.resourceIds());
        for (const auto &id : onDisk.resourceIds()) {
            EXPECT_TRUE(result.committedWorkingState->find(id)->data == onDisk.find(id)->data) << id.string();
        }
        EXPECT_EQ(readBytes(target.directory / "journal.log"), (ByteBuffer {'o', 'k'}));
        EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
    }
};

} // namespace

TEST(SaveSlotPublisher, publishes_k1_slot_with_deterministic_outer_topology) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "slot-k1");
    auto input = prepared.input(target, tga());
    input.loosePassthrough.emplace("journal.log", ByteBuffer {'o', 'k'});

    auto result = SaveSlotPublisher().publish(std::move(input));

    ASSERT_TRUE(result) << result.message;
    EXPECT_FALSE(result.cleanupPending);
    EXPECT_EQ(result.manifest.gameId, GameID::KotOR);
    EXPECT_TRUE(result.manifest.screenshotPresent);
    EXPECT_EQ(result.manifest.nestedModuleCount, 3);
    EXPECT_TRUE(result.committedWorkingState->contains({"module_a", ResType::Sav}));
    EXPECT_TRUE(result.committedWorkingState->contains({"module_b", ResType::Sav}));
    EXPECT_TRUE(result.committedWorkingState->contains({"module_c", ResType::Sav}));
    EXPECT_FALSE(result.committedWorkingState->contains({"module_b", ResType::Rsv}));
    EXPECT_TRUE(result.committedWorkingState->contains({"module_c", ResType::Rsv}));
    EXPECT_TRUE(result.committedWorkingState->contains({"extension", ResType::Txt}));
    EXPECT_FALSE(result.committedWorkingState->contains({"pc", ResType::Utc}));
    EXPECT_EQ(readBytes(target.directory / "journal.log"), (ByteBuffer {'o', 'k'}));
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

// Whoever saves can show it is still at work while the modules are checked, and
// once more before the last look at the save in its place.
TEST(SaveSlotPublisher, tells_of_its_steps_as_it_checks_each_module_and_before_its_last_look) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "slot-told");
    auto input = prepared.input(target);
    int before = 0;
    int after = 0;
    input.onStep = [&]() {
        ++(std::filesystem::exists(target.directory) ? after : before);
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    ASSERT_TRUE(result) << result.message;
    const int modules = 3;
    EXPECT_GE(before, modules);
    EXPECT_GE(after, 1);
}

// A saved module is parsed again only once it has been stored anew, and the
// current one with every save.
TEST(SaveSlotPublisher, saved_module_parsed_before_is_not_parsed_again_until_it_is_stored_anew) {
    PreparedSave prepared;
    auto storedAnew = [&prepared](ByteBuffer bytes) {
        auto candidate = SaveWorkingStateCandidate::fromCommitted(prepared.source);
        candidate.replaceModule({"module_a", ResType::Sav}, std::move(bytes));
        return candidate.freeze();
    };
    int slots = 0;
    int steps = 0;
    auto publish = [&](std::shared_ptr<const SaveWorkingState> committed, std::shared_ptr<const SaveWorkingState> parsed) {
        auto input = prepared.input(descriptor(prepared.rootDirectory.path / ("slot-" + std::to_string(++slots))));
        input.committedWorkingState = std::move(committed);
        input.parsedWorkingState = std::move(parsed);
        steps = 0;
        input.onStep = [&steps]() { ++steps; };
        return SaveSlotPublisher().publish(std::move(input));
    };

    ASSERT_TRUE(publish(prepared.source, nullptr));
    const int allParsed = steps;

    auto result = publish(prepared.source, prepared.source);
    ASSERT_TRUE(result) << result.message;
    EXPECT_EQ(result.manifest.nestedModuleCount, 3);
    EXPECT_EQ(steps, allParsed - 2);

    ASSERT_TRUE(publish(storedAnew(moduleBytes("area_a", 10, 20, "inactive-a")), prepared.source));
    EXPECT_EQ(steps, allParsed - 1);

    EXPECT_FALSE(publish(storedAnew({'n', 'o', 't', 'm', 'o', 'd'}), prepared.source));
}

TEST(SaveSlotPublisher, publishes_k2_party_repository_topology_without_screenshot) {
    PreparedSave prepared(GameID::TSL);
    auto target = descriptor(prepared.rootDirectory.path / "slot-k2");

    auto result = SaveSlotPublisher().publish(prepared.input(target));

    ASSERT_TRUE(result) << result.message;
    EXPECT_EQ(result.manifest.gameId, GameID::TSL);
    EXPECT_FALSE(result.manifest.screenshotPresent);
    EXPECT_FALSE(std::filesystem::exists(target.directory / "Screen.tga"));
    EXPECT_TRUE(result.committedWorkingState->contains({"pc", ResType::Utc}));
    EXPECT_TRUE(result.committedWorkingState->contains({"availnpc0", ResType::Utc}));
    EXPECT_TRUE(result.committedWorkingState->contains({"availpup0", ResType::Utc}));
}

TEST(SaveSlotPublisher, same_slot_overwrite_keeps_old_detached_state_alive) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "same-slot");
    auto oldActive = moduleBytes("area_b", 20, 30, "same-slot-old");
    ByteBuffer transitionBytes {'t', 'r', 'a', 'n', 's', 'i', 't', 'i', 'o', 'n'};
    makeSlot(target, outerBytes(oldActive, "old-target"), true);
    auto oldState = std::make_shared<const SaveWorkingState>(target.archive);
    std::shared_ptr<const SaveWorkingState> normalizedState;
    {
        auto transition = SaveWorkingStateCandidate::fromCommitted(oldState);
        transition.put({"transition-only", ResType::Txt}, transitionBytes);
        transition.erase({"extension", ResType::Txt});
        normalizedState = transition.freeze();
    }
    std::weak_ptr<const SaveWorkingState> normalizedLifetime = normalizedState;
    auto input = prepared.input(target);
    input.committedWorkingState = normalizedState;

    auto result = SaveSlotPublisher().publish(std::move(input));

    ASSERT_TRUE(result) << result.message;
    normalizedState.reset();
    EXPECT_TRUE(normalizedLifetime.expired());
    ASSERT_TRUE(oldState->find({"module_b", ResType::Sav}));
    EXPECT_EQ(oldState->find({"module_b", ResType::Sav})->data, oldActive);
    EXPECT_EQ(result.committedWorkingState->find({"module_b", ResType::Sav})->data,
              prepared.module.archiveBytes);
    EXPECT_EQ(result.committedWorkingState->find({"transition-only", ResType::Txt})->data,
              transitionBytes);
    EXPECT_FALSE(result.committedWorkingState->contains({"extension", ResType::Txt}));
    auto oldInventory = oldState->find({"inventory", ResType::Res})->data;
    auto newInventory = result.committedWorkingState
                            ->find({"inventory", ResType::Res})->data;
    EXPECT_NE(oldInventory, newInventory);
    EXPECT_NE(result.committedWorkingState.get(), oldState.get());
    EXPECT_FALSE(std::filesystem::exists(target.directory / "Screen.tga"));
    oldState.reset();
    EXPECT_EQ(result.committedWorkingState->find({"inventory", ResType::Res})->data,
              newInventory);
}

TEST(SaveSlotPublisher, overwrite_never_leaks_unrequested_target_files) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "unrelated-target");
    makeSlot(target, outerBytes(
        moduleBytes("area_b", 20, 30, "target"), "target"), true, true);

    auto result = SaveSlotPublisher().publish(prepared.input(target));

    ASSERT_TRUE(result) << result.message;
    EXPECT_FALSE(std::filesystem::exists(target.directory / "target-only.bin"));
    EXPECT_FALSE(std::filesystem::exists(target.directory / "Screen.tga"));
}

TEST(SaveSlotPublisher, rejects_managed_or_unsafe_passthrough_before_writing) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "bad-passthrough");
    auto input = prepared.input(target);
    input.loosePassthrough.emplace("../escape.bin", ByteBuffer {'x'});

    auto result = SaveSlotPublisher().publish(std::move(input));

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error, SaveSlotPublishError::InvalidInput);
    EXPECT_FALSE(std::filesystem::exists(target.directory));
}

TEST(SaveSlotPublisher, overlapping_same_process_publication_reports_busy) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "busy-target");
    SaveSlotPublishResult nested;
    auto input = prepared.input(target);
    input.failureInjector = [&](SaveSlotPublishCheckpoint checkpoint) {
        if (checkpoint == SaveSlotPublishCheckpoint::AfterOuterPackaging) {
            nested = SaveSlotPublisher().publish(prepared.input(target));
        }
        return false;
    };

    auto outer = SaveSlotPublisher().publish(std::move(input));

    ASSERT_TRUE(outer) << outer.message;
    EXPECT_FALSE(nested);
    EXPECT_EQ(nested.error, SaveSlotPublishError::Busy);
}

TEST(SaveSlotPublisher, prepublication_failures_leave_target_unchanged) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "pre-failure");
    auto oldArchive = outerBytes(
        moduleBytes("area_b", 20, 30, "old"), "old");
    makeSlot(target, oldArchive);
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::DuringCandidateWrite;
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error, SaveSlotPublishError::CandidateWriteFailure);
    EXPECT_EQ(readBytes(target.archive), oldArchive);
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

TEST(SaveSlotPublisher, packaging_and_candidate_validation_failures_are_pretarget) {
    for (auto checkpoint : {
             SaveSlotPublishCheckpoint::AfterOuterPackaging,
             SaveSlotPublishCheckpoint::BeforeCandidateValidation}) {
        PreparedSave prepared;
        auto target = descriptor(
            prepared.rootDirectory.path /
            ("pretarget-" + std::to_string(static_cast<int>(checkpoint))));
        auto oldArchive = outerBytes(
            moduleBytes("area_b", 20, 30, "old"), "old");
        makeSlot(target, oldArchive);
        auto input = prepared.input(target);
        input.failureInjector = [checkpoint](SaveSlotPublishCheckpoint value) {
            return value == checkpoint;
        };

        auto result = SaveSlotPublisher().publish(std::move(input));

        EXPECT_FALSE(result);
        EXPECT_EQ(readBytes(target.archive), oldArchive);
        EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
        EXPECT_TRUE(
            result.error == SaveSlotPublishError::PackagingFailure ||
            result.error == SaveSlotPublishError::CandidateValidationFailure);
    }
}

TEST(SaveSlotPublisher, rejects_missing_required_outer_resource_and_bad_module) {
    PreparedSave prepared;
    auto missingTarget = descriptor(prepared.rootDirectory.path / "missing-required");
    auto missing = prepared.input(missingTarget);
    missing.saveWide.outerWorkingResources.erase({"inventory", ResType::Res});
    missing.saveWide.semanticResources.erase({"inventory", ResType::Res});

    auto missingResult = SaveSlotPublisher().publish(std::move(missing));

    EXPECT_FALSE(missingResult);
    EXPECT_EQ(missingResult.error, SaveSlotPublishError::InvalidInput);
    EXPECT_FALSE(std::filesystem::exists(missingTarget.directory));

    auto badTarget = descriptor(prepared.rootDirectory.path / "bad-module");
    auto bad = prepared.input(badTarget);
    bad.currentModule->archiveBytes = {'n', 'o', 't', 'm', 'o', 'd'};
    auto badResult = SaveSlotPublisher().publish(std::move(bad));
    EXPECT_FALSE(badResult);
    EXPECT_EQ(badResult.error, SaveSlotPublishError::InvalidInput);
    EXPECT_FALSE(std::filesystem::exists(badTarget.directory));
}

TEST(SaveSlotPublisher, template_world_save_lists_its_player_in_the_player_info) {
    PreparedSave prepared;
    // An autosave taken on the way into a module has no state for it: the
    // player comes from the player info instead.
    auto saved = prepared.autosave(descriptor(prepared.rootDirectory.path / "template"), playerInfo());
    auto target = saved.target;
    auto result = SaveSlotPublisher().publish(std::move(saved));

    ASSERT_TRUE(result) << result.message;
    ASSERT_TRUE(std::filesystem::exists(target.directory / "pifo.ifo"));
    auto written = decode(readBytes(target.directory / "pifo.ifo"));
    ASSERT_EQ(1u, written->getList("Mod_PlayerList").size());
    EXPECT_EQ("player", written->getList("Mod_PlayerList").front()->getString("Tag"));

    // Without the player info, or with a player that is not the primary one,
    // nothing is written.
    for (auto [name, info] : {std::pair {"no-info", std::optional<ByteBuffer>()},
                              std::pair {"not-primary", std::optional(playerInfo(false))}}) {
        SCOPED_TRACE(name);
        auto rejected = prepared.autosave(descriptor(prepared.rootDirectory.path / name), info);
        auto rejectedTarget = rejected.target;
        auto rejectedResult = SaveSlotPublisher().publish(std::move(rejected));
        EXPECT_FALSE(rejectedResult);
        EXPECT_EQ(rejectedResult.error, SaveSlotPublishError::InvalidInput);
        EXPECT_FALSE(std::filesystem::exists(rejectedTarget.directory));
    }
}

TEST(SaveSlotPublisher, postbackup_failure_rolls_back_old_target) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "postbackup-failure");
    auto oldArchive = outerBytes(
        moduleBytes("area_b", 20, 30, "old"), "old");
    makeSlot(target, oldArchive);
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::AfterTargetBackup;
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    EXPECT_FALSE(result);
    EXPECT_EQ(readBytes(target.archive), oldArchive);
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

TEST(SaveSlotPublisher, invalid_published_target_is_rejected_and_old_target_restored) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "corrupt-published");
    auto oldArchive = outerBytes(
        moduleBytes("area_b", 20, 30, "old"), "old");
    makeSlot(target, oldArchive);
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::CorruptPublishedTarget;
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error, SaveSlotPublishError::PublishedValidationFailure);
    EXPECT_EQ(readBytes(target.archive), oldArchive);
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

// Whichever file it is, whether or not what is left would load, and however
// late: the save is refused, and the slot is as it was.
TEST(SaveSlotPublisher, file_changed_at_any_step_of_the_save_restores_the_slot) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        for (bool overwrite : {true, false}) {
            for (const auto &damage : damages()) {
                bool inPlace = false;
                for (int step = 1;; ++step) {
                    SCOPED_TRACE(damage.what + " at step " + std::to_string(step) + (overwrite ? ", over a save" : ", in a new slot"));
                    DamagedSave save(gameId, overwrite, damage, step, false);
                    if (!save.damaged) {
                        break;
                    }
                    inPlace |= save.inPlace;
                    save.expectRefused();
                }
                EXPECT_TRUE(inPlace);
            }
        }
    }
}

TEST(SaveSlotPublisher, saved_module_parsed_before_is_compared_as_any_other) {
    const auto damage = damages().front();
    bool inPlace = false;
    for (int step = 1;; ++step) {
        SCOPED_TRACE(step);
        DamagedSave save(GameID::KotOR, true, damage, step, false, true);
        if (!save.damaged) {
            break;
        }
        inPlace |= save.inPlace;
        save.expectRefused();
    }
    EXPECT_TRUE(inPlace);
}

// A file that is right again by the time it is compared was not right when it
// was read for the game to go on with, unless that was the same read.
TEST(SaveSlotPublisher, file_changed_and_put_right_during_the_save_never_reaches_the_game) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        for (bool overwrite : {true, false}) {
            for (const auto &damage : damages()) {
                for (int step = 1;; ++step) {
                    SCOPED_TRACE(damage.what + " at step " + std::to_string(step) + (overwrite ? ", over a save" : ", in a new slot"));
                    DamagedSave save(gameId, overwrite, damage, step, true);
                    if (!save.damaged) {
                        break;
                    }
                    if (save.result) {
                        save.expectKept();
                    } else {
                        save.expectRefused();
                    }
                }
            }
        }
    }
}

TEST(SaveSlotPublisher, recovery_handles_candidate_backup_and_published_phases) {
    for (auto checkpoint : {
             SaveSlotPublishCheckpoint::AfterCandidateValidation,
             SaveSlotPublishCheckpoint::AfterTargetBackup,
             SaveSlotPublishCheckpoint::AfterTargetPublish}) {
        PreparedSave prepared;
        auto target = descriptor(
            prepared.rootDirectory.path /
            ("recovery-" + std::to_string(static_cast<int>(checkpoint))));
        auto oldArchive = outerBytes(
            moduleBytes("area_b", 20, 30, "old"), "old");
        makeSlot(target, oldArchive);
        auto input = prepared.input(target);
        input.leaveRecoveryStateOnInjectedFailure = true;
        input.failureInjector = [checkpoint](SaveSlotPublishCheckpoint value) {
            return value == checkpoint;
        };
        auto interrupted = SaveSlotPublisher().publish(std::move(input));
        EXPECT_FALSE(interrupted);
        EXPECT_TRUE(hasTransactionArtifact(prepared.rootDirectory.path));

        auto recovered = SaveSlotPublisher().recover(target);

        ASSERT_TRUE(recovered) << recovered.message;
        EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
        auto active = recovered.committedWorkingState->find(
            {"module_b", ResType::Sav});
        ASSERT_TRUE(active);
        if (checkpoint == SaveSlotPublishCheckpoint::AfterTargetPublish) {
            EXPECT_EQ(active->data, prepared.module.archiveBytes);
        } else {
            EXPECT_EQ(readBytes(target.archive), oldArchive);
        }
    }
}

TEST(SaveSlotPublisher, cleanup_failure_is_durable_and_recoverable) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "cleanup-pending");
    makeSlot(target, outerBytes(
        moduleBytes("area_b", 20, 30, "old"), "old"));
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::BeforeBackupCleanup;
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    ASSERT_TRUE(result) << result.message;
    EXPECT_EQ(result.error, SaveSlotPublishError::CleanupFailure);
    EXPECT_TRUE(result.cleanupPending);
    EXPECT_EQ(result.committedWorkingState->find({"module_b", ResType::Sav})->data,
              prepared.module.archiveBytes);
    EXPECT_TRUE(hasTransactionArtifact(prepared.rootDirectory.path));

    auto recovered = SaveSlotPublisher().recover(target);
    ASSERT_TRUE(recovered) << recovered.message;
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

TEST(SaveSlotPublisher, stale_marker_with_valid_target_is_cleaned_safely) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "stale-marker");
    makeSlot(target, outerBytes(
        moduleBytes("area_b", 20, 30, "old"), "old"));
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::BeforeBackupCleanup;
    };
    auto published = SaveSlotPublisher().publish(std::move(input));
    ASSERT_TRUE(published);
    ASSERT_TRUE(published.cleanupPending);
    for (const auto &entry :
         std::filesystem::directory_iterator(prepared.rootDirectory.path)) {
        if (entry.path().filename().string().find(".save-backup-") !=
            std::string::npos) {
            std::filesystem::remove_all(entry.path());
        }
    }

    auto recovered = SaveSlotPublisher().recover(target);

    ASSERT_TRUE(recovered) << recovered.message;
    EXPECT_EQ(recovered.committedWorkingState->find({"module_b", ResType::Sav})->data,
              prepared.module.archiveBytes);
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

// A new slot's save that does not pass the check, found after the game was
// ended, is all there is of the slot: it stays, and no longer blocks the slot.
TEST(SaveSlotPublisher, invalid_interrupted_new_slot_is_kept_as_all_there_is_of_the_slot) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "invalid-new-slot");
    auto input = prepared.input(target);
    input.leaveRecoveryStateOnInjectedFailure = true;
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::CorruptPublishedTarget;
    };
    auto interrupted = SaveSlotPublisher().publish(std::move(input));
    ASSERT_FALSE(interrupted);
    ASSERT_TRUE(std::filesystem::exists(target.directory));

    auto recovered = SaveSlotPublisher().recover(target);

    EXPECT_FALSE(recovered);
    EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
    EXPECT_NE(recovered.message.find("does not pass the check"), std::string::npos) << recovered.message;
    EXPECT_TRUE(std::filesystem::exists(target.archive));
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

// The same save, failing as it is made, is the failed save's own and goes.
TEST(SaveSlotPublisher, invalid_new_slot_is_removed_by_the_save_that_made_it) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "invalid-new-slot-failing");
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::CorruptPublishedTarget;
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error, SaveSlotPublishError::PublishedValidationFailure);
    EXPECT_FALSE(std::filesystem::exists(target.directory));
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

TEST(SaveSlotPublisher, malformed_marker_cannot_redirect_transaction_cleanup) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "marker-safety");
    makeSlot(target, outerBytes(
        moduleBytes("area_b", 20, 30, "old"), "old"));
    auto input = prepared.input(target);
    input.leaveRecoveryStateOnInjectedFailure = true;
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::AfterCandidateValidation;
    };
    ASSERT_FALSE(SaveSlotPublisher().publish(std::move(input)));
    auto victim = prepared.rootDirectory.path / "do-not-remove";
    std::filesystem::create_directory(victim);
    writeBytes(victim / "evidence.bin", {'s', 'a', 'f', 'e'});
    std::filesystem::path marker;
    for (const auto &entry :
         std::filesystem::directory_iterator(prepared.rootDirectory.path)) {
        if (entry.path().extension() == ".marker") marker = entry.path();
    }
    ASSERT_FALSE(marker.empty());
    auto markerBytes = readBytes(marker);
    auto markerText = std::string(markerBytes.begin(), markerBytes.end());
    auto first = markerText.find('\n');
    auto second = markerText.find('\n', first + 1);
    auto third = markerText.find('\n', second + 1);
    auto fourth = markerText.find('\n', third + 1);
    ASSERT_NE(fourth, std::string::npos);
    markerText.replace(third + 1, fourth - third - 1, "do-not-remove");
    writeBytes(marker, ByteBuffer(markerText.begin(), markerText.end()));

    auto recovered = SaveSlotPublisher().recover(target);

    EXPECT_FALSE(recovered);
    EXPECT_EQ(recovered.error, SaveSlotPublishError::RecoveryFailure);
    EXPECT_TRUE(std::filesystem::exists(victim / "evidence.bin"));
    EXPECT_TRUE(std::filesystem::exists(target.archive));
}

namespace {

/** Leaves the save \p input unfinished at \p checkpoint, as ending the game there would. */
void interruptAt(SaveSlotPackageInput input, SaveSlotPublishCheckpoint checkpoint) {
    input.leaveRecoveryStateOnInjectedFailure = true;
    input.failureInjector = [checkpoint](SaveSlotPublishCheckpoint value) {
        return value == checkpoint;
    };
    auto result = SaveSlotPublisher().publish(std::move(input));
    // Once only the clearing up is left, the save is made.
    ASSERT_EQ(static_cast<bool>(result), checkpoint == SaveSlotPublishCheckpoint::BeforeBackupCleanup) << result.message;
}

void interruptSaveAt(const PreparedSave &prepared, const SaveSlotDescriptor &target, SaveSlotPublishCheckpoint checkpoint) {
    interruptAt(prepared.input(target), checkpoint);
}

std::vector<std::filesystem::path> transactionFolders(const std::filesystem::path &parent, const std::string &kind) {
    std::vector<std::filesystem::path> result;
    for (const auto &entry : std::filesystem::directory_iterator(parent)) {
        if (entry.path().filename().string().find(".save-" + kind + "-") != std::string::npos) {
            result.push_back(entry.path());
        }
    }
    return result;
}

/** The marker of an unfinished save in \p saves, the first in no order, or an empty path. */
std::filesystem::path markerIn(const std::filesystem::path &saves) {
    for (const auto &entry : std::filesystem::directory_iterator(saves)) {
        if (entry.path().extension() == ".marker") {
            return entry.path();
        }
    }
    return {};
}

/** Takes away the right to read \p file, and tells whether that keeps it from being opened. */
bool shut(const std::filesystem::path &file) {
    std::filesystem::permissions(file, std::filesystem::perms::none);
    return !std::ifstream(file).is_open();
}

ByteBuffer oldArchiveBytes() {
    return outerBytes(moduleBytes("area_b", 20, 30, "old"), "old");
}

} // namespace

// The game was ended between any two steps of a save over another: when it
// next starts the slot holds its old save if the new one had not taken its
// place or does not pass the check, and the new one otherwise. Nothing of the
// save is left beside it, and a second look finds nothing to do.
TEST(SaveSlotPublisher, unfinished_saves_are_settled_when_the_game_starts) {
    for (auto checkpoint : {
             SaveSlotPublishCheckpoint::AfterCandidateValidation,
             SaveSlotPublishCheckpoint::AfterTargetBackup,
             SaveSlotPublishCheckpoint::AfterTargetPublish,
             SaveSlotPublishCheckpoint::CorruptPublishedTarget}) {
        SCOPED_TRACE(static_cast<int>(checkpoint));
        PreparedSave prepared;
        const auto &saves = prepared.rootDirectory.path;
        auto target = descriptor(saves / "000002 - Game1");
        makeSlot(target, oldArchiveBytes());
        interruptSaveAt(prepared, target, checkpoint);
        ASSERT_TRUE(hasTransactionArtifact(saves));

        auto report = SaveSlotPublisher().recoverPending(saves);

        EXPECT_EQ(report.size(), 1u);
        EXPECT_FALSE(hasTransactionArtifact(saves));
        if (checkpoint == SaveSlotPublishCheckpoint::AfterTargetPublish) {
            auto state = std::make_shared<const SaveWorkingState>(target.archive);
            EXPECT_EQ(state->find({"module_b", ResType::Sav})->data, prepared.module.archiveBytes);
        } else {
            EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
        }
        EXPECT_TRUE(SaveSlotPublisher().recoverPending(saves).empty());
        EXPECT_TRUE(SaveSlotPublisher().publish(prepared.input(target)));
    }
}

// The old save is the player's, whatever made it: one the check a new save is
// put to would not pass is put back all the same.
TEST(SaveSlotPublisher, old_save_the_check_would_not_pass_is_put_back_all_the_same) {
    for (auto checkpoint : {
             SaveSlotPublishCheckpoint::AfterCandidateValidation,
             SaveSlotPublishCheckpoint::AfterTargetBackup}) {
        SCOPED_TRACE(static_cast<int>(checkpoint));
        PreparedSave prepared;
        auto target = descriptor(prepared.rootDirectory.path / "old-of-another-make");
        makeSlot(target, oldArchiveBytes());
        const ByteBuffer notAGff {'n', 'o', 't', ' ', 'a', ' ', 'G', 'F', 'F'};
        writeBytes(target.directory / "savenfo.res", notAGff);
        interruptSaveAt(prepared, target, checkpoint);

        auto recovered = SaveSlotPublisher().recover(target);

        EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
        EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
        EXPECT_EQ(readBytes(target.directory / "savenfo.res"), notAGff);
        EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
    }
}

// Recovery ended in its turn, with the old save beside its marker and no
// folder under the slot's name, is gone on with: the old save is put back.
TEST(SaveSlotPublisher, old_save_left_beside_its_marker_alone_is_put_back) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "backup-alone");
    makeSlot(target, oldArchiveBytes());
    interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::AfterTargetBackup);
    for (const auto &staging : transactionFolders(prepared.rootDirectory.path, "staging")) {
        std::filesystem::remove_all(staging);
    }
    ASSERT_FALSE(std::filesystem::exists(target.directory));

    auto recovered = SaveSlotPublisher().recover(target);

    EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
    EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
    EXPECT_TRUE(SaveSlotPublisher().publish(prepared.input(target)));
}

// A save that fails once the old save has been moved aside, as on a full
// disk, puts it back before it tells of the failure.
TEST(SaveSlotPublisher, save_failing_after_the_old_save_was_moved_aside_puts_it_back) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "fails-between-renames");
    makeSlot(target, oldArchiveBytes());
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) -> bool {
        if (checkpoint == SaveSlotPublishCheckpoint::AfterTargetBackup) {
            throw std::runtime_error("no room left");
        }
        return false;
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error, SaveSlotPublishError::TransactionFailure);
    EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
    EXPECT_FALSE(hasTransactionArtifact(prepared.rootDirectory.path));
}

// Once the new save is in place and has been read back whole it is the
// slot's, even if the marker of that cannot be written, as on a full disk.
TEST(SaveSlotPublisher, save_read_back_whole_is_kept_when_its_last_marker_cannot_be_written) {
    PreparedSave prepared;
    const auto &saves = prepared.rootDirectory.path;
    auto target = descriptor(saves / "last-marker-fails");
    makeSlot(target, oldArchiveBytes());
    auto input = prepared.input(target);
    std::filesystem::path blocked;
    input.onStep = [&]() {
        if (!blocked.empty() || transactionFolders(saves, "backup").empty() || !transactionFolders(saves, "staging").empty()) {
            return;
        }
        // The new save has taken its place: a folder where the next marker is written fails its writing.
        for (const auto &entry : std::filesystem::directory_iterator(saves)) {
            if (entry.path().extension() == ".marker") {
                blocked = entry.path();
                blocked += ".next";
            }
        }
        std::filesystem::create_directory(blocked);
    };

    auto result = SaveSlotPublisher().publish(std::move(input));

    ASSERT_FALSE(blocked.empty());
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(result.error, SaveSlotPublishError::CleanupFailure);
    EXPECT_TRUE(result.cleanupPending);
    auto archive = readBytes(target.archive);
    EXPECT_NE(archive, oldArchiveBytes());
    EXPECT_EQ(transactionFolders(saves, "backup").size(), 1u);
    EXPECT_EQ(SaveSlotPublisher().recoverPending(saves).size(), 1u);
    EXPECT_EQ(readBytes(target.archive), archive);
    EXPECT_FALSE(hasTransactionArtifact(saves));
}

// A save of a new slot left unfinished is all there is of the slot. It is
// kept where it was being written, and does not fail the next save of the
// slot.
TEST(SaveSlotPublisher, unfinished_save_of_a_new_slot_is_kept_and_does_not_fail_the_next) {
    PreparedSave prepared;
    auto target = descriptor(prepared.rootDirectory.path / "new-slot-unfinished");
    interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::AfterCandidateValidation);
    const auto unfinished = transactionFolders(prepared.rootDirectory.path, "staging");
    ASSERT_EQ(unfinished.size(), 1u);

    auto result = SaveSlotPublisher().publish(prepared.input(target));

    ASSERT_TRUE(result) << result.message;
    EXPECT_EQ(result.error, SaveSlotPublishError::None);
    EXPECT_TRUE(std::filesystem::exists(target.archive));
    EXPECT_EQ(transactionFolders(prepared.rootDirectory.path, "staging"), unfinished);
    EXPECT_TRUE(std::filesystem::exists(unfinished.front() / "SAVEGAME.sav"));
}

// An old save that cannot be removed, as when its folder may not be written
// to, does not fail the slot's later saves, and is not put back over them.
TEST(SaveSlotPublisher, old_save_that_cannot_be_removed_does_not_fail_later_saves) {
    PreparedSave prepared;
    const auto &saves = prepared.rootDirectory.path;
    auto target = descriptor(saves / "old-is-read-only");
    makeSlot(target, oldArchiveBytes());
    std::filesystem::permissions(target.directory, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
    auto first = SaveSlotPublisher().publish(prepared.input(target));
    auto backups = transactionFolders(saves, "backup");
    if (backups.empty()) {
        GTEST_SKIP() << "a folder that may not be written to can be removed here";
    }
    EXPECT_TRUE(first) << first.message;
    EXPECT_TRUE(first.cleanupPending);
    auto archive = readBytes(target.archive);

    EXPECT_EQ(SaveSlotPublisher().recover(target).error, SaveSlotPublishError::CleanupFailure) << "told, and tried again later";
    EXPECT_TRUE(SaveSlotPublisher().interrupted(target));
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) -> bool {
        if (checkpoint == SaveSlotPublishCheckpoint::DuringCandidateWrite) {
            throw std::runtime_error("no room left");
        }
        return false;
    };
    EXPECT_FALSE(SaveSlotPublisher().publish(std::move(input)));
    EXPECT_EQ(readBytes(target.archive), archive) << "a save that fails before its own marker leaves the slot alone";
    auto later = SaveSlotPublisher().publish(prepared.input(target));

    EXPECT_EQ(later.error, SaveSlotPublishError::None) << later.message;
    EXPECT_FALSE(SaveSlotPublisher().interrupted(target));
    EXPECT_EQ(transactionFolders(saves, "backup"), backups) << "kept, and told of at each start";
    std::filesystem::permissions(backups.front(), std::filesystem::perms::owner_all);
}

// Deleting a save settles what an unfinished save of its slot left, so that
// nothing of the slot stays out of sight and the slot can be saved to again.
TEST(SaveSlotPublisher, deleting_a_save_settles_what_an_unfinished_save_left) {
    PreparedSave prepared;
    const auto saves = prepared.rootDirectory.path / "saves";
    std::filesystem::create_directory(saves);
    auto target = descriptor(saves / "000002 - Game1");
    makeSlot(target, oldArchiveBytes());
    auto input = prepared.input(target);
    input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
        return checkpoint == SaveSlotPublishCheckpoint::BeforeBackupCleanup;
    };
    ASSERT_TRUE(SaveSlotPublisher().publish(std::move(input)));
    ASSERT_TRUE(hasTransactionArtifact(saves));

    // The list names the archive as the folder has it, whatever the case.
    EXPECT_TRUE(deleteSavedGame(prepared.rootDirectory.path, {target.directory, target.directory / "savegame.SAV"}));

    EXPECT_FALSE(std::filesystem::exists(target.directory));
    EXPECT_FALSE(hasTransactionArtifact(saves));
    auto again = SaveSlotPublisher().publish(prepared.input(target));
    EXPECT_TRUE(again) << again.message;
}

// Several slots, each left at another step, are settled in one look. Folders
// that no marker tells of may be all there is of a save: they are kept and
// told of, at every start.
TEST(SaveSlotPublisher, several_unfinished_saves_are_settled_and_what_no_marker_tells_of_is_kept) {
    PreparedSave prepared;
    const auto &saves = prepared.rootDirectory.path;
    auto first = descriptor(saves / "000002 - Game1");
    auto second = descriptor(saves / "000003 - Game2");
    auto third = descriptor(saves / "000004 - Game3");
    for (const auto &slot : {first, second, third}) {
        makeSlot(slot, oldArchiveBytes());
    }
    interruptSaveAt(prepared, first, SaveSlotPublishCheckpoint::AfterCandidateValidation);
    interruptSaveAt(prepared, second, SaveSlotPublishCheckpoint::AfterTargetBackup);
    interruptSaveAt(prepared, third, SaveSlotPublishCheckpoint::AfterTargetPublish);
    const auto strayStaging = saves / ".000005 - Game4.save-staging-0123456789abcdef0123456789abcdef";
    const auto strayBackup = saves / ".000006 - Game5.save-backup-0123456789abcdef0123456789abcdef";
    makeSlot(descriptor(strayStaging), oldArchiveBytes());
    makeSlot(descriptor(strayBackup), oldArchiveBytes());

    auto report = SaveSlotPublisher().recoverPending(saves);

    EXPECT_EQ(report.size(), 5u);
    EXPECT_EQ(readBytes(first.archive), oldArchiveBytes());
    EXPECT_EQ(readBytes(second.archive), oldArchiveBytes());
    EXPECT_NE(readBytes(third.archive), oldArchiveBytes());
    EXPECT_EQ(transactionFolders(saves, "staging"), std::vector<std::filesystem::path> {strayStaging});
    EXPECT_EQ(transactionFolders(saves, "backup"), std::vector<std::filesystem::path> {strayBackup});
    EXPECT_EQ(readBytes(strayStaging / "SAVEGAME.sav"), oldArchiveBytes());
    EXPECT_EQ(readBytes(strayBackup / "SAVEGAME.sav"), oldArchiveBytes());

    auto secondLook = SaveSlotPublisher().recoverPending(saves);

    EXPECT_EQ(secondLook.size(), 2u);
    EXPECT_TRUE(std::filesystem::exists(strayStaging));
    EXPECT_TRUE(std::filesystem::exists(strayBackup));
}

// A marker that is read and is no marker of its slot names no folders to act
// on. It is set aside, so that it does not fail every later save of the slot,
// and it and the folders are kept, whether found at the start or by a save.
TEST(SaveSlotPublisher, damaged_marker_is_set_aside_and_the_folders_kept) {
    const std::vector<std::pair<std::string, std::function<std::string(std::string)>>> damaged {
        {"empty", [](std::string) { return std::string(); }},
        {"cut off before the old save's name", [](std::string text) { return text.substr(0, text.rfind('.')); }},
        {"another slot's", [](std::string text) { return boost::replace_all_copy(text, "Game1", "Game2"); }},
    };
    for (const auto &[what, damage] : damaged) {
        for (bool atStart : {true, false}) {
            SCOPED_TRACE(what + (atStart ? ", at the start" : ", by a save"));
            PreparedSave prepared;
            const auto &saves = prepared.rootDirectory.path;
            auto target = descriptor(saves / "000002 - Game1");
            makeSlot(target, oldArchiveBytes());
            interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::AfterTargetBackup);
            const auto marker = markerIn(saves);
            const auto whole = readBytes(marker);
            const auto text = damage(std::string(whole.begin(), whole.end()));
            const ByteBuffer left(text.begin(), text.end());
            writeBytes(marker, left);

            if (atStart) {
                EXPECT_EQ(SaveSlotPublisher().recoverPending(saves).size(), 3u);
            } else {
                EXPECT_EQ(SaveSlotPublisher().publish(prepared.input(target)).error, SaveSlotPublishError::RecoveryFailure);
            }

            EXPECT_TRUE(markerIn(saves).empty());
            int kept = 0;
            for (const auto &entry : std::filesystem::directory_iterator(saves)) {
                if (entry.path().filename().string().find(".marker.damaged-") != std::string::npos) {
                    ++kept;
                    EXPECT_EQ(readBytes(entry.path()), left);
                }
            }
            EXPECT_EQ(kept, 1);
            const auto backups = transactionFolders(saves, "backup");
            ASSERT_EQ(backups.size(), 1u);
            EXPECT_EQ(readBytes(backups.front() / "SAVEGAME.sav"), oldArchiveBytes());
            EXPECT_EQ(transactionFolders(saves, "staging").size(), 1u);
            auto later = SaveSlotPublisher().publish(prepared.input(target));
            EXPECT_TRUE(later) << later.message;
            EXPECT_EQ(transactionFolders(saves, "backup"), backups);
        }
    }
}

// A marker that cannot be opened may be good. It and the slot stay as they
// are, whoever asks, the other slots are settled, and the slot is settled once
// the marker opens again.
TEST(SaveSlotPublisher, marker_that_cannot_be_opened_is_left_for_another_try) {
    PreparedSave prepared;
    const auto saves = prepared.rootDirectory.path / "saves";
    std::filesystem::create_directory(saves);
    auto target = descriptor(saves / "000002 - Game1");
    auto other = descriptor(saves / "000003 - Game2");
    makeSlot(target, oldArchiveBytes());
    makeSlot(other, oldArchiveBytes());
    interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::AfterTargetPublish);
    const auto marker = markerIn(saves);
    interruptSaveAt(prepared, other, SaveSlotPublishCheckpoint::AfterTargetBackup);
    const auto archive = readBytes(target.archive);
    const auto backup = transactionFolders(saves, "backup");
    if (!shut(marker)) {
        GTEST_SKIP() << "a file cannot be kept from being opened here";
    }

    EXPECT_EQ(SaveSlotPublisher().recoverPending(saves).size(), 3u) << "the marker, the other slot, the old save kept";
    EXPECT_EQ(SaveSlotPublisher().recover(target).error, SaveSlotPublishError::RecoveryFailure);
    EXPECT_FALSE(SaveSlotPublisher().publish(prepared.input(target)));
    EXPECT_FALSE(deleteSavedGame(prepared.rootDirectory.path, target));

    EXPECT_EQ(readBytes(other.archive), oldArchiveBytes());
    EXPECT_TRUE(std::filesystem::exists(marker));
    EXPECT_EQ(readBytes(target.archive), archive);
    EXPECT_EQ(transactionFolders(saves, "backup").size(), 1u);
    std::filesystem::permissions(marker, std::filesystem::perms::owner_all);
    auto recovered = SaveSlotPublisher().recover(target);
    EXPECT_TRUE(recovered) << recovered.message;
    EXPECT_EQ(readBytes(target.archive), archive);
    EXPECT_FALSE(hasTransactionArtifact(saves));
}

// A new save in the slot that cannot be read now is not taken for one that
// does not pass the check: neither it nor the old save goes.
TEST(SaveSlotPublisher, new_save_that_cannot_be_opened_is_not_judged) {
    for (auto checkpoint : {SaveSlotPublishCheckpoint::AfterTargetPublish, SaveSlotPublishCheckpoint::BeforeBackupCleanup}) {
        SCOPED_TRACE(static_cast<int>(checkpoint));
        PreparedSave prepared;
        const auto &saves = prepared.rootDirectory.path;
        auto target = descriptor(saves / "new-is-shut");
        makeSlot(target, oldArchiveBytes());
        interruptSaveAt(prepared, target, checkpoint);
        const auto archive = readBytes(target.archive);
        if (!shut(target.archive)) {
            GTEST_SKIP() << "a file cannot be kept from being opened here";
        }

        EXPECT_EQ(SaveSlotPublisher().recover(target).error, SaveSlotPublishError::RecoveryFailure);

        EXPECT_TRUE(SaveSlotPublisher().interrupted(target));
        EXPECT_EQ(transactionFolders(saves, "backup").size(), 1u);
        std::filesystem::permissions(target.archive, std::filesystem::perms::owner_all);
        EXPECT_TRUE(SaveSlotPublisher().recover(target));
        EXPECT_EQ(readBytes(target.archive), archive);
        EXPECT_FALSE(hasTransactionArtifact(saves));
    }
}

// A save read back whole when it was made can be damaged by the time the game
// next starts. The old save beside it is not removed then, nor put in the place
// of a save the player had finished: both stay, however often they are looked
// at, and the slot can be saved to and deleted.
TEST(SaveSlotPublisher, finished_save_damaged_since_leaves_the_old_one_where_it_is) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        for (const std::string damage : {"archive cut short", "no description", "no party", "no archive"}) {
            SCOPED_TRACE(damage + (gameId == GameID::TSL ? ", TSL" : ", KotOR"));
            PreparedSave prepared(gameId);
            const auto saves = prepared.rootDirectory.path / "saves";
            std::filesystem::create_directory(saves);
            auto target = descriptor(saves / "000002 - Game1");
            makeSlot(target, oldArchiveBytes(), true);
            interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::BeforeBackupCleanup);
            if (damage == "archive cut short") {
                std::filesystem::resize_file(target.archive, std::filesystem::file_size(target.archive) / 2);
            } else if (damage == "no description") {
                std::filesystem::remove(target.directory / "savenfo.res");
            } else if (damage == "no party") {
                std::filesystem::remove(target.directory / "PARTYTABLE.res");
            } else {
                std::filesystem::remove(target.archive);
            }

            auto recovered = SaveSlotPublisher().recover(target);

            EXPECT_FALSE(recovered) << recovered.message;
            EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
            auto backups = transactionFolders(saves, "backup");
            EXPECT_EQ(backups.size(), 1u) << recovered.message;
            if (backups.empty()) {
                continue;
            }
            EXPECT_NE(recovered.message.find(backups.front().filename().string()), std::string::npos) << recovered.message;
            auto expectOldKept = [&]() {
                EXPECT_EQ(readBytes(backups.front() / "SAVEGAME.sav"), oldArchiveBytes());
                for (const auto &[name, bytes] : looseFiles()) {
                    EXPECT_EQ(readBytes(backups.front() / name), bytes) << name;
                }
                EXPECT_EQ(readBytes(backups.front() / "Screen.tga"), tga());
            };
            expectOldKept();
            EXPECT_TRUE(std::filesystem::exists(target.directory));

            SaveSlotPublisher().recoverPending(saves);
            expectOldKept();
            auto later = SaveSlotPublisher().publish(prepared.input(target));
            EXPECT_TRUE(later) << later.message;
            EXPECT_EQ(later.error, SaveSlotPublishError::None) << later.message;
            EXPECT_TRUE(deleteSavedGame(prepared.rootDirectory.path, target));
            SaveSlotPublisher().recoverPending(saves);
            EXPECT_FALSE(std::filesystem::exists(target.directory));
            expectOldKept();
        }
    }
}

// A load takes the player of an autosave from its player info, whether or not
// the game had saved the module it was taken on entering, and the player of any
// other save from its module's state. A new save without them cannot be loaded
// and does not cost the slot its old one.
TEST(SaveSlotPublisher, new_save_without_its_player_does_not_replace_the_old_one) {
    const auto noPlayers = encode("IFO ", *root({Gff::Field::newList("Mod_PlayerList", {})}));
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        for (auto checkpoint : {SaveSlotPublishCheckpoint::AfterTargetPublish, SaveSlotPublishCheckpoint::BeforeBackupCleanup}) {
            for (const std::string what : {"revisit without player info", "first visit without player info", "player info names nobody",
                                           "no state for the module", "whole autosave", "whole save"}) {
                SCOPED_TRACE(what + ", " + std::to_string(static_cast<int>(gameId)) + ", " + std::to_string(static_cast<int>(checkpoint)));
                PreparedSave prepared(gameId);
                const auto &saves = prepared.rootDirectory.path;
                auto target = descriptor(saves / "000001 - AUTOSAVE");
                makeSlot(target, oldArchiveBytes());
                if (what == "no state for the module" || what == "whole save") {
                    interruptSaveAt(prepared, target, checkpoint);
                } else {
                    interruptAt(prepared.autosave(target, playerInfo(), what == "first visit without player info" ? "module_d" : "module_b"), checkpoint);
                }
                const bool whole = what == "whole autosave" || what == "whole save";
                if (what == "player info names nobody") {
                    writeBytes(target.directory / "pifo.ifo", noPlayers);
                } else if (what == "no state for the module") {
                    writeBytes(target.directory / "savenfo.res", looseFiles(gameId, "module_d").at("savenfo.res"));
                } else if (!whole) {
                    ASSERT_TRUE(std::filesystem::remove(target.directory / "pifo.ifo"));
                }
                const auto archive = readBytes(target.archive);

                auto recovered = SaveSlotPublisher().recover(target);

                EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
                EXPECT_FALSE(SaveSlotPublisher().interrupted(target));
                auto backups = transactionFolders(saves, "backup");
                if (whole) {
                    EXPECT_TRUE(recovered) << recovered.message;
                    EXPECT_EQ(readBytes(target.archive), archive);
                    EXPECT_TRUE(backups.empty());
                } else if (checkpoint == SaveSlotPublishCheckpoint::BeforeBackupCleanup) {
                    EXPECT_FALSE(recovered) << recovered.message;
                    EXPECT_EQ(readBytes(target.archive), archive);
                    EXPECT_TRUE(backups.size() == 1 && readBytes(backups.front() / "SAVEGAME.sav") == oldArchiveBytes())
                        << recovered.message;
                } else {
                    EXPECT_TRUE(recovered) << recovered.message;
                    EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
                    EXPECT_TRUE(backups.empty());
                }
                auto later = SaveSlotPublisher().publish(prepared.autosave(target, playerInfo()));
                EXPECT_TRUE(later) << later.message;
                EXPECT_EQ(later.error, SaveSlotPublishError::None) << later.message;
            }
        }
    }
}

// Whatever fails after the new save was read back whole, it stays the slot's.
// An old save half removed by then is not put back, even once the new one has
// been taken away.
TEST(SaveSlotPublisher, nothing_after_the_last_look_brings_the_old_save_back) {
    for (bool overwrite : {true, false}) {
        SCOPED_TRACE(overwrite);
        PreparedSave prepared;
        const auto &saves = prepared.rootDirectory.path;
        auto target = descriptor(saves / "verified");
        if (overwrite) {
            makeSlot(target, oldArchiveBytes());
        }
        auto input = prepared.input(target);
        input.failureInjector = [&saves](SaveSlotPublishCheckpoint checkpoint) -> bool {
            if (checkpoint == SaveSlotPublishCheckpoint::BeforeBackupCleanup) {
                for (const auto &backup : transactionFolders(saves, "backup")) {
                    std::filesystem::remove(backup / "savenfo.res");
                }
                throw std::runtime_error("the disk went away");
            }
            return false;
        };

        auto result = SaveSlotPublisher().publish(std::move(input));

        EXPECT_TRUE(result) << result.message;
        EXPECT_EQ(result.error, SaveSlotPublishError::CleanupFailure);
        EXPECT_TRUE(result.cleanupPending);
        EXPECT_NE(readBytes(target.archive), oldArchiveBytes());
        std::filesystem::remove_all(target.directory);
        EXPECT_EQ(SaveSlotPublisher().recover(target).error, SaveSlotPublishError::None);
        EXPECT_FALSE(std::filesystem::exists(target.directory));
        EXPECT_EQ(transactionFolders(saves, "backup").size(), overwrite ? 1u : 0u);
        EXPECT_FALSE(SaveSlotPublisher().interrupted(target));
    }
}

// The first save of a slot, in place and damaged, is listed as any folder of a
// slot is. Looking at it, again and again, neither fails nor removes it, and
// the slot can be saved over or deleted.
TEST(SaveSlotPublisher, damaged_first_save_can_be_listed_saved_over_and_deleted) {
    for (const std::string file : {"SAVEGAME.sav", "savenfo.res", "PARTYTABLE.res", "Screen.tga"}) {
        for (bool replace : {true, false}) {
            SCOPED_TRACE(file + (replace ? ", saved over" : ", deleted"));
            PreparedSave prepared;
            const auto &game = prepared.rootDirectory.path;
            const auto saves = game / "saves";
            std::filesystem::create_directory(saves);
            auto target = descriptor(saves / "000002 - Game1");
            interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::AfterTargetPublish);
            writeBytes(target.directory / file, {'b', 'a', 'd'});

            EXPECT_EQ(SaveSlotPublisher().recoverPending(saves).size(), 1u);
            EXPECT_TRUE(SaveSlotPublisher().recoverPending(saves).empty());
            EXPECT_FALSE(SaveSlotPublisher().recover(target));

            EXPECT_EQ(readBytes(target.directory / file), (ByteBuffer {'b', 'a', 'd'}));
            auto listed = discoverSavedGames(game);
            ASSERT_EQ(listed.size(), 1u);
            EXPECT_NO_THROW(savedGameCharacterName(listed.front()));
            EXPECT_EQ(nextManualSaveSlot(usedSaveSlots(game)), 3u);
            if (replace) {
                auto again = SaveSlotPublisher().publish(prepared.input(target));
                EXPECT_TRUE(again) << again.message;
            } else {
                EXPECT_TRUE(deleteSavedGame(game, listed.front().descriptor));
                EXPECT_FALSE(std::filesystem::exists(target.directory));
            }
            EXPECT_FALSE(hasTransactionArtifact(saves));
        }
    }
}

// A link under the name of a transaction's folder is not the transaction's:
// recovery does nothing to it or through it, and settles the slot without it.
TEST(SaveSlotPublisher, recovery_does_nothing_through_a_link_under_a_transaction_name) {
    PreparedSave prepared;
    const auto &saves = prepared.rootDirectory.path;
    auto target = descriptor(saves / "linked");
    makeSlot(target, oldArchiveBytes());
    interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::AfterTargetBackup);
    TempRoot elsewhere;
    writeBytes(elsewhere.path / "evidence.bin", {'s', 'a', 'f', 'e'});
    const auto staging = transactionFolders(saves, "staging");
    ASSERT_EQ(staging.size(), 1u);
    std::filesystem::remove_all(staging.front());
    try {
        std::filesystem::create_directory_symlink(elsewhere.path, staging.front());
    } catch (const std::filesystem::filesystem_error &) {
        GTEST_SKIP() << "links cannot be made here";
    }

    auto recovered = SaveSlotPublisher().recover(target);

    EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
    EXPECT_TRUE(std::filesystem::exists(elsewhere.path / "evidence.bin"));
    EXPECT_TRUE(std::filesystem::is_symlink(staging.front()));
    EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
    EXPECT_TRUE(transactionFolders(saves, "backup").empty());
}

// No step of a save leaves the slot's folder, the save being written and the
// old save moved aside all at once. Found so, all three are kept.
TEST(SaveSlotPublisher, slot_with_more_folders_than_a_save_can_leave_keeps_them_all) {
    PreparedSave prepared;
    const auto &saves = prepared.rootDirectory.path;
    auto target = descriptor(saves / "three");
    makeSlot(target, oldArchiveBytes());
    interruptSaveAt(prepared, target, SaveSlotPublishCheckpoint::AfterTargetBackup);
    makeSlot(target, oldArchiveBytes());

    auto recovered = SaveSlotPublisher().recover(target);

    EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
    EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
    EXPECT_EQ(transactionFolders(saves, "staging").size(), 1u);
    EXPECT_EQ(transactionFolders(saves, "backup").size(), 1u);
    EXPECT_FALSE(SaveSlotPublisher().interrupted(target));
}

// A save that was read back whole in its place leaves no folder of a save being
// written. Where there is one all the same, whatever else is left, nothing of
// the slot is put back or removed.
TEST(SaveSlotPublisher, finished_save_with_a_folder_too_many_keeps_all_there_is) {
    for (bool slotLeft : {true, false}) {
        for (bool backupLeft : {true, false}) {
            SCOPED_TRACE(std::string(slotLeft ? "slot" : "no slot") + (backupLeft ? ", old save" : ", no old save"));
            PreparedSave prepared;
            const auto &saves = prepared.rootDirectory.path;
            auto target = descriptor(saves / "finished");
            makeSlot(target, oldArchiveBytes());
            auto input = prepared.input(target);
            input.failureInjector = [](SaveSlotPublishCheckpoint checkpoint) {
                return checkpoint == SaveSlotPublishCheckpoint::BeforeBackupCleanup;
            };
            ASSERT_TRUE(SaveSlotPublisher().publish(std::move(input)));
            const auto backup = transactionFolders(saves, "backup").at(0);
            const auto staging = saves / boost::replace_all_copy(backup.filename().string(), "backup", "staging");
            std::filesystem::copy(target.directory, staging, std::filesystem::copy_options::recursive);
            const auto archive = readBytes(target.archive);
            std::filesystem::remove(backup / "savenfo.res");
            if (!slotLeft) {
                std::filesystem::remove_all(target.directory);
            }
            if (!backupLeft) {
                std::filesystem::remove_all(backup);
            }

            auto recovered = SaveSlotPublisher().recover(target);

            EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
            EXPECT_NE(recovered.message.find(staging.filename().string()), std::string::npos) << recovered.message;
            EXPECT_EQ(std::filesystem::exists(target.directory), slotLeft);
            EXPECT_EQ(std::filesystem::exists(backup / "SAVEGAME.sav"), backupLeft);
            EXPECT_TRUE(std::filesystem::exists(staging / "SAVEGAME.sav") && readBytes(staging / "SAVEGAME.sav") == archive);
            EXPECT_FALSE(SaveSlotPublisher().interrupted(target));
            auto later = SaveSlotPublisher().publish(prepared.input(target));
            EXPECT_EQ(later.error, SaveSlotPublishError::None) << later.message;
            EXPECT_TRUE(std::filesystem::exists(staging));
        }
    }
}

// Running out of memory while a marker or a new save is looked at says nothing
// of either: the new save stays the slot's, wherever that happens.
TEST(SaveSlotPublisher, running_out_of_memory_does_not_make_a_save_or_its_marker_damaged) {
    for (auto checkpoint : {SaveSlotPublishCheckpoint::AfterTargetPublish, SaveSlotPublishCheckpoint::BeforeBackupCleanup}) {
        PreparedSave prepared;
        const auto &saves = prepared.rootDirectory.path;
        auto target = descriptor(saves / "short-of-memory");
        makeSlot(target, oldArchiveBytes());
        interruptSaveAt(prepared, target, checkpoint);
        const auto archive = readBytes(target.archive);

        int failed = 0;
        for (size_t before = 0;; before += 1 + before / 64) {
            SCOPED_TRACE(std::to_string(static_cast<int>(checkpoint)) + ", " + std::to_string(before));
            allocationsBeforeFailure = before;
            auto recovered = SaveSlotPublisher().recover(target);
            const bool reached = !allocationsBeforeFailure;
            allocationsBeforeFailure.reset();
            ASSERT_TRUE(std::filesystem::exists(target.archive)) << recovered.message;
            ASSERT_EQ(readBytes(target.archive), archive) << recovered.message;
            if (!reached) {
                EXPECT_EQ(recovered.error, SaveSlotPublishError::None) << recovered.message;
                break;
            }
            ++failed;
        }
        EXPECT_GT(failed, 0);
        EXPECT_FALSE(hasTransactionArtifact(saves));
    }
}

// Nor does it leave a marker that is damaged: a save that ran out of memory
// while its folders or its marker were named, and was then ended, is settled
// as any other is.
TEST(SaveSlotPublisher, running_out_of_memory_during_a_save_leaves_a_marker_that_can_be_read) {
    for (auto from : {SaveSlotPublishCheckpoint::AfterOuterPackaging, SaveSlotPublishCheckpoint::AfterCandidateValidation}) {
        for (size_t before = 0; before < 12; ++before) {
            SCOPED_TRACE(before);
            PreparedSave prepared;
            const auto &saves = prepared.rootDirectory.path;
            auto target = descriptor(saves / "short-of-memory");
            makeSlot(target, oldArchiveBytes());
            auto input = prepared.input(target);
            input.leaveRecoveryStateOnInjectedFailure = true;
            input.failureInjector = [from, before](SaveSlotPublishCheckpoint checkpoint) {
                if (checkpoint == from) {
                    allocationsBeforeFailure = before;
                }
                if (checkpoint != SaveSlotPublishCheckpoint::AfterTargetBackup) {
                    return false;
                }
                allocationsBeforeFailure.reset();
                return true;
            };

            EXPECT_FALSE(SaveSlotPublisher().publish(std::move(input)));
            allocationsBeforeFailure.reset();
            SaveSlotPublisher().recoverPending(saves);

            ASSERT_TRUE(std::filesystem::exists(target.archive));
            EXPECT_EQ(readBytes(target.archive), oldArchiveBytes());
            EXPECT_TRUE(transactionFolders(saves, "backup").empty());
        }
    }
}

TEST(SaveSlotPublisher, identical_prepared_inputs_package_identical_bytes) {
    PreparedSave prepared;
    auto first = descriptor(prepared.rootDirectory.path / "deterministic-a");
    auto second = descriptor(prepared.rootDirectory.path / "deterministic-b");

    auto firstResult = SaveSlotPublisher().publish(prepared.input(first, tga()));
    auto secondResult = SaveSlotPublisher().publish(prepared.input(second, tga()));

    ASSERT_TRUE(firstResult) << firstResult.message;
    ASSERT_TRUE(secondResult) << secondResult.message;
    EXPECT_EQ(readBytes(first.archive), readBytes(second.archive));
    EXPECT_EQ(readBytes(first.directory / "GLOBALVARS.res"),
              readBytes(second.directory / "GLOBALVARS.res"));
    EXPECT_EQ(firstResult.manifest.files.size(), secondResult.manifest.files.size());
    for (size_t i = 0; i < firstResult.manifest.files.size(); ++i) {
        EXPECT_EQ(firstResult.manifest.files[i].filename,
                  secondResult.manifest.files[i].filename);
        EXPECT_EQ(firstResult.manifest.files[i].digest,
                  secondResult.manifest.files[i].digest);
    }
}
