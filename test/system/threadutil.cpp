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

#include <gtest/gtest.h>

#include <string>
#include <thread>

#include "reone/system/threadutil.h"

using namespace reone;

TEST(ThreadUtil, should_name_a_started_thread) {
    std::string name;

    startThread("started", [&name]() { name = threadName(); }).join();

    EXPECT_EQ("started", name);
}

TEST(ThreadUtil, should_forget_a_started_threads_name_once_it_ends) {
    std::thread::id startedId;
    startThread("forgotten", [&startedId]() { startedId = std::this_thread::get_id(); }).join();

    // A later thread can be given the ended thread's ID, though not every
    // system reuses one straight away. The limit on tries is arbitrary.
    for (int attempt = 0; attempt < 100; ++attempt) {
        std::thread::id id;
        std::string name;
        std::thread([&id, &name]() {
            id = std::this_thread::get_id();
            name = threadName();
        }).join();
        if (id == startedId) {
            EXPECT_NE("forgotten", name);
            return;
        }
    }
    GTEST_SKIP() << "No later thread was given the same ID";
}
