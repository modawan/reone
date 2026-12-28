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

#include "reone/system/types.h"

#include "types.h"

namespace reone {

class IClock;
class IJobService;
class Job;

namespace audio {

class IAudioDecoder;

class AudioClip : boost::noncopyable {
public:
    struct Frame {
        SampleFormat format;
        ByteBuffer samples;
    };

    /**
     * The most a sound decoded whole may come to, in bytes of samples: 25
     * minutes of 16-bit stereo at 44.1 kHz. The size is a choice. The
     * longest sound of either game comes to 79 MiB at that rate, and would
     * come to 172 MiB at 96 kHz. An IncrementalClip has no such limit.
     */
    static constexpr size_t kMostDecodedWhole = 256 * 1024 * 1024;

    /**
     * A clip of every run \p decoder gives, or of those it gave before
     * \p stop said to stop. All of it is held decoded, which can be many
     * times what it is stored in.
     *
     * @throws ValidationException when the sound comes to more than \p most
     *         bytes of samples; nothing is kept of it
     */
    static std::shared_ptr<AudioClip> decodeWhole(
        IAudioDecoder &decoder,
        const std::function<bool()> &stop = nullptr,
        size_t most = kMostDecodedWhole);

    /** Adds \p frame to the end. A frame with no samples is left out: it has nothing to play. */
    void add(Frame &&frame);

    int getFrameCount() const;
    const Frame &getFrame(int index) const;
    float duration() const { return _duration; }

private:
    float _duration {0};
    std::vector<Frame> _frames;
};

/**
 * A clip still being decoded elsewhere. The thread that plays it asks for it
 * now and then and never waits for it. Letting go of one that has not ended
 * stops its decoding.
 */
class IPendingClip {
public:
    virtual ~IPendingClip() = default;

    /**
     * The clip once decoding has ended: the clip, or null when there is none
     * to play. Nothing while it is still being decoded.
     */
    virtual std::optional<std::shared_ptr<AudioClip>> poll() = 0;
};

/**
 * A sound decoded as it plays, for one too long to hold decoded: what is
 * held of it does not grow with its length.
 *
 * It belongs to the thread that plays it, which never waits for it. That
 * thread says at each render how much sound the device still holds; when
 * that runs low the clip has a worker decode a little more, and the thread
 * takes what the worker made at a later render. Only the worker touches the
 * decoder, and one worker at a time.
 *
 * Amounts are seconds of play: a sound played at a higher pitch is used up
 * faster, and so is decoded further ahead.
 */
class IncrementalClip : boost::noncopyable {
public:
    /** A format the sound may be in. */
    struct Source {
        /**
         * Opens the sound's decoder, with whatever the decoder reads. It runs
         * on a worker. None, or a throw, when the sound cannot be opened.
         */
        std::function<std::unique_ptr<IAudioDecoder>()> open;
        /**
         * Whether a decoder that comes to its end without any sound has
         * decoded silence. The clip then ends with nothing to hear. Otherwise
         * the sound is not in this format, and the next is tried, as it is
         * after a decoder that fails.
         */
        bool silentWhenEmpty {false};
    };

    // The levels below are what is aimed at, in seconds of the sound. Sound
    // comes from a decoder a run at a time and goes to the device a chunk
    // at a time, and neither is cut, so each amount held can be over its
    // level by the piece that brought it there.

    /**
     * How much sound a chunk holds: what goes to the device in one piece. A
     * chunk ends with the run that brings it to this, so it holds this and
     * less than a run more.
     */
    static constexpr float kChunkSeconds = 0.1f;
    /**
     * How much sound the device is filled to. It is given chunks until it
     * holds this, so it holds less than this and a chunk more.
     */
    static constexpr float kDeviceSeconds = 2.0f;
    /** With less than this on the device and waiting to go to it, more is decoded. */
    static constexpr float kRefillBelowSeconds = 1.5f;
    /**
     * What one job is to decode. A job ends with the run that brings it to
     * this. No job is handed over while this much waits to go to the device,
     * so less than two jobs' sound and a run ever waits; while the device
     * takes what waits at each render, as it does unless the sound changes
     * format, it is one job's.
     */
    static constexpr float kJobSeconds = 0.5f;
    /**
     * What the device must hold before the sound starts, and before it
     * starts again after running out, unless no more can come to what it
     * holds: the sound has no more, or goes on in another format.
     */
    static constexpr float kFloorSeconds = 0.5f;
    /**
     * How long a sound that is not heard waits for the workers to have room
     * for it. The number is a choice: music later than this is no longer
     * wanted.
     */
    static constexpr uint64_t kMostMicrosWithoutRoom = 5000000;

    /** A piece of the sound for the device, all of one time through the sound. */
    struct Chunk : AudioClip::Frame {
        /** Which time through the sound it is of: 0 the first, one more each time the sound starts over. */
        int pass {0};
    };

    /**
     * What is held of the sound, by whoever holds it, and what has been
     * done. Each byte held is counted once, where it is.
     */
    struct Stats {
        /** Bytes of the sound as it is stored that its decoder holds, while there is a decoder. */
        size_t inputBytes {0};
        /** Decoded bytes a job has made and the clip has not yet taken in. */
        size_t decodingBytes {0};
        /** Decoded bytes waiting to go to the device. */
        size_t pendingBytes {0};
        /** Bytes in the device's buffers, as the source last said. */
        size_t deviceBytes {0};
        /** All of the above: what the sound holds while it plays. */
        size_t heldBytes() const { return inputBytes + decodingBytes + pendingBytes + deviceBytes; }

