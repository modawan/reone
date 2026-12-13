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

#include "audio.h"

#include "reone/audio/format/opener.h"
#include "reone/resource/typeutil.h"
#include "reone/system/binaryreader.h"

using namespace reone::audio;
using namespace reone::resource;

namespace reone {

void AudioResourceViewModel::openAudio(const ResourceId &id, IInputStream &audio) {
    // The page already names the new resource: one that fails to decode
    // must not leave the last one playing under that name.
    _audioStream = nullptr;
    auto reader = BinaryReader(audio);
    auto data = reader.readBytes(static_cast<int>(reader.length()));
    auto decoder = audio::openAudio(std::move(data), audioContainerForExtension(getExtByResType(id.type)));
    _audioStream = decoder ? AudioClip::decodeWhole(*decoder) : nullptr;
}

} // namespace reone
