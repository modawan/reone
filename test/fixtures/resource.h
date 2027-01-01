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

#include <gmock/gmock.h>

#include "reone/resource/di/services.h"
#include "reone/resource/director.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/cursors.h"
#include "reone/resource/provider/dialogs.h"
#include "reone/resource/provider/fonts.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/layouts.h"
#include "reone/resource/provider/lips.h"
#include "reone/resource/provider/ltrs.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/movies.h"
#include "reone/resource/provider/paths.h"
#include "reone/resource/provider/scripts.h"
#include "reone/resource/provider/shaders.h"
#include "reone/resource/provider/soundsets.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/provider/visibilities.h"
#include "reone/resource/provider/walkmeshes.h"
#include "reone/resource/replacements.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"

namespace reone {

namespace resource {

class PreparedModuleLoadTestFactory {
public:
    static std::unique_ptr<PreparedModuleLoad> validated(
        std::string moduleName,
        std::shared_ptr<Gff> moduleIfo,
        std::shared_ptr<Gff> areaAre,
        std::shared_ptr<Gff> areaGit) {
        return std::unique_ptr<PreparedModuleLoad>(new PreparedModuleLoad(
            std::move(moduleName),
            std::move(moduleIfo),
            std::move(areaAre),
            std::move(areaGit)));
    }

    /** The candidate, with the models of its rooms being read ahead. */
    static std::unique_ptr<PreparedModuleLoad> withRoomModels(
        std::unique_ptr<PreparedModuleLoad> candidate,
        std::shared_ptr<ModelPreparation> roomModels) {
        candidate->_roomModels = std::move(roomModels);
        return candidate;
    }
};

class MockGffs : public IGffs, boost::noncopyable {
public:
    MockGffs();
    ~MockGffs() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<Gff>, get, (const std::string &resRef, ResType type), (override));
};

class MockResources : public IResources, boost::noncopyable {
public:
    MockResources();
    ~MockResources() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(void, clearOwner, (ResourceOwner owner), (override));
    MOCK_METHOD(ResourceMountToken, mountToken, (), (const, override));
    MOCK_METHOD(void, rollbackTo, (ResourceMountToken token), (override));
    MOCK_METHOD(void, addEXE, (const std::filesystem::path &path, std::optional<ResourceSourceBucket> bucket), (override));
    MOCK_METHOD(void, addKEY, (const std::filesystem::path &path, std::optional<ResourceSourceBucket> bucket), (override));
    MOCK_METHOD(void, addERF, (const std::filesystem::path &path, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket), (override));
    MOCK_METHOD(void, addMemERF, (ByteBuffer buffer, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket), (override));
    MOCK_METHOD(void, addRIM, (const std::filesystem::path &path, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket), (override));
    MOCK_METHOD(void, addMemRIM, (ByteBuffer buffer, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket), (override));
    MOCK_METHOD(void, addFolder, (const std::filesystem::path &path, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket), (override));

    MOCK_METHOD(Resource, get, (const ResourceId &id), (override));
    MOCK_METHOD(std::optional<Resource>, find, (const ResourceId &id), (override));
    MOCK_METHOD(std::optional<OpenedResource>, open, (const ResourceId &id), (override));
    MOCK_METHOD(std::optional<std::uint64_t>, size, (const ResourceId &id), (const, override));
    MOCK_METHOD(std::unique_ptr<IResources>, detached, (const std::set<ResourceOwner> &excludedOwners), (const, override));
    MOCK_METHOD(std::optional<ResourceSourceRef>, locate, (const ResourceId &id), (const, override));
    MOCK_METHOD(std::vector<ResourceSourceRef>, explain, (const ResourceId &id), (const, override));
    MOCK_METHOD(std::uint64_t, generation, (), (const, override));
    MOCK_METHOD(ResourceViewIdentity, viewIdentity, (const std::set<ResourceOwner> &excludedOwners), (const, override));
    MOCK_METHOD(std::vector<ResourceContainerPair>, mountsSince, (ResourceMountToken token), (const, override));
    MOCK_METHOD(void, adopt, (ResourceContainerPair mount), (override));
};

class MockResourceReplacements : public IResourceReplacements, boost::noncopyable {
public:
    MockResourceReplacements();
    ~MockResourceReplacements() override;

