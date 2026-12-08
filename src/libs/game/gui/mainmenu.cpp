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

#include "reone/game/gui/mainmenu.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include <boost/format.hpp>

#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/savedgame.h"
#include "reone/game/types.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/model.h"
#include "reone/gui/guis.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/resource/2da.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/movies.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/model.h"
#include "reone/scene/types.h"
#include "reone/system/framerate.h"
#include "reone/system/logutil.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

// The 3D view's model loops this animation from this many seconds in.
static constexpr char kViewAnimation[] = "default";
static constexpr float kViewAnimationStart = 1.0f;

// The buttons answer once the menu has been drawn and a twelfth of a second
// has passed since: five frames at the reference frame rate.
static constexpr float kClickDelay = 5.0f * kReferenceFrameTime;

static constexpr int kK1SaveSpaceStrRef = 47992;
static constexpr int kTSLSaveSpaceStrRef = 48737;
// The free blocks the menu asks for: for the saved games, and once the
// autosave folder exists.
static constexpr uint64_t kSaveSpaceBlocks = 4802;
static constexpr uint64_t kSaveSpaceBlocksWithAutoSave = 3202;

// KotOR's movie list opens with a row that runs the credits, to their music.
static constexpr char kCreditsRow[] = "credits";
static constexpr char kCreditsMusic[] = "credits";
static constexpr int kCreditsStrRef = 47918;

// Each movie's row is this high in both games, and each song's in TSL.
static constexpr int kMovieRowHeight = 56;
static constexpr int kSongRowHeight = 36;

// A click on Next is not answered again for a second; a stopped song fades
// out over half a second.
static constexpr float kNextSongHold = 1.0f;
static constexpr float kSongFadeTime = 0.5f;

MainMenu::MainMenu(Game &game, ServicesView &services) :
    GameGUI(game, services) {

    if (_game.isTSL()) {
        _resRef = "mainmenu8x6_p";
        _musicResRef = "mus_sion";
    } else {
        _resRef = "mainmenu";
        _musicResRef = "mus_theme_cult";
    }
}

void MainMenu::onGUILoaded() {
    // The menu fills the screen at the size its layout's panel has. KotOR's
    // is 640 by 480 in some installs and 800 by 600 in others.
    const auto &panel = _gui->rootControl().authoredExtent();
    if (panel.width > 0 && panel.height > 0) {
        _gui->setResolution(panel.width, panel.height);
        _gui->refreshLayout();
    }
    // Black shows wherever the 3D view has nothing to draw.
    _gui->setBackground(_presentation.textures.get("blackfill", TextureUsage::MainTex));

    bindControls();

    if (_controls.LBL_3DVIEW) {
        placeView();
        _controls.LBL_3DVIEW->setOnLayoutRefreshed([this]() { placeView(); });
    }

    _controls.LB_MODULES->setVisible(false);
    _controls.LBL_NEWCONTENT->setVisible(false);
    _controls.LBL_BW->setVisible(false);
    _controls.LBL_LUCAS->setVisible(false);

    // TSL's arrow keys stop on a hidden button but pass over a disabled one,
    // so a button out of use is both. The warp button is for developers.
    for (const auto &button : {_controls.BTN_MOREGAMES, _controls.BTN_TSLRCM,
                               _game.options().game.developer ? nullptr : _controls.BTN_WARP}) {
        if (button) {
            button->setVisible(false);
            button->setDisabled(true);
        }
    }

    _controls.BTN_NEWGAME->setOnClick([this]() {
        if (!acceptsClicks()) {
            return;
        }
        _game.startCharacterGeneration();
    });
    _controls.BTN_LOADGAME->setOnClick([this]() {
        if (!acceptsClicks()) {
            return;
        }
        _game.openSaveLoad(SaveLoadMode::LoadFromMainMenu);
    });
    _controls.BTN_OPTIONS->setOnClick([this]() {
        if (!acceptsClicks()) {
            return;
        }
        _game.openMainMenuOptions();
    });
    _controls.BTN_MOVIES->setOnClick([this]() {
        if (!acceptsClicks()) {
            return;
        }
        openMovies();
    });
    loadMoviesPage();
    if (_game.isTSL()) {
        // TSL's music list answers before the menu's first frames are drawn.
        _controls.BTN_MUSIC->setOnClick([this]() {
            openMusic();
        });
        loadMusicPage();
    }
    _controls.BTN_EXIT->setOnClick([this]() {
        if (!acceptsClicks()) {
            return;
        }
        _game.quit();
    });
    _controls.BTN_WARP->setOnClick([this]() {
        if (!acceptsClicks()) {
            return;
        }
        startModuleSelection();
    });
    _controls.LB_MODULES->setOnItemClick([this](const std::string &item) {
        onModuleSelected(item);
    });

    configureButtons();
    // Every button takes the keyboard as the pointer comes onto it.
    followKeyboard(*_gui, {});
}

