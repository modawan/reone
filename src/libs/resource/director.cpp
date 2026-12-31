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

#include "reone/resource/director.h"

#include "reone/system/appdirs.h"

#include "reone/graphics/options.h"
#include "reone/graphics/types.h"
#include "reone/resource/di/services.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/exception/stalepreparation.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/format/lytreader.h"
#include "reone/resource/modulediscovery.h"
#include "reone/resource/modulemount.h"
#include "reone/resource/modulepolicy.h"
#include "reone/resource/mounttransaction.h"
#include "reone/resource/parser/gff/are.h"
#include "reone/resource/parser/gff/git.h"
#include "reone/resource/parser/gff/ifo.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/resources.h"
#include "reone/system/clock.h"
#include "reone/system/fileutil.h"
#include "reone/system/jobs.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/memoryinput.h"

#include <array>

using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace resource {

static constexpr char kKeyFilename[] = "chitin.key";
static constexpr char kPatchFilename[] = "patch.erf";
static constexpr char kTexturePackDirectoryName[] = "texturepacks";
static constexpr char kMusicDirectoryName[] = "streammusic";
static constexpr char kSoundsDirectoryName[] = "streamsounds";
static constexpr char kWavesDirectoryName[] = "streamwaves";
static constexpr char kVoiceDirectoryName[] = "streamvoice";
static constexpr char kSavesDirectoryName[] = "saves";
static constexpr char kOverrideDirectoryName[] = "override";
static constexpr char kRimsDirectoryName[] = "rims";
static constexpr char kGlobalRimFilename[] = "global.rim";
static constexpr char kPlayersBasename[] = "players";
static constexpr char kOverrideTexturesBasename[] = "textures";

static constexpr char kTexturePackFilenameGUI[] = "swpc_tex_gui.erf";
static constexpr char kLocalGUIFilename[] = "guilocal.erf";
static constexpr char kTexturePackFilenameHigh[] = "swpc_tex_tpa.erf";
static constexpr char kTexturePackFilenameMedium[] = "swpc_tex_tpb.erf";
static constexpr char kTexturePackFilenameLow[] = "swpc_tex_tpc.erf";

static constexpr char kExeFilenameKotor[] = "swkotor.exe";
static constexpr char kExeFilenameTsl[] = "swkotor2.exe";

static constexpr char kShaderPackFilename[] = "shaderpack.erf";

/// Root fixed-name installation support archives are offered under.
static constexpr char kRootRootId[] = "hd0";
/// Root the staged active module is offered under. reone has no current-game
/// directory; the equivalent is the save archive already in scope.
static constexpr char kStagedRootId[] = "currentgame";

static constexpr char kModuleSaveTableName[] = "modulesave";
static constexpr char kIncludeInSaveColumn[] = "includeinsave";
static constexpr char kAutoSaveOnEnterColumn[] = "autosaveonenter";
static constexpr char kSaveGroupColumn[] = "savegroup";
static constexpr char kDeleteSaveGroupOnEnterColumn[] = "deletesavegrouponenter";
static constexpr char kModuleNameColumn[] = "modulename";
static constexpr char kAreaNameColumn[] = "areaname";

static const std::vector<std::string> g_globalLipFiles {"global.mod", "localization.mod"};
static constexpr char kK1LipFilename[] = "localization.mod";

static const std::unordered_map<TextureQuality, std::string> kTexQualityToTexPack {
    {TextureQuality::High, kTexturePackFilenameHigh},
    {TextureQuality::Medium, kTexturePackFilenameMedium},
    {TextureQuality::Low, kTexturePackFilenameLow}};

void ResourceDirector::init() {
    loadGlobalResources();
}

/**
 * Retire the module that was here and put the next one in its place.
 *
 * Both module owners go: the support sources of the old module, and the state
 * of the old module. They are retired separately even though they happen to be
 * retired together here, because they are two lifetimes; collapsing them would
 * make it impossible to replace one without the other later.
 *
 * Global and save-slot sources are untouched. A module transition is no reason
 * to rebuild the installation or to leave the save that is loaded.
 */
void ResourceDirector::onModuleLoad(const std::string &name) {
    commitModuleLoad(planModuleLoad(captureModulePlan(
        name, _saveSession ? _saveSession->workingState() : nullptr)));
}

/**
 * Validate and atomically replace the loaded save session.
 *
 * Candidate construction validates the working-state archive first. Committing
 * retires the prior session's sources, and with them every decoded value read
 * from them; a rejected candidate leaves the active session untouched.
 */
void ResourceDirector::onGameLoad(std::string_view name) {
    commitSaveSession(buildSaveSession(name));
}

/** Prepare and commit in one step, for callers that need no commit boundary. */
void ResourceDirector::onGameLoad(const SaveSlotDescriptor &slot) {
    commitGameLoad(prepareGameLoad(slot));
}

std::unique_ptr<SaveSessionState> ResourceDirector::prepareGameLoad(
    const SaveSlotDescriptor &slot) {
    return buildSaveSession(slot);
}

void ResourceDirector::commitGameLoad(std::unique_ptr<SaveSessionState> candidate) {
    commitSaveSession(std::move(candidate));
}

namespace {

std::shared_ptr<Gff> decodeModuleGff(
    std::optional<Resource> resource,
    const std::string &description) {
    if (!resource) {
        throw ResourceNotFoundException(description + " not found");
    }
    MemoryInputStream stream(resource->data);
    GffReader reader(stream);
    reader.load();
    return reader.root();
}

} // namespace

// The two forms a module can take in a saved state, the image first because
// the policy ranks it first. One table serves both of its readers: the staging
// that mounts the forms and the staleness check that compares them, so what is
// mounted and what is compared cannot drift apart.
struct SavedModuleForm {
    ResType type;
    ModuleArchiveFamily family;
    const char *extension;
};
static constexpr std::array<SavedModuleForm, 2> kSavedModuleForms {{
    {ResType::Rsv, ModuleArchiveFamily::SavedResourceImage, ".rsv"},
    {ResType::Sav, ModuleArchiveFamily::SavedArchive, ".sav"},
}};

// The owners a module transition retires. A destination is prepared, and
// later judged still current, as though they were already gone.
static const std::set<ResourceOwner> kOutgoingModuleOwners {
    ResourceOwner::ActiveModule,
    ResourceOwner::ActiveModuleState};

namespace {

// A module prepared where it was asked for, by a director with no workers.
class FinishedModulePreparation : public IModulePreparation {
public:
    template <class Prepare>
    explicit FinishedModulePreparation(Prepare &&prepare) {
        try {
            _candidate = prepare();
        } catch (...) {
            _failure = std::current_exception();
        }
    }

    std::unique_ptr<PreparedModuleLoad> poll() override {
        if (_failure) {
            std::rethrow_exception(_failure);
        }
        return std::move(_candidate);
    }

    std::unique_ptr<PreparedModuleLoad> wait() override { return poll(); }

private:
    std::unique_ptr<PreparedModuleLoad> _candidate;
    std::exception_ptr _failure;
};

// How long the workers may have no room for a preparation, from when they
// first refused it, before it fails.
static constexpr uint64_t kMostMicrosWithoutRoom = 2000000;

// A module prepared on a worker, from what was captured and nothing else, so
// the reading and decoding are not the game thread's and its frames go on.
class WorkerModulePreparation : public IModulePreparation {
public:
    using PreparationJob = JobOf<std::unique_ptr<PreparedModuleLoad>>;

    using Prepare = std::function<std::unique_ptr<PreparedModuleLoad>()>;

    /** What becomes of the module on the thread it is handed to, as it is handed over. */
    using HandOver = std::function<void(PreparedModuleLoad &)>;

    WorkerModulePreparation(IJobService &jobs, IClock &clock, JobRequest request, std::string name, Prepare prepare, HandOver handOver) :
        _jobs(jobs), _clock(clock), _request(std::move(request)), _name(std::move(name)), _prepare(std::move(prepare)), _handOver(std::move(handOver)) {
        submit();
    }

    ~WorkerModulePreparation() override {
        if (!_job->finished()) {
            _jobs.cancel(_job);
        }
    }

    // Asking never prepares the module where it is asked: a job refused for
    // want of room is handed over again once there is some, until it has gone
    // without for too long, and one the jobs will never take, because they
    // have ended, fails at once. The module is given once, and nothing after
    // it; a failure is given each time it is asked for.
    std::unique_ptr<PreparedModuleLoad> poll() override {
        if (_taken) {
            return nullptr;
        }
        if (_failure) {
            std::rethrow_exception(_failure);
        }
        switch (_job->state()) {
        case JobState::Done: {
            _taken = true;
            debug(LogChannel::Loading, "Module '%s' prepared on a worker in %d ms", _name,
                  std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - _start)
                      .count());
            auto prepared = std::move(_job->value());
            _handOver(*prepared);
            return prepared;
        }
        case JobState::Failed:
            std::rethrow_exception(_job->failure());
        case JobState::Cancelled:
            throw std::runtime_error("Preparing module '" + _name + "' was cancelled");
        case JobState::Refused: {
            const auto stats = _jobs.stats();
            if (!stats.accepting || _clock.micros() - *_refusedAt >= kMostMicrosWithoutRoom) {
                const char *reason = stats.accepting ? "the workers had no room for it" : "the workers have ended";
                _failure = std::make_exception_ptr(std::runtime_error(
                    "Preparing module '" + _name + "' was refused: " + reason));
                std::rethrow_exception(_failure);
            }
            // Room seen here may be gone by the time the job reaches them:
            // whether it is taken is theirs to say.
            if (stats.room[static_cast<int>(JobPriority::Transition)]) {
                submit();
            }
            return nullptr;
        }
        default:
            return nullptr;
        }
    }

    // A caller that waits needs the module: one the jobs refused is prepared
    // where it is waited for. That uses up what was captured for it, so it
    // is the handle's one outcome, module or failure, and the jobs are not
    // offered it again.
    std::unique_ptr<PreparedModuleLoad> wait() override {
        if (!_taken && !_failure && _job->state() == JobState::Refused) {
            debug(LogChannel::Loading,
                  "Module '%s' prepared on the calling thread: the job was refused", _name);
            try {
                auto prepared = _prepare();
                _taken = true;
                _handOver(*prepared);
                return prepared;
            } catch (...) {
                _failure = std::current_exception();
                throw;
            }
        }
        if (!_taken && !_failure) {
            _jobs.wait(_job);
        }
        return poll();
    }

private:
    IJobService &_jobs;
    IClock &_clock;
    JobRequest _request;
    std::shared_ptr<PreparationJob> _job;
    std::string _name;
    /** Prepares the module from what was captured, wherever it is run. */
    Prepare _prepare;
    HandOver _handOver;
    std::chrono::steady_clock::time_point _start {std::chrono::steady_clock::now()};
    /** When the jobs first refused it, by the clock; none while they have not. */
    std::optional<uint64_t> _refusedAt;
    bool _taken {false};
    /** Terminal admission failure or exception from preparation on the calling thread. */
    std::exception_ptr _failure;

    void submit() {
        _job = submitJob(_jobs, _request, [prepare = _prepare](const JobContext &) {
            return prepare();
        });
        if (_job->state() == JobState::Refused && !_refusedAt) {
            _refusedAt = _clock.micros();
        }
    }
};

} // namespace