    MOCK_METHOD(void, replaceResource, (ResourceId id, ByteBuffer data), (override));
    MOCK_METHOD(void, removeResourceReplacement, (const ResourceId &id), (override));
    MOCK_METHOD(void, clearResourceReplacements, (), (override));
    MOCK_METHOD(std::optional<Resource>, findResourceReplacement, (const ResourceId &id), (const override));
    MOCK_METHOD(std::optional<OpenedResource>, openResourceReplacement, (const ResourceId &id), (const override));
    MOCK_METHOD(std::optional<std::uint64_t>, replacementSize, (const ResourceId &id), (const override));
    MOCK_METHOD(uint64_t, revision, (const ResourceId &id), (const override));
    MOCK_METHOD(uint64_t, generation, (), (const override));
    MOCK_METHOD(std::shared_ptr<const IResourceReplacements>, snapshot, (), (const override));
};

class MockStrings : public IStrings, boost::noncopyable {
public:
    MockStrings();
    ~MockStrings() override;

    MOCK_METHOD(std::string, getText, (int strRef), (override));
    MOCK_METHOD(std::string, getSound, (int strRef), (override));
    MOCK_METHOD(float, getSoundDuration, (int strRef), (override));
    MOCK_METHOD(Language, language, (), (const override));
    MOCK_METHOD(std::string, getCustomText, (int id), (override));
};

class MockTwoDAs : public ITwoDAs, boost::noncopyable {
public:
    MockTwoDAs();
    ~MockTwoDAs() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<TwoDA>, get, (const std::string &key), (override));
};

class MockScripts : public IScripts, boost::noncopyable {
public:
    MockScripts();
    ~MockScripts() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<script::ScriptProgram>, get, (const std::string &key), (override));
};

class MockMovies : public IMovies, boost::noncopyable {
public:
    MockMovies();
    ~MockMovies() override;

    MOCK_METHOD(std::shared_ptr<movie::IMovie>, get, (const std::string &name), (override));
    MOCK_METHOD(std::vector<std::string>, names, (), (override));
    MOCK_METHOD(bool, exists, (const std::string &name), (const, override));
};

class MockAudioClips : public IAudioClips, boost::noncopyable {
public:
    MockAudioClips();
    ~MockAudioClips() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<audio::AudioClip>, get, (const std::string &key), (override));
    MOCK_METHOD(std::shared_ptr<audio::IPendingClip>, request, (const std::string &key), (override));
    MOCK_METHOD(std::shared_ptr<audio::IncrementalClip>, open, (const std::string &key), (override));
    MOCK_METHOD(bool, hasMp3, (const std::string &resRef), (override));
};

class MockCursors : public ICursors, boost::noncopyable {
public:
    MockCursors();
    ~MockCursors() override;

    MOCK_METHOD(std::shared_ptr<graphics::Cursor>, get, (resource::CursorType type), (override));
};

class MockFonts : public IFonts, boost::noncopyable {
public:
    MockFonts();
    ~MockFonts() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<graphics::Font>, get, (const std::string &key), (override));
};

class MockLips : public ILips, boost::noncopyable {
public:
    MockLips();
    ~MockLips() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<graphics::LipAnimation>, get, (const std::string &key), (override));
};

class MockModels : public IModels, boost::noncopyable {
public:
    MockModels();
    ~MockModels() override;

    MOCK_METHOD(std::shared_ptr<graphics::Model>, get, (const std::string &resRef), (override));

    /** Answers poll while it is set; otherwise poll answers as get does. */
    std::function<std::optional<std::shared_ptr<graphics::Model>>(const std::string &)> polled;

    std::optional<std::shared_ptr<graphics::Model>> poll(const std::string &resRef) override {
        if (polled) {
            return polled(resRef);
        }
        return get(resRef);
    }

    /** The demand times the models were given, and the times retire was told to let go before, as they came. */
    std::vector<DemandTime> demandTimes;
    std::vector<DemandTime> retiredBefore;

    void setDemandTime(DemandTime now) override { demandTimes.push_back(now); }
    Retired retire(DemandTime before, std::chrono::steady_clock::time_point) override {
        retiredBefore.push_back(before);
        return Retired();
    }
};

class MockTextures : public ITextures, boost::noncopyable {
public:
    MockTextures();
    ~MockTextures() override;

    MOCK_METHOD(void, clear, (), (override));

    MOCK_METHOD(std::shared_ptr<graphics::Texture>, get, (const std::string &resRef, graphics::TextureUsage usage), (override));

    /** The demand times the textures were given, and the times retire was told to let go before, as they came. */
    std::vector<DemandTime> demandTimes;
    std::vector<DemandTime> retiredBefore;

    void setDemandTime(DemandTime now) override { demandTimes.push_back(now); }
    Retired retire(DemandTime before, std::chrono::steady_clock::time_point) override {
        retiredBefore.push_back(before);
        return Retired();
    }
};

