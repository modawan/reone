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

#include "mad.h"

#include "reone/system/types.h"

#include "../decoder.h"

namespace reone {

namespace audio {

/** Decodes an MP3 a frame at a time: each run is one MP3 frame's samples. */
class Mp3Decoder : public IAudioDecoder, boost::noncopyable {
public:
    explicit Mp3Decoder(ByteBuffer data);
    ~Mp3Decoder() override;

    std::optional<AudioClip::Frame> decode() override;

private:
    ByteBuffer _data;
    mad_stream _stream;
    mad_frame _frame;
    mad_synth _synth;
    bool _badLastFrame {false};
};

class IMp3DecoderFactory {
public:
    virtual ~IMp3DecoderFactory() = default;

    virtual std::unique_ptr<IAudioDecoder> create(ByteBuffer data) = 0;
};

class Mp3DecoderFactory : public IMp3DecoderFactory {
public:
    std::unique_ptr<IAudioDecoder> create(ByteBuffer data) override {
        return std::make_unique<Mp3Decoder>(std::move(data));
    }
};

} // namespace audio

} // namespace reone
