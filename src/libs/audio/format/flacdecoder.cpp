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

#include "reone/audio/format/flacdecoder.h"

#include "dr_flac.h"

#include "reone/audio/format/pcm.h"

namespace reone {

namespace audio {

static constexpr drflac_uint64 kRunFrames = 4096;

struct FlacDecoder::State {
    drflac *flac {nullptr};
};

FlacDecoder::FlacDecoder(ByteBuffer data) :
    _data(std::move(data)),
    _state(std::make_unique<State>()) {
    // dr_flac reads _data in place, so it must not move while the decoder is open.
    _state->flac = drflac_open_memory(_data.data(), _data.size(), nullptr);
}

FlacDecoder::~FlacDecoder() {
    if (_state->flac) {
        drflac_close(_state->flac);
    }
}

std::optional<AudioClip::Frame> FlacDecoder::decode() {
    drflac *flac = _state->flac;
    if (!flac) {
        return std::nullopt;
    }
    std::vector<drflac_int16> samples(kRunFrames * flac->channels);
    drflac_uint64 frames = drflac_read_pcm_frames_s16(flac, kRunFrames, samples.data());
    if (frames == 0) {
        return std::nullopt;
    }
    return makeInt16Run(samples.data(), static_cast<size_t>(frames), static_cast<int>(flac->channels), static_cast<int>(flac->sampleRate));
}

} // namespace audio

} // namespace reone
