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

#include <functional>

#include "reone/gui/control/label.h"
#include "reone/gui/control/progressbar.h"

#include "../gui.h"

namespace reone {

namespace resource {
class TwoDA;
}

namespace game {

class LoadingScreen : public GameGUI {
public:
    LoadingScreen(Game &game, ServicesView &services) :
        GameGUI(game, services) {
        _resRef = guiResRef("loadscreen");
    }

    /**
     * The loading picture of the module named \p moduleName: the one its row
     * of the loading-screen table names, else its own load_ picture when there
     * is one, else the one the table's default row names. No module name has
     * no picture.
     */
    std::string moduleImage(const std::string &moduleName) const;
    /**
     * The music the loading screen of the module named \p moduleName plays:
     * the one its row of the loading-screen table names, else its own load_
     * track when there is one, else the one the table's default row names.
     */
    std::string musicResRef(const std::string &moduleName) const;

    /** Takes the picture away as the screen closes. */
    void clearImage();

    /** Show the picture, progress and hint the game has set for the screen, then draw it. */
    void render() override;

private:
    struct Controls {
        std::shared_ptr<gui::Label> LBL_HINT;
        std::shared_ptr<gui::Label> LBL_LOADING;
        std::shared_ptr<gui::Label> LBL_LOGO;
        std::shared_ptr<gui::ProgressBar> PB_PROGRESS;
    };

    Controls _controls;
    /** The picture stretched over the screen behind the loading screen. */
    std::shared_ptr<gui::Control> _backdrop;
    /** The loading-screen table, read when the screen is loaded. */
    std::shared_ptr<resource::TwoDA> _loadScreens;
    /** The picture, progress and hint the controls show. */
    std::string _shownImage;
    int _shownProgress {0};
    std::string _shownHint;

protected:
    void preload(gui::IGUI &gui) override;

private:
    void onGUILoaded() override;
    /**
     * Places the picture behind the screen over the whole screen, the one
     * made for the screen's height.
     */
    void placeBackdrop();
    /** Whether a picture of that name is held, as a TGA or a TPC. */
    bool hasImage(const std::string &resRef) const;
    /**
     * The \p column of the loading-screen table for the module named
     * \p moduleName: its row's, else load_<module> when \p hasOwn says the
     * module has its own, else the default row's.
     */
    std::string moduleEntry(const std::string &moduleName, const char *column,
                            const std::function<bool(const std::string &)> &hasOwn) const;

    void bindControls() {
        _controls.LBL_HINT = findControl<gui::Label>("LBL_HINT");
        _controls.LBL_LOADING = findControl<gui::Label>("LBL_LOADING");
        _controls.LBL_LOGO = findControl<gui::Label>("LBL_LOGO");
        _controls.PB_PROGRESS = findControl<gui::ProgressBar>("PB_PROGRESS");
    }
};

} // namespace game

} // namespace reone
