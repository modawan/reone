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

#include "reone/audio/format/vorbisdecoder.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include "reone/audio/format/pcm.h"

namespace reone {

namespace audio {

static constexpr int kRunFrames = 4096;

struct VorbisDecoder::State {
    stb_vorbis *vorbis {nullptr};
    int channels {0};
    int sampleRate {0};
    ChannelLayout layout;
};

VorbisDecoder::VorbisDecoder(ByteBuffer data) :
    _data(std::move(data)),
    _state(std::make_unique<State>()) {
    if (_data.empty() || _data.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return;
    }
    // stb_vorbis reads _data in place, so it must not move while the decoder is open.
    int error = 0;
    _state->vorbis = stb_vorbis_open_memory(reinterpret_cast<const unsigned char *>(_data.data()), static_cast<int>(_data.size()), &error, nullptr);
    if (!_state->vorbis) {
        return;
    }
    stb_vorbis_info info = stb_vorbis_get_info(_state->vorbis);
    // Every channel is decoded and mixed down here. stb_vorbis can mix to two
    // channels itself, but only up to six, and without leaving the LFE out.
    _state->channels = info.channels;
    _state->sampleRate = static_cast<int>(info.sample_rate);
    _state->layout = vorbisChannelLayout(info.channels);
}

VorbisDecoder::~VorbisDecoder() {
    if (_state->vorbis) {
        stb_vorbis_close(_state->vorbis);
    }
}

std::optional<AudioClip::Frame> VorbisDecoder::decode() {
    if (!_state->vorbis || _state->channels < 1) {
        return std::nullopt;
    }
    std::vector<short> samples(static_cast<size_t>(kRunFrames) * _state->channels);
    int frames = stb_vorbis_get_samples_short_interleaved(_state->vorbis, _state->channels, samples.data(), static_cast<int>(samples.size()));
    if (frames <= 0) {
        return std::nullopt;
    }
    return makeInt16Run(samples.data(), static_cast<size_t>(frames), _state->channels, _state->sampleRate, _state->layout);
}

} // namespace audio

} // namespace reone
