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

#include "reone/system/threadutil.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "crashreport/report.h"

namespace reone {

static std::thread::id g_mainThreadId;
static std::unordered_map<std::thread::id, std::string> g_threadNames;
static std::mutex g_threadNamesMutex;
static std::queue<std::function<void()>> g_mainThreadTasks;
static std::mutex g_mainThreadTasksMutex;

void markMainThread() {
    g_mainThreadId = std::this_thread::get_id();
    setThreadName("main");
}

void checkMainThread() {
    if (std::this_thread::get_id() != g_mainThreadId) {
        throw std::logic_error("Operation forbidden outside the main thread");
    }
}

bool isMainThread() {
    return std::this_thread::get_id() == g_mainThreadId;
}

void setThreadName(std::string name) {
    std::lock_guard<std::mutex> lock {g_threadNamesMutex};
    g_threadNames.insert_or_assign(std::this_thread::get_id(), std::move(name));
}

// Called as a started thread ends, so a later thread given the same ID isn't
// logged under its name.
static void forgetThreadName() {
    std::lock_guard<std::mutex> lock {g_threadNamesMutex};
    g_threadNames.erase(std::this_thread::get_id());
}

// Names the calling thread in debuggers and other system tools. Only started
// threads get this, so the main thread keeps the name the process started with.
static void setSystemThreadName(const std::string &name) {
#if defined(_WIN32)
    // SetThreadDescription arrived in Windows 10 1607, so it's looked up here
    // to keep the engine starting on Windows without it.
    using SetThreadDescriptionFunc = HRESULT(WINAPI *)(HANDLE, PCWSTR);
    auto kernel = GetModuleHandleW(L"kernel32.dll");
    auto address = kernel ? GetProcAddress(kernel, "SetThreadDescription") : nullptr;
    if (!address) {
        return;
    }
    // GetProcAddress returns every function as FARPROC; this one has the
    // signature above. The cast goes through a plain function pointer type,
    // which GCC accepts without a cast-function-type warning.
    auto setDescription = reinterpret_cast<SetThreadDescriptionFunc>(reinterpret_cast<void (*)()>(address));
    int length = MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, nullptr, 0);
    if (length <= 0) {
        return;
    }
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    if (MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, wide.data(), length) <= 0) {
        return;
    }
    // A thread without a description runs the same, so a failure is ignored.
    (void)setDescription(GetCurrentThread(), wide.c_str());
#elif defined(__APPLE__)
    // macOS names only the calling thread, and keeps up to 63 bytes.
    (void)pthread_setname_np(name.substr(0, 63).c_str());
#else
    // Linux rejects a name longer than 15 characters, so it's cut to fit. It
    // also shows the main thread's name as the process's, which is why only
    // started threads are named.
    (void)pthread_setname_np(pthread_self(), name.substr(0, 15).c_str());
#endif
}

const std::string &threadName() {
    std::lock_guard<std::mutex> lock {g_threadNamesMutex};
    auto id = std::this_thread::get_id();
    if (g_threadNames.count(id) == 0) {
        std::ostringstream stream;
        stream << id;
        g_threadNames.insert({id, stream.str()});
    }
    return g_threadNames.at(id);
}

std::thread startThread(std::string name, std::function<void()> body) {
    return std::thread([name = std::move(name), body = std::move(body)]() {
        setThreadName(name);
        setSystemThreadName(name);
        struct NameRelease {
            ~NameRelease() { forgetThreadName(); }
        } nameRelease;
        // After the name, which it copies for the crash report.
        crashreport::ThreadSetup crashSetup;
        body();
    });
}

} // namespace reone
