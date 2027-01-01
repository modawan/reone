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

/**
 * When a mounted source goes away, and what happens when putting one in place
 * fails partway through.
 *
 * These observe lookups rather than list positions: a source that has been
 * retired must stop answering, and one that has not must keep answering
 * exactly as before. Ownership and lookup order are separate throughout, so
 * clearing an owner is never allowed to change which of the survivors wins.
 */

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/graphics/options.h"
#include "reone/resource/director.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/mounttransaction.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/fileoutput.h"
#include "reone/system/stream/memoryoutput.h"

#include "../fixtures/moduleload.h"
#include "../fixtures/resource.h"

using namespace reone;
using namespace reone::resource;

using testing::NiceMock;

namespace {

using NamedRes = reone::test::ArchiveRes;
using reone::test::enterModule;
using reone::test::loadSave;
using reone::test::withArea;
using reone::test::writeErf;
using reone::test::writeRim;

ByteBuffer bytes(std::string_view value) {
    return ByteBuffer(value.begin(), value.end());
}

ByteBuffer erfBytes(ErfWriter::FileType fileType, const std::vector<NamedRes> &resources) {
    ErfWriter writer;
    for (const auto &res : resources) {
        writer.add(ErfWriter::Resource {res.resRef, res.type, bytes(res.data)});
    }
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(fileType, stream);
    return buffer;
}

void writeFile(const std::filesystem::path &path, const std::string &data) {
    std::filesystem::create_directories(path.parent_path());
    FileOutputStream stream(path);
    stream.write(data.data(), data.size());
}

std::string blob(const ByteBuffer &buffer) {
    return std::string(buffer.begin(), buffer.end());
}

/// A GFF with no fields. Enough to parse, which is all a cache-identity check
/// needs: what is compared is whether the record was parsed again, not what it
/// says.
std::string emptyGff() {
    std::string data("GFF V3.2");
    data.append(48, '\0');
    return data;
}

std::string dataOf(const std::optional<Resource> &res) {
    if (!res) {
        return "<not found>";
    }
    return std::string(res->data.begin(), res->data.end());
}

struct TmpDir {
    std::filesystem::path path;

    explicit TmpDir(const std::string &name) {
        path = std::filesystem::temp_directory_path() / name;
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }

    ~TmpDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    std::filesystem::path mkdir(const std::string &name) {
        auto dir = path / name;
        std::filesystem::create_directories(dir);
        return dir;
    }
};

struct CwdGuard {
    std::filesystem::path previous;

    explicit CwdGuard(const std::filesystem::path &path) {
        previous = std::filesystem::current_path();
        std::filesystem::current_path(path);
    }

    ~CwdGuard() {
        std::error_code ec;
        std::filesystem::current_path(previous, ec);
    }
};

} // namespace

/// Owner semantics on a bare backend, with no director deciding anything.
class SourceOwnerTest : public testing::Test {
protected:
    void SetUp() override {
        auto backend = std::make_unique<Resources>();
        _count = [raw = backend.get()]() { return raw->containers().size(); };
        _resources = std::move(backend);
    }

    /// One source holding a resource of its own plus the shared probe, so both
    /// "did it go away" and "who wins now" are observable.
    void mount(const std::string &label, ResourceOwner owner) {
        _resources->addMemERF(erfBytes(ErfWriter::FileType::ERF,
                                       {{"shared", ResType::Txt, label},
                                        {label + "_only", ResType::Txt, label}}),
                              owner);
    }

    std::string find(const std::string &resRef) {
        return dataOf(_resources->find(ResourceId(resRef, ResType::Txt)));
    }

    bool has(const std::string &resRef) {
        return static_cast<bool>(_resources->find(ResourceId(resRef, ResType::Txt)));
    }

    std::unique_ptr<IResources> _resources;
    std::function<std::size_t()> _count;
};

TEST_F(SourceOwnerTest, retires_only_the_owner_asked_for) {
    mount("global", ResourceOwner::Global);
    mount("save", ResourceOwner::SaveSlot);
    mount("module", ResourceOwner::ActiveModule);
    mount("state", ResourceOwner::ActiveModuleState);

    EXPECT_TRUE(has("global_only"));
    EXPECT_TRUE(has("save_only"));
    EXPECT_TRUE(has("module_only"));
    EXPECT_TRUE(has("state_only"));

    _resources->clearOwner(ResourceOwner::ActiveModuleState);
    EXPECT_FALSE(has("state_only"));
    EXPECT_TRUE(has("module_only")) << "the module's state is not one of its support sources";
    EXPECT_TRUE(has("save_only"));
    EXPECT_TRUE(has("global_only"));

    _resources->clearOwner(ResourceOwner::ActiveModule);
    EXPECT_FALSE(has("module_only"));
    EXPECT_TRUE(has("save_only")) << "a module transition does not unload the save";
    EXPECT_TRUE(has("global_only"));

    _resources->clearOwner(ResourceOwner::SaveSlot);
    EXPECT_FALSE(has("save_only"));
    EXPECT_TRUE(has("global_only")) << "unloading a save does not rebuild the installation";

    _resources->clearOwner(ResourceOwner::Global);
    EXPECT_FALSE(has("global_only"));
    EXPECT_EQ(0u, _count());
}

TEST_F(SourceOwnerTest, retiring_an_owner_does_not_reorder_the_survivors) {
    mount("global", ResourceOwner::Global);
    mount("module", ResourceOwner::ActiveModule);
    mount("save", ResourceOwner::SaveSlot);

    // The save was mounted last, so it wins. Ownership had no part in that and
    // must have no part in what wins after the module is retired either.
    EXPECT_EQ("save", find("shared"));

    _resources->clearOwner(ResourceOwner::ActiveModule);
    EXPECT_EQ("save", find("shared"));

    _resources->clearOwner(ResourceOwner::SaveSlot);
    EXPECT_EQ("global", find("shared"));
}

TEST_F(SourceOwnerTest, retiring_an_owner_with_no_members_changes_nothing) {
    mount("global", ResourceOwner::Global);

    _resources->clearOwner(ResourceOwner::SaveSlot);
    _resources->clearOwner(ResourceOwner::ActiveModuleState);

    EXPECT_EQ("global", find("shared"));
    EXPECT_EQ(1u, _count());
}

// Undoing an operation.

