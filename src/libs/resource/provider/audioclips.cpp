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

#include "reone/resource/provider/audioclips.h"

#include "reone/audio/clip.h"
#include "reone/audio/format/mp3decoder.h"
#include "reone/audio/format/wavreader.h"
#include "reone/resource/resources.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::audio;

namespace reone {

namespace resource {

std::optional<Resource> AudioClips::findClipData(const std::string &resRef, ResType type, ResourceReads &reads, bool &streamedFailed, bool &fromStreams) {
    auto id = ResourceId(resRef, type);
    // The streaming directories answer for a streamed asset before the ordinary
    // sources do. The traced engine reaches them by path rather than through
    // raw lookup, so the streaming location is authoritative for what it holds,
    // and retail relies on it: a K2 installation ships hundreds of voice lines
    // in both StreamVoice and the key tables, and the streamed copy is the one
    // that must play.
    //
    // This is the streaming subsystem's own rule, not a bucket. It does mean an
    // ordinary source cannot shadow a streamed asset of the same name, which
    // should be revisited if audio moves onto a path provider.
    //
    // A streamed copy that is there and cannot be read is therefore not
    // answered by an ordinary copy: that would play the copy the streaming
    // location exists to keep from playing. Once the streaming location has
    // failed to give a clip, the ordinary sources are not asked for it in
    // any format.
    auto streamed = reads.read(_streamResources, id);
    streamedFailed = streamedFailed || streamed.unreadable;
    fromStreams = streamed.resource.has_value();
    if (streamed.resource || streamedFailed) {
        return std::move(streamed.resource);
    }
    return reads.find(_resources, id);
}

std::shared_ptr<AudioClip> AudioClips::doGet(const std::string &resRef, ResourceReads &reads) {
    std::shared_ptr<AudioClip> clip;
    bool streamedFailed = false;
    bool fromStreams = false;
    auto m3pRes = findClipData(resRef, ResType::Mp3, reads, streamedFailed, fromStreams);
    if (m3pRes) {
        auto decoder = Mp3Decoder(std::move(m3pRes->data));
        auto decoded = AudioClip::decodeWhole(decoder);
        if (decoded->getFrameCount() > 0) {
            clip = std::move(decoded);
        } else {
            // A streamed MP3 that decodes to nothing has failed to give the
            // clip, as one that cannot be read has.
            streamedFailed = streamedFailed || fromStreams;
        }
    }
    // A clip is looked for as an MP3 and then as a WAV: two formats of one
    // clip, not two sources of one resource. The WAV is tried whenever the
    // MP3 gave no clip, whether it is missing, unreadable or does not decode.
    // What the original games do with a damaged audio file has not been
    // observed, so this claims nothing of them.
    if (!clip) {
        auto wavRes = findClipData(resRef, ResType::Wav, reads, streamedFailed, fromStreams);
        if (wavRes) {
            auto stream = MemoryInputStream(wavRes->data);
            auto mp3DecoderFactory = Mp3DecoderFactory();
            auto reader = WavReader(stream, mp3DecoderFactory);
            if (auto decoder = reader.load()) {
                clip = AudioClip::decodeWhole(*decoder);
            }
        }
    }
    return clip;
}

} // namespace resource

} // namespace reone
