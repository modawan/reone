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

#include "reone/game/resourceretirement.h"

#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/system/logutil.h"

using namespace reone::resource;

namespace reone {

namespace game {

static void add(ResidencyShare &total, const ResidencyShare &share) {
    total.entries += share.entries;
    total.cpuBytes += share.cpuBytes;
    total.deviceBytes += share.deviceBytes;
}

ResourceRetirement::ResourceRetirement(IModels &models,
                                       ITextures &textures,
                                       int window,
                                       std::chrono::microseconds turn,
                                       Now now) :
    _models(models),
    _textures(textures),
    _window(static_cast<DemandTime>(std::max(0, window))),
    _turn(turn),
    _now(std::move(now)) {
}

void ResourceRetirement::demandAt(DemandTime time) {
    _models.setDemandTime(time);
    _textures.setDemandTime(time);
}

void ResourceRetirement::loadBegun() {
    _loading = true;
    demandAt(_completed + 1);
}

void ResourceRetirement::loadCompleted() {
    _loading = false;
    ++_completed;
    demandAt(_completed);
    if (_window == 0) {
        return;
    }
    // A sweep the load cut short is not gone on with: this one lets go of
    // all that one would have.
    _due = true;
    _loadFrame = true;
    _stage = Stage::Models;
    _releasedModels = ResidencyShare();
    _releasedTextures = ResidencyShare();
    _turns = 0;
    _longestTurn = {};
}

void ResourceRetirement::turn() {
    if (_loading) {
        // No load is pending, and the one that began did not complete: what
        // is asked for now is asked for by play in the place it left.
        _loading = false;
        demandAt(_completed);
    }
    if (!_due) {
        return;
    }
    if (_loadFrame) {
        // The frame just presented is the one the load completed in. The
        // next is the first the place is played in, and no turn stands
        // before it.
        _loadFrame = false;
        return;
    }
    if (_completed < _window) {
        // Nothing can have gone unasked for long enough yet.
        _due = false;
        return;
    }
    const DemandTime before = _completed - _window + 1;
    const auto begun = _now();
    const auto deadline = begun + _turn;
    bool more = false;
    if (_stage == Stage::Models) {
        auto retired = _models.retire(before, deadline);
        add(_releasedModels, retired.released);
        more = retired.more;
        if (!more) {
            _stage = Stage::Textures;
            // The turn's time is one for both. Each may run past it by the
            // one thing it is letting go of, so with none of it left the
            // textures are not begun: their turn is the next frame's, and
            // has that turn's time.
            more = _now() >= deadline;
        }
    }
    if (!more) {
        // Then the textures. A model keeps the names of its textures and
        // not the textures, so the order lets go of nothing sooner: it is
        // fixed, so that every sweep is the same.
        auto retired = _textures.retire(before, deadline);
        add(_releasedTextures, retired.released);
        more = retired.more;
    }
    ++_turns;
    _longestTurn = std::max(_longestTurn, _now() - begun);
    if (more) {
        return;
    }
    _due = false;
    debug(LogChannel::Loading,
          "Resources unasked for since before load %d let go of: %d models (%d KiB of heap, %d KiB given to the device), "
          "%d textures (%d KiB, %d KiB), in %d turns, the longest %d us",
          before,
          _releasedModels.entries, _releasedModels.cpuBytes / 1024, _releasedModels.deviceBytes / 1024,
          _releasedTextures.entries, _releasedTextures.cpuBytes / 1024, _releasedTextures.deviceBytes / 1024,
          _turns,
          std::chrono::duration_cast<std::chrono::microseconds>(_longestTurn).count());
}

} // namespace game

} // namespace reone
