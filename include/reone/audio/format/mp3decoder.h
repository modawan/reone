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

#include "reone/system/stream/memoryinput.h"
#include "reone/system/types.h"

#include "../decoder.h"

namespace reone {

namespace audio {

/**
 * Decodes an MP3 a frame at a time: each run is one MP3 frame's samples.
 *
 * The MP3 is read as it is decoded, a part at a time, so what the decoder
 * holds of it does not grow with its length.
 */
class Mp3Decoder : public IAudioDecoder, boost::noncopyable {
public:
    /** How much of an MP3 is read at a time. The size is a choice. */
    static constexpr size_t kPartSize = 64 * 1024;

    /**
     * How much of the MP3 libmad is given beyond the frame it is on, unless
     * the MP3 ends sooner. Where a header does not give its frame's length,
     * libmad works it out from where the next frame is, and for layer III
     * takes none longer than 5,760 bytes. With this much to look in, it
     * finds what it would find with the whole MP3 before it.
     */
    static constexpr size_t kLookAhead = 8 * 1024;

    /**
     * Decodes what \p mp3 holds from where it stands to its end. The stream
     * is read by this decoder alone and must outlive it.
     *
     * @param partSize how much of the MP3 is read at a time
     * @throws std::invalid_argument when partSize is not more than kLookAhead
     */
    explicit Mp3Decoder(IInputStream &mp3, size_t partSize = kPartSize);

    /** Decodes \p data, which it keeps. */
    explicit Mp3Decoder(ByteBuffer data);

    ~Mp3Decoder() override;

    std::optional<AudioClip::Frame> decode() override;
    void rewind() override;
    size_t inputBytes() const override { return _data.size() + _input.size(); }

private:
    ByteBuffer _data;
    std::optional<MemoryInputStream> _dataStream;

    IInputStream &_mp3;
    size_t _start;
    size_t _partSize;
    /** The part of the MP3 libmad is decoding from. */
    ByteBuffer _input;
    bool _ended {false};

    mad_stream _stream;
    mad_frame _frame;
    mad_synth _synth;
    bool _badLastFrame {false};

    bool readOn(bool onFrame);
};

class IMp3DecoderFactory {
public:
    virtual ~IMp3DecoderFactory() = default;

    /** A decoder of what \p mp3 holds from where it stands; see Mp3Decoder. */
    virtual std::unique_ptr<IAudioDecoder> create(IInputStream &mp3) = 0;
};

class Mp3DecoderFactory : public IMp3DecoderFactory {
public:
    std::unique_ptr<IAudioDecoder> create(IInputStream &mp3) override {
        return std::make_unique<Mp3Decoder>(mp3);
    }
};

} // namespace audio

} // namespace reone
