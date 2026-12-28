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

#include "frame.h"

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/tglbtn.h>
#include <wx/utils.h>

#include "reone/graphics/types.h"
#include "reone/system/appdirs.h"
#include "reone/system/buildinfo.h"
#include "reone/system/lognames.h"
#include "reone/system/logspec.h"

using namespace boost::program_options;

using namespace reone::graphics;

namespace reone {

static const char kIconName[] = "reone";
static const char kTslWorkshopFolder[] = "workshop/content/208580";

// A Steam library keeps a game in steamapps/common/<game> and the items
// subscribed for it in steamapps/workshop/content/<app>/<item>. The items come
// back in order of their number.
static std::vector<std::filesystem::path> steamWorkshopItems(const std::filesystem::path &gameDir) {
    std::vector<std::pair<unsigned long long, std::filesystem::path>> items;
    auto folder = gameDir.parent_path().parent_path() / kTslWorkshopFolder;
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator(folder, error)) {
        auto name = entry.path().filename().string();
        if (!entry.is_directory() || name.empty() || !std::all_of(name.begin(), name.end(), [](unsigned char ch) { return std::isdigit(ch); })) {
            continue;
        }
        items.emplace_back(std::stoull(name), entry.path());
    }
    std::sort(items.begin(), items.end());
    std::vector<std::filesystem::path> result;
    for (auto &item : items) {
        result.push_back(std::move(item.second));
    }
    return result;
}

// A log level as the launcher's lists show it, such as "Debug".
static wxString levelLabel(LogSeverity severity) {
    return wxString(logSeverityName(severity)).Capitalize();
}

// Where a log level sits in the launcher's lists, which follow logSeverities.
static int levelIndex(LogSeverity severity) {
    auto severities = logSeverities();
    return static_cast<int>(std::find(severities.begin(), severities.end(), severity) - severities.begin());
}

