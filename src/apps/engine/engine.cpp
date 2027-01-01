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

#include "engine.h"

#include "controllernames.h"

#include "SDL3/SDL.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"

#include "reone/game/object/area.h"
#include "reone/game/object/module.h"
#include "reone/graphics/format/tgawriter.h"
#include "reone/graphics/window.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/gameprobe.h"
#include "reone/system/framerate.h"
#include "reone/system/profilezone.h"
#include "reone/system/stream/fileoutput.h"
#include "reone/system/stringutil.h"
#include "reone/system/unicodeutil.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <span>

#include <glm/common.hpp>

using namespace reone::audio;
using namespace reone::game;
using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::movie;
using namespace reone::resource;
using namespace reone::scene;
using namespace reone::script;

namespace reone {

static const std::string kMainThreadName {"main"};

/**
 * How far, in the window's units, the pointer may move between the clicks
 * of a double click: a few pixels, as on the desktop. SDL's own reach is
 * meant for touch screens and spans neighbouring rows and icons.
 */
static constexpr char kDoubleClickRadius[] = "2";

static constexpr int kProfilerInputTimeIndex = 0;
static constexpr int kProfilerUpdateTimeIndex = 1;
static constexpr int kProfilerRenderGraphicsTimeIndex = 2;
static constexpr int kProfilerRenderAudioTimeIndex = 3;

static void imguiInit(bool systemCursor) {
    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Enable Keyboard Controls
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;  // Enable Gamepad Controls
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    // With the game's cursor shown as the system's, the engine alone shows,
    // hides and picks the system cursor.
    if (systemCursor) {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    }
    ImGui::GetStyle().FontScaleMain = 1.5f;
}

static void imguiInitWindow(Window &w) {
    ImGui_ImplSDL3_InitForOpenGL(w.sdlWindow(), w.sdlContext());
    ImGui_ImplOpenGL3_Init();
}

static bool imguiHandle(SDL_Event &ev) {
    ImGuiIO &io = ImGui::GetIO();
    ImGui_ImplSDL3_ProcessEvent(&ev);
    return io.WantCaptureMouse || io.WantCaptureKeyboard;
}

static void imguiNewFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    if (!ImGui::GetIO().WantCaptureMouse) {
        // Switch to software cursor when it leaves ImGui windows.
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    }
}

static void imguiRender() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

static void imguiShutdown() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
}

void Engine::init() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        throw std::runtime_error("SDL_Init failed: " + std::string(SDL_GetError()));
    }
    // Closing the window asks the game before anything quits.
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, kDoubleClickRadius);

    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        warn("Gamepad support unavailable: " + std::string(SDL_GetError()));
    }

    if (_options.graphics.headless) {
        _options.graphics.winScale = 100;
        _options.audio.muted = true;
        _options.audio.stepped = true;
    }
    _window = std::make_unique<Window>(_options.graphics);
    _window->init();

    imguiInit(_options.graphics.systemCursor);
    imguiInitWindow(*_window);

    _optionsView = _options.toView();
    GameProbe probe {_options.game.path};
    auto gameId = probe.probe();

    _clock = std::make_unique<Clock>();
    _clock->init();

    _systemModule = std::make_unique<SystemModule>(*_clock, _options.workers);
    _graphicsModule = std::make_unique<GraphicsModule>(_options.graphics);
    _audioModule = std::make_unique<AudioModule>(_options.audio);
    _movieModule = std::make_unique<MovieModule>();
    _scriptModule = std::make_unique<ScriptModule>();
    OdysseyResourceRoots roots;
    roots.k2OverrideRoots = _options.game.contentRoots;
    _resourceModule = std::make_unique<ResourceModule>(
        gameId,
        _options.game.path,
        _options.graphics,
        _options.audio,
        *_graphicsModule,
        *_audioModule,
        std::move(roots),
        _systemModule.get());
    _sceneModule = std::make_unique<SceneModule>(
        _options.graphics,
        *_resourceModule,
        *_graphicsModule,
        *_audioModule);
    _guiModule = std::make_unique<GUIModule>(
        _options.graphics,
        *_sceneModule,
        *_graphicsModule,
        *_resourceModule);
    _gameModule = std::make_unique<GameModule>(
        gameId,
        *_optionsView,
        *_resourceModule,
        *_graphicsModule,
        *_audioModule,
        *_sceneModule,
        *_scriptModule);
    _systemModule->init();
    debug(LogChannel::Global, "Background workers: %d", _systemModule->services().jobs.stats().workers);
    _graphicsModule->init();
    _audioModule->init();
    _movieModule->init();
    _scriptModule->init();
    _resourceModule->init();
    _sceneModule->init();
    _guiModule->init();
    _gameModule->init();
    // The screen covers the window's pixels, which a high-density display
    // has more of than the window has units.
    _graphicsModule->context().setScreenPixelSize(_window->pixelSize());

    _services = std::make_unique<ServicesView>(
        _gameModule->services(),
        _movieModule->services(),
        _audioModule->services(),
        _graphicsModule->services(),
        _sceneModule->services(),
        _guiModule->services(),
        _scriptModule->services(),
        _resourceModule->services(),
        _systemModule->services());

    _controllerPictures = std::make_unique<ControllerPictures>();
    _services->gui.guis.setButtonPictures(*_controllerPictures);

    _profiler = std::make_unique<Profiler>(
        _options.graphics,
        _services->graphics,
        _services->resource,
        _services->system);
    _profiler->init();
    _profiler->reserveThread(
        kMainThreadName,
        {glm::vec3 {0.0f, 1.0f, 1.0f},
         glm::vec3 {0.0f, 1.0f, 0.0f},
         glm::vec3 {1.0f, 0.0f, 0.0f},
         glm::vec3 {1.0f, 1.0f, 0.0f}});

    _console = std::make_unique<Console>(
        _options.graphics,
        _services->graphics,
        _services->resource);
    _console->init();
    initAutomationCommands();

    _pointer = std::make_shared<PresentationPointer>(_services->resource.cursors);
    _game = std::make_unique<Game>(
        gameId,
        _options.game.path,
        *_optionsView,
        *_services,
        *_console,
        _pointer);
    _game->setLoadFramePump([this]() { return showLoadFrame(); });
    _game->init();
}

