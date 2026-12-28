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

#include <wx/wxprec.h>

#ifndef WX_PRECOMP
#include <wx/wx.h>
#endif

#include "viewmodel/resource/explorer.h"

namespace reone {

class ToolkitApp : public wxApp {
public:
    bool OnInit() override;

#if wxUSE_EXCEPTIONS
    /**
     * Called inside the catch block when an exception escapes an event
     * handler. Logs it as an error, once however many event loops it
     * leaves, then lets wxWidgets decide whether the app goes on, which it
     * asks the user on Windows.
     */
    bool OnExceptionInMainLoop() override;

    /**
     * wxWidgets ends the app here when an exception escapes OnInit, or an
     * event handler's exception it rethrew, so the crash report never sees
     * it. Logs it as an error unless OnExceptionInMainLoop already did.
     */
    void OnUnhandledException() override;
#endif

private:
    std::unique_ptr<ResourceExplorerViewModel> m_viewModel;
#if wxUSE_EXCEPTIONS
    // Set while an exception that's already logged leaves the event loops.
    // Catching one wxWidgets rethrows, as from ShowModal, would leave it set
    // and hide the exceptions after it.
    bool m_exceptionLogged {false};
    // OnExceptionInMainLoop calls still waiting on wxWidgets. Its prompt on
    // Windows runs a message loop, where another handler can throw.
    int m_exceptionHookDepth {0};
#endif
};

} // namespace reone
