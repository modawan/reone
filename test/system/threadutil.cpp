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

#include <optional>
#include <string>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "reone/system/threadutil.h"

using namespace reone;

// The calling thread's name as the system's tools show it, or none where the
// system can't say.
static std::optional<std::string> systemThreadName() {
#ifdef _WIN32
    using GetThreadDescriptionFunc = HRESULT(WINAPI *)(HANDLE, PWSTR *);
    auto kernel = GetModuleHandleW(L"kernel32.dll");
    auto address = kernel ? GetProcAddress(kernel, "GetThreadDescription") : nullptr;
    if (!address) {
        return std::nullopt;
    }
    // GetProcAddress returns every function as FARPROC; this one has the
    // signature above.
    auto getDescription = reinterpret_cast<GetThreadDescriptionFunc>(reinterpret_cast<void (*)()>(address));
    PWSTR description = nullptr;
    if (FAILED(getDescription(GetCurrentThread(), &description))) {
        return std::nullopt;
    }
    int length = WideCharToMultiByte(CP_UTF8, 0, description, -1, nullptr, 0, nullptr, nullptr);
    std::string name(length > 0 ? static_cast<std::size_t>(length) : 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, description, -1, name.data(), length, nullptr, nullptr);
    LocalFree(description);
    name.resize(name.size() - 1);
    return name;
#else
    char name[64] {};
    if (pthread_getname_np(pthread_self(), name, sizeof(name)) != 0) {
        return std::nullopt;
    }
    return std::string(name);
#endif
}

TEST(ThreadUtil, should_name_a_started_thread) {
    std::string name;

    startThread("started", [&name]() { name = threadName(); }).join();

    EXPECT_EQ("started", name);
}

TEST(ThreadUtil, should_give_a_started_thread_its_name_in_the_system) {
    std::optional<std::string> name;

    startThread("system-named", [&name]() { name = systemThreadName(); }).join();

    if (!name) {
        GTEST_SKIP() << "This system can't report thread names";
    }
    EXPECT_EQ("system-named", *name);
}

#if !defined(_WIN32) && !defined(__APPLE__)
TEST(ThreadUtil, should_cut_a_long_name_to_what_linux_allows) {
    std::string name;
    std::optional<std::string> systemName;

    startThread("a-name-longer-than-linux-allows", [&]() {
        name = threadName();
        systemName = systemThreadName();
    }).join();

    EXPECT_EQ("a-name-longer-than-linux-allows", name);
    EXPECT_EQ("a-name-longer-t", systemName.value_or(""));
}
#endif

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
