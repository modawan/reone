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

#include "reone/audio/format/wavwriter.h"

#include "reone/system/binarywriter.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/output.h"

namespace reone {

namespace audio {

void writePcmWav(const AudioClip &clip, IOutputStream &out) {
    if (clip.getFrameCount() == 0) {
        throw ValidationException("WAV: a clip with no samples cannot be written");
    }
    const SampleFormat format = clip.getFrame(0).format;
    uint64_t dataSize = 0;
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        const auto &run = clip.getFrame(i);
        if (run.format != format) {
            throw ValidationException("WAV: a clip whose format changes part-way cannot be written");
        }
        dataSize += run.samples.size();
    }
    // The RIFF size counts the 36 header bytes after it, and a data chunk of
    // odd size is followed by a pad byte.
    const uint32_t pad = dataSize % 2;
    if (dataSize + pad + 36 > std::numeric_limits<uint32_t>::max()) {
        throw ValidationException("WAV: a clip too long for a RIFF size cannot be written");
    }
    const uint16_t bitsPerSample = format.type == SampleType::Int16 ? 16 : 8;
    const uint16_t blockAlign = static_cast<uint16_t>(format.frameSize());

    BinaryWriter writer(out);
    writer.writeString("RIFF");
    writer.writeUint32(static_cast<uint32_t>(36 + dataSize + pad));
    writer.writeString("WAVE");
    writer.writeString("fmt ");
    writer.writeUint32(16);
    writer.writeUint16(1); // PCM
    writer.writeUint16(static_cast<uint16_t>(format.channels));
    writer.writeUint32(static_cast<uint32_t>(format.sampleRate));
    writer.writeUint32(static_cast<uint32_t>(format.sampleRate) * blockAlign);
    writer.writeUint16(blockAlign);
    writer.writeUint16(bitsPerSample);
    writer.writeString("data");
    writer.writeUint32(static_cast<uint32_t>(dataSize));
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        writer.write(clip.getFrame(i).samples);
    }
    if (pad) {
        writer.writeByte(0);
    }
}

} // namespace audio

} // namespace reone