LauncherFrame::LauncherFrame() :
    wxFrame(nullptr, wxID_ANY, wxString::Format("reone %s", versionString()), wxDefaultPosition, wxDefaultSize, wxDEFAULT_FRAME_STYLE & ~(wxRESIZE_BORDER | wxMAXIMIZE_BOX | wxMINIMIZE_BOX)) {

#ifdef _WIN32
    SetIcon(wxIcon(kIconName));
#endif

    LoadConfiguration();

    // Setup controls

    auto labelGameDir = new wxStaticText(this, wxID_ANY, "Game Directory", wxDefaultPosition, wxDefaultSize);

    _textCtrlGameDir = new wxTextCtrl(this, WindowID::gameDir, _config.gameDir, wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    _textCtrlGameDir->Bind(wxEVT_LEFT_DOWN, &LauncherFrame::OnGameDirLeftDown, this, WindowID::gameDir);

    auto labelRoots = new wxStaticText(this, wxID_ANY, "Further TSL Content Folders (one per line, a later one wins)", wxDefaultPosition, wxDefaultSize);

    _textCtrlRoots = new wxTextCtrl(this, wxID_ANY, boost::join(_config.roots, "\n"), wxDefaultPosition, wxSize(-1, 60), wxTE_MULTILINE | wxTE_DONTWRAP);

    auto gameSizer = new wxBoxSizer(wxVERTICAL);
    gameSizer->Add(labelGameDir, wxSizerFlags(0).Expand());
    gameSizer->Add(_textCtrlGameDir, wxSizerFlags(0).Expand());
    gameSizer->Add(labelRoots, wxSizerFlags(0).Expand().Border(wxTOP, 3));
    gameSizer->Add(_textCtrlRoots, wxSizerFlags(0).Expand());
    gameSizer->Add(new wxButton(this, WindowID::findWorkshop, "Add Steam Workshop Items"), wxSizerFlags(0).Border(wxTOP, 3));

    _checkBoxDev = new wxCheckBox(this, wxID_ANY, "Developer Mode", wxDefaultPosition, wxDefaultSize);
    _checkBoxDev->SetValue(_config.devMode);

    _checkBoxWheelZoom = new wxCheckBox(this, wxID_ANY, "Zoom the Camera with the Mouse Wheel", wxDefaultPosition, wxDefaultSize);
    _checkBoxWheelZoom->SetValue(_config.wheelZoom);

    // END Setup controls

    // Graphics

    // Render Resolution

    wxArrayString resChoices;
    resChoices.Add("800x600");
    resChoices.Add("1024x768");
    resChoices.Add("1280x720");
    resChoices.Add("1280x1024");
    resChoices.Add("1366x768");
    resChoices.Add("1600x900");
    resChoices.Add("1600x1200");
    resChoices.Add("1920x1080");
    resChoices.Add("2560x1440");
    resChoices.Add("3840x2160");

    int displayW, displayH;
    wxDisplaySize(&displayW, &displayH);
    std::string displayRes = std::to_string(displayW) + "x" + std::to_string(displayH);
    if (resChoices.Index(displayRes) == wxNOT_FOUND) {
        resChoices.Add(displayRes);
    }

    std::string configResolution(str(boost::format("%dx%d") % _config.width % _config.height));
    int resSelection = resChoices.Index(configResolution);
    if (resSelection == wxNOT_FOUND) {
        resChoices.Add(configResolution);
        resSelection = resChoices.GetCount() - 1;
    }

    auto labelResolution = new wxStaticText(this, wxID_ANY, "Render Resolution", wxDefaultPosition, wxDefaultSize);

    _choiceResolution = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, resChoices);
    _choiceResolution->SetSelection(resSelection);

    auto resSizer = new wxBoxSizer(wxVERTICAL);
    resSizer->Add(labelResolution, wxSizerFlags(0).Expand());
    resSizer->Add(_choiceResolution, wxSizerFlags(0).Expand());

    // END Render Resolution

    // Window Scale

    auto winScalesLabel = new wxStaticText(this, wxID_ANY, "Window Scale", wxDefaultPosition, wxDefaultSize);

    wxArrayString winScales;
    winScales.Add("100%");
    winScales.Add("125%");
    winScales.Add("150%");
    winScales.Add("175%");
    winScales.Add("200%");
    int winScaleSel = winScales.Index(str(boost::format("%d%%") % _config.winscale));
    if (winScaleSel == wxNOT_FOUND) {
        winScaleSel = 0;
    }
    _choiceWinScale = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, winScales);
    _choiceWinScale->SetSelection(winScaleSel);

    auto winScaleSizer = new wxBoxSizer(wxVERTICAL);
    winScaleSizer->Add(winScalesLabel, wxSizerFlags(0).Expand());
    winScaleSizer->Add(_choiceWinScale, wxSizerFlags(0).Expand());

    // END Window Scale

    // Renderer

    auto labelRenderer = new wxStaticText(this, wxID_ANY, "Renderer", wxDefaultPosition, wxDefaultSize);

    wxArrayString rendererChoices;
    rendererChoices.Add("Retro");
    rendererChoices.Add("PBR");

    _choiceRenderer = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, rendererChoices);
    _choiceRenderer->SetSelection(_config.pbr ? 1 : 0);
    _choiceRenderer->Bind(wxEVT_COMMAND_CHOICE_SELECTED, [this](const wxCommandEvent &evt) {
        auto selection = evt.GetSelection();
        if (selection == 1) {
            // PBR
            _checkBoxSSAO->Enable();
            _checkBoxSSR->Enable();
        } else {
            // Retro
            _checkBoxSSAO->Disable();
            _checkBoxSSR->Disable();
        }
    });

    auto rendererSizer = new wxBoxSizer(wxVERTICAL);
    rendererSizer->Add(labelRenderer, wxSizerFlags(0).Expand());
    rendererSizer->Add(_choiceRenderer, wxSizerFlags(0).Expand());

    // END Renderer

    // Texture Quality

    auto labelTextureQuality = new wxStaticText(this, wxID_ANY, "Texture Quality", wxDefaultPosition, wxDefaultSize);

    wxArrayString textureQualityChoices;
    textureQualityChoices.Add("High");
    textureQualityChoices.Add("Medium");
    textureQualityChoices.Add("Low");

    _choiceTextureQuality = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, textureQualityChoices);
    _choiceTextureQuality->SetSelection(_config.texQuality);

    auto textureQualitySizer = new wxBoxSizer(wxVERTICAL);
    textureQualitySizer->Add(labelTextureQuality, wxSizerFlags(0).Expand());
    textureQualitySizer->Add(_choiceTextureQuality, wxSizerFlags(0).Expand());

    // END Texture Quality

    // Shadow Map Resolution

    wxArrayString shadowResChoices;
    shadowResChoices.Add("1024");
    shadowResChoices.Add("2048");
    shadowResChoices.Add("4096");

    auto labelShadowResolution = new wxStaticText(this, wxID_ANY, "Shadow Map Resolution", wxDefaultPosition, wxDefaultSize);

    _choiceShadowResolution = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, shadowResChoices);
    _choiceShadowResolution->SetSelection(_config.shadowres);

    auto shadowResSizer = new wxBoxSizer(wxVERTICAL);
    shadowResSizer->Add(labelShadowResolution, wxSizerFlags(0).Expand());
    shadowResSizer->Add(_choiceShadowResolution, wxSizerFlags(0).Expand());

    // END Shadow Map Resolution

    // Anisotropic Filtering

    wxArrayString anisoFilterChoices;
    anisoFilterChoices.Add("Off");
    anisoFilterChoices.Add("2x");
    anisoFilterChoices.Add("4x");
    anisoFilterChoices.Add("8x");
    anisoFilterChoices.Add("16x");

    auto labelAnisoFilter = new wxStaticText(this, wxID_ANY, "Anisotropic Filtering", wxDefaultPosition, wxDefaultSize);

    _choiceAnisoFilter = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, anisoFilterChoices);
    _choiceAnisoFilter->SetSelection(_config.anisofilter);

    auto anisoFilterSizer = new wxBoxSizer(wxVERTICAL);
    anisoFilterSizer->Add(labelAnisoFilter, wxSizerFlags(0).Expand());
    anisoFilterSizer->Add(_choiceAnisoFilter, wxSizerFlags(0).Expand());

    // END Anisotropic Filtering

    // Object Draw Distance

    auto labelDrawDistance = new wxStaticText(this, wxID_ANY, "Object Draw Distance", wxDefaultPosition, wxDefaultSize);
    _sliderDrawDistance = new wxSlider(this, wxID_ANY, _config.drawdist, 32, 128, wxDefaultPosition, wxDefaultSize);

    auto drawDistanceSizer = new wxBoxSizer(wxVERTICAL);
    drawDistanceSizer->Add(labelDrawDistance, wxSizerFlags(0).Expand());
    drawDistanceSizer->Add(_sliderDrawDistance, wxSizerFlags(0).Expand());

    // END Object Draw Distance

    _checkBoxFullscreen = new wxCheckBox(this, wxID_ANY, "Enable Fullscreen", wxDefaultPosition, wxDefaultSize);
    _checkBoxFullscreen->SetValue(_config.fullscreen);

    _checkBoxVSync = new wxCheckBox(this, wxID_ANY, "Enable V-Sync", wxDefaultPosition, wxDefaultSize);
    _checkBoxVSync->SetValue(_config.vsync);

    _checkBoxGrass = new wxCheckBox(this, wxID_ANY, "Enable Grass", wxDefaultPosition, wxDefaultSize);
    _checkBoxGrass->SetValue(_config.grass);

    _checkBoxSSAO = new wxCheckBox(this, wxID_ANY, "Enable SSAO", wxDefaultPosition, wxDefaultSize);
    _checkBoxSSAO->SetValue(_config.ssao);

    _checkBoxSSR = new wxCheckBox(this, wxID_ANY, "Enable SSR", wxDefaultPosition, wxDefaultSize);
    _checkBoxSSR->SetValue(_config.ssr);

    if (!_config.pbr) {
        _checkBoxSSAO->Disable();
        _checkBoxSSR->Disable();
    }

    _checkBoxFXAA = new wxCheckBox(this, wxID_ANY, "Enable FXAA", wxDefaultPosition, wxDefaultSize);
    _checkBoxFXAA->SetValue(_config.fxaa);

    _checkBoxSharpen = new wxCheckBox(this, wxID_ANY, "Enable Image Sharpening", wxDefaultPosition, wxDefaultSize);
    _checkBoxSharpen->SetValue(_config.sharpen);

    _checkBoxFullRes = new wxCheckBox(this, wxID_ANY, "Draw the World at Full Resolution", wxDefaultPosition, wxDefaultSize);
    _checkBoxFullRes->SetValue(_config.fullRes);

    _checkBoxStretch = new wxCheckBox(this, wxID_ANY, "Stretch to Fill the Screen", wxDefaultPosition, wxDefaultSize);
    _checkBoxStretch->SetValue(_config.stretch);

    auto graphicsSizer = new wxStaticBoxSizer(wxVERTICAL, this, "Graphics");
    graphicsSizer->Add(resSizer, wxSizerFlags(0).Expand());
    graphicsSizer->Add(winScaleSizer, wxSizerFlags(0).Expand());
    graphicsSizer->Add(rendererSizer, wxSizerFlags(0).Expand());
    graphicsSizer->Add(textureQualitySizer, wxSizerFlags(0).Expand());
    graphicsSizer->Add(shadowResSizer, wxSizerFlags(0).Expand());
    graphicsSizer->Add(anisoFilterSizer, wxSizerFlags(0).Expand());
    graphicsSizer->Add(drawDistanceSizer, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxFullscreen, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxVSync, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxGrass, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxSSAO, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxSSR, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxFXAA, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxSharpen, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxFullRes, wxSizerFlags(0).Expand());
    graphicsSizer->Add(_checkBoxStretch, wxSizerFlags(0).Expand());

    // END Graphics

    // Audio

    auto labelVolumeMusic = new wxStaticText(this, wxID_ANY, "Music Volume", wxDefaultPosition, wxDefaultSize);
    _sliderVolumeMusic = new wxSlider(this, wxID_ANY, _config.musicvol, 0, 100, wxDefaultPosition, wxDefaultSize);

    auto labelVolumeVoice = new wxStaticText(this, wxID_ANY, "Voice Volume", wxDefaultPosition, wxDefaultSize);
    _sliderVolumeVoice = new wxSlider(this, wxID_ANY, _config.voicevol, 0, 100, wxDefaultPosition, wxDefaultSize);

    auto labelVolumeSound = new wxStaticText(this, wxID_ANY, "Sound Volume", wxDefaultPosition, wxDefaultSize);
    _sliderVolumeSound = new wxSlider(this, wxID_ANY, _config.soundvol, 0, 100, wxDefaultPosition, wxDefaultSize);

    auto labelVolumeMovie = new wxStaticText(this, wxID_ANY, "Movie Volume", wxDefaultPosition, wxDefaultSize);
    _sliderVolumeMovie = new wxSlider(this, wxID_ANY, _config.movievol, 0, 100, wxDefaultPosition, wxDefaultSize);

    auto audioSizer = new wxStaticBoxSizer(wxVERTICAL, this, "Audio");
    audioSizer->Add(labelVolumeMusic, wxSizerFlags(0).Expand());
    audioSizer->Add(_sliderVolumeMusic, wxSizerFlags(0).Expand());
    audioSizer->Add(labelVolumeVoice, wxSizerFlags(0).Expand());
    audioSizer->Add(_sliderVolumeVoice, wxSizerFlags(0).Expand());
    audioSizer->Add(labelVolumeSound, wxSizerFlags(0).Expand());
    audioSizer->Add(_sliderVolumeSound, wxSizerFlags(0).Expand());
    audioSizer->Add(labelVolumeMovie, wxSizerFlags(0).Expand());
    audioSizer->Add(_sliderVolumeMovie, wxSizerFlags(0).Expand());

    // END Audio

    // Logging

    // Entries the engine would skip, old numbers included, are left out here
    // and so are gone once the configuration is saved.
    auto logSpec = parseLogSpec(_config.logsev).spec;

    wxArrayString logSeverityChoices;
    for (auto severity : logSeverities()) {
        logSeverityChoices.Add(levelLabel(severity));
    }

    auto labelLogSeverity = new wxStaticText(this, wxID_ANY, "Level", wxDefaultPosition, wxDefaultSize);
    _choiceLogSeverity = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, logSeverityChoices);
    _choiceLogSeverity->SetSelection(levelIndex(logSpec.defaultSeverity));

    auto labelLogChannels = new wxStaticText(this, wxID_ANY, "Channels", wxDefaultPosition, wxDefaultSize);
    // The channels scroll, so the box keeps to the height of the columns
    // beside it however many channels there are.
    auto logChannelsWindow = new wxScrolledWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL);
    // Three columns, a parent's toggle that shows or hides the rows under it,
    // a channel's name and its dropdown, with gaps as wide as the borders
    // around the window's other controls.
    auto logChannelsSizer = new wxFlexGridSizer(3, wxSize(3, 3));
    logChannelsSizer->AddGrowableCol(2);
    auto channels = logChannels();
    std::set<LogChannel> logChannelParents;
    for (auto channel : channels) {
        if (auto parent = logChannelParent(channel)) {
            logChannelParents.insert(*parent);
        }
    }
    struct LogChannelChildren {
        wxToggleButton *toggle {nullptr};
        std::vector<wxSizerItem *> cells;
        bool open {false};
    };
    std::map<LogChannel, LogChannelChildren> logChannelChildren;
    for (auto channel : channels) {
        // The first choice writes nothing for the channel, so it follows the
        // Level above, or its parent for a child.
        auto parent = logChannelParent(channel);
        wxArrayString choices;
        choices.Add(parent ? wxString("Same as ") + logChannelName(*parent) : wxString("Default"));
        for (const auto &label : logSeverityChoices) {
            choices.Add(label);
        }
        auto choice = new wxChoice(logChannelsWindow, wxID_ANY, wxDefaultPosition, wxDefaultSize, choices);
        // GTK's dropdowns take the wheel to change their selection. Here it
        // scrolls the list, so scrolling past a channel leaves its level alone.
        choice->Bind(wxEVT_MOUSEWHEEL, [this, logChannelsWindow](wxMouseEvent &event) {
            if (event.GetWheelAxis() != wxMOUSE_WHEEL_VERTICAL) {
                return;
            }
            _logChannelsWheelRotation += event.GetWheelRotation();
            auto notches = _logChannelsWheelRotation / event.GetWheelDelta();
            _logChannelsWheelRotation -= notches * event.GetWheelDelta();
            int x = 0;
            int y = 0;
            logChannelsWindow->GetViewStart(&x, &y);
            logChannelsWindow->Scroll(-1, y - notches * event.GetLinesPerAction());
        });
        auto own = logSpec.channelSeverities.find(channel);
        choice->SetSelection(own != logSpec.channelSeverities.end() ? levelIndex(own->second) + 1 : 0);
        // A child sits under its parent, named by the part after the dot.
        wxString name(logChannelName(channel));
        auto nameText = new wxStaticText(logChannelsWindow, wxID_ANY, parent ? name.AfterLast('.') : name);
        auto nameFlags = wxSizerFlags(0).CenterVertical();
        if (parent) {
            nameFlags.DoubleBorder(wxLEFT);
        }
        wxSizerItem *toggleCell = nullptr;
        if (logChannelParents.count(channel)) {
            auto toggle = new wxToggleButton(logChannelsWindow, wxID_ANY, "+");
            toggle->SetToolTip(wxString("Show the channels under ") + name);
            toggle->MoveBeforeInTabOrder(choice);
            auto toggleSide = choice->GetBestSize().y;
            toggle->SetMinSize(wxSize(toggleSide, toggleSide));
            toggleCell = logChannelsSizer->Add(toggle, wxSizerFlags(0).CenterVertical());
            logChannelChildren[channel].toggle = toggle;
        } else {
            toggleCell = logChannelsSizer->Add(0, 0);
        }
        auto nameCell = logChannelsSizer->Add(nameText, nameFlags);
        auto choiceCell = logChannelsSizer->Add(choice, wxSizerFlags(1).Expand());
        if (parent) {
            auto &children = logChannelChildren[*parent];
            children.cells.insert(children.cells.end(), {toggleCell, nameCell, choiceCell});
            if (own != logSpec.channelSeverities.end()) {
                children.open = true;
            }
        }
        _choiceLogChannels.emplace_back(channel, choice);
    }
    // An overlay scrollbar, as GTK and macOS draw them, sits over the rows, so
    // the rows keep clear of one. The min width also leaves room for a classic
    // scrollbar, which takes its width out of the window.
    auto scrollbarWidth = wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, logChannelsWindow);
    auto logChannelsWindowSizer = new wxBoxSizer(wxVERTICAL);
    logChannelsWindowSizer->Add(logChannelsSizer, wxSizerFlags(1).Expand().Border(wxRIGHT, scrollbarWidth));
    logChannelsWindow->SetSizer(logChannelsWindowSizer);
    // One scroll unit is one row.
    auto logChannelRowHeight = _choiceLogChannels.front().second->GetBestSize().y + logChannelsSizer->GetVGap();
    logChannelsWindow->SetScrollRate(0, logChannelRowHeight);
    // The height of four rows is arbitrary, a floor that keeps the list
    // usable when the other columns are short.
    logChannelsWindow->SetMinSize(
        wxSize(logChannelsWindowSizer->GetMinSize().x + scrollbarWidth, 4 * logChannelRowHeight));

    // Children start hidden, so the list needs no scrollbar until its parents
    // outgrow the box. A parent with a child given its own level starts open,
    // so that level shows. The min width above counts every row, so opening a
    // parent never needs more.
    auto showLogChannelChildren = [](wxToggleButton *toggle, const std::vector<wxSizerItem *> &cells) {
        for (auto cell : cells) {
            cell->Show(toggle->GetValue());
        }
        toggle->SetLabel(toggle->GetValue() ? "-" : "+");
    };
    for (auto &[parent, children] : logChannelChildren) {
        children.toggle->SetValue(children.open);
        showLogChannelChildren(children.toggle, children.cells);
        children.toggle->Bind(
            wxEVT_TOGGLEBUTTON,
            [showLogChannelChildren, logChannelsWindow, toggle = children.toggle, cells = std::move(children.cells)](wxCommandEvent &) {
                showLogChannelChildren(toggle, cells);
                logChannelsWindow->FitInside();
            });
    }

    auto labelLogBacktraces = new wxStaticText(this, wxID_ANY, "Backtraces from", wxDefaultPosition, wxDefaultSize);
    _choiceLogBacktraces = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, logSeverityChoices);
    _choiceLogBacktraces->SetSelection(levelIndex(_config.logbacktraces));

    auto loggingSizer = new wxStaticBoxSizer(wxVERTICAL, this, "Logging");
    loggingSizer->Add(labelLogSeverity, wxSizerFlags(0).Expand());
    loggingSizer->Add(_choiceLogSeverity, wxSizerFlags(0).Expand());
    loggingSizer->Add(labelLogChannels, wxSizerFlags(0).Expand());
    loggingSizer->Add(logChannelsWindow, wxSizerFlags(1).Expand());
    loggingSizer->Add(labelLogBacktraces, wxSizerFlags(0).Expand());
    loggingSizer->Add(_choiceLogBacktraces, wxSizerFlags(0).Expand());

    // END Logging

    auto topSizer = new wxBoxSizer(wxHORIZONTAL);
    topSizer->Add(graphicsSizer, wxSizerFlags(1).Expand());
    topSizer->Add(audioSizer, wxSizerFlags(1).Expand());
    topSizer->Add(loggingSizer, wxSizerFlags(1).Expand());

    auto topSizer2 = new wxBoxSizer(wxVERTICAL);
    topSizer2->SetMinSize(640, 100);
    topSizer2->Add(gameSizer, wxSizerFlags(0).Expand().Border(wxALL, 3));
    topSizer2->Add(_checkBoxDev, wxSizerFlags(0).Expand().Border(wxALL, 3));
    topSizer2->Add(_checkBoxWheelZoom, wxSizerFlags(0).Expand().Border(wxALL, 3));
    topSizer2->Add(topSizer, wxSizerFlags(0).Expand().Border(wxALL, 3));
    topSizer2->Add(new wxButton(this, WindowID::launch, "&Launch"), wxSizerFlags(0).Expand().Border(wxALL, 3));
    topSizer2->Add(new wxButton(this, WindowID::saveConfig, "Save Configuration"), wxSizerFlags(0).Expand().Border(wxALL, 3));

    SetSizerAndFit(topSizer2);

    Bind(wxEVT_BUTTON, &LauncherFrame::OnLaunch, this, WindowID::launch);
    Bind(wxEVT_BUTTON, &LauncherFrame::OnSaveConfig, this, WindowID::saveConfig);
    Bind(wxEVT_BUTTON, &LauncherFrame::OnFindWorkshop, this, WindowID::findWorkshop);
}

