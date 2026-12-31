/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/game.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

#include <boost/algorithm/string.hpp>

#include "reone/game/gui/conversation.h"
#include "reone/game/gui/loadscreen.h"
#include "reone/game/gui/saveload.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/portraits.h"
#include "reone/game/savedgame.h"
#include "reone/graphics/context.h"
#include "reone/graphics/format/tgawriter.h"
#include "reone/resource/director.h"
#include "reone/resource/parser/gff/ifo.h"
#include "reone/resource/strings.h"
#include "reone/system/exception/validation.h"
#include "reone/system/fileutil.h"
#include "reone/system/logger.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"

namespace reone {
namespace game {

ByteBuffer encodeSaveScreenshot(
    uint32_t width,
    uint32_t height,
    graphics::PixelFormat format,
    const ByteBuffer &pixels) {
    size_t channels;
    bool bgr;
    switch (format) {
    case graphics::PixelFormat::RGB8: channels = 3; bgr = false; break;
    case graphics::PixelFormat::BGR8: channels = 3; bgr = true; break;
    case graphics::PixelFormat::RGBA8: channels = 4; bgr = false; break;
    case graphics::PixelFormat::BGRA8: channels = 4; bgr = true; break;
    default:
        throw ValidationException("save screenshot source must be RGB8 or RGBA8");
    }
    if (width == 0 || height == 0 ||
        static_cast<uint64_t>(width) * height * channels != pixels.size()) {
        throw ValidationException("save screenshot source dimensions do not match its pixels");
    }

    constexpr uint32_t kPreviewSize = 256;
    const uint32_t crop = std::min(width, height);
    const uint32_t cropX = (width - crop) / 2;
    const uint32_t cropY = (height - crop) / 2;
    ByteBuffer preview(static_cast<size_t>(kPreviewSize) * kPreviewSize * 3);
    for (uint32_t y = 0; y < kPreviewSize; ++y) {
        const uint32_t sourceY = cropY + static_cast<uint32_t>(
            (static_cast<uint64_t>(2 * y + 1) * crop) / (2 * kPreviewSize));
        for (uint32_t x = 0; x < kPreviewSize; ++x) {
            const uint32_t sourceX = cropX + static_cast<uint32_t>(
                (static_cast<uint64_t>(2 * x + 1) * crop) / (2 * kPreviewSize));
            const size_t source =
                (static_cast<size_t>(sourceY) * width + sourceX) * channels;
            const size_t target =
                (static_cast<size_t>(y) * kPreviewSize + x) * 3;
            preview[target] = pixels[source + (bgr ? 2 : 0)];
            preview[target + 1] = pixels[source + 1];
            preview[target + 2] = pixels[source + (bgr ? 0 : 2)];
        }
    }
    return graphics::TgaWriter(
               kPreviewSize, kPreviewSize, graphics::PixelFormat::RGB8,
               std::move(preview), graphics::TgaOrigin::BottomLeft)
        .toBytes();
}

std::optional<ByteBuffer> Game::captureSaveScreenshot() {
    if (!_lastRenderedSceneOutput) {
        return std::nullopt;
    }
    auto &texture = *_lastRenderedSceneOutput;
    // Texture readback operates on the currently bound GL texture. The prior
    // frame's GUI rendering leaves an unrelated texture bound, so explicitly
    // bind the retained clean scene output before transferring its pixels.
    _services.graphics.context.bindTexture(texture);
    texture.flushGPUToCPU();
    if (texture.layers().empty() || !texture.layers().front().pixels) {
        return std::nullopt;
    }
    return encodeSaveScreenshot(
        static_cast<uint32_t>(texture.width()),
        static_cast<uint32_t>(texture.height()),
        texture.pixelFormat(), *texture.layers().front().pixels);
}

namespace {

constexpr uint32_t kQuickSaveSlot = 0;
constexpr uint32_t kAutoSaveSlot = 1;
// Played time after the last save or load before an autosave is due.
constexpr double kAutosaveIntervalSeconds = 15.0 * 60.0;
// A script's autosave is written only with more than 1600 free blocks.
constexpr uint64_t kSaveWriteSpaceBlocks = 1601;
constexpr uint64_t kFileTimeEpochOffset = 116444736000000000ULL;
constexpr uint64_t kFileTimeTicksPerSecond = 10000000ULL;
constexpr int64_t kSecondsPerMinute = 60;
constexpr int64_t kSecondsPerHour = 3600;
constexpr int64_t kSecondsPerDay = 86400;

// The days of the proleptic Gregorian calendar are counted in eras of 400
// years.
constexpr int64_t kDaysFromMarchOfYear0To1970 = 719468;
constexpr int64_t kDaysPerEra = 146097;

// The days from 1 January 1970 to a date in the proleptic Gregorian calendar.
int64_t daysFromCivil(int64_t year, int64_t month, int64_t day) {
    // Years counted from March, so a leap day ends the year.
    year -= month <= 2 ? 1 : 0;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const int64_t yearOfEra = year - era * 400;
    const int64_t dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * kDaysPerEra + dayOfEra - kDaysFromMarchOfYear0To1970;
}

// The date \p days days after 1 January 1970, for any count of days.
void civilFromDays(int64_t days, int &year, int &month, int &day) {
    days += kDaysFromMarchOfYear0To1970;
    const int64_t era = (days >= 0 ? days : days - (kDaysPerEra - 1)) / kDaysPerEra;
    const int64_t dayOfEra = days - era * kDaysPerEra;
    const int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const int64_t monthFromMarch = (5 * dayOfYear + 2) / 153;
    day = static_cast<int>(dayOfYear - (153 * monthFromMarch + 2) / 5 + 1);
    month = static_cast<int>(monthFromMarch < 10 ? monthFromMarch + 3 : monthFromMarch - 9);
    year = static_cast<int>(yearOfEra + era * 400 + (month <= 2 ? 1 : 0));
}

} // namespace

// A save's timestamp holds local time. It is counted in 64 bits from the
// calendar fields of the local time; when the local time can't be had, from
// the time in UTC.
uint64_t currentFileTime() {
    auto now = std::chrono::system_clock::now();
    auto seconds = std::chrono::time_point_cast<std::chrono::seconds>(now);
    auto subsecondTicks = std::chrono::duration_cast<
        std::chrono::duration<uint64_t, std::ratio<1, kFileTimeTicksPerSecond>>>(now - seconds);
    auto time = std::chrono::system_clock::to_time_t(now);
    std::tm local {};
#ifdef _WIN32
    const bool converted = localtime_s(&local, &time) == 0;
#else
    const bool converted = localtime_r(&time, &local) != nullptr;
#endif
    const int64_t localSeconds = converted
                                     ? daysFromCivil(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * kSecondsPerDay +
                                           local.tm_hour * kSecondsPerHour + local.tm_min * kSecondsPerMinute + local.tm_sec
                                     : static_cast<int64_t>(time);
    return kFileTimeEpochOffset +
           static_cast<uint64_t>(localSeconds) * kFileTimeTicksPerSecond +
           subsecondTicks.count();
}

// The timestamp counts from 1601 and holds local time, so it is read without
// a time zone; whatever it holds is a date.
SaveTime saveTime(uint64_t timestamp) {
    static constexpr int64_t kDaysFrom1601To1970 =
        static_cast<int64_t>(kFileTimeEpochOffset / kFileTimeTicksPerSecond / kSecondsPerDay);
    const uint64_t seconds = timestamp / kFileTimeTicksPerSecond;
    const auto secondOfDay = static_cast<int64_t>(seconds % kSecondsPerDay);
    SaveTime result;
    civilFromDays(static_cast<int64_t>(seconds / kSecondsPerDay) - kDaysFrom1601To1970, result.year, result.month, result.day);
    result.hour = static_cast<int>(secondOfDay / kSecondsPerHour);
    result.minute = static_cast<int>(secondOfDay / kSecondsPerMinute % kSecondsPerMinute);
    result.second = static_cast<int>(secondOfDay % kSecondsPerMinute);
    return result;
}

namespace {

constexpr char kQuickSaveName[] = "QUICKSAVE";
constexpr char kAutoSaveName[] = "AUTOSAVE";

// TSL's script autosave saves while one of the first three party members has
// more than 1 hit point.
constexpr int kScriptAutoSaveMembers = 3;
constexpr int kScriptAutoSaveHitPoints = 1;
constexpr int kStrRefAutosave = 1472;

// The share of the load bar a save fills: all of it, or for a save on entering
// a module its first tenth, before the load's own steps.
constexpr int kSaveLoadShare = 100;
constexpr int kModuleEntrySaveLoadShare = 10;

// How far the load bar stands, in hundredths of the save's share, as a save is
// written: the module stored, the party table, the globals and the save's
// description made, the archive begun, then a step for each of its records over
// the span after it, and the save done.
constexpr int kSaveProgressModule = 5;
constexpr int kSaveProgressPartyTable = 10;
constexpr int kSaveProgressGlobals = 15;
constexpr int kSaveProgressNfo = 25;
constexpr int kSaveProgressArchive = 30;
constexpr int kSaveProgressRecordSpan = 60;
constexpr int kSaveProgressDone = 100;

// The area fades in from black once a save is done: after this wait, over
// this time, in seconds.
constexpr float kSaveFadeWait = 0.5f;
constexpr float kSaveFadeLength = 1.0f;

std::string safeDisplayName(std::string name, uint32_t slot) {
    for (char &ch : name) {
        auto uch = static_cast<unsigned char>(ch);
        if (uch < 32 || std::string_view("<>:\"/\\|?*").find(ch) !=
                            std::string_view::npos) {
            ch = '_';
        }
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
        name.pop_back();
    }
    if (name.empty()) {
        name = "Game" + std::to_string(slot);
    }
    if (name.size() > 64) {
        name.resize(64);
    }
    return name;
}

// Whether a file of a save folder is one a save writes itself, or marks that
// save alone, so it is not carried into the next save.
bool isManagedLooseFile(std::string name) {
    boost::to_lower(name);
    static const std::set<std::string> managed {
        "savegame.sav", "globalvars.res", "partytable.res", "savenfo.res",
        "screen.tga", "pifo.ifo", "corrupt"};
    return managed.count(name) != 0 || name.find(".save-") != std::string::npos;
}

ByteBuffer readLooseFile(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) {
        throw std::runtime_error("Unable to open loose save resource: " + path.string());
    }
    auto end = stream.tellg();
    if (end < 0) {
        throw std::runtime_error("Unable to size loose save resource: " + path.string());
    }
    ByteBuffer result(static_cast<size_t>(end));
    stream.seekg(0, std::ios::beg);
    if (!result.empty() &&
        !stream.read(reinterpret_cast<char *>(result.data()), result.size())) {
        throw std::runtime_error("Unable to read loose save resource: " + path.string());
    }
    return result;
}

const char *saveStatusName(SaveStatus status) {
    switch (status) {
    case SaveStatus::Accepted: return "Accepted";
    case SaveStatus::Busy: return "Busy";
    case SaveStatus::NotAllowed: return "NotAllowed";
    case SaveStatus::SnapshotFailure: return "SnapshotFailure";
    case SaveStatus::SerializationFailure: return "SerializationFailure";
    case SaveStatus::PublicationFailure: return "PublicationFailure";
    case SaveStatus::DurableSuccess: return "DurableSuccess";
    case SaveStatus::DurableSuccessCleanupPending:
        return "DurableSuccessCleanupPending";
    case SaveStatus::Cancelled: return "Cancelled";
    case SaveStatus::InternalExecutionFailure:
        return "InternalExecutionFailure";
    }
    return "Unknown";
}

const char *saveKindName(SaveKind kind) {
    switch (kind) {
    case SaveKind::Manual: return "Manual";
    case SaveKind::Quick: return "Quick";
    case SaveKind::Auto: return "Auto";
    case SaveKind::Developer: return "Developer";
    }
    return "Unknown";
}

} // namespace

SaveEligibilityReason Game::saveEligibility(bool requireStablePoint, bool enteringModule) const {
    if (_saveInProgress) return SaveEligibilityReason::SaveInProgress;
    if (_transitionInProgress && !enteringModule) {
        return SaveEligibilityReason::TransitionInProgress;
    }
    if (!_runtimeSessionPlayable) {
        return _module ? SaveEligibilityReason::ReconstructionIncomplete
                       : SaveEligibilityReason::NoPlayableSession;
    }
    if (!_module) return SaveEligibilityReason::NoModule;
    if (!_module->area()) return SaveEligibilityReason::NoArea;
    if (!_party.player() || !_party.actualPlayer()) return SaveEligibilityReason::NoPlayer;
    if (!enteringModule && _conversation && _conversation->isWaitingToSpeak()) {
        return SaveEligibilityReason::ConversationWaiting;
    }
    if (requireStablePoint && !_atStableSavePoint) {
        return SaveEligibilityReason::NotStableExecutionPoint;
    }
    return SaveEligibilityReason::None;
}

SaveResult Game::requestSave(SaveRequest request) {
    if (request.kind == SaveKind::Quick) {
        request.slot = kQuickSaveSlot;
        request.displayName = kQuickSaveName;
    } else if (request.kind == SaveKind::Auto) {
        request.slot = kAutoSaveSlot;
        request.displayName = kAutoSaveName;
    }
    if (request.slot > kMaxSaveSlot) {
        return {SaveStatus::NotAllowed, SaveEligibilityReason::InvalidSlot,
                SaveSlotPublishError::None, "Save slot is outside 0..999999"};
    }
    // A manual save keeps its name as typed; only the quick save and the
    // autosave name their folder after it. A console save made without a name
    // is named for its slot.
    if (request.slot < 2 || (request.kind == SaveKind::Developer && request.displayName.empty())) {
        request.displayName = safeDisplayName(std::move(request.displayName), request.slot);
    }
    if (_pendingSave || _saveInProgress) {
        return {SaveStatus::Busy, SaveEligibilityReason::SaveInProgress,
                SaveSlotPublishError::None, "Another save request is pending"};
    }
    auto reason = saveEligibility(false);
    if (reason != SaveEligibilityReason::None) {
        return {reason == SaveEligibilityReason::SaveInProgress
                    ? SaveStatus::Busy : SaveStatus::NotAllowed,
                reason, SaveSlotPublishError::None,
                "The runtime is not at an eligible playable save state"};
    }
    request.requestId = _nextSaveRequestId++;
    _pendingSave = std::move(request);
    SaveResult result;
    result.status = SaveStatus::Accepted;
    result.requestId = _pendingSave->requestId;
    result.kind = _pendingSave->kind;
    result.slot = _pendingSave->slot;
    result.displayName = _pendingSave->displayName;
    result.message = "Save request #" + std::to_string(result.requestId) +
                     " accepted for the next stable frame boundary";
    _lastSaveResult = result;
    info("Save request #" + std::to_string(result.requestId) +
             " accepted: kind=" + saveKindName(result.kind) +
             " slot=" + std::to_string(result.slot) +
             " name=\"" + result.displayName + "\"",
         LogChannel::Game);
    return result;
}

// The save's number becomes the slot's once the save is accepted.
SaveResult Game::requestManualSave(uint32_t slot, std::string displayName, std::optional<std::filesystem::path> directory) {
    SaveRequest request {SaveKind::Manual, slot, std::move(displayName), true};
    request.directory = std::move(directory);
    auto result = requestSave(std::move(request));
    if (result.status == SaveStatus::Accepted) {
        _saveNumber = slot;
    }
    return result;
}

SaveResult Game::requestQuickSave() {
    return requestSave({SaveKind::Quick, kQuickSaveSlot, kQuickSaveName, true});
}

SaveResult Game::requestAutoSave() {
    return requestSave({SaveKind::Auto, kAutoSaveSlot, kAutoSaveName, true});
}

std::filesystem::path Game::autoSaveDirectory() const {
    return saveTarget({SaveKind::Auto, kAutoSaveSlot, kAutoSaveName}).directory;
}

void Game::recoverInterruptedSaves() {
    for (const auto &line : SaveSlotPublisher().recoverPending(savedGamesDirectory(_path))) {
        warn(line, LogChannel::Game);
    }
}

void Game::processPendingSave() {
    if (!_pendingSave) return;
    R_PROFILE_ZONE("Game::processPendingSave");
    auto request = std::move(*_pendingSave);
    _pendingSave.reset();
    // The saves folder is made before its room is measured. A save without
    // room is refused before the load screen comes up.
    std::error_code ec;
    std::filesystem::create_directories(savedGamesDirectory(_path), ec);
    if (!hasRoomForSave()) {
        finalizeSaveRequest(request, {SaveStatus::NotAllowed, SaveEligibilityReason::NotEnoughSpace,
                                      SaveSlotPublishError::None, "Not enough free space to write the save"});
        tellQuickSaveFailure();
        return;
    }
    const bool menuUp = _screen == Screen::InGameMenu;
    showSaveLoadingScreen();
    runSave(request, _services.resource.director.committedSaveWorkingState());
    // The full bar is shown before the load screen goes.
    _loadScreenProgress = kSaveProgressDone;
    presentLoadFrame();
    closeSaveLoadingScreen();
    resumeAfterSave(menuUp);
    tellQuickSaveFailure();
}

// The save screen tells of its own saves. A quick save is made in play, which
// waits while the message shows.
void Game::tellQuickSaveFailure() {
    if (_lastSaveResult && _lastSaveResult->kind == SaveKind::Quick && !_lastSaveResult->durable) {
        showScriptMessageBox(detail::saveFailureMessage(*_lastSaveResult));
    }
}

// The autosave of entering a module is tried whatever the room, so a full disk
// shows as a write that failed.
void Game::keepAutoSaveFailure(SaveResult result) {
    if (result.status == SaveStatus::PublicationFailure && !hasRoomForSave()) {
        result.reason = SaveEligibilityReason::NotEnoughSpace;
    }
    _autoSaveFailure = _services.resource.strings.getText(kStrRefAutosave) + "\n\n" + detail::saveFailureMessage(result);
}

// The player asked for no save and may be anywhere when one fails: the message
// waits for play to have the screen, with nothing else on it to answer, and for
// an autosave a script has asked for since, which may make it good. A screen
// that takes the box away unread leaves the message to be shown again.
void Game::tellAutoSaveFailure() {
    if (_autoSaveFailure.empty() || _scriptAutoSavePending || !playTakesKeys() || _dialogUnderWay ||
        isModuleTransitionScheduled() || _fadeArrival || _gameOver || _movie || _credits || topShownPopup()) {
        return;
    }
    showScriptMessageBox(_autoSaveFailure, "", [this]() { _autoSaveFailure.clear(); });
    if (!topShownPopup()) {
        // A box that would not load is not tried again every frame.
        _autoSaveFailure.clear();
    }
}

// The save's estimated size must fit in the free space: one written over goes
// only once the new one is whole. Free space that cannot be measured refuses
// nothing.
bool Game::hasRoomForSave() const {
    const auto freeSpace = savedGamesFreeSpace(_path);
    return !freeSpace || _estimatedSaveSize <= *freeSpace;
}

void Game::runSave(const SaveRequest &request, std::shared_ptr<const resource::SaveWorkingState> committed) {
    _atStableSavePoint = true;
    info("Save request #" + std::to_string(request.requestId) +
             " executing at stable frame: slot=" + std::to_string(request.slot) +
             " name=\"" + request.displayName + "\"",
         LogChannel::Game);
    SaveResult result;
    try {
        result = executeSave(request, std::move(committed));
    } catch (const std::exception &e) {
        result.status = SaveStatus::InternalExecutionFailure;
        result.message =
            std::string("Unexpected save execution exception: ") + e.what();
    } catch (...) {
        result.status = SaveStatus::InternalExecutionFailure;
        result.message = "Unknown save execution exception";
    }
    _atStableSavePoint = false;
    // The time the save took is not the world's.
    _timingDiscontinuity = true;
    finalizeSaveRequest(request, std::move(result));
}

// The module's load screen is shown at once, its picture alone, and its bar
// moves as the save is written. The screen underneath stays as it was: the
// save's frames draw the picture alone.
void Game::showSaveLoadingScreen() {
    // The save shows the module's next hint, and so saves its turns past it:
    // a story hint once the game in progress holds the module's state, from
    // an earlier visit or an earlier save of this one, else a gameplay hint.
    const auto committed = _services.resource.director.committedSaveWorkingState();
    const bool stored = committed &&
                        (committed->contains(resource::ResourceId(_module->name(), resource::ResType::Rsv)) ||
                         committed->contains(resource::ResourceId(_module->name(), resource::ResType::Sav)));
    showNextLoadScreenHint(_module->name(), stored);
    readyLoadingPicture(_module->name());
    _loadScreenSaving = true;
    _loadPictureUp = true;
    // Every sound is paused; the rest of the update gives the screen its own
    // sound mode again.
    applySoundMode();
    presentLoadFrame();
}

// The load screen goes as a load's does, and the frames draw the screen
// underneath again.
void Game::closeSaveLoadingScreen() {
    clearLoadingScreen();
    _loadPictureUp = false;
    _loadScreenSaving = false;
}

void Game::resumeAfterSave(bool menuUp) {
    // The party's arrival, still to come, fades the area in and starts its
    // sounds itself.
    if (_fadeArrival) {
        return;
    }
    const bool fadeTaken = _globalFade.dialogPending() || _globalFade.heldForDialog() ||
                           _globalFade.fading() || _globalFade.obscuring();
    if (!menuUp && !fadeTaken) {
        _globalFade.request(GlobalFade::Direction::In, kSaveFadeWait, kSaveFadeLength);
    }
    openDialogGate();
    handAudioToArea();
}

void Game::finalizeSaveRequest(const SaveRequest &request, SaveResult result) {
    result.requestId = request.requestId;
    result.kind = request.kind;
    result.slot = request.slot;
    result.displayName = request.displayName;
    _lastSaveResult = std::move(result);

    auto summary = "Save request #" + std::to_string(request.requestId) +
                   " terminal: status=" + saveStatusName(_lastSaveResult->status) +
                   " slot=" + std::to_string(request.slot) +
                   " name=\"" + request.displayName + "\" message=" +
                   _lastSaveResult->message;
    if (_lastSaveResult->durable) {
        info(summary, LogChannel::Game);
    } else {
        warn(summary, LogChannel::Game);
    }
    // Only a later autosave makes a failed one good: any other save leaves the
    // autosave as old as it was.
    if (request.kind == SaveKind::Auto) {
        if (_lastSaveResult->durable) {
            _autoSaveFailure.clear();
        } else if (_lastSaveResult->status != SaveStatus::Cancelled) {
            keepAutoSaveFailure(*_lastSaveResult);
        }
    }

    if (request.kind == SaveKind::Developer) {
        std::string consoleText = "Save #" + std::to_string(request.requestId);
        if (_lastSaveResult->status == SaveStatus::DurableSuccess) {
            consoleText += " completed";
        } else if (_lastSaveResult->status ==
                   SaveStatus::DurableSuccessCleanupPending) {
            consoleText += " completed with cleanup warning";
        } else if (_lastSaveResult->status == SaveStatus::Cancelled) {
            consoleText += " cancelled";
        } else {
            consoleText += " failed (";
            consoleText += saveStatusName(_lastSaveResult->status);
            consoleText += ")";
        }
        consoleText += ": slot " + std::to_string(request.slot) + " \"" +
                       request.displayName + "\"";
        if (!_lastSaveResult->message.empty()) {
            consoleText += " - " + _lastSaveResult->message;
        }
        try {
            _console.printLine(consoleText);
        } catch (const std::exception &e) {
            warn("Unable to publish developer save result: " + std::string(e.what()), LogChannel::Game);
        }
    }
    if (_saveLoad) {
        _saveLoad->saveEnded(*_lastSaveResult);
    }
    if (_saveSeams.terminalResult) {
        try {
            _saveSeams.terminalResult(request, *_lastSaveResult);
        } catch (const std::exception &e) {
            warn("Save terminal observer failed: " + std::string(e.what()), LogChannel::Game);
        }
    }
}

SaveMetadataInput Game::buildSaveMetadata(const SaveRequest &request) const {
    SaveMetadataInput metadata;
    metadata.displayName = request.displayName;
    metadata.saveNumber = _saveNumber;
    metadata.timestamp = _saveSeams.timestamp
                             ? _saveSeams.timestamp()
                             : currentFileTime();
    metadata.cheatUsed = _cheatUsed ? 1 : 0;
    // The loading screen's hints are saved where their turns stand.
    _loadScreenHints.saveTurns(metadata.gameplayHint, metadata.storyHint, metadata.storyHints);

    // The content starts as the description the game was loaded with has it.
    auto shadow = _saveResourceShadows.find({SaveResourceKind::Nfo, {}});
    if (shadow) {
        const auto &nfo = shadow->record();
        metadata.liveContent = static_cast<uint8_t>(nfo.getUint("LIVECONTENT"));
        for (size_t i = 0; i < metadata.liveContentNames.size(); ++i) {
            metadata.liveContentNames[i] = nfo.getString(
                "LIVE" + std::to_string(i + 1));
        }
    }

    // A save shows the party as it stands: each member's portrait for its
    // good/evil, and none in a place no member holds. A portrait ID that
    // names no row gives the creature's own portrait resref.
    auto livePortrait = [](const std::shared_ptr<Creature> &creature) {
        return creature ? creature->portraitResRefForGoodEvil() : std::string();
    };
    for (size_t i = 0; i < metadata.portraits.size(); ++i) {
        auto creature = i < _party.members().size()
                            ? _party.members()[i].creature
                            : nullptr;
        if (!creature && i == 0) creature = _party.actualPlayer();
        auto portrait = livePortrait(creature);
        if (!portrait.empty()) metadata.portraits[i] = std::move(portrait);
    }
    return metadata;
}

// A save goes to the folder chosen in the list, if one was. Otherwise it goes
// to the folder its slot names: "Game" and the slot less one for a manual
// save, else the quick save's or the autosave's name. When that folder does
// not exist, the newest whole save of the slot in a folder of another name is
// written over, but not by a new save made in the save screen: it was asked to
// replace none. The name typed is kept in savenfo.res.
resource::SaveSlotDescriptor Game::saveTarget(const SaveRequest &request) const {
    std::ostringstream prefix;
    prefix << std::setw(6) << std::setfill('0') << request.slot;
    auto suffix = request.slot >= 2
                      ? "Game" + std::to_string(request.slot - 1)
                      : request.displayName;
    auto directory = savedGamesDirectory(_path) / (prefix.str() + " - " + suffix);
    std::error_code ec;
    if (request.directory) {
        directory = *request.directory;
    } else if (request.kind != SaveKind::Manual && !std::filesystem::is_directory(directory, ec)) {
        if (auto existing = savedGameDirectoryOfSlot(_path, request.slot)) {
            directory = *existing;
        }
    }
    return {directory, directory / "SAVEGAME.sav"};
}

std::map<std::string, ByteBuffer> Game::currentLooseSavePassthrough() const {
    std::map<std::string, ByteBuffer> result;
    auto source = _services.resource.director.saveSlotDescriptor();
    if (!source || !std::filesystem::is_directory(source->directory)) {
        return result;
    }
    for (const auto &entry : std::filesystem::directory_iterator(source->directory)) {
        auto status = entry.symlink_status();
        if (std::filesystem::is_symlink(status) ||
            !std::filesystem::is_regular_file(status)) {
            continue;
        }
        auto name = entry.path().filename().string();
        if (!isSafePathComponent(name) || isManagedLooseFile(name)) {
            continue;
        }
        result.emplace(name, readLooseFile(entry.path()));
    }
    return result;
}

// The autosave written on the way into a module is not refused for the
// transition under way, and names that module itself; a save of a module left
// out of saved games names it with no state of its own.
SaveResult Game::executeSave(const SaveRequest &request, std::shared_ptr<const resource::SaveWorkingState> committed) {
    const bool enteringModule = request.templateWorld && request.templateWorld->enteringModule;
    auto reason = saveEligibility(true, enteringModule);
    if (reason != SaveEligibilityReason::None) {
        return {SaveStatus::NotAllowed, reason, SaveSlotPublishError::None,
                "Save execution did not reach an eligible stable point"};
    }
    if (!committed) {
        return {SaveStatus::SerializationFailure,
                SaveEligibilityReason::ReconstructionIncomplete,
                SaveSlotPublishError::None,
                "The playable session has no committed save working state"};
    }

    // A module left out of saved games stores nothing of itself: a load
    // builds it afresh and starts the party at its entry.
    auto templateWorld = request.templateWorld;
    if (!templateWorld && !_services.resource.director.moduleSaveRules(_module->name()).includeInSave) {
        const auto &area = *_module->area();
        TemplateWorldSave world;
        world.moduleName = _module->requestedName();
        world.areaName = area.name();
        world.areaDisplayName = area.localizedName();
        world.pauseDay = worldTimeDay();
        world.pauseTime = worldTimeOfDay();
        templateWorld = std::move(world);
    }
    return publishSave(request, std::move(committed), std::move(templateWorld));
}

SaveResult Game::publishSave(
    const SaveRequest &request,
    std::shared_ptr<const resource::SaveWorkingState> workingState,
    std::optional<TemplateWorldSave> templateWorld) {
    const bool enteringModule = templateWorld && templateWorld->enteringModule;
    _saveInProgress = true;
    struct Guard {
        bool &value;
        ~Guard() { value = false; }
    } guard {_saveInProgress};

    const int share = enteringModule ? kModuleEntrySaveLoadShare : kSaveLoadShare;
    auto progress = [this, share](int hundredths) {
        loadProgress(share * hundredths / 100);
    };

    std::optional<ByteBuffer> screenshot;
    if (request.captureScreenshot && _saveSeams.captureScreenshot) {
        try {
            screenshot = _saveSeams.captureScreenshot();
        } catch (const std::exception &e) {
            warn("Save screenshot capture failed: " + std::string(e.what()), LogChannel::Game);
        }
    }

    SaveSlotPackageInput package;
    if (!templateWorld) {
        auto moduleResult = _saveSeams.captureModule
                                ? _saveSeams.captureModule(*this, _module->name())
                                : ModuleSnapshotBuilder(*this, _module->name()).build();
        if (!moduleResult) {
            return {SaveStatus::SnapshotFailure, SaveEligibilityReason::None,
                    SaveSlotPublishError::None, moduleResult.message};
        }
        package.currentModule = std::move(*moduleResult.snapshot);
    }
    progress(kSaveProgressModule);
    info("Save request #" + std::to_string(request.requestId) +
             " E3d complete; serializing save-wide state",
         LogChannel::Game);
    // The time played since the last save, load or new game counts to the
    // nearest second.
    static constexpr double kHalfSecond = 0.5;
    if (_playedTimeFraction >= kHalfSecond) {
        auto state = _party.persistedState();
        ++state.playedSeconds;
        _party.setPersistedState(std::move(state));
    }
    _playedTimeFraction = 0.0;
    auto recordBuilt = [&progress](SaveWideRecord record) {
        switch (record) {
        case SaveWideRecord::PartyTable:
            progress(kSaveProgressPartyTable);
            break;
        case SaveWideRecord::Globals:
            progress(kSaveProgressGlobals);
            break;
        case SaveWideRecord::Nfo:
            progress(kSaveProgressNfo);
            break;
        }
    };
    auto metadata = buildSaveMetadata(request);
    metadata.templateWorld = std::move(templateWorld);
    auto wideResult = _saveSeams.captureSaveWide
                          ? _saveSeams.captureSaveWide(*this, metadata)
                          : SaveWideSnapshotBuilder(*this, metadata, recordBuilt).build();
    if (!wideResult) {
        return {SaveStatus::SerializationFailure, SaveEligibilityReason::None,
                SaveSlotPublishError::None, wideResult.message};
    }
    info("Save request #" + std::to_string(request.requestId) +
             " E3e complete; preparing durable publication",
         LogChannel::Game);

    package.committedWorkingState = workingState;
    package.parsedWorkingState = _parsedWorkingState;
    package.saveWide = std::move(*wideResult.snapshot);
    package.target = saveTarget(request);
    package.screenshot = std::move(screenshot);
    try {
        package.loosePassthrough = currentLooseSavePassthrough();
        std::filesystem::create_directories(package.target.directory.parent_path());
    } catch (const std::exception &e) {
        return {SaveStatus::SerializationFailure, SaveEligibilityReason::None,
                SaveSlotPublishError::None, e.what()};
    }

    progress(kSaveProgressArchive);
    package.onRecordWritten = [this, share](size_t index, size_t count) {
        const float written = static_cast<float>(index) / static_cast<float>(count);
        loadProgress(share * kSaveProgressArchive / 100 +
                     static_cast<int>(static_cast<float>(share * kSaveProgressRecordSpan / 100) * written));
    };
    package.onStep = [this]() { loadYield(); };
    auto published = _saveSeams.publish
                         ? _saveSeams.publish(std::move(package))
                         : SaveSlotPublisher().publish(std::move(package));
    if (!published) {
        return {SaveStatus::PublicationFailure, SaveEligibilityReason::None,
                published.error, published.message, published.publishedSlot,
                published.durable, published.cleanupPending};
    }

    _parsedWorkingState = enteringModule ? std::move(workingState) : published.committedWorkingState;

    // An autosave written on the way into a module leaves the session on the
    // working state the transition goes on to adopt, and fills its share of
    // the bar here; the end of any other save is shown as the save is
    // finished.
    if (enteringModule) {
        progress(kSaveProgressDone);
    } else {
        info("Save request #" + std::to_string(request.requestId) +
                 " E3f complete; adopting detached committed state",
             LogChannel::Game);
        _services.resource.director.adoptPublishedSave(
            *published.publishedSlot, published.committedWorkingState);
        info("Save request #" + std::to_string(request.requestId) + " adopted", LogChannel::Game);
    }
    _saveNames = _services.resource.director.saveNames();
    _secondsSinceSave = 0.0;

    SaveResult result;
    result.status = published.cleanupPending
                        ? SaveStatus::DurableSuccessCleanupPending
                        : SaveStatus::DurableSuccess;
    result.publicationError = published.error;
    result.message = published.message;
    result.publishedSlot = published.publishedSlot;
    result.durable = true;
    result.cleanupPending = published.cleanupPending;
    return result;
}

// Entering a module can discard the saved state of a group of modules, each
// of which is then built afresh when next entered.
std::set<std::string> Game::modulesDiscardedOnEntering(const std::string &destination) {
    std::set<std::string> discarded;
    auto &director = _services.resource.director;
    if (auto group = director.moduleSaveRules(destination).deleteSaveGroupOnEnter) {
        for (auto &module : director.saveGroupModules(*group)) {
            discarded.insert(std::move(module));
        }
    }
    return discarded;
}

std::shared_ptr<const resource::SaveWorkingState>
Game::prepareCurrentModuleWorkingState(const std::string &destination) {
    auto committed = _services.resource.director.committedSaveWorkingState();
    if (!committed || !_module) {
        error("Module transition has no committed save working state", LogChannel::Loading);
        return nullptr;
    }
    auto &director = _services.resource.director;
    try {
        auto candidate = resource::SaveWorkingStateCandidate::fromCommitted(
            std::move(committed));

        const auto discarded = modulesDiscardedOnEntering(destination);

        // A module left out of saved games, or one the destination discards,
        // is not stored as it is left, so entering it again builds it afresh.
        if (director.moduleSaveRules(_module->name()).includeInSave &&
            discarded.count(boost::to_lower_copy(_module->name())) == 0) {
            auto captured = _saveSeams.captureModule
                                ? _saveSeams.captureModule(*this, _module->name())
                                : ModuleSnapshotBuilder(*this, _module->name()).build();
            if (!captured) {
                error("Unable to snapshot source module for transition: " + captured.message, LogChannel::Loading);
                return nullptr;
            }
            candidate.replaceModule(
                captured.snapshot->target,
                captured.snapshot->archiveBytes,
                resource::ResourceId(
                    captured.snapshot->target.resRef, resource::ResType::Rsv));
        }

        // Every bound NPC/PUP record is refreshed as the creature stands when
        // the module is left. Keep those detached snapshots in the same
        // candidate as the source module: a rejected transition changes
        // neither, while a committed transition adopts both together.
        const size_t npcCount = isTSL() ? Party::kK2NpcCount
                                        : Party::kK1NpcCount;
        for (size_t npc = 0; npc < npcCount; ++npc) {
            auto creature = _party.rosterCreature(
                {RosterKind::Npc, static_cast<int>(npc)});
            if (!creature) continue;
            candidate.put(
                {"availnpc" + std::to_string(npc), resource::ResType::Utc},
                SaveWideSnapshotBuilder::availableNpcRecord(*this, *creature));
        }
        if (isTSL()) {
            for (size_t puppet = 0; puppet < Party::kMaxPuppetCount; ++puppet) {
                auto creature = _party.rosterCreature(
                    {RosterKind::Puppet, static_cast<int>(puppet)});
                if (!creature) continue;
                candidate.put(
                    {"availpup" + std::to_string(puppet), resource::ResType::Utc},
                    SaveWideSnapshotBuilder::availableNpcRecord(*this, *creature));
            }
        }

        for (const auto &module : discarded) {
            candidate.erase({module, resource::ResType::Sav});
            candidate.erase({module, resource::ResType::Rsv});
        }

        auto validation = candidate.validate();
        if (!validation) {
            error("Unable to validate transition working state: " +
                      validation.errors.front(),
                  LogChannel::Loading);
            return nullptr;
        }
        return candidate.freeze();
    } catch (const std::exception &e) {
        error("Unable to prepare transition working state: " + std::string(e.what()), LogChannel::Loading);
        return nullptr;
    }
}

void Game::updateScriptAutoSave() {
    // One asked for with a module change, or as a module is left or entered,
    // waits until the party has arrived, the enter scripts have run and any
    // movie they play is over. It waits for a turret's fight and a conversation
    // to end too, which a save does not take up again, and for the workbench
    // to close, as an item being upgraded is nowhere a save would find it.
    if (!_scriptAutoSavePending || _pendingSave || isModuleTransitionScheduled() || _fadeArrival || _turret.isActive() ||
        isConversationActive() || _stationReturnScreens.count(Screen::UpgradeSelection) > 0 ||
        saveEligibility() != SaveEligibilityReason::None) {
        return;
    }
    _scriptAutoSavePending = false;
    if (isTSL()) {
        bool standing = false;
        for (int i = 0; i < std::min(_party.getSize(), kScriptAutoSaveMembers) && !standing; ++i) {
            // A vacant place in the party counts as no one.
            auto member = _party.getMember(i);
            standing = member && member->currentHitPoints() > kScriptAutoSaveHitPoints;
        }
        if (!standing) {
            return;
        }
    }
    // The autosave is dropped without room for it; room that cannot be
    // measured counts as none.
    const auto freeSpace = savedGamesFreeSpace(_path);
    if (freeSpace.value_or(0) / kSaveSpaceBlockSize < kSaveWriteSpaceBlocks) {
        SaveRequest request {SaveKind::Auto, kAutoSaveSlot, kAutoSaveName, true};
        request.requestId = _nextSaveRequestId++;
        finalizeSaveRequest(request, {SaveStatus::NotAllowed,
                                      freeSpace ? SaveEligibilityReason::NotEnoughSpace : SaveEligibilityReason::None,
                                      SaveSlotPublishError::None,
                                      freeSpace ? "Not enough free space to write the save" : "The free space cannot be measured"});
        return;
    }
    requestAutoSave();
}

void Game::quickLoad() {
    for (const auto &save : savedGames()) {
        if (save.slot == kQuickSaveSlot) {
            loadChosenGame(save.descriptor);
            return;
        }
    }
}

void Game::advancePlayedTime(float dt) {
    if (dt <= 0.0f) return;
    _secondsSinceSave += dt;
    _playedTimeFraction += dt;
    auto whole = static_cast<uint32_t>(std::floor(_playedTimeFraction));
    if (whole == 0) return;
    _playedTimeFraction -= whole;
    auto state = _party.persistedState();
    state.playedSeconds += whole;
    _party.setPersistedState(std::move(state));
}

bool Game::autosavesOnEntering(const std::string &module) {
    const bool due = _secondsSinceSave >= kAutosaveIntervalSeconds;
    switch (_services.resource.director.moduleSaveRules(module).autosaveOnEnter) {
    case resource::ModuleAutosave::Always:
        return true;
    case resource::ModuleAutosave::WhenEnabledAndDue:
        return due && autoSave();
    case resource::ModuleAutosave::WhenDue:
        return due;
    case resource::ModuleAutosave::Never:
        return false;
    }
    return false;
}

// The autosave names the module entered and its area, shows its load screen,
// and keeps how the party arrives: the start waypoint, the movies of the
// transition and the world time.
void Game::writeEntryAutosave(
    const PreparedDestinationModule &destination,
    const std::string &entry,
    std::shared_ptr<const resource::SaveWorkingState> workingState) {
    auto ifo = resource::generated::parseIFO(*destination.ifo);
    TemplateWorldSave world;
    world.enteringModule = true;
    // The save is made under the name the module was asked for.
    world.moduleName = destination.requestedName;
    world.areaName = ifo.Mod_Entry_Area;
    // The module save table names the module entered; a module without a name
    // there has none.
    const auto areaName = _services.resource.director.moduleSaveRules(destination.name).areaName;
    world.areaDisplayName = areaName ? _services.resource.strings.getText(*areaName) : std::string();
    world.startWaypoint = entry.empty() ? "*" : entry;
    // Recorded for the autosave's own load; this transition's loading screen
    // keeps the music it already had.
    world.loadMusic = loadMusicForModule(destination.name);
    world.loadScreen = _loadScreen ? _loadScreen->moduleImage(destination.name) : "";
    for (size_t i = 0; i < std::min(_moduleTransitionMovies.size(), world.movies.size()); ++i) {
        world.movies[i] = _moduleTransitionMovies[i];
    }
    const uint32_t time = worldTimeOfDay();
    world.year = worldTimeYear();
    world.month = worldTimeMonth();
    world.day = worldTimeDayOfMonth();
    world.hour = worldTimeHour();
    world.minute = worldTimeMinute();
    world.second = worldTimeSecond();
    world.millisecond = worldTimeMillisecondOfSecond();
    world.pauseDay = worldTimeDay();
    world.pauseTime = time;

    SaveRequest request {SaveKind::Auto, kAutoSaveSlot, kAutoSaveName, false};
    request.requestId = _nextSaveRequestId++;
    request.templateWorld = std::move(world);
    info("Autosave on entering '" + destination.name + "'", LogChannel::Game);
    // The load took a hint as it began. The autosave takes the next, by whether
    // the module was visited before, saves the turns past it, and the load goes
    // on showing it. The transition goes on after a failed autosave, which is
    // told of on arrival. The loading screen says it saves while the autosave is
    // written, and its music plays on.
    showNextLoadScreenHint(destination.name, restoresSavedWorld(destination.context));
    _loadScreenSaving = true;
    runSave(request, std::move(workingState));
    _loadScreenSaving = false;
}

} // namespace game
} // namespace reone