std::unique_ptr<IModulePreparation> IResourceDirector::beginModulePreparation(
    const std::string &name,
    std::shared_ptr<const SaveWorkingState> workingState) {
    return std::make_unique<FinishedModulePreparation>([&]() {
        return prepareModuleLoad(name, std::move(workingState));
    });
}

std::unique_ptr<PreparedModuleLoad> ResourceDirector::prepareModuleLoad(
    const std::string &name,
    std::shared_ptr<const SaveWorkingState> workingState) {
    return beginModulePreparation(name, std::move(workingState))->wait();
}

std::unique_ptr<IModulePreparation> ResourceDirector::beginModulePreparation(
    const std::string &name,
    std::shared_ptr<const SaveWorkingState> workingState) {
    auto captured = std::make_shared<ModulePreparationInput>(
        captureModulePreparation(name, std::move(workingState)));
    // Once the game has the candidate, the models of its rooms are read
    // ahead through the list it was inspected in, while the game goes on
    // leaving the module it is in. The cache is the game thread's, so this
    // is the first that what the cache holds can be set against the rooms.
    auto handOver = [models = _models](PreparedModuleLoad &candidate) {
        if (candidate._roomSources) {
            candidate._roomModels = models->readAhead(
                std::move(candidate._roomSources), candidate._rooms, candidate._identity->view.catalogue);
        }
    };
    if (_jobs && _clock) {
        JobRequest request;
        request.name = "prepare " + name;
        request.priority = JobPriority::Transition;
        request.world = captured->view.catalogue;
        return std::make_unique<WorkerModulePreparation>(*_jobs, *_clock, std::move(request), name, [captured]() {
            return prepareCapturedModule(std::move(*captured));
        }, std::move(handOver));
    }
    return std::make_unique<FinishedModulePreparation>([&captured, &handOver]() {
        auto prepared = prepareCapturedModule(std::move(*captured));
        handOver(*prepared);
        return prepared;
    });
}

