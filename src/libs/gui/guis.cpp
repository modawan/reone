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

#include "reone/gui/guis.h"

#include <algorithm>

#include "reone/resource/provider/gffs.h"
#include "reone/system/logutil.h"

using namespace reone::resource;

namespace reone {

namespace gui {

std::shared_ptr<IGUI> GUIs::doGet(std::string resRef, std::function<void(IGUI &)> preload) {
    auto gff = _resourceSvc.gffs.get(resRef, ResType::Gui);
    if (!gff) {
        return nullptr;
    }
    auto gui = std::make_shared<GUI>(_graphicsOpt, _sceneGraphs, _graphicsSvc, _resourceSvc, _clock, _tooltip);
    gui->setFillRules(_fillRules);
    gui->setSmallFonts(_smallFonts);
    gui->setButtonPictures(_buttonPictures);
    if (preload) {
        preload(*gui);
    }
    const auto *layout = _controllerLayoutFor ? _controllerLayoutFor(resRef) : nullptr;
    if (layout && _controllerLayoutsShown && !layout->resRef.empty()) {
        if (auto controllerGff = _resourceSvc.gffs.get(layout->resRef, ResType::Gui)) {
            debug(LogChannel::GUI, "Loading GUI: %s for a controller: %s", resRef, layout->resRef);
            gui->loadForController(*controllerGff, *gff, *layout);
            return gui;
        }
    }
    debug(LogChannel::GUI, "Loading GUI: %s", resRef);
    gui->load(*gff);
    if (layout) {
        gui->mindController(*layout, _controllerLayoutsShown && layout->resRef.empty());
    }
    return gui;
}

void GUIs::forEachGUI(const std::function<void(IGUI &)> &fn) {
    for (auto &[resRef, gui] : _guis) {
        if (gui) {
            fn(*gui);
        }
    }
    forgetGoneGUIs();
    for (auto &loaded : _loaded) {
        if (auto gui = loaded.lock()) {
            fn(*gui);
        }
    }
}

void GUIs::forgetGoneGUIs() {
    _loaded.erase(std::remove_if(_loaded.begin(), _loaded.end(), [](const auto &gui) { return gui.expired(); }),
                  _loaded.end());
}

} // namespace gui

} // namespace reone