// New Game holds the keyboard as the menu opens.
void MainMenu::open() {
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_controls.BTN_NEWGAME);
    _drawn = false;
    _sinceDrawn.reset();
    refreshScene();
    _saveSpaceCheckDue = true;
}

// The button holding the keyboard is hilighted again, as the menu never
// lost it; the hover waits for the pointer's next move.
void MainMenu::hoverOnOpening(glm::ivec2 pointer) {
    _restingPointer = pointer;
    if (auto active = _gui->activeControl()) {
        auto &control = active->get();
        _gui->clearActiveControl();
        _gui->selectActiveControl(control);
    }
}

bool MainMenu::acceptsClicks() const {
    return _sinceDrawn && *_sinceDrawn >= kClickDelay;
}

// When short of room the menu says by how much, in millions of bytes, and OK
// quits the game. The room is measured where the saves go, whether or not
// their folder exists yet; less is asked for once the autosave folder is
// there. The check stays due while the message is not answered, so one
// another box took the place of comes back.
void MainMenu::checkSaveSpace() {
    _saveSpaceCheckDue = false;
    std::error_code error;
    const bool autoSaveExists = std::filesystem::is_directory(_game.autoSaveDirectory(), error);
    const uint64_t required = autoSaveExists ? kSaveSpaceBlocksWithAutoSave : kSaveSpaceBlocks;
    // Space that cannot be measured is not warned of.
    const auto freeSpace = savedGamesFreeSpace(_game.gamePath());
    if (!freeSpace) {
        return;
    }
    const uint64_t available = *freeSpace / kSaveSpaceBlockSize;
    if (available >= required) {
        return;
    }
    const auto text = _game.getInterfaceText(
        _game.isTSL() ? kTSLSaveSpaceStrRef : kK1SaveSpaceStrRef,
        {{0, saveSpaceShortfall(required, available)}});
    _saveSpaceCheckDue = true;
    _game.showMessagePopup(text, "", [this]() {
        _saveSpaceCheckDue = false;
        _game.quit();
    });
}

void MainMenu::configureButtons() {
    setButtonColors(*_controls.BTN_EXIT);
    setButtonColors(*_controls.BTN_LOADGAME);
    setButtonColors(*_controls.BTN_MOVIES);
    setButtonColors(*_controls.BTN_NEWGAME);
    setButtonColors(*_controls.BTN_OPTIONS);

    if (_game.isTSL()) {
        setButtonColors(*_controls.BTN_MUSIC);
    }
}

// KotOR shows a button's text in its blue; TSL's buttons keep the colours
// their layout gives them, as do KotOR's hilights.
void MainMenu::setButtonColors(Control &control) {
    if (!_game.isTSL()) {
        control.setTextColor(kK1ColorBlue);
    }
}

static AnimationProperties viewAnimationProperties() {
    auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
    properties.startTime = kViewAnimationStart;
    return properties;
}

// The logo and the buttons keep the layout's shape, so the view sees wider by
// as much as the screen reaches past the layout, and the scene stays in its
// place behind them.
void MainMenu::placeView() {
    auto &view = *_controls.LBL_3DVIEW;
    const float layoutHeight = view.authoredExtent().height * _gui->scale();
    if (layoutHeight <= 0.0f || _graphicsOptions.width <= 0 || _graphicsOptions.height <= 0) {
        return;
    }
    const glm::ivec2 &offset = _gui->controlOffset();
    view.setExtent({-offset.x, -offset.y, _graphicsOptions.width, _graphicsOptions.height});
    const float layoutSlope = std::tan(0.5f * glm::radians(kGUIViewAngle));
    _viewAngle = glm::degrees(2.0f * std::atan(layoutSlope * _graphicsOptions.height / layoutHeight));
    fitViewCamera(view, _viewAngle);
}