ModulePlanInput ResourceDirector::captureModulePlan(
    const std::string &name,
    std::shared_ptr<const SaveWorkingState> workingState) {
    ModulePlanInput input;
    input.name = name;
    input.game = _gameId;
    input.gamePath = _gamePath;
    input.odysseyRoots = _odysseyRoots;
    input.workingState = std::move(workingState);
    input.moduleSaveTable = _twoDas.get(kModuleSaveTableName);
    return input;
}

ModulePreparationInput ResourceDirector::captureModulePreparation(
    const std::string &name,
    std::shared_ptr<const SaveWorkingState> workingState) {
    auto plan = captureModulePlan(name, std::move(workingState));

    // The candidate is inspected in a list of its own: the sources mounted
    // here, open as they are, without the outgoing module's, and the
    // candidate's on top. A lookup there sees globals and overrides plus the
    // candidate, never the outgoing module's generic module.ifo, and the list
    // the game reads from is not touched until the commit.
    ModulePreparationInput input(
        std::move(plan),
        _resources.detached(kOutgoingModuleOwners),
        _resources.viewIdentity(kOutgoingModuleOwners));
    input.readsRoomModelsAhead = _models != nullptr;
    return input;
}

bool ResourceDirector::sourcesChangedSince(const PreparedModuleLoad &candidate) const {
    if (!candidate._identity ||
        candidate._identity->view == _resources.viewIdentity(kOutgoingModuleOwners)) {
        return false;
    }
    debug(LogChannel::Loading,
          "Module '%s' was prepared with sources or replacements that have since changed",
          candidate._moduleName);
    return true;
}

bool ResourceDirector::isPreparationStale(
    const PreparedModuleLoad &candidate,
    const std::shared_ptr<const SaveWorkingState> &enteringWith) const {
    if (!candidate._identity) {
        return false;
    }
    if (sourcesChangedSince(candidate)) {
        return true;
    }
    // Only the module's own saved forms reach its preparation, so a state
    // that differs elsewhere, as it does after any module is left, changes
    // nothing here.
    const auto &preparedWith = candidate._identity->workingState;
    if (preparedWith == enteringWith) {
        return false;
    }
    static const SaveWorkingState kNoState;
    const auto &before = preparedWith ? *preparedWith : kNoState;
    const auto &now = enteringWith ? *enteringWith : kNoState;
    for (const auto &form : kSavedModuleForms) {
        if (!before.holdsSameEntry(now, ResourceId(candidate._moduleName, form.type))) {
            debug(LogChannel::Loading,
                  "Module '%s' was prepared with saved state that has since changed",
                  candidate._moduleName);
            return true;
        }
    }
    return false;
}

std::unique_ptr<PreparedModuleLoad> ResourceDirector::prepareCapturedModule(
    ModulePreparationInput input) {
    auto candidate = planModuleLoad(input.plan);
    // Shared from here: the room models are read through it after this
    // returns.
    std::shared_ptr<IResources> view = std::move(input.resources);
    auto firstMount = view->mountToken();
    auto report = mountModuleLoad(*view, *candidate);
    if (report.outcome == ModuleLoadOutcome::Failed) {
        throw ResourceNotFoundException(
            "Module resources could not be prepared: " + candidate->_moduleName);
    }
    auto findCandidate = [&view](const ResourceId &id) {
        return view->find(id);
    };

    candidate->_moduleIfo = decodeModuleGff(
        findCandidate(ResourceId("module", ResType::Ifo)),
        "Module IFO");
    auto ifo = generated::parseIFO(*candidate->_moduleIfo);
    if (ifo.Mod_Entry_Area.empty()) {
        throw ValidationException("Mod_Entry_Area must not be empty");
    }

    candidate->_areaAre = decodeModuleGff(
        findCandidate(ResourceId(ifo.Mod_Entry_Area, ResType::Are)),
        "Area ARE");
    candidate->_areaGit = decodeModuleGff(
        findCandidate(ResourceId(ifo.Mod_Entry_Area, ResType::Git)),
        "Area GIT");
    (void)generated::parseARE(*candidate->_areaAre);
    (void)generated::parseGIT(*candidate->_areaGit);

    auto layout = findCandidate(ResourceId(ifo.Mod_Entry_Area, ResType::Lyt));
    if (!layout) {
        throw ResourceNotFoundException(
            "Area LYT not found: " + ifo.Mod_Entry_Area);
    }
    MemoryInputStream layoutStream(layout->data);
    LytReader layoutReader;
    layoutReader.load(layoutStream);

    candidate->_structurallyValidated = true;
    candidate->_mounts = view->mountsSince(firstMount);
    candidate->_mountReport = std::move(report);
    candidate->_identity = ModulePreparationIdentity {
        std::move(input.view), input.plan.workingState};
    // Exactly the rooms the layout names.
    if (input.readsRoomModelsAhead) {
        for (const auto &room : layoutReader.layout().rooms) {
            candidate->_rooms.push_back(room.name);
        }
        candidate->_roomSources = std::move(view);
    }
    return candidate;
}