void LauncherFrame::LoadConfiguration() {
    options_description options;
    options.add_options()                                                 //
        ("game", value<std::string>()->default_value(_config.gameDir))    //
        ("root", value<std::vector<std::string>>())                       //
        ("dev", value<bool>()->default_value(_config.devMode))            //
        ("wheelzoom", value<bool>()->default_value(_config.wheelZoom))    //
        ("width", value<int>()->default_value(_config.width))             //
        ("height", value<int>()->default_value(_config.height))           //
        ("winscale", value<int>()->default_value(_config.winscale))       //
        ("fullscreen", value<bool>()->default_value(_config.fullscreen))  //
        ("vsync", value<bool>()->default_value(_config.vsync))            //
        ("grass", value<bool>()->default_value(_config.grass))            //
        ("pbr", value<bool>()->default_value(_config.pbr))                //
        ("ssao", value<bool>()->default_value(_config.ssao))              //
        ("ssr", value<bool>()->default_value(_config.ssr))                //
        ("fxaa", value<bool>()->default_value(_config.fxaa))              //
        ("sharpen", value<bool>()->default_value(_config.sharpen))        //
        ("fullresworld", value<bool>()->default_value(_config.fullRes))   //
        ("stretch", value<bool>()->default_value(_config.stretch))        //
        ("texquality", value<int>()->default_value(_config.texQuality))   //
        ("anisofilter", value<int>()->default_value(_config.anisofilter)) //
        ("shadowres", value<int>()->default_value(_config.shadowres))     //
        ("drawdist", value<int>()->default_value(_config.drawdist))       //
        ("musicvol", value<int>()->default_value(_config.musicvol))       //
        ("voicevol", value<int>()->default_value(_config.voicevol))       //
        ("soundvol", value<int>()->default_value(_config.soundvol))       //
        ("movievol", value<int>()->default_value(_config.movievol))       //
        ("logsev", value<std::string>()->default_value(_config.logsev))   //
        ("logbacktraces", value<std::string>()->default_value(logSeverityName(_config.logbacktraces)));

    variables_map vars;
    const auto configPath = configFilePath();
    std::error_code error;
    if (!std::filesystem::is_regular_file(configPath, error)) {
        return;
    }

    std::ifstream config(configPath);
    if (!config) {
        wxMessageBox(wxString::Format("Could not read %s.", wxString(configPath.c_str())), "Configuration error", wxOK | wxICON_ERROR, this);
        return;
    }
    store(parse_config_file(config, options, true), vars);
    notify(vars);

    _config.gameDir = vars["game"].as<std::string>();
    if (vars.count("root") > 0) {
        _config.roots = vars["root"].as<std::vector<std::string>>();
    }
    _config.devMode = vars["dev"].as<bool>();
    _config.wheelZoom = vars["wheelzoom"].as<bool>();
    _config.width = vars["width"].as<int>();
    _config.height = vars["height"].as<int>();
    _config.winscale = vars["winscale"].as<int>();
    _config.fullscreen = vars["fullscreen"].as<bool>();
    _config.vsync = vars["vsync"].as<bool>();
    _config.grass = vars["grass"].as<bool>();
    _config.pbr = vars["pbr"].as<bool>();
    _config.ssao = vars["ssao"].as<bool>();
    _config.ssr = vars["ssr"].as<bool>();
    _config.fxaa = vars["fxaa"].as<bool>();
    _config.sharpen = vars["sharpen"].as<bool>();
    _config.fullRes = vars["fullresworld"].as<bool>();
    _config.stretch = vars["stretch"].as<bool>();
    _config.texQuality = vars["texquality"].as<int>();
    _config.shadowres = vars["shadowres"].as<int>();
    _config.anisofilter = vars["anisofilter"].as<int>();
    _config.drawdist = vars["drawdist"].as<int>();
    _config.musicvol = vars["musicvol"].as<int>();
    _config.voicevol = vars["voicevol"].as<int>();
    _config.soundvol = vars["soundvol"].as<int>();
    _config.movievol = vars["movievol"].as<int>();
    _config.logsev = vars["logsev"].as<std::string>();
    // A value the engine skips shows as Error, the level the engine keeps then.
    _config.logbacktraces = logSeverityFromName(vars["logbacktraces"].as<std::string>()).value_or(LogSeverity::Error);
}