TEST_F(SourceOwnerTest, rolls_back_exactly_what_was_mounted_after_the_token) {
    mount("global", ResourceOwner::Global);
    auto token = _resources->mountToken();
    mount("module", ResourceOwner::ActiveModule);
    mount("state", ResourceOwner::ActiveModuleState);

    _resources->rollbackTo(token);

    EXPECT_FALSE(has("module_only"));
    EXPECT_FALSE(has("state_only")) << "rollback spans every owner the operation touched";
    EXPECT_EQ("global", find("shared"));
    EXPECT_EQ(1u, _count());
}

TEST_F(SourceOwnerTest, a_scope_that_is_not_committed_undoes_itself) {
    mount("global", ResourceOwner::Global);
    {
        ResourceMountTransaction transaction(*_resources);
        mount("module", ResourceOwner::ActiveModule);
        EXPECT_TRUE(has("module_only"));
    }

    EXPECT_FALSE(has("module_only"));
    EXPECT_EQ("global", find("shared"));
}

TEST_F(SourceOwnerTest, a_committed_scope_keeps_what_it_mounted) {
    mount("global", ResourceOwner::Global);
    {
        ResourceMountTransaction transaction(*_resources);
        mount("module", ResourceOwner::ActiveModule);
        transaction.commit();
    }

    EXPECT_TRUE(has("module_only"));
    EXPECT_EQ("module", find("shared"));
}

TEST_F(SourceOwnerTest, a_scope_left_by_an_exception_undoes_itself) {
    mount("global", ResourceOwner::Global);
    try {
        ResourceMountTransaction transaction(*_resources);
        mount("module", ResourceOwner::ActiveModule);
        throw ValidationException("mount failed");
    } catch (const ValidationException &) {
    }

    EXPECT_FALSE(has("module_only"));
    EXPECT_EQ("global", find("shared"));
    EXPECT_EQ(1u, _count());
}

TEST_F(SourceOwnerTest, a_rejected_mount_leaves_the_list_and_the_token_alone) {
    _resources->addMemERF(erfBytes(ErfWriter::FileType::ERF, {{"shared", ResType::Txt, "unplaced"}}),
                          ResourceOwner::Global);
    auto token = _resources->mountToken();

    // A list holding unplaced sources cannot take a placed one. Nothing is
    // mounted, so nothing may be spent either: a token read afterwards has to
    // still name the same point.
    EXPECT_THROW(_resources->addMemERF(erfBytes(ErfWriter::FileType::ERF,
                                                {{"shared", ResType::Txt, "placed"}}),
                                       ResourceOwner::Global,
                                       ResourceSourceBucket::EncapsulatedClass2),
                 ValidationException);

    EXPECT_EQ(token, _resources->mountToken());
    EXPECT_EQ("unplaced", find("shared"));
    EXPECT_EQ(1u, _count());
}

TEST_F(SourceOwnerTest, the_mount_sequence_never_rewinds) {
    mount("first", ResourceOwner::Global);
    auto afterFirst = _resources->mountToken();

    _resources->clear();
    EXPECT_EQ(afterFirst, _resources->mountToken())
        << "emptying the list must not hand out a spent number again";

    mount("rebuilt", ResourceOwner::Global);
    EXPECT_GT(_resources->mountToken(), afterFirst);

    // A scope opened after the clear still covers exactly its own mounts, which
    // is what reusing numbers would break.
    auto token = _resources->mountToken();
    mount("scoped", ResourceOwner::ActiveModule);
    _resources->rollbackTo(token);
    EXPECT_EQ("rebuilt", find("shared"));
    EXPECT_EQ(1u, _count());
}

// Adopting what a module's preparation mounted.

/// A module prepared as the director prepares one: in a list detached from
/// the game's without the module owners, its archive over a global copy.
class AdoptedMountTest : public SourceOwnerTest {
protected:
    void SetUp() override {
        SourceOwnerTest::SetUp();
        _resources->addMemERF(erfBytes(ErfWriter::FileType::ERF, {{"room", ResType::Mdl, "global"}}),
                              ResourceOwner::Global,
                              ResourceSourceBucket::EncapsulatedClass2);
        writeRim(_dir.path / "module.rim",
                 {{"room", ResType::Mdl, "module"}, {"module_only", ResType::Txt, "module"}});

        _prepared = _resources->detached({ResourceOwner::ActiveModule, ResourceOwner::ActiveModuleState});
        auto firstMount = _prepared->mountToken();
        _prepared->addRIM(_dir.path / "module.rim", ResourceOwner::ActiveModule, ResourceSourceBucket::ResourceImage);
        _mounts = _prepared->mountsSince(firstMount);
        _preparedRoom = _prepared->locate(room());
    }

    static ResourceId room() { return ResourceId("room", ResType::Mdl); }

    void adopt(std::vector<ResourceContainerPair> mounts) {
        ResourceMountTransaction transaction(*_resources);
        for (auto &mount : mounts) {
            _resources->adopt(std::move(mount));
        }
        transaction.commit();
    }

    TmpDir _dir {"reone_test_adopted_mounts"};
    std::unique_ptr<IResources> _prepared;
    std::vector<ResourceContainerPair> _mounts;
    std::optional<ResourceSourceRef> _preparedRoom;
};

TEST_F(AdoptedMountTest, an_adopted_mount_answers_as_the_mount_it_was_prepared_in) {
    ASSERT_TRUE(_preparedRoom);
    ASSERT_EQ(ResourceOwner::ActiveModule, _preparedRoom->owner);

    adopt(_mounts);

    EXPECT_EQ(_preparedRoom, _resources->locate(room()))
        << "what preparation read through the module's archive is read through the same mount now";
    EXPECT_EQ("module", dataOf(_resources->find(room()))) << "and it still shadows the global copy";
}

TEST_F(AdoptedMountTest, a_changed_archive_mounted_again_is_not_the_mount_that_was_prepared) {
    adopt(_mounts);

    // The module is left, then entered again with its archive changed on disk.
    _resources->clearOwner(ResourceOwner::ActiveModule);
    writeRim(_dir.path / "module.rim", {{"room", ResType::Mdl, "changed"}});
    _resources->addRIM(_dir.path / "module.rim", ResourceOwner::ActiveModule, ResourceSourceBucket::ResourceImage);

    auto now = _resources->locate(room());
    ASSERT_TRUE(now);
    EXPECT_EQ(_preparedRoom->path, now->path);
    EXPECT_NE(_preparedRoom, now) << "a new mount of the same file is a source of its own";
    EXPECT_EQ("changed", dataOf(_resources->find(room())));
}