void ResourceDirector::commitModuleLoad(
    std::unique_ptr<PreparedModuleLoad> candidate) {
    if (!candidate) {
        throw ValidationException("Prepared module load is missing");
    }
    // Refused before anything is retired, so the sources mounted now stay as
    // they are.
    if (sourcesChangedSince(*candidate)) {
        throw StaleModulePreparationException(
            "Module '" + candidate->_moduleName +
            "' was prepared against sources that have since changed");
    }

    // Retiring the outgoing module's sources is what retires everything
    // decoded from them: provider caches stop serving a value once a lookup
    // it was read from would be answered differently. Values read from
    // global sources stay cached across the transition.
    _resources.clearOwner(ResourceOwner::ActiveModule);
    _resources.clearOwner(ResourceOwner::ActiveModuleState);

    ResourceMountTransaction transaction(_resources);
    if (candidate->_mounts) {
        // Preparation opened these and read the module through them. They go
        // into the game's list as they are, in the order they were mounted,
        // so each lands where mounting it afresh would have put it and no
        // archive is opened a second time.
        for (auto &mount : *candidate->_mounts) {
            _resources.adopt(std::move(mount));
        }
        candidate->_mounts.reset();
        transaction.commit();
        logModuleMount(*candidate, candidate->_mountReport);
        // The room models were read through these very mounts, so the
        // provider finds each one read from the source the game now reads.
        if (_models) {
            _models->adopt(std::move(candidate->_roomModels));
        }
        return;
    }
    auto report = mountModuleLoad(_resources, *candidate);
    if (report.outcome != ModuleLoadOutcome::Failed) {
        transaction.commit();
        // Mounted afresh, the module's archives are new sources: a model read
        // ahead from one of them is not taken, and one read from a source
        // that was mounted all along is.
        if (_models) {
            _models->adopt(std::move(candidate->_roomModels));
        }
    } else if (candidate->_structurallyValidated) {
        // Preparation already opened this exact plan. A failure now means the
        // external resource changed across the commit boundary; the caller has
        // already chosen replacement and must enter its terminal failure path.
        throw ResourceNotFoundException(
            "Prepared module resources changed before commit: " +
            candidate->_moduleName);
    }
    logModuleMount(*candidate, report);
}

void ResourceDirector::commitSaveSession(std::unique_ptr<SaveSessionState> candidate) {
    _resources.clearOwner(ResourceOwner::SaveSlot);
    _saveSession = std::move(candidate);
}

void ResourceDirector::onNewGame() {
    _resources.clearOwner(ResourceOwner::SaveSlot);
    _resources.clearOwner(ResourceOwner::ActiveModuleState);
    _saveSession = std::make_unique<SaveSessionState>();
}

std::optional<Resource> ResourceDirector::findSaveMetadata(const ResourceId &id) {
    if (!_saveSession) {
        return std::nullopt;
    }
    return _saveSession->findMetadata(id);
}

std::optional<Resource> ResourceDirector::findSaveWorking(const ResourceId &id) {
    if (!_saveSession) {
        return std::nullopt;
    }
    return _saveSession->findWorking(id);
}

std::unordered_set<ResourceId> ResourceDirector::saveWorkingResourceIds() const {
    if (!_saveSession) {
        return {};
    }
    return _saveSession->workingState()->resourceIds();
}

std::shared_ptr<const SaveWorkingState>
ResourceDirector::committedSaveWorkingState() const {
    return _saveSession ? _saveSession->workingState() : nullptr;
}

std::optional<SaveSlotDescriptor> ResourceDirector::saveSlotDescriptor() const {
    return _saveSession ? _saveSession->slotDescriptor() : std::nullopt;
}

void ResourceDirector::adoptSaveWorkingState(
    std::shared_ptr<const SaveWorkingState> state) {
    if (!_saveSession) {
        _saveSession = std::make_unique<SaveSessionState>();
    }
    _saveSession->replaceWorkingState(std::move(state));
}

void ResourceDirector::adoptPublishedSave(
    SaveSlotDescriptor descriptor,
    std::shared_ptr<const SaveWorkingState> state) {
    auto candidate = std::make_unique<SaveSessionState>(
        std::move(descriptor), std::move(state));
    _saveSession = std::move(candidate);
}

std::set<std::string> ResourceDirector::moduleNames() {
    // Only a primary-eligible archive introduces a module name. Excluding just
    // "_s.rim" would expose _a and _adx as modules of their own, which they
    // never are.
    //
    // Enumerate shared primary roots only. LIPS roots remain support-only.
    auto roots = discoverModuleRoots(
        primaryModuleSearchRoots(_gameId, _gamePath, _odysseyRoots));
    return std::set<std::string>(roots.begin(), roots.end());
}

std::set<std::string> ResourceDirector::saveNames() {
    auto names = std::set<std::string>();
    auto savesPath = findFileIgnoreCase(_gamePath, kSavesDirectoryName);
    if (!savesPath) {
        return names;
    }
    for (auto &entry : std::filesystem::directory_iterator(*savesPath)) {
        names.insert(boost::to_lower_copy(entry.path().filename().string()));
    }
    return names;
}

