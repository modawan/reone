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

#include "reone/audio/format/wavreader.h"

#include "reone/audio/clip.h"
#include "reone/audio/format/mp3decoder.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"

namespace reone {

namespace audio {

namespace {

/** The fields every format chunk opens with, in bytes. Some formats add more. */
constexpr uint32_t kFormatFieldsSize = 16;

/**
 * The samples of a WAV's data chunk, read from the stream a run at a time.
 * What a run is made of is left to the format.
 */
class DataChunkDecoder : public IAudioDecoder, boost::noncopyable {
public:
    /**
     * @param wav stands at the chunk's first byte
     * @param unit what a run is a whole number of, in bytes of the chunk
     */
    DataChunkDecoder(IInputStream &wav, SampleFormat format, uint32_t size, uint32_t unit, uint32_t runSize) :
        _wav(wav),
        _start(wav.position()),
        _format(format),
        _size(size),
        _runSize(std::max(runSize / unit, 1u) * unit) {
        // A run is read in one call, which counts bytes in an int.
        if (std::min(_size, _runSize) > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
            throw ValidationException("WAV: data chunk too large to read as one run: " + std::to_string(_size));
        }
    }

    std::optional<AudioClip::Frame> decode() override {
        if (_read == _size) {
            return std::nullopt;
        }
        // The last run may stop short of a whole unit, where the chunk does.
        ByteBuffer data(BinaryReader(_wav).readBytes(static_cast<int>(std::min(_size - _read, _runSize))));
        _read += static_cast<uint32_t>(data.size());

        AudioClip::Frame run;
        run.format = _format;
        run.samples = samplesOf(std::move(data));
        return run;
    }

    void rewind() override {
        _wav.seek(static_cast<int64_t>(_start));
        _read = 0;
    }

protected:
    virtual ByteBuffer samplesOf(ByteBuffer data) = 0;

private:
    IInputStream &_wav;
    size_t _start;
    SampleFormat _format;
    uint32_t _size;
    uint32_t _runSize;
    uint32_t _read {0};
};

class PcmDecoder : public DataChunkDecoder {
public:
    PcmDecoder(IInputStream &wav, SampleFormat format, uint32_t size, uint32_t runSize) :
        DataChunkDecoder(wav, format, size, format.frameSize(), runSize) {
    }

protected:
    ByteBuffer samplesOf(ByteBuffer data) override {
        return data;
    }
};

static constexpr int kIMAIndexTable[] = {-1, -1, -1, -1, 2, 4, 6, 8};

static constexpr int kIMAStepTable[] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

/** A run is of whole blocks: each block opens with the state it is decoded from. */
class ImaAdpcmDecoder : public DataChunkDecoder {
public:
    ImaAdpcmDecoder(IInputStream &wav, SampleFormat format, uint32_t size, uint16_t blockAlign, uint32_t runSize) :
        DataChunkDecoder(wav, format, size, blockAlign, runSize),
        _channelCount(format.channels),
        _blockAlign(blockAlign) {
    }

protected:
    ByteBuffer samplesOf(ByteBuffer chunk) override;

private:
    struct IMA {
        int16_t lastSample {0};
        int16_t stepIndex {0};
    };

    int _channelCount;
    uint16_t _blockAlign;
    IMA _ima[2];

