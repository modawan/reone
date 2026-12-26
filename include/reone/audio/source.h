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

#include "clip.h"
#include "types.h"

namespace reone {

namespace audio {

class IncrementalFeed;
class IPendingClip;

/** The most one of the device's buffers can hold, in bytes: it is told how much in an int. */
constexpr size_t kMostBufferSize = std::numeric_limits<int>::max();

/**
 * How many bytes of samples \p clip comes to, where one buffer can hold them
 * all. None where its frames are not all of one format and rate, or come to
 * more than \p most.
 */
std::optional<size_t> sizeInOneBuffer(const AudioClip &clip, size_t most = kMostBufferSize);

class AudioSource : boost::noncopyable {
public:
    AudioSource(std::shared_ptr<AudioClip> clip,
                float gain = 1.0f,
                bool loop = false,
                std::optional<glm::vec3> position = std::nullopt) :
        _stream(std::move(clip)),
        _gain(gain),
        _loop(loop),
        _position(std::move(position)) {
    }

    /**
     * A source of a clip still being decoded. Until the clip comes it counts
     * as playing, paused or stopped as asked, and nothing is heard; it is
     * heard from the start once the clip comes, unless it was paused or
     * stopped meanwhile. One whose decoding gives nothing to play ends.
     */
    AudioSource(std::shared_ptr<IPendingClip> pending,
                float gain = 1.0f,
                bool loop = false,
                std::optional<glm::vec3> position = std::nullopt) :
        _pending(std::move(pending)),
        _gain(gain),
        _loop(loop),
        _position(std::move(position)) {
    }

    /**
     * A source of a sound decoded as it plays. It counts as playing from
     * when it is played, and is heard once the device holds enough of it to
     * start on. It ends when the last of the sound has played, or when the
     * sound could not be decoded.
     *
     * \p feed moves it on from init() until it is let go of, so that it
     * plays whatever the thread that owns it is doing. With no feed, its
     * owner moves it on by calling service().
     */
    AudioSource(std::shared_ptr<IncrementalClip> clip,
                std::shared_ptr<IncrementalFeed> feed,
                float gain = 1.0f,
                bool loop = false,
                std::optional<glm::vec3> position = std::nullopt);

    ~AudioSource() { deinit(); }

    /**
     * Prepares the sound. A clip that one buffer can hold goes into it whole
     * and plays on the device's clock; any other clip is streamed a few
     * frames at a time. A clip with no frames is not prepared,
     * and the source never plays. A clip still being decoded is prepared
     * when it comes.
     */
    void init();
    /**
     * Takes a clip still being decoded once it comes, and refills a stream's
     * queue with the sound that follows. A stream that ran out of queued sound
     * since the last refill, because the frame came late, plays on from where
     * it ran out.
     *
     * A sound decoded as it plays is not moved on here. Here its owner
     * learns that it has ended: until then it counts as playing, however
     * long ago the device played the last of it.
     */
    void render();
    /**
     * Moves a sound decoded as it plays on: takes back the buffers the
     * device has played, fills the device up from what has been decoded,
     * asks for more, and starts the device on the sound when it holds
     * enough of it. The source's feed calls it, from its own thread, while
     * the thread that owns the source plays, pauses, stops or changes it.
     *
     * @return in how many seconds the sound next needs this, as things
     * stand: the device will have played far enough for more to be asked
     * for or given to it, or will have come to the end of what it holds, or
     * the workers are to be asked again. None when it needs it only once
     * something else has happened: a job of its sound has finished, or the
     * source was played, paused, gone on with, stopped or changed.
     */
    std::optional<float> service();
    /**
     * For the feed: it has been stopped for good and moves the source on no
     * more. The sound is closed, the device stopped, and the source counts
     * as ended at its owner's next render. Called on the thread that owns
     * the source.
     */
    void feedStopped();