TEST_F(AdoptedMountTest, mounts_adopted_out_of_order_rank_and_roll_back_as_they_entered) {
    // Preparation mounts a second archive in the module's bucket, over the first.
    writeRim(_dir.path / "second.rim", {{"room", ResType::Mdl, "second"}});
    auto secondMount = _prepared->mountToken();
    _prepared->addRIM(_dir.path / "second.rim", ResourceOwner::ActiveModule, ResourceSourceBucket::ResourceImage);
    auto second = _prepared->mountsSince(secondMount);
    ASSERT_EQ(1u, second.size());
    auto preparedSecond = _prepared->locate(room());
    ASSERT_EQ("second", dataOf(_prepared->find(room())));

    // The game takes them in the other way round: the newer mount first.
    auto firstAdoption = _resources->mountToken();
    _resources->adopt(second.front());
    auto secondAdoption = _resources->mountToken();
    _resources->adopt(_mounts.front());

    EXPECT_EQ(_preparedRoom, _resources->locate(room()))
        << "the mount taken in last ranks first in its bucket, and is still the mount it was";
    auto entered = _resources->mountsSince(firstAdoption);
    ASSERT_EQ(2u, entered.size());
    EXPECT_EQ(preparedSecond->sequence, entered[0].sequence);
    EXPECT_EQ(_preparedRoom->sequence, entered[1].sequence) << "listed as they entered, the older mount last";
    EXPECT_LT(entered[1].sequence, entered[0].sequence);

    _resources->rollbackTo(secondAdoption);

    EXPECT_EQ(preparedSecond, _resources->locate(room()))
        << "a rollback takes back what entered since its token, which here is the older mount";
}

TEST_F(AdoptedMountTest, a_failed_adoption_takes_back_only_what_it_adopted) {
    // The game mounts a source of its own after the module was prepared, so it
    // entered the game's list after every mount the preparation made.
    _resources->addMemERF(erfBytes(ErfWriter::FileType::ERF, {{"late", ResType::Txt, "late"}}),
                          ResourceOwner::SaveSlot,
                          ResourceSourceBucket::EncapsulatedClass1);
    auto before = _count();
    // A mount the game's list cannot take: one from a list without buckets.
    Resources unplaced;
    auto unplacedFirst = unplaced.mountToken();
    unplaced.addMemERF(erfBytes(ErfWriter::FileType::ERF, {{"unplaced", ResType::Txt, "unplaced"}}),
                       ResourceOwner::ActiveModule);
    auto mounts = _mounts;
    for (auto &mount : unplaced.mountsSince(unplacedFirst)) {
        mounts.push_back(std::move(mount));
    }

    EXPECT_THROW(adopt(std::move(mounts)), ValidationException);

    EXPECT_FALSE(has("module_only")) << "the transaction takes back the mount it adopted";
    EXPECT_EQ("late", find("late")) << "a source mounted since the preparation began is not the transaction's";
    EXPECT_EQ("global", dataOf(_resources->find(room())));
    EXPECT_EQ(before, _count());
}

/**
 * Test-only backend decorator that turns one otherwise valid disk mount into a
 * non-validation failure. ModuleMountExecutor catches std::exception from a
 * backend and reports a missed mount, which is the production path that must
 * now produce Failed rather than committing a partial module.
 */
class RejectingResources : public IResources {
public:
    RejectingResources(std::unique_ptr<IResources> backend, std::string rejectedName) :
        _backend(std::move(backend)),
        _rejectedName(std::move(rejectedName)) {
    }

    void setRejectedName(std::string name) { _rejectedName = std::move(name); }

    void clear() override { _backend->clear(); }
    void clearOwner(ResourceOwner owner) override { _backend->clearOwner(owner); }
    ResourceMountToken mountToken() const override { return _backend->mountToken(); }
    void rollbackTo(ResourceMountToken token) override { _backend->rollbackTo(token); }

    void addEXE(const std::filesystem::path &path,
                std::optional<ResourceSourceBucket> bucket) override {
        _backend->addEXE(path, bucket);
    }
    void addKEY(const std::filesystem::path &path,
                std::optional<ResourceSourceBucket> bucket) override {
        _backend->addKEY(path, bucket);
    }
    void addERF(const std::filesystem::path &path,
                ResourceOwner owner,
                std::optional<ResourceSourceBucket> bucket) override {
        reject(path);
        _backend->addERF(path, owner, bucket);
    }
    void addMemERF(ByteBuffer buffer,
                   ResourceOwner owner,
                   std::optional<ResourceSourceBucket> bucket) override {
        _backend->addMemERF(std::move(buffer), owner, bucket);
    }
    void addRIM(const std::filesystem::path &path,
                ResourceOwner owner,
                std::optional<ResourceSourceBucket> bucket) override {
        reject(path);
        _backend->addRIM(path, owner, bucket);
    }
    void addMemRIM(ByteBuffer buffer,
                   ResourceOwner owner,
                   std::optional<ResourceSourceBucket> bucket) override {
        _backend->addMemRIM(std::move(buffer), owner, bucket);
    }
    void addFolder(const std::filesystem::path &path,
                   ResourceOwner owner,
                   std::optional<ResourceSourceBucket> bucket) override {
        _backend->addFolder(path, owner, bucket);
    }

