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

#include "../clock.h"
#include "../jobs.h"

#include "services.h"

namespace reone {

class SystemModule : boost::noncopyable {
public:
    /** jobWorkers is the number of background workers; zero picks one from the hardware. */
    SystemModule(IClock &clock, int jobWorkers = 0) :
        _clock(clock),
        _jobWorkers(jobWorkers) {
    }

    ~SystemModule() { deinit(); }

    void init();
    void deinit();

    /**
     * Ends background work: nothing more is taken, what has not started is
     * cancelled, and it returns when the workers have ended. Called before
     * the services a job may be using are destroyed.
     */
    void stopJobs();

    IClock &clock() {
        return _clock;
    }

    SystemServices &services() {
        return *_services;
    }

private:
    IClock &_clock;
    int _jobWorkers;

    std::unique_ptr<JobService> _jobs;

    std::unique_ptr<SystemServices> _services;
};

} // namespace reone