        /** Decoded bytes taken for the device since the sound was opened. */
        uint64_t takenBytes {0};
        /** Jobs handed to the workers, taken or not. */
        int jobs {0};
        /** Times the device ran out of the sound while it was playing. */
        int underruns {0};
        /**
         * Seconds the sound was not heard after the device ran out of it, until
         * it played again: from when the device was due to come to the end of
         * what it held, not from when that was seen.
         */
        float silentSeconds {0.0f};
    };

    /**
     * \p sources are tried in order until one gives sound, or is silence.
     * \p clock says how long the workers have had no room.
     */
    IncrementalClip(std::string name, std::vector<Source> sources, IJobService &jobs, IClock &clock);
    /** Closes the clip. */
    ~IncrementalClip();

    /**
     * Takes in what a worker has decoded, if one has finished. A job the
     * workers had no room for is handed over again once they have.
     */
    void poll();
    /** The next chunk for the device, in the order decoded; none when none waits. */
    std::optional<Chunk> take();
    /** Which time through the sound the next chunk is of, or would be. */
    int nextPass() const { return _pending.empty() ? _takenPass : _pending.front().pass; }
    /**
     * Has more decoded when the sound held is running low. \p deviceSeconds
     * is how much sound the device holds, \p pitch how many times its own
     * rate the sound is played at, and \p playing whether the device is
     * playing it: a sound that is not heard waits for the workers only so
     * long.
     *
     * \p deviceSeconds is of sound the device has yet to play. What it has
     * played of the buffer it is on is not there to play through anything.
     *
     * @return how many seconds of play are left before more would be asked
     * for; none when more was asked for, or would not be however far the
     * device plays: a job is in hand, enough waits already, the sound is
     * paused or no more of it is to come
     */
    std::optional<float> refill(float deviceSeconds, float pitch, bool playing);
    /**
     * While paused, nothing more is handed to the workers, a job they had
     * no room for is not handed over again, and the time a sound waits for
     * them does not count. A job that is running goes on and is taken in.
     */
    void setPaused(bool paused);

    /**
     * Has \p tell called each time a job of this sound has finished, and
     * so there may be something to poll(): by a worker, or by whoever
     * shuts the workers down. It may be called after the clip is gone, and
     * must not throw.
     */
    void tellWhenJobFinished(std::function<void()> tell) { _jobFinished = std::move(tell); }

    /** How much sound waits to go to the device, in seconds at the sound's own rate. */
    float pendingSeconds() const { return _pendingSeconds; }
    /** The workers had no room for the sound's job, and are to be asked again. */
    bool turnedAway() const;
    /** No more of the sound will come: it has all been taken, could not be decoded, or the clip was closed. */
    bool ended() const { return _pending.empty() && (_ended || (_atEnd && !_loop)); }
    /**
     * Whether the sound starts over when it ends, which is decided where it
     * is heard and not where it is decoded. \p heard is the time through
     * the sound that is playing.
     *
     * Turned off, the sound ends with that time through: what was decoded
     * past it is dropped. Turned on after the last of the sound was decoded,
     * the sound is decoded from its start again.
     */
    void setLooping(bool loop, int heard);
    /** How many bytes the device's buffers hold of the sound: theirs, counted here with the rest. */
    void deviceHolds(size_t bytes) { _deviceBytes = bytes; }
    /**
     * Lets go of the sound. A job still running is told to stop and what it
     * decoded is never taken; nothing waits afterwards.
     */
    void close();

    /**
     * The device plays the sound and has \p seconds of it yet to play, at the
     * pace it plays: when it is due to run out, if nothing more reaches it.
     */
    void devicePlaysFor(float seconds);
    /** The device ran out of the sound while it was playing. */
    void underran();
    /** The sound plays again after running out. */
    void recovered();

    const std::string &name() const { return _name; }
    Stats stats() const;

private:
    struct Decoding;
    struct Decoded;

    std::string _name;
    IJobService &_jobs;
    IClock &_clock;

    /** The sources and the decoder: a job's alone while it runs. */
    std::shared_ptr<Decoding> _decoding;
    std::shared_ptr<Job> _job;
    std::function<void()> _jobFinished;
    /** What the job in hand was asked for, to ask again if it was turned away. */
    float _jobSeconds {0.0f};

    std::deque<Chunk> _pending;
    float _pendingSeconds {0.0f};
    size_t _deviceBytes {0};
    /** The time through the sound of the last chunk taken. */
    int _takenPass {0};
    bool _loop {false};
    /** Nothing after this time through the sound is given out. */
    std::optional<int> _lastPass;
    /** All of the sound that plays has been decoded. The decoder is kept, to start over if looping is turned on. */
    bool _atEnd {false};
    /** The next job starts the sound over before it decodes. */
    bool _startOver {false};
    /** No more will come, whatever is asked. */
    bool _ended {false};
    bool _paused {false};
    /** When the workers first had no room for the sound while it was not heard. */
    std::optional<uint64_t> _starvedAt;
    /** When the device, as last seen playing, is to come to the end of what it holds. */
    std::optional<uint64_t> _dueOutAt;
    /** When the device ran out of the sound, as near as is known. */
    std::optional<uint64_t> _underranAt;
    Stats _stats;

    void submit();
    void end();
    void startOverIfLooping();
};

} // namespace audio

} // namespace reone
