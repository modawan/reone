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

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace reone {

namespace resource {

class Gff;

struct NFO {
    /** The story hint turns a TSL save keeps, by area. */
    static constexpr size_t kSavedStoryHints = 10;

    std::string areaName;
    std::string lastModule;
    std::string pcName;
    uint32_t timePlayed {0};
    /**
     * CHEATUSED as saved: KotOR sets it for a cheat; in TSL its first bit
     * marks a cheat and its second modifications.
     */
    uint32_t cheatUsed {0};
    std::string savegameName;
    std::optional<uint64_t> timestamp;
    std::optional<uint32_t> saveNumber;
    uint32_t gameplayHint {0};
    /** KotOR's story hint turn. */
    uint32_t storyHint {0};
    /** TSL's story hint turns. */
    std::array<uint32_t, kSavedStoryHints> storyHints {};
    std::string live1;
    std::string live2;
    std::string live3;
    std::string live4;
    std::string live5;
    std::string live6;
    uint32_t liveContent {0};
    std::string portrait0;
    std::string portrait1;
    std::string portrait2;
    /** The save was taken on entering a module. */
    bool pcAutoSave {false};
    /** The save was taken as the game restarted. */
    bool rebootAutoSave {false};
    /** The texture an autosave shows as its picture. */
    std::string screenshot;
};

NFO parseNFO(const Gff &gff);

} // namespace resource
} // namespace reone