    int16_t getIMASample(int channel, uint8_t nibble);
    void getIMASamples(int channel, uint8_t nibbles, int16_t &sample1, int16_t &sample2);
};

} // namespace

std::unique_ptr<IAudioDecoder> WavReader::load() {
    std::string sign(_wav.readString(4));
    if (sign == "\xff\xf3\x60\xc4") {
        // The WAV goes on past its own "RIFF", 0x1da bytes from where the sound
        // starts. That may be part of the way into the stream, so the way
        // there is counted from here, past the four bytes just read.
        constexpr size_t kToRiffSize = 0x1da - 4;
        if (_wav.bytesLeft() < kToRiffSize) {
            throw EndOfStreamException();
        }
        _wav.seek(kToRiffSize, SeekOrigin::Current);
    } else if (sign != "RIFF") {
        throw ValidationException("WAV: invalid file signature: " + sign);
    }

    uint32_t chunkSize = _wav.readUint32();
    std::string format(_wav.readString(4));
    if (format != "WAVE") {
        throw ValidationException("WAV: invalid chunk format: " + format);
    }
    ChunkHeader chunk;
    while (readChunkHeader(chunk)) {
        if (chunk.id == "data") {
            loadData(chunk);
            break;
        }
        if (chunk.id == "fmt ") {
            loadFormat(chunk);
        }
        _wav.seek(chunk.end);
        // A zero byte follows a chunk of an odd size, which the size leaves
        // out. Some WAVs lack it. A chunk's name does not open with a zero,
        // so any other byte is the next chunk's own.
        if (chunk.size % 2 != 0 && _stream.readByte() != 0) {
            _wav.seek(chunk.end);
        }
    }
    return std::move(_decoder);
}

bool WavReader::readChunkHeader(ChunkHeader &chunk) {
    std::string id;
    try {
        id = _wav.readString(4);
    } catch (const EndOfStreamException &ignored) {
        return false;
    }

    uint32_t size = _wav.readUint32();
    // A chunk that says it holds more than the stream does is refused before
    // any of it is read or passed over, and before room is made for bytes
    // that are not there. Every other chunk ends within the stream, so what
    // comes next is always looked for further on.
    if (size > _wav.bytesLeft()) {
        throw EndOfStreamException();
    }

    chunk.id = std::move(id);
    chunk.size = size;
    chunk.end = _wav.position() + size;

    return true;
}

void WavReader::loadFormat(ChunkHeader chunk) {
    if (chunk.size < kFormatFieldsSize) {
        throw ValidationException("WAV: invalid format chunk size: " + std::to_string(chunk.size));
    }
    _audioFormat = static_cast<WavAudioFormat>(_wav.readUint16());
    if (_audioFormat != WavAudioFormat::PCM && _audioFormat != WavAudioFormat::IMAADPCM) {
        throw ValidationException("WAV: unsupported audio format: " + std::to_string(static_cast<int>(_audioFormat)));
    }
    _channelCount = _wav.readUint16();
    if (_channelCount != 1 && _channelCount != 2) {
        throw ValidationException("WAV: invalid number of channels: " + std::to_string(_channelCount));
    }
    _sampleRate = _wav.readUint32();

    uint32_t byteRate = _wav.readUint32();

    _blockAlign = _wav.readUint16();
    _bitsPerSample = _wav.readUint16();

    if (_bitsPerSample != 4 && _bitsPerSample != 8 && _bitsPerSample != 16) {
        throw ValidationException("WAV: invalid bits per sample: " + std::to_string(_bitsPerSample));
    }
}

void WavReader::loadData(ChunkHeader chunk) {
    if (chunk.size == 0) {
        _decoder = _mp3DecoderFactory.create(_stream);
        return;
    }

    switch (_audioFormat) {
    case WavAudioFormat::PCM:
        loadPCM(chunk.size);
        break;
    case WavAudioFormat::IMAADPCM:
        loadIMAADPCM(chunk.size);
        break;
    }
}

void WavReader::loadPCM(uint32_t chunkSize) {
    _decoder = std::make_unique<PcmDecoder>(_stream, getSampleFormat(), chunkSize, _runSize);
}

void WavReader::loadIMAADPCM(uint32_t chunkSize) {
    // A block opens with a four-byte header per channel.
    if (_blockAlign < 4 * _channelCount) {
        throw ValidationException("WAV: IMA ADPCM: invalid block align: " + std::to_string(_blockAlign));
    }
    _decoder = std::make_unique<ImaAdpcmDecoder>(_stream, getSampleFormat(), chunkSize, _blockAlign, _runSize);
}

ByteBuffer ImaAdpcmDecoder::samplesOf(ByteBuffer chunk) {
    // A block opens with a four-byte header per channel, then groups of four
    // bytes per channel.
    const uint32_t headerSize = 4 * _channelCount;
    const uint32_t groupSize = 4 * _channelCount;
    const auto chunkSize = static_cast<uint32_t>(chunk.size());

    ByteBuffer samples;
    // A block's header gives one 16-bit sample per channel and each byte of a
    // group gives two.
    auto decodedSize = [&](uint32_t blockSize) -> size_t {
        if (blockSize < headerSize) {
            return 0;
        }
        return 2 * _channelCount + 4 * ((blockSize - headerSize) / groupSize * groupSize);
    };
    samples.reserve(chunkSize / _blockAlign * decodedSize(_blockAlign) + decodedSize(chunkSize % _blockAlign));

    for (uint32_t blockStart = 0; blockStart < chunkSize; blockStart += _blockAlign) {
        // The last block may stop short of the block size. Bytes too few for a
        // header or a whole group hold no samples.
        const uint32_t blockEnd = std::min<uint32_t>(blockStart + _blockAlign, chunkSize);
        if (blockEnd - blockStart < headerSize) {
            break;
        }
        uint32_t off = blockStart;
        for (int i = 0; i < _channelCount; ++i) {
            _ima[i].lastSample = boost::endian::load_little_s16(reinterpret_cast<const uint8_t *>(&chunk[off + 0]));
            // The step index is one byte; the byte after it is reserved.
            _ima[i].stepIndex = std::min<int>(static_cast<uint8_t>(chunk[off + 2]), 88);
            off += 4;
        }
        // The block header's predictor is the block's first sample; the
        // nibbles that follow are the rest. Leaving it out drops a sample
        // per block, a click at the block rate.
        for (int i = 0; i < _channelCount; ++i) {
            samples.push_back((_ima[i].lastSample >> 0) & 0xff);
            samples.push_back((_ima[i].lastSample >> 8) & 0xff);
        }
        while (blockEnd - off >= groupSize) {
            int16_t group[16];
            for (int i = 0; i < _channelCount; ++i) {
                for (int j = 0; j < 4; ++j) {
                    int idx = 8 * i + 2 * j;
                    getIMASamples(i, chunk[off++], group[idx + 0], group[idx + 1]);
                }
            }
            if (_channelCount == 2) {
                for (int i = 0; i < 8; ++i) {
                    samples.push_back((group[i + 0] >> 0) & 0xff);
                    samples.push_back((group[i + 0] >> 8) & 0xff);
                    samples.push_back((group[i + 8] >> 0) & 0xff);
                    samples.push_back((group[i + 8] >> 8) & 0xff);
                }
            } else {
                for (int i = 0; i < 8; ++i) {
                    samples.push_back((group[i] >> 0) & 0xff);
                    samples.push_back((group[i] >> 8) & 0xff);
                }
            }
        }
    }

    return samples;
}

SampleFormat WavReader::getSampleFormat() const {
    switch (_audioFormat) {
    case WavAudioFormat::PCM:
        switch (_bitsPerSample) {
        case 16:
            return SampleFormat {_channelCount, static_cast<int>(_sampleRate), SampleType::Int16};
        case 8:
            return SampleFormat {_channelCount, static_cast<int>(_sampleRate), SampleType::Uint8};
        default:
            throw ValidationException("WAV: PCM: invalid bits per sample: " + std::to_string(_bitsPerSample));
        }
    case WavAudioFormat::IMAADPCM:
        if (_bitsPerSample != 4) {
            throw ValidationException("WAV: IMA ADPCM: invalid bits per sample: " + std::to_string(_bitsPerSample));
        }
        return SampleFormat {_channelCount, static_cast<int>(_sampleRate), SampleType::Int16};
    default:
        throw ValidationException("WAV: invalid audio format: " + std::to_string(static_cast<int>(_audioFormat)));
    }
}

void ImaAdpcmDecoder::getIMASamples(int channel, uint8_t nibbles, int16_t &sample1, int16_t &sample2) {
    uint8_t n1 = (nibbles >> 0) & 0xf;
    uint8_t n2 = (nibbles >> 4) & 0xf;

    sample1 = getIMASample(channel, n1);
    sample2 = getIMASample(channel, n2);
}

int16_t ImaAdpcmDecoder::getIMASample(int channel, uint8_t nibble) {
    int stepSize = kIMAStepTable[_ima[channel].stepIndex];
    int step = stepSize >> 3;
    if (nibble & 4) step += stepSize;
    if (nibble & 2) step += stepSize >> 1;
    if (nibble & 1) step += stepSize >> 2;
    int diff = nibble & 0x8 ? -step : step;
    int sample = std::min(std::max(_ima[channel].lastSample + diff, -32768), 32767);

    _ima[channel].lastSample = sample;
    _ima[channel].stepIndex = std::min(std::max(_ima[channel].stepIndex + kIMAIndexTable[nibble & 0x7], 0), 88);

    return sample;
}

} // namespace audio

} // namespace reone
