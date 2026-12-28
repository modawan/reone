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

#include "modulediscovery.h"
#include "odysseyroots.h"
#include "modulemount.h"
#include "provider/models.h"
#include "resources.h"
#include "saveworkingstate.h"
#include "types.h"

namespace reone {

class IClock;
class IJobService;

namespace graphics {

struct GraphicsOptions;

} // namespace graphics

namespace resource {

class Gff;
class IResources;
class ITwoDAs;
class TwoDA;
class PreparedModuleLoadTestFactory;

/**
 * What a module was prepared against.
 *
 * The view is the game's source list as it stood, past the outgoing module's
 * sources, when the list preparation read from was detached from it. The
 * saved state is the one preparation was given.
 */
struct ModulePreparationIdentity {
    ResourceViewIdentity view;
    std::shared_ptr<const SaveWorkingState> workingState;
};

/**
 * A module mount and its required structural records, prepared without
 * retiring the active module's resource owners.
 *
 * The mount plan remains private to L. Game receives only the records it needs
 * to validate and later construct the destination. Runtime objects, Party and
 * scene state are intentionally not duplicated here.
 */
class PreparedModuleLoad {
public:
    const std::string &moduleName() const { return _moduleName; }
    const std::shared_ptr<Gff> &moduleIfo() const { return _moduleIfo; }
    const std::shared_ptr<Gff> &areaAre() const { return _areaAre; }
    const std::shared_ptr<Gff> &areaGit() const { return _areaGit; }
    bool structurallyValidated() const { return _structurallyValidated; }

private:
    friend class ResourceDirector;
    friend class PreparedModuleLoadTestFactory;

    // Test fixtures may supply already-decoded records, but production code
    // can only obtain a validated candidate through ResourceDirector's L
    // discovery, mount and structural-validation path.
    PreparedModuleLoad(
        std::string moduleName,
        std::shared_ptr<Gff> moduleIfo,
        std::shared_ptr<Gff> areaAre,
        std::shared_ptr<Gff> areaGit) :
        _moduleName(std::move(moduleName)),
        _moduleIfo(std::move(moduleIfo)),
        _areaAre(std::move(areaAre)),
        _areaGit(std::move(areaGit)),
        _structurallyValidated(true) {
    }

    PreparedModuleLoad(
        std::string moduleName,
        RuntimeModuleSourceIndex sources,
        ModuleLoadPlan plan) :
        _moduleName(std::move(moduleName)),
        _sources(std::move(sources)),
        _plan(std::move(plan)) {
    }

    std::string _moduleName;
    RuntimeModuleSourceIndex _sources;
    ModuleLoadPlan _plan;
    std::shared_ptr<Gff> _moduleIfo;
    std::shared_ptr<Gff> _areaAre;
    std::shared_ptr<Gff> _areaGit;
    bool _structurallyValidated {false};
    /** None for a plan that was never inspected. */
    std::optional<ModulePreparationIdentity> _identity;
    // The sources preparation mounted, open, in the order it mounted them,
    // and what mounting them reported. Set only on an inspected candidate;
    // the commit mounts these and opens nothing again.
    std::optional<std::vector<ResourceContainerPair>> _mounts;
    ModuleMountReport _mountReport;
    // The rooms the area's layout names, and the list the candidate was
    // inspected in, kept for reading the rooms' models ahead through it once
    // the game has the candidate; none where rooms are not read ahead.
    std::vector<std::string> _rooms;
    std::shared_ptr<IResources> _roomSources;
    // The models of those rooms, being read on the workers since the game
    // was handed the candidate. They go with the candidate: to the model
    // provider at the commit, or nowhere.
    std::shared_ptr<ModelPreparation> _roomModels;
};

/**
 * A module being prepared. Letting go of it gives the preparation up.
 */
class IModulePreparation {
public:
    virtual ~IModulePreparation() = default;