// A frame while the game is in the middle of a load or a save. The game's world
// is not updated and nothing typed or clicked reaches it: what arrives waits in
// the queue for the frame after it.
bool Engine::showLoadFrame() {
    bool quit = false;
    _inLoadFrame = true;
    processEvents(quit);
    _inLoadFrame = false;
    if (quit) {
        _quitDuringLoad = true;
        return false;
    }
    _services->graphics.context.clearColorDepth();
    _game->renderLoadFrame();
    // The loading screen shows no pointer, as the system's cursor either. The
    // frame after the load shows it again.
    if (_options.graphics.systemCursor) {
        showCursor(false);
    }
    _window->swapNow();
    R_PROFILE_FRAME_MARK();
    _services->audio.mixer.render();
    return true;
}

void Engine::deinit() {
    // Before anything a background job may be using goes.
    if (_systemModule) {
        _systemModule->stopJobs();
    }
    _console.reset();
    _profiler.reset();
    _game.reset();
    _pointer.reset();
    for (auto &cursor : _overlayCursors) {
        SDL_DestroyCursor(cursor.second);
    }
    _overlayCursors.clear();
    for (auto &gamepad : _gamepads) {
        SDL_CloseGamepad(gamepad.second);
    }
    _gamepads.clear();
    _services.reset();

    _gameModule.reset();
    _guiModule.reset();
    _sceneModule.reset();
    _resourceModule.reset();
    _scriptModule.reset();
    _movieModule.reset();
    _audioModule.reset();
    _graphicsModule.reset();
    _systemModule.reset();
    _clock.reset();

    _optionsView.reset();
    // Its pictures go before the window whose graphics context holds them.
    _controllerPictures.reset();
    _window.reset();

    SDL_Quit();
}

