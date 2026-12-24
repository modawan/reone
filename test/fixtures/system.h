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

#include <gmock/gmock.h>

#include <condition_variable>
#include <mutex>

#include "reone/system/clock.h"
#include "reone/system/di/services.h"
#include "reone/system/jobs.h"

namespace reone {

class MockClock : public IClock, boost::noncopyable {
public:
    void init() override {
    }

    uint32_t millis() const override {
        return static_cast<uint32_t>(now / 1000);
    }

    uint64_t micros() const override {
        return now;
    }

    /** The time it tells, in microseconds, until a test moves it on. */
    std::atomic<uint64_t> now {0};
};

class TestSystemModule : boost::noncopyable {
public:
    void init() {
        _clock = std::make_unique<MockClock>();
        // The real one: it starts no thread until it is given a job.
        _jobs = std::make_unique<JobService>();

        _services = std::make_unique<SystemServices>(*_clock, *_jobs);
    }

    SystemServices &services() {
        return *_services;
    }

private:
    std::unique_ptr<MockClock> _clock;
    std::unique_ptr<JobService> _jobs;

    std::unique_ptr<SystemServices> _services;
};

namespace test {

/// Holds whatever waits on it until it is opened.
class Gate {
public:
    void open() {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _open = true;
        }
        _changed.notify_all();
    }

    void wait() {
        std::unique_lock<std::mutex> lock(_mutex);
        _changed.wait(lock, [this]() { return _open; });
    }

    /** Waits no longer than \p time. @return whether it was opened */
    bool waitFor(std::chrono::milliseconds time) {
        std::unique_lock<std::mutex> lock(_mutex);
        return _changed.wait_for(lock, time, [this]() { return _open; });
    }

private:
    std::mutex _mutex;
    std::condition_variable _changed;
    bool _open {false};
};

/// Workers with no room left for a job the game waits for: the one worker is held, and the one place at that priority is taken.
struct NoRoom {
    Gate started;
    Gate release;
    JobService jobs;
    std::shared_ptr<JobOf<void>> held;
    std::shared_ptr<JobOf<void>> queued;

    NoRoom() :
        jobs([]() {
            JobServiceOptions options;
            options.workers = 1;
            options.maxPending = {1, 1, 1};
            return options;
        }()) {
        held = submitJob(jobs, {}, [this](const JobContext &) {
            started.open();
            release.wait();
        });
        started.wait();
        JobRequest demand;
        demand.priority = JobPriority::Demand;
        queued = submitJob(jobs, demand, [](const JobContext &) {});
    }

    ~NoRoom() {
        release.open();
    }
};

} // namespace test

} // namespace reone
