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

#include "reone/audio/clip.h"

#include "../decodedcache.h"
#include "../types.h"

namespace reone {

class IClock;
class IJobService;

namespace resource {

class IAudioClips {
public:
    virtual ~IAudioClips() = default;

    virtual void clear() = 0;

    /**
     * The clip; none when it is not there, its bytes cannot be read or
     * decoded, or it is too long to hold decoded, which is reported.
     */
    virtual std::shared_ptr<audio::AudioClip> get(const std::string &key) = 0;

    /**
     * The clip, decoded on the background workers rather than here, for a
     * sound too long to decode while the game waits, as music is. Its lookups
     * are made here, the first of them at once, so a clip that is not there
     * is known to be missing as soon as this returns. A clip already decoded
     * is ready at once, and one decoded here is kept as get keeps it.
     */
    virtual std::shared_ptr<audio::IPendingClip> request(const std::string &key) = 0;

    /**
     * The clip opened to be decoded as it plays, for a sound too long to
     * hold decoded. Its lookups are made here, in the sources as they stand,
     * and it reads on from what they opened whatever the sources become.
     * None of its bytes are read here, and it is never kept. None when the
     * clip is not there, or there are no workers to decode it on.
     */
    virtual std::shared_ptr<audio::IncrementalClip> open(const std::string &key) = 0;

    /** Whether an MP3 named \p resRef is there, streamed or not; nothing is decoded. */
    virtual bool hasMp3(const std::string &resRef) = 0;
};

/**
 * Audio clips, read from the streamed audio directories first and from
 * ordinary resources second.
 *
 * The streaming directories are not part of the Odyssey raw lookup order, so
 * they are held separately and consulted explicitly rather than being given a
 * bucket they have no evidence for. Format preference is unchanged: MP3 is
 * still preferred over WAV across both, not within each. A FLAC or an
 * Ogg is preferred to whichever of the two would play, unless that comes from
 * a source above its own, and a FLAC to an Ogg from the same source.
 */
using AudioClipCache = DecodedCache<std::string, audio::AudioClip>;

class AudioClips : public IAudioClips {
public:
    /**
     * \p jobs are the workers a requested clip is decoded on, and \p clock
     * says how long one has been turned away. Without them, as a tool that
     * runs no workers is, a requested clip is decoded where it is asked for.
     * \p mostDecoded is the most a clip got or requested may come to, in
     * bytes of samples.
     */
    AudioClips(IResources &resources, IResources &streamResources, IJobService *jobs = nullptr, IClock *clock = nullptr, size_t mostDecoded = audio::AudioClip::kMostDecodedWhole) :
        _resources(resources),
        _streamResources(streamResources),
        _jobs(jobs),
        _clock(clock),
        _mostDecoded(mostDecoded) {
    }

    void clear() override {
        _objects->clear();
    }

    bool hasMp3(const std::string &resRef) override {
        ResourceId id(resRef, ResType::Mp3);
        return _streamResources.locate(id) || _resources.locate(id);
    }

    std::shared_ptr<audio::AudioClip> get(const std::string &key) override {
        return entry(key).value;
    }

    std::shared_ptr<audio::IPendingClip> request(const std::string &key) override;
    std::shared_ptr<audio::IncrementalClip> open(const std::string &key) override;

    /// The cached clip with the lookups it was read from, for a value built from it.
    const AudioClipCache::Entry &entry(const std::string &key) {
        return _objects->get(key, [this, &key](ResourceReads &reads) {
            return doGet(key, reads);
        });
    }

private:
    IResources &_resources;
    IResources &_streamResources;
    IJobService *_jobs;
    IClock *_clock;
    size_t _mostDecoded;

    /** Shared with the clips being decoded on workers, which keep theirs here when they end, if it is still there. */
    std::shared_ptr<AudioClipCache> _objects {std::make_shared<AudioClipCache>()};

    std::shared_ptr<audio::AudioClip> doGet(const std::string &resRef, ResourceReads &reads);
};

} // namespace resource

} // namespace reone