int Engine::run() {
    auto &clock = _services->system.clock;
    // Sampled in microseconds every frame below, so the baseline has to be
    // microseconds too. Seeding it from millis() made the first frame time
    // come out as very nearly the whole clock epoch - the counter runs from
    // system boot, so it was routinely days.
    _ticks = clock.micros();

    // Startup is a frame of its own.
    R_PROFILE_FRAME_MARK();
    bool quit = false;
    while (!quit) {
        // Debug and trace lines wait in the log's buffer; flushing each frame
        // means a crash loses at most the ones from the frame it happens in.
        Logger::instance.flush();
        processEvents(quit);
        if (quit || _quitDuringLoad) {
            break;
        }
        if (_exitQueryAfterLoad && !_game->isTransitionPending()) {
            _exitQueryAfterLoad = false;
            _game->queryExit();
        }
        // Sounds wait while the window has lost focus.
        const bool unfocused = !_options.graphics.headless && !_window->isInFocus();
        if (!_options.graphics.headless) {
            _services->audio.mixer.setFocusLost(unfocused);
        }
        // Time spent without focus is not charged to the next frame. A
        // transition under way goes on to its end, as a load asked for at
        // once does, and holds the world meanwhile.
        if (unfocused && !_game->isTransitionPending()) {
            rumbleGamepad(glm::vec2 {0.0f});
            std::this_thread::sleep_for(std::chrono::milliseconds {100});
            _ticks = clock.micros();
            continue;
        }
        processScriptedCommands(quit);
        if (quit) {
            break;
        }
        _profiler->measure(kMainThreadName, kProfilerInputTimeIndex, [this, &quit]() {
            R_PROFILE_ZONE("input");
            // A handler can start a load. Once the application has quit
            // during one, what is left in the queue reaches nothing: the game
            // it was meant for has been given up.
            // What is typed or clicked while a transition waits for its
            // destination waits too, as it does through a load's frames.
            while (!_events.empty() && !_quitDuringLoad && !_game->isTransitionPending()) {
                auto event = _events.front();
                _events.pop();
                if (_profiler->handle(event)) {
                    continue;
                }
                if (_console->handle(event)) {
                    continue;
                }
                if (_game->handle(event)) {
                    if (_game->isQuitRequested()) {
                        quit = true;
                        break;
                    }
                    continue;
                }
            }
        });
        if (quit || _quitDuringLoad) {
            break;
        }
        uint64_t ticks = clock.micros();
        const bool discontinuity = _game->consumeTimingDiscontinuity();
        if (discontinuity) {
            // A synchronous load or save blocked somewhere in the last frame
            // or in this one's input. Rebase onto now so that interval is not
            // charged to the world as elapsed gameplay time: this frame opens
            // a new epoch and starts at zero.
            _ticks = ticks;
        }
        auto frameTime = (ticks - _ticks) / 10e5f;
        _ticks = ticks;
        // A headless frame lasts a fixed tick, except the one that opens a new
        // epoch, which starts at zero there too.
        if (_options.graphics.headless) {
            frameTime = discontinuity ? 0.0f : kReferenceFrameTime;
        }
        _profiler->measure(kMainThreadName, kProfilerUpdateTimeIndex, [this, &frameTime]() {
            R_PROFILE_ZONE("update");
            imguiNewFrame();
            _game->update(frameTime);
            capturePositionsIfRequested();
            // The system translates keys into text only while the console, a
            // text box or the developer overlay takes typing.
            _window->setTextInputActive(_console->isOpen() || _game->wantsTextInput() ||
                                        ImGui::GetIO().WantTextInput);
            // The pointer shown as the system's cursor is made for the
            // window's units per screen unit and its pixel density, and
            // leaves the system cursor to the developer overlay while the
            // overlay holds the mouse. The system cursor is shown once the
            // frame has decided what it shows.
            const glm::ivec2 windowSize = _window->size();
            const glm::ivec2 pixelSize = _window->pixelSize();
            _pointer->setWindowScale(
                windowUnitsPerScreenUnit(screenAreaInWindow()),
                windowSize.x > 0 && pixelSize.x > 0 ? pixelSize.x / static_cast<float>(windowSize.x) : 1.0f);
            _overlayHoldsMouse = _options.graphics.systemCursor && ImGui::GetIO().WantCaptureMouse;
            _pointer->setOverlayHoldsMouse(_overlayHoldsMouse);
            if (!_options.graphics.systemCursor) {
                showCursor(_game->cursorType() == CursorType::None);
            }
            bool relmouse = _game->relativeMouseMode();
            setRelativeMouseMode(relmouse);
            // The cursor is moved once the mouse is free to go there.
            if (auto warp = _game->consumePointerWarp()) {
                const glm::vec2 position = windowFromScreen(warp->x, warp->y);
                _window->warpMouse(position.x, position.y);
            }
            rumbleGamepad(_game->rumbleStrength());
            _profiler->update(frameTime);
        });
        _profiler->measure(kMainThreadName, kProfilerRenderGraphicsTimeIndex, [this, &quit]() {
            R_PROFILE_ZONE("graphics");
            _services->graphics.statistic.reset();
            if (_options.graphics.pbr) {
                _services->graphics.pbrTextures.refresh();
            }
            _services->graphics.context.clearColorDepth();
            // Asked before the frame is drawn: a picture that cannot be drawn
            // ends the transition.
            const bool transitionFrame = _game->isTransitionPending();
            _game->render();
            _profiler->render();
            _console->render();
            imguiRender();
            R_PROFILE_PLOT("draw calls", _services->graphics.statistic.numDrawCalls());
            R_PROFILE_PLOT("particles", _services->graphics.statistic.numParticles());
            if (_options.graphics.systemCursor) {
                // A frame that waits for a load shows no pointer, as the
                // load's own frames show none.
                if (_game->isTransitionPending()) {
                    showCursor(false);
                } else {
                    updateSystemCursor();
                }
            }
            // A capture waits for the first frame after the transition.
            if (!transitionFrame) {
                captureIfRequested(quit);
            }
            _window->swap();
            _game->framePresented();
        });
        R_PROFILE_FRAME_MARK();
        _profiler->measure(kMainThreadName, kProfilerRenderAudioTimeIndex, [this, frameTime]() {
            R_PROFILE_ZONE("audio");
            _audioModule->context().advance(frameTime);
            _services->audio.mixer.render();
        });
    }

    imguiShutdown();
    return 0;
}

