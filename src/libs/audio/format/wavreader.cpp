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

#include "dr_wav.h"

#include "reone/audio/clip.h"
#include "reone/audio/format/mp3decoder.h"
#include "reone/audio/format/pcm.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"

namespace reone {

namespace audio {

namespace {

/** Gives one run already decoded, then ends. */
class OneRunDecoder : public IAudioDecoder, boost::noncopyable {
public:
    explicit OneRunDecoder(AudioClip::Frame run) :
        _run(std::move(run)) {
    }

    std::optional<AudioClip::Frame> decode() override {
        return std::exchange(_run, std::nullopt);
    }

private:
    std::optional<AudioClip::Frame> _run;
};

/** Decodes a whole RIFF WAV with dr_wav, a run at a time. */
class DrWavDecoder : public IAudioDecoder, boost::noncopyable {
public:
    explicit DrWavDecoder(ByteBuffer riff) :
        _riff(std::move(riff)) {
        // dr_wav reads _riff in place, so it must not move while the decoder is open.
        _open = drwav_init_memory(&_wav, _riff.data(), _riff.size(), nullptr);
        // dr_wav opens a WAV of any format tag and fails only when reading
        // one it cannot decode. These are the ones it decodes.
        // The channel count sizes every run, so a header claiming thousands
        // would cost gigabytes for a few bytes of data.
        static constexpr drwav_uint16 kMaxChannels = 32;
        if (_open && _wav.channels > kMaxChannels) {
            drwav_uninit(&_wav);
            _open = false;
        }
        if (_open) {
            switch (_wav.translatedFormatTag) {
            case DR_WAVE_FORMAT_PCM:
            case DR_WAVE_FORMAT_ADPCM:
            case DR_WAVE_FORMAT_IEEE_FLOAT:
            case DR_WAVE_FORMAT_ALAW:
            case DR_WAVE_FORMAT_MULAW:
            case DR_WAVE_FORMAT_DVI_ADPCM:
                break;
            default:
                drwav_uninit(&_wav);
                _open = false;
                break;
            }
        }
    }

    ~DrWavDecoder() override {
        if (_open) {
            drwav_uninit(&_wav);
        }
    }

    bool open() const { return _open; }