    void play();
    void stop();
    /** Pauses a playing source; resume() continues it. */
    void pause();
    /**
     * Continues a paused source, or starts one that was created paused. A
     * source that was stopped, cancelled or has ended is left as it is.
     */
    void resume();
    /** Counts the source as playing without starting it; resume() starts it. */
    void startPaused();
    /**
     * Tells the source that it played on for \p seconds more on a device that
     * is not there, which holds it where it is. One that plays once ends when
     * it would have. A source whose length is not known waits.
     */
    void goUnheard(float seconds);
    /** The device is there again: a source that went unheard goes on from where it would be by now. */
    void catchUp();

    void setPosition(glm::vec3 position);
    /**
     * Sets whether the source starts again from the beginning when it ends,
     * also while it plays: what counts is how it is set when the end is
     * heard.
     */
    void setLooping(bool loop);
    /** Scales the gain the source was created with; used to fade it out. */
    void setGainScale(float scale);
    /**
     * Sets the distances a positional source falls off over: full volume
     * within \p fullVolumeDistance of the listener, falling off with the
     * inverse of the distance beyond it, and not played beyond
     * \p cutoffDistance.
     */
    void setDistances(float fullVolumeDistance, float cutoffDistance);
    /** Plays the source at \p pitch times its own rate, which raises or lowers its pitch. */
    void setPitch(float pitch);
    /** Replaces the gain the source was created with, keeping its fade. */
    void setGain(float gain);

    /**
     * Marks the source as its owner's, which keeps it and may play it again,
     * rather than fire-and-forget. A full priority group that interrupts stops
     * an owned one-shot; a fire-and-forget one plays out.
     */
    void setOwned(bool owned) { _owned = owned; }

    bool isPlaying() const { return _playing; }
    bool isOwned() const { return _owned; }
    /** The OpenAL source's name; 0 until init. */
    uint32_t alSource() const { return _source; }
    /** Where the source plays; none for a 2D source. */
    const std::optional<glm::vec3> &position() const { return _position; }
    /** Whether the source plays its clip over and over. */
    bool isLooping() const { return _loop; }
    /**
     * Whether the source is within the distance it is played to from a
     * listener at \p listener. A source that isn't positional, or has no
     * distances, always is.
     */
    bool isWithinRange(const glm::vec3 &listener) const;
    /**
     * Whether a positional sound at \p position, not played beyond
     * \p cutoffDistance, is within range of a listener at \p listener.
     */
    static bool isWithinRange(const glm::vec3 &position, float cutoffDistance, const glm::vec3 &listener);

    /** How long the clip lasts; 0 while it is still being decoded, and for a sound decoded as it plays. */
    float duration() const;
    /**
     * Whether the sound has reached the device: a clip decoded whole once it is
     * there and lasts any time, a sound decoded as it plays once the device has
     * started on it. It stays so once the source is stopped.
     */
    bool hasStartedSounding() const;

    /** How much of a sound decoded as it plays the device holds, in bytes of samples. */
    size_t deviceBytes() const;
    /** What is held of a sound decoded as it plays, and what has been done with it. */
    IncrementalClip::Stats incrementalStats() const;

private:
    /** The clip; none while it is still being decoded. */
    std::shared_ptr<AudioClip> _stream;
    /** The clip still being decoded; none once it has come, or the source was stopped. */
    std::shared_ptr<IPendingClip> _pending;
    float _gain;
    /** The fade applied over the gain. */
    float _gainScale {1.0f};
    bool _loop;
    std::optional<glm::vec3> _position;
    /** Beyond this distance from the listener the source is not played; none when it has no distances. */
    std::optional<float> _cutoffDistance;

    bool _inited {false};
    bool _owned {false};
    bool _playing {false};
    /** Paused, or created paused, and not resumed since. */
    bool _paused {false};

    /** How much of the clip has gone by unheard since the device was lost. */
    float _unheardSeconds {0.0f};

    std::vector<uint32_t> _buffers;
    bool _streaming {false};
    uint32_t _source {0};
    int _nextFrame {0};
    int _nextBuffer {0};