void Engine::initAutomationCommands() {
    _console->registerCommand("pause", "pause command-file execution for a number of rendered frames", [this](const auto &args) {
        auto frames = args.template get<int>(1);
        if (!frames || *frames < 1) {
            throw std::invalid_argument("usage: pause <frames>, where frames is positive");
        }
        _scriptPauseFrames = *frames;
    });
    _console->registerCommand("capture", "capture one or more rendered frames", [this](const auto &args) {
        auto path = args[1];
        auto count = args.template get<int>(2).value_or(1);
        if (!path || count < 1) {
            throw std::invalid_argument("usage: capture <path> [frames], where frames is positive");
        }
        _captureRequest = CaptureRequest {std::filesystem::path(std::string(*path)), count, 0};
    });
    _console->registerCommand("capturepositions", "write where everything in the area stands after each frame from now on", [this](const auto &args) {
        auto path = args[1];
        if (!path) {
            throw std::invalid_argument("usage: capturepositions <path>");
        }
        _positionLog.emplace(std::filesystem::path(std::string(*path)));
    });
    _console->registerCommand("quit", "end the engine run", [this](const auto &) {
        _scriptQuitRequested = true;
    });

    if (_options.commandsFile.empty()) {
        return;
    }
    std::ifstream file(_options.commandsFile);
    if (!file.good()) {
        throw std::runtime_error("Failed to open commands file: " + _options.commandsFile);
    }
    for (std::string line; std::getline(file, line);) {
        std::string_view command = string_strip(line);
        if (!command.empty()) {
            _scriptedCommands.emplace_back(command);
        }
    }
}

void Engine::processScriptedCommands(bool &quit) {
    if (_scriptQuitRequested) {
        quit = true;
        return;
    }
    // A command file waits for a transition as what is typed does, and a
    // pause does not count the frames it holds: how many there are depends on
    // how long the destination takes.
    if (_game->isTransitionPending()) {
        return;
    }
    if (_captureRequest) {
        return;
    }
    if (_scriptPauseFrames > 0) {
        --_scriptPauseFrames;
        if (_scriptPauseFrames > 0) {
            return;
        }
    }

    while (!_scriptedCommands.empty()) {
        std::string command(std::move(_scriptedCommands.front()));
        _scriptedCommands.pop_front();
        _console->execute(command);

        if (_scriptQuitRequested) {
            quit = true;
            return;
        }
        if (_captureRequest) {
            return;
        }
        if (_scriptPauseFrames > 0) {
            return;
        }
    }
}

void Engine::captureIfRequested(bool &quit) {
    if (_captureRequest) {
        captureFrame(numberedCapturePath(*_captureRequest));
        ++_captureRequest->index;
        if (_captureRequest->index >= _captureRequest->count) {
            _captureRequest.reset();
        }
    }
}

void Engine::capturePositionsIfRequested() {
    // As for a pause, the frames a transition holds are not counted.
    if (!_positionLog || _game->isTransitionPending()) {
        return;
    }
    const auto module = _game->module();
    const auto area = module ? module->area() : nullptr;
    _positionLog->writeFrame(area ? std::span(area->objects()) : std::span<const std::shared_ptr<game::Object>>(),
                             _services->scene.graphs.get(game::kSceneMain));
}

void Engine::captureFrame(const std::filesystem::path &path) {
    // The window's pixels, more than its size on a high-density display.
    const glm::ivec4 &viewport = _services->graphics.context.viewport();
    auto screenshot = _services->graphics.context.captureScreen(viewport[2], viewport[3]);
    auto stream = FileOutputStream(path);
    TgaWriter(screenshot).save(stream);
    info("Wrote screenshot: " + path.string());
}

std::filesystem::path Engine::numberedCapturePath(const CaptureRequest &request) const {
    if (request.count == 1) {
        return request.path;
    }
    std::ostringstream suffix;
    suffix << '-' << std::setfill('0') << std::setw(4) << (request.index + 1);
    return request.path.parent_path() /
           (request.path.stem().string() + suffix.str() + request.path.extension().string());
}