/**
 * Whether a game's sources are placed in the Odyssey raw lookup order.
 *
 * Both games are, and the answer no longer varies. It stays a named question
 * because a source list is homogeneous: anything mounting into a game's list
 * has to agree with the director about how that list is ordered, and the
 * toolkit asks the same question when it mounts after startup.
 */
bool usesBucketedLookup(GameID game) {
    return game == GameID::KotOR || game == GameID::TSL;
}

std::optional<ResourceSourceBucket> ResourceDirector::bucketOf(ResourceSourceBucket bucket) const {
    if (!bucketed()) {
        return std::nullopt;
    }
    return bucket;
}

/**
 * Sources that are not Odyssey game data.
 *
 * The shader pack is generated by this project and holds only GLSL; the
 * executable holds only cursors. Neither serves a resource type that any other
 * source serves, so neither has a place in the raw lookup order, and inventing
 * one for them would be wrong in a way no bucket could express. They are kept
 * in a separate insertion-ordered list instead, which also keeps the Odyssey
 * list homogeneous once buckets are in use.
 */
void ResourceDirector::loadAuxiliaryResources() {
    _auxResources.addERF(_dataDirectories
                             ? getDataFile(kShaderPackFilename, *_dataDirectories)
                             : getDataFile(kShaderPackFilename));

    std::optional<std::filesystem::path> exePath;
    if (_gameId == GameID::TSL) {
        exePath = findFileIgnoreCase(_gamePath, kExeFilenameTsl);
    } else {
        exePath = findFileIgnoreCase(_gamePath, kExeFilenameKotor);
    }
    if (exePath) {
        _auxResources.addEXE(*exePath);
    }
}

/**
 * Streamed audio directories.
 *
 * The traced engine reaches these through its path and streaming systems
 * rather than through ordinary raw lookup, so they are not given a bucket. For
 * an activated game they leave the Odyssey list entirely, and which of the two
 * lists a clip is read from becomes the streaming subsystem's decision rather
 * than a question of source priority. For a game that is not activated they
 * stay exactly where they have always been.
 */
void ResourceDirector::loadStreamResources() {
    if (_gameId == GameID::KotOR) {
        loadK1StreamResources();
        return;
    }
    // K2 keeps its streamed audio out of the raw lookup order. Each configured
    // root's folder is tried before the game's own.
    for (auto name : {kMusicDirectoryName, kSoundsDirectoryName, kVoiceDirectoryName}) {
        for (const auto &folder : contentFolders(_gameId, _gamePath, _odysseyRoots, name)) {
            _auxResources.addFolder(folder);
        }
    }
}

/**
 * K1 streamed audio, as its startup registers it.
 *
 * K1 is not uniform about this and the difference is evidenced, not a
 * simplification. Startup registers HD0:STREAMMUSIC and HD0:STREAMWAVES as
 * ordinary resource directories, so both sit in the loose bucket and can answer
 * an ordinary lookup. HD0:STREAMSOUNDS has no bare alias and is never
 * registered: the only string for it is the path template HD0:STREAMSOUNDS\%s,
 * so it is reached by constructed path and stays out of raw lookup entirely.
 *
 * The sounds directory therefore goes to the auxiliary list, where the audio
 * provider still finds it and no ordinary lookup can.
 */
void ResourceDirector::loadK1StreamResources() {
    // Waves first, then music: that is the order startup registers them in,
    // and within the loose bucket the later one wins.
    auto wavesPath = findFileIgnoreCase(_gamePath, kWavesDirectoryName);
    if (wavesPath) {
        _resources.addFolder(*wavesPath,
                             ResourceOwner::Global,
                             bucketOf(ResourceSourceBucket::LooseDirectory));
    }
    auto musicPath = findFileIgnoreCase(_gamePath, kMusicDirectoryName);
    if (musicPath) {
        _resources.addFolder(*musicPath,
                             ResourceOwner::Global,
                             bucketOf(ResourceSourceBucket::LooseDirectory));
    }
    auto soundsPath = findFileIgnoreCase(_gamePath, kSoundsDirectoryName);
    if (soundsPath) {
        _auxResources.addFolder(*soundsPath);
    }
}

/**
 * The K1 rims location and its global image.
 *
 * These are two sources with two roles, and K1 startup registers them
 * separately. The directory itself is a resource directory, so a loose file
 * dropped there answers like any other loose file. GLOBAL.rim is registered on
 * its own as a resource image.
 *
 * Only that one image is mounted. The directory holds several other images,
 * and startup names none of them: the rest are reached as module or menu
 * images when something asks for them, so mounting them here because the files
 * exist would invent sources the engine never registers.
 *
 * Both games register this source. Their startup routines use the same
 * RIMS: logical directory even though the other global sources around it
 * differ by game.
 */
void ResourceDirector::loadRimsDirectory() {
    if (auto rimsPath = findFileIgnoreCase(_gamePath, kRimsDirectoryName)) {
        _resources.addFolder(*rimsPath,
                             ResourceOwner::Global,
                             bucketOf(ResourceSourceBucket::LooseDirectory));
    }
}

/**
 * The global resource image, registered last of the startup sources.
 *
 * Only this one image is mounted. The rims location holds several others and
 * startup names none of them: the rest are reached as module or menu images
 * when something asks for them, so mounting them because the files exist would
 * invent sources the engine never registers.
 */
void ResourceDirector::loadGlobalRimResource() {
    auto rimsPath = findFileIgnoreCase(_gamePath, kRimsDirectoryName);
    if (!rimsPath) {
        return;
    }
    if (auto globalRimPath = findFileIgnoreCase(*rimsPath, kGlobalRimFilename)) {
        _resources.addRIM(*globalRimPath,
                          ResourceOwner::Global,
                          bucketOf(ResourceSourceBucket::ResourceImage));
    }
}

