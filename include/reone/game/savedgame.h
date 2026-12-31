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

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "reone/resource/parser/gff/nfo.h"
#include "reone/resource/saveworkingstate.h"
#include "reone/system/types.h"

namespace reone {

namespace game {

/**
 * A folder found below the saves folder, with what could be read of it. A
 * description that cannot be read leaves every field at its default.
 */
struct SavedGame {
    /** The slot the folder is named for: its name's six leading digits. */
    uint32_t slot {0};
    resource::SaveSlotDescriptor descriptor;
    resource::NFO metadata {};
    std::optional<ByteBuffer> screenshot;
    /** The folder holds SAVEGAME.sav. */
    bool hasArchive {true};
    /** The folder carries a CORRUPT marker; nothing else in it is read. */
    bool corrupt {false};

    /** A save the list can describe: not marked corrupt. */
    bool valid() const { return !corrupt; }
};

/** The name of a save whose description gives none. */
constexpr char kOldSaveGameName[] = "Old Save Game";

/** The name of a save marked corrupt. */
constexpr char kCorruptSaveGameName[] = "Bad";

/** The string saying there are no saved games. */
constexpr int kStrRefNoSavedGames = 42491;

/** New saves are numbered below this. */
constexpr uint32_t kSaveSlotLimit = 1000;

/** A save folder's number has six digits, so no slot is larger. */
constexpr uint32_t kMaxSaveSlot = 999999;

/**
 * Resolve the installation's save root.
 *
 * An installation has this directory under either casing, so it must be discovered
 * rather than spelled. Indexing, deletion and writing all have to agree with
 * ResourceDirector on the one directory a slot lives in: resolving it
 * separately lets the list offer a save the loader cannot mount. Falls back to
 * the canonical name when no directory exists yet, so a first save can create
 * it.
 */
std::filesystem::path savedGamesDirectory(const std::filesystem::path &gamePath);

/**
 * Discover the folders below one installation root that are named for a slot,
 * by six digits that end the name or are followed by a space, one save each,
 * in the order of their names compared in lower case. A folder without
 * SAVEGAME.sav or savenfo.res, or one marked corrupt, is listed with what
 * could be read of it; folders of the same slot are listed apart.
 */
std::vector<SavedGame> discoverSavedGames(const std::filesystem::path &gamePath);

/**
 * The folder a quick save, an autosave or a console save to \p slot goes into
 * when the one its slot and name give is missing: of the folders named for
 * the slot, the one modified last that holds a whole save, or of those
 * modified together the first by name. None when no such folder holds one.
 * Only the slot's own folders are read.
 */
std::optional<std::filesystem::path> savedGameDirectoryOfSlot(const std::filesystem::path &gamePath, uint32_t slot);

/**
 * The player character's name as the slot's archive records it. KotOR's own
 * save metadata names no character: the name is that of the canonical player kept
 * aside while another party member is controlled, and otherwise of the
 * player in the last module's state. Empty when the archive holds neither.
 */
std::string savedGameCharacterName(const SavedGame &save);

/**
 * Checks the player a load rebuilds a save's party from. A save that carries
 * AUTOSAVEPARAMS, or holds no state for the module it names, needs those
 * parameters and a player listed in its pifo.ifo, \p playerInfo; any other
 * takes its player from the module's state. Throws where one is needed and
 * missing.
 */
void validateSavedPlayer(const resource::Gff &saveInfo, const resource::Gff *playerInfo, bool templateWorld);

/** Whether a cheat was used in the game a save comes from: any CHEATUSED in KotOR, its first bit in TSL. */
bool savedWithCheat(const resource::NFO &nfo, bool tsl);

/** Whether the TSL game a save comes from ran with modifications: CHEATUSED's second bit. */
bool savedModded(const resource::NFO &nfo);

/**
 * The slots everything below the saves folder is named for: a folder that
 * cannot be read counts, and so does the hidden one of a save being replaced.
 */
std::set<uint32_t> usedSaveSlots(const std::filesystem::path &gamePath);

/**
 * The slot a new save is written to: the one after the highest used, and never
 * one below 2. When that would reach the limit, the lowest unused slot
 * instead; none when none is left below the limit.
 */
std::optional<uint32_t> nextManualSaveSlot(const std::set<uint32_t> &used);

/** Room for saves is counted in blocks of this many bytes. */
constexpr uint64_t kSaveSpaceBlockSize = 16384;
/** The save screen asks for this many free blocks before saving. */
constexpr uint64_t kSaveScreenSpaceBlocks = 1600;
/** The save screen asks for this many free blocks while the options were never written. */
constexpr uint64_t kSaveScreenSpaceBlocksWithoutOptions = 1602;

/**
 * Bytes free where saves are written: on the saves folder's volume, or the
 * game folder's, where it is made, before it exists. Nothing when the volume
 * cannot be measured.
 */
std::optional<uint64_t> savedGamesFreeSpace(const std::filesystem::path &gamePath);

/**
 * What a room check lacks, as its message gives it: the missing blocks in
 * millions of bytes, to three decimals.
 */
std::string saveSpaceShortfall(uint64_t requiredBlocks, uint64_t freeBlocks);

/** Delete one exact validated durable slot. Active working state is detached. */
bool deleteSavedGame(
    const std::filesystem::path &gamePath,
    const resource::SaveSlotDescriptor &slot);

} // namespace game

} // namespace reone