    Resource get(const ResourceId &id) override { return _backend->get(id); }
    std::optional<Resource> find(const ResourceId &id) override { return _backend->find(id); }
    std::optional<OpenedResource> open(const ResourceId &id) override { return _backend->open(id); }
    std::optional<std::uint64_t> size(const ResourceId &id) const override { return _backend->size(id); }
    // A detached list rejects the same file, so a module prepared in one
    // fails where it failed mounted here.
    std::unique_ptr<IResources> detached(const std::set<ResourceOwner> &excludedOwners) const override {
        return std::make_unique<RejectingResources>(_backend->detached(excludedOwners), _rejectedName);
    }
    std::optional<ResourceSourceRef> locate(const ResourceId &id) const override { return _backend->locate(id); }
    std::vector<ResourceSourceRef> explain(const ResourceId &id) const override { return _backend->explain(id); }
    std::uint64_t generation() const override { return _backend->generation(); }
    ResourceViewIdentity viewIdentity(const std::set<ResourceOwner> &excludedOwners) const override {
        return _backend->viewIdentity(excludedOwners);
    }
    std::vector<ResourceContainerPair> mountsSince(ResourceMountToken token) const override {
        return _backend->mountsSince(token);
    }
    // A prepared module's sources arrive already opened; the one this list
    // rejects is rejected here as it would be when opened.
    void adopt(ResourceContainerPair mount) override {
        reject(mount.path);
        _backend->adopt(std::move(mount));
    }

private:
    void reject(const std::filesystem::path &path) const {
        if (path.filename().string() == _rejectedName) {
            throw std::runtime_error("injected non-validation mount failure");
        }
    }

    std::unique_ptr<IResources> _backend;
    std::string _rejectedName;
};
/// Save and module lifetimes as the director drives them.
class SourceLifetimeFixture {
protected:
    void initBackend() {
        auto legacy = std::make_unique<Resources>();
        _count = [raw = legacy.get()]() { return raw->containers().size(); };
        _resources = std::move(legacy);
        _auxResources = std::make_unique<Resources>();
    }

    void rejectDiskMount(const std::string &filename) {
        _resources = std::make_unique<RejectingResources>(std::move(_resources), filename);
    }
    void makeInstallation(TmpDir &game, TmpDir &cwd) {
        writeErf(cwd.path / "shaderpack.erf", ErfWriter::FileType::ERF, {});
        game.mkdir("modules");
    }

    std::unique_ptr<ResourceDirector> makeDirector(const std::filesystem::path &gamePath,
                                                   GameID game = GameID::TSL) {
        _gamePath = gamePath;
        return std::make_unique<ResourceDirector>(
            game, _gamePath, _graphicsOpt, *_resources, *_auxResources, _twoDas);
    }

    std::string find(const std::string &resRef, ResType type = ResType::Txt) {
        return dataOf(_resources->find(ResourceId(resRef, type)));
    }

    bool has(const std::string &resRef, ResType type = ResType::Txt) {
        return static_cast<bool>(_resources->find(ResourceId(resRef, type)));
    }

    std::string working(ResourceDirector &director, const std::string &resRef, ResType type = ResType::Txt) {
        return dataOf(director.findSaveWorking(ResourceId(resRef, type)));
    }

    std::string metadata(ResourceDirector &director, const std::string &resRef, ResType type = ResType::Txt) {
        return dataOf(director.findSaveMetadata(ResourceId(resRef, type)));
    }

    graphics::GraphicsOptions _graphicsOpt;

    NiceMock<MockTwoDAs> _twoDas;

    std::filesystem::path _gamePath;
    std::unique_ptr<IResources> _resources;
    std::unique_ptr<IResources> _auxResources;
    std::function<std::size_t()> _count;
};

/// Everything a lifetime rule says must hold through the director.
class SourceLifetimeDirectorTest : public SourceLifetimeFixture,
                                   public testing::Test {
protected:
    void SetUp() override { initBackend(); }
};

// Save slots.

namespace {

/// Two slots holding a resource under the same id and one of their own.
void writeSaveSlots(TmpDir &game) {
    auto a = game.mkdir("saves/slot_a");
    writeFile(a / "loose_a.txt", "loose from a");
    writeErf(a / "savegame.sav", ErfWriter::FileType::ERF,
             {{"common", ResType::Txt, "from a"},
              {"a_only", ResType::Txt, "from a"}});

    auto b = game.mkdir("saves/slot_b");
    writeFile(b / "loose_b.txt", "loose from b");
    writeErf(b / "savegame.sav", ErfWriter::FileType::ERF,
             {{"common", ResType::Txt, "from b"},
              {"b_only", ResType::Txt, "from b"}});
}

} // namespace

TEST_F(SourceLifetimeDirectorTest, a_save_working_state_is_replaced_when_another_is_loaded) {
    TmpDir game("reone_test_lifetime_saves");
    TmpDir cwd("reone_test_lifetime_saves_cwd");
    makeInstallation(game, cwd);
    writeSaveSlots(game);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    loadSave(*director, game.path, "slot_a");
    EXPECT_EQ("from a", working(*director, "common"));
    EXPECT_EQ("from a", working(*director, "a_only"));
    EXPECT_EQ("loose from a", metadata(*director, "loose_a"));

    loadSave(*director, game.path, "slot_b");
    EXPECT_EQ("from b", working(*director, "common"));
    EXPECT_EQ("from b", working(*director, "b_only"));
    EXPECT_EQ("<not found>", working(*director, "a_only"));
    EXPECT_EQ("<not found>", metadata(*director, "loose_a"));

    loadSave(*director, game.path, "slot_a");
    EXPECT_EQ("from a", working(*director, "common"));
    EXPECT_EQ("from a", working(*director, "a_only"));
    EXPECT_EQ("<not found>", working(*director, "b_only"));
    EXPECT_EQ("<not found>", metadata(*director, "loose_b"));
}

/**
 * Save-session validation happens before the commit-side cache invalidation.
 *
 * A successful commit retires what was decoded from the prior session's
 * sources, and a lookup falls back to what they shadowed. A rejected candidate
 * leaves both the active working state and its still-valid decoded cache
 * untouched.
 */
TEST_F(SourceLifetimeDirectorTest, only_a_committed_save_retires_decoded_cache_entries) {
    TmpDir game("reone_test_lifetime_save_cache");
    TmpDir cwd("reone_test_lifetime_save_cache_cwd");
    makeInstallation(game, cwd);

    auto a = game.mkdir("saves/slot_a");
    writeErf(a / "savegame.sav", ErfWriter::FileType::MOD, {});
    game.mkdir("saves/slot_broken");

    Gffs gffs(*_resources);
    auto director = makeDirector(game.path, GameID::TSL);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    _resources->addMemERF(
        erfBytes(ErfWriter::FileType::ERF,
                 {{"cacheprobe", ResType::Res, emptyGff()}}),
        ResourceOwner::Global,
        ResourceSourceBucket::EncapsulatedClass1);
    _resources->addMemERF(
        erfBytes(ErfWriter::FileType::ERF,
                 {{"cacheprobe", ResType::Res, emptyGff()}}),
        ResourceOwner::SaveSlot,
        ResourceSourceBucket::EncapsulatedClass1);

    auto beforeCommit = gffs.get("cacheprobe", ResType::Res);
    ASSERT_TRUE(beforeCommit);
    EXPECT_EQ(beforeCommit, gffs.get("cacheprobe", ResType::Res));

    loadSave(*director, game.path, "slot_a");
    auto afterCommit = gffs.get("cacheprobe", ResType::Res);
    ASSERT_TRUE(afterCommit);
    EXPECT_NE(beforeCommit, afterCommit);

    EXPECT_THROW(loadSave(*director, game.path, "slot_broken"), ResourceNotFoundException);
    EXPECT_EQ(afterCommit, gffs.get("cacheprobe", ResType::Res));
}

