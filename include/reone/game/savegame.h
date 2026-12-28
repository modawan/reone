/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "reone/graphics/types.h"

#include "modulesnapshot.h"
#include "saveslotpublisher.h"
#include "savewidesnapshot.h"

namespace reone {
namespace game {

class Game;

enum class SaveKind {
    Manual,
    Quick,
    Auto,
    Developer,
};

enum class SaveEligibilityReason {
    None,
    NoPlayableSession,
    ReconstructionIncomplete,
    NoModule,
    NoArea,
    NoPlayer,
    TransitionInProgress,
    SaveInProgress,
    NotStableExecutionPoint,
    InvalidSlot,
    NotEnoughSpace,
    /** A conversation waits for its first line, which the save would not keep. */
    ConversationWaiting,
};

enum class SaveStatus {
    Accepted,
    Busy,
    NotAllowed,
    SnapshotFailure,
    SerializationFailure,
    PublicationFailure,
    DurableSuccess,
    DurableSuccessCleanupPending,
    Cancelled,
    InternalExecutionFailure,
};

struct SaveRequest {
    SaveKind kind {SaveKind::Manual};
    uint32_t slot {0};
    std::string displayName;
    bool captureScreenshot {true};
    uint64_t requestId {0};
    /** Set for the autosave written on the way into a module, which stores no new state of it. */
    std::optional<TemplateWorldSave> templateWorld;
    /** The folder of the save written over, which the save replaces; none for the slot's own (Game::saveTarget). */
    std::optional<std::filesystem::path> directory;
};

struct SaveResult {
    SaveStatus status {SaveStatus::NotAllowed};
    SaveEligibilityReason reason {SaveEligibilityReason::None};
    SaveSlotPublishError publicationError {SaveSlotPublishError::None};
    std::string message;
    std::optional<resource::SaveSlotDescriptor> publishedSlot;
    bool durable {false};
    bool cleanupPending {false};
    uint64_t requestId {0};
    SaveKind kind {SaveKind::Manual};
    uint32_t slot {0};
    std::string displayName;
};

/** Narrow synchronous seams for deterministic orchestration tests. */
struct SaveOrchestrationSeams {
    std::function<ModuleSnapshotResult(const Game &, const std::string &)>
        captureModule;
    std::function<SaveWideSnapshotResult(const Game &, SaveMetadataInput)>
        captureSaveWide;
    std::function<SaveSlotPublishResult(SaveSlotPackageInput)> publish;
    std::function<std::optional<ByteBuffer>()> captureScreenshot;
    std::function<uint64_t()> timestamp;
    /** Test/diagnostic observer called once for each accepted request. */
    std::function<void(const SaveRequest &, const SaveResult &)> terminalResult;
};

/** The current local time as a save timestamp. */
uint64_t currentFileTime();

/** A calendar date and time of day: month 1 to 12, day of the month from 1. */
struct SaveTime {
    int year {0};
    int month {0};
    int day {0};
    int hour {0};
    int minute {0};
    int second {0};
};

/** The calendar time of a save timestamp, which holds local time, for any timestamp. */
SaveTime saveTime(uint64_t timestamp);

/** Center-crop and nearest-resample a bottom-left-origin image to Screen.tga. */
ByteBuffer encodeSaveScreenshot(
    uint32_t width,
    uint32_t height,
    graphics::PixelFormat format,
    const ByteBuffer &pixels);

} // namespace game
} // namespace reone
