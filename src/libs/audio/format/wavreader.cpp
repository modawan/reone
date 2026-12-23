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

#include <cmath>

#include <boost/core/bit.hpp>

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
 * What an extensible format adds to those fields, after the two bytes that
 * say how much it adds: how many bits of a sample are in use, which speakers
 * the channels are for and what format the samples are in.
 */
constexpr uint32_t kExtensionSize = 22;

/**
 * How an extensible format names a format that a format chunk can also name
 * outright: by that name, then these bytes.
 */
constexpr std::string_view kSubFormatEnd {"\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 14};

/** The speakers an extensible format names: these for one channel, or for two. */
constexpr uint32_t kFrontCenterSpeaker = 0x4;
constexpr uint32_t kFrontLeftAndRightSpeakers = 0x1 | 0x2;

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
        const uint32_t size = std::min(_size - _read, _runSize);

        AudioClip::Frame run;
        run.format = _format;
        run.samples = readSamples(_wav, size);
        _read += size;
        return run;
    }

    void rewind() override {
        _wav.seek(static_cast<int64_t>(_start));
        _read = 0;
    }

protected:
    /** Reads the next \p size bytes of the chunk and gives the samples they hold. */
    virtual ByteBuffer readSamples(IInputStream &wav, uint32_t size) = 0;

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
    ByteBuffer readSamples(IInputStream &wav, uint32_t size) override {
        return BinaryReader(wav).readBytes(static_cast<int>(size));
    }
};

/** How a sample is stored that is given as one of 16 bits. */
enum class StoredSample {
    Int24,
    Int32,
    Float32
};

constexpr uint32_t sizeOf(StoredSample stored) {
    return stored == StoredSample::Int24 ? 3 : 4;
}

// A stored sample is given as the 16-bit sample of the same level: a signed
// number of N bits is 2^(N-16) times that sample, and a floating point
// number, whose full scale is one, is that sample over 32768. What comes of
// it is taken to the nearest whole sample, to the higher of two as near, and
// held to the highest sample, 32767, or the lowest, -32768, where it is
// beyond them.
//
// So a level is given the same sample however it was stored, and a 16-bit
// sample stored in more bits comes back as it was. A whole number is held
// only within half a step of the top. A floating point number is held from
// full scale up, and from past full scale down.

/**
 * A signed sample of \p bits bits as one of 16. It comes as its bits stand,
 * in the low bits of an unsigned number.
 */
int16_t toInt16(uint32_t sample, int bits) {
    // Counted up from the lowest sample there is, no sample is negative, and
    // none of the arithmetic here is of signed numbers.
    const uint32_t fromLowest = sample ^ (1u << (bits - 1));
    const int dropped = bits - 16;
    const uint32_t nearest = (fromLowest >> dropped) + ((fromLowest >> (dropped - 1)) & 1);
    return static_cast<int16_t>(static_cast<int32_t>(std::min<uint32_t>(nearest, 0xffff)) - 0x8000);
}

/** A floating point sample as one of 16 bits. One that is not a number is silence. */
int16_t toInt16(float sample) {
    if (std::isnan(sample)) {
        return 0;
    }
    // As a double, the level takes the half without being rounded, so one
    // just short of half way between two samples is not taken for half way.
    // An infinite one stays infinite, and is held to the highest or lowest.
    const double nearest = std::floor(static_cast<double>(sample) * 32768.0 + 0.5);
    return static_cast<int16_t>(std::clamp(nearest, -32768.0, 32767.0));
}

/**
 * PCM samples stored in more than 16 bits, or as floating point numbers,
 * given as 16-bit samples: the device is given no others. A run's samples
 * are read a piece at a time into room of a set size, so a run is never held
 * twice over, however much of the sound it is.
 */
class WidePcmDecoder : public DataChunkDecoder {
public:
    /** @param size that of the chunk's whole frames */
    WidePcmDecoder(IInputStream &wav, SampleFormat format, StoredSample stored, uint32_t size, uint32_t runSize) :
        DataChunkDecoder(wav, format, size, format.channels * sizeOf(stored), runSize),
        _stored(stored),
        _frameSize(format.channels * sizeOf(stored)),
        _piece(std::min({size, std::max(runSize, _frameSize), kMostReadAtOnce}) / _frameSize * _frameSize) {
    }

