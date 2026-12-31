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

#include "reone/audio/feed.h"

#include "reone/audio/source.h"
#include "reone/system/threadutil.h"

namespace reone {

namespace audio {

struct IncrementalFeed::Signal {
    std::mutex mutex;
    std::condition_variable changed;
    /** Something may have changed for a source since the thread last began to look at them. */
    bool raised {false};
    bool stopping {false};

    void raise() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            raised = true;
        }
        changed.notify_one();
    }
};

IncrementalFeed::IncrementalFeed() :
    _signal(std::make_shared<Signal>()) {
}

IncrementalFeed::~IncrementalFeed() {
    stop();
}

// The thread is waited for with the list let go: it holds the list while it
// looks at the sources. Nothing is added meanwhile, by the rule that one
// thread adds, removes and stops.
void IncrementalFeed::stop() {
    {
        std::lock_guard<std::mutex> lock(_signal->mutex);
        _signal->stopping = true;
    }
    _signal->changed.notify_one();
    if (_thread.joinable()) {
        _thread.join();
    }
    std::vector<AudioSource *> left;
    {
        std::lock_guard<std::mutex> lock(_sourcesMutex);
        _stopped = true;
        left.swap(_sources);
    }
    for (auto *source : left) {
        source->feedStopped();
    }
}

bool IncrementalFeed::add(AudioSource &source) {
    {
        std::lock_guard<std::mutex> lock(_sourcesMutex);
        if (_stopped) {
            return false;
        }
        // Started before the source is listed: were that to fail, the source
        // would be let go of as one never fed and stay on the list. The
        // thread waits for the list until this is done.
        if (!_thread.joinable()) {
            _thread = startThread("audiofeed", [this]() { run(); });
        }
        _sources.push_back(&source);
    }
    _signal->raise();
    return true;
}

void IncrementalFeed::remove(AudioSource &source) {
    std::lock_guard<std::mutex> lock(_sourcesMutex);
    _sources.erase(std::remove(_sources.begin(), _sources.end(), &source), _sources.end());
}

size_t IncrementalFeed::sources() const {
    std::lock_guard<std::mutex> lock(_sourcesMutex);
    return _sources.size();
}

void IncrementalFeed::wake() {
    _signal->raise();
}

std::function<void()> IncrementalFeed::waker() const {
    return [signal = _signal]() { signal->raise(); };
}

// The thread waits for nothing but the signal, and for that no longer than
// the soonest any source said it needs moving on. What is raised while it
// looks at the sources is found when it comes to wait, so nothing raised is
// lost: a source that was looked at before its job finished is looked at
// again.
void IncrementalFeed::run() {
    using Clock = std::chrono::steady_clock;
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(_signal->mutex);
            if (_signal->stopping) {
                return;
            }
            _signal->raised = false;
        }
        std::optional<Clock::time_point> next;
        {
            std::lock_guard<std::mutex> lock(_sourcesMutex);
            for (auto *source : _sources) {
                // Counted from before the source is looked at: the time
                // taken over it, and over those after it, is not added to
                // what it said.
                const auto now = Clock::now();
                if (const auto seconds = source->service()) {
                    const auto due = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(*seconds));
                    next = next ? std::min(*next, due) : due;
                }
            }
            ++_passes;
        }
        std::unique_lock<std::mutex> lock(_signal->mutex);
        const auto woken = [this]() { return _signal->raised || _signal->stopping; };
        if (next) {
            _signal->changed.wait_until(lock, *next, woken);
        } else {
            _signal->changed.wait(lock, woken);
        }
    }
}

} // namespace audio

} // namespace reone