void LauncherFrame::OnLaunch(wxCommandEvent &event) {
    if (!SaveConfiguration()) {
        return;
    }

    auto enginePath = executableDirectory();
    if (!enginePath.is_absolute()) {
        wxMessageBox("Could not locate the launcher directory.", "Engine error", wxOK | wxICON_ERROR, this);
        return;
    }

#ifdef _WIN32
    enginePath /= "engine.exe";
#else
    enginePath /= "engine";
#endif

    const wxString path(enginePath.c_str());
    if (!wxFileName::IsFileExecutable(path)) {
        wxMessageBox(wxString::Format("Engine missing or not executable: %s", path), "Engine error", wxOK | wxICON_ERROR, this);
        return;
    }

    // Keep the launcher (and its AppImage mount) alive while the engine runs.
    const std::filesystem::path::value_type *argv[] = {enginePath.c_str(), nullptr};
    const long result = wxExecute(argv, wxEXEC_SYNC);
    if (result != 0) {
        auto message = result == -1 ? wxString::Format("Could not start %s.", path)
                                    : wxString::Format("%s exited with status %ld.", path, result);
        wxMessageBox(message, "Engine error", wxOK | wxICON_ERROR, this);
        return;
    }

    Close(true);
}

// wxTempFile::Commit discards close errors and removes the old file before
// renaming. Only replace the configuration once the sibling is safely closed.
static bool replaceConfiguration(const std::filesystem::path &path, std::string_view content) {
    wxLogNull suppressFileDialogs;
    wxFile file;
    const auto name = wxFileName::CreateTempFileName(path.c_str(), &file);
    if (name.empty()) {
        return false;
    }
    const std::filesystem::path temporary(static_cast<const std::filesystem::path::value_type *>(name.fn_str()));
    const bool written = file.Write(content.data(), content.size()) == content.size() && file.Flush();
    std::error_code error;
    if (file.Close() && written) {
        std::filesystem::rename(temporary, path, error);
        if (!error) {
            return true;
        }
    }
    std::filesystem::remove(temporary, error);
    return false;
}