// A menu scene sees through the view's angle, in the GUI room, and opens with
// its particles already running.
SceneInitializer MainMenu::newViewInitializer(ISceneGraph &sceneGraph) const {
    const Control::Extent &extent = _controls.LBL_3DVIEW->extent();
    SceneInitializer initializer {sceneGraph};
    initializer
        .aspect(extent.width / static_cast<float>(extent.height))
        .depth(kGUIViewClipNear, kGUIViewClipFar)
        .perspective(glm::radians(_viewAngle))
        .room(newGUIRoom(sceneGraph, _services.resource.models))
        .prewarmEmitters();
    return initializer;
}

// The view is built alike in both games: the GUI room, the menu model looping its
// default animation, and the camera at the model's camerahook, seeing the
// view's angle. TSL picks its model from the remembered menu presentation
// and may stand the remembered Sith Lord in it; KotOR always shows mainmenu.
void MainMenu::refreshScene() {
    if (!_controls.LBL_3DVIEW) {
        return;
    }

    if (_controls.LB_MODULES && _controls.LB_MODULES->isVisible()) {
        showMenu(true);
    }

    // clear() drops roots but keeps the node arena. Replace only this scene so
    // repeated returns also release obsolete emitters, cameras and listeners.
    _leader.reset();
    _services.scene.graphs.reset(kSceneMainMenu);
    auto &sceneGraph = _services.scene.graphs.get(kSceneMainMenu);
    const auto &state = _game.options().game.menuPresentation;
    auto model = _services.resource.models.get(state.modelResRef(_game.isTSL()));
    if (!model) {
        return;
    }
    auto environment = sceneGraph.newModel(model, ModelUsage::GUI);
    if (!environment) {
        return;
    }
    newViewInitializer(sceneGraph)
        .modelSupplier([environment](ISceneGraph &) { return environment; })
        .invoke();
    // mainmenu03 also has a character-local camerahook, so the root's own
    // child of that name comes first. A model without one leaves the camera
    // where the scene put it.
    if (auto camera = sceneGraph.camera()) {
        ModelNodeSceneNode *hook {nullptr};
        for (const auto &child : model->rootNode()->children()) {
            if (child->name() == "camerahook") {
                hook = environment->getNodeByNumber(child->number());
                break;
            }
        }
        if (!hook) {
            hook = environment->getNodeByName("camerahook");
        }
        if (hook) {
            hook->addChild(camera->get());
        }
    }
    environment->playAnimation(kViewAnimation, nullptr, viewAnimationProperties());
    _controls.LBL_3DVIEW->setSceneName(kSceneMainMenu);

    if (_game.isTSL() && MenuPresentation::validateSelector(state.selector) == MenuPresentation::kSithLordSelector &&
        state.leader) {
        try {
            _leader = _game.newPresentationCreature(kSceneMainMenu);
            _leader->setPresentation(*state.leader);
            auto placement = environment->getNodeByName("cutscenedummy");
            _leader->setPosition(placement ? glm::vec3(placement->absoluteTransform()[3]) : glm::vec3(0.0f, -1.0f, 0.0f));
            // The authored menu actor faces -Y, toward the camera.
            _leader->setFacing(glm::pi<float>());
            _leader->loadAppearance();
            auto node = std::static_pointer_cast<ModelSceneNode>(_leader->sceneNode());
            if (node) {
                // Resolve through the supermodel and propagate to the head,
                // without any runtime action or AI state.
                const bool evil = static_cast<bool>(node->model().getAnimation("evil"));
                if (!evil) {
                    warn("Main menu leader model has no evil animation");
                }
                node->playAnimation(evil ? "evil" : "pause1", nullptr,
                                    AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
                sceneGraph.addRoot(node);
            } else {
                _leader.reset();
            }
        } catch (const std::exception &ex) {
            _leader.reset();
            warn(std::string("Could not build main menu leader: ") + ex.what());
        }
    }
}

// The developer's module list holds the keyboard on its first row as it
// opens.
void MainMenu::startModuleSelection() {
    loadModuleNames();
    showMenu(false);
    _gui->clearActiveControl();
    _gui->setActiveControl(*_controls.LB_MODULES);
}

// Leaving the module list brings the menu back, with New Game holding the
// keyboard.
void MainMenu::closeModuleSelection() {
    showMenu(true);
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_controls.BTN_NEWGAME);
}

