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
#include "reone/audio/format/opener.h"
#include "reone/audio/format/wavreader.h"
#include "reone/resource/resources.h"
#include "reone/system/clock.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/jobs.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::audio;

namespace reone {

namespace resource {

namespace {

/** A clip's bytes, read and ready to decode, and the format their resource type gives. */
struct ClipBytes {
    SoundFormat format {SoundFormat::Wav};
    ByteBuffer data;
};

/**
 * Decodes a clip's bytes as what they hold, which their format decides only
 * where they say nothing clear. It touches nothing else, so it runs on any
 * thread. It gives up between frames once \p stop says the clip is no longer
 * wanted. A clip of more than \p mostDecoded bytes of samples is refused.
 */
std::shared_ptr<AudioClip> decodeClip(ClipBytes bytes, size_t mostDecoded, const std::function<bool()> &stop = nullptr) {
    auto stream = MemoryInputStream(bytes.data);
    auto mp3DecoderFactory = Mp3DecoderFactory();
    // A run is decoded before it can be counted, so no run alone is to come
    // to more than the clip may. A run size is how much of a WAV goes into a
    // run, and IMA ADPCM comes to up to four times as much decoded.
    const auto runSize = static_cast<uint32_t>(std::min<size_t>(mostDecoded / 4, WavReader::kWholeRun));
    auto decoder = openSound(stream, bytes.format, runSize, mp3DecoderFactory);
    return decoder ? AudioClip::decodeWhole(*decoder, stop, mostDecoded) : nullptr;
}

std::optional<Resource> findClipData(IResources &resources, IResources &streamResources, const std::string &resRef, ResType type, ResourceReads &reads, bool &streamedFailed, bool &fromStreams) {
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
    auto streamed = reads.read(streamResources, id);
    streamedFailed = streamedFailed || streamed.unreadable;
    fromStreams = streamed.resource.has_value();
    if (streamed.resource || streamedFailed) {
        return std::move(streamed.resource);
    }
    return reads.find(resources, id);
}

/**
 * Looks for a clip as an MP3 and then as a WAV: two formats of one clip, not
 * two sources of one resource. The WAV is tried whenever the MP3 gave no
 * clip, whether it is missing, unreadable or does not decode. What the
 * original games do with a damaged audio file has not been observed, so this
 * claims nothing of them.
 *
 * The lookups are made on the thread that owns the resources. The bytes they
 * read can be decoded anywhere, and the lookup goes on from what they decoded
 * to.
 */
class ClipLookup {
public:
    ClipLookup(std::string resRef, IResources &resources, IResources &streamResources) :
        _resRef(std::move(resRef)),
        _resources(resources),
        _streamResources(streamResources) {
    }

    /** Reads the bytes to decode next; none once the lookup has ended. */
    std::optional<ClipBytes> next(ResourceReads &reads) {
        if (_stage == Stage::Mp3) {
            if (auto mp3 = findClipData(_resources, _streamResources, _resRef, ResType::Mp3, reads, _streamedFailed, _fromStreams)) {
                return ClipBytes {SoundFormat::Mp3, std::move(mp3->data)};
            }
            _stage = Stage::Wav;
        }
        if (_stage == Stage::Wav) {
            if (auto wav = findClipData(_resources, _streamResources, _resRef, ResType::Wav, reads, _streamedFailed, _fromStreams)) {
                return ClipBytes {SoundFormat::Wav, std::move(wav->data)};
            }
            _stage = Stage::Done;
        }
        return std::nullopt;
    }

    /** Goes on from what the bytes next() read decoded to. */
    void decoded(std::shared_ptr<AudioClip> clip) {
        if (_stage == Stage::Mp3 && (!clip || clip->getFrameCount() == 0)) {
            // A streamed MP3 that decodes to nothing has failed to give the
            // clip, as one that cannot be read has.
            _streamedFailed = _streamedFailed || _fromStreams;
            _stage = Stage::Wav;
            return;
        }
        _clip = std::move(clip);
        _stage = Stage::Done;
    }