bool LauncherFrame::SaveConfiguration() {
    static std::set<std::string> recognized {
        "game=",
        "root=",
        "dev=",
        "wheelzoom=",
        "width=",
        "height=",
        "winscale=",
        "fullscreen=",
        "vsync=",
        "grass=",
        "pbr=",
        "ssao=",
        "ssr=",
        "fxaa=",
        "sharpen=",
        "fullresworld=",
        "stretch=",
        "texquality=",
        "anisofilter=",
        "shadowres=",
        "drawdist=",
        "musicvol=",
        "voicevol=",
        "soundvol=",
        "movievol=",
        "logsev=",
        "logbacktraces=",
        // Older configurations have a logch line, dropped on save.
        "logch="};

    std::string resolution(_choiceResolution->GetStringSelection());
    std::vector<std::string> tokens;
    boost::split(tokens, resolution, boost::is_any_of("x"), boost::token_compress_on);

    int winScaleSel = _choiceWinScale->GetSelection();
    auto winScaleSelStr = _choiceWinScale->GetString(winScaleSel).Mid(0, 3);
    int winScale = atoi(winScaleSelStr.c_str());

    _config.gameDir = _textCtrlGameDir->GetValue();
    _config.roots.clear();
    for (int i = 0; i < _textCtrlRoots->GetNumberOfLines(); ++i) {
        auto root = boost::trim_copy(std::string(_textCtrlRoots->GetLineText(i)));
        if (!root.empty()) {
            _config.roots.push_back(std::move(root));
        }
    }
    _config.devMode = _checkBoxDev->IsChecked();
    _config.wheelZoom = _checkBoxWheelZoom->IsChecked();
    _config.width = stoi(tokens[0]);
    _config.height = stoi(tokens[1]);
    _config.winscale = winScale;
    _config.fullscreen = _checkBoxFullscreen->IsChecked();
    _config.vsync = _checkBoxVSync->IsChecked();
    _config.grass = _checkBoxGrass->IsChecked();
    _config.pbr = _choiceRenderer->GetStringSelection() == "PBR";
    _config.ssao = _checkBoxSSAO->IsChecked();
    _config.ssr = _checkBoxSSR->IsChecked();
    _config.fxaa = _checkBoxFXAA->IsChecked();
    _config.sharpen = _checkBoxSharpen->IsChecked();
    _config.fullRes = _checkBoxFullRes->IsChecked();
    _config.stretch = _checkBoxStretch->IsChecked();
    _config.texQuality = _choiceTextureQuality->GetSelection();
    _config.shadowres = _choiceShadowResolution->GetSelection();
    _config.anisofilter = _choiceAnisoFilter->GetSelection();
    _config.drawdist = _sliderDrawDistance->GetValue();
    _config.musicvol = _sliderVolumeMusic->GetValue();
    _config.voicevol = _sliderVolumeVoice->GetValue();
    _config.soundvol = _sliderVolumeSound->GetValue();
    _config.movievol = _sliderVolumeMovie->GetValue();
    LogSpec logSpec;
    logSpec.defaultSeverity = logSeverities().at(static_cast<size_t>(_choiceLogSeverity->GetSelection()));
    for (const auto &[channel, choice] : _choiceLogChannels) {
        if (choice->GetSelection() > 0) {
            logSpec.channelSeverities.emplace(channel, logSeverities().at(static_cast<size_t>(choice->GetSelection() - 1)));
        }
    }
    _config.logsev = formatLogSpec(logSpec);
    _config.logbacktraces = logSeverities().at(static_cast<size_t>(_choiceLogBacktraces->GetSelection()));

    std::ostringstream config;
    config << "game=" << _config.gameDir << '\n';
    for (auto &root : _config.roots) {
        config << "root=" << root << '\n';
    }
    config << "dev=" << _config.devMode << '\n';
    config << "wheelzoom=" << _config.wheelZoom << '\n';
    config << "width=" << _config.width << '\n';
    config << "height=" << _config.height << '\n';
    config << "winscale=" << _config.winscale << '\n';
    config << "fullscreen=" << _config.fullscreen << '\n';
    config << "vsync=" << _config.vsync << '\n';
    config << "grass=" << _config.grass << '\n';
    config << "pbr=" << _config.pbr << '\n';
    config << "ssao=" << _config.ssao << '\n';
    config << "ssr=" << _config.ssr << '\n';
    config << "fxaa=" << _config.fxaa << '\n';
    config << "sharpen=" << _config.sharpen << '\n';
    config << "fullresworld=" << _config.fullRes << '\n';
    config << "stretch=" << _config.stretch << '\n';
    config << "texquality=" << _config.texQuality << '\n';
    config << "shadowres=" << _config.shadowres << '\n';
    config << "anisofilter=" << _config.anisofilter << '\n';
    config << "drawdist=" << _config.drawdist << '\n';
    config << "musicvol=" << _config.musicvol << '\n';
    config << "voicevol=" << _config.voicevol << '\n';
    config << "soundvol=" << _config.soundvol << '\n';
    config << "movievol=" << _config.movievol << '\n';
    config << "logsev=" << _config.logsev << '\n';
    config << "logbacktraces=" << logSeverityName(_config.logbacktraces) << '\n';

    auto path = configFilePath();
    auto failed = [this, &path]() {
        wxMessageBox(wxString::Format("Could not save the configuration to %s.", wxString(path.c_str())), "Configuration error", wxOK | wxICON_ERROR, this);
        return false;
    };

    // Preserve settings the launcher doesn't manage. Never replace an
    // unreadable configuration or a symlink to it with a partial copy.
    std::error_code error;
    auto status = std::filesystem::symlink_status(path, error);
    if (status.type() != std::filesystem::file_type::not_found) {
        if (std::filesystem::is_symlink(status)) {
            auto target = std::filesystem::canonical(path, error);
            if (error) {
                return failed();
            }
            path = std::move(target);
        }
        if (!std::filesystem::is_regular_file(path, error) || !wxFileName::IsFileWritable(path.c_str())) {
            return failed();
        }
        std::ifstream in(path);
        for (std::string line; std::getline(in, line);) {
            if (std::none_of(recognized.begin(), recognized.end(), [&line](const auto &opt) { return boost::starts_with(line, opt); })) {
                config << line << '\n';
            }
        }
        if (in.bad() || !in.eof()) {
            return failed();
        }
    }
    if (!config || !replaceConfiguration(path, config.view())) {
        return failed();
    }
    return true;
}

void LauncherFrame::OnSaveConfig(wxCommandEvent &event) {
    SaveConfiguration();
}

void LauncherFrame::OnGameDirLeftDown(wxMouseEvent &event) {
    wxDirDialog dlg(nullptr, "Choose game directory", _textCtrlGameDir->GetValue(), wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() == wxID_OK) {
        _textCtrlGameDir->SetValue(dlg.GetPath());
    }
}

void LauncherFrame::OnFindWorkshop(wxCommandEvent &event) {
    auto items = steamWorkshopItems(std::filesystem::path(std::string(_textCtrlGameDir->GetValue())));
    if (items.empty()) {
        wxMessageBox("No Steam Workshop items were found beside the game directory.", "reone");
        return;
    }
    auto text = std::string(_textCtrlRoots->GetValue());
    for (const auto &item : items) {
        if (text.find(item.string()) != std::string::npos) {
            continue;
        }
        if (!text.empty() && text.back() != '\n') {
            text += '\n';
        }
        text += item.string();
    }
    _textCtrlRoots->SetValue(text);
}

} // namespace reone
