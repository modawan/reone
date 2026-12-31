/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "modulesnapshot.h"
#include "savewidesnapshot.h"
#include "reone/resource/saveworkingstate.h"

namespace reone {
namespace game {

enum class SaveSlotPublishError {
    None,
    InvalidInput,
    Busy,
    CompositionFailure,
    PackagingFailure,
    CandidateWriteFailure,
    CandidateValidationFailure,
    TransactionFailure,
    PublishedValidationFailure,
    CleanupFailure,
    RecoveryFailure,
};

/** Stable seams used by failure-injection tests and diagnostic harnesses. */
enum class SaveSlotPublishCheckpoint {
    AfterOuterPackaging,
    DuringCandidateWrite,
    BeforeCandidateValidation,
    AfterCandidateValidation,
    AfterTargetBackup,
    AfterTargetPublish,
    CorruptPublishedTarget,
    BeforeBackupCleanup,
};

using SaveSlotFailureInjector =
    std::function<bool(SaveSlotPublishCheckpoint checkpoint)>;

struct SaveSlotManifestEntry {
    std::string filename;
    uintmax_t size {0};
    std::string digest;
};

struct SaveSlotManifest {
    std::vector<SaveSlotManifestEntry> files;
    size_t outerResourceCount {0};
    size_t nestedModuleCount {0};
    resource::ResourceId activeModule;
    resource::GameID gameId {resource::GameID::KotOR};
    bool screenshotPresent {false};
};

struct SaveSlotPackageInput {
    std::shared_ptr<const resource::SaveWorkingState> committedWorkingState;
    /**
     * A state whose saved modules have all been parsed, if there is one. A
     * module the committed state holds the same entry of is not parsed again;
     * its bytes are compared as any other's are.
     */
    std::shared_ptr<const resource::SaveWorkingState> parsedWorkingState;
    /**
     * The current module's state. None for a save that holds no state for
     * the module it names, whose metadata carries AUTOSAVEPARAMS instead: an
     * autosave on the way into a module finds the module left among the
     * committed ones.
     */
    std::optional<SavedModuleSnapshot> currentModule;
    SaveWideSnapshot saveWide;
    resource::SaveSlotDescriptor target;
    std::optional<ByteBuffer> screenshot;

    /**
     * Explicit, already-discovered loose files which are safe to retain.
     * E3f never discovers or copies loose files from either source or target.
     */
    std::map<std::string, ByteBuffer> loosePassthrough;

    /** Told as each record of the save's archive is written: its place from 0, and how many there are. */
    std::function<void(size_t, size_t)> onRecordWritten;

    /**
     * Told between the steps of checking the save's files, a saved module at a
     * time, before the save takes its place, and once more after it has, ahead
     * of the last check. Nothing is told from that check on, so whatever is
     * done here cannot come between it and the end of the save. It must not
     * throw: the save is in the middle of being put in place.
     */
    std::function<void()> onStep;

    SaveSlotFailureInjector failureInjector;

    /** Test-only crash simulation: leave a valid marker and sibling artifacts. */
    bool leaveRecoveryStateOnInjectedFailure {false};
};

struct SaveSlotPublishResult {
    SaveSlotPublishError error {SaveSlotPublishError::None};
    std::string message;
    std::optional<resource::SaveSlotDescriptor> publishedSlot;
    std::shared_ptr<const resource::SaveWorkingState> committedWorkingState;
    SaveSlotManifest manifest;
    bool durable {false};
    bool cleanupPending {false};

    explicit operator bool() const {
        return durable && static_cast<bool>(committedWorkingState);
    }
};

/**
 * Synchronous durable save-slot publisher.
 *
 * Snapshot capture, packaging, validation, publication, and runtime adoption
 * remain separate operations. This class mutates slot files only; it never
 * mutates Game, a runtime session, or the caller's committed state.
 *
 * A candidate's files are read back, compared with what was prepared and
 * parsed, but for the saved modules known to have been parsed before. Once
 * they have taken the target's place they are read again and compared with the
 * same bytes, and the state returned is made of the bytes compared. A save
 * that differs is taken out again and the one it replaced put back.
 *
 * Another process can still change the files after they are read: nothing
 * locks them. File streams are flushed and closed before validation. The
 * current portable stream abstraction does not claim a physical-device cache
 * flush, so what a power failure leaves is not known.
 */
class SaveSlotPublisher {
public:
    SaveSlotPublishResult publish(SaveSlotPackageInput input) const noexcept;

    /**
     * Recover one interrupted transaction identified by the target slot.
     *
     * A save that never took the slot's place is discarded and the old save
     * put back. One that did is kept if it passes the check, and otherwise
     * removed for the old one; but where it had been finished, both are left
     * where they are. The old save is never checked: it is the player's,
     * whatever made it. A save being written that is all there is of a slot is
     * left where it is. The result has no error once the slot is settled, and
     * the slot's state where its save passes the check.
     *
     * What cannot be read now is not judged: the slot and its marker stay as
     * they are, and another call may settle them. A marker that was read and
     * is damaged is set aside, and the slot's folders are left.
     */
    SaveSlotPublishResult recover(
        const resource::SaveSlotDescriptor &target) const noexcept;

    /** Whether a save of the target slot was left unfinished, or that cannot be told. */
    bool interrupted(const resource::SaveSlotDescriptor &target) const noexcept;

    /**
     * Recovers every unfinished save of the saves folder \p savesDirectory,
     * and tells what was done and what was kept, a line each. For the start
     * of the game, before saves are listed: one game at a time is taken to
     * use a saves folder. Folders that no marker tells of are kept.
     */
    std::vector<std::string> recoverPending(
        const std::filesystem::path &savesDirectory) const noexcept;
};

} // namespace game
} // namespace reone