    bool ended() const { return _stage == Stage::Done; }

    /** The clip once the lookup has ended; null when there is none. */
    const std::shared_ptr<AudioClip> &clip() const { return _clip; }

private:
    enum class Stage {
        Mp3,
        Wav,
        Done
    };

    std::string _resRef;
    IResources &_resources;
    IResources &_streamResources;

    Stage _stage {Stage::Mp3};
    bool _streamedFailed {false};
    bool _fromStreams {false};
    std::shared_ptr<AudioClip> _clip;
};

/** A clip already decoded, or known to be missing. */
class DecodedClip : public IPendingClip {
public:
    explicit DecodedClip(std::shared_ptr<AudioClip> clip) :
        _clip(std::move(clip)) {
    }

    std::optional<std::shared_ptr<AudioClip>> poll() override { return _clip; }

private:
    std::shared_ptr<AudioClip> _clip;
};

/**
 * A clip whose bytes are decoded on workers. Each step's lookups are made as
 * the playing thread polls, all of them in the sources as they stood when the
 * clip was asked for: a lookup made after a source has changed would answer
 * for another clip than the lookups before it. The clip is kept in the cache
 * once the lookup has ended, while the cache is there and the sources would
 * still answer as they did.
 */
class PendingClip : public IPendingClip, boost::noncopyable {
public:
    PendingClip(std::string key, IResources &resources, IResources &streamResources, std::weak_ptr<AudioClipCache> cache, IJobService &jobs, IClock &clock, size_t mostDecoded) :
        _key(key),
        _resources(resources.detached({})),
        _streamResources(streamResources.detached({})),
        _lookup(std::move(key), *_resources, *_streamResources),
        _cache(std::move(cache)),
        _jobs(jobs),
        _clock(clock),
        _mostDecoded(mostDecoded) {
        // Every lookup the clip can be made from, as the sources answer now.
        for (auto type : {ResType::Mp3, ResType::Wav}) {
            _reads.locate(streamResources, ResourceId(_key, type));
            _reads.locate(resources, ResourceId(_key, type));
        }
    }

    ~PendingClip() override {
        if (_job && !_job->finished()) {
            _jobs.cancel(_job);
        }
    }

    std::optional<std::shared_ptr<AudioClip>> poll() override {
        if (_ended) {
            return _lookup.clip();
        }
        if (_job) {
            if (!_job->finished()) {
                return std::nullopt;
            }
            if (_job->state() == JobState::Refused && waitsForRoom()) {
                return std::nullopt;
            }
            auto job = std::move(_job);
            switch (job->state()) {
            case JobState::Done:
                _lookup.decoded(std::move(job->value()));
                break;
            case JobState::Failed:
                // Bytes that cannot be decoded give no clip, as bytes that
                // decode to nothing do.
                error("Audio clip " + _key + " not decoded: " + job->failureMessage(), LogChannel::Audio);
                _lookup.decoded(nullptr);
                break;
            default:
                // No worker took it, so the clip is not known to be missing:
                // there is nothing to play, and nothing is kept.
                warn("Audio clip " + _key + " not decoded: no worker took it", LogChannel::Audio);
                _ended = true;
                _bytes.reset();
                return std::shared_ptr<AudioClip>();
            }
            _bytes.reset();
        }
        if (!_lookup.ended()) {
            R_PROFILE_ZONE("read audio clip");
            R_PROFILE_ZONE_NAME(_key);
            if (auto bytes = _lookup.next(_lookups)) {
                decode(std::move(*bytes));
                return std::nullopt;
            }
        }
        _ended = true;
        if (auto cache = _cache.lock()) {
            cache->insert(_key, AudioClipCache::Entry {_lookup.clip(), std::move(_reads)});
        }
        return _lookup.clip();
    }

private:
    std::string _key;
    /** The sources as they stood when the clip was asked for. */
    std::unique_ptr<IResources> _resources;
    std::unique_ptr<IResources> _streamResources;
    ClipLookup _lookup;
    std::weak_ptr<AudioClipCache> _cache;
    IJobService &_jobs;
    IClock &_clock;
    size_t _mostDecoded;

