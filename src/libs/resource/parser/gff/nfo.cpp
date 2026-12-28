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

#include "reone/resource/parser/gff/nfo.h"

#include "reone/resource/gff.h"

namespace reone {
namespace resource {

NFO parseNFO(const Gff &gff) {
    NFO nfo;

    nfo.areaName = gff.getString("AREANAME");
    nfo.lastModule = gff.getString("LASTMODULE");
    nfo.pcName = gff.getString("PCNAME");
    nfo.timePlayed = gff.getUint("TIMEPLAYED");
    nfo.cheatUsed = gff.getUint("CHEATUSED");
    nfo.savegameName = gff.getString("SAVEGAMENAME");
    uint64_t timestamp = 0;
    // A zero timestamp counts as none.
    if (gff.readDword64(timestamp, "TIMESTAMP") && timestamp != 0) {
        nfo.timestamp = timestamp;
    }
    uint32_t saveNumber = 0;
    if (gff.readDword(saveNumber, "SAVENUMBER")) {
        nfo.saveNumber = saveNumber;
    }
    nfo.gameplayHint = gff.getUint("GAMEPLAYHINT");
    nfo.storyHint = gff.getUint("STORYHINT");
    for (size_t i = 0; i < nfo.storyHints.size(); ++i) {
        nfo.storyHints[i] = gff.getUint("STORYHINT" + std::to_string(i));
    }
    nfo.live1 = gff.getString("LIVE1");
    nfo.live2 = gff.getString("LIVE2");
    nfo.live3 = gff.getString("LIVE3");
    nfo.live4 = gff.getString("LIVE4");
    nfo.live5 = gff.getString("LIVE5");
    nfo.live6 = gff.getString("LIVE6");
    nfo.liveContent = gff.getUint("LIVECONTENT");
    nfo.portrait0 = gff.getString("PORTRAIT0");
    nfo.portrait1 = gff.getString("PORTRAIT1");
    nfo.portrait2 = gff.getString("PORTRAIT2");
    nfo.pcAutoSave = (gff.getUint("PCAUTOSAVE") & 1) != 0;
    nfo.rebootAutoSave = (gff.getUint("REBOOTAUTOSAVE") & 1) != 0;
    nfo.screenshot = gff.getString("SCREENSHOT");

    return nfo;
}

} // namespace resource
} // namespace reone