/**
 * The K1 override texture archive.
 *
 * Startup mounts the exact basename OVERRIDE:textures as an encapsulated
 * source with source id 1, which is class 1: above every image and class-2
 * archive, below the loose directories. It is a resource-manager source in its
 * own right and has nothing to do with the texture packs, which are class 2 and
 * mounted by the texture subsystem.
 *
 * K1 mounts exactly this one base location. It enumerates no configured roots
 * for it, so neither does this.
 *
 * It is registered immediately before the patch archive because that is the
 * order startup registers them in, and the two share a bucket: within class 1
 * the later mount wins, so the order is the behaviour. Stock installations ship
 * no such archive, and its absence is normal.
 */
void ResourceDirector::loadOverrideTexturesResource() {
    if (_gameId != GameID::KotOR) {
        return;
    }
    auto overridePath = findFileIgnoreCase(_gamePath, kOverrideDirectoryName);
    if (!overridePath) {
        return;
    }
    auto texturesPath = findEncapsulatedByBasename(*overridePath, kOverrideTexturesBasename);
    if (!texturesPath) {
        return;
    }
    _resources.addERF(*texturesPath,
                      ResourceOwner::Global,
                      bucketOf(ResourceSourceBucket::EncapsulatedClass1));
}

/**
 * The GUI and quality-selected texture packs.
 *
 * Both games mount these as encapsulated class-2 sources. K1 does it from its
 * own LoadTexturePack, which builds the path under the TEXTUREPACKS: alias and
 * hands it to AddEncapsulatedResourceFile with source id 2 into a four-slot
 * table; K2 does the same. They are not startup-table sources in either game,
 * but they are ordinary resource-manager sources.
 *
 * The quality pack is mounted before the GUI pack, so a texture both hold is
 * read from the GUI pack.
 */
void ResourceDirector::loadTexturePackResources() {
    auto texPacksPath = findFileIgnoreCase(_gamePath, kTexturePackDirectoryName);
    if (!texPacksPath) {
        return;
    }
    auto &texPack = kTexQualityToTexPack.at(_graphicsOpt.textureQuality);
    if (auto texPackPath = findFileIgnoreCase(*texPacksPath, texPack)) {
        _resources.addERF(*texPackPath,
                          ResourceOwner::Global,
                          bucketOf(ResourceSourceBucket::EncapsulatedClass2));
    }
    if (auto guiPackPath = findFileIgnoreCase(*texPacksPath, kTexturePackFilenameGUI)) {
        _resources.addERF(*guiPackPath,
                          ResourceOwner::Global,
                          bucketOf(ResourceSourceBucket::EncapsulatedClass2));
    }
}

/**
 * The K1 player archive.
 *
 * K1 mounts this from its module support phase but never removes it: that path
 * removes only temporary directories, and re-adding the same exact filename
 * rebuilds the existing table in place rather than inserting another. Its
 * observable lifetime is therefore the whole session at a fixed position, which
 * is what mounting it once here reproduces. Module ownership would retire and
 * re-mount it on every transition, moving it to the newest position in its
 * bucket each time, which the original never does.
 *
 * The engine mounts an exact basename, so the container extension is probed
 * rather than assumed.
 */
void ResourceDirector::loadPlayerSupportResource() {
    auto playersPath = findEncapsulatedByBasename(_gamePath, kPlayersBasename);
    if (!playersPath) {
        return;
    }
    _resources.addERF(*playersPath,
                      ResourceOwner::Global,
                      bucketOf(ResourceSourceBucket::EncapsulatedClass2));
}

/**
 * K1 startup sources, in the order K1 registers them.
 *
 * The order is the behaviour. Four of these share the loose bucket and two
 * share class 1, and within a bucket the source registered later wins, so
 * reproducing the chronology is what reproduces the winners. K1 registers the
 * override directory early and the streaming directories late, which means a
 * streamed asset outranks an override file of the same resref and type: the
 * opposite of what mounting override last would give.
 *
 * Only sources reone reads through are mounted. The original also registers
 * TEMPCLIENT:, ERRORTEX:, SERVERVAULT: and PORTRAITS:, which reone has no
 * consumer for, and HD0:MOVIES, which reone plays by direct path.
 */
void ResourceDirector::loadK1GlobalResources() {
    if (auto overridePath = findFileIgnoreCase(_gamePath, kOverrideDirectoryName)) {
        _resources.addFolder(*overridePath,
                             ResourceOwner::Global,
                             bucketOf(ResourceSourceBucket::LooseDirectory));
    }
    if (auto keyPath = findFileIgnoreCase(_gamePath, kKeyFilename)) {
        _resources.addKEY(*keyPath, bucketOf(ResourceSourceBucket::KeyBif));
    }
    loadRimsDirectory();
    loadOverrideTexturesResource();
    if (auto patchPath = findFileIgnoreCase(_gamePath, kPatchFilename)) {
        _resources.addERF(*patchPath,
                          ResourceOwner::Global,
                          bucketOf(ResourceSourceBucket::EncapsulatedClass1));
    }
    loadK1StreamResources();
    loadGlobalRimResource();
    loadTexturePackResources();
    loadPlayerSupportResource();
    // The lips of lines heard in any module, the party's among them.
    for (const auto &lipsPath : lipsRoots(_gameId, _gamePath, _odysseyRoots)) {
        if (auto localizationPath = findFileIgnoreCase(lipsPath, kK1LipFilename)) {
            _resources.addERF(*localizationPath,
                              ResourceOwner::Global,
                              bucketOf(ResourceSourceBucket::EncapsulatedClass2));
        }
    }
}