void Engine::processEvents(bool &quit) {
    std::queue<input::Event> unhandled;
    SDL_Event sdlEvent;
    while (SDL_PollEvent(&sdlEvent)) {
        // Quitting the application, as a signal or the system asks, quits at
        // once; closing the window asks the game first.
        if (sdlEvent.type == SDL_EVENT_QUIT) {
            quit = true;
            break;
        }
        if (_options.graphics.headless) {
            if (_window->isAssociatedWith(sdlEvent) && _window->handle(sdlEvent) && _window->isCloseRequested()) {
                quit = true;
                break;
            }
            continue;
        }
        // A controller is opened as it is attached, which those attached at
        // the start are too, and closed as it is detached.
        if (sdlEvent.type == SDL_EVENT_GAMEPAD_ADDED && _gamepads.count(sdlEvent.gdevice.which) == 0) {
            if (auto gamepad = SDL_OpenGamepad(sdlEvent.gdevice.which)) {
                _gamepads.emplace(sdlEvent.gdevice.which, gamepad);
                if (_gamepads.size() == 1) {
                    useGamepad(sdlEvent.gdevice.which);
                }
                _game->setControllerConnected(true);
            }
        } else if (sdlEvent.type == SDL_EVENT_GAMEPAD_REMOVED) {
            auto gamepad = _gamepads.find(sdlEvent.gdevice.which);
            if (gamepad != _gamepads.end()) {
                SDL_CloseGamepad(gamepad->second);
                _gamepads.erase(gamepad);
                if (_gamepads.empty()) {
                    _gamepadInUse.reset();
                    _game->setControllerButtonNames({});
                } else if (_gamepadInUse == sdlEvent.gdevice.which) {
                    useGamepad(_gamepads.begin()->first);
                }
                _game->setControllerConnected(!_gamepads.empty());
            }
            // One that goes away leaves its buttons up and its sticks at rest.
            for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button) {
                unhandled.push(input::Event::newGamepadButtonUp(input::GamepadButtonEvent {
                    sdlEvent.gdevice.which, false, static_cast<input::GamepadButton>(button)}));
            }
            for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; ++axis) {
                unhandled.push(input::Event::newGamepadAxisMotion(input::GamepadAxisMotionEvent {
                    sdlEvent.gdevice.which, 0, static_cast<input::GamepadAxis>(axis)}));
            }
        }
        // The buttons shown are those of the controller in the player's hands.
        if (sdlEvent.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && _gamepads.count(sdlEvent.gbutton.which) > 0) {
            useGamepad(sdlEvent.gbutton.which);
        }
        if (sdlEvent.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && _window->isAssociatedWith(sdlEvent)) {
            // Asked once the load is done: the question needs a game to pause.
            if (_inLoadFrame || _game->isTransitionPending()) {
                _exitQueryAfterLoad = true;
            } else {
                _game->queryExit();
            }
            continue;
        }
        // The window's own events reach it whatever the developer overlay
        // holds, and so does a stick's every move and a controller's button let
        // go, so that none is left tilted or held; any other event the overlay
        // takes goes no further.
        const bool windowEvent = sdlEvent.type >= SDL_EVENT_WINDOW_FIRST && sdlEvent.type <= SDL_EVENT_WINDOW_LAST;
        const bool gamepadLetGo = sdlEvent.type == SDL_EVENT_GAMEPAD_AXIS_MOTION || sdlEvent.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
        if (imguiHandle(sdlEvent) && !windowEvent && !gamepadLetGo) {
            continue;
        }
        if (!_window->isAssociatedWith(sdlEvent)) {
            continue;
        }
        // While the window is out of focus the world waits, as it does while
        // the window is dragged or resized on a system that holds the event
        // loop until it is let go; such a drag leaves the window moved or
        // resized. None of that time is charged to the world: the frame clock
        // starts again from the moment the window is back.
        if (sdlEvent.type == SDL_EVENT_WINDOW_FOCUS_GAINED || sdlEvent.type == SDL_EVENT_WINDOW_MOVED ||
            sdlEvent.type == SDL_EVENT_WINDOW_RESIZED) {
            _ticks = _services->system.clock.micros();
        }
        // Moving to a display of another density, or in or out of
        // fullscreen, changes the window's pixels.
        if (sdlEvent.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            _services->graphics.context.setScreenPixelSize({sdlEvent.window.data1, sdlEvent.window.data2});
        }
        if (_window->handle(sdlEvent)) {
            if (_window->isCloseRequested()) {
                quit = true;
                break;
            }
            continue;
        }
        // Text arrives one character at a time.
        if (sdlEvent.type == SDL_EVENT_TEXT_INPUT) {
            for (uint32_t codePoint : codePointsFromUTF8(sdlEvent.text.text)) {
                unhandled.push(input::Event::newTextInput(input::TextInputEvent {codePoint}));
            }
            continue;
        }
        // A press over a black bar presses nothing, and its release releases
        // nothing. A relative mouse's position is not the pointer shown, so
        // then every press counts.
        if (sdlEvent.type == SDL_EVENT_MOUSE_BUTTON_DOWN || sdlEvent.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            const uint32_t bit = sdlEvent.button.button < 32 ? 1u << sdlEvent.button.button : 0u;
            if (sdlEvent.button.down && !_relativeMouseMode && !isOverScreen(sdlEvent.button.x, sdlEvent.button.y)) {
                _barPresses |= bit;
                continue;
            }
            if (!sdlEvent.button.down && (_barPresses & bit) != 0) {
                _barPresses &= ~bit;
                continue;
            }
        }
        auto event = eventFromSDLEvent(sdlEvent);
        if (!event) {
            continue;
        }
        if (_profiler->handle(*event)) {
            continue;
        }
        unhandled.push(*event);
        // While nothing takes typing the system translates no text, but a key
        // pressed still gives the character it types, so that the console
        // character opens the console.
        if (event->type == input::EventType::KeyDown && !event->key.repeat && event->key.character != 0 &&
            !_window->isTextInputActive()) {
            unhandled.push(input::Event::newTextInput(input::TextInputEvent {event->key.character}));
        }
    }
    while (!unhandled.empty()) {
        _events.push(std::move(unhandled.front()));
        unhandled.pop();
    }
}

