/*
 * Copyright (c) 2027 The reone project contributors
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

#include "reone/resource/director.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/resource/gff.h"

#include "archive.h"

namespace reone {

namespace test {

inline std::string gffBlob(std::string_view signature, const resource::Gff &gff) {
    auto encoded = resource::GffWriter(
                       resource::GffFileFormat::v32(std::string(signature)), gff)
                       .toBytes();
    return std::string(encoded.begin(), encoded.end());
}

/** What the game reads of a module to enter it, for an area without rooms. */
inline std::vector<ArchiveRes> structuralModule(const std::string &area, std::string marker = {}) {
    using resource::Gff;
    using resource::ResType;
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newResRef("Mod_Entry_Area", area))
                   .build();
    auto are = Gff::Builder().build();
    auto git = Gff::Builder().build();
    std::vector<ArchiveRes> result {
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

/** The resources of a module the game can enter, besides those given. */
inline std::vector<ArchiveRes> withArea(std::vector<ArchiveRes> resources) {
    auto structure = structuralModule("area");
    resources.insert(resources.end(), structure.begin(), structure.end());
    return resources;
}

/** Enters a module as the game does: prepared first, then put in place of the one being left. */
inline void enterModule(resource::IResourceDirector &director, const std::string &name) {
    director.commitModuleLoad(director.prepareModuleLoad(name, director.committedSaveWorkingState()));
}

/** Loads a save as the game does: read first, then put in place of the one in use. */
inline void loadSave(resource::IResourceDirector &director,
                     const std::filesystem::path &gamePath,
                     const std::string &slot) {
    auto directory = gamePath / "saves" / slot;
    director.commitGameLoad(director.prepareGameLoad(
        resource::SaveSlotDescriptor {directory, directory / "savegame.sav"}));
}

} // namespace test

} // namespace reone