class MockWalkmeshes : public IWalkmeshes, boost::noncopyable {
public:
    MockWalkmeshes();
    ~MockWalkmeshes() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<graphics::Walkmesh>, get, (const std::string &resRef, ResType type), (override));
};

class MockDialogs : public IDialogs, boost::noncopyable {
public:
    MockDialogs();
    ~MockDialogs() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<Dialog>, get, (const std::string &key), (override));
};

class MockLayouts : public ILayouts, boost::noncopyable {
public:
    MockLayouts();
    ~MockLayouts() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<Layout>, get, (const std::string &key), (override));
};

class MockPaths : public IPaths, boost::noncopyable {
public:
    MockPaths();
    ~MockPaths() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<Path>, get, (const std::string &key), (override));
};

class MockSoundSets : public ISoundSets, boost::noncopyable {
public:
    MockSoundSets();
    ~MockSoundSets() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<SoundSet>, get, (const std::string &key), (override));
};

class MockVisiblities : public IVisibilities, boost::noncopyable {
public:
    MockVisiblities();
    ~MockVisiblities() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<Visibility>, get, (const std::string &key), (override));
};

class MockLtrs : public ILtrs, boost::noncopyable {
public:
    MockLtrs();
    ~MockLtrs() override;

    MOCK_METHOD(std::shared_ptr<Ltr>, get, (const ResRef &resRef), (override));
};

class MockShaders : public IShaders, boost::noncopyable {
};

class MockResourceDirector : public IResourceDirector, boost::noncopyable {
public:
    MockResourceDirector();
    ~MockResourceDirector() override;

    MOCK_METHOD(void, init, (), (override));
    MOCK_METHOD(void, onModuleLoad, (const std::string &name), (override));
    MOCK_METHOD(void, onNewGame, (), (override));
    MOCK_METHOD(void, onGameLoad, (std::string_view name), (override));
    MOCK_METHOD(void, onGameLoad, (const SaveSlotDescriptor &slot), (override));
    MOCK_METHOD(std::unique_ptr<SaveSessionState>, prepareGameLoad,
                (const SaveSlotDescriptor &slot), (override));
    MOCK_METHOD(void, commitGameLoad,
                (std::unique_ptr<SaveSessionState> candidate), (override));
    MOCK_METHOD(std::unique_ptr<PreparedModuleLoad>, prepareModuleLoad,
                (const std::string &name,
                 std::shared_ptr<const SaveWorkingState> workingState),
                (override));
    // Unless a test says otherwise, a preparation begun is done at once with
    // what prepareModuleLoad gives, as a director with no workers does it.
    MOCK_METHOD(std::unique_ptr<IModulePreparation>, beginModulePreparation,
                (const std::string &name,
                 std::shared_ptr<const SaveWorkingState> workingState),
                (override));
    MOCK_METHOD(void, commitModuleLoad,
                (std::unique_ptr<PreparedModuleLoad> candidate), (override));
    MOCK_METHOD(std::optional<Resource>, findSaveMetadata, (const ResourceId &id), (override));
    MOCK_METHOD(std::optional<Resource>, findSaveWorking, (const ResourceId &id), (override));
    MOCK_METHOD(std::unordered_set<ResourceId>, saveWorkingResourceIds, (), (const, override));
    MOCK_METHOD(bool, isPreparationStale, (const PreparedModuleLoad &, const std::shared_ptr<const SaveWorkingState> &), (const, override));
    MOCK_METHOD(std::shared_ptr<const SaveWorkingState>, committedSaveWorkingState, (), (const, override));
    MOCK_METHOD(std::optional<SaveSlotDescriptor>, saveSlotDescriptor, (), (const, override));
    MOCK_METHOD(void, adoptSaveWorkingState, (std::shared_ptr<const SaveWorkingState> state), (override));
    MOCK_METHOD(void, adoptPublishedSave, (SaveSlotDescriptor descriptor, std::shared_ptr<const SaveWorkingState> state), (override));
    MOCK_METHOD(std::set<std::string>, moduleNames, (), (override));
    MOCK_METHOD(std::set<std::string>, saveNames, (), (override));
    MOCK_METHOD(ModuleSaveRules, moduleSaveRules, (const std::string &module), (override));
    MOCK_METHOD(std::vector<std::string>, saveGroupModules, (int group), (override));
};