    bool _playingDirty {false};
    bool _positionDirty {false};

    /** A device buffer of a sound decoded as it plays, and the chunk it holds. */
    struct QueuedChunk {
        uint32_t buffer {0};
        float seconds {0.0f};
        size_t bytes {0};
        /** Which time through the sound it is of. */
        int pass {0};
    };

    /** The sound decoded as it plays; none for any other source. */
    std::shared_ptr<IncrementalClip> _incremental;
    /**
     * Held by whoever moves such a sound on or changes how it plays, for as
     * long as that takes: the sound itself, all that is kept here of what
     * the device holds of it, and whether the source plays or is paused.
     * Nothing is waited for while it is held.
     */
    mutable std::mutex _incrementalMutex;
    /** What moves the sound on; none when its owner does. */
    std::shared_ptr<IncrementalFeed> _feed;
    /** The feed moves the source on: it took it at init() and the source has not left it. Read and written by the owner's thread. */
    bool _fed {false};
    /**
     * The sound has ended: its last has played, it could not be decoded, or
     * the device does not play it. The source counts as playing until its
     * owner's next render.
     */
    bool _over {false};
    /** Times running the device was started on the sound and did not play. */
    int _startsNotTaken {0};
    float _pitch {1.0f};
    /** What the device holds of the sound and has not played, oldest first. */
    std::deque<QueuedChunk> _queued;
    float _queuedSeconds {0.0f};
    size_t _queuedBytes {0};
    /** The format of what is queued: the device takes no other until it holds nothing. */
    SampleFormat _queuedFormat;
    /** A chunk in another format, kept until the device holds nothing. */
    std::optional<IncrementalClip::Chunk> _nextFormat;
    /** Buffers the device no longer plays, to fill again. They hold their chunk until then. */
    std::vector<QueuedChunk> _freeBuffers;
    size_t _freeBytes {0};
    /** The device was found to have played out all it held, and no render has yet seen to that. */
    bool _playedOut {false};
    /** The device ran out of the sound and has not started on it again. */
    bool _ranOut {false};
    /** The device has started on the sound decoded as it plays. */
    bool _sounded {false};

    void deinit();
    /** Gives the clip to the OpenAL source: whole in one buffer, or the first frames queued. */
    void attachClip();
    /**
     * Takes the clip being decoded if it has come, and starts it unless the
     * source is paused or stopped.
     *
     * @return whether the source has its clip now
     */
    bool takePendingClip();
    /** Sets the source's gain from its own, its group's and its fade. */
    void applyGain();
    /** Holds _incrementalMutex if the source is of a sound decoded as it plays; any other source has no need of it. */
    std::unique_lock<std::mutex> lockIncremental() const;
    /**
     * Takes back the buffers the device has played: all of them from one
     * that has stopped, which is then put back to its start.
     *
     * @return the device's state as it was found
     */
    int takeBackPlayed();
    /** Pauses the source or goes on with it, as far as that is kept here, and tells a sound decoded as it plays. */
    void setPaused(bool paused);
    /** Takes everything back from the device, and gives it again what is still queued. It is left at its start. */
    void giveQueueAgain();
    /** Takes back what the device holds of a later time through the sound than \p pass, and plays on from where it was. */
    void takeBackAfter(int pass);
    void freeBuffer(const QueuedChunk &chunk);
    /** What service() does, with _incrementalMutex held. */
    std::optional<float> moveOn();
    /** Gives the device sound until it has its level yet to play, \p played being how far it is into the buffer it plays. With _incrementalMutex held. */
    void giveSound(float played);
    /** Has the feed look at the source now: it was played, paused, gone on with or changed. Called with _incrementalMutex let go. */
    void wakeFeed();
    /** Takes the source out of the feed: it has ended or was stopped, and has no more use of being moved on. Called with _incrementalMutex let go. */
    void leaveFeed();
};

} // namespace audio

} // namespace reone