    /**
     * The candidate once it is prepared, handed over once; nothing while it
     * is not. Throws what preparing it threw. It never prepares the module
     * where it is asked: one the workers had no room for is handed over again
     * once they have some. It throws when they have had none for two seconds
     * since they first refused it, or at once when they have ended. One they
     * have taken is never given up for the time it waited.
     */
    virtual std::unique_ptr<PreparedModuleLoad> poll() = 0;
    /**
     * Waits for the candidate. If the workers refused the job, the caller
     * prepares it unless poll() has already reported a terminal failure.
     * Both calls rethrow a reported failure and return nothing after success.
     */
    virtual std::unique_ptr<PreparedModuleLoad> wait() = 0;
};

/**
 * Whether a game's Odyssey sources are placed in the raw lookup order.
 *
 * A source list is homogeneous, so anything mounting into the game's resource
 * list has to agree with the director about this. K2 is activated; K1 keeps the
 * shared bucketed stack established by its global startup
 * precedence is established.
 */
bool usesBucketedLookup(GameID game);

/** When entering a module writes the autosave. */
enum class ModuleAutosave {
    Never,
    Always,
    /** When the player's autosave option is on and an autosave is due. */
    WhenEnabledAndDue,
    /** When an autosave is due. */
    WhenDue,
};

/** How a module's state takes part in saved games, as the module save table sets it. */
struct ModuleSaveRules {
    /** The module's state is stored with the game and restored when it is entered again. */
    bool includeInSave {true};
    /** Entering the module discards the saved state of every module in this group. */
    std::optional<int> deleteSaveGroupOnEnter;
    ModuleAutosave autosaveOnEnter {ModuleAutosave::Never};
    /** The string naming the module in the autosave of entering it; none without one. */
    std::optional<int> areaName;
};

/**
 * What planning a module reads, taken from the game at one moment: enough to
 * say which sources the module is made of, without opening any of them.
 *
 * Nothing here changes once it is taken: the saved state is frozen and the
 * save table is the decoded one in use then.
 */
struct ModulePlanInput {
    std::string name;
    GameID game {GameID::KotOR};
    std::filesystem::path gamePath;
    OdysseyResourceRoots odysseyRoots;
    std::shared_ptr<const SaveWorkingState> workingState;
    /** The module save table, or none where the game has none. */
    std::shared_ptr<const TwoDA> moduleSaveTable;
};

/**
 * Everything preparing a module reads, taken from the game at one moment:
 * what its plan needs, and the resources the module is inspected through.
 *
 * Preparation works from this alone, so it can be handed to another thread.
 * One cannot be made without its resources.
 */
struct ModulePreparationInput {
    ModulePlanInput plan;
    /**
     * The mounted sources without the outgoing module's: a detached list
     * with the replacements as they stood.
     */
    std::unique_ptr<IResources> resources;
    /** What the game's list rested on when resources was detached from it. */
    ResourceViewIdentity view;
    /**
     * Whether the candidate keeps resources and the rooms of the area's
     * layout, for the rooms' models to be read ahead through it.
     */
    bool readsRoomModelsAhead {false};

    /** @throws std::invalid_argument when given no resources */
    ModulePreparationInput(ModulePlanInput plan,
                           std::unique_ptr<IResources> resources,
                           ResourceViewIdentity view) :
        plan(std::move(plan)),
        resources(std::move(resources)),
        view(std::move(view)) {
        if (!this->resources) {
            throw std::invalid_argument("Module preparation needs its resources captured");
        }
    }
};

class IResourceDirector {
public:
    virtual ~IResourceDirector() = default;

    virtual void init() = 0;
    virtual void onModuleLoad(const std::string &name) = 0;
    virtual void onNewGame() = 0;
    /**
     * Mount a save resolved by name below the game path.
     *
     * Convenience for callers that only hold a name. It re-resolves the
     * directory, so it does not carry durable slot identity: code that already
     * discovered a slot must pass the descriptor overload instead.
     */
    virtual void onGameLoad(std::string_view name) = 0;

    /** Mount the exact slot discovered during indexing. */
    virtual void onGameLoad(const SaveSlotDescriptor &slot) = 0;

    /**
     * Build an unpublished candidate over the exact slot discovered during
     * indexing.
     *
     * Throws if the slot cannot be opened, and mutates nothing when it does:
     * the committed session stays authoritative until commitGameLoad accepts
     * the candidate, so a load that cannot proceed leaves the running game
     * intact rather than stranding it.
     */
    virtual std::unique_ptr<SaveSessionState> prepareGameLoad(
        const SaveSlotDescriptor &slot) = 0;

    /** Publish a prepared candidate, retiring the previous save mounts. */
    virtual void commitGameLoad(std::unique_ptr<SaveSessionState> candidate) = 0;

    /**
     * Validate the destination module's effective IFO/ARE/GIT/LYT view while
     * the current resource session remains authoritative.
     */
    virtual std::unique_ptr<PreparedModuleLoad> prepareModuleLoad(
        const std::string &name,
        std::shared_ptr<const SaveWorkingState> workingState) = 0;

