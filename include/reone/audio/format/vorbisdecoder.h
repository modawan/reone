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

#include "reone/system/types.h"

#include "../decoder.h"

namespace reone {

namespace audio {

/**
 * Decodes an Ogg Vorbis stream with stb_vorbis. More than two channels are
 * mixed down to stereo. Data that is not Ogg Vorbis, an Ogg Opus stream
 * among it, gives no runs.
 */
class VorbisDecoder : public IAudioDecoder, boost::noncopyable {
public:
    explicit VorbisDecoder(ByteBuffer data);
    ~VorbisDecoder() override;

    std::optional<AudioClip::Frame> decode() override;

private:
    struct State;

    ByteBuffer _data;
    std::unique_ptr<State> _state;
};

} // namespace audio

} // namespace reone
