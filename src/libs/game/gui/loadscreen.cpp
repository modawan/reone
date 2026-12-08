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

#include "reone/game/gui/loadscreen.h"

#include "reone/game/game.h"
#include "reone/game/twodautil.h"
#include "reone/resource/2da.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"

using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

void LoadingScreen::preload(IGUI &gui) {
    GameGUI::preload(gui);
    if (_game.isTSL()) {
        gui.setResolution(800, 600);
    }
}

// The label over the bar reads Loading, or Saving while a save is written.
static constexpr int kStrRefLoading = 42493;
static constexpr int kStrRefSaving = 42528;

void LoadingScreen::onGUILoaded() {
    bindControls();

    loadBackground(BackgroundType::Load);

    _controls.LBL_HINT->setTextMessage("");
    // The bar counts the progress in hundredths, whatever maximum the layout
    // gives it.
    _controls.PB_PROGRESS->setMaxValue(100);
    // The screen shows only the picture set for the load, and none until then.
    _gui->rootControl().setBorderFill(_shownImage);
    // The bar starts empty, whatever the layout holds.
    _controls.PB_PROGRESS->setCurValue(0);
    _loadScreens = getRequiredTwoDA(_services.resource.twoDas, "loadscreens");
}

bool LoadingScreen::hasImage(const std::string &resRef) const {
    return _services.resource.resources.locate(ResourceId(resRef, ResType::Tga)) ||
           _services.resource.resources.locate(ResourceId(resRef, ResType::Tpc));
}

// The column of the loading-screen table's row named by the module; failing
// that, load_<module> when the module has its own; else the default row's. No
// module name, or a screen not yet loaded, gives nothing.
std::string LoadingScreen::moduleEntry(const std::string &moduleName, const char *column,
                                       const std::function<bool(const std::string &)> &hasOwn) const {
    static constexpr char kDefaultRow[] = "default";
    if (moduleName.empty() || !_loadScreens) {
        return "";
    }
    const int row = _loadScreens->indexByLabel(moduleName);
    if (auto named = row != -1 ? _loadScreens->getStringOpt(row, column) : std::nullopt) {
        return *named;
    }
    if (const std::string own = "load_" + moduleName; hasOwn(own)) {
        return own;
    }
    const int defaultRow = _loadScreens->indexByLabel(kDefaultRow);
    return defaultRow != -1 ? _loadScreens->getStringOpt(defaultRow, column).value_or("") : "";
}

std::string LoadingScreen::moduleImage(const std::string &moduleName) const {
    return moduleEntry(moduleName, "bmpresref", [this](const std::string &resRef) {
        return hasImage(resRef);
    });
}

std::string LoadingScreen::musicResRef(const std::string &moduleName) const {
    return moduleEntry(moduleName, "musicresref", [this](const std::string &resRef) {
        return _services.resource.audioClips.hasMp3(resRef);
    });
}

void LoadingScreen::clearImage() {
    _shownImage.clear();
    _gui->rootControl().setBorderFill(_shownImage);
}

// The controls take what the game has set as it changes.
void LoadingScreen::render() {
    if (_game.loadScreenImage() != _shownImage) {
        _shownImage = _game.loadScreenImage();
        // A picture that is not held leaves the one shown.
        if (hasImage(_shownImage)) {
            _gui->rootControl().setBorderFill(_shownImage);
        }
    }
    if (_game.loadScreenProgress() != _shownProgress) {
        _shownProgress = _game.loadScreenProgress();
        _controls.PB_PROGRESS->setCurValue(_shownProgress);
    }
    if (_game.loadScreenHint() != _shownHint) {
        _shownHint = _game.loadScreenHint();
        _controls.LBL_HINT->setTextMessage(_shownHint);
    }
    if (_game.loadScreenSaving() != _shownSaving) {
        _shownSaving = _game.loadScreenSaving();
        _controls.LBL_LOADING->setTextMessage(
            _services.resource.strings.getText(_shownSaving ? kStrRefSaving : kStrRefLoading));
    }
    GameGUI::render();
}

} // namespace game

} // namespace reone
