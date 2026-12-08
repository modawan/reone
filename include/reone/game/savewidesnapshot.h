/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

#include "reone/resource/id.h"
#include "reone/resource/parser/gff/nfo.h"
#include "reone/resource/types.h"
#include "reone/system/types.h"

namespace reone {
namespace resource {
class Gff;
class SaveWorkingStateCandidate;
}
namespace game {

class Game;
class Creature;

/** The movies of the transition an autosave of entering a module keeps. */
constexpr size_t kAutosaveMovieCount = 6;

/** TSL's party table keeps its forfeit state in this list's last entry. */
constexpr char kPartySideDeckList[] = "PT_PAZSIDELIST";
/**
 * TSL's party table keeps its map and regeneration switches and its pending
 * status reports in this list's last entry.
 */
constexpr char kPartyCostMultiplierList[] = "PT_COST_MULT_LIS";

/**
 * The last entry of the list \p list of TSL's party table, which also holds
 * the fields the table writes after that list. None for an empty or missing
 * list.
 */
std::shared_ptr<resource::Gff> partyListTail(const resource::Gff &partyTable, const std::string &list);

/**
 * A save that holds no state for the module it names, so loading it builds
 * that module from its installed templates, or restores the state the game
 * had already kept of it. It records where the party stands in that module
 * and the world time to resume at.
 */
struct TemplateWorldSave {
    std::string moduleName;
    std::string areaName;
    std::string areaDisplayName;
    /** The waypoint the party starts at, or "*" for the module's entry point. */
    std::string startWaypoint {"*"};
    std::string loadMusic;
    uint32_t pauseDay {0};
    uint32_t pauseTime {0};
    /**
     * The autosave written on the way into the module: loading it enters the
     * module as the transition would have.
     */
    bool enteringModule {false};
    /** The module's load screen, shown for an autosave of entering it in the list. */
    std::string loadScreen;
    /** The movies of the transition, as many as the save keeps. */
    std::array<std::string, kAutosaveMovieCount> movies {};
    /** The world's calendar time as the module is entered. */
    uint32_t year {0};
    uint32_t month {0};
    uint32_t day {0};
    uint32_t hour {0};
    uint32_t minute {0};
    uint32_t second {0};
    uint32_t millisecond {0};
};

struct SaveMetadataInput {
    std::string displayName;
    uint8_t cheatUsed {0};
    uint8_t gameplayHint {0};
    uint8_t storyHint {0};
    std::array<uint8_t, resource::NFO::kSavedStoryHints> storyHints {};
    std::array<std::string, 6> liveContentNames {};
    uint8_t liveContent {0};
    std::array<std::string, 3> portraits {};
    uint64_t timestamp {0};
    uint32_t saveNumber {0};
    /** Set for a save that holds no state for the module it names. */
    std::optional<TemplateWorldSave> templateWorld;
};

enum class SaveWideSnapshotError {
    None,
    NoPlayableModule,
    InvalidRuntimeGraph,
    UnsupportedLiveState,
    EncodingFailure,
    ValidationFailure,
};

using SaveResourcePayloads = std::map<resource::ResourceId, ByteBuffer>;
using SaveResourceGffs =
    std::map<resource::ResourceId, std::shared_ptr<const resource::Gff>>;

struct SaveWideSnapshot {
    resource::GameID gameId {resource::GameID::KotOR};
    SaveResourcePayloads outerWorkingResources;
    SaveResourcePayloads looseSlotResources;
    SaveResourceGffs semanticResources;
    std::set<resource::ResourceId> managedOuterResources;
    std::string moduleName;
    std::string areaName;

    void applyTo(resource::SaveWorkingStateCandidate &candidate) const;
};

struct SaveWideSnapshotResult {
    SaveWideSnapshotError error {SaveWideSnapshotError::None};
    std::string message;
    std::optional<SaveWideSnapshot> snapshot;

    explicit operator bool() const { return snapshot.has_value(); }
};

/** The save-wide records whose making a save shows on its load bar, in the order they are made. */
enum class SaveWideRecord {
    PartyTable,
    Globals,
    Nfo,
};

/** Pure, synchronous, non-publishing capture of stable save-wide state. */
class SaveWideSnapshotBuilder {
public:
    /**
     * @param onRecordBuilt told as each record of SaveWideRecord is made,
     *        in that order
     */
    SaveWideSnapshotBuilder(const Game &game, SaveMetadataInput metadata, std::function<void(SaveWideRecord)> onRecordBuilt = {}) :
        _game(game),
        _metadata(std::move(metadata)),
        _onRecordBuilt(std::move(onRecordBuilt)) {
    }

    SaveWideSnapshotResult build() const noexcept;

    /**
     * The availnpc record for one roster creature, in the same shape a save
     * writes, so a companion persisted outside a save reads back identically.
     */
    static ByteBuffer availableNpcRecord(
        const Game &game, const Creature &creature);

private:
    const Game &_game;
    SaveMetadataInput _metadata;
    std::function<void(SaveWideRecord)> _onRecordBuilt;

    std::shared_ptr<resource::Gff> buildGlobals() const;
    std::shared_ptr<resource::Gff> buildPartyTable() const;
    std::shared_ptr<resource::Gff> buildInventory() const;
    std::shared_ptr<resource::Gff> buildFactions() const;
    std::shared_ptr<resource::Gff> buildNfo() const;
    /** Put the fields every save description takes from the session into \p result. */
    void putSessionNfoFields(resource::Gff &result) const;
    /** Put a portrait into \p result for each party place that has one, and none for the others. */
    void putPortraits(resource::Gff &result) const;
    /** The description of the autosave written on the way into a module. */
    std::shared_ptr<resource::Gff> buildModuleEntryNfo() const;
    /** The controlled creature as the player list a save without its module's state carries. */
    std::shared_ptr<resource::Gff> buildPlayerInfo() const;
    void validate(const SaveWideSnapshot &snapshot) const;
};

} // namespace game
} // namespace reone
