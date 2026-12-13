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

#include "reone/audio/format/mp3decoder.h"

#include "dr_mp3.h"

#include "reone/audio/format/pcm.h"

namespace reone {

namespace audio {

// One MPEG-1 Layer III frame of samples per run.
static constexpr drmp3_uint64 kRunFrames = 1152;

struct Mp3Decoder::State {
    drmp3 mp3;
    bool open {false};
};

Mp3Decoder::Mp3Decoder(ByteBuffer data) :
    _data(std::move(data)),
    _state(std::make_unique<State>()) {
    // dr_mp3 reads _data in place, so it must not move while the decoder is open.
    _state->open = drmp3_init_memory(&_state->mp3, _data.data(), _data.size(), nullptr);
}

Mp3Decoder::~Mp3Decoder() {
    if (_state->open) {
        drmp3_uninit(&_state->mp3);
    }
}

std::optional<AudioClip::Frame> Mp3Decoder::decode() {
    if (!_state->open) {
        return std::nullopt;
    }
    auto &mp3 = _state->mp3;
    std::vector<drmp3_int16> samples(kRunFrames * mp3.channels);
    drmp3_uint64 frames = drmp3_read_pcm_frames_s16(&mp3, kRunFrames, samples.data());
    if (frames == 0) {
        return std::nullopt;
    }
    return makeInt16Run(samples.data(), static_cast<size_t>(frames), static_cast<int>(mp3.channels), static_cast<int>(mp3.sampleRate));
}

} // namespace audio

} // namespace reone
