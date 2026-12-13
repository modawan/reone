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

namespace reone {

namespace audio {

static inline int scale(mad_fixed_t sample) {
    // round
    sample += (1L << (MAD_F_FRACBITS - 16));

    // clip
    if (sample >= MAD_F_ONE) {
        sample = MAD_F_ONE - 1;
    } else if (sample < -MAD_F_ONE) {
        sample = -MAD_F_ONE;
    }

    // quantize
    return sample >> (MAD_F_FRACBITS + 1 - 16);
}

Mp3Decoder::Mp3Decoder(ByteBuffer data) :
    _data(std::move(data)) {
    // libmad decodes a frame only when this many bytes follow it, so without
    // them the last frame of the data is lost.
    _data.insert(_data.end(), MAD_BUFFER_GUARD, '\0');
    mad_stream_init(&_stream);
    mad_frame_init(&_frame);
    mad_synth_init(&_synth);
    mad_stream_buffer(&_stream, reinterpret_cast<const unsigned char *>(_data.data()), static_cast<unsigned long>(_data.size()));
}

Mp3Decoder::~Mp3Decoder() {
    mad_synth_finish(&_synth);
    mad_frame_finish(&_frame);
    mad_stream_finish(&_stream);
}

// The steps and error handling of libmad's own synchronous decoder, a frame
// per call.
std::optional<AudioClip::Frame> Mp3Decoder::decode() {
    while (true) {
        if (mad_header_decode(&_frame.header, &_stream) == -1) {
            if (!MAD_RECOVERABLE(_stream.error)) {
                return std::nullopt;
            }
            continue;
        }
        if (mad_frame_decode(&_frame, &_stream) == -1) {
            if (!MAD_RECOVERABLE(_stream.error)) {
                return std::nullopt;
            }
            if (_stream.error != MAD_ERROR_BADCRC) {
                continue;
            }
            // A frame with a bad checksum still plays, silent if the one
            // before it was bad too.
            if (_badLastFrame) {
                mad_frame_mute(&_frame);
            } else {
                _badLastFrame = true;
            }
        } else {
            _badLastFrame = false;
        }
        mad_synth_frame(&_synth, &_frame);
        break;
    }

    const mad_pcm &pcm = _synth.pcm;
    AudioClip::Frame run;
    run.format = SampleFormat {pcm.channels, static_cast<int>(pcm.samplerate), SampleType::Int16};
    run.samples.reserve(static_cast<uint64_t>(pcm.channels) * pcm.length * sizeof(int16_t));
    for (int i = 0; i < pcm.length; ++i) {
        for (int channel = 0; channel < pcm.channels; ++channel) {
            int sample = scale(pcm.samples[channel][i]);
            run.samples.push_back((sample >> 0) & 0xff);
            run.samples.push_back((sample >> 8) & 0xff);
        }
    }
    return run;
}

} // namespace audio

} // namespace reone