class TestResourceModule : boost::noncopyable {
public:
    void init() {
        _gffs = std::make_unique<MockGffs>();
        _resources = std::make_unique<MockResources>();
        _replacements = std::make_unique<MockResourceReplacements>();
        _strings = std::make_unique<MockStrings>();
        _twoDas = std::make_unique<MockTwoDAs>();
        _scripts = std::make_unique<MockScripts>();
        _movies = std::make_unique<MockMovies>();
        _audioClips = std::make_unique<MockAudioClips>();
        _cursors = std::make_unique<MockCursors>();
        _fonts = std::make_unique<MockFonts>();
        _lips = std::make_unique<MockLips>();
        _models = std::make_unique<MockModels>();
        _textures = std::make_unique<MockTextures>();
        _walkmeshes = std::make_unique<MockWalkmeshes>();
        _dialogs = std::make_unique<MockDialogs>();
        _layouts = std::make_unique<MockLayouts>();
        _paths = std::make_unique<MockPaths>();
        _soundSets = std::make_unique<MockSoundSets>();
        _visibilities = std::make_unique<MockVisiblities>();
        _ltrs = std::make_unique<MockLtrs>();
        _shaders = std::make_unique<MockShaders>();
        _director = std::make_unique<MockResourceDirector>();

        _services = std::make_unique<ResourceServices>(
            *_gffs,
            *_resources,
            *_replacements,
            *_strings,
            *_twoDas,
            *_scripts,
            *_movies,
            *_audioClips,
            *_cursors,
            *_fonts,
            *_lips,
            *_models,
            *_textures,
            *_walkmeshes,
            *_dialogs,
            *_layouts,
            *_paths,
            *_soundSets,
            *_visibilities,
            *_ltrs,
            *_shaders,
            *_director);
    }

    MockGffs &gffs() {
        return *_gffs;
    }

    MockTwoDAs &twoDas() {
        return *_twoDas;
    }

    MockStrings &strings() {
        return *_strings;
    }

    MockScripts &scripts() {
        return *_scripts;
    }

    MockMovies &movies() {
        return *_movies;
    }

    MockModels &models() {
        return *_models;
    }

    MockTextures &textures() {
        return *_textures;
    }

    MockWalkmeshes &walkmeshes() {
        return *_walkmeshes;
    }

    MockAudioClips &audioClips() {
        return *_audioClips;
    }

    MockLayouts &layouts() {
        return *_layouts;
    }

    MockVisiblities &visibilities() {
        return *_visibilities;
    }

    MockResourceDirector &director() {
        return *_director;
    }

    ResourceServices &services() {
        return *_services;
    }

private:
    std::unique_ptr<MockGffs> _gffs;
    std::unique_ptr<MockResources> _resources;
    std::unique_ptr<MockResourceReplacements> _replacements;
    std::unique_ptr<MockStrings> _strings;
    std::unique_ptr<MockTwoDAs> _twoDas;
    std::unique_ptr<MockScripts> _scripts;
    std::unique_ptr<MockMovies> _movies;
    std::unique_ptr<MockAudioClips> _audioClips;
    std::unique_ptr<MockCursors> _cursors;
    std::unique_ptr<MockFonts> _fonts;
    std::unique_ptr<MockLips> _lips;
    std::unique_ptr<MockModels> _models;
    std::unique_ptr<MockTextures> _textures;
    std::unique_ptr<MockWalkmeshes> _walkmeshes;
    std::unique_ptr<MockDialogs> _dialogs;
    std::unique_ptr<MockLayouts> _layouts;
    std::unique_ptr<MockPaths> _paths;
    std::unique_ptr<MockSoundSets> _soundSets;
    std::unique_ptr<MockVisiblities> _visibilities;
    std::unique_ptr<MockLtrs> _ltrs;
    std::unique_ptr<MockShaders> _shaders;
    std::unique_ptr<MockResourceDirector> _director;

    std::unique_ptr<ResourceServices> _services;
};

/** Whether a turn given to \p provider now lets go of nothing and is to be come back to. */
template <class Provider>
testing::AssertionResult heldBack(Provider &provider, DemandTime before) {
    auto retired = provider.retire(before, std::chrono::steady_clock::time_point::max());
    if (retired.released.entries != 0) {
        return testing::AssertionFailure() << retired.released.entries << " let go of";
    }
    if (!retired.more) {
        return testing::AssertionFailure() << "nothing let go of, and no more said to be left";
    }
    return testing::AssertionSuccess();
}

/** Whether a turn given to \p provider now lets go of the one resource nothing has asked for. */
template <class Provider>
testing::AssertionResult letsGoOfOne(Provider &provider, DemandTime before) {
    auto retired = provider.retire(before, std::chrono::steady_clock::time_point::max());
    if (retired.released.entries != 1 || retired.more) {
        return testing::AssertionFailure() << retired.released.entries << " let go of, more " << retired.more;
    }
    return testing::AssertionSuccess();
}

} // namespace resource

} // namespace reone