TEST_F(SourceLifetimeDirectorTest, loading_the_same_save_twice_accumulates_nothing) {
    TmpDir game("reone_test_lifetime_same_save");
    TmpDir cwd("reone_test_lifetime_same_save_cwd");
    makeInstallation(game, cwd);
    writeSaveSlots(game);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    loadSave(*director, game.path, "slot_a");
    auto after = _count();
    auto common = working(*director, "common");

    loadSave(*director, game.path, "slot_a");
    EXPECT_EQ(after, _count());
    EXPECT_EQ(common, working(*director, "common"));

    loadSave(*director, game.path, "slot_a");
    EXPECT_EQ(after, _count());
    EXPECT_EQ(common, working(*director, "common"));
}

TEST_F(SourceLifetimeDirectorTest, an_invalid_incoming_save_leaves_the_active_session_unchanged) {
    TmpDir game("reone_test_lifetime_save_failure");
    TmpDir cwd("reone_test_lifetime_save_failure_cwd");
    makeInstallation(game, cwd);
    writeSaveSlots(game);

    // A slot with loose files but no archive cannot form a session candidate.
    auto broken = game.mkdir("saves/slot_broken");
    writeFile(broken / "loose_broken.txt", "loose from broken");

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    loadSave(*director, game.path, "slot_a");
    auto globals = _count();

    EXPECT_THROW(loadSave(*director, game.path, "slot_broken"), ResourceNotFoundException);
    EXPECT_EQ("<not found>", metadata(*director, "loose_broken"));
    EXPECT_EQ("from a", working(*director, "a_only"));

    // Repeating the failed load starts from the same state and ends in it.
    auto afterFailure = _count();
    EXPECT_THROW(loadSave(*director, game.path, "slot_broken"), ResourceNotFoundException);
    EXPECT_EQ(afterFailure, _count());
    EXPECT_EQ("<not found>", metadata(*director, "loose_broken"));

    // And a good slot still loads afterwards.
    loadSave(*director, game.path, "slot_b");
    EXPECT_EQ("from b", working(*director, "common"));
    EXPECT_EQ(globals, _count());
}

// Module transitions.

namespace {

/// Two split modules and one MOD-layout module, each with its own support
/// families, all serving the same probe id.
void writeTransitionModules(TmpDir &game) {
    auto modules = game.path / "modules";
    auto lips = game.mkdir("lips");
    auto rims = game.mkdir("rims");

    writeRim(modules / "a.rim", withArea({{"probe", ResType::Txt, "a base"}, {"a_base", ResType::Txt, "x"}}));
    writeRim(modules / "a_s.rim", {{"a_static", ResType::Txt, "x"}});
    writeRim(rims / "a_a.rim", {{"a_area", ResType::Txt, "x"}});
    writeRim(rims / "a_adx.rim", {{"a_adx", ResType::Txt, "x"}});
    writeErf(modules / "a_dlg.erf", ErfWriter::FileType::ERF, {{"a_dlg", ResType::Txt, "x"}});
    writeErf(lips / "a_loc.mod", ErfWriter::FileType::MOD, {{"a_loc", ResType::Txt, "x"}});

    writeRim(modules / "b.rim", withArea({{"probe", ResType::Txt, "b base"}, {"b_base", ResType::Txt, "x"}}));
    writeRim(modules / "b_s.rim", {{"b_static", ResType::Txt, "x"}});
    writeErf(modules / "b_dlg.erf", ErfWriter::FileType::ERF, {{"b_dlg", ResType::Txt, "x"}});

    // MOD layout. The static image and dialogue archive exist but the branch
    // suppresses them, so they must not become reachable through a transition
    // out of a module that did mount its own.
    writeErf(modules / "c.mod", ErfWriter::FileType::MOD,
             withArea({{"probe", ResType::Txt, "c mod"}, {"c_mod", ResType::Txt, "x"}}));
    writeRim(modules / "c_s.rim", {{"c_static", ResType::Txt, "x"}});
    writeErf(modules / "c_dlg.erf", ErfWriter::FileType::ERF, {{"c_dlg", ResType::Txt, "x"}});
    writeRim(rims / "c_a.rim", {{"c_area", ResType::Txt, "x"}});
}

} // namespace

TEST_F(SourceLifetimeDirectorTest, a_transition_leaves_nothing_of_the_previous_module) {
    TmpDir game("reone_test_lifetime_transition");
    TmpDir cwd("reone_test_lifetime_transition_cwd");
    makeInstallation(game, cwd);
    writeTransitionModules(game);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    auto expectOnlyA = [&]() {
        EXPECT_EQ("a base", find("probe"));
        for (const auto *id : {"a_base", "a_static", "a_area", "a_adx", "a_dlg", "a_loc"}) {
            EXPECT_TRUE(has(id)) << id;
        }
        for (const auto *id : {"b_base", "b_static", "b_dlg", "c_mod", "c_area", "c_static", "c_dlg"}) {
            EXPECT_FALSE(has(id)) << id;
        }
    };
    auto expectOnlyB = [&]() {
        EXPECT_EQ("b base", find("probe"));
        for (const auto *id : {"b_base", "b_static", "b_dlg"}) {
            EXPECT_TRUE(has(id)) << id;
        }
        for (const auto *id : {"a_base", "a_static", "a_area", "a_adx", "a_dlg", "a_loc", "c_mod"}) {
            EXPECT_FALSE(has(id)) << id;
        }
    };
    auto expectOnlyC = [&]() {
        EXPECT_EQ("c mod", find("probe"));
        EXPECT_TRUE(has("c_mod"));
        EXPECT_TRUE(has("c_area")) << "adjunct images coexist with the module archive";
        EXPECT_FALSE(has("c_static")) << "the MOD branch suppresses the static image";
        EXPECT_FALSE(has("c_dlg")) << "the MOD branch suppresses dialogue";
        for (const auto *id : {"a_base", "a_static", "a_dlg", "b_base", "b_static", "b_dlg"}) {
            EXPECT_FALSE(has(id)) << id;
        }
    };

    enterModule(*director, "a");
    expectOnlyA();
    auto sourcesForA = _count();

    enterModule(*director, "b");
    expectOnlyB();

    enterModule(*director, "a");
    expectOnlyA();
    EXPECT_EQ(sourcesForA, _count()) << "re-entering a module must not accumulate sources";

    // split -> MOD -> split.
    enterModule(*director, "c");
    expectOnlyC();

    enterModule(*director, "a");
    expectOnlyA();
    EXPECT_EQ(sourcesForA, _count());

    // MOD -> split -> MOD.
    enterModule(*director, "c");
    auto sourcesForC = _count();
    enterModule(*director, "b");
    expectOnlyB();
    enterModule(*director, "c");
    expectOnlyC();
    EXPECT_EQ(sourcesForC, _count());
}