void ResourceDirector::loadLiveResources() {
    for (std::size_t i = 0; i < _odysseyRoots.livePackages.size(); ++i) {
        if (!_odysseyRoots.livePackages[i]) {
            continue;
        }
        const auto &root = *_odysseyRoots.livePackages[i];
        auto basename = "live" + std::to_string(i + 1);
        auto attempt = [](const auto &mount) {
            try {
                mount();
            } catch (const std::exception &) {
                // Every package member is best-effort and independent.
            }
        };

        if (auto key = findFileIgnoreCase(root, basename + ".key")) {
            attempt([&] {
                _resources.addKEY(*key, bucketOf(ResourceSourceBucket::KeyBif));
            });
        }
        if (auto rims = findFileIgnoreCase(root, "rimsxbox")) {
            if (auto baseRim = findFileIgnoreCase(*rims, basename + ".rim")) {
                attempt([&] {
                    _resources.addRIM(*baseRim,
                                      ResourceOwner::Global,
                                      bucketOf(ResourceSourceBucket::ResourceImage));
                });
            }
        }
        if (auto mod = findFileIgnoreCase(root, basename + ".mod")) {
            attempt([&] {
                _resources.addERF(*mod,
                                  ResourceOwner::Global,
                                  bucketOf(ResourceSourceBucket::EncapsulatedClass2));
            });
        }
        if (auto rims = findFileIgnoreCase(root, "rimsxbox")) {
            if (auto dxRim = findFileIgnoreCase(*rims, basename + "dx.rim")) {
                attempt([&] {
                    _resources.addRIM(*dxRim,
                                      ResourceOwner::Global,
                                      bucketOf(ResourceSourceBucket::ResourceImage));
                });
            }
        }
        if (auto overridePath = findFileIgnoreCase(root, "override")) {
            if (auto textures = findEncapsulatedByBasename(*overridePath, "textures")) {
                attempt([&] {
                    _resources.addERF(*textures,
                                      ResourceOwner::Global,
                                      bucketOf(ResourceSourceBucket::EncapsulatedClass1));
                });
            }
        }
    }
}

void ResourceDirector::loadGlobalResources() {
    loadAuxiliaryResources();
    if (_gameId == GameID::KotOR) {
        loadK1GlobalResources();
        loadLiveResources();
        return;
    }

    auto keyPath = findFileIgnoreCase(_gamePath, kKeyFilename);
    if (keyPath) {
        _resources.addKEY(*keyPath, bucketOf(ResourceSourceBucket::KeyBif));
    }

    loadTexturePackResources();
    // A translated game's own interface pictures, over the texture packs'.
    if (auto localGUIPath = findFileIgnoreCase(_gamePath, kLocalGUIFilename)) {
        _resources.addERF(*localGUIPath,
                          ResourceOwner::Global,
                          bucketOf(ResourceSourceBucket::EncapsulatedClass2));
    }
    loadStreamResources();

    for (const auto &lipsPath : lipsRoots(_gameId, _gamePath, _odysseyRoots)) {
        for (auto &filename : g_globalLipFiles) {
            if (auto globalLipPath = findFileIgnoreCase(lipsPath, filename)) {
                // A global LIP archive is a caller-selected encapsulated
                // source. Class 2 keeps it where it has always sat relative to
                // the texture packs it is mounted after.
                _resources.addERF(*globalLipPath,
                                  ResourceOwner::Global,
                                  bucketOf(ResourceSourceBucket::EncapsulatedClass2));
            }
        }
    }

    if (auto patchPath = findFileIgnoreCase(_gamePath, kPatchFilename)) {
        _resources.addERF(*patchPath,
                          ResourceOwner::Global,
                          bucketOf(ResourceSourceBucket::EncapsulatedClass1));
    }
    for (const auto &overridePath : looseOverrideRoots(_gameId, _gamePath, _odysseyRoots)) {
        _resources.addFolder(overridePath,
                             ResourceOwner::Global,
                             bucketOf(ResourceSourceBucket::LooseDirectory));
    }
    loadRimsDirectory();
    loadGlobalRimResource();
    loadLiveResources();
}

/**
 * Offer the module's staged active state, when a save archive in scope holds
 * it.
 *
 * This is the explicit nested-source route, not discovery: exactly two ids are
 * probed, and the container is never walked into. The saved image is checked
 * before the saved archive because the policy ranks it first.
 */
void ResourceDirector::addStagedModuleSources(const std::string &moduleRoot,
                                              const std::shared_ptr<const SaveWorkingState> &workingState,
                                              RuntimeModuleSourceIndex &index) {
    if (!workingState) {
        return;
    }
    for (const auto &probe : kSavedModuleForms) {
        auto id = ResourceId(moduleRoot, probe.type);
        if (!workingState->contains(id)) {
            continue;
        }
        ModuleSourceCandidate candidate;
        candidate.sourceId = std::string(kStagedRootId) + ":" + moduleRoot + probe.extension;
        candidate.rootId = kStagedRootId;
        candidate.origin = ModulePrimaryOrigin::GameInProgress;
        candidate.family = probe.family;
        RuntimeModuleResourceReader reader = [workingState, id]() {
            return workingState->find(id);
        };
        index.add(RuntimeModuleSource {std::move(candidate), std::move(reader)});
    }
}

/**
 * A module's part in saved games.
 *
 * The table is keyed by row label, which is the module root. A module the
 * table does not describe - no table, no row, or no cell - is included in
 * saves and autosaves on every entry.
 */
static ModuleSaveRules moduleSaveRulesIn(const TwoDA *table, const std::string &module) {
    ModuleSaveRules rules;
    rules.autosaveOnEnter = ModuleAutosave::Always;
    if (!table) {
        return rules;
    }
    int row = table->indexByLabel(module);
    if (row == -1) {
        return rules;
    }
    rules.includeInSave = table->getIntOpt(row, kIncludeInSaveColumn).value_or(1) != 0;
    rules.deleteSaveGroupOnEnter = table->getIntOpt(row, kDeleteSaveGroupOnEnterColumn);
    rules.areaName = table->getIntOpt(row, kAreaNameColumn);
    auto autosave = boost::to_lower_copy(table->getString(row, kAutoSaveOnEnterColumn));
    if (autosave == "no") {
        rules.autosaveOnEnter = ModuleAutosave::Never;
    } else if (autosave == "yes") {
        rules.autosaveOnEnter = ModuleAutosave::WhenEnabledAndDue;
    } else if (!autosave.empty() && autosave != "force") {
        rules.autosaveOnEnter = ModuleAutosave::WhenDue;
    }
    return rules;
}