// The developer's module list stands in place of the menu's buttons, logo
// and view; the warp button shows only in developer mode.
void MainMenu::showMenu(bool shown) {
    _controls.LB_MODULES->setVisible(!shown);
    for (auto &control : {_controls.BTN_EXIT, _controls.BTN_LOADGAME, _controls.BTN_MOVIES, _controls.BTN_NEWGAME,
                          _controls.BTN_OPTIONS}) {
        control->setVisible(shown);
    }
    _controls.BTN_WARP->setVisible(shown && _game.options().game.developer);
    _controls.LBL_3DVIEW->setVisible(shown);
    _controls.LBL_GAMELOGO->setVisible(shown);
    if (_game.isTSL()) {
        _controls.BTN_MUSIC->setVisible(shown);
    } else {
        _controls.LBL_MENUBG->setVisible(shown);
    }
}

void MainMenu::loadModuleNames() {
    _controls.LB_MODULES->clearItems();
    for (auto &module : _game.moduleNames()) {
        ListBox::Item item;
        item.tag = module;
        item.text = module;
        _controls.LB_MODULES->addItem(std::move(item));
    }
}

// Picking a module sets its loading-screen music.
void MainMenu::onModuleSelected(const std::string &name) {
    _game.setLoadMusicForModule(name);
    _game.loadModule(name);
}

bool MainMenu::handle(const input::Event &event) {
    // A box that closes puts the pointer back where it was, which is told a
    // frame later as a move to where the pointer already rests.
    if (event.type == input::EventType::MouseMotion) {
        if (_restingPointer == glm::ivec2(event.motion.x, event.motion.y)) {
            return true;
        }
        _restingPointer.reset();
    }
    if (!_page) {
        // Escape leaves the developer's module list.
        if (event.type == input::EventType::KeyDown && !event.key.repeat &&
            event.key.code == input::KeyCode::Escape && _controls.LB_MODULES && _controls.LB_MODULES->isVisible()) {
            closeModuleSelection();
            return true;
        }
        return GameGUI::handle(event);
    }
    // An open page takes every input; Escape, not repeated, closes it with a
    // click, as Back does.
    if (event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape) {
        if (!event.key.repeat) {
            playClickSound();
            closePage();
        }
        return true;
    }
    _page->handle(event);
    return true;
}

void MainMenu::onClick(const std::string &control) {
    static constexpr std::array<std::string_view, 4> kSilentMusicButtons {"BTN_PLAY", "BTN_LOOP", "BTN_STOP", "BTN_NEXT"};
    if (_page && _page == _musicGUI.get() &&
        std::find(kSilentMusicButtons.begin(), kSilentMusicButtons.end(), control) != kSilentMusicButtons.end()) {
        return;
    }
    GameGUI::onClick(control);
}

void MainMenu::update(float dt) {
    GameGUI::update(dt);
    // A message the menu came up with, such as a load that failed, goes first:
    // a second one would take its place.
    if (_saveSpaceCheckDue && !_game.isMessageBoxUp()) {
        checkSaveSpace();
    }
    // The frame that first drew the menu may have been long, loading it, so
    // the count begins after it.
    if (!_sinceDrawn) {
        if (_drawn) {
            _sinceDrawn = 0.0f;
        }
    } else if (*_sinceDrawn < kClickDelay) {
        *_sinceDrawn += dt;
    }
    if (_fadingSong) {
        _fadeTime += dt;
        if (_fadeTime < kSongFadeTime) {
            _fadingSong->setGainScale(1.0f - _fadeTime / kSongFadeTime);
        } else {
            _fadingSong->stop();
            _fadingSong.reset();
        }
    }
    if (!_page) {
        return;
    }
    _page->update(dt);
    if (_page != _musicGUI.get()) {
        return;
    }
    _nextHold = std::max(0.0f, _nextHold - dt);
    // A song that ends gives way to the next unless it loops.
    if (_playing && !_looping && !_song->isPlaying()) {
        playNextSong();
    }
}

void MainMenu::render() {
    GameGUI::render();
    if (_page) {
        _page->render();
    }
    _drawn = true;
}

