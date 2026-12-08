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

#include <algorithm>
#include <cmath>

#include "reone/game/game.h"
#include "reone/game/twodautil.h"
#include "reone/resource/2da.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"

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

/** The tag of the picture behind the loading screen. */
static constexpr char kBackdropTag[] = "LBL_LOADBACKDROP";

/** A picture behind the loading screen: its name and the screen size it is made for. */
struct Backdrop {
    std::string resRef;
    glm::ivec2 size;
};

/**
 * The picture behind the loading screen on a screen \p screenHeight high:
 * the one made for the largest of the screen sizes it names that is no
 * higher.
 */
static Backdrop backdropFor(int screenHeight) {
    const glm::ivec2 size {screenHeight >= 1200   ? glm::ivec2(1600, 1200)
                           : screenHeight >= 1024 ? glm::ivec2(1280, 1024)
                           : screenHeight >= 960  ? glm::ivec2(1280, 960)
                           : screenHeight >= 768  ? glm::ivec2(1024, 768)
                                                  : glm::ivec2(800, 600)};
    return {std::to_string(size.x) + "x" + std::to_string(size.y) + "load", size};
}

void LoadingScreen::onGUILoaded() {
    bindControls();

    // Behind the screen is black fill, and over it the screen's picture.
    _gui->setBackground(_presentation.textures.get("blackfill", graphics::TextureUsage::MainTex));
    _backdrop = std::shared_ptr<Control>(_gui->newControl(ControlType::Label, kBackdropTag));
    _backdrop->setBorderFillStyle(Control::Border::FillStyle::Stretch);
    placeBackdrop();
    _gui->setBackdrop(_backdrop);
    _gui->rootControl().setOnLayoutRefreshed([this]() { placeBackdrop(); });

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

// The picture keeps its shape and the panel's scale on a screen of any shape:
// it is as large as fits the screen, centred, so its slot for the module's
// picture stays behind the panel, and the black fill shows round it. With no
// picture held, as in TSL, which has none, the black fill shows alone.
void LoadingScreen::placeBackdrop() {
    const Backdrop backdrop {backdropFor(_graphicsOptions.height)};
    const float fit {std::min(static_cast<float>(_graphicsOptions.width) / static_cast<float>(backdrop.size.x),
                              static_cast<float>(_graphicsOptions.height) / static_cast<float>(backdrop.size.y))};
    const int width {static_cast<int>(std::ceil(static_cast<float>(backdrop.size.x) * fit))};
    const int height {static_cast<int>(std::ceil(static_cast<float>(backdrop.size.y) * fit))};
    _backdrop->setExtent({(_graphicsOptions.width - width) / 2, (_graphicsOptions.height - height) / 2, width, height});
    _backdrop->setBorderFill(hasImage(backdrop.resRef) ? backdrop.resRef : std::string());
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
    GameGUI::render();
}

} // namespace game

} // namespace reone
