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

#include "reone/system/types.h"

namespace reone {

struct WindowID {
    static constexpr wxWindowID gameDir = wxID_HIGHEST + 1;
    static constexpr wxWindowID launch = wxID_HIGHEST + 2;
    static constexpr wxWindowID saveConfig = wxID_HIGHEST + 3;
    static constexpr wxWindowID findWorkshop = wxID_HIGHEST + 4;
};

class LauncherFrame : public wxFrame {
public:
    LauncherFrame();

private:
    struct Configuration {
        std::string gameDir;
        std::vector<std::string> roots;
        bool devMode {true};
        bool wheelZoom {false};
        int width {1024};
        int height {768};
        int winscale {100};
        bool fullscreen {false};
        bool vsync {false};
        bool grass {true};
        bool pbr {false};
        bool ssao {false};
        bool ssr {false};
        bool fxaa {true};
        bool sharpen {true};
        bool fullRes {false};
        bool stretch {false};
        int rumble {100};
        int controllerScreens {1};
        int texQuality {0};
        int shadowres {1};
        int anisofilter {2};
        int drawdist {64};
        int musicvol {85};
        int voicevol {85};
        int soundvol {85};
        int movievol {85};
        std::string logsev {"info"};
        LogSeverity logbacktraces {LogSeverity::Error};
    } _config;

    wxTextCtrl *_textCtrlGameDir;
    wxTextCtrl *_textCtrlRoots;
    wxCheckBox *_checkBoxDev;
    wxCheckBox *_checkBoxWheelZoom;
    wxChoice *_choiceResolution;
    wxChoice *_choiceWinScale;
    wxChoice *_choiceRenderer;
    wxChoice *_choiceTextureQuality;
    wxChoice *_choiceShadowResolution;
    wxChoice *_choiceAnisoFilter;
    wxSlider *_sliderDrawDistance;
    wxCheckBox *_checkBoxFullscreen;
    wxCheckBox *_checkBoxVSync;
    wxCheckBox *_checkBoxGrass;
    wxCheckBox *_checkBoxSSAO;
    wxCheckBox *_checkBoxSSR;
    wxCheckBox *_checkBoxFXAA;
    wxCheckBox *_checkBoxSharpen;
    wxCheckBox *_checkBoxFullRes;
    wxCheckBox *_checkBoxStretch;
    wxSlider *_sliderRumble;
    wxChoice *_choiceControllerScreens;
    wxSlider *_sliderVolumeMusic;
    wxSlider *_sliderVolumeVoice;
    wxSlider *_sliderVolumeSound;
    wxSlider *_sliderVolumeMovie;
    wxChoice *_choiceLogSeverity;
    std::vector<std::pair<LogChannel, wxChoice *>> _choiceLogChannels;
    wxChoice *_choiceLogBacktraces;
    // Touchpads turn the wheel a fraction of a notch at a time, so the
    // rotation over the channel dropdowns adds up until it makes a notch.
    int _logChannelsWheelRotation {0};

    void OnLaunch(wxCommandEvent &event);
    void OnSaveConfig(wxCommandEvent &event);
    void OnGameDirLeftDown(wxMouseEvent &event);
    void OnFindWorkshop(wxCommandEvent &event);

    void LoadConfiguration();
    void SaveConfiguration();
};

} // namespace reone