ModuleSaveRules ResourceDirector::moduleSaveRules(const std::string &module) {
    return moduleSaveRulesIn(_twoDas.get(kModuleSaveTableName).get(), module);
}

std::vector<std::string> ResourceDirector::saveGroupModules(int group) {
    std::vector<std::string> modules;
    auto table = _twoDas.get(kModuleSaveTableName);
    if (!table) {
        return modules;
    }
    for (int row = 0; row < table->getRowCount(); ++row) {
        if (table->getIntOpt(row, kSaveGroupColumn) == group) {
            modules.push_back(
                boost::to_lower_copy(table->getString(row, kModuleNameColumn)));
        }
    }
    return modules;
}

std::unique_ptr<PreparedModuleLoad> ResourceDirector::planModuleLoad(
    const ModulePlanInput &input) {
    const auto &name = input.name;
    const auto &workingState = input.workingState;
    auto discovered = discoverModuleSources(
        name, resource::moduleSearchRoots(input.game, input.gamePath, input.odysseyRoots));
    if (discovered.nameRejection) {
        throw ResourceNotFoundException("Not a supported module name: " + name);
    }

    RuntimeModuleSourceIndex index;
    for (auto &source : discoverRimsModuleAdjuncts(discovered.moduleRoot, input.gamePath)) {
        index.add(RuntimeModuleSource {source.candidate, source.path});
    }

    for (const auto &source : discovered.sources) {
        index.add(RuntimeModuleSource {source.candidate, source.path});
    }
    addStagedModuleSources(discovered.moduleRoot, workingState, index);

    ModulePolicyRequest request;
    request.game = input.game;
    request.moduleName = discovered.moduleRoot;
    request.includeInSave = moduleSaveRulesIn(input.moduleSaveTable.get(), discovered.moduleRoot).includeInSave;

    auto inventory = index.inventory();
    // Saved mode is a property of the form the active table takes, not of the
    // mere presence of saved state.
    //
    // The original sequence is: wipe the current-game location, select exactly
    // one primary with the image checked before the archive, stage that one
    // artifact, then ask whether the current-game location now holds an
    // archive. Because the wipe leaves nothing behind and exactly one artifact
    // is staged, that question can only answer yes when the selected primary
    // was the archive. Deriving it from the selection is therefore the same
    // answer, not an approximation, and it is why the presence of an archive
    // alongside a winning image must not set saved mode.
    //
    // Selection does not read savedMode, so asking for it first cannot change
    // the answer.
    auto selection = selectModulePrimary(request, inventory);
    request.savedMode = selection &&
                        selection->candidate.kind == ModulePrimaryKind::SavedArchive;

    auto plan = resource::planModuleLoad(request, inventory);
    return std::unique_ptr<PreparedModuleLoad>(new PreparedModuleLoad(
        discovered.moduleRoot, std::move(index), std::move(plan)));
}

ModuleMountReport ResourceDirector::mountModuleLoad(
    IResources &resources,
    const PreparedModuleLoad &candidate) {
    ModuleMountExecutor executor(resources, candidate._sources);
    return executor.run(candidate._plan);
}

void ResourceDirector::logModuleMount(
    const PreparedModuleLoad &candidate,
    const ModuleMountReport &report) const {
    if (!candidate._plan.primary) {
        warn("No primary source found for module '" + candidate._moduleName + "'", LogChannel::Loading);
    }
    if (report.requiredFailure) {
        warn("Module '" + candidate._moduleName + "' had a required source fail to mount", LogChannel::Loading);
    }
    // Which source supplied a resource is not recoverable from the payload, so
    // record the sequence that was actually mounted.
    for (const auto &outcome : report.outcomes) {
        debug(LogChannel::Loading, "Module source %s: %s", (outcome.mounted ? "mounted" : "skipped"), outcome.sourceId);
    }
}

/**
 * Build a complete, unpublished save-session candidate.
 *
 * The descriptor, loose metadata view, and indexed working state remain outside
 * the global registry. Construction finishes before publication, so an invalid
 * archive cannot partially replace the active session.
 */
std::unique_ptr<SaveSessionState> ResourceDirector::buildSaveSession(std::string_view name) {
    auto allSavesPath = findFileIgnoreCase(_gamePath, kSavesDirectoryName);
    if (!allSavesPath) {
        throw ResourceNotFoundException("Saves directory not found");
    }

    auto savePath = findFileIgnoreCase(*allSavesPath, name);
    if (!savePath) {
        throw ResourceNotFoundException(str(boost::format("Save directory not found: %s") % name));
    }

    auto savegamePath = findFileIgnoreCase(*savePath, "savegame.sav");
    if (!savegamePath) {
        throw ResourceNotFoundException("savegame.sav not found");
    }

    return buildSaveSession(SaveSlotDescriptor {*savePath, *savegamePath});
}

/**
 * Build a candidate over an already discovered slot.
 *
 * The descriptor is the durable identity: mounting it verbatim keeps the entity
 * the list offered and the entity the loader opens the same one, which a second
 * lookup by name cannot guarantee once the directory has changed underneath or
 * holds entries differing only by case.
 */
std::unique_ptr<SaveSessionState> ResourceDirector::buildSaveSession(const SaveSlotDescriptor &slot) {
    std::error_code ec;
    if (!std::filesystem::is_directory(slot.directory, ec)) {
        throw ResourceNotFoundException(
            str(boost::format("Save directory not found: %s") % slot.directory.string()));
    }
    if (!std::filesystem::is_regular_file(slot.archive, ec)) {
        throw ResourceNotFoundException(
            str(boost::format("savegame.sav not found: %s") % slot.archive.string()));
    }
    return std::make_unique<SaveSessionState>(slot);
}

} // namespace resource

} // namespace reone