    /**
     * Starts preparing the destination module as prepareModuleLoad does,
     * from what the game holds now, and returns at once: the caller asks the
     * preparation for the candidate while it goes on with its frames.
     *
     * A director with no workers prepares the module here and hands back a
     * preparation that is already done.
     */
    virtual std::unique_ptr<IModulePreparation> beginModulePreparation(
        const std::string &name,
        std::shared_ptr<const SaveWorkingState> workingState);

    /** Publish a previously prepared module mount. */
    virtual void commitModuleLoad(
        std::unique_ptr<PreparedModuleLoad> candidate) = 0;

    /**
     * Whether preparing the candidate now, for a game entering its module
     * with the given saved state, could give a different result: the sources
     * or replacements have changed, or the saved state holds different saved
     * forms of that module from the state it was prepared with.
     *
     * Asked once the state the game will enter with is settled and before the
     * commit, so a stale candidate is prepared again while the module being
     * left is still whole.
     */
    virtual bool isPreparationStale(
        const PreparedModuleLoad &candidate,
        const std::shared_ptr<const SaveWorkingState> &enteringWith) const = 0;
    virtual std::optional<Resource> findSaveMetadata(const ResourceId &id) = 0;
    virtual std::optional<Resource> findSaveWorking(const ResourceId &id) = 0;
    virtual std::unordered_set<ResourceId> saveWorkingResourceIds() const = 0;
    virtual std::shared_ptr<const SaveWorkingState> committedSaveWorkingState() const = 0;
    virtual std::optional<SaveSlotDescriptor> saveSlotDescriptor() const = 0;
    virtual void adoptSaveWorkingState(
        std::shared_ptr<const SaveWorkingState> state) = 0;
    virtual void adoptPublishedSave(
        SaveSlotDescriptor descriptor,
        std::shared_ptr<const SaveWorkingState> state) = 0;

    virtual std::set<std::string> moduleNames() = 0;
    virtual std::set<std::string> saveNames() = 0;

    virtual ModuleSaveRules moduleSaveRules(const std::string &module) = 0;
    /** Every module whose saved state belongs to the save group. */
    virtual std::vector<std::string> saveGroupModules(int group) = 0;
};

class ResourceDirector : public IResourceDirector, boost::noncopyable {
public:
    ResourceDirector(GameID gameId,
                     const std::filesystem::path &gamePath,
                     const graphics::GraphicsOptions &graphicsOpt,
                     IResources &resources,
                     IResources &auxResources,
                     ITwoDAs &twoDas,
                     OdysseyResourceRoots odysseyRoots = {},
                     IJobService *jobs = nullptr,
                     IClock *clock = nullptr,
                     Models *models = nullptr) :
        _gameId(gameId),
        _gamePath(gamePath),
        _odysseyRoots(std::move(odysseyRoots)),
        _graphicsOpt(graphicsOpt),
        _resources(resources),
        _auxResources(auxResources),
        _twoDas(twoDas),
        _jobs(jobs),
        _clock(clock),
        _models(models) {
        if (!_odysseyRoots.nwmFiles) {
            _odysseyRoots.nwmFiles = defaultOdysseyResourceRoots(_gamePath).nwmFiles;
        }
    }

    /**
     * Where init looks for the shader pack, in order. Defaults to
     * dataDirectories(): beside the executable, the installed data
     * directory, then the current directory.
     */
    void setDataDirectories(std::vector<std::filesystem::path> dirs) {
        _dataDirectories = std::move(dirs);
    }

    void init() override;
    void onModuleLoad(const std::string &name) override;
    void onNewGame() override;
    void onGameLoad(std::string_view name) override;
    void onGameLoad(const SaveSlotDescriptor &slot) override;
    std::unique_ptr<SaveSessionState> prepareGameLoad(
        const SaveSlotDescriptor &slot) override;
    void commitGameLoad(std::unique_ptr<SaveSessionState> candidate) override;
    std::unique_ptr<PreparedModuleLoad> prepareModuleLoad(
        const std::string &name,
        std::shared_ptr<const SaveWorkingState> workingState) override;
    std::unique_ptr<IModulePreparation> beginModulePreparation(
        const std::string &name,
        std::shared_ptr<const SaveWorkingState> workingState) override;
    void commitModuleLoad(
        std::unique_ptr<PreparedModuleLoad> candidate) override;

