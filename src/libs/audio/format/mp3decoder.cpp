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

Mp3Decoder::Mp3Decoder(IInputStream &mp3, size_t partSize) :
    _mp3(mp3),
    _start(mp3.position()),
    _partSize(partSize),
    _input(partSize + MAD_BUFFER_GUARD) {
    if (partSize <= kLookAhead) {
        throw std::invalid_argument("An MP3 is read in parts longer than " + std::to_string(kLookAhead) + " bytes, not " + std::to_string(partSize));
    }
    mad_stream_init(&_stream);
    mad_frame_init(&_frame);
    mad_synth_init(&_synth);
}

Mp3Decoder::Mp3Decoder(ByteBuffer data) :
    _data(std::move(data)),
    _dataStream(std::in_place, _data),
    _mp3(*_dataStream),
    _start(0),
    _partSize(kPartSize),
    _input(kPartSize + MAD_BUFFER_GUARD) {
    mad_stream_init(&_stream);
    mad_frame_init(&_frame);
    mad_synth_init(&_synth);
}

Mp3Decoder::~Mp3Decoder() {
    mad_synth_finish(&_synth);
    mad_frame_finish(&_frame);
    mad_stream_finish(&_stream);
}

void Mp3Decoder::rewind() {
    _mp3.seek(static_cast<int64_t>(_start));
    mad_synth_finish(&_synth);
    mad_frame_finish(&_frame);
    mad_stream_finish(&_stream);
    mad_stream_init(&_stream);
    mad_frame_init(&_frame);
    mad_synth_init(&_synth);
    _ended = false;
    _badLastFrame = false;
}

// Gives libmad the next part of the MP3, after what it has not yet used of
// the last: a frame cut short by the end of a part is whole in the next.
// False once the MP3 has ended and libmad has been given all of it.
//
// \p onFrame says whether libmad stood on a frame, or was looking for one,
// when it ran out of the last part.
bool Mp3Decoder::readOn(bool onFrame) {
    if (_ended) {
        return false;
    }
    size_t length = 0;
    if (_stream.next_frame) {
        const unsigned char *unused = _stream.next_frame;
        length = static_cast<size_t>(_stream.bufend - unused);
        if (length == _partSize) {
            // libmad asks for more than a part to follow a header. No frame
            // that plays is that long: it goes on after the header's first
            // byte, where it finds no frame and looks for the next.
            ++unused;
            --length;
        }
        std::memmove(_input.data(), unused, length);
    }
    // A stream may give less than is asked of it before its end.
    while (length < _partSize) {
        int read = _mp3.read(_input.data() + length, static_cast<int>(_partSize - length));
        if (read <= 0) {
            // libmad decodes a frame only when this many bytes follow it, so
            // without them the last frame of the MP3 is lost.
            std::memset(_input.data() + length, 0, MAD_BUFFER_GUARD);
            length += MAD_BUFFER_GUARD;
            _ended = true;
            break;
        }
        length += static_cast<size_t>(read);
    }
    mad_stream_buffer(&_stream, reinterpret_cast<const unsigned char *>(_input.data()), static_cast<unsigned long>(length));
    // libmad takes a buffer it is given to open on a frame. This one opens
    // where the last left off: on a frame only if libmad was on one there.
    _stream.sync = onFrame;
    return true;
}

// The steps and error handling of libmad's own synchronous decoder, a frame
// per call.
std::optional<AudioClip::Frame> Mp3Decoder::decode() {
    int partsRead = 0;
    while (true) {
        // Two parts read and no frame come to: these are bytes that are no
        // MP3, however many follow. The caller gets to stop.
        if (partsRead == 2) {
            return AudioClip::Frame();
        }
        if (!_stream.buffer) {
            // The MP3's first byte is taken to open a frame, as libmad takes it.
            if (!readOn(true)) {
                return std::nullopt;
            }
            ++partsRead;
        } else if (!_ended && static_cast<size_t>(_stream.bufend - _stream.next_frame) < kLookAhead) {
            readOn(_stream.sync);
            ++partsRead;
        }
        // libmad forgets it was on a frame when it fails for want of bytes.
        const bool onFrame = _stream.sync;
        if (mad_header_decode(&_frame.header, &_stream) == -1) {
            // The part libmad has ends before the frame does.
            if (_stream.error == MAD_ERROR_BUFLEN && readOn(onFrame)) {
                ++partsRead;
                continue;
            }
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