TEST_F(SourceLifetimeDirectorTest, loading_the_same_module_twice_accumulates_nothing) {
    TmpDir game("reone_test_lifetime_same_module");
    TmpDir cwd("reone_test_lifetime_same_module_cwd");
    makeInstallation(game, cwd);
    writeTransitionModules(game);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    enterModule(*director, "a");
    auto after = _count();

    enterModule(*director, "a");
    EXPECT_EQ(after, _count());
    EXPECT_EQ("a base", find("probe"));

    enterModule(*director, "a");
    EXPECT_EQ(after, _count());
    EXPECT_EQ("a base", find("probe"));
}

TEST_F(SourceLifetimeDirectorTest, a_module_transition_does_not_unload_the_save) {
    TmpDir game("reone_test_lifetime_save_survives");
    TmpDir cwd("reone_test_lifetime_save_survives_cwd");
    makeInstallation(game, cwd);
    writeTransitionModules(game);
    writeSaveSlots(game);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    loadSave(*director, game.path, "slot_a");
    enterModule(*director, "a");
    EXPECT_EQ("from a", working(*director, "a_only"));

    enterModule(*director, "b");
    EXPECT_EQ("from a", working(*director, "a_only"));
    EXPECT_EQ("from a", working(*director, "common"));
}

TEST_F(SourceLifetimeDirectorTest, replacing_the_save_does_not_disturb_the_active_module) {
    TmpDir game("reone_test_lifetime_module_survives");
    TmpDir cwd("reone_test_lifetime_module_survives_cwd");
    makeInstallation(game, cwd);
    writeTransitionModules(game);
    writeSaveSlots(game);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    loadSave(*director, game.path, "slot_a");
    enterModule(*director, "a");

    loadSave(*director, game.path, "slot_b");
    EXPECT_TRUE(has("a_static")) << "the module's sources are not the save's to retire";
    EXPECT_TRUE(has("a_area"));
    EXPECT_EQ("a base", find("probe"));
    EXPECT_FALSE(has("a_only"));
}

// The module's own state, separately from its support sources.

TEST_F(SourceLifetimeDirectorTest, the_staged_module_state_goes_with_the_module) {
    TmpDir game("reone_test_lifetime_staged_state");
    TmpDir cwd("reone_test_lifetime_staged_state_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "a.rim", withArea({{"probe", ResType::Txt, "disk a"}}));
    writeRim(modules / "b.rim", withArea({{"probe", ResType::Txt, "disk b"}}));

    // The save holds state for module a only.
    auto staged = erfBytes(ErfWriter::FileType::MOD,
                           withArea({{"probe", ResType::Txt, "staged a"},
                                     {"staged_only", ResType::Txt, "staged a"}}));
    auto slot = game.mkdir("saves/slot_a");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"a", ResType::Sav, blob(staged)}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    loadSave(*director, game.path, "slot_a");
    enterModule(*director, "a");
    EXPECT_EQ("staged a", find("probe"));
    EXPECT_TRUE(has("staged_only"));

    enterModule(*director, "b");
    EXPECT_EQ("disk b", find("probe"));
    EXPECT_FALSE(has("staged_only")) << "the previous module's state is not the new module's";

    // The save working state remains active, so returning restores the same state.
    enterModule(*director, "a");
    EXPECT_EQ("staged a", find("probe"));
    EXPECT_TRUE(has("staged_only"));
}

// Failure.

/**
 * A module load that throws partway through leaves none of itself mounted.
 *
 * The staged archive is the failure point because a staged blob is read
 * eagerly. It is also the latest phase there is: the adjunct images are
 * already open when it runs.
 */
