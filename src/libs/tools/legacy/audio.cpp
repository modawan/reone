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

#include "reone/tools/legacy/audio.h"

#include "reone/audio/clip.h"
#include "reone/audio/format/mp3decoder.h"
#include "reone/audio/format/opener.h"
#include "reone/audio/format/wavreader.h"
#include "reone/system/binaryreader.h"
#include "reone/system/binarywriter.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/fileinput.h"
#include "reone/system/stream/fileoutput.h"
#include "reone/system/stream/memoryoutput.h"

using namespace reone::audio;
using namespace reone::resource;

namespace reone {

/** The format a sound has to go by its resource's type; none for what is no sound. */
static std::optional<SoundFormat> soundFormatOf(ResType type) {
    switch (type) {
    case ResType::Wav:
        return SoundFormat::Wav;
    case ResType::Mp3:
        return SoundFormat::Mp3;
    case ResType::Flac:
        return SoundFormat::Flac;
    case ResType::Ogg:
        return SoundFormat::Ogg;
    default:
        return std::nullopt;
    }
}

void AudioTool::invoke(Operation operation, const std::filesystem::path &input, const std::filesystem::path &outputDir, const std::filesystem::path &gamePath) {
    throw NotImplementedException();
}

void AudioTool::unwrap(IInputStream &wav, IOutputStream &unwrapped, ResType &actualType) {
    actualType = ResType::Invalid;

    BinaryReader reader(wav);
    size_t filesize = reader.length();
    std::string suffix;

    // Read magic number
    uint32_t magic = reader.readUint32();
    if (magic == 0xc460f3ff) { // WAV in MP3
        actualType = ResType::Wav;
        reader.seek(0x1d6);
    } else if (magic == 0x46464952) { // regular WAV or MP3 in WAV
        // Read subchunks
        reader.skipBytes(8); // chunk size + format
        while (true) {
            std::string subchunkId = reader.readString(4);
            uint32_t subchunkSize = reader.readInt32();
            if (subchunkId == "data") {
                if (subchunkSize == 0) { // MP3 in WAV
                    actualType = ResType::Mp3;
                    break;
                } else { // regular WAV
                    actualType = ResType::Wav;
                    reader.seek(0);
                    break;
                }
            } else {
                reader.skipBytes(subchunkSize);
            }
        }
    } else {
        throw ValidationException("Unsupported audio format");
    }

    int dataSize = static_cast<int>(filesize - reader.position());
    auto data = reader.readBytes(dataSize);
    unwrapped.write(&data[0], data.size());
}

bool AudioTool::isSound(ResType type) {
    return soundFormatOf(type).has_value();
}

std::shared_ptr<AudioClip> AudioTool::decode(IInputStream &sound, ResType type) {
    auto mp3DecoderFactory = Mp3DecoderFactory();
    auto assumed = soundFormatOf(type).value_or(SoundFormat::Wav);
    try {
        auto decoder = openSound(sound, assumed, WavReader::kWholeRun, mp3DecoderFactory);
        return decoder ? AudioClip::decodeWhole(*decoder) : nullptr;
    } catch (const EndOfStreamException &) {
        // It says nothing itself, and what is thrown here is shown.
        throw ValidationException("Sound is cut off");
    }
}

void AudioTool::toPcmWav(const AudioClip &clip, IOutputStream &wav) {
    if (clip.getFrameCount() == 0) {
        throw ValidationException("Sound has no samples");
    }
    const auto format = clip.getFrame(0).format;
    size_t size = 0;
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        if (clip.getFrame(i).format != format) {
            throw ValidationException("Sound changes its channels or its rate on the way");
        }
        size += clip.getFrame(i).samples.size();
    }

    // A clip holds no more than a WAV can say.
    const auto dataSize = static_cast<uint32_t>(size);
    const uint32_t padding = dataSize % 2;
    constexpr uint32_t kFormatSize = 16;
    constexpr uint16_t kPcm = 1;

    BinaryWriter writer(wav);
    writer.writeString("RIFF");
    writer.writeUint32(4 + 8 + kFormatSize + 8 + dataSize + padding);
    writer.writeString("WAVEfmt ");
    writer.writeUint32(kFormatSize);
    writer.writeUint16(kPcm);
    writer.writeUint16(static_cast<uint16_t>(format.channels));
    writer.writeUint32(static_cast<uint32_t>(format.sampleRate));
    writer.writeUint32(static_cast<uint32_t>(format.sampleRate * format.frameSize()));
    writer.writeUint16(static_cast<uint16_t>(format.frameSize()));
    writer.writeUint16(format.type == SampleType::Int16 ? 16 : 8);
    writer.writeString("data");
    writer.writeUint32(dataSize);
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        const auto &samples = clip.getFrame(i).samples;
        wav.writeAll(samples.data(), samples.size());
    }
    if (padding) {
        writer.writeByte(0);
    }
}

bool AudioTool::supports(Operation operation, const std::filesystem::path &input) const {
    return !std::filesystem::is_directory(input) &&
           input.extension().string() == ".wav" &&
           operation == Operation::Unwrap;
}

} // namespace reone
