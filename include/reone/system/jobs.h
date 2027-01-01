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

namespace reone {

/** How soon a job is wanted. A more urgent job always starts before a less urgent one. */
enum class JobPriority {
    /** Something the game is waiting for now. */
    Demand,
    /** Part of a load the player asked for. */
    Transition,
    /** Work that may never be wanted. The first to be turned away. */
    Speculative,
};

inline constexpr int kNumJobPriorities = 3;

enum class JobState {
    /** Held until the jobs it follows are done. */
    Waiting,
    Queued,
    Running,
    Done,
    /** It threw; failure() holds what. */
    Failed,
    /** Cancelled, or a job it followed did not finish. It has no result, even if it ran to the end. */
    Cancelled,
    /** Never admitted: the service was full for its priority, or shutting down. */
    Refused,
};

/** What a running job can ask of the service. */
class JobContext {
public:
    explicit JobContext(const std::atomic_bool &cancelled) :
        _cancelled(cancelled) {
    }

    /** Whether the result is no longer wanted. A long job asks now and then and returns early. */
    bool cancelled() const { return _cancelled; }

private:
    const std::atomic_bool &_cancelled;
};

struct JobRequest {
    /** For the log and for diagnostics. */
    std::string name;
    JobPriority priority {JobPriority::Transition};
    /**
     * Whose job it is. Within one priority, the worlds with jobs queued are
     * served in turn, so one world's backlog does not hold up another's.
     */
    std::uint64_t world {0};
    /**
     * Jobs to finish first. This one starts only when all of them are done,
     * and is cancelled if any of them is not. A job never waits on a worker
     * for another job: it is simply not started until then. Each has been
     * handed over before: submit throws for one that has not, or for the job
     * itself, since nothing would ever finish it.
     */
    std::vector<std::shared_ptr<class Job>> after;
    /**
     * Called once a job the service took is finished, however it ended: by
     * then state() says how, and its value or failure is there to read. For
     * an owner that waits for something other than the job and is to be
     * woken, not for doing work. Whichever thread finished the job calls
     * it, a worker or the caller of submit, cancel or shutdown, with
     * nothing of the service's held, so it may hand over or cancel jobs.
     * It must not throw: one that does is logged and otherwise ignored.
     * Once called, or once the job is turned away, the service keeps
     * nothing of it.
     *
     * A job the service turns away is not told of. Whoever handed it over
     * has it back Refused as submit returns, and one woken by its own
     * handing over would hand it over again without a pause.
     */
    std::function<void()> finished;
};

/**
 * One piece of work given to the job service, and afterwards its outcome.
 *
 * The thread that asked reads state() when it likes; nothing is delivered to
 * it, though it can ask to be told that the job is finished. An exception the
 * work throws is kept here and ends nothing else.
 */
class Job : boost::noncopyable {
public:
    virtual ~Job() = default;

    const std::string &name() const { return _name; }
    JobState state() const { return _state.load(std::memory_order_acquire); }

    bool finished() const {
        auto now = state();
        return now == JobState::Done || now == JobState::Failed ||
               now == JobState::Cancelled || now == JobState::Refused;
    }

    /** What the work threw; set only when state() is Failed. */
    std::exception_ptr failure() const { return finished() ? _failure : nullptr; }
    /** The failure in words, or nothing when there was none. */
    std::string failureMessage() const;

protected:
    Job() = default;

    std::function<void(const JobContext &)> _run;

    /** Lets go of what the work returned. Called by the worker that ran it, off the service's lock. */
    virtual void discardResult() {}

private:
    friend class JobService;

    std::string _name;
    std::atomic<JobState> _state {JobState::Waiting};
    std::atomic_bool _cancelRequested {false};
    std::exception_ptr _failure;

    // Everything below belongs to the service and is read under its lock.
    JobPriority _priority {JobPriority::Transition};
    std::uint64_t _world {0};
    std::uint64_t _ticket {0};
    int _unfinishedBefore {0};
    std::vector<std::shared_ptr<Job>> _after;
    std::vector<std::shared_ptr<Job>> _followers;
    std::function<void()> _finished;
};

/** A job and the value it produces. */
template <class T>
class JobOf : public Job {
public:
    /** The value; there is one only when state() is Done. */
    T &value() {
        if (state() != JobState::Done || !_value) {
            throw std::logic_error("Job has no value: " + name());
        }
        return *_value;
    }