    std::optional<AudioClip::Frame> decode() override {
        static constexpr drwav_uint64 kRunFrames = 4096;
        if (!_open || _wav.channels == 0) {
            return std::nullopt;
        }
        std::vector<drwav_int16> samples(kRunFrames * _wav.channels);
        drwav_uint64 frames = drwav_read_pcm_frames_s16(&_wav, kRunFrames, samples.data());
        if (frames == 0) {
            return std::nullopt;
        }
        // An extensible WAV's channel mask places its channels; any other
        // has a mask of 0 and the default layout.
        auto layout = waveChannelLayout(_wav.channels, _wav.fmt.channelMask);
        return makeInt16Run(samples.data(), static_cast<size_t>(frames), static_cast<int>(_wav.channels), static_cast<int>(_wav.sampleRate), layout);
    }

private:
    ByteBuffer _riff;
    drwav _wav;
    bool _open {false};
};

} // namespace

std::unique_ptr<IAudioDecoder> WavReader::load() {
    _wavLength = _wav.length();

    std::string sign(_wav.readString(4));
    if (sign == "\xff\xf3\x60\xc4") {
        // The wrapped RIFF header starts at 0x1d6; its signature is not checked.
        _riffStart = 0x1d6;
        _wav.seek(0x1da);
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
        // Chunks are walked by absolute offset and only forwards, so no
        // size, however large, can turn the walk back on itself.
        uint64_t start = _wav.position();
        if (chunk.id == "fmt ") {
            loadFormat(chunk);
        }
        uint64_t next = nextChunk(start, chunk.size);
        if (next >= _wavLength) {
            break;
        }
        _wav.seek(static_cast<size_t>(next));
    }
    return std::move(_decoder);
}

// readString stops at a NUL, so a candidate that runs into a zero pad byte
// comes back short and is not an id.
static bool isChunkId(const std::string &id) {
    return id.size() == 4 && std::all_of(id.begin(), id.end(), [](char c) { return c >= 0x20 && c <= 0x7e; });
}

static bool isKnownChunkId(const std::string &id) {
    static const std::set<std::string> kKnown {
        "fmt ", "data", "fact", "LIST", "JUNK", "junk", "PAD ", "cue ", "smpl", "inst",
        "bext", "id3 ", "ID3 ", "iXML", "acid", "DISP", "cart", "plst", "labl", "note", "ltxt"};
    return kKnown.count(id) > 0;
}

uint64_t WavReader::nextChunk(uint64_t start, uint32_t size) {
    // A chunk of odd size is followed by a pad byte. Some writers leave it
    // out: when no chunk id follows the pad but one starts where it would
    // be, the pad is taken to be missing.
    uint64_t next = start + size;
    if ((size & 1) == 0 || next + 1 + 4 > _wavLength) {
        return next + (size & 1);
    }
    _wav.seek(static_cast<size_t>(next));
    std::string unpadded(_wav.readString(4));
    _wav.seek(static_cast<size_t>(next + 1));
    std::string padded(_wav.readString(4));
    // A zero where the pad belongs is the pad: no chunk id starts with NUL.
    if (unpadded.empty()) {
        return next + 1;
    }
    // Prefer a chunk id the format names, then anything that reads as an id.
    // When both offsets read as one, the pad is taken to be missing, as this
    // reader always took it before it honoured pad bytes.
    bool knownPadded = isKnownChunkId(padded);
    bool knownUnpadded = isKnownChunkId(unpadded);
    if (knownPadded != knownUnpadded) {
        return knownPadded ? next + 1 : next;
    }
    bool idPadded = isChunkId(padded);
    bool idUnpadded = isChunkId(unpadded);
    if (idPadded && !idUnpadded) {
        return next + 1;
    }
    return next;
}

bool WavReader::readChunkHeader(ChunkHeader &chunk) {
    std::string id;
    try {
        id = _wav.readString(4);
    } catch (const EndOfStreamException &ignored) {
        return false;
    }

    // A header cut short ends the walk, as one with no id does.
    uint32_t size = 0;
    try {
        size = _wav.readUint32();
    } catch (const EndOfStreamException &ignored) {
        return false;
    }

    chunk.id = std::move(id);
    chunk.size = size;

    return true;
}

void WavReader::loadFormat(ChunkHeader chunk) {
    _audioFormat = static_cast<WavAudioFormat>(_wav.readUint16());
    _channelCount = _wav.readUint16();
    _sampleRate = _wav.readUint32();

    uint32_t byteRate = _wav.readUint32();

    _blockAlign = _wav.readUint16();
    _bitsPerSample = _wav.readUint16();
    _formatSeen = true;

    bool monoOrStereo = _channelCount == 1 || _channelCount == 2;
    switch (_audioFormat) {
    case WavAudioFormat::PCM:
        _decodedHere = monoOrStereo && (_bitsPerSample == 8 || _bitsPerSample == 16);
        break;
    case WavAudioFormat::IMAADPCM:
        _decodedHere = monoOrStereo && _bitsPerSample == 4;
        break;
    default:
        _decodedHere = false;
        break;
    }
}

void WavReader::loadData(ChunkHeader chunk) {
    // Whether the chunk says it is empty, before it is held to what is there.
    bool declaredEmpty = chunk.size == 0;

    // A data chunk claims no more than the bytes that follow it: streaming
    // writers put 0xffffffff there, and a cut file claims what it lost.
    size_t pos = _wav.position();
    chunk.size = static_cast<uint32_t>(pos < _wavLength ? std::min<size_t>(chunk.size, _wavLength - pos) : 0);

    // The games' MP3-in-WAV has an empty data chunk with the MP3 after it.
    // Encodings they never use are left to dr_wav, which reads a writer's
    // placeholder size of 0 as it should.
    // These are exactly the headers this rule applied to before dr_wav,
    // a file with no fmt chunk among them.
    bool gameEncoding = !_formatSeen ||
                        ((_audioFormat == WavAudioFormat::PCM || _audioFormat == WavAudioFormat::IMAADPCM) &&
                         (_channelCount == 1 || _channelCount == 2) &&
                         (_bitsPerSample == 4 || _bitsPerSample == 8 || _bitsPerSample == 16)) ||
                        _audioFormat == WavAudioFormat::MPEGLayer3;
    if (declaredEmpty && gameEncoding) {
        size_t pos = _wav.position();
        ByteBuffer data(_wav.readBytes(static_cast<int>(_wavLength - pos)));
        _decoder = _mp3DecoderFactory.create(std::move(data));
        return;
    }
    if (_audioFormat == WavAudioFormat::MPEGLayer3) {
        _decoder = _mp3DecoderFactory.create(_wav.readBytes(static_cast<int>(chunk.size)));
        return;
    }
    if (!_decodedHere) {
        loadOther();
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
    // A cut file may end inside a sample frame. OpenAL takes only whole
    // frames, so the part frame is left out.
    chunkSize -= chunkSize % getSampleFormat().frameSize();
    ByteBuffer data(chunkSize > 0 ? _wav.readBytes(chunkSize) : ByteBuffer());

    AudioClip::Frame frame;
    frame.format = getSampleFormat();
    frame.samples = std::move(data);

    _decoder = std::make_unique<OneRunDecoder>(std::move(frame));
}

void WavReader::loadOther() {
    // dr_wav reads the whole RIFF. Past a wrapper it starts at the size that
    // follows the signature, as this reader does.
    _wav.seek(_riffStart + 4);
    ByteBuffer riff {'R', 'I', 'F', 'F'};
    ByteBuffer rest(_wav.readBytes(static_cast<int>(_wavLength - _riffStart - 4)));
    riff.insert(riff.end(), rest.begin(), rest.end());

    auto decoder = std::make_unique<DrWavDecoder>(std::move(riff));
    if (!decoder->open()) {
        throw ValidationException(
            "WAV: unsupported audio format: " + std::to_string(static_cast<int>(_audioFormat)) +
            ", " + std::to_string(_channelCount) + " channels, " +
            std::to_string(_bitsPerSample) + " bits per sample");
    }
    _decoder = std::move(decoder);
}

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

void WavReader::loadIMAADPCM(uint32_t chunkSize) {
    // A block opens with a four-byte header per channel, then groups of four
    // bytes per channel.
    const uint32_t headerSize = 4 * _channelCount;
    const uint32_t groupSize = 4 * _channelCount;
    if (_blockAlign < headerSize) {
        throw ValidationException("WAV: IMA ADPCM: invalid block align: " + std::to_string(_blockAlign));
    }

    ByteBuffer chunk(_wav.readBytes(chunkSize));

    AudioClip::Frame frame;
    frame.format = getSampleFormat();
    // A block's header gives one 16-bit sample per channel and each byte of a
    // group gives two.
    auto decodedSize = [&](uint32_t blockSize) -> size_t {
        if (blockSize < headerSize) {
            return 0;
        }
        return 2 * _channelCount + 4 * ((blockSize - headerSize) / groupSize * groupSize);
    };
    frame.samples.reserve(chunkSize / _blockAlign * decodedSize(_blockAlign) + decodedSize(chunkSize % _blockAlign));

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
            frame.samples.push_back((_ima[i].lastSample >> 0) & 0xff);
            frame.samples.push_back((_ima[i].lastSample >> 8) & 0xff);
        }
        while (blockEnd - off >= groupSize) {
            int16_t samples[16];
            for (int i = 0; i < _channelCount; ++i) {
                for (int j = 0; j < 4; ++j) {
                    int idx = 8 * i + 2 * j;
                    getIMASamples(i, chunk[off++], samples[idx + 0], samples[idx + 1]);
                }
            }
            if (_channelCount == 2) {
                for (int i = 0; i < 8; ++i) {
                    frame.samples.push_back((samples[i + 0] >> 0) & 0xff);
                    frame.samples.push_back((samples[i + 0] >> 8) & 0xff);
                    frame.samples.push_back((samples[i + 8] >> 0) & 0xff);
                    frame.samples.push_back((samples[i + 8] >> 8) & 0xff);
                }
            } else {
                for (int i = 0; i < 8; ++i) {
                    frame.samples.push_back((samples[i] >> 0) & 0xff);
                    frame.samples.push_back((samples[i] >> 8) & 0xff);
                }
            }
        }
    }

    _decoder = std::make_unique<OneRunDecoder>(std::move(frame));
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

void WavReader::getIMASamples(int channel, uint8_t nibbles, int16_t &sample1, int16_t &sample2) {
    uint8_t n1 = (nibbles >> 0) & 0xf;
    uint8_t n2 = (nibbles >> 4) & 0xf;

    sample1 = getIMASample(channel, n1);
    sample2 = getIMASample(channel, n2);
}

int16_t WavReader::getIMASample(int channel, uint8_t nibble) {
    int stepSize = kIMAStepTable[_ima[channel].stepIndex];
    int step = stepSize >> 3;
    if (nibble & 4)
        step += stepSize;
    if (nibble & 2)
        step += stepSize >> 1;
    if (nibble & 1)
        step += stepSize >> 2;
    int diff = nibble & 0x8 ? -step : step;
    int sample = std::min(std::max(_ima[channel].lastSample + diff, -32768), 32767);

    _ima[channel].lastSample = sample;
    _ima[channel].stepIndex = std::min(std::max(_ima[channel].stepIndex + kIMAIndexTable[nibble & 0x7], 0), 88);

    return sample;
}

} // namespace audio

} // namespace reone
