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

#include <gtest/gtest.h>

#include "reone/system/jobs.h"

#include "../fixtures/system.h"

using namespace reone;
using namespace reone::test;

namespace {

/// The order jobs ran in, written from the workers.
class RunOrder {
public:
    void add(std::string name) {
        std::lock_guard<std::mutex> lock(_mutex);
        _names.push_back(std::move(name));
    }

    std::vector<std::string> names() {
        std::lock_guard<std::mutex> lock(_mutex);
        return _names;
    }

private:
    std::mutex _mutex;
    std::vector<std::string> _names;
};

JobRequest request(std::string name, JobPriority priority = JobPriority::Transition, std::uint64_t world = 0) {
    JobRequest request;
    request.name = std::move(name);
    request.priority = priority;
    request.world = world;
    return request;
}

/// A service with one worker, and that worker held on a job until release().
/// Whatever is submitted meanwhile is queued, so the order it then runs in is
/// the service's choice and not a matter of timing.
class HeldService {
public:
    explicit HeldService(JobServiceOptions options = oneWorker()) :
        jobs(options) {
        _holder = submitJob(jobs, request("hold", JobPriority::Demand), [this](const JobContext &) {
            _started.open();
            _release.wait();
        });
        _started.wait();
    }

    ~HeldService() {
        _release.open();
        // The gates are destroyed before the service, so the worker must be
        // out of them first, even when a failed assertion skipped release().
        jobs.shutdown();
    }

    void release() {
        _release.open();
        jobs.wait(_holder);
    }

    static JobServiceOptions oneWorker() {
        JobServiceOptions options;
        options.workers = 1;
        return options;
    }

    JobService jobs;

private:
    Gate _started;
    Gate _release;
    std::shared_ptr<JobOf<void>> _holder;
};

} // namespace

TEST(JobService, runs_a_job_and_gives_its_value) {
    JobService jobs;

    auto job = submitJob(jobs, request("sum"), [](const JobContext &) { return 2 + 3; });
    jobs.wait(job);

    EXPECT_EQ(JobState::Done, job->state());
    EXPECT_EQ(5, job->value());
    EXPECT_EQ(1u, jobs.stats().done);
}

TEST(JobService, keeps_what_a_job_threw_and_gives_no_value) {
    JobService jobs;

    auto job = submitJob(jobs, request("throws"), [](const JobContext &) -> int {
        throw std::runtime_error("no such thing");
    });
    jobs.wait(job);

    EXPECT_EQ(JobState::Failed, job->state());
    EXPECT_EQ("no such thing", job->failureMessage());
    EXPECT_THROW(std::rethrow_exception(job->failure()), std::runtime_error);
    EXPECT_THROW(job->value(), std::logic_error);
    EXPECT_EQ(1u, jobs.stats().failed);
}

TEST(JobService, refuses_a_job_when_its_priority_has_no_room_and_takes_one_at_another) {
    auto options = HeldService::oneWorker();
    options.maxPending = {4, 1, 4};
    HeldService held(options);
    std::atomic_int ran {0};
    auto work = [&ran](const JobContext &) { ++ran; };

    auto first = submitJob(held.jobs, request("first", JobPriority::Transition), work);
    auto second = submitJob(held.jobs, request("second", JobPriority::Transition), work);
    auto other = submitJob(held.jobs, request("other", JobPriority::Speculative), work);

    EXPECT_EQ(JobState::Queued, first->state());
    EXPECT_EQ(JobState::Refused, second->state());
    EXPECT_TRUE(second->finished());
    EXPECT_EQ(JobState::Queued, other->state());
    EXPECT_EQ(1u, held.jobs.stats().refused);
    EXPECT_EQ((std::array<bool, kNumJobPriorities> {true, false, true}), held.jobs.stats().room);

    held.release();
    held.jobs.wait(first);
    held.jobs.wait(other);
    EXPECT_EQ(2, ran);
    EXPECT_TRUE(held.jobs.stats().room[static_cast<int>(JobPriority::Transition)]);
}