    /** What the sources the clip was asked of answered then, for the cache. */
    ResourceReads _reads;
    /** The lookups made in the sources as they stood, which go no further. */
    ResourceReads _lookups;
    std::shared_ptr<JobOf<std::shared_ptr<AudioClip>>> _job;
    /** The bytes the job decodes, kept while it may have to be handed over again. */
    std::shared_ptr<ClipBytes> _bytes;
    /** When the workers first turned the job away, by the clock; none while they have not. */
    std::optional<uint64_t> _refusedAt;
    bool _ended {false};

    // How long the workers may have no room for a clip before it is given
    // up: music that started later than this would no longer be wanted.
    static constexpr uint64_t kMostMicrosWithoutRoom = 5000000;

    // Music is asked for as it is to be heard, so the game is waiting for it.
    void decode(ClipBytes bytes) {
        _bytes = std::make_shared<ClipBytes>(std::move(bytes));
        _refusedAt.reset();
        submit();
    }

    // The workers had no room for the job. The clip is still wanted while it
    // is polled, so it waits for room, from the first time it was turned
    // away until it has waited long enough, and is handed over again once
    // the workers say they have some. Whether it is taken then is theirs to
    // say: room seen here may be gone by the time the job reaches them.
    // Workers that have shut down will never have room.
    bool waitsForRoom() {
        const auto stats = _jobs.stats();
        if (!stats.accepting || _clock.micros() - *_refusedAt >= kMostMicrosWithoutRoom) {
            return false;
        }
        if (stats.room[static_cast<int>(JobPriority::Demand)]) {
            submit();
        }
        return true;
    }

    void submit() {
        JobRequest request;
        request.name = "Decode audio clip " + _key;
        request.priority = JobPriority::Demand;
        _job = submitJob(_jobs, std::move(request), [bytes = _bytes, mostDecoded = _mostDecoded](const JobContext &context) {
            // A source stopped while its music decodes gives the worker back.
            return decodeClip(std::move(*bytes), mostDecoded, [&context]() { return context.cancelled(); });
        });
        if (_job->state() == JobState::Refused && !_refusedAt) {
            _refusedAt = _clock.micros();
        }
    }
};

/**
 * Decodes a clip's bytes on the thread that asks for the clip. Bytes refused
 * as cut off, as a form not read or as too much to hold decoded give no clip
 * and are reported, as bytes a worker cannot decode are. Any other failure is
 * not the bytes' and is the caller's.
 */
std::shared_ptr<AudioClip> decodeClipHere(ClipBytes bytes, size_t mostDecoded, const std::string &resRef) {
    try {
        return decodeClip(std::move(bytes), mostDecoded);
    } catch (const EndOfStreamException &) {
        error("Audio clip " + resRef + " not decoded: cut off", LogChannel::Audio);
    } catch (const ValidationException &e) {
        error("Audio clip " + resRef + " not decoded: " + e.what(), LogChannel::Audio);
    }
    return nullptr;
}

} // namespace

std::shared_ptr<IPendingClip> AudioClips::request(const std::string &key) {
    if (!_jobs || !_clock) {
        return std::make_shared<DecodedClip>(get(key));
    }
    if (auto entry = _objects->find(key)) {
        return std::make_shared<DecodedClip>(entry->value);
    }
    auto pending = std::make_shared<PendingClip>(key, _resources, _streamResources, _objects, *_jobs, *_clock, _mostDecoded);
    pending->poll();
    return pending;
}

namespace {

/** A resource opened to be read by range, read as a stream. */
class ResourceBytesStream : public IInputStream {
public:
    explicit ResourceBytesStream(std::shared_ptr<const IResourceBytes> bytes) :
        _bytes(std::move(bytes)),
        _length(static_cast<size_t>(_bytes->size())) {
    }

