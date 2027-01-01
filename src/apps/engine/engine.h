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

#include <map>

#include <glm/gtc/type_precision.hpp>

#include "reone/audio/di/module.h"
#include "reone/game/di/module.h"
#include "reone/game/game.h"
#include "reone/game/positionlog.h"
#include "reone/graphics/di/module.h"
#include "reone/graphics/window.h"
#include "reone/gui/di/module.h"
#include "reone/input/event.h"
#include "reone/movie/di/module.h"
#include "reone/resource/di/module.h"
#include "reone/scene/di/module.h"
#include "reone/script/di/module.h"
#include "reone/system/di/module.h"

#include "console.h"
#include "controllerpictures.h"
#include "options.h"
#include "profiler.h"

namespace reone {

class Engine : boost::noncopyable {
public:
    Engine(Options &options) :
        _options(options) {
    }

    ~Engine() {
        deinit();
    }

    void init();
    void deinit();

    /**
     * @return exit code
     */
    int run();

private:
    struct CaptureRequest {
        std::filesystem::path path;
        int count {1};
        int index {0};
    };

    struct FrameStates {
        static constexpr int rendered = 0;
        static constexpr int updating = 1;
        static constexpr int updated = 2;
        static constexpr int rendering = 3;
    };

    Options &_options;

    std::unique_ptr<game::OptionsView> _optionsView;
    std::unique_ptr<graphics::Window> _window;

    std::unique_ptr<Clock> _clock;
    std::unique_ptr<SystemModule> _systemModule;
    std::unique_ptr<resource::ResourceModule> _resourceModule;
    std::unique_ptr<graphics::GraphicsModule> _graphicsModule;
    std::unique_ptr<audio::AudioModule> _audioModule;
    std::unique_ptr<movie::MovieModule> _movieModule;
    std::unique_ptr<scene::SceneModule> _sceneModule;
    std::unique_ptr<gui::GUIModule> _guiModule;
    std::unique_ptr<script::ScriptModule> _scriptModule;
    std::unique_ptr<game::GameModule> _gameModule;

    std::unique_ptr<game::ServicesView> _services;
    std::shared_ptr<game::PresentationPointer> _pointer;
    std::unique_ptr<game::Game> _game;
    std::unique_ptr<Profiler> _profiler;
    std::unique_ptr<Console> _console;

    std::queue<input::Event> _events;

    uint64_t _ticks {0};
    std::deque<std::string> _scriptedCommands;
    int _scriptPauseFrames {0};
    std::optional<CaptureRequest> _captureRequest;
    std::optional<game::PositionLog> _positionLog;
    bool _scriptQuitRequested {false};

    bool _showCursor {true};
    bool _relativeMouseMode {false};
    /** Whether the developer overlay holds the mouse while the game's cursor is shown as the system's. */
    bool _overlayHoldsMouse {false};
    /** The system cursors made for the developer overlay's cursors, by ImGui's cursor. */
    std::unordered_map<int, SDL_Cursor *> _overlayCursors;
    /** The mouse buttons pressed over a black bar, by bit, whose releases are not passed on. */
    uint32_t _barPresses {0};
    /** The controllers attached, opened as they come. */
    std::map<SDL_JoystickID, SDL_Gamepad *> _gamepads;
    /** The controller in the player's hands, the one last pressed; none while none is attached. */
    std::optional<SDL_JoystickID> _gamepadInUse;
    /** The pictures of the buttons of the controller in use. */
    std::unique_ptr<ControllerPictures> _controllerPictures;
    /** The controller that rumbles, the one in the player's hands. */
    std::optional<SDL_JoystickID> _gamepadRumbling;
    /** The motor strengths last sent to it, low and high frequency. */
    glm::u16vec2 _rumbleSent {0};
    /** When the motor strengths were last sent, in milliseconds. */
    uint64_t _rumbleSentAt {0};
    bool _inLoadFrame {false};
    bool _quitDuringLoad {false};
    bool _exitQueryAfterLoad {false};

    void processEvents(bool &quit);
    bool showLoadFrame();
    void initAutomationCommands();
    void processScriptedCommands(bool &quit);
    void captureIfRequested(bool &quit);
    void capturePositionsIfRequested();
    void captureFrame(const std::filesystem::path &path);
    std::filesystem::path numberedCapturePath(const CaptureRequest &request) const;

    void showCursor(bool show);
    void updateSystemCursor();
    void setRelativeMouseMode(bool relative);
    void rumbleGamepad(const glm::vec2 &strength);
    /** Shows and names the buttons of \p gamepad, one of those attached. */
    void useGamepad(SDL_JoystickID gamepad);

    std::optional<input::Event> eventFromSDLEvent(const SDL_Event &sdlEvent) const;
    glm::ivec2 screenFromWindow(float x, float y) const;
    glm::vec2 windowFromScreen(int x, int y) const;
    glm::vec2 windowUnitsPerScreenUnit(const glm::vec4 &area) const;
    glm::vec4 screenAreaInWindow() const;
    bool isOverScreen(float x, float y) const;
};

} // namespace reone