    template <class F>
    explicit JobOf(F &&work) {
        _run = [this, work = std::forward<F>(work)](const JobContext &context) mutable {
            _value.emplace(work(context));
        };
    }

protected:
    void discardResult() override { _value.reset(); }

private:
    std::optional<T> _value;
};

template <>
class JobOf<void> : public Job {
public:
    template <class F>
    explicit JobOf(F &&work) {
        _run = std::forward<F>(work);
    }
};

struct JobServiceOptions {
    /** Worker threads; zero picks a number from the hardware. */
    int workers {0};
    /**
     * How many jobs may be waiting or queued at each priority before more are
     * refused. The numbers are a choice: room enough for a load's requests,
     * and least for the work that may never be wanted.
     */
    std::array<int, kNumJobPriorities> maxPending {1024, 256, 64};
};

struct JobServiceStats {
    int workers {0};
    int running {0};
    std::array<int, kNumJobPriorities> pending {};
    std::uint64_t done {0};
    std::uint64_t failed {0};
    std::uint64_t cancelled {0};
    std::uint64_t refused {0};
    /** Jobs are still taken: one refused now may find room later. False once the service is shut down. */
    bool accepting {true};
    /**
     * Whether a job handed over now would be taken at each priority. It is
     * what was true when asked: handing the job over is what decides.
     */
    std::array<bool, kNumJobPriorities> room {true, true, true};
};

/**
 * How many workers to run on a machine with the given number of hardware
 * threads when nothing was configured: two are left for the game's own thread
 * and for audio, there is always one, and never more than eight.
 */
int defaultJobWorkers(unsigned hardwareThreads);

class IJobService {
public:
    virtual ~IJobService() = default;

    /**
     * Hands a job over. It comes back refused when there is no room at its
     * priority or the service is shutting down; that is an answer, not an
     * error. When this throws instead, the job was not taken: it does not
     * run, is not told of, and may be handed over again.
     */
    virtual void submit(std::shared_ptr<Job> job, JobRequest request) = 0;

    /**
     * Withdraws a job. One not yet started never starts; one that is running
     * is told, and ends as Cancelled whatever it returns. Jobs following it
     * are cancelled with it.
     */
    virtual void cancel(const std::shared_ptr<Job> &job) = 0;

    /**
     * Makes a job more urgent, and with it the unfinished jobs it follows.
     * The job that was asked for speculatively is the one that runs: nothing
     * is submitted twice. Never makes a job less urgent. When this throws,
     * the job keeps the place it had, and may be promoted again.
     */
    virtual void promote(const std::shared_ptr<Job> &job, JobPriority priority) = 0;

    /**
     * Blocks until the job is finished. For the thread that owns the game,
     * and only for work it cannot go on without; never for speculative work.
     * Throws on a worker, which would otherwise hold a worker waiting on the
     * queue it serves.
     */
    virtual void wait(const std::shared_ptr<Job> &job) = 0;

    virtual JobServiceStats stats() const = 0;

    /**
     * Whether every worker is running a job, and none of them one of this
     * world: a job queued for it waits for work that is not its own. Asked
     * by one who would then rather do the work itself than come back for it.
     */
    virtual bool busyElsewhere(std::uint64_t world) const = 0;
};

/** Makes a job from a callable taking the JobContext, and submits it. */
template <class F>
auto submitJob(IJobService &jobs, JobRequest request, F &&work) {
    using Result = std::invoke_result_t<F &, const JobContext &>;
    auto job = std::make_shared<JobOf<Result>>(std::forward<F>(work));
    jobs.submit(job, std::move(request));
    return job;
}

/**
 * The engine's one pool of background workers.
 *
 * Workers are named threads started through startThread, so a crash on one is
 * reported like a crash anywhere else. An exception a job throws is kept on
 * the job. Workers start with init(), or with the first job if init() was
 * never called.
 *
 * shutdown() refuses new jobs, cancels the ones not started, tells the ones
 * running, and returns when every worker has ended. Call it before anything
 * a job may use is destroyed.
 */
class JobService : public IJobService, boost::noncopyable {
public:
    explicit JobService(JobServiceOptions options = {});
    ~JobService() override;