std::shared_ptr<IGUI> MainMenu::loadPage(const std::string &name) {
    // The pages are laid out as the other screens of their game.
    auto gui = _services.gui.guis.get(guiResRef(name), [this](IGUI &gui) { GameGUI::preload(gui); });
    if (!gui) {
        throw ResourceNotFoundException("GUI not found: " + guiResRef(name));
    }
    return gui;
}

// The menu's music fades out as a page opens, as it does for a new game, and
// starts again when the page closes.
void MainMenu::openPage(IGUI &page) {
    _game.fadeOutMenuMusic();
    _page = &page;
}

void MainMenu::closePage() {
    // The page gives up a held press first: the volume slider reports its
    // value as it is released.
    _page->clearSelection();
    if (_page == _musicGUI.get()) {
        for (auto *song : {&_song, &_fadingSong}) {
            if (*song) {
                (*song)->stop();
                song->reset();
            }
        }
        _playing = false;
        // The player's volume was for the player alone.
        _services.audio.mixer.setVolume(AudioType::Music, _optionsMusicVolume);
    }
    _page = nullptr;
    _game.playMusic(_musicResRef);
}

void MainMenu::loadMoviesPage() {
    _moviesGUI = loadPage("titlemovie");
    auto find = [this](const std::string &tag) { return _moviesGUI->findControl(tag); };
    auto &controls = _movieControls;
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.LB_MOVIES = std::static_pointer_cast<ListBox>(find("LB_MOVIES"));
    if (_game.isTSL()) {
        controls.LBL_BAR1 = std::static_pointer_cast<Label>(find("LBL_BAR1"));
        controls.LBL_BAR2 = std::static_pointer_cast<Label>(find("LBL_BAR2"));
        controls.LBL_UNLOCKED_VALUE = std::static_pointer_cast<Label>(find("LBL_UNLOCKED_VALUE"));
        fillK2SectionStrip(controls.LBL_BAR1, controls.LBL_BAR2);
    }
    // A movie's row is framed in KotOR's blue and lit yellow, or in TSL's
    // green, lit in its highlight colour and written in its text colour; the
    // light pulses, its fill too in TSL.
    auto &proto = controls.LB_MOVIES->protoItem();
    if (_game.isTSL()) {
        proto.setBorderColor(kTSLColorNewGreen);
        proto.setHilightColor(kTSLColorNewHighlight);
        proto.setTextColor(kTSLColorNewText);
    } else {
        proto.setBorderColor(kK1ColorBlue);
        proto.setHilightColor(kK1ColorYellow);
    }
    proto.setHilightPulsing(true, _game.isTSL());
    controls.LB_MOVIES->setItemAuthoredHeight(kMovieRowHeight);

    controls.LB_MOVIES->setOnItemClick([this](const std::string &name) {
        if (!_game.isTSL() && name == kCreditsRow) {
            _game.startCreditSequence(false, kCreditsMusic);
        } else {
            _game.playVideo(name);
        }
    });
    controls.BTN_BACK->setOnClick([this]() {
        closePage();
    });
    // The page's rows and Back sound as the menu's buttons do. Back never
    // takes the keyboard from the list.
    controls.BTN_BACK->setTakesKeyboardOnHover(false);
    _moviesGUI->setEventListener(*this);
}

// The list offers each movie of the game that the movie table names, and that
// the table always shows or the player has seen, in the table's order and
// otherwise by name. A row without a name in the table is captioned with the
// movie's own. TSL counts the movies offered against every movie the game
// has.
void MainMenu::openMovies() {
    auto &list = *_movieControls.LB_MOVIES;
    list.clearItems();
    // The list holds the keyboard from the start, with no row selected:
    // Up or Down selects the first.
    _moviesGUI->setActiveControl(list);

    auto table = _services.resource.twoDas.get("movies");
    const auto &shown = _game.options().game.moviesShown;
    std::vector<std::pair<int, ListBox::Item>> rows;
    for (const auto &name : _services.resource.movies.names()) {
        const int row = table->indexByLabel(name);
        if (row < 0) {
            continue;
        }
        if (table->getInt(row, "alwaysshow") != 1 && shown.count(name) == 0) {
            continue;
        }
        const int strRef = table->getInt(row, "strrefname");
        ListBox::Item item;
        item.tag = name;
        item.text = strRef != 0 ? _services.resource.strings.getText(strRef) : name;
        rows.emplace_back(table->getInt(row, "order"), std::move(item));
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a.first < b.first;
    });

    if (!_game.isTSL()) {
        ListBox::Item credits;
        credits.tag = kCreditsRow;
        credits.text = _services.resource.strings.getText(kCreditsStrRef);
        list.addItem(std::move(credits));
    } else {
        _movieControls.LBL_UNLOCKED_VALUE->setTextMessage(
            str(boost::format("%d / %d") % rows.size() % _services.resource.movies.names().size()));
    }
    for (auto &[order, item] : rows) {
        list.addItem(std::move(item));
    }
    openPage(*_moviesGUI);
}

