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

#include "../fixtures/allocations.h"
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

// It then runs when it would have, or sooner once it is asked for again.
TEST(JobService, keeps_a_job_in_its_place_when_it_fails_to_promote_it) {
    for (bool again : {false, true}) {
        bool failed = true;
        size_t step = 0;
        for (; failed; ++step) {
            SCOPED_TRACE(std::string(again ? "asked again" : "left") + ", step " + std::to_string(step));
            ASSERT_LT(step, 100u);
            HeldService held;
            auto &jobs = held.jobs;
            RunOrder order;
            auto submit = [&](std::string name, std::uint64_t world, std::vector<std::shared_ptr<Job>> after = {}) {
                auto asked = request(name, JobPriority::Speculative, world);
                asked.after = std::move(after);
                return submitJob(jobs, std::move(asked), [&order, name](const JobContext &) { order.add(name); });
            };
            submit("first", 1);
            auto one = submit("one", 2);
            auto two = submit("two", 1);
            auto wanted = submit("wanted", 2, {one, two});
            auto last = submit("last", 2);
            const auto was = jobs.stats().pending;

            failed = false;
            allocationsBeforeFailure = step;
            try {
                jobs.promote(wanted, JobPriority::Demand);
            } catch (const std::bad_alloc &) {
                failed = true;
            }
            allocationsBeforeFailure.reset();
            const auto now = jobs.stats().pending;
            EXPECT_EQ(was[0] + was[2], now[0] + now[2]);
            if (failed && again) {
                jobs.promote(wanted, JobPriority::Demand);
            }
            if (!failed || again) {
                EXPECT_EQ((std::array<int, kNumJobPriorities> {3, 0, 2}), jobs.stats().pending);
            }

            held.release();
            jobs.wait(wanted);
            jobs.wait(last);
            jobs.shutdown();
            if (!failed || again) {
                EXPECT_EQ((std::vector<std::string> {"one", "two", "wanted", "first", "last"}), order.names());
            } else if (now[0] == 0) {
                EXPECT_EQ((std::vector<std::string> {"first", "one", "two", "wanted", "last"}), order.names());
            } else {
                // One of those it follows was raised before the other failed to be.
                EXPECT_EQ((std::vector<std::string> {"one", "first", "last", "two", "wanted"}), order.names());
            }
            EXPECT_EQ((std::array<int, kNumJobPriorities> {}), jobs.stats().pending);
        }
        EXPECT_GT(step, 1u);
    }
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

// Whatever fails as the workers start is thrown to whoever starts them, and
// the workers that did start end with the service.
TEST(JobService, ends_the_workers_it_started_when_it_cannot_start_them_all) {
    JobServiceOptions options;
    options.workers = 3;
    size_t before = 0;
    for (bool started = false; !started; ++before) {
        ASSERT_LT(before, 100u);
        JobService jobs(options);
        allocationsBeforeFailure = before;
        try {
            jobs.init();
            started = true;
        } catch (const std::bad_alloc &) {
        }
        allocationsBeforeFailure.reset();
        if (started) {
            auto job = submitJob(jobs, request("after"), [](const JobContext &) { return 7; });
            jobs.wait(job);
            EXPECT_EQ(7, job->value());
        }
    }
    // At the least each worker's start failed once.
    EXPECT_GT(before, 3u);
}

// Whatever fails as a job is handed over is thrown to whoever hands it over.
// The job was then not taken: it counts for nothing, takes nobody's room, and
// can be handed over again, to end as it would have at first.
TEST(JobService, is_as_it_was_after_it_fails_to_take_a_job_and_takes_it_when_asked_again) {
    enum class Case {
        Alone,
        FollowingOthers,
        FollowingOneCancelled,
        WithNoRoom
    };
    // Each step of it that can fail does so once, in a service of its own.
    const auto failAt = [](size_t step, Case which, JobState outcome) {
        auto options = HeldService::oneWorker();
        options.maxPending = {8, 3, which == Case::WithNoRoom ? 0 : 1};
        HeldService held(options);
        auto &jobs = held.jobs;
        RunOrder order;
        const auto add = [&order](std::string name) {
            return [&order, name](const JobContext &) { order.add(name); };
        };
        auto first = submitJob(jobs, request("first"), add("first"));
        auto second = submitJob(jobs, request("second"), add("second"));
        auto cancelled = submitJob(jobs, request("cancelled"), add("cancelled"));
        jobs.cancel(cancelled);
        const auto was = jobs.stats();

        int told = 0;
        auto whom = std::make_shared<int>();
        std::weak_ptr<int> watched = whom;
        auto asked = request("job", JobPriority::Speculative, 1);
        if (which == Case::FollowingOthers) {
            asked.after = {first, second};
        } else if (which == Case::FollowingOneCancelled) {
            asked.after = {first, cancelled};
        }
        auto again = asked;
        asked.finished = [&told, whom = std::move(whom)]() { ++told; };
        again.finished = [&told]() { ++told; };

        auto job = std::make_shared<JobOf<void>>(add("job"));
        bool failed = false;
        allocationsBeforeFailure = step;
        try {
            jobs.submit(job, std::move(asked));
        } catch (const std::bad_alloc &) {
            failed = true;
        }
        allocationsBeforeFailure.reset();
        if (failed) {
            const auto now = jobs.stats();
            EXPECT_EQ(was.pending, now.pending);
            EXPECT_EQ(was.room, now.room);
            EXPECT_EQ(was.cancelled, now.cancelled);
            EXPECT_EQ(was.refused, now.refused);
            EXPECT_EQ(JobState::Waiting, job->state());
            EXPECT_EQ(0, told);
            EXPECT_TRUE(watched.expired());
            jobs.submit(job, std::move(again));
        }

        held.release();
        jobs.wait(second);
        jobs.wait(job);
        // The worker has told of the job before it comes to another.
        jobs.wait(submitJob(jobs, request("last"), [](const JobContext &) {}));
        EXPECT_EQ(outcome, job->state());
        EXPECT_EQ(outcome == JobState::Refused ? 0 : 1, told);
        auto ran = std::vector<std::string> {"first", "second"};
        if (outcome == JobState::Done) {
            ran.push_back("job");
        }
        EXPECT_EQ(ran, order.names());
        EXPECT_EQ((std::array<int, kNumJobPriorities> {}), jobs.stats().pending);
        return failed;
    };
    for (auto [which, outcome] : {std::pair {Case::Alone, JobState::Done}, std::pair {Case::FollowingOthers, JobState::Done},
                                  std::pair {Case::FollowingOneCancelled, JobState::Cancelled}, std::pair {Case::WithNoRoom, JobState::Refused}}) {
        size_t step = 0;
        for (bool failed = true; failed; ++step) {
            SCOPED_TRACE("case " + std::to_string(static_cast<int>(which)) + ", step " + std::to_string(step));
            ASSERT_LT(step, 100u);
            failed = failAt(step, which, outcome);
        }
        EXPECT_GT(step, 1u);
    }
}

// Nothing would finish what it waits for.
TEST(JobService, takes_no_job_that_follows_one_never_submitted_or_itself) {
    JobService jobs;
    auto before = std::make_shared<JobOf<void>>([](const JobContext &) {});
    auto job = std::make_shared<JobOf<int>>([](const JobContext &) { return 7; });
    auto asked = request("job");
    asked.after = {before};
    auto itself = request("job");
    itself.after = {job};

    EXPECT_THROW(jobs.submit(job, asked), std::logic_error);
    EXPECT_THROW(jobs.submit(job, itself), std::logic_error);
    EXPECT_EQ((std::array<int, kNumJobPriorities> {}), jobs.stats().pending);

    jobs.submit(before, request("before"));
    jobs.submit(job, asked);
    jobs.wait(job);
    EXPECT_EQ(7, job->value());
}

TEST(JobService, checks_dependencies_on_either_side_of_a_cancelled_job) {
    HeldService held;
    auto &jobs = held.jobs;
    auto cancelled = submitJob(jobs, request("cancelled"), [](const JobContext &) {});
    jobs.cancel(cancelled);
    ASSERT_EQ(JobState::Cancelled, cancelled->state());

    auto missing = std::make_shared<JobOf<void>>([](const JobContext &) {});
    auto job = std::make_shared<JobOf<int>>([](const JobContext &) { return 7; });
    auto asked = request("job");
    auto before = jobs.stats();
    asked.after = {missing, cancelled};
    EXPECT_THROW(jobs.submit(job, asked), std::logic_error);
    asked.after = {cancelled, missing};
    EXPECT_THROW(jobs.submit(job, asked), std::logic_error);
    EXPECT_EQ(before.pending, jobs.stats().pending);
    EXPECT_EQ(before.cancelled, jobs.stats().cancelled);

    jobs.submit(job, request("valid"));
    held.release();
    jobs.wait(job);
    EXPECT_EQ(7, job->value());
}

TEST(JobService, checks_dependencies_even_when_the_queue_is_full) {
    auto options = HeldService::oneWorker();
    options.maxPending = {4, 1, 4};
    HeldService held(options);
    auto &jobs = held.jobs;
    auto accepted = submitJob(jobs, request("accepted"), [](const JobContext &) { return 5; });
    auto before = jobs.stats();
    auto missing = std::make_shared<JobOf<void>>([](const JobContext &) {});
    auto job = std::make_shared<JobOf<int>>([](const JobContext &) { return 7; });
    auto asked = request("job");
    asked.after = {missing};
    EXPECT_THROW(jobs.submit(job, asked), std::logic_error);
    asked.after = {job};
    EXPECT_THROW(jobs.submit(job, asked), std::logic_error);
    EXPECT_EQ(before.pending, jobs.stats().pending);
    EXPECT_EQ(before.refused, jobs.stats().refused);
    EXPECT_EQ(JobState::Queued, accepted->state());

    held.release();
    jobs.wait(accepted);
    EXPECT_EQ(5, accepted->value());
    asked.after = {nullptr, accepted};
    jobs.submit(job, asked);
    jobs.wait(job);
    EXPECT_EQ(7, job->value());
}

// One not handed over again never runs, though the jobs it was to follow do,
// and nothing is kept of it.
TEST(JobService, keeps_nothing_of_a_job_it_failed_to_take) {
    HeldService held;
    auto &jobs = held.jobs;
    auto first = submitJob(jobs, request("first"), [](const JobContext &) {});
    auto second = submitJob(jobs, request("second"), [](const JobContext &) {});
    std::atomic_int ran {0};
    std::atomic_int told {0};

    for (bool following : {false, true}) {
        for (size_t before = 0;; ++before) {
            ASSERT_LT(before, 100u);
            auto job = std::make_shared<JobOf<void>>([&ran](const JobContext &) { ++ran; });
            std::weak_ptr<Job> watched = job;
            auto asked = request("job", JobPriority::Transition, 1 + before);
            asked.finished = [&told]() { ++told; };
            if (following) {
                asked.after = {first, second};
            }
            bool taken = false;
            allocationsBeforeFailure = before;
            try {
                jobs.submit(job, std::move(asked));
                taken = true;
            } catch (const std::bad_alloc &) {
            }
            allocationsBeforeFailure.reset();
            if (taken) {
                jobs.cancel(job);
                break;
            }
            job.reset();
            EXPECT_TRUE(watched.expired()) << before;
        }
    }

    told = 0;
    held.release();
    jobs.wait(second);
    jobs.shutdown();
    EXPECT_EQ(0, ran);
    EXPECT_EQ(0, told);
    EXPECT_EQ(3u, jobs.stats().done);
}

// A service not started before its first job starts its workers for it.
TEST(JobService, queues_no_job_it_cannot_start_its_workers_for) {
    for (size_t before = 0;; ++before) {
        ASSERT_LT(before, 100u);
        JobService jobs(HeldService::oneWorker());
        std::atomic_int ran {0};
        const auto count = [&ran](const JobContext &) { ++ran; };
        auto job = std::make_shared<JobOf<void>>(count);
        auto asked = request("job");
        bool taken = false;
        allocationsBeforeFailure = before;
        try {
            jobs.submit(job, std::move(asked));
            taken = true;
        } catch (const std::bad_alloc &) {
        }
        allocationsBeforeFailure.reset();
        if (!taken) {
            EXPECT_EQ((std::array<int, kNumJobPriorities> {}), jobs.stats().pending);
        }
        jobs.wait(submitJob(jobs, request("after"), count));
        EXPECT_EQ(taken ? 2 : 1, ran);
        if (taken) {
            break;
        }
    }
}

TEST(JobService, tells_whoever_asked_that_a_job_is_finished_once_its_state_and_value_are_there_to_read) {
    HeldService held;
    std::shared_ptr<JobOf<int>> job;
    int told = 0;
    JobState stateWhenTold = JobState::Waiting;
    int valueWhenTold = 0;
    int runningWhenTold = -1;
    Gate toldOnce;
    auto asked = request("sum");
    asked.finished = [&]() {
        stateWhenTold = job->state();
        valueWhenTold = job->value();
        // It is told with nothing of the service's held: the service can be asked.
        runningWhenTold = held.jobs.stats().running;
        ++told;
        toldOnce.open();
    };

    // The worker is held, so the job is not run before it is kept here.
    job = submitJob(held.jobs, std::move(asked), [](const JobContext &) { return 2 + 3; });
    held.release();
    EXPECT_TRUE(toldOnce.waitFor(std::chrono::seconds(10)));
    held.jobs.shutdown();

    EXPECT_EQ(1, told);
    EXPECT_EQ(JobState::Done, stateWhenTold);
    EXPECT_EQ(5, valueWhenTold);
    EXPECT_EQ(0, runningWhenTold);
}

TEST(JobService, tells_of_a_job_that_failed_or_was_cancelled_as_of_one_that_is_done_and_not_of_one_it_turned_away) {
    auto options = HeldService::oneWorker();
    options.maxPending = {4, 1, 4};
    HeldService held(options);
    std::mutex mutex;
    std::vector<std::string> told;
    auto asked = [&](std::string name, const std::shared_ptr<Job> *job) {
        auto asked = request(name);
        asked.finished = [&mutex, &told, name, job]() {
            std::lock_guard<std::mutex> lock(mutex);
            told.push_back(name + ((*job)->finished() ? " finished" : " not finished"));
        };
        return asked;
    };
    std::shared_ptr<Job> cancelled, refused, failed;
    const auto here = std::this_thread::get_id();
    std::thread::id cancelledToldOn;

    cancelled = std::make_shared<JobOf<void>>([](const JobContext &) {});
    auto cancelledAsked = asked("cancelled", &cancelled);
    cancelledAsked.finished = [inner = cancelledAsked.finished, &cancelledToldOn]() {
        cancelledToldOn = std::this_thread::get_id();
        inner();
    };
    held.jobs.submit(cancelled, std::move(cancelledAsked));
    refused = std::make_shared<JobOf<void>>([](const JobContext &) {});
    // The one place at its priority is the first job's.
    held.jobs.submit(refused, asked("refused", &refused));
    held.jobs.cancel(cancelled);
    failed = std::make_shared<JobOf<void>>([](const JobContext &) { throw std::runtime_error("no such thing"); });
    held.jobs.submit(failed, asked("failed", &failed));
    held.release();
    held.jobs.wait(failed);
    // A worker tells of the job it ran after whoever waits for it is let go.
    held.jobs.shutdown();

    std::lock_guard<std::mutex> lock(mutex);
    EXPECT_EQ((std::vector<std::string> {"cancelled finished", "failed finished"}), told);
    EXPECT_EQ(JobState::Refused, refused->state());
    EXPECT_EQ(JobState::Cancelled, cancelled->state());
    EXPECT_EQ(JobState::Failed, failed->state());
    // It is told of by the thread that ended it, as that returns.
    EXPECT_EQ(here, cancelledToldOn);
}

TEST(JobService, keeps_nothing_of_whom_to_tell_of_a_job_it_turned_away) {
    auto options = HeldService::oneWorker();
    options.maxPending = {4, 1, 4};
    HeldService held(options);
    auto first = submitJob(held.jobs, request("first"), [](const JobContext &) {});
    std::weak_ptr<int> watched;
    // Made where it is handed over, so that nothing here holds a copy: a
    // function moved from may keep what it held.
    auto asked = [&watched]() {
        auto kept = std::make_shared<int>(0);
        watched = kept;
        auto asked = request("turned away");
        asked.finished = [kept]() {};
        return asked;
    };

    auto refused = submitJob(held.jobs, asked(), [](const JobContext &) {});

    EXPECT_EQ(JobState::Refused, refused->state());
    // What it was to be told with went with the request.
    EXPECT_TRUE(watched.expired());
    held.release();
}

TEST(JobService, tells_the_others_of_the_jobs_it_cancels_together_though_one_told_throws) {
    auto held = std::make_unique<HeldService>();
    std::atomic_int told {0};
    Gate bothTold;
    auto counted = [&](std::string name) {
        auto asked = request(std::move(name));
        asked.finished = [&told, &bothTold]() {
            if (++told == 2) {
                bothTold.open();
            }
        };
        return asked;
    };
    auto first = submitJob(held->jobs, counted("first"), [](const JobContext &) {});
    auto throwing = request("throws");
    throwing.finished = []() { throw std::runtime_error("broken"); };
    auto second = submitJob(held->jobs, std::move(throwing), [](const JobContext &) {});
    auto third = submitJob(held->jobs, counted("third"), [](const JobContext &) {});

    // All three are cancelled as one, and told of as that lets go.
    std::thread shutdown([&held]() { held->jobs.shutdown(); });
    EXPECT_TRUE(bothTold.waitFor(std::chrono::seconds(10)));
    held->release();
    shutdown.join();

    EXPECT_EQ(2, told);
    EXPECT_EQ(JobState::Cancelled, second->state());
}

TEST(JobService, goes_on_with_its_work_after_a_finished_call_that_throws) {
    JobService jobs(HeldService::oneWorker());
    auto throwing = request("throws");
    throwing.finished = []() { throw std::runtime_error("broken"); };
    auto first = submitJob(jobs, std::move(throwing), [](const JobContext &) {});
    jobs.wait(first);

    auto second = submitJob(jobs, request("second"), [](const JobContext &) { return 7; });
    jobs.wait(second);

    EXPECT_EQ(JobState::Done, second->state());
    EXPECT_EQ(7, second->value());
    jobs.shutdown();
}

TEST(JobService, lets_a_finished_call_hand_over_and_cancel_jobs) {
    HeldService held;
    Gate nextRan;
    std::shared_ptr<Job> later;
    std::shared_ptr<Job> next;
    auto asked = request("first");
    asked.finished = [&]() {
        held.jobs.cancel(later);
        next = submitJob(held.jobs, request("next"), [&nextRan](const JobContext &) { nextRan.open(); });
    };
    // The worker is held, so the first job runs before the later one, which is less urgent.
    later = submitJob(held.jobs, request("later", JobPriority::Speculative), [](const JobContext &) {});
    auto first = submitJob(held.jobs, std::move(asked), [](const JobContext &) {});

    held.release();

    EXPECT_TRUE(nextRan.waitFor(std::chrono::seconds(10)));
    EXPECT_EQ(JobState::Cancelled, later->state());
    held.jobs.shutdown();
}

TEST(JobService, tells_of_the_jobs_it_cancels_as_it_shuts_down_before_it_waits_for_its_workers) {
    auto held = std::make_unique<HeldService>();
    Gate told;
    auto asked = request("queued");
    asked.finished = [&told]() { told.open(); };
    auto queued = submitJob(held->jobs, std::move(asked), [](const JobContext &) {});

    // Shutting down waits for the worker, which is held.
    std::thread shutdown([&held]() { held->jobs.shutdown(); });
    EXPECT_TRUE(told.waitFor(std::chrono::seconds(10)));

    EXPECT_EQ(JobState::Cancelled, queued->state());
    held->release();
    shutdown.join();
}