TEST_F(SourceLifetimeDirectorTest, a_module_that_fails_partway_leaves_none_of_itself_behind) {
    TmpDir game("reone_test_lifetime_module_failure");
    TmpDir cwd("reone_test_lifetime_module_failure_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    auto rims = game.mkdir("rims");
    writeRim(modules / "good.rim", withArea({{"probe", ResType::Txt, "good"}}));

    writeRim(modules / "broken.rim", withArea({{"probe", ResType::Txt, "broken base"}}));
    writeRim(rims / "broken_a.rim", {{"broken_area", ResType::Txt, "x"}});
    writeRim(rims / "broken_adx.rim", {{"broken_adx", ResType::Txt, "x"}});

    // Saved state for the module that is not a readable archive. It wins
    // primary selection, so the active-state phase tries to read it.
    auto slot = game.mkdir("saves/slot_a");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"broken", ResType::Sav, "not an archive at all"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    loadSave(*director, game.path, "slot_a");
    enterModule(*director, "good");
    auto beforeAttempt = _count();
    EXPECT_TRUE(has("probe"));

    EXPECT_THROW(enterModule(*director, "broken"), ValidationException);

    EXPECT_FALSE(has("broken_area")) << "sources opened before the failure must not reach the game";
    EXPECT_FALSE(has("broken_adx"));
    EXPECT_EQ("good", find("probe")) << "the module being left stays whole";
    EXPECT_EQ(beforeAttempt, _count());

    // Failing again starts from, and ends in, the same state.
    EXPECT_THROW(enterModule(*director, "broken"), ValidationException);
    EXPECT_EQ(beforeAttempt, _count());
    EXPECT_FALSE(has("broken_area"));

    // A good module still loads afterwards, with nothing of the failed one.
    enterModule(*director, "good");
    EXPECT_EQ("good", find("probe"));
    EXPECT_FALSE(has("broken_area"));
    EXPECT_EQ(beforeAttempt, _count());
}

/// Preparation has read everything by then, so nothing is known to fail here.
/// Should it, the module being left is gone and half of the next is no module.
TEST_F(SourceLifetimeDirectorTest, a_commit_that_fails_partway_leaves_nothing_of_either_module) {
    TmpDir game("reone_test_lifetime_commit_failure");
    TmpDir cwd("reone_test_lifetime_commit_failure_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", withArea({{"old_base", ResType::Txt, "old"}}));
    writeRim(modules / "next.rim", withArea({{"next_base", ResType::Txt, "base"}}));
    writeRim(modules / "next_s.rim", {{"next_static", ResType::Txt, "static"}});
    auto rejecting = std::make_unique<RejectingResources>(std::move(_resources), "");
    auto &resources = *rejecting;
    _resources = std::move(rejecting);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    auto globals = _count();
    enterModule(*director, "old");
    auto prepared = director->prepareModuleLoad("next", nullptr);

    resources.setRejectedName("next.rim");
    EXPECT_THROW(director->commitModuleLoad(std::move(prepared)), std::runtime_error);
    EXPECT_EQ(globals, _count());
    EXPECT_FALSE(has("old_base"));
    EXPECT_FALSE(has("next_static")) << "what was mounted before the failure is taken back";

    resources.setRejectedName("");
    enterModule(*director, "next");
    EXPECT_EQ("base", find("next_base"));
}

TEST_F(SourceLifetimeDirectorTest, a_non_exception_required_failure_refuses_the_module) {
    TmpDir game("reone_test_lifetime_required_result_failure");
    TmpDir cwd("reone_test_lifetime_required_result_failure_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    auto rims = game.mkdir("rims");
    writeRim(modules / "foo.rim", withArea({{"foo_base", ResType::Txt, "base"}}));
    writeRim(rims / "foo_a.rim", {{"foo_area", ResType::Txt, "area"}});
    writeRim(modules / "foo_s.rim", {{"foo_static", ResType::Txt, "static"}});
    rejectDiskMount("foo_s.rim");

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    auto globalCount = _count();

    EXPECT_THROW(enterModule(*director, "foo"), ResourceNotFoundException);
    EXPECT_EQ(globalCount, _count());
    EXPECT_FALSE(has("foo_area")) << "an adjunct opened before the required failure does not reach the game";
    EXPECT_FALSE(has("foo_base")) << "an ordinary active image is not the CURRENTGAME recovery route";
    EXPECT_FALSE(has("foo_static"));
}

TEST_F(SourceLifetimeDirectorTest, a_required_failure_can_recover_through_active_saved_state) {
    TmpDir game("reone_test_lifetime_required_recovery");
    TmpDir cwd("reone_test_lifetime_required_recovery_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim", withArea({{"disk_base", ResType::Txt, "disk"}}));
    auto rims = game.mkdir("rims");
    writeRim(rims / "foo_a.rim", {{"foo_area", ResType::Txt, "area"}});
    writeRim(modules / "foo_s.rim", {{"foo_static", ResType::Txt, "static"}});

    auto staged = erfBytes(ErfWriter::FileType::MOD,
                           withArea({{"recovered", ResType::Txt, "saved state"}}));
    auto slot = game.mkdir("saves/slot_a");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"foo", ResType::Sav, blob(staged)}});
    rejectDiskMount("foo_s.rim");

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    loadSave(*director, game.path, "slot_a");

    EXPECT_NO_THROW(enterModule(*director, "foo"));
    EXPECT_EQ("saved state", find("recovered"));
    EXPECT_TRUE(has("foo_area")) << "the recovered module transaction is committed";
    EXPECT_FALSE(has("foo_static"));
}