void MainMenu::loadMusicPage() {
    _musicGUI = loadPage("titlemusic");
    auto find = [this](const std::string &tag) { return _musicGUI->findControl(tag); };
    auto &controls = _musicControls;
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_LOOP = std::static_pointer_cast<Button>(find("BTN_LOOP"));
    controls.BTN_NEXT = std::static_pointer_cast<Button>(find("BTN_NEXT"));
    controls.BTN_PLAY = std::static_pointer_cast<Button>(find("BTN_PLAY"));
    controls.BTN_STOP = std::static_pointer_cast<Button>(find("BTN_STOP"));
    controls.LBL_BAR1 = std::static_pointer_cast<Label>(find("LBL_BAR1"));
    controls.LBL_BAR2 = std::static_pointer_cast<Label>(find("LBL_BAR2"));
    controls.LBL_TRACKNAME = std::static_pointer_cast<Label>(find("LBL_TRACKNAME"));
    controls.LBL_TRACKNUM = std::static_pointer_cast<Label>(find("LBL_TRACKNUM"));
    controls.LB_MUSIC = std::static_pointer_cast<ListBox>(find("LB_MUSIC"));
    controls.SLI_VOLUME = std::static_pointer_cast<Slider>(find("SLI_VOLUME"));
    fillK2SectionStrip(controls.LBL_BAR1, controls.LBL_BAR2);
    // A press on a song chooses it, and it stays chosen as the pointer moves
    // on; a double click, or Return, plays it, as Play does. Each song's row
    // is a song row high.
    controls.LB_MUSIC->setSelectionMode(ListBox::SelectionMode::OnClick);
    controls.LB_MUSIC->setItemAuthoredHeight(kSongRowHeight);
    controls.LB_MUSIC->setOnItemDoubleClick([this](const std::string &) {
        playChosenSong();
    });
    // The row the player presses, or moves to by key, is the chosen song.
    controls.LB_MUSIC->setOnSelectedItemChanged([this](int row) {
        if (row >= 0) {
            chooseSong(row);
        }
    });

    controls.BTN_PLAY->setOnClick([this]() {
        playChosenSong();
    });
    controls.BTN_LOOP->setOnClick([this]() {
        setLooping(!_looping);
    });
    controls.BTN_STOP->setOnClick([this]() {
        if (_playing) {
            stopSong();
        }
    });
    controls.BTN_NEXT->setOnClick([this]() {
        if (_nextHold > 0.0f) {
            return;
        }
        _nextHold = kNextSongHold;
        playNextSong();
    });
    controls.BTN_BACK->setOnClick([this]() {
        closePage();
    });
    // The volume applies at once, to the songs played here only: closing the
    // page gives the options' music volume back.
    controls.SLI_VOLUME->setOnValueChanged([this](int volume) {
        _services.audio.mixer.setVolume(AudioType::Music, volume);
    });
    // The volume's thumb pulses while the pointer or the keyboard is on it.
    controls.SLI_VOLUME->setOnSelectionChanged([slider = controls.SLI_VOLUME.get()](bool selected) {
        slider->setThumbPulsing(selected);
    });
    // The page's buttons sound as the pointer reaches them, and a song as it
    // is chosen; a song played by a double click, and Back, click. Play, Loop,
    // Stop and Next make no click. The buttons never take the keyboard from
    // the list.
    for (const auto &button : {controls.BTN_PLAY, controls.BTN_LOOP, controls.BTN_STOP, controls.BTN_NEXT, controls.BTN_BACK}) {
        button->setTakesKeyboardOnHover(false);
    }
    _musicGUI->setEventListener(*this);
}