TEST(JobService, refuses_a_job_once_shut_down_and_cancels_what_had_not_started) {
    HeldService held;
    bool ran = false;
    auto queued = submitJob(held.jobs, request("queued"), [&ran](const JobContext &) { ran = true; });

    std::thread closer([&held]() { held.jobs.shutdown(); });
    // The job in hand is told and is let finish; shutdown waits for it.
    while (queued->state() != JobState::Cancelled) {
        std::this_thread::yield();
    }
    held.release();
    closer.join();

    auto late = submitJob(held.jobs, request("late"), [](const JobContext &) {});
    EXPECT_EQ(JobState::Refused, late->state());
    EXPECT_EQ((std::array<bool, kNumJobPriorities> {false, false, false}), held.jobs.stats().room);
    EXPECT_FALSE(ran);
}

TEST(JobService, runs_the_more_urgent_job_first) {
    HeldService held;
    RunOrder order;
    auto named = [&order](std::string name) {
        return [&order, name](const JobContext &) { order.add(name); };
    };

    auto speculative = submitJob(held.jobs, request("speculative", JobPriority::Speculative), named("speculative"));
    auto transition = submitJob(held.jobs, request("transition", JobPriority::Transition), named("transition"));
    auto demand = submitJob(held.jobs, request("demand", JobPriority::Demand), named("demand"));
    held.release();
    held.jobs.wait(speculative);

    EXPECT_EQ((std::vector<std::string> {"demand", "transition", "speculative"}), order.names());
}

TEST(JobService, serves_the_worlds_with_jobs_queued_in_turn) {
    HeldService held;
    RunOrder order;
    auto named = [&order](std::string name) {
        return [&order, name](const JobContext &) { order.add(name); };
    };

    submitJob(held.jobs, request("a1", JobPriority::Transition, 1), named("a1"));
    submitJob(held.jobs, request("a2", JobPriority::Transition, 1), named("a2"));
    auto last = submitJob(held.jobs, request("a3", JobPriority::Transition, 1), named("a3"));
    submitJob(held.jobs, request("b1", JobPriority::Transition, 2), named("b1"));
    held.release();
    held.jobs.wait(last);

    // The second world's one job is not kept behind the first world's three.
    EXPECT_EQ((std::vector<std::string> {"a1", "b1", "a2", "a3"}), order.names());
}

TEST(JobService, is_busy_elsewhere_only_while_every_worker_runs_a_job_and_none_of_the_world_asked_about) {
    JobServiceOptions options;
    options.workers = 2;
    JobService jobs(options);
    Gate started[2];
    Gate release;
    auto hold = [&jobs, &started, &release](int index, std::uint64_t world) {
        auto job = submitJob(jobs, request("hold", JobPriority::Transition, world), [&started, &release, index](const JobContext &) {
            started[index].open();
            release.wait();
        });
        started[index].wait();
        return job;
    };

    EXPECT_FALSE(jobs.busyElsewhere(3)) << "no worker runs anything";
    auto first = hold(0, 1);
    EXPECT_FALSE(jobs.busyElsewhere(3)) << "one is free";
    auto second = hold(1, 2);
    EXPECT_TRUE(jobs.busyElsewhere(3));
    EXPECT_FALSE(jobs.busyElsewhere(1)) << "one is on that world's work";
    release.open();
    jobs.wait(first);
    jobs.wait(second);
    EXPECT_FALSE(jobs.busyElsewhere(3));
}

TEST(JobService, never_starts_a_cancelled_job_or_the_jobs_that_follow_it) {
    HeldService held;
    std::atomic_int ran {0};
    auto work = [&ran](const JobContext &) { ++ran; };

    auto first = submitJob(held.jobs, request("first"), work);
    auto followerRequest = request("follower");
    followerRequest.after.push_back(first);
    auto follower = submitJob(held.jobs, std::move(followerRequest), work);
    ASSERT_EQ(JobState::Waiting, follower->state());

    held.jobs.cancel(first);

    EXPECT_EQ(JobState::Cancelled, first->state());
    EXPECT_EQ(JobState::Cancelled, follower->state());
    held.release();
    EXPECT_EQ(0, ran);
}

