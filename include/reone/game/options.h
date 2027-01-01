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

#include "reone/audio/options.h"
#include "reone/system/types.h"
#include "reone/graphics/options.h"
#include "menupresentation.h"

namespace reone {

namespace game {

/** When the screens take the layouts made for a controller, and the texts name its buttons. */
enum class ControllerScreens {
    Never = 0,
    /** While the player uses a controller, until the mouse or the keyboard is used. */
    InUse = 1,
    Always = 2
};

struct GameOptions {
    std::filesystem::path path;
    /** Further TSL content folders, each laid out like the game folder; a later one wins. */
    std::vector<std::filesystem::path> contentRoots;
    bool developer {false};
    bool neo {false};
    /** The mouse wheel moves the follow camera in and out. */
    bool wheelZoom {false};
    FeedbackOptions feedback;
    /** How strongly controllers rumble, from 0, for not at all, to 100. */
    int rumble {100};
    ControllerScreens controllerScreens {ControllerScreens::InUse};
    int clientDifficulty {1}; /**< Easy=0, Normal=1, Difficult=2, Default=3 */
    /** The graphics page's brightness, from 0 to kMaxBrightness; the renderer's gamma follows it. */
    int brightness {kDefaultBrightness};
    /** TSL's Force Speed option: an asked-for speed blur is drawn. */
    bool forceSpeed {true};
    /**
     * How many completed loads a model or texture nothing uses is kept
     * through without being asked for; 0 keeps everything.
     */
    int resourceWindow {4};
    MenuPresentation menuPresentation;
    AutoPauseOptions autoPause;
    /** How the mouse turns the camera. */
    MouseOptions mouse;
    /** The other switches of the Gameplay panel. */
    GameplayOptions gameplay;
    /** The movies the main menu's movie list offers beyond those it always shows. */
    MoviesShown moviesShown;
    /** The planet groups of the main menu's music list that are open, one bit each (TSL). */
    int unlockedPlanetSongs {0};
    /**
     * TSL: the completion record the end scripts leave in GBL_GAME_COMPLETE (1
     * the light side finished, 2 the dark side, 3 and above both, or the light
     * side again), which every new game is told.
     */
    int gameCompleted {0};
    KeybindOptions keybinds;
    /** The keys bound on the keyboard configuration page. */
    KeymappingOptions keymapping;
    /** A controller's buttons bound there, by number from 1 for South; 0 for none. */
    KeymappingOptions controllerMapping;
    std::filesystem::path configurationPath; // Empty for embedded/test hosts.

    KeybindOptions &activeKeybinds() {
        return keybinds;
    }
};

struct OptionsView {
    GameOptions &game;
    graphics::GraphicsOptions &graphics;
    audio::AudioOptions &audio;

    OptionsView(
        GameOptions &game,
        graphics::GraphicsOptions &graphics,
        audio::AudioOptions &audio) :
        game(game),
        graphics(graphics),
        audio(audio) {
    }
};

} // namespace game

} // namespace reone