// The list offers every song of the music table whose planet is open; the
// first group is always open.
void MainMenu::openMusic() {
    auto &list = *_musicControls.LB_MUSIC;
    list.clearItems();
    _songs.clear();
    // The list holds the keyboard from the start, with no song chosen: Up or
    // Down chooses the first.
    _musicGUI->setActiveControl(list);

    auto table = _services.resource.twoDas.get("musictable");
    const int open = _game.options().game.unlockedPlanetSongs | 1;
    for (int row = 0; row < table->getRowCount(); ++row) {
        const int planet = table->getInt(row, "unlockplanet");
        if (planet < 0 || planet > 10 || !(open & (1 << planet))) {
            continue;
        }
        Song song {table->getString(row, "filename"),
                   _services.resource.strings.getText(table->getInt(row, "strrefname"))};
        ListBox::Item item;
        item.text = song.name;
        list.addItem(std::move(item));
        _songs.push_back(std::move(song));
    }

    _chosenSong = -1;
    _playing = false;
    _nextHold = 0.0f;
    setLooping(false);
    _musicControls.LBL_TRACKNAME->setTextMessage("");
    _musicControls.LBL_TRACKNUM->setTextMessage("");
    _optionsMusicVolume = _game.options().audio.musicVolume;
    _musicControls.SLI_VOLUME->setValue(_optionsMusicVolume);
    // The page opens with no song chosen. Until one is, the pointer coming
    // back to the list from the volume does not give it the keyboard, which
    // would choose the first song.
    list.clearSelection();
    list.setTakesKeyboardOnHover(false);
    openPage(*_musicGUI);
}

// The chosen song's row is framed and written in the bonus colour, and the
// one chosen before it gets the list's colours back.
void MainMenu::chooseSong(int row) {
    auto &list = *_musicControls.LB_MUSIC;
    if (_chosenSong >= 0 && _chosenSong < list.getItemCount()) {
        list.clearItemColors(_chosenSong);
    }
    _chosenSong = row;
    list.setTakesKeyboardOnHover(true);
    _musicGUI->setActiveControl(list);
    list.setItemColors(row, kTSLColorBonus, kTSLColorBonus);
    _musicControls.LBL_TRACKNUM->setTextMessage(str(boost::format("%d/%d") % (row + 1) % _songs.size()));
}

// The song is decoded in the background, and is heard once it is ready. One
// that is not there leaves the player stopped; one that turns out not to
// decode gives way to the next, as a song that ends does.
void MainMenu::playChosenSong() {
    if (_chosenSong < 0) {
        return;
    }
    if (_song) {
        stopSong();
    }
    const auto &song = _songs[_chosenSong];
    _song = _services.audio.mixer.playPending(
        _services.resource.audioClips.request(song.resRef), AudioType::Music, kMusicSoundGroup, 1.0f, _looping);
    _playing = _song && _song->isPlaying();
    if (_playing) {
        _playingSong = _chosenSong;
    }
    _musicControls.LBL_TRACKNAME->setTextMessage(_playing ? song.name : "");
}

// Next moves to the song after the one playing that can be played, from the
// last to the first, and plays it. The chosen one counts only when none plays.
// Each song is tried once.
void MainMenu::playNextSong() {
    const int count = static_cast<int>(_songs.size());
    const int from = _playing ? _playingSong : _chosenSong;
    for (int step = 1; step <= count; ++step) {
        // The list's selection chooses the song, and scrolls to it.
        _musicControls.LB_MUSIC->setSelectedItemIndex((from + step) % count);
        playChosenSong();
        if (_playing) {
            return;
        }
    }
}

// A song that is heard fades out. One still being decoded, which has no length
// yet, stops at once, and leaves the song before it to its fade.
void MainMenu::stopSong() {
    _playing = false;
    if (_song->duration() > 0.0f) {
        if (_fadingSong) {
            _fadingSong->stop();
        }
        _fadingSong = std::move(_song);
        _fadeTime = 0.0f;
    } else {
        _song->stop();
        _song.reset();
    }
    _musicControls.LBL_TRACKNAME->setTextMessage("");
}

// Loop pulses while it is on.
void MainMenu::setLooping(bool looping) {
    _looping = looping;
    if (_song) {
        _song->setLooping(looping);
    }
    auto &loop = *_musicControls.BTN_LOOP;
    loop.border().pulseFrame = looping;
    loop.border().pulseFill = looping;
    loop.setHilightPulsing(looping, looping);
}

} // namespace game

} // namespace reone