TEST(JobService, tells_a_running_job_it_is_cancelled_and_discards_what_it_returns) {
    JobService jobs;
    Gate started;
    Gate cancelled;
    std::atomic_bool sawCancel {false};

    auto job = submitJob(jobs, request("long"), [&](const JobContext &context) {
        started.open();
        cancelled.wait();
        sawCancel = context.cancelled();
        return 7;
    });
    started.wait();
    jobs.cancel(job);
    cancelled.open();
    jobs.wait(job);

    EXPECT_TRUE(sawCancel);
    EXPECT_EQ(JobState::Cancelled, job->state());
    EXPECT_THROW(job->value(), std::logic_error);
}

TEST(JobService, destroys_a_cancelled_result_before_the_job_is_finished_and_lets_it_call_back_in) {
    JobService jobs;
    Gate started;
    Gate cancelled;
    std::atomic_bool destroyed {false};

    auto job = submitJob(jobs, request("long"), [&](const JobContext &) {
        started.open();
        cancelled.wait();
        return std::shared_ptr<void>(nullptr, [&](void *) {
            jobs.stats();
            destroyed = true;
        });
    });
    started.wait();
    jobs.cancel(job);
    cancelled.open();
    jobs.wait(job);

    EXPECT_TRUE(destroyed);
    EXPECT_EQ(JobState::Cancelled, job->state());
}

TEST(JobService, destroys_a_job_only_a_later_job_still_held_off_its_lock) {
    HeldService held;
    std::atomic_bool destroyed {false};

    auto first = submitJob(held.jobs, request("first"), [&](const JobContext &) {
        return std::shared_ptr<void>(nullptr, [&](void *) {
            held.jobs.stats();
            destroyed = true;
        });
    });
    auto second = submitJob(held.jobs, request("second"), [](const JobContext &) {});
    auto after = request("after both");
    after.after = {first, second};
    auto last = submitJob(held.jobs, std::move(after), [](const JobContext &) {});
    first.reset();
    held.release();
    held.jobs.wait(last);

    EXPECT_TRUE(destroyed);
    EXPECT_EQ(JobState::Done, last->state());
}

TEST(JobService, keeps_nothing_of_the_jobs_cancelled_while_its_workers_are_busy) {
    HeldService held;
    std::vector<std::weak_ptr<Job>> cancelled;

    auto blocked = submitJob(held.jobs, request("blocked"), [](const JobContext &) {});
    for (int i = 0; i < 100; ++i) {
        auto queued = submitJob(held.jobs, request("queued", JobPriority::Speculative, i % 3), [](const JobContext &) {});
        auto following = request("following", JobPriority::Speculative);
        following.after = {blocked};
        auto waiting = submitJob(held.jobs, std::move(following), [](const JobContext &) {});
        held.jobs.cancel(queued);
        held.jobs.cancel(waiting);
        cancelled.push_back(queued);
        cancelled.push_back(waiting);
    }

    EXPECT_EQ(0, held.jobs.stats().pending[2]);
    EXPECT_TRUE(std::all_of(cancelled.begin(), cancelled.end(), [](const auto &job) { return job.expired(); }));
    held.release();
    held.jobs.wait(blocked);
    EXPECT_EQ(JobState::Done, blocked->state());
}

TEST(JobService, starts_a_job_only_after_the_jobs_it_follows) {
    HeldService held;
    RunOrder order;
    auto named = [&order](std::string name) {
        return [&order, name](const JobContext &) { order.add(name); };
    };

    // The follower is the more urgent of the two and still runs second.
    auto before = submitJob(held.jobs, request("before", JobPriority::Speculative), named("before"));
    auto afterRequest = request("after", JobPriority::Demand);
    afterRequest.after.push_back(before);
    auto after = submitJob(held.jobs, std::move(afterRequest), named("after"));
    held.release();
    held.jobs.wait(after);

    EXPECT_EQ(JobState::Done, after->state());
    EXPECT_EQ((std::vector<std::string> {"before", "after"}), order.names());
}

