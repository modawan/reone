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

#include "reone/system/jobs.h"

#include "reone/system/threadutil.h"

namespace reone {

// The numbers here are choices, not measurements. Two hardware threads are
// left for the game's own thread and for audio. Past eight workers the
// work a load hands out is not expected to go faster. Sixty-four bounds what
// may be asked for by option.
static constexpr int kReservedHardwareThreads = 2;
static constexpr int kMaxDefaultWorkers = 8;
static constexpr int kMaxWorkers = 64;

static thread_local bool t_onWorker = false;

static int laneOf(JobPriority priority) {
    return static_cast<int>(priority);
}

int defaultJobWorkers(unsigned hardwareThreads) {
    int spare = static_cast<int>(hardwareThreads) - kReservedHardwareThreads;
    return std::clamp(spare, 1, kMaxDefaultWorkers);
}

std::string Job::failureMessage() const {
    auto failure = this->failure();
    if (!failure) {
        return std::string();
    }
    try {
        std::rethrow_exception(failure);
    } catch (const std::exception &e) {
        return e.what();
    } catch (...) {
        return "unknown exception";
    }
}

JobService::JobService(JobServiceOptions options) :
    _options(std::move(options)) {
    _options.workers = _options.workers > 0
                           ? std::min(_options.workers, kMaxWorkers)
                           : defaultJobWorkers(std::thread::hardware_concurrency());
    _stats.workers = _options.workers;
}

JobService::~JobService() {
    shutdown();
}

void JobService::init() {
    std::lock_guard<std::mutex> lock(_mutex);
    startWorkers();
}

void JobService::startWorkers() {
    if (!_workers.empty() || _stopping) {
        return;
    }
    for (int i = 0; i < _options.workers; ++i) {
        _workers.push_back(startThread(
            "job" + std::to_string(i + 1),
            [this]() { workerLoop(); }));
    }
}

void JobService::shutdown() {
    std::vector<std::thread> workers;
    {
        Locked lock(*this);
        _accepting = false;
        _stopping = true;
        // Finishing a job cancels its followers, which changes the set.
        while (!_unstarted.empty()) {
            finish(*_unstarted.begin(), JobState::Cancelled);
        }
        for (const auto &job : _running) {
            job->_cancelRequested = true;
        }
        workers.swap(_workers);
    }
    _workAvailable.notify_all();
    for (auto &worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

void JobService::submit(std::shared_ptr<Job> job, JobRequest request) {
    if (!job) {
        throw std::invalid_argument("job");
    }
    Locked lock(*this);
    if (job->_ticket != 0 || job->finished()) {
        throw std::logic_error("Job was already submitted: " + job->_name);
    }
    job->_name = std::move(request.name);
    job->_priority = request.priority;
    job->_world = request.world;
    job->_ticket = _nextTicket++;

    auto lane = laneOf(job->_priority);
    if (!_accepting || _stats.pending[lane] >= _options.maxPending[lane]) {
        _givenUp.push_back(std::move(job->_run));
        job->_run = nullptr;
        job->_state.store(JobState::Refused, std::memory_order_release);
        ++_stats.refused;
        return;
    }
    ++_stats.pending[lane];
    _unstarted.insert(job);

    bool predecessorLost = false;
    for (auto &before : request.after) {
        if (!before) {
            continue;
        }
        auto state = before->state();
        if (state == JobState::Done) {
            continue;
        }
        if (before->finished()) {
            predecessorLost = true;
            break;
        }
        before->_followers.push_back(job);
        job->_after.push_back(std::move(before));
        ++job->_unfinishedBefore;
    }
    if (predecessorLost) {
        finish(job, JobState::Cancelled);
        return;
    }
    if (job->_unfinishedBefore == 0) {
        enqueue(job);
    }
    startWorkers();
}

void JobService::cancel(const std::shared_ptr<Job> &job) {
    if (!job) {
        return;
    }
    Locked lock(*this);
    switch (job->state()) {
    case JobState::Waiting:
    case JobState::Queued:
        if (_unstarted.count(job) > 0) {
            finish(job, JobState::Cancelled);
        }
        break;
    case JobState::Running:
        job->_cancelRequested = true;
        break;
    default:
        break;
    }
}

void JobService::promote(const std::shared_ptr<Job> &job, JobPriority priority) {
    if (!job) {
        return;
    }
    Locked lock(*this);
    raise(job, priority);
}

void JobService::raise(const std::shared_ptr<Job> &job, JobPriority priority) {
    if (_unstarted.count(job) == 0 || laneOf(priority) >= laneOf(job->_priority)) {
        return;
    }
    --_stats.pending[laneOf(job->_priority)];
    job->_priority = priority;
    ++_stats.pending[laneOf(priority)];
    if (job->state() == JobState::Queued) {
        // The entry in the old lane is left behind; its ticket no longer
        // matches, so it is passed over when it comes up.
        job->_ticket = _nextTicket++;
        enqueue(job);
        return;
    }
    for (const auto &before : job->_after) {
        raise(before, priority);
    }
}

void JobService::wait(const std::shared_ptr<Job> &job) {
    if (!job) {
        return;
    }
    if (t_onWorker) {
        throw std::logic_error("A job must not wait for another job: " + job->name());
    }
    std::unique_lock<std::mutex> lock(_mutex);
    if (job->_ticket == 0) {
        throw std::logic_error("Job was never submitted");
    }
    _jobFinished.wait(lock, [&job]() { return job->finished(); });
}

JobServiceStats JobService::stats() const {
    std::lock_guard<std::mutex> lock(_mutex);
    auto stats = _stats;
    stats.running = static_cast<int>(_running.size());
    return stats;
}

void JobService::enqueue(const std::shared_ptr<Job> &job) {
    auto &lane = _lanes[laneOf(job->_priority)];
    auto &queue = lane.byWorld[job->_world];
    if (queue.empty()) {
        lane.turns.push_back(job->_world);
    }
    queue.push_back(Entry {job, job->_ticket});
    letGo(job->_after);
    job->_state.store(JobState::Queued, std::memory_order_release);
    _workAvailable.notify_one();
}

std::shared_ptr<Job> JobService::dequeue() {
    for (auto &lane : _lanes) {
        while (!lane.turns.empty()) {
            auto world = lane.turns.front();
            lane.turns.pop_front();
            auto found = lane.byWorld.find(world);
            if (found == lane.byWorld.end()) {
                continue;
            }
            auto &queue = found->second;
            std::shared_ptr<Job> job;
            while (!queue.empty() && !job) {
                auto entry = std::move(queue.front());
                queue.pop_front();
                // Cancelled since, or promoted into another lane.
                if (entry.job->state() == JobState::Queued &&
                    entry.job->_ticket == entry.ticket) {
                    job = std::move(entry.job);
                }
            }
            if (queue.empty()) {
                lane.byWorld.erase(found);
            } else {
                lane.turns.push_back(world);
            }
            if (job) {
                return job;
            }
        }
    }
    return nullptr;
}

void JobService::letGo(std::vector<std::shared_ptr<Job>> &jobs) {
    _letGo.insert(_letGo.end(), std::make_move_iterator(jobs.begin()), std::make_move_iterator(jobs.end()));
    jobs.clear();
}

// Called with the lock held, for a job that has not started or has just run.
// The job is taken by value: the caller's pointer may be the one in the set
// it is erased from here. A job that ran has let go of a result it is not to
// keep before this.
void JobService::finish(std::shared_ptr<Job> job, JobState outcome) {
    if (_unstarted.erase(job) > 0) {
        --_stats.pending[laneOf(job->_priority)];
    }
    _running.erase(job);
    if (job->_run) {
        _givenUp.push_back(std::move(job->_run));
        job->_run = nullptr;
    }
    letGo(job->_after);
    auto followers = std::move(job->_followers);
    job->_followers.clear();
    // This store is what hands the value and the failure to whoever reads
    // state(): both are written before it, and must stay before it.
    job->_state.store(outcome, std::memory_order_release);
    switch (outcome) {
    case JobState::Done:
        ++_stats.done;
        break;
    case JobState::Failed:
        ++_stats.failed;
        break;
    default:
        ++_stats.cancelled;
        break;
    }

    for (const auto &follower : followers) {
        if (_unstarted.count(follower) == 0) {
            continue;
        }
        if (outcome != JobState::Done) {
            finish(follower, JobState::Cancelled);
        } else if (--follower->_unfinishedBefore == 0 && !_stopping) {
            enqueue(follower);
        }
    }
    letGo(followers);
    _letGo.push_back(std::move(job));
    _jobFinished.notify_all();
}

void JobService::workerLoop() {
    t_onWorker = true;
    for (;;) {
        std::shared_ptr<Job> job;
        std::function<void(const JobContext &)> run;
        {
            std::unique_lock<std::mutex> lock(_mutex);
            _workAvailable.wait(lock, [this, &job]() {
                if (_stopping) {
                    return true;
                }
                job = dequeue();
                return job != nullptr;
            });
            if (_stopping) {
                return;
            }
            _unstarted.erase(job);
            --_stats.pending[laneOf(job->_priority)];
            _running.insert(job);
            job->_state.store(JobState::Running, std::memory_order_release);
            run = std::move(job->_run);
            job->_run = nullptr;
        }

        auto outcome = JobState::Done;
        std::exception_ptr failure;
        try {
            JobContext context(job->_cancelRequested);
            run(context);
        } catch (...) {
            failure = std::current_exception();
            outcome = JobState::Failed;
        }
        // What the job captured is let go here, off the lock.
        run = nullptr;

        // So is a result that is not kept, and before the job is finished:
        // destroying it can call back in, and whoever waits for the job is
        // not told it is over while that goes on. A job cancelled in between
        // comes round once more.
        for (bool cancelled = false;;) {
            if (!cancelled && job->_cancelRequested) {
                cancelled = true;
                outcome = JobState::Cancelled;
                failure = nullptr;
                job->discardResult();
            }
            Locked lock(*this);
            if (!cancelled && job->_cancelRequested) {
                continue;
            }
            job->_failure = std::move(failure);
            finish(job, outcome);
            break;
        }
    }
}

} // namespace reone
