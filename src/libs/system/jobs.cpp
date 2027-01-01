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

#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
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
    // Room for them all is made first. Were it made with a thread already
    // started, a failure would destroy that thread unjoined, which ends the
    // program.
    _workers.reserve(_options.workers);
    for (int i = 0; i < _options.workers; ++i) {
        _workers.push_back(startThread(
            "job" + std::to_string(i + 1),
            [this]() {
                // Named here to keep Tracy's client, and the port it listens
                // on, out of the launcher. The launcher links startThread, and
                // stays open while the engine runs.
                R_PROFILE_THREAD_NAME(threadName().c_str());
                workerLoop();
            }));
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
    // Check every predecessor before giving the job a ticket of its own.
    // This also catches a job that follows itself.
    for (const auto &before : request.after) {
        if (before && before->_ticket == 0) {
            throw std::logic_error("Job follows one never submitted: " + request.name);
        }
    }
    job->_name = std::move(request.name);
    job->_priority = request.priority;
    job->_world = request.world;
    job->_ticket = _nextTicket++;
    try {
        take(job, request);
    } catch (...) {
        // Not taken: nothing here holds the job or counts it, and it has no
        // ticket, so it may be handed over again.
        unfollow(job);
        job->_after.clear();
        job->_unfinishedBefore = 0;
        if (_unstarted.erase(job) > 0) {
            --_stats.pending[laneOf(job->_priority)];
        }
        job->_ticket = 0;
        throw;
    }
}

void JobService::take(const std::shared_ptr<Job> &job, JobRequest &request) {
    auto lane = laneOf(job->_priority);
    if (!hasRoom(lane)) {
        // What it was to be told with is not kept: it goes with the request
        // as this returns, the lock let go.
        _givenUp.push_back(std::move(job->_run));
        job->_run = nullptr;
        job->_state.store(JobState::Refused, std::memory_order_release);
        ++_stats.refused;
        return;
    }
    _unstarted.insert(job);
    ++_stats.pending[lane];

    bool predecessorLost = false;
    for (const auto &before : request.after) {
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
        // In this order, so that unfollow finds every one that holds the job.
        // The request keeps them too, and lets go of them off the lock.
        job->_after.push_back(before);
        before->_followers.push_back(job);
        ++job->_unfinishedBefore;
    }
    if (predecessorLost) {
        // Room for what finishing it lets go of, so that it does not fail half-way.
        _givenUp.reserve(1);
        _letGo.reserve(job->_after.size() + 1);
        _toTell.reserve(1);
        job->_finished = std::move(request.finished);
        finish(job, JobState::Cancelled);
        return;
    }
    startWorkers();
    if (job->_unfinishedBefore == 0) {
        enqueue(job);
    }
    // Last, once nothing more can fail: until then it stays with the request.
    job->_finished = std::move(request.finished);
}

void JobService::unfollow(const std::shared_ptr<Job> &job) {
    for (const auto &before : job->_after) {
        auto &others = before->_followers;
        others.erase(std::remove(others.begin(), others.end(), job), others.end());
    }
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
    // Those it follows first: should one of them fail to be raised, neither
    // is the job, and raising it again comes to them again.
    for (const auto &before : job->_after) {
        raise(before, priority);
    }
    const auto old = job->_priority;
    const auto ticket = job->_ticket;
    job->_priority = priority;
    if (job->state() == JobState::Queued) {
        // To the back of its new lane, and only then out of the old one.
        job->_ticket = _nextTicket++;
        try {
            enqueue(job);
        } catch (...) {
            job->_priority = old;
            job->_ticket = ticket;
            throw;
        }
        unqueue(old, job->_world, ticket);
    }
    --_stats.pending[laneOf(old)];
    ++_stats.pending[laneOf(priority)];
}

