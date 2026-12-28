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
 * Activated K2 module loading, against real backends.
 *
 * These tests observe returned bytes rather than mount calls: a mount sequence
 * can look right and still resolve wrongly, because a source's priority comes
 * from its bucket and not from when it was mounted.
 *
 * The K1 characterization suite in lookup.cpp continues to describe the shared activated path, which this does not change.
 */

#include "reone/audio/di/module.h"
#include "reone/audio/options.h"
#include "reone/graphics/di/module.h"
#include "reone/script/di/module.h"
#include <algorithm>
#include <atomic>
#include <thread>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/resource/di/module.h"
#include "reone/graphics/options.h"
#include "reone/resource/director.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/exception/stalepreparation.h"
#include "reone/graphics/model.h"
#include "reone/resource/gff.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/resource/format/rimwriter.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/jobs.h"
#include "reone/system/stream/fileoutput.h"
#include "reone/system/stream/memoryoutput.h"

#include "../fixtures/archive.h"
#include "../fixtures/modelfiles.h"
#include "../fixtures/resource.h"
#include "../fixtures/system.h"

using namespace reone;
using namespace reone::resource;

using testing::NiceMock;
using testing::Return;

namespace {

ByteBuffer bytes(std::string_view value) {
    return ByteBuffer(value.begin(), value.end());
}

std::string gffBlob(std::string_view signature, const Gff &gff) {
    auto encoded = GffWriter(
                       GffFileFormat::v32(std::string(signature)), gff)
                       .toBytes();
    return std::string(encoded.begin(), encoded.end());
}

struct NamedRes {
    std::string resRef;
    ResType type;
    std::string data;
};

std::vector<NamedRes> structuralModule(
    const std::string &area,
    std::string marker = {}) {
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newResRef("Mod_Entry_Area", area))
                   .build();
    auto are = Gff::Builder().build();
    auto git = Gff::Builder().build();
    std::vector<NamedRes> result {
        {"module", ResType::Ifo, gffBlob("IFO ", *ifo)},
        {area, ResType::Are, gffBlob("ARE ", *are)},
        {area, ResType::Git, gffBlob("GIT ", *git)},
        {area, ResType::Lyt,
         "beginlayout\nroomcount 0\ntrackcount 0\nobstaclecount 0\ndonelayout\n"}};
    if (!marker.empty()) {
        result.push_back({marker, ResType::Txt, marker});
    }
    return result;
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

ByteBuffer rimBytes(const std::vector<NamedRes> &resources) {
    RimWriter writer;
    for (const auto &res : resources) {
        writer.add(RimWriter::Resource {res.resRef, res.type, bytes(res.data)});
    }
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(stream);
    return buffer;
}

void writeBuffer(const std::filesystem::path &path, const ByteBuffer &buffer) {
    FileOutputStream stream(path);
    if (!buffer.empty()) {
        stream.write(buffer.data(), buffer.size());
    }
}

void writeErf(const std::filesystem::path &path,
              ErfWriter::FileType fileType,
              const std::vector<NamedRes> &resources) {
    writeBuffer(path, erfBytes(fileType, resources));
}

void writeRim(const std::filesystem::path &path, const std::vector<NamedRes> &resources) {
    writeBuffer(path, rimBytes(resources));
}

void writeFile(const std::filesystem::path &path, const std::string &data) {
    FileOutputStream stream(path);
    stream.write(data.data(), data.size());
}

/// An archive as a resource payload, for nesting one inside another.
std::string blob(const ByteBuffer &buffer) {
    return std::string(buffer.begin(), buffer.end());
}

/// A module-save table listing one module and whether it may be saved.
std::shared_ptr<TwoDA> moduleSaveTable(const std::string &moduleRoot, const std::string &includeInSave) {
    return TwoDA::Builder()
        .columns({"modulename", "includeinsave"})
        .row(moduleRoot, {moduleRoot, includeInSave})
        .build();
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

/// ResourceDirector::init loads shaderpack.erf from the working directory.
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

class K2ModuleLoadingTest : public testing::Test {
protected:
    void SetUp() override {
        _resources = std::make_unique<Resources>();
        _auxResources = std::make_unique<Resources>();
    }

    /// A minimal installation. Every test needs a modules directory and a
    /// shader pack, because the director mounts both unconditionally.
    void makeInstallation(TmpDir &game, TmpDir &cwd) {
        writeErf(cwd.path / "shaderpack.erf", ErfWriter::FileType::ERF, {});
        game.mkdir("modules");
    }

    std::unique_ptr<ResourceDirector> makeDirector(
        const std::filesystem::path &gamePath,
        OdysseyResourceRoots roots = {},
        GameID game = GameID::TSL,
        IJobService *jobs = nullptr) {
        return std::make_unique<ResourceDirector>(
            game,
            gamePath,
            _graphicsOpt,
            *_resources,
            *_auxResources,
            _twoDas,
            std::move(roots),
            jobs,
            &_clock);
    }

    std::string find(const std::string &resRef, ResType type = ResType::Txt) {
        return dataOf(_resources->find(ResourceId(resRef, type)));
    }

    bool has(const std::string &resRef, ResType type = ResType::Txt) {
        return static_cast<bool>(_resources->find(ResourceId(resRef, type)));
    }

    graphics::GraphicsOptions _graphicsOpt;

    NiceMock<MockTwoDAs> _twoDas;
    MockClock _clock;

    std::unique_ptr<IResources> _resources;
    std::unique_ptr<IResources> _auxResources;
};

// Buckets, not mount order, decide the winner.

TEST_F(K2ModuleLoadingTest, resolves_global_and_module_sources_in_raw_lookup_order) {
    TmpDir game("reone_test_k2_order");
    TmpDir cwd("reone_test_k2_order_cwd");
    makeInstallation(game, cwd);

    auto override_ = game.mkdir("override");
    writeFile(override_ / "loose.txt", "override");
    writeErf(game.path / "patch.erf", ErfWriter::FileType::ERF,
             {{"loose", ResType::Txt, "patch"},
              {"class1", ResType::Txt, "patch"}});

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim",
             {{"loose", ResType::Txt, "module image"},
              {"class1", ResType::Txt, "module image"},
              {"image", ResType::Txt, "module image"}});
    writeErf(modules / "foo_dlg.erf", ErfWriter::FileType::ERF,
             {{"image", ResType::Txt, "module class 2"},
              {"class2", ResType::Txt, "module class 2"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("foo");

    EXPECT_EQ("override", find("loose")) << "a loose directory outranks every archive";
    EXPECT_EQ("patch", find("class1")) << "class 1 outranks a module resource image";
    EXPECT_EQ("module image", find("image")) << "a resource image outranks class 2";
    EXPECT_EQ("module class 2", find("class2"));
}

TEST_F(K2ModuleLoadingTest, prefers_the_adx_image_then_the_area_image_over_the_module_archive) {
    TmpDir game("reone_test_k2_adjunct");
    TmpDir cwd("reone_test_k2_adjunct_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeErf(modules / "foo.mod", ErfWriter::FileType::MOD,
             {{"shared", ResType::Txt, "mod"},
              {"a_vs_mod", ResType::Txt, "mod"}});
    auto rims = game.mkdir("rims");
    writeRim(rims / "foo_a.rim",
             {{"shared", ResType::Txt, "area image"},
              {"a_vs_mod", ResType::Txt, "area image"}});
    writeRim(rims / "foo_adx.rim", {{"shared", ResType::Txt, "adx image"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("foo");

    EXPECT_EQ("adx image", find("shared")) << "_adx is mounted after _a inside the image bucket";
    EXPECT_EQ("area image", find("a_vs_mod")) << "an adjunct image outranks the class-2 module archive";
}

TEST_F(K2ModuleLoadingTest, suppresses_the_static_and_dialogue_sources_when_a_module_archive_exists) {
    TmpDir game("reone_test_k2_mod_branch");
    TmpDir cwd("reone_test_k2_mod_branch_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeErf(modules / "foo.mod", ErfWriter::FileType::MOD, {{"from_mod", ResType::Txt, "mod"}});
    writeRim(modules / "foo_s.rim", {{"from_static", ResType::Txt, "static"}});
    writeErf(modules / "foo_dlg.erf", ErfWriter::FileType::ERF, {{"from_dlg", ResType::Txt, "dialogue"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("foo");

    EXPECT_EQ("mod", find("from_mod"));
    EXPECT_FALSE(has("from_static")) << "the MOD branch suppresses _s";
    EXPECT_FALSE(has("from_dlg")) << "the MOD branch suppresses _dlg";
}

TEST_F(K2ModuleLoadingTest, mounts_the_static_and_dialogue_sources_in_the_split_branch) {
    TmpDir game("reone_test_k2_split");
    TmpDir cwd("reone_test_k2_split_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim", {{"from_rim", ResType::Txt, "rim"}});
    writeRim(modules / "foo_s.rim",
             {{"from_static", ResType::Txt, "static"},
              {"shared", ResType::Txt, "static"}});
    writeErf(modules / "foo_dlg.erf", ErfWriter::FileType::ERF,
             {{"from_dlg", ResType::Txt, "dialogue"},
              {"shared", ResType::Txt, "dialogue"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("foo");

    EXPECT_EQ("rim", find("from_rim"));
    EXPECT_EQ("static", find("from_static"));
    EXPECT_EQ("dialogue", find("from_dlg"));
    EXPECT_EQ("static", find("shared")) << "every image source outranks the dialogue archive";
}

TEST_F(K2ModuleLoadingTest, mounts_localization_from_the_module_and_lips_locations) {
    TmpDir game("reone_test_k2_loc");
    TmpDir cwd("reone_test_k2_loc_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim", {{"anything", ResType::Txt, "rim"}});
    writeErf(modules / "foo_loc.mod", ErfWriter::FileType::MOD,
             {{"from_module_loc", ResType::Txt, "module loc"},
              {"shared_loc", ResType::Txt, "module loc"}});
    auto lips = game.mkdir("lips");
    writeErf(lips / "foo_loc.mod", ErfWriter::FileType::MOD,
             {{"from_lips_loc", ResType::Txt, "lips loc"},
              {"shared_loc", ResType::Txt, "lips loc"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("foo");

    EXPECT_EQ("module loc", find("from_module_loc"));
    EXPECT_EQ("lips loc", find("from_lips_loc"));
    EXPECT_EQ("lips loc", find("shared_loc")) << "the lips location is consulted after the module location";
}

// Saved state staged inside an archive already in scope.

TEST_F(K2ModuleLoadingTest, prefers_the_staged_image_over_the_staged_archive) {
    TmpDir game("reone_test_k2_staged");
    TmpDir cwd("reone_test_k2_staged_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim", {{"state", ResType::Txt, "disk rim"}});

    auto slot = game.mkdir("saves/000001");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"foo", ResType::Rsv, blob(rimBytes({{"state", ResType::Txt, "staged image"}}))},
              {"foo", ResType::Sav, blob(erfBytes(ErfWriter::FileType::MOD, {{"state", ResType::Txt, "staged archive"}}))}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onGameLoad("000001");
    director->onModuleLoad("foo");

    // The image wins selection, so the active table takes its image form. The
    // archive existing alongside it must not turn the active table into class 2.
    EXPECT_EQ("staged image", find("state"));
}

TEST_F(K2ModuleLoadingTest, mounts_the_staged_archive_when_no_staged_image_exists) {
    TmpDir game("reone_test_k2_staged_archive");
    TmpDir cwd("reone_test_k2_staged_archive_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeErf(modules / "foo.mod", ErfWriter::FileType::MOD, {{"state", ResType::Txt, "disk mod"}});

    auto nested = erfBytes(ErfWriter::FileType::MOD, {{"state", ResType::Txt, "staged archive"}});
    auto slot = game.mkdir("saves/000001");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"foo", ResType::Sav, blob(nested)}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onGameLoad("000001");
    director->onModuleLoad("foo");

    EXPECT_EQ("staged archive", find("state"))
        << "the active table is mounted last, so it wins its bucket against the disk archive";
}

TEST_F(K2ModuleLoadingTest, keeps_loose_metadata_separate_from_outer_working_state) {
    TmpDir game("reone_test_k2_save_scope");
    TmpDir cwd("reone_test_k2_save_scope_cwd");
    makeInstallation(game, cwd);

    auto slot = game.mkdir("saves/000001");
    writeFile(slot / "loose.txt", "save folder");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"loose", ResType::Txt, "save archive"},
              {"archive_only", ResType::Txt, "save archive"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onGameLoad("000001");

    // The two save surfaces are explicit, so a shared id is not rank-resolved.
    EXPECT_EQ("save folder", dataOf(director->findSaveMetadata(ResourceId("loose", ResType::Txt))));
    EXPECT_EQ("save archive", dataOf(director->findSaveWorking(ResourceId("archive_only", ResType::Txt))))
        << "working-state members remain available through the explicit session route";
}

// Saved-state eligibility.

TEST_F(K2ModuleLoadingTest, ignores_staged_state_for_a_module_the_save_table_excludes) {
    TmpDir game("reone_test_k2_excluded");
    TmpDir cwd("reone_test_k2_excluded_cwd");
    makeInstallation(game, cwd);

    writeRim(game.path / "modules" / "foo.rim", {{"state", ResType::Txt, "disk rim"}});

    auto nested = erfBytes(ErfWriter::FileType::MOD, {{"state", ResType::Txt, "staged archive"}});
    auto slot = game.mkdir("saves/000001");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"foo", ResType::Sav, blob(nested)}});

    EXPECT_CALL(_twoDas, get("modulesave")).WillRepeatedly(Return(moduleSaveTable("foo", "0")));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onGameLoad("000001");
    director->onModuleLoad("foo");

    EXPECT_EQ("disk rim", find("state")) << "an excluded module may not be entered from saved state";
}

TEST_F(K2ModuleLoadingTest, includes_a_module_the_save_table_does_not_mention) {
    TmpDir game("reone_test_k2_absent_row");
    TmpDir cwd("reone_test_k2_absent_row_cwd");
    makeInstallation(game, cwd);

    writeRim(game.path / "modules" / "foo.rim", {{"state", ResType::Txt, "disk rim"}});

    auto nested = erfBytes(ErfWriter::FileType::MOD, {{"state", ResType::Txt, "staged archive"}});
    auto slot = game.mkdir("saves/000001");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF,
             {{"foo", ResType::Sav, blob(nested)}});

    // A table that lists other modules supplies no exclusion for this one.
    EXPECT_CALL(_twoDas, get("modulesave")).WillRepeatedly(Return(moduleSaveTable("bar", "0")));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onGameLoad("000001");
    director->onModuleLoad("foo");

    EXPECT_EQ("staged archive", find("state"));
}

TEST_F(K2ModuleLoadingTest, reads_each_module_save_rule_from_the_save_table) {
    TmpDir game("reone_test_k2_save_rules");
    TmpDir cwd("reone_test_k2_save_rules_cwd");
    makeInstallation(game, cwd);

    // Shaped as the shipped tables are, values in any case, with empty cells.
    std::shared_ptr<TwoDA> table = TwoDA::Builder()
                     .columns({"modulename", "includeinsave", "autosaveonenter",
                               "areaname", "savegroup", "deletesavegrouponenter"})
                     .row("forced", {"forced", "1", "force", "", "2", ""})
                     .row("never", {"never", "0", "NO", "", "", ""})
                     .row("enabled", {"enabled", "1", "Yes", "", "2", "3"})
                     .row("other", {"other", "1", "later", "", "3", ""})
                     .row("blank", {"blank", "", "", "", "", ""})
                     .row("Upper", {"UPPER", "1", "yes", "", "3", ""})
                     .build();
    EXPECT_CALL(_twoDas, get("modulesave")).WillRepeatedly(Return(table));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }

    auto forced = director->moduleSaveRules("forced");
    EXPECT_TRUE(forced.includeInSave);
    EXPECT_EQ(ModuleAutosave::Always, forced.autosaveOnEnter);
    EXPECT_FALSE(forced.deleteSaveGroupOnEnter);

    auto never = director->moduleSaveRules("never");
    EXPECT_FALSE(never.includeInSave);
    EXPECT_EQ(ModuleAutosave::Never, never.autosaveOnEnter);

    auto enabled = director->moduleSaveRules("enabled");
    EXPECT_EQ(ModuleAutosave::WhenEnabledAndDue, enabled.autosaveOnEnter);
    EXPECT_EQ(std::optional<int>(3), enabled.deleteSaveGroupOnEnter);

    EXPECT_EQ(ModuleAutosave::WhenDue, director->moduleSaveRules("other").autosaveOnEnter);

    // A row with no values, and a module the table does not list, are saved
    // and autosave on every entry.
    for (const auto &module : {"blank", "absent"}) {
        SCOPED_TRACE(module);
        auto rules = director->moduleSaveRules(module);
        EXPECT_TRUE(rules.includeInSave);
        EXPECT_EQ(ModuleAutosave::Always, rules.autosaveOnEnter);
        EXPECT_FALSE(rules.deleteSaveGroupOnEnter);
    }

    // A module is found by its row label in any case.
    EXPECT_FALSE(director->moduleSaveRules("NEVER").includeInSave);

    // A save group lists its modules by name, in lower case.
    EXPECT_EQ((std::vector<std::string> {"forced", "enabled"}), director->saveGroupModules(2));
    EXPECT_EQ((std::vector<std::string> {"other", "upper"}), director->saveGroupModules(3));
    EXPECT_TRUE(director->saveGroupModules(5).empty());
}

// Module names.

TEST_F(K2ModuleLoadingTest, never_reports_a_sidecar_as_a_module) {
    TmpDir game("reone_test_k2_names");
    TmpDir cwd("reone_test_k2_names_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim", {});
    writeRim(modules / "foo_s.rim", {});
    writeErf(modules / "foo_dlg.erf", ErfWriter::FileType::ERF, {});
    writeErf(modules / "bar.mod", ErfWriter::FileType::MOD, {});

    // The lips location holds global archives that are not modules, and is
    // searched for a known module's support archives only.
    auto lips = game.mkdir("lips");
    writeErf(lips / "global.mod", ErfWriter::FileType::MOD, {});
    writeErf(lips / "localization.mod", ErfWriter::FileType::MOD, {});
    writeErf(lips / "foo_loc.mod", ErfWriter::FileType::MOD, {});

    auto director = makeDirector(game.path);

    EXPECT_EQ((std::set<std::string> {"bar", "foo"}), director->moduleNames());
}

// Transitions.

TEST_F(K2ModuleLoadingTest, drops_the_previous_module_sources_on_a_transition) {
    TmpDir game("reone_test_k2_transition");
    TmpDir cwd("reone_test_k2_transition_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "foo.rim", {{"shared", ResType::Txt, "foo"}, {"foo_only", ResType::Txt, "foo"}});
    writeRim(modules / "bar.rim", {{"shared", ResType::Txt, "bar"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }

    director->onModuleLoad("foo");
    EXPECT_EQ("foo", find("shared"));

    director->onModuleLoad("bar");
    EXPECT_EQ("bar", find("shared"));
    EXPECT_FALSE(has("foo_only")) << "sources of the previous module must not survive a transition";

    // A module already visited must load identically the second time.
    director->onModuleLoad("foo");
    EXPECT_EQ("foo", find("shared"));
    EXPECT_TRUE(has("foo_only"));
}

// Sources that are not Odyssey game data.

TEST_F(K2ModuleLoadingTest, keeps_streamed_audio_out_of_the_odyssey_resource_list) {
    TmpDir game("reone_test_k2_streams");
    TmpDir cwd("reone_test_k2_streams_cwd");
    makeInstallation(game, cwd);

    auto music = game.mkdir("streammusic");
    writeFile(music / "track.wav", "streamed");
    auto override_ = game.mkdir("override");
    writeFile(override_ / "track.wav", "override");

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }

    // Streamed audio has no bucket, so it cannot be ranked against Odyssey
    // sources at all and does not appear in the game's resource list. Which of
    // the two a clip is read from is the streaming subsystem's decision, and is
    // covered by the AudioClips tests.
    EXPECT_EQ("override", find("track", ResType::Wav));
    EXPECT_EQ("streamed", dataOf(_auxResources->find(ResourceId("track", ResType::Wav))));
}

TEST_F(K2ModuleLoadingTest, mounts_every_odyssey_source_into_one_placed_order) {
    // The registry remains homogeneous; the explicit save assertion separately
    // proves working state remains usable without mounting the outer archive.
    TmpDir game("reone_test_k2_homogeneous");
    TmpDir cwd("reone_test_k2_homogeneous_cwd");
    makeInstallation(game, cwd);

    writeErf(game.path / "patch.erf", ErfWriter::FileType::ERF, {{"p", ResType::Txt, "patch"}});
    game.mkdir("override");
    game.mkdir("texturepacks");
    game.mkdir("streammusic");
    auto lips = game.mkdir("lips");
    writeErf(lips / "global.mod", ErfWriter::FileType::MOD, {{"g", ResType::Txt, "global lips"}});
    writeRim(game.path / "modules" / "foo.rim", {{"m", ResType::Txt, "module"}});

    auto slot = game.mkdir("saves/000001");
    writeErf(slot / "savegame.sav", ErfWriter::FileType::ERF, {{"s", ResType::Txt, "save"}});

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        EXPECT_NO_THROW(director->init());
    }
    EXPECT_NO_THROW(director->onGameLoad("000001"));
    EXPECT_NO_THROW(director->onModuleLoad("foo"));

    EXPECT_EQ("patch", find("p"));
    EXPECT_EQ("global lips", find("g"));
    EXPECT_EQ("module", find("m"));
    EXPECT_EQ("save", dataOf(director->findSaveWorking(ResourceId("s", ResType::Txt))));
}

TEST_F(K2ModuleLoadingTest, admits_a_later_loose_directory_mounted_by_another_caller) {
    // The toolkit mounts the resources directory itself when there is no key
    // table. That lands in the same list the director just filled, so it has to
    // be placed the same way; leaving it unplaced would be rejected.
    TmpDir game("reone_test_k2_late_folder");
    TmpDir cwd("reone_test_k2_late_folder_cwd");
    makeInstallation(game, cwd);

    auto override_ = game.mkdir("override");
    writeFile(override_ / "shared.txt", "override");

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }

    auto loose = game.mkdir("loose");
    writeFile(loose / "shared.txt", "late folder");

    std::optional<ResourceSourceBucket> bucket;
    if (usesBucketedLookup(GameID::TSL)) {
        bucket = ResourceSourceBucket::LooseDirectory;
    }
    ASSERT_NO_THROW(_resources->addFolder(loose, ResourceOwner::Global, bucket));

    EXPECT_EQ("late folder", find("shared")) << "the source added last wins inside its own bucket";
}

TEST_F(K2ModuleLoadingTest, mounts_bound_live_packages_in_fixed_global_order) {
    TmpDir game("reone_test_live_global");
    TmpDir cwd("reone_test_live_global_cwd");
    TmpDir live1("reone_test_live_global_1");
    TmpDir live2("reone_test_live_global_2");
    makeInstallation(game, cwd);

    reone::test::writeKeyBif(live1.path, "data/live1.bif",
                             {{"key_shared", ResType::Txt, "live1 key"}});
    std::filesystem::rename(live1.path / "chitin.key", live1.path / "live1.key");
    reone::test::writeKeyBif(live2.path, "data/live2.bif",
                             {{"key_shared", ResType::Txt, "live2 key"}});
    std::filesystem::rename(live2.path / "chitin.key", live2.path / "live2.key");

    auto rims1 = live1.mkdir("RIMSXBOX");
    auto rims2 = live2.mkdir("RIMSXBOX");
    // A malformed member is independent: the later MOD and DX image still mount.
    writeFile(rims1 / "live1.rim", "broken");
    writeRim(rims1 / "live1dx.rim",
             {{"image_shared", ResType::Txt, "live1 dx"},
              {"after_broken", ResType::Txt, "live1 dx"}});
    writeRim(rims2 / "live2.rim", {{"image_shared", ResType::Txt, "live2 base"}});
    writeRim(rims2 / "live2dx.rim", {{"image_shared", ResType::Txt, "live2 dx"}});

    writeErf(live1.path / "live1.mod", ErfWriter::FileType::MOD,
             {{"class2_shared", ResType::Txt, "live1 mod"},
              {"after_broken_mod", ResType::Txt, "live1 mod"}});
    writeErf(live2.path / "live2.mod", ErfWriter::FileType::MOD,
             {{"class2_shared", ResType::Txt, "live2 mod"}});

    auto override1 = live1.mkdir("OVERRIDE");
    auto override2 = live2.mkdir("OVERRIDE");
    writeErf(override1 / "textures.erf", ErfWriter::FileType::ERF,
             {{"class1_shared", ResType::Txt, "live1 textures"}});
    writeErf(override2 / "textures.mod", ErfWriter::FileType::MOD,
             {{"class1_shared", ResType::Txt, "live2 textures"}});
    writeErf(live2.path / "unlisted.erf", ErfWriter::FileType::ERF,
             {{"unlisted", ResType::Txt, "must stay absent"}});
    auto implicit = game.mkdir("LIVE3");
    writeErf(implicit / "live3.mod", ErfWriter::FileType::MOD,
             {{"implicit_live", ResType::Txt, "must stay absent"}});

    OdysseyResourceRoots roots;
    roots.livePackages[0] = live1.path;
    roots.livePackages[1] = live2.path;
    auto director = makeDirector(game.path, roots);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        ASSERT_NO_THROW(director->init());
    }

    EXPECT_EQ("live2 key", find("key_shared"));
    EXPECT_EQ("live2 dx", find("image_shared"));
    EXPECT_EQ("live2 mod", find("class2_shared"));
    EXPECT_EQ("live2 textures", find("class1_shared"));
    EXPECT_EQ("live1 dx", find("after_broken"));
    EXPECT_EQ("live1 mod", find("after_broken_mod"));
    EXPECT_FALSE(has("unlisted"));
    EXPECT_FALSE(has("implicit_live"));
}

TEST_F(K2ModuleLoadingTest, configured_k2_override_roots_mount_in_natural_order) {
    TmpDir game("reone_test_configured_override");
    TmpDir cwd("reone_test_configured_override_cwd");
    TmpDir localized("reone_test_configured_override_localized");
    TmpDir subscribed("reone_test_configured_override_subscribed");
    makeInstallation(game, cwd);

    auto base = game.mkdir("override");
    auto first = localized.mkdir("override");
    auto second = subscribed.mkdir("override");
    writeFile(base / "shared.txt", "base");
    writeFile(first / "shared.txt", "localized");
    writeFile(second / "shared.txt", "subscribed");

    OdysseyResourceRoots roots;
    roots.k2OverrideRoots = {localized.path, subscribed.path};
    auto director = makeDirector(game.path, roots);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }

    EXPECT_EQ("subscribed", find("shared"));
}

TEST_F(K2ModuleLoadingTest, live_primary_selection_uses_package_order_not_global_recency) {
    TmpDir game("reone_test_live_primary");
    TmpDir cwd("reone_test_live_primary_cwd");
    TmpDir live1("reone_test_live_primary_1");
    TmpDir live2("reone_test_live_primary_2");
    makeInstallation(game, cwd);

    writeErf(live1.mkdir("MODULES") / "foo.mod", ErfWriter::FileType::MOD,
             {{"primary", ResType::Txt, "live1"}});
    writeErf(live2.mkdir("MODULES") / "foo.mod", ErfWriter::FileType::MOD,
             {{"primary", ResType::Txt, "live2"}});

    OdysseyResourceRoots roots;
    roots.livePackages[0] = live1.path;
    roots.livePackages[1] = live2.path;
    auto director = makeDirector(game.path, roots);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("foo");

    EXPECT_EQ("live1", find("primary"));
}

TEST_F(K2ModuleLoadingTest, preserves_the_game_specific_modules_versus_live_primary_order) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        _resources->clear();
        _auxResources->clear();
        TmpDir game(gameId == GameID::KotOR ? "reone_test_k1_live_primary"
                                            : "reone_test_k2_live_primary");
        TmpDir cwd(gameId == GameID::KotOR ? "reone_test_k1_live_primary_cwd"
                                          : "reone_test_k2_live_primary_cwd");
        TmpDir live(gameId == GameID::KotOR ? "reone_test_k1_live_root"
                                            : "reone_test_k2_live_root");
        makeInstallation(game, cwd);
        writeErf(game.path / "modules" / "foo.mod", ErfWriter::FileType::MOD,
                 {{"primary", ResType::Txt, "ordinary"}});
        writeErf(live.mkdir("MODULES") / "foo.mod", ErfWriter::FileType::MOD,
                 {{"primary", ResType::Txt, "live"}});

        OdysseyResourceRoots roots;
        roots.livePackages[0] = live.path;
        auto director = makeDirector(game.path, roots, gameId);
        {
            CwdGuard guard(cwd.path);
            director->setDataDirectories({cwd.path});
            director->init();
        }
        director->onModuleLoad("foo");

        EXPECT_EQ(gameId == GameID::KotOR ? "ordinary" : "live", find("primary"));
    }
}

TEST_F(K2ModuleLoadingTest, activates_the_default_nwm_root_directly_for_both_games) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        _resources->clear();
        _auxResources->clear();
        TmpDir game(gameId == GameID::KotOR ? "reone_test_k1_nwm" : "reone_test_k2_nwm");
        TmpDir cwd(gameId == GameID::KotOR ? "reone_test_k1_nwm_cwd" : "reone_test_k2_nwm_cwd");
        makeInstallation(game, cwd);
        writeErf(game.mkdir("nwm") / "foo.nwm", ErfWriter::FileType::MOD,
                 {{"nwm_only", ResType::Txt, "nwm"}});
        auto director = makeDirector(game.path, {}, gameId);
        { CwdGuard guard(cwd.path); director->setDataDirectories({cwd.path}); director->init(); }
        director->onModuleLoad("foo");
        EXPECT_EQ("nwm", find("nwm_only"));
        _resources->clearOwner(ResourceOwner::ActiveModuleState);
        EXPECT_FALSE(has("nwm_only")) << "NWM must use the active-state owner";
        EXPECT_THAT(director->moduleNames(), testing::Contains("foo"));
    }
}

TEST_F(K2ModuleLoadingTest, nwm_precedes_every_unsaved_disk_primary) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        _resources->clear();
        _auxResources->clear();
        TmpDir game(gameId == GameID::KotOR ? "reone_test_k1_nwm_order" : "reone_test_k2_nwm_order");
        TmpDir cwd(gameId == GameID::KotOR ? "reone_test_k1_nwm_order_cwd" : "reone_test_k2_nwm_order_cwd");
        TmpDir live(gameId == GameID::KotOR ? "reone_test_k1_nwm_live" : "reone_test_k2_nwm_live");
        makeInstallation(game, cwd);
        writeErf(game.mkdir("nwm") / "foo.nwm", ErfWriter::FileType::MOD,
                 {{"primary", ResType::Txt, "nwm"}});
        writeErf(game.path / "modules" / "foo.mod", ErfWriter::FileType::MOD,
                 {{"primary", ResType::Txt, "ordinary"}});
        writeErf(live.mkdir("MODULES") / "foo.mod", ErfWriter::FileType::MOD,
                 {{"primary", ResType::Txt, "live"}});
        OdysseyResourceRoots roots;
        roots.livePackages[0] = live.path;
        auto director = makeDirector(game.path, roots, gameId);
        { CwdGuard guard(cwd.path); director->setDataDirectories({cwd.path}); director->init(); }
        director->onModuleLoad("foo");
        EXPECT_EQ("nwm", find("primary"));
    }
}

TEST_F(K2ModuleLoadingTest, nwm_sidecars_without_a_nwm_primary_do_not_activate) {
    TmpDir game("reone_test_nwm_no_primary");
    TmpDir cwd("reone_test_nwm_no_primary_cwd");
    makeInstallation(game, cwd);
    auto nwm = game.mkdir("nwm");
    writeErf(nwm / "foo_loc.mod", ErfWriter::FileType::MOD,
             {{"sidecar", ResType::Txt, "localization"}});
    writeRim(nwm / "foo_s.rim", {{"static_sidecar", ResType::Txt, "static"}});
    auto director = makeDirector(game.path);
    { CwdGuard guard(cwd.path); director->setDataDirectories({cwd.path}); director->init(); }
    EXPECT_NO_THROW(director->onModuleLoad("foo"));
    EXPECT_FALSE(has("sidecar"));
    EXPECT_FALSE(has("static_sidecar"));
}

TEST_F(K2ModuleLoadingTest, module_and_nwm_roots_cannot_supply_rims_adjuncts) {
    {
        TmpDir game("reone_test_adjunct_modules_negative");
        TmpDir cwd("reone_test_adjunct_modules_negative_cwd");
        makeInstallation(game, cwd);
        auto modules = game.path / "modules";
        writeErf(modules / "foo.mod", ErfWriter::FileType::MOD,
                 {{"primary", ResType::Txt, "modules"}});
        writeRim(modules / "foo_a.rim", {{"stray_area", ResType::Txt, "modules"}});
        writeRim(modules / "foo_adx.rim", {{"stray_adx", ResType::Txt, "modules"}});
        auto director = makeDirector(game.path);
        { CwdGuard guard(cwd.path); director->setDataDirectories({cwd.path}); director->init(); }
        director->onModuleLoad("foo");
        EXPECT_EQ("modules", find("primary"));
        EXPECT_FALSE(has("stray_area"));
        EXPECT_FALSE(has("stray_adx"));
    }

    _resources->clear();
    _auxResources->clear();
    {
        TmpDir game("reone_test_adjunct_nwm_negative");
        TmpDir cwd("reone_test_adjunct_nwm_negative_cwd");
        makeInstallation(game, cwd);
        auto nwm = game.mkdir("nwm");
        writeErf(nwm / "foo.nwm", ErfWriter::FileType::MOD,
                 {{"primary", ResType::Txt, "nwm"}});
        writeRim(nwm / "foo_a.rim", {{"stray_area", ResType::Txt, "nwm"}});
        writeRim(nwm / "foo_adx.rim", {{"stray_adx", ResType::Txt, "nwm"}});
        auto director = makeDirector(game.path);
        { CwdGuard guard(cwd.path); director->setDataDirectories({cwd.path}); director->init(); }
        director->onModuleLoad("foo");
        EXPECT_EQ("nwm", find("primary"));
        EXPECT_FALSE(has("stray_area"));
        EXPECT_FALSE(has("stray_adx"));
    }
}

TEST_F(K2ModuleLoadingTest, live_module_roots_cannot_supply_rims_adjuncts) {
    TmpDir game("reone_test_adjunct_live_negative");
    TmpDir cwd("reone_test_adjunct_live_negative_cwd");
    TmpDir live("reone_test_adjunct_live_root");
    makeInstallation(game, cwd);
    auto modules = live.mkdir("MODULES");
    writeErf(modules / "foo.mod", ErfWriter::FileType::MOD,
             {{"primary", ResType::Txt, "live"}});
    writeRim(modules / "foo_a.rim", {{"stray_area", ResType::Txt, "live"}});
    writeRim(modules / "foo_adx.rim", {{"stray_adx", ResType::Txt, "live"}});
    OdysseyResourceRoots roots;
    roots.livePackages[0] = live.path;
    auto director = makeDirector(game.path, roots);
    { CwdGuard guard(cwd.path); director->setDataDirectories({cwd.path}); director->init(); }
    director->onModuleLoad("foo");
    EXPECT_EQ("live", find("primary"));
    EXPECT_FALSE(has("stray_area"));
    EXPECT_FALSE(has("stray_adx"));
}

TEST_F(K2ModuleLoadingTest, configured_module_roots_cannot_supply_rims_adjuncts) {
    TmpDir game("reone_test_adjunct_configured_negative");
    TmpDir cwd("reone_test_adjunct_configured_negative_cwd");
    TmpDir configured("reone_test_adjunct_configured_root");
    makeInstallation(game, cwd);
    writeRim(game.path / "modules" / "foo.rim",
             {{"primary", ResType::Txt, "base"}});
    auto modules = configured.mkdir("modules");
    writeRim(modules / "foo_a.rim", {{"stray_area", ResType::Txt, "configured"}});
    writeRim(modules / "foo_adx.rim", {{"stray_adx", ResType::Txt, "configured"}});
    OdysseyResourceRoots roots;
    roots.k2OverrideRoots = {configured.path};
    auto director = makeDirector(game.path, roots);
    { CwdGuard guard(cwd.path); director->setDataDirectories({cwd.path}); director->init(); }
    director->onModuleLoad("foo");
    EXPECT_EQ("base", find("primary"));
    EXPECT_FALSE(has("stray_area"));
    EXPECT_FALSE(has("stray_adx"));
}

TEST_F(K2ModuleLoadingTest, configured_module_families_follow_the_established_true_false_order) {
    TmpDir game("reone_test_configured_modules");
    TmpDir cwd("reone_test_configured_modules_cwd");
    TmpDir localized("reone_test_configured_modules_localized");
    TmpDir subscribed("reone_test_configured_modules_subscribed");
    makeInstallation(game, cwd);

    auto base = game.path / "modules";
    auto first = localized.mkdir("modules");
    auto second = subscribed.mkdir("modules");
    writeRim(base / "foo.rim", {{"primary", ResType::Txt, "base rim"}});
    writeRim(first / "foo_s.rim", {{"static", ResType::Txt, "localized static"}});
    writeRim(second / "foo_s.rim", {{"static", ResType::Txt, "subscribed static"}});
    writeErf(base / "foo_dlg.erf", ErfWriter::FileType::ERF,
             {{"dialogue", ResType::Txt, "base dialogue"}});
    writeErf(first / "foo_dlg.erf", ErfWriter::FileType::ERF,
             {{"dialogue", ResType::Txt, "localized dialogue"}});
    writeErf(second / "foo_dlg.erf", ErfWriter::FileType::ERF,
             {{"dialogue", ResType::Txt, "subscribed dialogue"}});
    writeErf(base / "bar.mod", ErfWriter::FileType::MOD,
             {{"base_mod", ResType::Txt, "base"},
              {"mod_collision", ResType::Txt, "base"}});
    writeErf(first / "bar.mod", ErfWriter::FileType::MOD,
             {{"localized_mod", ResType::Txt, "localized"},
              {"mod_collision", ResType::Txt, "localized"}});
    writeErf(second / "bar.mod", ErfWriter::FileType::MOD,
             {{"subscribed_mod", ResType::Txt, "subscribed"},
              {"mod_collision", ResType::Txt, "subscribed"}});
    auto baseLips = game.mkdir("lips");
    auto firstLips = localized.mkdir("lips");
    auto secondLips = subscribed.mkdir("lips");
    writeErf(baseLips / "baz_loc.mod", ErfWriter::FileType::MOD,
             {{"base_lips", ResType::Txt, "base"}});
    writeErf(firstLips / "baz_loc.mod", ErfWriter::FileType::MOD,
             {{"localized_lips", ResType::Txt, "localized"}});
    writeErf(secondLips / "baz_loc.mod", ErfWriter::FileType::MOD,
             {{"subscribed_lips", ResType::Txt, "subscribed"}});
    writeRim(base / "baz.rim", {{"baz_primary", ResType::Txt, "base"}});

    OdysseyResourceRoots roots;
    roots.k2OverrideRoots = {localized.path, subscribed.path};
    auto director = makeDirector(game.path, roots);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("foo");

    EXPECT_EQ("localized static", find("static"));
    EXPECT_EQ("subscribed dialogue", find("dialogue"));

    director->onModuleLoad("bar");
    EXPECT_EQ("base", find("base_mod"));
    EXPECT_EQ("localized", find("localized_mod"));
    EXPECT_EQ("subscribed", find("subscribed_mod"));
    EXPECT_EQ("subscribed", find("mod_collision"));

    director->onModuleLoad("baz");
    EXPECT_EQ("base", find("base_lips"));
    EXPECT_EQ("localized", find("localized_lips"));
    EXPECT_EQ("subscribed", find("subscribed_lips"));
}

TEST(OdysseyResourceRoots, runtime_expands_every_bound_module_location) {
    TmpDir game("reone_test_roots_tooling");
    TmpDir live("reone_test_roots_tooling_live");
    TmpDir configured("reone_test_roots_tooling_configured");
    std::filesystem::create_directories(game.path / "modules");
    writeErf(live.mkdir("MODULES") / "liveonly.mod", ErfWriter::FileType::MOD, {});
    writeErf(configured.mkdir("modules") / "configuredonly.mod", ErfWriter::FileType::MOD, {});
    writeErf(game.mkdir("nwm") / "nwmonly.nwm", ErfWriter::FileType::MOD, {});

    OdysseyResourceRoots roots = defaultOdysseyResourceRoots(game.path);
    roots.livePackages[0] = live.path;
    roots.k2OverrideRoots = {configured.path};
    auto runtimeRoots = primaryModuleSearchRoots(GameID::TSL, game.path, roots);
    auto runtimeNames = discoverModuleRoots(runtimeRoots);

    EXPECT_THAT(runtimeNames, testing::ElementsAre("configuredonly", "liveonly", "nwmonly"));
}

TEST(OdysseyResourceRoots, keeps_unbound_live_slots_absent_and_deduplicates_lips_by_identity) {
    TmpDir game("reone_test_roots_absent");
    TmpDir configured("reone_test_roots_dedup");
    std::filesystem::create_directories(game.path / "modules");
    auto lips = configured.mkdir("lips");

    OdysseyResourceRoots roots;
    roots.livePackages[1] = std::nullopt;
    roots.k2OverrideRoots = {configured.path, configured.path};

    auto primary = primaryModuleSearchRoots(GameID::TSL, game.path, roots);
    auto support = lipsRoots(GameID::TSL, game.path, roots);
    auto moduleRoots = moduleSearchRoots(GameID::TSL, game.path, roots);

    ASSERT_EQ(1, primary.size());
    EXPECT_EQ(ModulePrimaryOrigin::Modules, primary[0].origin);
    ASSERT_EQ(1, support.size());
    EXPECT_EQ(lips.lexically_normal(), support[0].lexically_normal());
    ASSERT_EQ(2, moduleRoots.size());
    EXPECT_EQ(ModulePrimaryOrigin::ConfiguredModuleRoot, moduleRoots[1].origin);
    EXPECT_EQ(0, moduleRoots[1].rootOrder);
    EXPECT_TRUE(defaultOdysseyResourceRoots(game.path).nwmFiles.has_value());
    EXPECT_EQ((game.path / "nwm").lexically_normal(),
              defaultOdysseyResourceRoots(game.path).nwmFiles->lexically_normal());
}

TEST(OdysseyResourceRoots, resource_module_refreshes_only_a_derived_nwm_root) {
    TmpDir newGame("reone_test_roots_set_game_path_new");
    TmpDir custom("reone_test_roots_set_game_path_custom");
    TmpDir cwd("reone_test_roots_set_game_path_cwd");
    std::filesystem::create_directories(newGame.path / "nwm");
    std::filesystem::create_directories(custom.path);
    std::filesystem::create_directories(cwd.path / "nwm");
    writeErf(newGame.path / "nwm" / "newonly.nwm", ErfWriter::FileType::MOD, {});
    writeErf(custom.path / "customonly.nwm", ErfWriter::FileType::MOD, {});
    writeErf(cwd.path / "nwm" / "cwdonly.nwm", ErfWriter::FileType::MOD, {});
    graphics::GraphicsOptions graphicsOpt;
    audio::AudioOptions audioOpt;
    graphics::GraphicsModule graphics(graphicsOpt);
    audio::AudioModule audio(audioOpt);
    ResourceModule derived(
        GameID::TSL, {}, graphicsOpt, audioOpt, graphics, audio);
    ASSERT_EQ(std::filesystem::path("nwm"), *derived.odysseyRoots().nwmFiles);
    derived.setGamePath(newGame.path);
    EXPECT_EQ((newGame.path / "nwm").lexically_normal(),
              derived.odysseyRoots().nwmFiles->lexically_normal());
    {
        CwdGuard guard(cwd.path);
        auto runtime = discoverModuleRoots(
            primaryModuleSearchRoots(GameID::TSL, newGame.path, derived.odysseyRoots()));
        EXPECT_EQ((std::vector<std::string> {"newonly"}), runtime);
    }
    OdysseyResourceRoots explicitRoots;
    explicitRoots.nwmFiles = custom.path;
    ResourceModule explicitModule(GameID::TSL,
                                  {},
                                  graphicsOpt,
                                  audioOpt,
                                  graphics,
                                  audio,
                                  explicitRoots);
    explicitModule.setGamePath(newGame.path);
    EXPECT_EQ(custom.path.lexically_normal(),
              explicitModule.odysseyRoots().nwmFiles->lexically_normal());
}

TEST(ResourceDirectorActivation, places_both_games_in_the_raw_lookup_order) {
    // Both games are activated. K1's own startup and module registration are
    // now evidenced, so neither game keeps the insertion-ordered stack.
    EXPECT_TRUE(usesBucketedLookup(GameID::TSL));
    EXPECT_TRUE(usesBucketedLookup(GameID::KotOR));
}

TEST_F(K2ModuleLoadingTest, prepared_module_is_private_until_exact_plan_commit) {
    TmpDir game("reone_test_prepared_module_private");
    TmpDir cwd("reone_test_prepared_module_private_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("old");
    ASSERT_EQ("old_marker", find("old_marker"));
    ASSERT_FALSE(has("next_marker"));

    auto prepared = director->prepareModuleLoad("next", nullptr);

    ASSERT_TRUE(prepared);
    EXPECT_TRUE(prepared->structurallyValidated());
    EXPECT_EQ("next", prepared->moduleName());
    EXPECT_EQ("nextarea", prepared->moduleIfo()->getString("Mod_Entry_Area"));
    EXPECT_EQ("old_marker", find("old_marker"));
    EXPECT_FALSE(has("next_marker"));

    director->commitModuleLoad(std::move(prepared));

    EXPECT_FALSE(has("old_marker"));
    EXPECT_EQ("next_marker", find("next_marker"));
}

TEST_F(K2ModuleLoadingTest, module_is_prepared_from_what_was_captured_whatever_the_game_does_since) {
    TmpDir game("reone_test_prepared_from_capture");
    TmpDir cwd("reone_test_prepared_from_capture_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));
    writeRim(modules / "other.rim", structuralModule("otherarea", "other_marker"));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");

    auto input = director->captureModulePreparation("next", nullptr);

    // The game moves on to another module, and then everything the capture
    // was taken from goes: the director, and every source the game had
    // mounted.
    director->onModuleLoad("other");
    ASSERT_EQ("other_marker", find("other_marker"));
    director.reset();
    _resources->clear();
    ASSERT_FALSE(has("other_marker"));

    auto prepared = ResourceDirector::prepareCapturedModule(std::move(input));

    ASSERT_TRUE(prepared);
    EXPECT_TRUE(prepared->structurallyValidated());
    EXPECT_EQ("next", prepared->moduleName());
    EXPECT_EQ("nextarea", prepared->moduleIfo()->getString("Mod_Entry_Area"));
    // Preparing mounted nothing where the game reads.
    EXPECT_FALSE(has("next_marker"));
}

TEST_F(K2ModuleLoadingTest, module_preparation_cannot_be_captured_without_its_resources) {
    EXPECT_THROW(ModulePreparationInput(ModulePlanInput {}, nullptr, ResourceViewIdentity {}), std::invalid_argument);
}

TEST_F(K2ModuleLoadingTest, commit_refuses_a_module_prepared_before_the_sources_changed) {
    TmpDir game("reone_test_stale_sources");
    TmpDir cwd("reone_test_stale_sources_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");

    auto prepared = director->prepareModuleLoad("next", nullptr);
    EXPECT_FALSE(director->isPreparationStale(*prepared, nullptr));

    // A source the destination's lookups could now be answered from.
    _resources->addMemERF(
        erfBytes(ErfWriter::FileType::ERF, {{"late", ResType::Txt, "late"}}),
        ResourceOwner::Global,
        ResourceSourceBucket::EncapsulatedClass1);

    EXPECT_TRUE(director->isPreparationStale(*prepared, nullptr));
    EXPECT_THROW(director->commitModuleLoad(std::move(prepared)), StaleModulePreparationException);
    // Refused before anything was retired: the module being left is whole.
    EXPECT_EQ("old_marker", find("old_marker"));
    EXPECT_FALSE(has("next_marker"));

    // Prepared again, it is entered.
    director->commitModuleLoad(director->prepareModuleLoad("next", nullptr));
    EXPECT_FALSE(has("old_marker"));
    EXPECT_EQ("next_marker", find("next_marker"));
}

TEST_F(K2ModuleLoadingTest, commit_refuses_a_module_prepared_for_another_list) {
    TmpDir game("reone_test_stale_other_list");
    TmpDir cwd("reone_test_stale_other_list_cwd");
    makeInstallation(game, cwd);
    writeRim(game.path / "modules" / "next.rim", structuralModule("nextarea", "next_marker"));

    // A second list mounted the same way, as another game in the process
    // would hold: its mounts carry the same tokens.
    Resources otherResources;
    ResourceDirector other(
        GameID::TSL, game.path, _graphicsOpt, otherResources, *_auxResources, _twoDas, {});
    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
        other.init();
    }
    ASSERT_EQ(_resources->viewIdentity({}).mounts, otherResources.viewIdentity({}).mounts);

    auto prepared = other.prepareModuleLoad("next", nullptr);

    EXPECT_TRUE(director->isPreparationStale(*prepared, nullptr));
    EXPECT_THROW(director->commitModuleLoad(std::move(prepared)), StaleModulePreparationException);
    EXPECT_FALSE(has("next_marker"));
}

TEST_F(K2ModuleLoadingTest, leaving_the_outgoing_modules_sources_does_not_make_a_preparation_stale) {
    TmpDir game("reone_test_stale_outgoing");
    TmpDir cwd("reone_test_stale_outgoing_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");
    auto prepared = director->prepareModuleLoad("next", nullptr);

    // The destination was prepared as though the module being left were
    // already gone, so a change among that module's own sources is not one
    // its preparation rested on.
    _resources->addMemERF(
        erfBytes(ErfWriter::FileType::ERF, {{"late", ResType::Txt, "late"}}),
        ResourceOwner::ActiveModule,
        ResourceSourceBucket::EncapsulatedClass1);

    EXPECT_FALSE(director->isPreparationStale(*prepared, nullptr));
    EXPECT_NO_THROW(director->commitModuleLoad(std::move(prepared)));
}

TEST_F(K2ModuleLoadingTest, a_preparation_is_stale_only_when_the_modules_own_saved_forms_differ) {
    TmpDir game("reone_test_stale_state");
    TmpDir cwd("reone_test_stale_state_cwd");
    makeInstallation(game, cwd);
    writeRim(game.path / "modules" / "next.rim", structuralModule("nextarea", "next_marker"));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    auto prepared = director->prepareModuleLoad("next", nullptr);

    auto stateWith = [](const std::string &resRef, ResType type) {
        auto candidate = SaveWorkingStateCandidate::fromCommitted(std::make_shared<SaveWorkingState>());
        candidate.put(ResourceId(resRef, type), bytes("saved"));
        return candidate.freeze();
    };

    // Another module's saved form, as any module left on the way leaves one.
    EXPECT_FALSE(director->isPreparationStale(*prepared, stateWith("other", ResType::Sav)));
    // A saved form of the module itself, which preparing it now would mount.
    EXPECT_TRUE(director->isPreparationStale(*prepared, stateWith("next", ResType::Sav)));
    EXPECT_TRUE(director->isPreparationStale(*prepared, stateWith("next", ResType::Rsv)));
}

// Opens a gate on the way out of a test, however it leaves: a job held on the
// gate is let go before the workers that run it are waited for.
struct OpensOnLeaving {
    test::Gate &gate;
    ~OpensOnLeaving() { gate.open(); }
};

TEST_F(K2ModuleLoadingTest, module_begun_is_not_waited_for_and_one_let_go_is_never_prepared) {
    TmpDir game("reone_test_begun_on_worker");
    TmpDir cwd("reone_test_begun_on_worker_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));
    writeRim(modules / "third.rim", structuralModule("thirdarea", "third_marker"));

    test::Gate started;
    test::Gate release;
    JobServiceOptions options;
    options.workers = 1;
    JobService jobs(options);
    OpensOnLeaving releaseOnLeaving {release};
    auto held = submitJob(jobs, {}, [&](const JobContext &) {
        started.open();
        release.wait();
    });
    started.wait();
    auto director = makeDirector(game.path, {}, GameID::TSL, &jobs);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");

    // The module is asked for, then another, then the module again: each
    // request lets go of the one before it.
    auto first = director->beginModulePreparation("next", nullptr);
    EXPECT_FALSE(first->poll());
    auto other = director->beginModulePreparation("third", nullptr);
    first.reset();
    auto last = director->beginModulePreparation("next", nullptr);
    other.reset();
    EXPECT_FALSE(last->poll());
    EXPECT_EQ("old_marker", find("old_marker"));

    release.open();
    auto prepared = last->wait();

    ASSERT_TRUE(prepared);
    EXPECT_FALSE(last->poll());
    EXPECT_EQ(2u, jobs.stats().cancelled);
    EXPECT_EQ(2u, jobs.stats().done);
    director->commitModuleLoad(std::move(prepared));
    EXPECT_EQ("next_marker", find("next_marker"));
    EXPECT_FALSE(has("third_marker"));
}

// A source whose first read of one resource waits until it is let go.
class HeldRead : public MemoryResourceContainer {
public:
    explicit HeldRead(ResourceId held) :
        _held(std::move(held)) {
    }

    std::optional<ByteBuffer> findResourceData(const ResourceId &id) const override {
        if (id == _held && !_reachedOnce.exchange(true)) {
            reached.open();
            release.wait();
        }
        return MemoryResourceContainer::findResourceData(id);
    }

    mutable test::Gate reached;
    mutable test::Gate release;

private:
    ResourceId _held;
    mutable std::atomic<bool> _reachedOnce {false};
};

// A preparation let go while a worker is in the middle of it still runs to
// its end. Asked for a module, then another, then the first again, the last
// request is prepared, published and entered while the first is still being
// read; the first ending after all of it changes nothing.
TEST_F(K2ModuleLoadingTest, preparation_let_go_while_it_runs_ends_last_and_publishes_nothing) {
    TmpDir game("reone_test_let_go_running");
    TmpDir cwd("reone_test_let_go_running_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    // The module's instances come from a global source, the one read the
    // first preparation is held in.
    auto next = structuralModule("nextarea", "next_marker");
    next.erase(std::remove_if(next.begin(), next.end(), [](const NamedRes &res) { return res.type == ResType::Git; }),
               next.end());
    writeRim(modules / "next.rim", next);
    writeRim(modules / "third.rim", structuralModule("thirdarea", "third_marker"));

    JobServiceOptions options;
    options.workers = 2;
    JobService jobs(options);
    auto director = makeDirector(game.path, {}, GameID::TSL, &jobs);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    const ResourceId instances("nextarea", ResType::Git);
    auto source = std::make_unique<HeldRead>(instances);
    source->add(instances, bytes(gffBlob("GIT ", *Gff::Builder().build())));
    auto *read = source.get();
    OpensOnLeaving releaseOnLeaving {read->release};
    director->onModuleLoad("old");
    static_cast<Resources &>(*_resources).add(std::move(source), ResourceOwner::Global, ResourceSourceBucket::KeyBif);

    auto first = director->beginModulePreparation("next", nullptr);
    read->reached.wait();
    auto other = director->beginModulePreparation("third", nullptr);
    first.reset();
    auto last = director->beginModulePreparation("next", nullptr);
    other.reset();
    auto prepared = last->wait();
    ASSERT_TRUE(prepared);
    director->commitModuleLoad(std::move(prepared));
    ASSERT_EQ("next_marker", find("next_marker"));
    ASSERT_EQ(1, jobs.stats().running);

    read->release.open();
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (jobs.stats().running > 0 && std::chrono::steady_clock::now() < giveUp) {
        std::this_thread::yield();
    }
    ASSERT_EQ(0, jobs.stats().running);

    EXPECT_EQ("next_marker", find("next_marker"));
    EXPECT_FALSE(has("old_marker"));
    EXPECT_FALSE(has("third_marker"));
    EXPECT_GE(jobs.stats().cancelled, 1u);
    EXPECT_EQ(0u, jobs.stats().failed);
}

// A preparation the workers have no room for is handed over again only once
// they have some, and is never prepared where it is asked for: it fails by the
// clock however often it is asked for, and fails at once when the workers have
// ended. One they took is not failed by the clock. A caller that waits still
// gets its module.
TEST_F(K2ModuleLoadingTest, preparation_the_workers_refuse_waits_for_room_and_fails_by_the_clock) {
    TmpDir game("reone_test_refused");
    TmpDir cwd("reone_test_refused_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));

    test::Gate started;
    test::Gate release;
    JobServiceOptions options;
    options.workers = 1;
    options.maxPending[static_cast<int>(JobPriority::Transition)] = 1;
    JobService jobs(options);
    OpensOnLeaving releaseOnLeaving {release};
    auto held = submitJob(jobs, {}, [&](const JobContext &) {
        started.open();
        release.wait();
    });
    started.wait();
    JobRequest transition;
    transition.priority = JobPriority::Transition;
    auto filler = submitJob(jobs, transition, [](const JobContext &) {});
    auto director = makeDirector(game.path, {}, GameID::TSL, &jobs);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");

    _clock.now = 1000000;
    auto refused = director->beginModulePreparation("next", nullptr);
    for (int i = 0; i < 1000; ++i) {
        ASSERT_FALSE(refused->poll());
    }
    _clock.now = 2999999;
    EXPECT_FALSE(refused->poll());
    EXPECT_EQ(1u, jobs.stats().refused);
    _clock.now = 3000000;
    EXPECT_THROW(refused->poll(), std::runtime_error);
    EXPECT_THROW(refused->wait(), std::runtime_error);
    EXPECT_THROW(refused->poll(), std::runtime_error);
    EXPECT_EQ(1u, jobs.stats().refused);
    EXPECT_EQ(0u, jobs.stats().done);

    auto taken = director->beginModulePreparation("next", nullptr);
    EXPECT_FALSE(taken->poll());
    jobs.cancel(filler);
    EXPECT_FALSE(taken->poll());
    EXPECT_EQ(2u, jobs.stats().refused);
    ASSERT_EQ(1, jobs.stats().pending[static_cast<int>(JobPriority::Transition)]);
    _clock.now = 60000000;
    EXPECT_FALSE(taken->poll());

    // One waited for while the workers have no room is prepared where it is
    // waited for, once: with room made after it, asking again gives nothing
    // and offers the workers nothing.
    auto waited = director->beginModulePreparation("next", nullptr);
    ASSERT_TRUE(waited->wait());
    release.open();
    EXPECT_TRUE(taken->wait());
    EXPECT_FALSE(taken->poll());
    EXPECT_FALSE(taken->wait());
    EXPECT_NO_THROW(EXPECT_FALSE(waited->poll()));
    ASSERT_EQ(0, jobs.stats().pending[static_cast<int>(JobPriority::Transition)]);
    EXPECT_NO_THROW(EXPECT_FALSE(waited->wait()));
    EXPECT_EQ(0u, jobs.stats().failed);

    jobs.shutdown();
    auto ended = director->beginModulePreparation("next", nullptr);
    EXPECT_THROW(ended->poll(), std::runtime_error);
    EXPECT_THROW(ended->wait(), std::runtime_error);
    EXPECT_THROW(ended->poll(), std::runtime_error);
    EXPECT_TRUE(director->prepareModuleLoad("next", nullptr));
    auto again = director->beginModulePreparation("next", nullptr);
    ASSERT_TRUE(again->wait());
    EXPECT_NO_THROW(EXPECT_FALSE(again->poll()));
    EXPECT_NO_THROW(EXPECT_FALSE(again->wait()));
}

// A job service whose room is always gone again by the time a job reaches it.
class RoomTakenFirst : public JobService {
public:
    using JobService::JobService;

    JobServiceStats stats() const override {
        auto stats = JobService::stats();
        stats.room.fill(true);
        return stats;
    }
};

// The workers say whether they take a preparation, not the room they were seen
// to have: one that loses that room each time is still timed from when it was
// first refused.
TEST_F(K2ModuleLoadingTest, preparation_that_loses_the_room_it_saw_is_timed_from_its_first_refusal) {
    TmpDir game("reone_test_room_taken");
    TmpDir cwd("reone_test_room_taken_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));

    JobServiceOptions options;
    options.workers = 1;
    options.maxPending[static_cast<int>(JobPriority::Transition)] = 0;
    RoomTakenFirst jobs(options);
    auto director = makeDirector(game.path, {}, GameID::TSL, &jobs);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");

    _clock.now = 1000000;
    auto refused = director->beginModulePreparation("next", nullptr);
    _clock.now = 2000000;
    EXPECT_FALSE(refused->poll());
    _clock.now = 2999999;
    EXPECT_FALSE(refused->poll());
    EXPECT_EQ(3u, jobs.stats().refused);
    _clock.now = 3000000;
    EXPECT_THROW(refused->poll(), std::runtime_error);
    EXPECT_EQ(3u, jobs.stats().refused);

    // Workers that end while one waits for room fail it without the wait.
    auto waiting = director->beginModulePreparation("next", nullptr);
    EXPECT_FALSE(waiting->poll());
    jobs.shutdown();
    EXPECT_THROW(waiting->poll(), std::runtime_error);
}

TEST_F(K2ModuleLoadingTest, module_prepared_on_a_worker_is_entered_through_what_preparation_opened) {
    TmpDir game("reone_test_prepared_on_worker");
    TmpDir cwd("reone_test_prepared_on_worker_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    writeRim(modules / "next.rim", structuralModule("nextarea", "next_marker"));

    JobService jobs;
    auto director = makeDirector(game.path, {}, GameID::TSL, &jobs);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");

    auto prepared = director->prepareModuleLoad("next", nullptr);

    ASSERT_TRUE(prepared);
    EXPECT_EQ(1u, jobs.stats().done);
    EXPECT_TRUE(prepared->structurallyValidated());
    EXPECT_EQ("nextarea", prepared->moduleIfo()->getString("Mod_Entry_Area"));
    EXPECT_EQ("old_marker", find("old_marker"));
    EXPECT_FALSE(has("next_marker"));

    // The archive is no longer where the commit would look to open it: what
    // is mounted is the archive preparation opened.
    std::filesystem::rename(modules / "next.rim", modules / "moved.rim");
    director->commitModuleLoad(std::move(prepared));

    EXPECT_FALSE(has("old_marker"));
    EXPECT_EQ("next_marker", find("next_marker"));
}

TEST_F(K2ModuleLoadingTest, prepared_module_sources_rank_as_a_fresh_mount_ranks_them) {
    TmpDir game("reone_test_prepared_rank");
    TmpDir cwd("reone_test_prepared_rank_cwd");
    makeInstallation(game, cwd);

    // The image, the static image and the dialogue archive all hold the same
    // resource, so the order its holders are looked up in shows where each
    // source landed.
    auto modules = game.path / "modules";
    auto image = structuralModule("fooarea");
    image.push_back({"shared", ResType::Txt, "rim"});
    writeRim(modules / "foo.rim", image);
    writeRim(modules / "foo_s.rim", {{"shared", ResType::Txt, "static"}});
    writeErf(modules / "foo_dlg.erf", ErfWriter::FileType::ERF, {{"shared", ResType::Txt, "dialogue"}});
    writeRim(modules / "other.rim", structuralModule("otherarea"));

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    auto holders = [this]() {
        std::vector<std::filesystem::path> paths;
        for (const auto &source : _resources->explain(ResourceId("shared", ResType::Txt))) {
            paths.push_back(source.path);
        }
        return paths;
    };

    director->onModuleLoad("foo");
    const auto mountedFresh = holders();
    director->onModuleLoad("other");
    director->commitModuleLoad(director->prepareModuleLoad("foo", nullptr));

    ASSERT_EQ(3u, mountedFresh.size());
    EXPECT_EQ(mountedFresh, holders());
}

TEST_F(K2ModuleLoadingTest, module_is_prepared_on_the_calling_thread_when_the_workers_refuse_it) {
    TmpDir game("reone_test_prepared_refused");
    TmpDir cwd("reone_test_prepared_refused_cwd");
    makeInstallation(game, cwd);
    writeRim(game.path / "modules" / "next.rim", structuralModule("nextarea", "next_marker"));

    JobService jobs;
    jobs.shutdown();
    auto director = makeDirector(game.path, {}, GameID::TSL, &jobs);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }

    auto prepared = director->prepareModuleLoad("next", nullptr);

    ASSERT_TRUE(prepared);
    EXPECT_EQ(1u, jobs.stats().refused);
    EXPECT_TRUE(prepared->structurallyValidated());
}

TEST_F(K2ModuleLoadingTest, what_preparing_on_a_worker_threw_reaches_the_caller_as_it_was) {
    TmpDir game("reone_test_prepared_worker_reject");
    TmpDir cwd("reone_test_prepared_worker_reject_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    auto malformed = structuralModule("brokenarea", "broken_marker");
    malformed.erase(
        std::remove_if(
            malformed.begin(), malformed.end(),
            [](const NamedRes &resource) {
                return resource.type == ResType::Git;
            }),
        malformed.end());
    writeRim(modules / "broken.rim", malformed);

    JobService jobs;
    auto director = makeDirector(game.path, {}, GameID::TSL, &jobs);
    {
        CwdGuard guard(cwd.path);
        director->init();
    }
    director->onModuleLoad("old");

    EXPECT_THROW(
        (void)director->prepareModuleLoad("broken", nullptr),
        ResourceNotFoundException);
    EXPECT_EQ(1u, jobs.stats().failed);
    EXPECT_EQ("old_marker", find("old_marker"));
    EXPECT_FALSE(has("broken_marker"));
}

TEST_F(K2ModuleLoadingTest, rejected_module_structure_leaves_active_mounts_untouched) {
    TmpDir game("reone_test_prepared_module_reject");
    TmpDir cwd("reone_test_prepared_module_reject_cwd");
    makeInstallation(game, cwd);

    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    auto malformed = structuralModule("brokenarea", "broken_marker");
    malformed.erase(
        std::remove_if(
            malformed.begin(), malformed.end(),
            [](const NamedRes &resource) {
                return resource.type == ResType::Git;
            }),
        malformed.end());
    writeRim(modules / "broken.rim", malformed);

    auto director = makeDirector(game.path);
    {
        CwdGuard guard(cwd.path);
        director->setDataDirectories({cwd.path});
        director->init();
    }
    director->onModuleLoad("old");

    EXPECT_THROW(
        (void)director->prepareModuleLoad("broken", nullptr),
        ResourceNotFoundException);
    EXPECT_EQ("old_marker", find("old_marker"));
    EXPECT_FALSE(has("broken_marker"));
}


// The rooms a module's layout names are read on the workers from the moment
// the module is inspected, through the list it was inspected in, and are the
// game's to take once the module is committed: one from the module's own
// archive, mounted nowhere else until then, and one from a source the game
// had mounted all along.
TEST_F(K2ModuleLoadingTest, room_models_of_a_module_being_prepared_are_read_ahead_and_taken_once_it_is_committed) {
    TmpDir game("reone_test_rooms_read_ahead");
    TmpDir cwd("reone_test_rooms_read_ahead_cwd");
    makeInstallation(game, cwd);

    const auto fileOf = [](const ByteBuffer &bytes) { return std::string(bytes.begin(), bytes.end()); };
    auto modules = game.path / "modules";
    writeRim(modules / "old.rim", structuralModule("oldarea", "old_marker"));
    auto next = structuralModule("nextarea", "next_marker");
    for (auto &res : next) {
        if (res.type == ResType::Lyt) {
            res.data = "beginlayout\nroomcount 2\nroom_a 0.0 0.0 0.0\nroom_b 0.0 0.0 0.0\ntrackcount 0\nobstaclecount 0\ndonelayout\n";
        }
    }
    auto roomA = test::modelFiles("room_a");
    next.push_back({"room_a", ResType::Mdl, fileOf(roomA.mdl)});
    next.push_back({"room_a", ResType::Mdx, fileOf(roomA.mdx)});
    writeRim(modules / "next.rim", next);
    auto roomB = test::modelFiles("room_b");
    auto override_ = game.mkdir("override");
    writeFile(override_ / "room_b.mdl", fileOf(roomB.mdl));
    writeFile(override_ / "room_b.mdx", fileOf(roomB.mdx));

    JobServiceOptions options;
    options.workers = 1;
    JobService jobs(options);
    Textures textures(_graphicsOpt, *_resources);
    Models models(textures, *_resources, &jobs);
    ResourceDirector director(GameID::TSL, game.path, _graphicsOpt, *_resources, *_auxResources, _twoDas, {}, &jobs, &_clock, &models);
    {
        CwdGuard guard(cwd.path);
        director.init();
    }
    director.onModuleLoad("old");

    auto prepared = director.beginModulePreparation("next", nullptr)->wait();
    ASSERT_TRUE(prepared);
    // The one worker takes up work that may never be wanted only when no
    // room is left to read.
    JobRequest afterTheRooms;
    afterTheRooms.priority = JobPriority::Speculative;
    jobs.wait(submitJob(jobs, afterTheRooms, [](const JobContext &) {}));
    EXPECT_GT(models.preparationMemory().reserved(), 0u);
    ASSERT_FALSE(has("room_a", ResType::Mdl)) << "the game does not read from the module yet";

    director.commitModuleLoad(std::move(prepared));
    auto modelA = models.get("room_a");
    auto modelB = models.get("room_b");

    ASSERT_TRUE(modelA);
    ASSERT_TRUE(modelB);
    auto stats = models.preparationStats();
    EXPECT_EQ(2, stats.models);
    EXPECT_EQ(2, stats.taken);
    models.endPreparation();
    EXPECT_EQ(0u, models.preparationMemory().reserved());
}
