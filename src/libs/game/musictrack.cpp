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

#include "reone/game/musictrack.h"

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/di/services.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/audioclips.h"

namespace reone {

using namespace audio;

namespace game {

std::shared_ptr<AudioSource> playMusicTrack(ServicesView &services,
                                            const std::string &resRef,
                                            AudioType type,
                                            std::optional<int> group,
                                            bool loop) {
    if (resRef.empty()) {
        return nullptr;
    }
    auto &mixer = services.audio.mixer;
    auto &clips = services.resource.audioClips;
    if (auto clip = clips.open(resRef)) {
        return mixer.playIncremental(std::move(clip), type, group, 1.0f, loop);
    }
    return mixer.playPending(clips.request(resRef), type, group, 1.0f, loop);
}

} // namespace game

} // namespace reone
