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

#include <memory>
#include <optional>
#include <string>

#include "reone/audio/types.h"

namespace reone {

namespace audio {

class AudioSource;

}

namespace game {

struct ServicesView;

/**
 * Plays a music track decoded as it plays, so that no more of it is held
 * decoded than the device is about to play, however long the track is, and
 * nothing of it once it ends. A track played again is decoded again. Where
 * the track cannot be opened to be decoded as it plays, as where there are
 * no workers to decode it on, it is decoded whole on a worker, as other
 * sounds are.
 *
 * @return the source, played or not, or none when there is no such track
 */
std::shared_ptr<audio::AudioSource> playMusicTrack(ServicesView &services,
                                                   const std::string &resRef,
                                                   audio::AudioType type,
                                                   std::optional<int> group,
                                                   bool loop = false);

} // namespace game

} // namespace reone