// The system cursor that stands for the developer overlay's cursor.
static SDL_SystemCursor overlaySystemCursor(ImGuiMouseCursor cursor) {
    switch (cursor) {
    case ImGuiMouseCursor_TextInput:
        return SDL_SYSTEM_CURSOR_TEXT;
    case ImGuiMouseCursor_ResizeAll:
        return SDL_SYSTEM_CURSOR_MOVE;
    case ImGuiMouseCursor_ResizeNS:
        return SDL_SYSTEM_CURSOR_NS_RESIZE;
    case ImGuiMouseCursor_ResizeEW:
        return SDL_SYSTEM_CURSOR_EW_RESIZE;
    case ImGuiMouseCursor_ResizeNESW:
        return SDL_SYSTEM_CURSOR_NESW_RESIZE;
    case ImGuiMouseCursor_ResizeNWSE:
        return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
    case ImGuiMouseCursor_Hand:
        return SDL_SYSTEM_CURSOR_POINTER;
    case ImGuiMouseCursor_Wait:
        return SDL_SYSTEM_CURSOR_WAIT;
    case ImGuiMouseCursor_Progress:
        return SDL_SYSTEM_CURSOR_PROGRESS;
    case ImGuiMouseCursor_NotAllowed:
        return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
    default:
        return SDL_SYSTEM_CURSOR_DEFAULT;
    }
}

// With the game's cursor shown as the system's, the system cursor shows the
// pointer, the system's default image for a pointer of no type, or, while
// the developer overlay holds the mouse, the overlay's cursor; else it is
// hidden.
void Engine::updateSystemCursor() {
    if (!_overlayHoldsMouse) {
        showCursor(_game->cursorType() == CursorType::None || _pointer->showsSystemCursor());
        return;
    }
    const ImGuiMouseCursor wanted = ImGui::GetMouseCursor();
    if (wanted == ImGuiMouseCursor_None) {
        showCursor(false);
        return;
    }
    auto &cursor = _overlayCursors[wanted];
    if (!cursor) {
        cursor = SDL_CreateSystemCursor(overlaySystemCursor(wanted));
    }
    if (cursor && SDL_GetCursor() != cursor) {
        SDL_SetCursor(cursor);
    }
    showCursor(true);
}

void Engine::showCursor(bool show) {
    if (_showCursor == show) {
        return;
    }
    if (show) {
        SDL_ShowCursor();
    } else {
        SDL_HideCursor();
    }
    _showCursor = show;
}

void Engine::setRelativeMouseMode(bool relative) {
    if (_relativeMouseMode == relative) {
        return;
    }
    _window->setRelativeMouseMode(relative);
    _relativeMouseMode = relative;
}

void Engine::useGamepad(SDL_JoystickID gamepad) {
    if (_gamepadInUse == gamepad) {
        return;
    }
    _gamepadInUse = gamepad;
    _controllerPictures->setGamepad(gamepad);
    _game->setControllerButtonNames(controllerButtonNames(*_gamepads.at(gamepad)));
}