    /** Takes what preparing the named module will read. Reads the game; preparing does not. */
    ModulePreparationInput captureModulePreparation(
        const std::string &name,
        std::shared_ptr<const SaveWorkingState> workingState);
    /**
     * Prepares a module from what was captured for it and nothing else, so it
     * is unaffected by anything the game does meanwhile. It has no director
     * to read from: prepareModuleLoad is the one that reads the game.
     */
    static std::unique_ptr<PreparedModuleLoad> prepareCapturedModule(
        ModulePreparationInput input);
    bool isPreparationStale(
        const PreparedModuleLoad &candidate,
        const std::shared_ptr<const SaveWorkingState> &enteringWith) const override;

    std::optional<Resource> findSaveMetadata(const ResourceId &id) override;
    std::optional<Resource> findSaveWorking(const ResourceId &id) override;
    std::unordered_set<ResourceId> saveWorkingResourceIds() const override;
    std::shared_ptr<const SaveWorkingState> committedSaveWorkingState() const override;
    std::optional<SaveSlotDescriptor> saveSlotDescriptor() const override;
    void adoptSaveWorkingState(
        std::shared_ptr<const SaveWorkingState> state) override;
    void adoptPublishedSave(
        SaveSlotDescriptor descriptor,
        std::shared_ptr<const SaveWorkingState> state) override;

    std::set<std::string> moduleNames() override;
    std::set<std::string> saveNames() override;

    ModuleSaveRules moduleSaveRules(const std::string &module) override;
    std::vector<std::string> saveGroupModules(int group) override;

private:
    GameID _gameId;
    const std::filesystem::path &_gamePath;
    OdysseyResourceRoots _odysseyRoots;
    std::optional<std::vector<std::filesystem::path>> _dataDirectories;
    const graphics::GraphicsOptions &_graphicsOpt;
    IResources &_resources;
    IResources &_auxResources;
    ITwoDAs &_twoDas;
    /**
     * Where a module is prepared, and what says how long it has been refused
     * there. Without them it is prepared on the calling thread.
     */
    IJobService *_jobs;
    IClock *_clock;
    /**
     * What reads the room models of a module being prepared ahead of its
     * commit, and takes them at the commit. Without it none are read ahead.
     */
    Models *_models;

    std::unique_ptr<SaveSessionState> _saveSession;

    /**
     * Whether the game's sources or replacements have changed since the
     * candidate was prepared, or it was prepared for another list, so that
     * preparing it now could give a different result. The saved state is not
     * part of this question: the commit asks it, and has no state to compare.
     */
    bool sourcesChangedSince(const PreparedModuleLoad &candidate) const;

    bool bucketed() const { return usesBucketedLookup(_gameId); }

    /// The given bucket, or nothing when this game is not activated. A list is
    /// homogeneous, so a game either places every source or places none.
    std::optional<ResourceSourceBucket> bucketOf(ResourceSourceBucket bucket) const;

    void loadGlobalResources();
    void loadAuxiliaryResources();
    void loadStreamResources();
    void loadK1StreamResources();
    void loadRimsDirectory();
    void loadGlobalRimResource();
    void loadOverrideTexturesResource();
    void loadTexturePackResources();
    void loadPlayerSupportResource();
    void loadK1GlobalResources();
    void loadLiveResources();
    std::unique_ptr<SaveSessionState> buildSaveSession(std::string_view name);
    std::unique_ptr<SaveSessionState> buildSaveSession(const SaveSlotDescriptor &slot);
    void commitSaveSession(std::unique_ptr<SaveSessionState> candidate);

    /** Takes what planning the named module will read. */
    ModulePlanInput captureModulePlan(
        const std::string &name,
        std::shared_ptr<const SaveWorkingState> workingState);
    static std::unique_ptr<PreparedModuleLoad> planModuleLoad(
        const ModulePlanInput &input);
    /** Mounts the candidate's plan into a list: the game's at a commit, a detached one while preparing. */
    static ModuleMountReport mountModuleLoad(
        IResources &resources,
        const PreparedModuleLoad &candidate);
    void logModuleMount(
        const PreparedModuleLoad &candidate,
        const ModuleMountReport &report) const;

    static void addStagedModuleSources(
        const std::string &moduleRoot,
        const std::shared_ptr<const SaveWorkingState> &workingState,
        RuntimeModuleSourceIndex &index);

};

} // namespace resource

} // namespace reone
