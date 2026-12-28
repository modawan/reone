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

#include "reone/system/binaryreader.h"
#include "reone/system/stream/input.h"

#include "../decoder.h"

namespace reone {

namespace audio {

enum class WavAudioFormat {
    PCM = 1,
    IEEEFloat = 3,
    IMAADPCM = 0x11,
    /** One of the others, named further on in the format chunk. */
    Extensible = 0xfffe
};

class IMp3DecoderFactory;

class WavReader : public boost::noncopyable {
public:
    /** No limit on a run: PCM and IMA ADPCM samples are given as one. */
    static constexpr uint32_t kWholeRun = std::numeric_limits<uint32_t>::max();

    /**
     * @param runSize the most of the WAV's data that goes into one run of
     * PCM or IMA ADPCM samples, in bytes. A run is of whole sample frames
     * or whole blocks, and of one at least.
     */
    WavReader(IInputStream &wav, IMp3DecoderFactory &mp3DecoderFactory, uint32_t runSize = kWholeRun) :
        _stream(wav),
        _wav(BinaryReader(wav)),
        _mp3DecoderFactory(mp3DecoderFactory),
        _runSize(runSize) {
    }

    /**
     * Reads the WAV from where the stream stands up to its samples and gives a
     * decoder for them, or nothing when it has no data chunk. An MP3 in a WAV
     * is decoded as an MP3.
     *
     * The decoder reads the samples from the stream a run at a time, as it
     * is asked for them. The stream is then read by the decoder alone and
     * must outlive it.
     *
     * PCM samples of 8 and 16 bits are given as they are stored. Those of 24
     * and 32 bits, and 32-bit floating point samples, are given as 16-bit
     * samples.
     */
    std::unique_ptr<IAudioDecoder> load();

private:
    struct ChunkHeader {
        std::string id;
        uint32_t size {0};
        size_t end {0}; /**< where in the stream the chunk ends */
    };

    IInputStream &_stream;
    BinaryReader _wav;
    IMp3DecoderFactory &_mp3DecoderFactory;
    uint32_t _runSize;

    WavAudioFormat _audioFormat {WavAudioFormat::PCM};
    /** The format chunk is an extensible one; the audio format is the one it names. */
    bool _extensible {false};
    uint16_t _channelCount {0};
    uint32_t _sampleRate {0};
    uint16_t _blockAlign {0};
    uint16_t _bitsPerSample {0};

    std::unique_ptr<IAudioDecoder> _decoder;

    void loadData(ChunkHeader chunk);
    void loadFormat(ChunkHeader chunk);
    WavAudioFormat loadFormatExtension(const ChunkHeader &chunk);
    void loadIMAADPCM(uint32_t chunkSize);
    void loadPCM(uint32_t chunkSize);
    bool readChunkHeader(ChunkHeader &chunk);

    SampleFormat getSampleFormat() const;
};

} // namespace audio

} // namespace reone
