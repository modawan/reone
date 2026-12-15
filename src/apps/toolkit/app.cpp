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

#ifdef _WIN32
#include <windows.h>
#endif
#include "SDL3/SDL.h"

#include "reone/system/crashreport.h"
#include "reone/system/logger.h"
#include "reone/system/logutil.h"
#include "reone/system/threadutil.h"

#include "view/resource/explorerframe.h"

namespace reone {

bool ToolkitApp::OnInit() {
#ifdef _WIN32
    SetProcessDPIAware();
#endif
    markMainThread();
    Logger::instance.init(
        LogSpec {LogSeverity::Warn,
                 {{LogChannel::Global, LogSeverity::Debug},
                  {LogChannel::Resources, LogSeverity::Debug},
                  {LogChannel::Graphics, LogSeverity::Debug},
                  {LogChannel::Audio, LogSeverity::Debug}}},
        "toolkit.log");
    installCrashReport(Logger::instance);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        throw std::runtime_error("SDL_Init failed: " + std::string(SDL_GetError()));
    }
    SDL_GL_LoadLibrary(NULL);

    wxImage::AddHandler(new wxTGAHandler);
    m_viewModel = std::make_unique<ResourceExplorerViewModel>();
    auto frame = new ResourceExplorerFrame {*m_viewModel};
    frame->Show();
    return true;
};

#if wxUSE_EXCEPTIONS
// Logs the exception being handled. Call it inside a catch block.
static void logCurrentException() {
    try {
        throw;
    } catch (const std::exception &ex) {
        error(std::string("Toolkit failure: ") + ex.what());
    } catch (...) {
        error("Toolkit failure: unknown exception");
    }
}

bool ToolkitApp::OnExceptionInMainLoop() {
    // A call while another waits on wxWidgets is for a new exception.
    if (!m_exceptionLogged || m_exceptionHookDepth > 0) {
        logCurrentException();
    }
    ++m_exceptionHookDepth;
    try {
        bool keepRunning = wxApp::OnExceptionInMainLoop();
        --m_exceptionHookDepth;
        // wxWidgets dropped the exception, so the next one is new.
        m_exceptionLogged = false;
        return keepRunning;
    } catch (...) {
        --m_exceptionHookDepth;
        m_exceptionLogged = true;
        throw;
    }
}

void ToolkitApp::OnUnhandledException() {
    if (!m_exceptionLogged) {
        logCurrentException();
    }
    wxApp::OnUnhandledException();
}
#endif

} // namespace reone

wxIMPLEMENT_APP(reone::ToolkitApp);
