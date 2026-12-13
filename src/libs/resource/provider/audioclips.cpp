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
#include "reone/audio/format/opener.h"
#include "reone/resource/resources.h"
#include "reone/resource/typeutil.h"
#include "reone/system/logutil.h"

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

namespace {

struct ClipFormat {
    ResType type;
    AudioContainer assumed;
};

// A clip is looked for in these formats, in this order: formats of one clip,
// not sources of one resource. The games ship no Ogg or FLAC, so one of
// those is there only because a mod added it to replace the clip, and goes
// first. MP3 is preferred over WAV as before.
//
// A resource is decoded by what its bytes hold, not by its type: mods name
// an MP3 or an Ogg .wav. Its type only decides what to try when the bytes
// are not recognised.
constexpr ClipFormat kClipFormats[] {
    {ResType::Ogg, AudioContainer::Vorbis},
    {ResType::Flac, AudioContainer::Flac},
    {ResType::Mp3, AudioContainer::Mp3},
    {ResType::Wav, AudioContainer::Wav}};

std::shared_ptr<AudioClip> decodeClip(const std::string &resRef, ResType type, Resource &res, AudioContainer assumed) {
    try {
        auto decoder = openAudio(std::move(res.data), assumed);
        return decoder ? AudioClip::decodeWhole(*decoder) : nullptr;
    } catch (const std::exception &e) {
        // A damaged or unsupported file can fail anywhere in a decoder: a
        // validation, the end of its data, a size no buffer can hold. Any of
        // these gives no clip from this format.
        warn(str(boost::format("Audio clip %s.%s cannot be decoded: %s") % resRef % getExtByResType(type) % e.what()));
        return nullptr;
    }
}

} // namespace

std::shared_ptr<AudioClip> AudioClips::doGet(const std::string &resRef, ResourceReads &reads) {
    bool streamedFailed = false;
    bool fromStreams = false;
    // The next format is tried whenever one gave no clip, whether it is
    // missing, unreadable, not decodable or decodes to nothing. What the
    // original games do with a damaged audio file has not been observed, so
    // this claims nothing of them.
    for (auto &format : kClipFormats) {
        auto res = findClipData(resRef, format.type, reads, streamedFailed, fromStreams);
        if (!res) {
            continue;
        }
        auto clip = decodeClip(resRef, format.type, *res, format.assumed);
        if (clip && clip->getFrameCount() > 0) {
            return clip;
        }
        // A streamed copy that gives no clip has failed to give it, as one
        // that cannot be read has.
        streamedFailed = streamedFailed || fromStreams;
    }
    return nullptr;
}

} // namespace resource

} // namespace reone