    size_t inputBytes() const override {
        return _piece.size();
    }

protected:
    ByteBuffer readSamples(IInputStream &wav, uint32_t size) override {
        ByteBuffer samples(static_cast<size_t>(size / sizeOf(_stored)) * sizeof(int16_t));
        auto given = reinterpret_cast<unsigned char *>(samples.data());
        for (uint32_t read = 0; read < size;) {
            const auto pieceSize = std::min(size - read, static_cast<uint32_t>(_piece.size()));
            if (wav.read(_piece.data(), static_cast<int>(pieceSize)) != static_cast<int>(pieceSize)) {
                throw EndOfStreamException();
            }
            given = give(pieceSize, given);
            read += pieceSize;
        }
        return samples;
    }

private:
    /** The most of the chunk read at once, in bytes. The size is a choice. */
    static constexpr uint32_t kMostReadAtOnce = 16 * 1024;

    StoredSample _stored;
    uint32_t _frameSize;
    ByteBuffer _piece;

    /** Writes the samples the first \p size bytes of the piece hold at \p given; returns where the next go. */
    unsigned char *give(uint32_t size, unsigned char *given) const {
        auto stored = reinterpret_cast<const unsigned char *>(_piece.data());
        auto put = [&given](int16_t sample) {
            boost::endian::store_little_s16(given, sample);
            given += sizeof(int16_t);
        };
        switch (_stored) {
        case StoredSample::Int24:
            for (uint32_t i = 0; i < size; i += 3) {
                put(toInt16(boost::endian::load_little_u24(stored + i), 24));
            }
            break;
        case StoredSample::Int32:
            for (uint32_t i = 0; i < size; i += 4) {
                put(toInt16(boost::endian::load_little_u32(stored + i), 32));
            }
            break;
        case StoredSample::Float32:
            for (uint32_t i = 0; i < size; i += 4) {
                put(toInt16(boost::core::bit_cast<float>(boost::endian::load_little_u32(stored + i))));
            }
            break;
        }
        return given;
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
    ByteBuffer readSamples(IInputStream &wav, uint32_t size) override {
        return samplesOf(BinaryReader(wav).readBytes(static_cast<int>(size)));
    }

private:
    struct IMA {
        int16_t lastSample {0};
        int16_t stepIndex {0};
    };

    int _channelCount;
    uint16_t _blockAlign;
    IMA _ima[2];

    ByteBuffer samplesOf(ByteBuffer chunk);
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
    if (_audioFormat != WavAudioFormat::PCM &&
        _audioFormat != WavAudioFormat::IEEEFloat &&
        _audioFormat != WavAudioFormat::IMAADPCM &&
        _audioFormat != WavAudioFormat::Extensible) {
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

    if (_bitsPerSample != 4 && _bitsPerSample != 8 && _bitsPerSample != 16 && _bitsPerSample != 24 && _bitsPerSample != 32) {
        throw ValidationException("WAV: invalid bits per sample: " + std::to_string(_bitsPerSample));
    }
    if (_audioFormat == WavAudioFormat::Extensible) {
        _audioFormat = loadFormatExtension(chunk);
        _extensible = true;
    }
}

// An extensible format is one of the others with more said of it. Its bits
// per sample are the room a sample is stored in, of which the bits in use
// are the highest, with zeros below them: a sample is read as all of its
// room, so how many are in use changes nothing of what is given for it.
WavAudioFormat WavReader::loadFormatExtension(const ChunkHeader &chunk) {
    constexpr uint32_t kExtensionStart = kFormatFieldsSize + 2;
    if (chunk.size < kExtensionStart + kExtensionSize) {
        throw ValidationException("WAV: extensible: invalid format chunk size: " + std::to_string(chunk.size));
    }
    uint16_t extensionSize = _wav.readUint16();
    if (extensionSize < kExtensionSize || extensionSize > chunk.size - kExtensionStart) {
        throw ValidationException("WAV: extensible: invalid extension size: " + std::to_string(extensionSize));
    }
    uint16_t validBitsPerSample = _wav.readUint16();
    uint32_t channelMask = _wav.readUint32();
    auto subFormat = static_cast<WavAudioFormat>(_wav.readUint16());
    auto subFormatEnd = _wav.readBytes(static_cast<int>(kSubFormatEnd.size()));

    // Formats that are not named this way, and the compressed ones, are not read.
    if (!std::equal(subFormatEnd.begin(), subFormatEnd.end(), kSubFormatEnd.begin()) ||
        (subFormat != WavAudioFormat::PCM && subFormat != WavAudioFormat::IEEEFloat)) {
        throw ValidationException("WAV: extensible: unsupported sub-format: " + std::to_string(static_cast<int>(subFormat)));
    }
    // A floating point number has no fewer bits in use than it has.
    if (validBitsPerSample == 0 || validBitsPerSample > _bitsPerSample ||
        (subFormat == WavAudioFormat::IEEEFloat && validBitsPerSample != _bitsPerSample)) {
        throw ValidationException("WAV: extensible: invalid valid bits per sample: " + std::to_string(validBitsPerSample));
    }
    // No speakers named leaves the channels in their usual order. Named, they
    // are to be the ones one channel or two are played through.
    if (channelMask != 0 && channelMask != (_channelCount == 1 ? kFrontCenterSpeaker : kFrontLeftAndRightSpeakers)) {
        throw ValidationException("WAV: extensible: unsupported channel layout: " + std::to_string(channelMask));
    }
    return subFormat;
}

void WavReader::loadData(ChunkHeader chunk) {
    if (chunk.size == 0) {
        _decoder = _mp3DecoderFactory.create(_stream);
        return;
    }

    if (_audioFormat == WavAudioFormat::IMAADPCM) {
        loadIMAADPCM(chunk.size);
    } else {
        loadPCM(chunk.size);
    }
}

void WavReader::loadPCM(uint32_t chunkSize) {
    auto format = getSampleFormat();
    std::optional<StoredSample> stored;
    if (_audioFormat == WavAudioFormat::IEEEFloat) {
        stored = StoredSample::Float32;
    } else if (_bitsPerSample == 24) {
        stored = StoredSample::Int24;
    } else if (_bitsPerSample == 32) {
        stored = StoredSample::Int32;
    }
    // PCM of 8 and 16 bits that is not in an extensible format is read as it
    // always was: whatever its block align says, to the chunk's last byte.
    if (stored || _extensible) {
        const uint32_t frameSize = _channelCount * (stored ? sizeOf(*stored) : _bitsPerSample / 8);
        // The samples are found by their size. A block align that is not the
        // size of a sample of every channel says they are laid out some other
        // way: read by their size all the same, they would be noise.
        if (_blockAlign != frameSize) {
            throw ValidationException("WAV: invalid block align: " + std::to_string(_blockAlign));
        }
        // Bytes too few for a sample of every channel, where the chunk stops
        // short, hold no samples: it is read up to its last whole frame.
        chunkSize -= chunkSize % frameSize;
    }
    if (stored) {
        _decoder = std::make_unique<WidePcmDecoder>(_stream, format, *stored, chunkSize, _runSize);
    } else {
        _decoder = std::make_unique<PcmDecoder>(_stream, format, chunkSize, _runSize);
    }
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
        case 24:
        case 32:
            // Given as 16-bit samples.
            return SampleFormat {_channelCount, static_cast<int>(_sampleRate), SampleType::Int16};
        default:
            throw ValidationException("WAV: PCM: invalid bits per sample: " + std::to_string(_bitsPerSample));
        }
    case WavAudioFormat::IEEEFloat:
        if (_bitsPerSample != 32) {
            throw ValidationException("WAV: floating point: invalid bits per sample: " + std::to_string(_bitsPerSample));
        }
        // Given as 16-bit samples.
        return SampleFormat {_channelCount, static_cast<int>(_sampleRate), SampleType::Int16};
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
