/*
 * Copyright (c) 2026 The reone project contributors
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

namespace reone {

namespace audio {

class AudioSource;

/**
 * Keeps the sounds decoded as they play in sound, whatever the thread that
 * plays them is doing. One thread moves each such source on when it next
 * needs it, and sleeps until then: with no such sound playing it does not
 * run at all.
 *
 * It decodes nothing and decides nothing. The workers decode; whoever owns
 * a source plays, pauses, stops and changes it, and learns that it has
 * ended at its own next render.
 */
class IncrementalFeed : boost::noncopyable {
public:
    IncrementalFeed();
    /** Stops the feed, if stop() has not. No source is still fed by then: each holds the feed until it is let go of. */
    ~IncrementalFeed();

    /**
     * Has \p source moved on from now on, and says whether it will be: a
     * feed that was stopped takes no source. The first source starts the
     * thread.
     */
    bool add(AudioSource &source);
    /** Has \p source moved on no more. On return the feed is not in it, and does not come back to it. */
    void remove(AudioSource &source);

    /**
     * Stops the feed for good. On return its thread has ended, no source is
     * moved on any more, and each that was still fed has been told so (see
     * AudioSource::feedStopped). Whoever owns what the sources play through
     * calls it before any of that goes: a source handed out may be kept
     * for longer than its owner lives, and keeps the feed with it, but not
     * the thread. Called a second time, it does nothing.
     *
     * add(), remove() and stop() are for the one thread that owns the sources.
     */
    void stop();

    /** Has every source looked at now: one of them has something to do, or needs it at another time than it said. */
    void wake();
    /**
     * A call that does what wake() does. It can be made from any thread and
     * after the feed is gone, when it does nothing.
     */
    std::function<void()> waker() const;

    /** How many times the thread has looked at its sources. */
    uint64_t passes() const { return _passes; }
    /** How many sources it moves on now. */
    size_t sources() const;

private:
    struct Signal;

    /** Shared with every waker handed out, so that one made late finds something to tell. */
    std::shared_ptr<Signal> _signal;

    /**
     * Held while the thread looks at the sources, each in turn, and while a
     * source is added or removed: a source that has been removed is not
     * being looked at. Taken before a source's own mutex, never after.
     */
    mutable std::mutex _sourcesMutex;
    std::vector<AudioSource *> _sources;
    /** stop() was called: no source is taken. */
    bool _stopped {false};
    std::thread _thread;
    std::atomic<uint64_t> _passes {0};

    void run();
};

} // namespace audio

} // namespace reone