    void init();
    void shutdown();

    void submit(std::shared_ptr<Job> job, JobRequest request) override;
    void cancel(const std::shared_ptr<Job> &job) override;
    void promote(const std::shared_ptr<Job> &job, JobPriority priority) override;
    void wait(const std::shared_ptr<Job> &job) override;
    JobServiceStats stats() const override;
    bool busyElsewhere(std::uint64_t world) const override;

private:
    /**
     * The queued jobs of one priority, by world and then by ticket, and the
     * worlds in the order they are served. A lane holds the jobs that are
     * queued in it and nothing else: one cancelled or promoted leaves it then.
     */
    struct Lane {
        std::map<std::uint64_t, std::map<std::uint64_t, std::shared_ptr<Job>>> byWorld;
        std::deque<std::uint64_t> turns;
    };

    JobServiceOptions _options;

    mutable std::mutex _mutex;
    std::condition_variable _workAvailable;
    std::condition_variable _jobFinished;
    std::vector<std::thread> _workers;
    std::array<Lane, kNumJobPriorities> _lanes;
    std::unordered_set<std::shared_ptr<Job>> _unstarted;
    std::unordered_set<std::shared_ptr<Job>> _running;
    std::uint64_t _nextTicket {1};
    bool _accepting {true};
    bool _stopping {false};
    JobServiceStats _stats;

    using Work = std::function<void(const JobContext &)>;
    // Work that will never run. What it captured is destroyed off the lock,
    // by whichever call gave it up, since destroying it can call back in.
    std::vector<Work> _givenUp;
    // Jobs the service has let go of. The last reference to one may be among
    // them, and a job is destroyed with its value, so they go the same way.
    std::vector<std::shared_ptr<Job>> _letGo;
    // What the jobs finished under the lock asked to be told with. It is
    // called off the lock too, after the state it tells of is there to read.
    std::vector<std::function<void()>> _toTell;

    /**
     * Holds the lock; on the way out takes _givenUp, _letGo and _toTell with
     * it, and unlocked tells those who asked and destroys the rest.
     */
    class Locked {
    public:
        explicit Locked(JobService &service) :
            _service(service),
            _lock(service._mutex) {
        }
        ~Locked() {
            _work.swap(_service._givenUp);
            _jobs.swap(_service._letGo);
            _tell.swap(_service._toTell);
            _lock.unlock();
            tell(_tell);
        }

    private:
        JobService &_service;
        std::vector<Work> _work;
        std::vector<std::shared_ptr<Job>> _jobs;
        std::vector<std::function<void()>> _tell;
        std::unique_lock<std::mutex> _lock;
    };

    void startWorkers();
    void workerLoop();

    /** Takes, refuses or cancels a job handed over. Called with the lock held; where it throws, the job is for submit to give back. */
    void take(const std::shared_ptr<Job> &job, JobRequest &request);
    /** Has the jobs this one still waits for no longer hold it. */
    void unfollow(const std::shared_ptr<Job> &job);

    /** Whether a job would be taken in the lane now. Called with the lock held. */
    bool hasRoom(int lane) const;
    void enqueue(const std::shared_ptr<Job> &job);
    void unqueue(JobPriority priority, std::uint64_t world, std::uint64_t ticket);
    std::shared_ptr<Job> dequeue();
    void finish(std::shared_ptr<Job> job, JobState outcome);
    /** Has whoever asked told that the job is finished, once the lock is let go. Called with the lock held, after the job's state is stored. */
    void tellFinished(Job &job);
    /** Makes the calls, with no lock held. */
    static void tell(const std::vector<std::function<void()>> &calls) noexcept;
    void letGo(std::vector<std::shared_ptr<Job>> &jobs);
    void raise(const std::shared_ptr<Job> &job, JobPriority priority);
};

} // namespace reone