// The motors take a strength for a quarter of a second, and a strength is sent
// again a tenth of a second after the last, so they stop soon after it is no
// longer given. A strength that has not changed and stills them is not sent
// again.
static constexpr uint32_t kRumbleMilliseconds = 250;
static constexpr uint64_t kRumbleResendMilliseconds = 100;

// The low frequency motor of the controller in the player's hands rumbles with
// the left strength and its high frequency one with the right. One put down for
// another, for the mouse or for the keyboard stops at once.
void Engine::rumbleGamepad(const glm::vec2 &strength) {
    const auto held = _game->isControllerInUse() ? _gamepadInUse : std::nullopt;
    if (_gamepadRumbling != held) {
        const auto last = _gamepadRumbling ? _gamepads.find(*_gamepadRumbling) : _gamepads.end();
        if (last != _gamepads.end()) {
            SDL_RumbleGamepad(last->second, 0, 0, 0);
        }
        _gamepadRumbling = held;
        _rumbleSent = glm::u16vec2 {0};
    }
    if (!held) {
        return;
    }
    const glm::u16vec2 motors {glm::round(strength * 65535.0f)};
    const uint64_t now = SDL_GetTicks();
    const bool still = motors == glm::u16vec2 {0};
    if (motors == _rumbleSent && (still || now - _rumbleSentAt < kRumbleResendMilliseconds)) {
        return;
    }
    SDL_RumbleGamepad(_gamepads.at(*held), motors.x, motors.y, still ? 0 : kRumbleMilliseconds);
    _rumbleSent = motors;
    _rumbleSentAt = now;
}

// The character a key types with the modifiers \p mod, or 0 for none.
// Command and Control make shortcuts, and so does Alt, unless it changes the
// key's character, as Option does. AltGr arrives as Mode, as Control and Alt
// together, or as right Alt alone where the system drops the Control it
// sends; the keymap holds its characters for Mode.
static uint32_t typedCharacter(SDL_Scancode scancode, SDL_Keymod mod) {
    if ((mod & SDL_KMOD_GUI) != 0) {
        return 0;
    }
    const bool control = (mod & SDL_KMOD_CTRL) != 0;
    const SDL_Keymod alt = mod & SDL_KMOD_ALT;
    SDL_Keycode typed = SDLK_UNKNOWN;
    if (alt == 0) {
        if (!control) {
            typed = SDL_GetKeyFromScancode(scancode, mod, false);
        }
    } else {
        const auto others = static_cast<SDL_Keymod>(mod & ~(SDL_KMOD_CTRL | SDL_KMOD_ALT));
        const SDL_Keycode plain = SDL_GetKeyFromScancode(scancode, others, false);
        if (control || alt == SDL_KMOD_RALT) {
            typed = SDL_GetKeyFromScancode(scancode, static_cast<SDL_Keymod>(others | SDL_KMOD_MODE), false);
        }
        if ((typed == SDLK_UNKNOWN || typed == plain) && !control) {
            typed = SDL_GetKeyFromScancode(scancode, static_cast<SDL_Keymod>(others | alt), false);
        }
        if (typed == plain) {
            typed = SDLK_UNKNOWN;
        }
    }
    const bool isCharacter = typed >= 0x20 && typed != 0x7f && (typed & SDLK_SCANCODE_MASK) == 0;
    return isCharacter ? static_cast<uint32_t>(typed) : 0;
}

// The mouse is reported in the window's coordinates. The screen lies in
// the window where its viewport lies in the window's pixels: the whole
// window when stretched, between black bars otherwise. A position over a
// bar is taken to the screen's nearest edge.
glm::ivec2 Engine::screenFromWindow(float x, float y) const {
    const glm::vec4 area = screenAreaInWindow();
    const auto &graphics = _options.graphics;
    const float screenX = area.z > 0.0f ? (x - area.x) * graphics.width / area.z : x;
    const float screenY = area.w > 0.0f ? (y - area.y) * graphics.height / area.w : y;
    return {
        std::clamp(static_cast<int>(std::floor(screenX)), 0, std::max(0, graphics.width - 1)),
        std::clamp(static_cast<int>(std::floor(screenY)), 0, std::max(0, graphics.height - 1))};
}

// The middle of the screen's unit at x, y, in the window's coordinates.
glm::vec2 Engine::windowFromScreen(int x, int y) const {
    const glm::vec4 area = screenAreaInWindow();
    const glm::vec2 scale = windowUnitsPerScreenUnit(area);
    const auto &graphics = _options.graphics;
    return {
        area.x + (graphics.width > 0 ? (x + 0.5f) * scale.x : static_cast<float>(x)),
        area.y + (graphics.height > 0 ? (y + 0.5f) * scale.y : static_cast<float>(y))};
}