void JobService::wait(const std::shared_ptr<Job> &job) {
    if (!job) {
        return;
    }
    if (t_onWorker) {
        throw std::logic_error("A job must not wait for another job: " + job->name());
    }
    R_PROFILE_ZONE("JobService::wait");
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
    stats.accepting = _accepting;
    for (int lane = 0; lane < kNumJobPriorities; ++lane) {
        stats.room[lane] = hasRoom(lane);
    }
    return stats;
}

bool JobService::busyElsewhere(std::uint64_t world) const {
    std::lock_guard<std::mutex> lock(_mutex);
    return static_cast<int>(_running.size()) >= _options.workers &&
           std::none_of(_running.begin(), _running.end(), [world](const auto &job) { return job->_world == world; });
}

bool JobService::hasRoom(int lane) const {
    return _accepting && _stats.pending[lane] < _options.maxPending[lane];
}

void JobService::enqueue(const std::shared_ptr<Job> &job) {
    auto &lane = _lanes[laneOf(job->_priority)];
    auto &queue = lane.byWorld[job->_world];
    try {
        queue.emplace(job->_ticket, job);
        if (queue.size() == 1) {
            lane.turns.push_back(job->_world);
        }
    } catch (...) {
        // The job without its world's turn would never be reached.
        queue.erase(job->_ticket);
        if (queue.empty()) {
            lane.byWorld.erase(job->_world);
        }
        throw;
    }
    letGo(job->_after);
    job->_state.store(JobState::Queued, std::memory_order_release);
    _workAvailable.notify_one();
}

std::shared_ptr<Job> JobService::dequeue() {
    for (auto &lane : _lanes) {
        if (lane.turns.empty()) {
            continue;
        }
        // A world with a turn has a job queued.
        auto world = lane.turns.front();
        lane.turns.pop_front();
        auto found = lane.byWorld.find(world);
        auto &queue = found->second;
        auto job = std::move(queue.begin()->second);
        queue.erase(queue.begin());
        if (queue.empty()) {
            lane.byWorld.erase(found);
        } else {
            lane.turns.push_back(world);
        }
        return job;
    }
    return nullptr;
}

void JobService::unqueue(JobPriority priority, std::uint64_t world, std::uint64_t ticket) {
    auto &lane = _lanes[laneOf(priority)];
    auto found = lane.byWorld.find(world);
    if (found == lane.byWorld.end() || found->second.erase(ticket) == 0 || !found->second.empty()) {
        return;
    }
    // Its world has nothing queued any more, and no turn.
    lane.byWorld.erase(found);
    lane.turns.erase(std::find(lane.turns.begin(), lane.turns.end(), world));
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
    if (job->state() == JobState::Queued) {
        unqueue(job->_priority, job->_world, job->_ticket);
    }
    if (_unstarted.erase(job) > 0) {
        --_stats.pending[laneOf(job->_priority)];
    }
    _running.erase(job);
    if (job->_run) {
        _givenUp.push_back(std::move(job->_run));
        job->_run = nullptr;
    }
    unfollow(job);
    letGo(job->_after);
    auto followers = std::move(job->_followers);
    job->_followers.clear();
    // This store is what hands the value and the failure to whoever reads
    // state(): both are written before it, and must stay before it.
    job->_state.store(outcome, std::memory_order_release);
    tellFinished(*job);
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

// A call that throws breaks its contract. It is made as a lock is let go,
// where an exception would end the program, and on a worker, where there is
// nobody to catch one: it is caught here and logged, and the others told.
void JobService::tell(const std::vector<std::function<void()>> &calls) noexcept {
    for (const auto &call : calls) {
        try {
            call();
        } catch (const std::exception &e) {
            error(std::string("A job's finished call threw: ") + e.what());
        } catch (...) {
            error("A job's finished call threw");
        }
    }
}

void JobService::tellFinished(Job &job) {
    if (job._finished) {
        _toTell.push_back(std::move(job._finished));
        job._finished = nullptr;
    }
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
            R_PROFILE_ZONE("job");
            R_PROFILE_ZONE_NAME(job->name());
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