TEST_F(SourceLifetimeDirectorTest, a_module_with_sidecars_and_no_primary_is_refused) {
    TmpDir game("reone_test_lifetime_no_primary_sidecars");
    TmpDir cwd("reone_test_lifetime_no_primary_sidecars_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    auto rims = game.mkdir("rims");
    writeRim(rims / "foo_a.rim", {{"foo_area", ResType::Txt, "area"}});
    writeRim(modules / "foo_s.rim", {{"foo_static", ResType::Txt, "static"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    auto globalCount = _count();

    EXPECT_THROW(enterModule(*director, "foo"), ResourceNotFoundException);
    EXPECT_EQ(globalCount, _count());
    EXPECT_FALSE(has("foo_area"));
    EXPECT_FALSE(has("foo_static"));
}

TEST_F(SourceLifetimeDirectorTest, a_best_effort_failure_does_not_fail_the_module) {
    TmpDir game("reone_test_lifetime_best_effort_result");
    TmpDir cwd("reone_test_lifetime_best_effort_result_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim", withArea({{"foo_base", ResType::Txt, "base"}}));
    writeErf(modules / "foo_dlg.erf", ErfWriter::FileType::ERF,
             {{"foo_dialogue", ResType::Txt, "dialogue"}});
    rejectDiskMount("foo_dlg.erf");

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    EXPECT_NO_THROW(enterModule(*director, "foo"));
    EXPECT_EQ("base", find("foo_base"));
    EXPECT_FALSE(has("foo_dialogue"));
}
/// The same for an unreadable archive on disk. An archive is found unusable
/// as it is opened, so the load fails here; archivevalidation covers that
/// contract itself.
TEST_F(SourceLifetimeDirectorTest, a_corrupt_archive_on_disk_refuses_the_module) {
    TmpDir game("reone_test_lifetime_corrupt_disk");
    TmpDir cwd("reone_test_lifetime_corrupt_disk_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    auto rims = game.mkdir("rims");
    writeRim(modules / "broken.rim", withArea({{"probe", ResType::Txt, "broken base"}}));
    writeRim(rims / "broken_a.rim", {{"broken_area", ResType::Txt, "x"}});
    writeRim(rims / "broken_adx.rim", {{"broken_adx", ResType::Txt, "x"}});
    writeFile(modules / "broken_s.rim", "not a rim at all");

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    auto globals = _count();

    EXPECT_THROW(enterModule(*director, "broken"), ValidationException);

    EXPECT_FALSE(has("broken_area"));
    EXPECT_FALSE(has("broken_adx"));
    EXPECT_EQ(globals, _count()) << "nothing of the failed module may remain";
}

TEST_F(SourceLifetimeDirectorTest, an_absent_optional_source_is_not_a_failure) {
    TmpDir game("reone_test_lifetime_optional_absent");
    TmpDir cwd("reone_test_lifetime_optional_absent_cwd");
    makeInstallation(game, cwd);

    // No adjunct images, no dialogue archive, no localization: every optional
    // family of this module is missing.
    auto modules = game.path / "modules";
    writeRim(modules / "lonely.rim", withArea({{"probe", ResType::Txt, "base"}}));
    writeRim(modules / "lonely_s.rim", {{"static_only", ResType::Txt, "static"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    EXPECT_NO_THROW(enterModule(*director, "lonely"));
    EXPECT_EQ("base", find("probe"));
    EXPECT_TRUE(has("static_only")) << "a missing optional family does not roll back a good one";
}

TEST_F(SourceLifetimeDirectorTest, nwm_state_is_replaced_across_nwm_and_ordinary_transitions) {
    TmpDir game("reone_test_lifetime_nwm_transitions");
    TmpDir cwd("reone_test_lifetime_nwm_transitions_cwd");
    makeInstallation(game, cwd);
    auto nwm = game.mkdir("nwm");
    auto modules = game.path / "modules";
    writeErf(nwm / "a.nwm", ErfWriter::FileType::MOD,
             withArea({{"probe", ResType::Txt, "nwm a"}, {"a_only", ResType::Txt, "a"}}));
    writeErf(nwm / "b.nwm", ErfWriter::FileType::MOD,
             withArea({{"probe", ResType::Txt, "nwm b"}, {"b_only", ResType::Txt, "b"}}));
    writeErf(modules / "ordinary.mod", ErfWriter::FileType::MOD,
             withArea({{"probe", ResType::Txt, "ordinary"}, {"ordinary_only", ResType::Txt, "m"}}));

    auto director = makeDirector(game.path);
    { CwdGuard guard(cwd.path); director->init(); }
    auto globals = _count();

    enterModule(*director, "a");
    EXPECT_EQ("nwm a", find("probe"));
    EXPECT_EQ(globals + 1, _count());
    enterModule(*director, "b");
    EXPECT_EQ("nwm b", find("probe"));
    EXPECT_FALSE(has("a_only"));
    EXPECT_EQ(globals + 1, _count());
    enterModule(*director, "a");
    EXPECT_EQ("nwm a", find("probe"));
    EXPECT_FALSE(has("b_only"));
    EXPECT_EQ(globals + 1, _count());
    enterModule(*director, "ordinary");
    EXPECT_EQ("ordinary", find("probe"));
    EXPECT_FALSE(has("a_only"));
    EXPECT_EQ(globals + 1, _count());
    enterModule(*director, "a");
    EXPECT_EQ("nwm a", find("probe"));
    EXPECT_FALSE(has("ordinary_only"));
    EXPECT_EQ(globals + 1, _count());
}

TEST_F(SourceLifetimeDirectorTest, a_corrupt_selected_nwm_leaves_the_module_being_left_whole) {
    TmpDir game("reone_test_lifetime_nwm_corrupt");
    TmpDir cwd("reone_test_lifetime_nwm_corrupt_cwd");
    makeInstallation(game, cwd);
    auto nwm = game.mkdir("nwm");
    writeErf(nwm / "good.nwm", ErfWriter::FileType::MOD,
             withArea({{"good_only", ResType::Txt, "good"}}));
    writeFile(nwm / "broken.nwm", "not an erf");
    auto director = makeDirector(game.path);
    { CwdGuard guard(cwd.path); director->init(); }
    enterModule(*director, "good");
    ASSERT_TRUE(has("good_only"));
    auto before = _count();
    EXPECT_THROW(enterModule(*director, "broken"), ValidationException);
    EXPECT_TRUE(has("good_only"));
    EXPECT_EQ(before, _count());
}

/// K1 is not activated, so its sources are unplaced. Ownership is generic and
/// applies to it all the same.
class K1SourceLifetimeTest : public SourceLifetimeDirectorTest {};

TEST_F(K1SourceLifetimeTest, retires_module_sources_on_the_activated_path) {
    TmpDir game("reone_test_lifetime_k1");
    TmpDir cwd("reone_test_lifetime_k1_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "a.rim", withArea({{"probe", ResType::Txt, "a base"}, {"a_base", ResType::Txt, "x"}}));
    writeRim(modules / "a_s.rim", {{"a_static", ResType::Txt, "x"}});
    writeRim(modules / "b.rim", withArea({{"probe", ResType::Txt, "b base"}, {"b_base", ResType::Txt, "x"}}));

    auto director = makeDirector(game.path, GameID::KotOR);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    enterModule(*director, "a");
    EXPECT_EQ("a base", find("probe"));
    EXPECT_TRUE(has("a_static"));
    auto sourcesForA = _count();

    enterModule(*director, "b");
    EXPECT_EQ("b base", find("probe"));
    EXPECT_FALSE(has("a_base"));
    EXPECT_FALSE(has("a_static")) << "the activated stack is retired by owner too";

    enterModule(*director, "a");
    EXPECT_EQ("a base", find("probe"));
    EXPECT_EQ(sourcesForA, _count());
}

TEST_F(K1SourceLifetimeTest, replaces_save_working_state_on_the_activated_path) {
    TmpDir game("reone_test_lifetime_k1_saves");
    TmpDir cwd("reone_test_lifetime_k1_saves_cwd");
    makeInstallation(game, cwd);
    writeSaveSlots(game);

    auto director = makeDirector(game.path, GameID::KotOR);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    loadSave(*director, game.path, "slot_a");
    EXPECT_EQ("from a", working(*director, "a_only"));

    loadSave(*director, game.path, "slot_b");
    EXPECT_EQ("from b", working(*director, "common"));
    EXPECT_EQ("<not found>", working(*director, "a_only"));
}