// The window's units across one of the screen's, across and down, where the
// screen lies at \p area in the window; one where the screen has no size.
glm::vec2 Engine::windowUnitsPerScreenUnit(const glm::vec4 &area) const {
    const auto &graphics = _options.graphics;
    return {
        graphics.width > 0 ? area.z / graphics.width : 1.0f,
        graphics.height > 0 ? area.w / graphics.height : 1.0f};
}

// The screen's place in the window's coordinates, from the window's top
// left: left, top, width and height.
glm::vec4 Engine::screenAreaInWindow() const {
    const glm::ivec2 windowSize = _window->size();
    const glm::ivec2 pixelSize = _window->pixelSize();
    if (pixelSize.x <= 0 || pixelSize.y <= 0) {
        return {0.0f, 0.0f, static_cast<float>(windowSize.x), static_cast<float>(windowSize.y)};
    }
    const glm::ivec4 &viewport = _services->graphics.context.viewport();
    const glm::vec2 scale {
        windowSize.x / static_cast<float>(pixelSize.x),
        windowSize.y / static_cast<float>(pixelSize.y)};
    const int top = pixelSize.y - (viewport.y + viewport.w);
    return {viewport.x * scale.x, top * scale.y, viewport.z * scale.x, viewport.w * scale.y};
}

// Whether the window's point x, y lies on the screen rather than a black bar.
bool Engine::isOverScreen(float x, float y) const {
    const glm::vec4 area = screenAreaInWindow();
    return x >= area.x && x < area.x + area.z && y >= area.y && y < area.y + area.w;
}

// SDL counts every click of a quick run. Of those, every second click is a
// double click, and the one after it starts the next pair: 1, 2, 1, 2...
static uint8_t pairedClicks(uint8_t clicks) {
    return 2 - clicks % 2;
}

std::optional<input::Event> Engine::eventFromSDLEvent(const SDL_Event &sdlEvent) const {
    switch (sdlEvent.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        return input::Event::newGamepadButtonDown(input::GamepadButtonEvent {
            sdlEvent.gbutton.which,
            sdlEvent.gbutton.down,
            static_cast<input::GamepadButton>(sdlEvent.gbutton.button)});
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return input::Event::newGamepadButtonUp(input::GamepadButtonEvent {
            sdlEvent.gbutton.which,
            sdlEvent.gbutton.down,
            static_cast<input::GamepadButton>(sdlEvent.gbutton.button)});
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return input::Event::newGamepadAxisMotion(input::GamepadAxisMotionEvent {
            sdlEvent.gaxis.which,
            sdlEvent.gaxis.value,
            static_cast<input::GamepadAxis>(sdlEvent.gaxis.axis)});
    case SDL_EVENT_KEY_DOWN:
        return input::Event::newKeyDown(input::KeyEvent {
            sdlEvent.key.down,
            static_cast<input::KeyCode>(sdlEvent.key.key),
            sdlEvent.key.mod,
            sdlEvent.key.repeat,
            typedCharacter(sdlEvent.key.scancode, sdlEvent.key.mod)});
    case SDL_EVENT_KEY_UP:
        return input::Event::newKeyUp(input::KeyEvent {
            sdlEvent.key.down,
            static_cast<input::KeyCode>(sdlEvent.key.key),
            sdlEvent.key.mod,
            sdlEvent.key.repeat});
    case SDL_EVENT_MOUSE_MOTION: {
        const glm::ivec2 position = screenFromWindow(sdlEvent.motion.x, sdlEvent.motion.y);
        return input::Event::newMouseMotion(input::MouseMotionEvent {
            position.x,
            position.y,
            sdlEvent.motion.xrel,
            sdlEvent.motion.yrel});
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        const glm::ivec2 position = screenFromWindow(sdlEvent.button.x, sdlEvent.button.y);
        return input::Event::newMouseButtonDown(input::MouseButtonEvent {
            static_cast<input::MouseButton>(sdlEvent.button.button),
            sdlEvent.button.down,
            pairedClicks(sdlEvent.button.clicks),
            position.x,
            position.y});
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        const glm::ivec2 position = screenFromWindow(sdlEvent.button.x, sdlEvent.button.y);
        return input::Event::newMouseButtonUp(input::MouseButtonEvent {
            static_cast<input::MouseButton>(sdlEvent.button.button),
            sdlEvent.button.down,
            pairedClicks(sdlEvent.button.clicks),
            position.x,
            position.y});
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        return input::Event::newMouseWheel(input::MouseWheelEvent {
            sdlEvent.wheel.x,
            sdlEvent.wheel.y,
            static_cast<input::MouseWheelDirection>(sdlEvent.wheel.direction)});
    default:
        return std::nullopt;
    }
    }
}

} // namespace reone
