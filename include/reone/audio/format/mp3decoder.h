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
 * Decodes an MPEG audio stream (Layer I, II or III) with dr_mp3, a run of
 * up to one MP3 frame's samples at a time. Junk before the first frame and an
 * ID3 tag are skipped; the encoder delay and padding a LAME or Xing header
 * records are not played, so a looped clip loops without a gap.
 *
 * The channel count and rate are the first frame's for the whole stream: an
 * MP3 that changes them part-way, as files joined end to end can, plays
 * wrong from the change on.
 */
class Mp3Decoder : public IAudioDecoder, boost::noncopyable {
public:
    explicit Mp3Decoder(ByteBuffer data);
    ~Mp3Decoder() override;

    std::optional<AudioClip::Frame> decode() override;

private:
    struct State;

    ByteBuffer _data;
    std::unique_ptr<State> _state;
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