    void seek(int64_t offset, SeekOrigin origin) override {
        if (origin == SeekOrigin::Begin) {
            _position = static_cast<size_t>(offset);
        } else if (origin == SeekOrigin::Current) {
            _position += offset;
        } else {
            _position = _length - offset;
        }
    }

    int readByte() override {
        char byte;
        return read(&byte, 1) == 1 ? static_cast<unsigned char>(byte) : -1;
    }

    int read(char *buf, int len) override {
        // A seek may leave the position past the end, where nothing is left.
        size_t left = _position < _length ? _length - _position : 0;
        size_t count = std::min(left, static_cast<size_t>(len));
        if (count > 0) {
            _bytes->readAt(_position, buf, count);
            _position += count;
        }
        return static_cast<int>(count);
    }

    size_t position() override { return _position; }
    size_t length() override { return _length; }

private:
    std::shared_ptr<const IResourceBytes> _bytes;
    size_t _length;
    size_t _position {0};
};

/** A decoder with the stream it reads, which it keeps as long as it lives. */
class OpenedClipDecoder : public IAudioDecoder, boost::noncopyable {
public:
    OpenedClipDecoder(std::shared_ptr<const IResourceBytes> bytes, SoundFormat format) :
        _stream(std::move(bytes)) {
        // PCM is read, and a FLAC given, in runs of about this many bytes.
        // The size is a choice.
        static constexpr uint32_t kRunSize = 16 * 1024;
        auto mp3DecoderFactory = Mp3DecoderFactory();
        _decoder = openSound(_stream, format, kRunSize, mp3DecoderFactory);
        if (!_decoder) {
            throw std::runtime_error("WAV holds no sound");
        }
    }

    std::optional<AudioClip::Frame> decode() override { return _decoder->decode(); }
    size_t inputBytes() const override { return _decoder->inputBytes(); }
    void rewind() override { _decoder->rewind(); }

private:
    ResourceBytesStream _stream;
    std::unique_ptr<IAudioDecoder> _decoder;
};

} // namespace

std::shared_ptr<IncrementalClip> AudioClips::open(const std::string &key) {
    if (!_jobs || !_clock) {
        return nullptr;
    }
    // The MP3 and then the WAV, each from where find would take it. A
    // streamed MP3 is not answered by an ordinary WAV: if it gives no sound,
    // the streaming location has failed to give the clip.
    ResourceReads reads;
    std::vector<IncrementalClip::Source> sources;
    bool streamedFailed = false;
    bool streamedMp3 = false;
    for (auto format : {SoundFormat::Mp3, SoundFormat::Wav}) {
        ResourceId id(key, format == SoundFormat::Mp3 ? ResType::Mp3 : ResType::Wav);
        auto streamed = reads.open(_streamResources, id);
        streamedFailed = streamedFailed || streamed.unreadable;
        auto opened = std::move(streamed.resource);
        if (opened) {
            streamedMp3 = streamedMp3 || format == SoundFormat::Mp3;
        } else if (!streamedFailed && !streamedMp3) {
            opened = reads.open(_resources, id).resource;
        }
        if (opened) {
            sources.push_back([bytes = std::move(opened->bytes), format]() {
                return std::make_unique<OpenedClipDecoder>(bytes, format);
            });
        }
    }
    if (sources.empty()) {
        return nullptr;
    }
    return std::make_shared<IncrementalClip>(key, std::move(sources), *_jobs, *_clock);
}

std::shared_ptr<AudioClip> AudioClips::doGet(const std::string &resRef, ResourceReads &reads) {
    R_PROFILE_ZONE("read audio clip");
    R_PROFILE_ZONE_NAME(resRef);
    ClipLookup lookup(resRef, _resources, _streamResources);
    while (auto bytes = lookup.next(reads)) {
        lookup.decoded(decodeClipHere(std::move(*bytes), _mostDecoded, resRef));
    }
    return lookup.clip();
}

} // namespace resource

} // namespace reone
