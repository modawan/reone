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

#include "app.h"

#include "reone/system/appdirs.h"
#include "reone/system/crashreport.h"
#include "reone/system/logger.h"
#include "reone/system/logutil.h"
#include "reone/system/threadutil.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include "frame.h"

namespace reone {

bool LauncherApp::OnInit() {
#ifdef _WIN32
    SetProcessDPIAware();
#endif
    markMainThread();
    Logger::instance.init(LogSpec {LogSeverity::Info}, (stateDirectory() / "launcher.log").string());
    installCrashReport(Logger::instance);
    auto frame = new LauncherFrame(); // managed by the library
    frame->Show();
    return true;
};

#if wxUSE_EXCEPTIONS
// Logs the exception being handled. Call it inside a catch block.
static void logCurrentException() {
    try {
        throw;
    } catch (const std::exception &ex) {
        error(std::string("Launcher failure: ") + ex.what());
    } catch (...) {
        error("Launcher failure: unknown exception");
    }
}

bool LauncherApp::OnExceptionInMainLoop() {
    // A call while another waits on wxWidgets is for a new exception.
    if (!_exceptionLogged || _exceptionHookDepth > 0) {
        logCurrentException();
    }
    ++_exceptionHookDepth;
    try {
        bool keepRunning = wxApp::OnExceptionInMainLoop();
        --_exceptionHookDepth;
        // wxWidgets dropped the exception, so the next one is new.
        _exceptionLogged = false;
        return keepRunning;
    } catch (...) {
        --_exceptionHookDepth;
        _exceptionLogged = true;
        throw;
    }
}

void LauncherApp::OnUnhandledException() {
    if (!_exceptionLogged) {
        logCurrentException();
    }
    wxApp::OnUnhandledException();
}
#endif

} // namespace reone

wxIMPLEMENT_APP(reone::LauncherApp);