TEST(JobService, cancels_a_job_whose_predecessor_failed) {
    JobService jobs;
    bool ran = false;

    auto before = submitJob(jobs, request("before"), [](const JobContext &) { throw std::runtime_error("failed"); });
    jobs.wait(before);
    auto afterRequest = request("after");
    afterRequest.after.push_back(before);
    auto after = submitJob(jobs, std::move(afterRequest), [&ran](const JobContext &) { ran = true; });

    EXPECT_EQ(JobState::Cancelled, after->state());
    EXPECT_FALSE(ran);
}

TEST(JobService, runs_a_promoted_job_ahead_of_its_old_priority_and_with_it_what_it_follows) {
    HeldService held;
    RunOrder order;
    auto named = [&order](std::string name) {
        return [&order, name](const JobContext &) { order.add(name); };
    };

    auto ahead = submitJob(held.jobs, request("ahead", JobPriority::Speculative), named("ahead"));
    auto before = submitJob(held.jobs, request("before", JobPriority::Speculative), named("before"));
    auto wantedRequest = request("wanted", JobPriority::Speculative);
    wantedRequest.after.push_back(before);
    auto wanted = submitJob(held.jobs, std::move(wantedRequest), named("wanted"));

    held.jobs.promote(wanted, JobPriority::Demand);
    // Never made less urgent.
    held.jobs.promote(wanted, JobPriority::Speculative);
    held.release();
    held.jobs.wait(ahead);

    EXPECT_EQ((std::vector<std::string> {"before", "wanted", "ahead"}), order.names());
}

TEST(JobService, refuses_to_let_a_job_wait_for_another_job) {
    JobService jobs;

    auto inner = submitJob(jobs, request("inner"), [](const JobContext &) {});
    auto outer = submitJob(jobs, request("outer"), [&jobs, inner](const JobContext &) {
        jobs.wait(inner);
    });
    jobs.wait(outer);

    EXPECT_EQ(JobState::Failed, outer->state());
    EXPECT_THROW(std::rethrow_exception(outer->failure()), std::logic_error);
}

TEST(JobService, runs_every_job_submitted_from_several_threads_once) {
    static constexpr int kThreads = 8;
    static constexpr int kJobsPerThread = 200;
    JobServiceOptions options;
    options.workers = 4;
    options.maxPending = {kThreads * kJobsPerThread, kThreads * kJobsPerThread, kThreads * kJobsPerThread};
    JobService jobs(options);
    std::atomic_int ran {0};
    std::vector<std::vector<std::shared_ptr<JobOf<int>>>> submitted(kThreads);

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = 0; i < kJobsPerThread; ++i) {
                auto priority = static_cast<JobPriority>(i % kNumJobPriorities);
                submitted[t].push_back(submitJob(jobs, request("job", priority, t), [&ran, t, i](const JobContext &) {
                    ++ran;
                    return t * kJobsPerThread + i;
                }));
            }
        });
    }
    for (auto &thread : threads) {
        thread.join();
    }

    for (int t = 0; t < kThreads; ++t) {
        for (int i = 0; i < kJobsPerThread; ++i) {
            jobs.wait(submitted[t][i]);
            ASSERT_EQ(JobState::Done, submitted[t][i]->state());
            ASSERT_EQ(t * kJobsPerThread + i, submitted[t][i]->value());
        }
    }
    EXPECT_EQ(kThreads * kJobsPerThread, ran);
    auto stats = jobs.stats();
    EXPECT_EQ(static_cast<std::uint64_t>(kThreads * kJobsPerThread), stats.done);
    EXPECT_EQ(0, stats.running);
}

TEST(JobService, picks_default_workers_from_the_hardware_threads_keeping_two_back) {
    EXPECT_EQ(1, defaultJobWorkers(0));
    EXPECT_EQ(1, defaultJobWorkers(2));
    EXPECT_EQ(2, defaultJobWorkers(4));
    EXPECT_EQ(8, defaultJobWorkers(64));
}
