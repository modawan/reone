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

#include "reone/game/gui/ingame/options.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

#include <boost/format.hpp>

#include "reone/audio/mixer.h"
#include "reone/game/di/services.h"
#include "reone/game/difficultyoptions.h"
#include "reone/game/game.h"
#include "reone/graphics/window.h"
#include "reone/gui/control/button.h"
#include "reone/gui/guis.h"
#include "reone/resource/2da.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/strings.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

// Descriptions of the front page's buttons.
static constexpr int kLoadGameDescriptionStrRef = 42300;
static constexpr int kSaveGameDescriptionStrRef = 42301;
static constexpr int kExitGameDescriptionStrRef = 42302;
static constexpr int kGameplayDescriptionStrRef = 48006;
static constexpr int kGameplayDescriptionStrRefTSL = 42273;
static constexpr int kFeedbackDescriptionStrRef = 48537;
static constexpr int kFeedbackDescriptionStrRefTSL = 136314;
static constexpr int kAutoPauseDescriptionStrRef = 48572;
static constexpr int kAutoPauseDescriptionStrRefTSL = 42275;
static constexpr int kGraphicsDescriptionStrRef = 48010;
static constexpr int kGraphicsDescriptionStrRefTSL = 48687;
static constexpr int kSoundDescriptionStrRef = 48012;
static constexpr int kSoundDescriptionStrRefTSL = 48688;

// What an option the game takes only as it starts adds to its description.
// The talk tables have no such line, so only an English game shows it.
static const std::string kNextStartNote {"Takes effect the next time the game starts."};

// A check box and its text are KotOR's blue or TSL's plain text colour, and
// KotOR's yellow or TSL's highlight while lit.
static glm::vec3 checkBoxColor(bool tsl) {
    return tsl ? kTSLColorNewText : kK1ColorBlue;
}

static glm::vec3 checkBoxHilightColor(bool tsl) {
    return tsl ? kTSLColorNewHighlight : kGUIColorHilight;
}

void OptionsMenu::showCheckBoxes(IGUI &panel) {
    for (auto &child : panel.rootControl().children()) {
        showCheckBox(child.get());
    }
}

void OptionsMenu::showCheckBox(Control &control) {
    if (auto toggle = dynamic_cast<ToggleButton *>(&control)) {
        toggle->showAsCheckBox(checkBoxColor(_game.isTSL()), checkBoxHilightColor(_game.isTSL()));
    }
}

void OptionsMenu::describe(ListBox &box, int strRef) {
    describe(box, _services.resource.strings.getText(strRef));
}

void OptionsMenu::describe(ListBox &box, const std::string &text) {
    box.clearItems();
    box.addTextLinesAsItems(text);
}

void OptionsMenu::describeForNextStart(ListBox &box, int strRef) {
    describeForNextStart(box, _services.resource.strings.getText(strRef));
}

void OptionsMenu::describeForNextStart(ListBox &box, const std::string &text) {
    const bool english = _services.resource.strings.language() == Language::English;
    describe(box, english ? text + "\n\n" + kNextStartNote : text);
}

// The front page comes up with an option holding the keyboard, lit and
// described: the one under the pointer, or else the first. It is called
// before the screen shows the page, whose opening then finds the pointer's
// option already entered.
void OptionsMenu::focusFrontPage() {
    _gui->clearActiveControl();
    _gui->hoverOnOpening(_game.pointerForOpening());
    const auto hovered = std::find_if(_frontOptions.begin(), _frontOptions.end(), [](const auto &option) {
        return option->isSelected();
    });
    _gui->selectActiveControl(hovered != _frontOptions.end() ? **hovered : *_frontOptions.front());
}

// Each options menu has pages of its own: the main menu's and the in-game
// menu's bind the same layouts to themselves, and the in-game one goes when
// the game returns to the main menu.
std::shared_ptr<IGUI> OptionsMenu::loadPage(const std::string &name) {
    auto gui = _services.gui.guis.load(guiResRef(name), [this](IGUI &gui) { preload(gui); });
    if (!gui) {
        throw ResourceNotFoundException("GUI not found: " + guiResRef(name));
    }
    // A page's clicks and entries sound as the front page's do.
    gui->setEventListener(*this);
    return gui;
}

// A page comes up with its first control holding the keyboard, lit and
// described, so the pointer resting on it enters nothing. The control under
// the pointer is entered, and takes the keyboard where it takes it on hover,
// unless it is a list, such as the page's description.
void OptionsMenu::openFocusedPage(std::shared_ptr<IGUI> page, Control &first, std::function<void()> leave,
                                  std::function<void()> escape) {
    page->clearActiveControl();
    page->selectActiveControl(first);
    openModalPanel(page, std::move(leave), std::move(escape));
    for (auto &child : page->rootControl().children()) {
        auto &control = child.get();
        if (&control != &first && control.type() != ControlType::ListBox && control.isSelected() &&
            control.takesKeyboardOnHover() && control.isVisible() && !control.isDisabled()) {
            page->selectActiveControl(control);
            break;
        }
    }
}

void OptionsMenu::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();
    loadFrontPage();
    loadAutoPausePanel();
    loadFeedbackPanel();
    loadGameplayPanel();
    loadGraphicsPanel();
    loadSoundPanel();
    loadAdvancedSoundPanel();
    loadMousePanel();
    // Each page's description sounds at every move of an arrow key.
    for (const auto &description : {_controls.LB_DESC, _autoPauseControls.LB_DETAILS, _feedbackControls.LB_DESC,
                                    _gameplayControls.LB_DESC, _graphicsControls.LB_DESC,
                                    _advancedGraphicsControls.LB_DESC, _soundControls.LB_DESC,
                                    _advancedSoundControls.LB_DESC, _mouseControls.LB_DESC}) {
        description->setOwnSound(true);
    }
    loadKeymapPanel();
}

/** How far below its layout KotOR's main menu sets its options, in layout units. */
static constexpr int kK1MainMenuOptionsDrop = 20;

void OptionsMenu::loadFrontPage() {
    followKeyboard(*_gui, {_inGame ? "BTN_EXIT" : "BTN_BACK"});
    const bool tsl = _game.isTSL();

    // The options, first to last: the in-game menu's load and save before
    // the pages, and its quit after them.
    std::vector<std::pair<std::shared_ptr<Button>, int>> buttons {
        {_controls.BTN_GAMEPLAY, tsl ? kGameplayDescriptionStrRefTSL : kGameplayDescriptionStrRef},
        {_controls.BTN_FEEDBACK, tsl ? kFeedbackDescriptionStrRefTSL : kFeedbackDescriptionStrRef},
        {_controls.BTN_AUTOPAUSE, tsl ? kAutoPauseDescriptionStrRefTSL : kAutoPauseDescriptionStrRef},
        {_controls.BTN_GRAPHICS, tsl ? kGraphicsDescriptionStrRefTSL : kGraphicsDescriptionStrRef},
        {_controls.BTN_SOUND, tsl ? kSoundDescriptionStrRefTSL : kSoundDescriptionStrRef},
    };
    if (_inGame) {
        const std::pair<std::shared_ptr<Button>, int> loadAndSave[] {
            {_inGameControls.BTN_LOADGAME, kLoadGameDescriptionStrRef},
            {_inGameControls.BTN_SAVEGAME, kSaveGameDescriptionStrRef}};
        buttons.insert(buttons.begin(), std::begin(loadAndSave), std::end(loadAndSave));
        buttons.push_back({_inGameControls.BTN_QUIT, kExitGameDescriptionStrRef});
    }
    _frontOptions.clear();
    for (const auto &[button, strRef] : buttons) {
        _frontOptions.push_back(button);
        button->setOnSelectionChanged([this, strRef = strRef](bool selected) {
            if (selected) {
                describe(*_controls.LB_DESC, strRef);
            }
        });
    }

    _controls.BTN_GAMEPLAY->setOnClick([this]() {
        openGameplayPanel();
    });
    _controls.BTN_FEEDBACK->setOnClick([this]() {
        openFeedbackPanel();
    });
    _controls.BTN_AUTOPAUSE->setOnClick([this]() {
        openAutoPausePanel();
    });
    _controls.BTN_GRAPHICS->setOnClick([this]() {
        openGraphicsPanel();
    });
    _controls.BTN_SOUND->setOnClick([this]() {
        openSoundPanel();
    });

    if (!_inGame) {
        // KotOR's main menu sets its options 20 layout units lower than its
        // layout, beside the middle of the description.
        if (!tsl) {
            for (const auto &option : _frontOptions) {
                auto authored = option->authoredExtent();
                authored.top += kK1MainMenuOptionsDrop;
                option->setAuthoredExtent(std::move(authored));
            }
            _gui->refreshLayout();
        }
        _mainMenuBack->setOnClick([this]() {
            _game.closeMainMenuOptions();
        });
        return;
    }
    _inGameControls.BTN_LOADGAME->setOnClick([this]() {
        _game.openSaveLoad(SaveLoadMode::LoadFromInGame);
    });
    _inGameControls.BTN_SAVEGAME->setOnClick([this]() {
        _game.openSaveLoad(SaveLoadMode::Save);
    });
    _inGameControls.BTN_EXIT->setOnClick([this]() {
        _game.openInGame();
    });
    // Exit Game writes the options, then asks before it ends the game and
    // returns to the main menu.
    _inGameControls.BTN_QUIT->setOnClick([this]() {
        saveOptions();
        _game.showConfirmPopup(
            _services.resource.strings.getText(kExitGameQuestionStrRef),
            [this]() { _game.requestEndGame(); });
    });
}

// An open page is modal (GameGUI::handle), and Left or Right on it steps the
// level holding the keyboard. Without one, Escape leaves the main menu's
// options as Close does, and its repeats do nothing, so holding it on a page
// closes the page alone.
bool OptionsMenu::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown &&
        (event.key.code == input::KeyCode::Left || event.key.code == input::KeyCode::Right) &&
        stepFocusedLevel(event.key.code == input::KeyCode::Right)) {
        return true;
    }
    if (!modalPanelOpen() && !_inGame && event.type == input::EventType::KeyDown &&
        event.key.code == input::KeyCode::Escape) {
        if (!event.key.repeat) {
            _game.closeMainMenuOptions();
            onClick(_mainMenuBack->tag());
        }
        return true;
    }
    return GameGUI::handle(event);
}

bool OptionsMenu::stepFocusedLevel(bool right) {
    const auto *top = topModalPanel();
    if (!top) {
        return false;
    }
    const auto active = top->activeControl();
    if (!active) {
        return false;
    }
    const Control *focused = &active->get();
    // A level's arrow steps it; one hidden at the level's end steps nothing.
    auto step = [right](Button &leftArrow, Button &rightArrow) {
        auto &arrow = right ? rightArrow : leftArrow;
        if (arrow.isVisible()) {
            arrow.handleClick(0, 0);
        }
        return true;
    };
    if (top == _gameplayGUI.get() && focused == _gameplayControls.BTN_DIFFICULTY.get()) {
        return step(*_gameplayControls.BTN_DIFFLEFT, *_gameplayControls.BTN_DIFFRIGHT);
    }
    if (top == _advancedGraphicsGUI.get()) {
        const auto &controls = _advancedGraphicsControls;
        if (focused == controls.BTN_TEXQUAL.get()) {
            return step(*controls.BTN_TEXQUALLEFT, *controls.BTN_TEXQUALRIGHT);
        }
        if (focused == controls.BTN_ANTIALIAS.get()) {
            return step(*controls.BTN_ANTIALIASLEFT, *controls.BTN_ANTIALIASRIGHT);
        }
        if (focused == controls.BTN_ANISOTROPY.get()) {
            return step(*controls.BTN_ANISOTROPYLEFT, *controls.BTN_ANISOTROPYRIGHT);
        }
    }
    return false;
}

// A click on a resolution row, as Return on it, keeps its mode.
void OptionsMenu::onClick(const std::string &control) {
    const bool resolutionRow = isTopModalPanel(*_resolutionGUI) && control == _resolutionControls.LB_RESOLUTIONS->tag();
    if (isCheckBoxOnTopPage(control)) {
        playCheckBoxSound();
    } else {
        GameGUI::onClick(control);
    }
    if (resolutionRow) {
        keepResolution();
    }
}

bool OptionsMenu::isCheckBoxOnTopPage(const std::string &tag) const {
    const auto *top = topModalPanel();
    if (!top) {
        return false;
    }
    const auto control = top->findControl(tag);
    if (!control) {
        return false;
    }
    if (control->type() == ControlType::ListBox) {
        return static_cast<const ListBox &>(*control).protoItem().type() == ControlType::ToggleButton;
    }
    return control->type() == ControlType::ToggleButton;
}

void OptionsMenu::update(float dt) {
    GameGUI::update(dt);
    // A feedback row describes itself when it gains focus.
    if (isTopModalPanel(*_feedbackGUI)) {
        const int row = _feedbackControls.LB_OPTIONS->selectedItemIndex();
        if (row >= 0 && row != _feedbackDescribedRow) {
            showFeedbackDescription(row);
        }
    }
    // The keyboard configuration page names a controller's buttons, and shows
    // the rows that they alone have, as soon as one is connected.
    if (isTopModalPanel(*_keymapGUI) && _keymapForController != _game.isControllerConnected()) {
        captureKeymapKey(std::nullopt);
        showKeymapFilter(_keymapFilter, false);
    }
}

void OptionsMenu::clearSelection() {
    GameGUI::clearSelection();
    saveOptions();
}

void OptionsMenu::saveOptions() {
    _game.saveAutoPauseOptions();
    _game.saveFeedbackOptions();
    _game.saveDifficultyLevel();
    _game.saveMouseOptions();
    _game.saveGameplayOptions();
    _game.saveSoundOptions();
    _game.saveGraphicsOptions();
}

// Feedback

void OptionsMenu::loadFeedbackPanel() {
    _feedbackGUI = loadPage("optfeedback");
    followKeyboard(*_feedbackGUI, {"BTN_BACK", "BTN_DEFAULT"});
    auto find = [this](const std::string &tag) { return _feedbackGUI->findControl(tag); };
    auto &controls = _feedbackControls;
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    controls.LBL_TITLE = std::static_pointer_cast<Label>(find("LBL_TITLE"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    controls.LB_OPTIONS = std::static_pointer_cast<ListBox>(find("LB_OPTIONS"));
    // The rows' boxes keep the layout's colours; their text takes the check
    // boxes' colours.
    if (auto proto = dynamic_cast<ToggleButton *>(&controls.LB_OPTIONS->protoItem())) {
        proto->showAsCheckBox(proto->border().color, proto->hilight().color);
        proto->setTextColor(checkBoxColor(_game.isTSL()));
        proto->setSelectedTextColor(checkBoxHilightColor(_game.isTSL()));
    }

    const bool tsl = _game.isTSL();

    // Row order and names: TSL has eight rows, KotOR adds small fonts before tooltips.
    _feedbackRows = {
        {&FeedbackOptions::hideUnequippable, 42279, 42286},
        {&FeedbackOptions::tutorialPopups, 42280, 42287},
        {&FeedbackOptions::subtitles, 42281, 42288},
        {&FeedbackOptions::miniMap, 42283, 42289},
        {&FeedbackOptions::floatingNumbers, 42285, 42291},
        {&FeedbackOptions::statusSummary, 42450, 42451},
        {&FeedbackOptions::hideInGameGui, tsl ? 48693 : 49061, tsl ? 48700 : 49065},
    };
    if (!tsl) {
        _feedbackRows.push_back({&FeedbackOptions::smallFonts, 49062, 49066});
    }
    _feedbackRows.push_back({&FeedbackOptions::tooltips, tsl ? 48696 : 49115, tsl ? 48703 : 49114});

    // A click flips its option at once; the configuration is written when the options close.
    controls.LB_OPTIONS->setOnItemClick([this](const std::string &tag) {
        const int index = std::stoi(tag);
        const auto &row = _feedbackRows.at(static_cast<size_t>(index));
        auto options = _game.feedbackOptions();
        options.*row.option = !(options.*row.option);
        _game.setFeedbackOptions(options);
        _feedbackControls.LB_OPTIONS->setItemOn(index, options.*row.option);
    });
    controls.BTN_DEFAULT->setOnClick([this]() {
        const FeedbackOptions defaults;
        _game.setFeedbackOptions(defaults);
        for (size_t i = 0; i < _feedbackRows.size(); ++i) {
            _feedbackControls.LB_OPTIONS->setItemOn(static_cast<int>(i), defaults.*_feedbackRows[i].option);
        }
    });
    controls.BTN_BACK->setOnClick([this]() {
        closeModalPanel();
    });
}

void OptionsMenu::openFeedbackPanel() {
    showFeedbackOptions();
    // The page opens with its list holding the keyboard, which selects and
    // describes the first row, and the control under the pointer entered.
    _feedbackGUI->clearActiveControl();
    openModalPanel(_feedbackGUI);
    _feedbackGUI->setActiveControl(*_feedbackControls.LB_OPTIONS);
}

void OptionsMenu::showFeedbackOptions() {
    auto &list = *_feedbackControls.LB_OPTIONS;
    list.clearItems();
    const auto &options = _game.feedbackOptions();
    for (size_t i = 0; i < _feedbackRows.size(); ++i) {
        ListBox::Item item;
        item.tag = std::to_string(i);
        item.text = _services.resource.strings.getText(_feedbackRows[i].nameStrRef);
        item.on = options.*_feedbackRows[i].option;
        list.addItem(std::move(item));
    }
}

void OptionsMenu::showFeedbackDescription(int row) {
    _feedbackDescribedRow = row;
    if (row < 0 || row >= static_cast<int>(_feedbackRows.size())) {
        return;
    }
    describe(*_feedbackControls.LB_DESC, _feedbackRows[static_cast<size_t>(row)].descriptionStrRef);
}

// Gameplay

// The difficulty level's description.
static constexpr int kDifficultyDescriptionStrRef = 42265;
// The level the Default button restores.
static constexpr int kDefaultDifficultyLevel = 1;
static constexpr int kMouseLookDescriptionStrRef = 48014;
static constexpr int kMouseLookDescriptionStrRefTSL = 48697;
static constexpr int kCombatMovementDescriptionStrRef = 42484;
static constexpr int kAutoLevelUpDescriptionStrRef = 42266;
static constexpr int kAutoSaveDescriptionStrRef = 38038;
static constexpr int kReverseMinigameDescriptionStrRef = 48213;
static constexpr int kReverseMinigameDescriptionStrRefTSL = 48699;
static constexpr int kReverseInGameDescriptionStrRef = 106490;

void OptionsMenu::loadGameplayPanel() {
    _gameplayGUI = loadPage("optgameplay");
    // The arrows hand the difficulty the keyboard, as its row's parts.
    followKeyboard(*_gameplayGUI, {"BTN_BACK", "BTN_DEFAULT", "BTN_DIFFLEFT", "BTN_DIFFRIGHT", "BTN_KEYMAP", "BTN_MOUSE"});
    auto find = [this](const std::string &tag) { return _gameplayGUI->findControl(tag); };
    auto &controls = _gameplayControls;
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    controls.BTN_DIFFICULTY = std::static_pointer_cast<Button>(find("BTN_DIFFICULTY"));
    controls.BTN_DIFFLEFT = std::static_pointer_cast<Button>(find("BTN_DIFFLEFT"));
    controls.BTN_DIFFRIGHT = std::static_pointer_cast<Button>(find("BTN_DIFFRIGHT"));
    controls.CB_AUTOSAVE = std::static_pointer_cast<ToggleButton>(find("CB_AUTOSAVE"));
    controls.BTN_MOUSE = std::static_pointer_cast<Button>(find("BTN_MOUSE"));
    controls.CB_DISABLEMOVE = std::static_pointer_cast<ToggleButton>(find("CB_DISABLEMOVE"));
    controls.CB_INVERTCAM = std::static_pointer_cast<ToggleButton>(find("CB_INVERTCAM"));
    controls.CB_LEVELUP = std::static_pointer_cast<ToggleButton>(find("CB_LEVELUP"));
    controls.CB_REVERSE = std::static_pointer_cast<ToggleButton>(find("CB_REVERSE"));
    const bool tsl = _game.isTSL();
    if (tsl) {
        controls.CB_REVERSE_INGAME = std::static_pointer_cast<ToggleButton>(find("CB_REVERSE_INGAME"));
    }
    controls.LBL_TITLE = std::static_pointer_cast<Label>(find("LBL_TITLE"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    showCheckBoxes(*_gameplayGUI);

    // The level changes at once; the configuration is written when the options close.
    controls.BTN_DIFFLEFT->setOnClick([this]() {
        lowerDifficulty();
    });
    controls.BTN_DIFFRIGHT->setOnClick([this]() {
        raiseDifficulty();
    });
    controls.BTN_DIFFICULTY->setOnSelectionChanged([this](bool selected) {
        if (!selected) {
            return;
        }
        showDifficulty();
        describe(*_gameplayControls.LB_DESC, kDifficultyDescriptionStrRef);
    });
    // Each box changes its option at once and describes itself when it gains
    // focus. Turning the companions' level-up on levels up at once every
    // companion who can.
    struct Box {
        std::shared_ptr<ToggleButton> control;
        int strRef;
        std::function<void(bool)> set;
    };
    std::vector<Box> boxes {
        {controls.CB_LEVELUP, kAutoLevelUpDescriptionStrRef, [this](bool on) { _game.setAutoLevelUpNPCs(on); }},
        {controls.CB_INVERTCAM, tsl ? kMouseLookDescriptionStrRefTSL : kMouseLookDescriptionStrRef,
         [this](bool on) { _game.setMouseLook(on); }},
        {controls.CB_AUTOSAVE, kAutoSaveDescriptionStrRef, [this](bool on) { _game.setAutoSave(on); }},
        {controls.CB_REVERSE, tsl ? kReverseMinigameDescriptionStrRefTSL : kReverseMinigameDescriptionStrRef,
         [this](bool on) { _game.setReverseMinigameYAxis(on); }},
        {controls.CB_DISABLEMOVE, kCombatMovementDescriptionStrRef, [this](bool on) { _game.setCombatMovement(on); }},
    };
    if (tsl) {
        boxes.push_back({controls.CB_REVERSE_INGAME, kReverseInGameDescriptionStrRef,
                         [this](bool on) { _game.setReverseInGameYAxis(on); }});
    }
    for (auto &box : boxes) {
        auto *control = box.control.get();
        control->setOnClick([control, set = box.set]() {
            control->toggle();
            set(control->isOn());
        });
        control->setOnSelectionChanged([this, strRef = box.strRef](bool selected) {
            if (selected) {
                describe(*_gameplayControls.LB_DESC, strRef);
            }
        });
    }
    controls.BTN_MOUSE->setOnClick([this]() {
        openMousePanel();
    });
    std::static_pointer_cast<Button>(find("BTN_KEYMAP"))->setOnClick([this]() {
        openKeymapPanel();
    });
    // The defaults are the normal difficulty, autosave and combat movement
    // on, and the other boxes off.
    controls.BTN_DEFAULT->setOnClick([this]() {
        const GameplayOptions defaults;
        _game.setDifficultyLevel(kDefaultDifficultyLevel);
        _game.setAutoLevelUpNPCs(defaults.autoLevelUpNPCs);
        _game.setMouseLook(MouseOptions().mouseLook);
        _game.setAutoSave(defaults.autoSave);
        _game.setReverseMinigameYAxis(defaults.reverseMinigameYAxis);
        _game.setCombatMovement(defaults.combatMovement);
        _game.setReverseInGameYAxis(defaults.reverseInGameYAxis);
        showGameplayOptions();
    });
    controls.BTN_BACK->setOnClick([this]() {
        closeModalPanel();
    });
}

void OptionsMenu::openGameplayPanel() {
    showGameplayOptions();
    openFocusedPage(_gameplayGUI, *_gameplayControls.BTN_DIFFICULTY);
}

void OptionsMenu::showGameplayOptions() {
    const auto &controls = _gameplayControls;
    showDifficulty();
    controls.CB_LEVELUP->setOn(_game.autoLevelUpNPCs());
    controls.CB_INVERTCAM->setOn(_game.mouseLook());
    controls.CB_AUTOSAVE->setOn(_game.autoSave());
    controls.CB_REVERSE->setOn(_game.reverseMinigameYAxis());
    controls.CB_DISABLEMOVE->setOn(_game.combatMovement());
    if (controls.CB_REVERSE_INGAME) {
        controls.CB_REVERSE_INGAME->setOn(_game.reverseInGameYAxis());
    }
}

// The last row of the difficulty table is not a level the player can pick.
static int highestPickableDifficulty(const IDifficultyOptions &options) {
    return options.count() - 2;
}

void OptionsMenu::lowerDifficulty() {
    const int level = _game.difficultyLevel();
    if (level <= 0) {
        return;
    }
    _game.setDifficultyLevel(level - 1);
    showDifficulty();
    playEnterSound();
}

void OptionsMenu::raiseDifficulty() {
    const int level = _game.difficultyLevel();
    if (level >= highestPickableDifficulty(_services.game.difficultyOptions)) {
        return;
    }
    _game.setDifficultyLevel(level + 1);
    showDifficulty();
    playEnterSound();
}

void OptionsMenu::showDifficulty() {
    const auto &controls = _gameplayControls;
    const int level = _game.difficultyLevel();
    // A level whose name cell is blank leaves the button's text as it was.
    const int nameStrRef = _services.game.difficultyOptions.get(level).nameStrRef;
    if (nameStrRef != -1) {
        controls.BTN_DIFFICULTY->setTextMessage(_services.resource.strings.getText(nameStrRef));
    }
    controls.BTN_DIFFLEFT->setVisible(level > 0);
    controls.BTN_DIFFRIGHT->setVisible(level < highestPickableDifficulty(_services.game.difficultyOptions));
}

// Auto-pause

// The description of the first autopause option.
static constexpr int kStrRefEndOfRoundDescription = 42445;

void OptionsMenu::loadAutoPausePanel() {
    _autoPauseGUI = loadPage("optautopause");
    followKeyboard(*_autoPauseGUI, {"BTN_BACK", "BTN_DEFAULT"});
    auto find = [this](const std::string &tag) { return _autoPauseGUI->findControl(tag); };
    auto &controls = _autoPauseControls;
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    controls.CB_ACTIONMENU = std::static_pointer_cast<ToggleButton>(find("CB_ACTIONMENU"));
    controls.CB_ENDROUND = std::static_pointer_cast<ToggleButton>(find("CB_ENDROUND"));
    controls.CB_ENEMYSIGHTED = std::static_pointer_cast<ToggleButton>(find("CB_ENEMYSIGHTED"));
    controls.CB_MINESIGHTED = std::static_pointer_cast<ToggleButton>(find("CB_MINESIGHTED"));
    controls.CB_PARTYKILLED = std::static_pointer_cast<ToggleButton>(find("CB_PARTYKILLED"));
    controls.CB_TRIGGERS = std::static_pointer_cast<ToggleButton>(find("CB_TRIGGERS"));
    controls.LB_DETAILS = std::static_pointer_cast<ListBox>(find("LB_DETAILS"));
    showCheckBoxes(*_autoPauseGUI);

    // Each checkbox describes itself when it gains focus; a click only flips it.
    const bool tsl = _game.isTSL();
    const std::array<std::pair<std::shared_ptr<ToggleButton>, int>, 6> checkboxes {{
        {controls.CB_ENDROUND, kStrRefEndOfRoundDescription},
        {controls.CB_ENEMYSIGHTED, 42446},
        {controls.CB_MINESIGHTED, tsl ? 48704 : 49117},
        {controls.CB_PARTYKILLED, 42447},
        {controls.CB_ACTIONMENU, tsl ? 48705 : 48416},
        {controls.CB_TRIGGERS, tsl ? 48706 : 48214},
    }};
    for (const auto &checkbox : checkboxes) {
        auto *control = checkbox.first.get();
        const int strRef = checkbox.second;
        control->setOnClick([control]() { control->toggle(); });
        control->setOnSelectionChanged([this, strRef](bool selected) {
            if (selected) {
                describe(*_autoPauseControls.LB_DETAILS, strRef);
            }
        });
    }
    controls.BTN_DEFAULT->setOnClick([this]() {
        _game.setAutoPauseOptions(AutoPauseOptions::defaults(_game.isTSL()));
        showAutoPauseOptions(_game.autoPauseOptions());
    });
    controls.BTN_BACK->setOnClick([this]() {
        closeModalPanel();
    });
}

void OptionsMenu::openAutoPausePanel() {
    showAutoPauseOptions(_game.autoPauseOptions());
    openFocusedPage(_autoPauseGUI, *_autoPauseControls.CB_ENDROUND, [this] { keepAutoPauseOptions(); });
}

void OptionsMenu::keepAutoPauseOptions() {
    const auto &controls = _autoPauseControls;
    AutoPauseOptions options;
    options.endOfCombatRound = controls.CB_ENDROUND->isOn();
    options.enemySighted = controls.CB_ENEMYSIGHTED->isOn();
    options.mineSighted = controls.CB_MINESIGHTED->isOn();
    options.partyKilled = controls.CB_PARTYKILLED->isOn();
    options.actionMenu = controls.CB_ACTIONMENU->isOn();
    options.newTargetSelected = controls.CB_TRIGGERS->isOn();
    _game.setAutoPauseOptions(options);
}

void OptionsMenu::showAutoPauseOptions(const AutoPauseOptions &options) {
    const auto &controls = _autoPauseControls;
    controls.CB_ENDROUND->setOn(options.endOfCombatRound);
    controls.CB_ENEMYSIGHTED->setOn(options.enemySighted);
    controls.CB_MINESIGHTED->setOn(options.mineSighted);
    controls.CB_PARTYKILLED->setOn(options.partyKilled);
    controls.CB_ACTIONMENU->setOn(options.actionMenu);
    controls.CB_TRIGGERS->setOn(options.newTargetSelected);
}

// Graphics

static constexpr int kGammaDescriptionStrRef = 42310;
static constexpr int kShadowsDescriptionStrRef = 47951;
static constexpr int kShadowsDescriptionStrRefTSL = 48708;
static constexpr int kGrassDescriptionStrRef = 47955;
static constexpr int kGrassDescriptionStrRefTSL = 48709;
static constexpr int kResolutionDescriptionStrRef = 47967;
static constexpr int kResolutionDescriptionStrRefTSL = 48707;
static constexpr int kResolutionFromMainMenuStrRef = 115761;
// TSL's Force Speed box is named and described by custom strings.
static constexpr int kForceSpeedNameCustomString = 0;
static constexpr int kForceSpeedDescriptionCustomString = 1;

void OptionsMenu::loadGraphicsPanel() {
    _graphicsGUI = loadPage("optgraphics");
    followKeyboard(*_graphicsGUI, {"BTN_BACK", "BTN_DEFAULT", "BTN_ADVANCED"});
    if (_game.isTSL()) {
        followKeyboard(*_graphicsGUI, {"BTN_RESOLUTION", "CB_GRASS", "CB_SHADOWS", "CB_FORCESPEED"});
    }
    auto find = [this](const std::string &tag) { return _graphicsGUI->findControl(tag); };
    auto &controls = _graphicsControls;
    controls.BTN_ADVANCED = std::static_pointer_cast<Button>(find("BTN_ADVANCED"));
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    controls.BTN_RESOLUTION = std::static_pointer_cast<Button>(find("BTN_RESOLUTION"));
    controls.CB_GRASS = std::static_pointer_cast<ToggleButton>(find("CB_GRASS"));
    controls.CB_SHADOWS = std::static_pointer_cast<ToggleButton>(find("CB_SHADOWS"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    controls.SLI_GAMMA = std::static_pointer_cast<Slider>(find("SLI_GAMMA"));
    const bool tsl = _game.isTSL();
    // Only TSL has Force Speed, and only some of its layouts show the box.
    if (tsl) {
        controls.CB_FORCESPEED = std::static_pointer_cast<ToggleButton>(find("CB_FORCESPEED"));
        // The custom strings name the box in the game's language; without
        // them it keeps its layout's own name.
        if (controls.CB_FORCESPEED) {
            if (auto name = _services.resource.strings.getCustomText(kForceSpeedNameCustomString); !name.empty()) {
                controls.CB_FORCESPEED->setTextMessage(name);
            }
        }
    }
    showCheckBoxes(*_graphicsGUI);

    // The brightness changes at once: the next frame is drawn at its gamma.
    controls.SLI_GAMMA->setOnValueChanged([this](int value) {
        _game.setBrightness(value);
    });
    controls.SLI_GAMMA->setOnSelectionChanged([this](bool selected) {
        _graphicsControls.SLI_GAMMA->setThumbPulsing(selected);
        if (selected) {
            describe(*_graphicsControls.LB_DESC, kGammaDescriptionStrRef);
        }
    });
    // Each row is described as it lights, by the keyboard or the pointer:
    // TSL's rows light under the pointer without taking the keyboard.
    // Advanced is never described.
    auto describeOnLight = [](const std::shared_ptr<Control> &control, std::function<void()> describe) {
        if (!control) {
            return;
        }
        control->setOnSelectionChanged([describe = std::move(describe)](bool selected) {
            if (selected) {
                describe();
            }
        });
    };
    describeOnLight(controls.BTN_RESOLUTION, [this, tsl]() {
        describeForNextStart(*_graphicsControls.LB_DESC, tsl ? kResolutionDescriptionStrRefTSL : kResolutionDescriptionStrRef);
    });
    describeOnLight(controls.CB_SHADOWS, [this, tsl]() {
        describe(*_graphicsControls.LB_DESC, tsl ? kShadowsDescriptionStrRefTSL : kShadowsDescriptionStrRef);
    });
    describeOnLight(controls.CB_GRASS, [this, tsl]() {
        describe(*_graphicsControls.LB_DESC, tsl ? kGrassDescriptionStrRefTSL : kGrassDescriptionStrRef);
    });
    describeOnLight(controls.CB_FORCESPEED, [this]() {
        describe(*_graphicsControls.LB_DESC, _services.resource.strings.getCustomText(kForceSpeedDescriptionCustomString));
    });

    // Shadows, grass and Force Speed change at once: the next frame is drawn
    // with them or without. Shadows off takes soft shadows with them. The
    // configuration is written when the options close.
    controls.CB_SHADOWS->setOnClick([this]() {
        _graphicsControls.CB_SHADOWS->toggle();
        auto &options = _game.options().graphics;
        options.shadows = _graphicsControls.CB_SHADOWS->isOn();
        if (!options.shadows) {
            options.softShadows = false;
        }
    });
    controls.CB_GRASS->setOnClick([this]() {
        _graphicsControls.CB_GRASS->toggle();
        _game.options().graphics.grass = _graphicsControls.CB_GRASS->isOn();
    });
    if (controls.CB_FORCESPEED) {
        controls.CB_FORCESPEED->setOnClick([this]() {
            _graphicsControls.CB_FORCESPEED->toggle();
            _game.setForceSpeed(_graphicsControls.CB_FORCESPEED->isOn());
        });
    }
    // The sequel's in-game menu draws Screen Resolution disabled and says
    // why when it is pressed.
    const bool resolutionRefused = tsl && _inGame;
    if (resolutionRefused) {
        controls.BTN_RESOLUTION->setBorderColor(kTSLColorDisabledText);
        controls.BTN_RESOLUTION->setHilightColor(kTSLColorDisabledText);
        controls.BTN_RESOLUTION->setTextColor(kTSLColorNewGreen);
    }
    controls.BTN_RESOLUTION->setOnClick([this, resolutionRefused]() {
        if (resolutionRefused) {
            _game.showMessagePopup(_services.resource.strings.getText(kResolutionFromMainMenuStrRef));
            return;
        }
        openResolutionPanel();
    });
    controls.BTN_ADVANCED->setOnClick([this]() {
        openAdvancedGraphicsPanel();
    });
    // The defaults are the starting brightness, and show shadows, grass and
    // the speed blur.
    controls.BTN_DEFAULT->setOnClick([this]() {
        const GraphicsOptions defaults;
        auto &options = _game.options().graphics;
        options.shadows = defaults.shadows;
        options.grass = defaults.grass;
        _game.setBrightness(kDefaultBrightness);
        if (_graphicsControls.CB_FORCESPEED) {
            _game.setForceSpeed(GameOptions().forceSpeed);
        }
        showGraphicsOptions();
    });
    controls.BTN_BACK->setOnClick([this]() {
        closeModalPanel();
    });

    loadResolutionPanel();
    loadAdvancedGraphicsPanel();
}

// Soft shadows are shadows: the page opens with shadows on while they are.
void OptionsMenu::openGraphicsPanel() {
    auto &options = _game.options().graphics;
    if (options.softShadows) {
        options.shadows = true;
    }
    showGraphicsOptions();
    openFocusedPage(_graphicsGUI, *_graphicsControls.SLI_GAMMA);
}

void OptionsMenu::showGraphicsOptions() {
    const auto &options = _game.options().graphics;
    _graphicsControls.SLI_GAMMA->setValue(_game.brightness());
    _graphicsControls.CB_SHADOWS->setOn(options.shadows);
    _graphicsControls.CB_GRASS->setOn(options.grass);
    if (_graphicsControls.CB_FORCESPEED) {
        _graphicsControls.CB_FORCESPEED->setOn(_game.forceSpeed());
    }
}

// Screen resolution

// The lowest refresh rate the list offers, and the width from which a lower
// one is offered too.
static constexpr int kMinRefreshRate = 60;
static constexpr int kMinWideRefreshRate = 30;
static constexpr int kWideModeWidth = 2000;

void OptionsMenu::loadResolutionPanel() {
    _resolutionGUI = loadPage("optresolution");
    followKeyboard(*_resolutionGUI, {"BTN_OK", "BTN_CANCEL"});
    auto find = [this](const std::string &tag) { return _resolutionGUI->findControl(tag); };
    auto &controls = _resolutionControls;
    controls.BTN_CANCEL = std::static_pointer_cast<Button>(find("BTN_CANCEL"));
    controls.BTN_OK = std::static_pointer_cast<Button>(find("BTN_OK"));
    controls.LB_RESOLUTIONS = std::static_pointer_cast<ListBox>(find("LB_RESOLUTIONS"));
    useK1ListEntryColors(controls.LB_RESOLUTIONS->protoItem());
    // A press selects a mode; the release on a row, Return or OK keeps the
    // selected one (onClick).
    controls.LB_RESOLUTIONS->setSelectionMode(ListBox::SelectionMode::OnClick);
    controls.LB_RESOLUTIONS->setClickOnRelease(true);
    controls.BTN_OK->setOnClick([this]() {
        keepResolution();
    });
    controls.BTN_CANCEL->setOnClick([this]() {
        closeModalPanel();
    });
}

// The list offers the display's modes no larger than the desktop, each size
// and rate once: at 60 Hz or more, or at 30 Hz or more from 2000 pixels wide.
// A mode whose rate the display does not tell is offered by its size alone.
void OptionsMenu::openResolutionPanel() {
    const DisplayMode desktop = Window::desktopMode();
    _displayModes.clear();
    for (const auto &mode : Window::displayModes()) {
        if (mode.width > desktop.width || mode.height > desktop.height) {
            continue;
        }
        if (mode.refreshRate >= 2 &&
            mode.refreshRate < (mode.width < kWideModeWidth ? kMinRefreshRate : kMinWideRefreshRate)) {
            continue;
        }
        if (std::find(_displayModes.begin(), _displayModes.end(), mode) != _displayModes.end()) {
            continue;
        }
        _displayModes.push_back(mode);
    }
    std::sort(_displayModes.begin(), _displayModes.end(), [](const DisplayMode &a, const DisplayMode &b) {
        return std::tie(a.width, a.height, a.refreshRate) < std::tie(b.width, b.height, b.refreshRate);
    });

    // The game starts at the desktop's rate until a rate is chosen.
    DisplayMode start = StartGraphicsOptions::load(_game.options().game.configurationPath, _game.options().graphics).displayMode;
    if (start.refreshRate == 0) {
        start.refreshRate = desktop.refreshRate;
    }
    auto &list = *_resolutionControls.LB_RESOLUTIONS;
    list.clearItems();
    int startRow = -1;
    for (size_t i = 0; i < _displayModes.size(); ++i) {
        const auto &mode = _displayModes[i];
        ListBox::Item item;
        item.tag = std::to_string(i);
        item.text = mode.refreshRate >= 2
                        ? str(boost::format("%d x %d @ %d Hz") % mode.width % mode.height % mode.refreshRate)
                        : str(boost::format("%d x %d") % mode.width % mode.height);
        list.addItem(std::move(item));
        if (mode.width == start.width && mode.height == start.height &&
            (mode.refreshRate < 2 || mode.refreshRate == start.refreshRate)) {
            startRow = static_cast<int>(i);
        }
    }
    if (startRow >= 0) {
        list.setSelectedItemIndex(startRow);
        list.scrollToItem(startRow);
    }
    // The list holds the keyboard as it opens, and the control under the
    // pointer is entered.
    _resolutionGUI->clearActiveControl();
    openModalPanel(_resolutionGUI);
    _resolutionGUI->setActiveControl(list);
}

// The running game keeps its window: the chosen mode is the one the next
// start opens in.
void OptionsMenu::keepResolution() {
    const int row = _resolutionControls.LB_RESOLUTIONS->selectedItemIndex();
    if (row >= 0) {
        const auto &path = _game.options().game.configurationPath;
        auto start = StartGraphicsOptions::load(path, _game.options().graphics);
        start.displayMode = _displayModes[row];
        start.save(path);
    }
    closeModalPanel();
}

// Advanced graphics

static constexpr int kSoftShadowsDescriptionStrRef = 47953;
static constexpr int kSoftShadowsDescriptionStrRefTSL = 48711;
static constexpr int kTextureQualityDescriptionStrRef = 47965;
static constexpr int kTextureQualityDescriptionStrRefTSL = 48712;
static constexpr int kAnisotropyDescriptionStrRef = 47961;
static constexpr int kAnisotropyDescriptionStrRefTSL = 48715;
static constexpr int kVSyncDescriptionStrRef = 47969;
static constexpr int kVSyncDescriptionStrRefTSL = 48716;

// The levels' names, lowest first: Low, Medium and High texture quality, and
// anisotropy from off to 16X.
static constexpr std::array<int, 3> kTextureQualityNameStrRefs {48003, 48004, 48005};
static constexpr std::array<int, 3> kTextureQualityNameStrRefsTSL {48617, 48618, 48619};
static constexpr std::array<int, 5> kAnisotropyNameStrRefs {49079, 49080, 49081, 49082, 49083};
static constexpr std::array<int, 5> kAnisotropyNameStrRefsTSL {49002, 49003, 49004, 49005, 49006};
static constexpr int kNoAntiAliasingStrRef = 47996;
static constexpr int kNoAntiAliasingStrRefTSL = 48738;

// Anti-aliasing smooths the drawn frame: it has no sample counts to offer, so
// its level and description are the game's own text.
static const std::string kFXAAName {"FXAA"};
static const std::string kAntiAliasingDescription {
    "Anti-Aliasing\n\nFXAA: smooths jagged edges once the frame is drawn.\n\nNo Anti-aliasing: edges are left as drawn."};

// The interface is sized from half to all of the largest size that fits the
// screen, in twentieths.
static constexpr float kMinGUIScale = 0.5f;
static constexpr int kGUIScaleSteps = 10;
static constexpr float kGUIScaleStep = (1.0f - kMinGUIScale) / kGUIScaleSteps;
static const std::string kGUIScaleName {"Interface Size"};
static const std::string kGUIScaleDescription {
    "Interface Size\n\nThe size of the menus, the HUD and the pointer, from half to all of the largest size that fits the screen."};
// The label sits this far below the page's last row.
static constexpr int kGUIScaleRowGap = 4;

static int guiScaleStep(float scale) {
    return static_cast<int>(std::lround((scale - kMinGUIScale) / kGUIScaleStep));
}

static std::string guiScaleLabel(int step) {
    return str(boost::format("%s: %d%%") % kGUIScaleName % static_cast<int>(std::lround((kMinGUIScale + step * kGUIScaleStep) * 100.0f)));
}

static int textureQualityLevel(TextureQuality quality) {
    return static_cast<int>(TextureQuality::Low) - static_cast<int>(quality);
}

static constexpr int kAnisotropyLevels = 5;
static constexpr int kTextureQualityLevels = 3;

void OptionsMenu::loadAdvancedGraphicsPanel() {
    _advancedGraphicsGUI = loadPage(_game.isTSL() ? "optgraphicadv" : "optgraphicsadv");
    // The arrows hand their value the keyboard, as its row's parts.
    followKeyboard(*_advancedGraphicsGUI,
                   {"BTN_BACK", "BTN_DEFAULT", "BTN_CANCEL",
                    "BTN_ANISOTROPYLEFT", "BTN_ANISOTROPYRIGHT",
                    "BTN_ANTIALIASLEFT", "BTN_ANTIALIASRIGHT",
                    "BTN_TEXQUALLEFT", "BTN_TEXQUALRIGHT"});
    auto find = [this](const std::string &tag) { return _advancedGraphicsGUI->findControl(tag); };
    auto &controls = _advancedGraphicsControls;
    controls.BTN_ANISOTROPY = std::static_pointer_cast<Button>(find("BTN_ANISOTROPY"));
    controls.BTN_ANISOTROPYLEFT = std::static_pointer_cast<Button>(find("BTN_ANISOTROPYLEFT"));
    controls.BTN_ANISOTROPYRIGHT = std::static_pointer_cast<Button>(find("BTN_ANISOTROPYRIGHT"));
    controls.BTN_ANTIALIAS = std::static_pointer_cast<Button>(find("BTN_ANTIALIAS"));
    controls.BTN_ANTIALIASLEFT = std::static_pointer_cast<Button>(find("BTN_ANTIALIASLEFT"));
    controls.BTN_ANTIALIASRIGHT = std::static_pointer_cast<Button>(find("BTN_ANTIALIASRIGHT"));
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_CANCEL = std::static_pointer_cast<Button>(find("BTN_CANCEL"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    controls.BTN_TEXQUAL = std::static_pointer_cast<Button>(find("BTN_TEXQUAL"));
    controls.BTN_TEXQUALLEFT = std::static_pointer_cast<Button>(find("BTN_TEXQUALLEFT"));
    controls.BTN_TEXQUALRIGHT = std::static_pointer_cast<Button>(find("BTN_TEXQUALRIGHT"));
    controls.CB_SOFTSHADOWS = std::static_pointer_cast<ToggleButton>(find("CB_SOFTSHADOWS"));
    controls.CB_VSYNC = std::static_pointer_cast<ToggleButton>(find("CB_VSYNC"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    addInterfaceSizeSlider();
    showCheckBoxes(*_advancedGraphicsGUI);

    const bool tsl = _game.isTSL();
    // Each arrow steps its option one level, with the selection's sound; the
    // page shows the new level.
    controls.BTN_TEXQUALLEFT->setOnClick([this]() {
        _advancedGraphics.start.textureQuality = static_cast<TextureQuality>(static_cast<int>(_advancedGraphics.start.textureQuality) + 1);
        showAdvancedGraphics();
        playEnterSound();
    });
    controls.BTN_TEXQUALRIGHT->setOnClick([this]() {
        _advancedGraphics.start.textureQuality = static_cast<TextureQuality>(static_cast<int>(_advancedGraphics.start.textureQuality) - 1);
        showAdvancedGraphics();
        playEnterSound();
    });
    controls.BTN_ANTIALIASLEFT->setOnClick([this]() {
        _advancedGraphics.fxaa = false;
        showAdvancedGraphics();
        playEnterSound();
    });
    controls.BTN_ANTIALIASRIGHT->setOnClick([this]() {
        _advancedGraphics.fxaa = true;
        showAdvancedGraphics();
        playEnterSound();
    });
    controls.BTN_ANISOTROPYLEFT->setOnClick([this]() {
        --_advancedGraphics.start.anisotropicFiltering;
        showAdvancedGraphics();
        playEnterSound();
    });
    controls.BTN_ANISOTROPYRIGHT->setOnClick([this]() {
        ++_advancedGraphics.start.anisotropicFiltering;
        showAdvancedGraphics();
        playEnterSound();
    });
    controls.CB_SOFTSHADOWS->setOnClick([this]() {
        _advancedGraphics.softShadows = !_advancedGraphics.softShadows;
        showAdvancedGraphics();
    });
    controls.CB_VSYNC->setOnClick([this]() {
        _advancedGraphics.vsync = !_advancedGraphics.vsync;
        showAdvancedGraphics();
    });
    controls.SLI_GUISCALE->setOnValueChanged([this](int step) {
        _advancedGraphics.start.guiScale = kMinGUIScale + step * kGUIScaleStep;
        _advancedGraphicsControls.LBL_GUISCALE->setTextMessage(guiScaleLabel(step));
    });

    // Each option is described as it gains focus.
    auto describeOnFocus = [](const std::shared_ptr<Control> &control, std::function<void()> describe) {
        control->setOnSelectionChanged([describe = std::move(describe)](bool selected) {
            if (selected) {
                describe();
            }
        });
    };
    describeOnFocus(controls.BTN_TEXQUAL, [this, tsl]() {
        describeForNextStart(*_advancedGraphicsControls.LB_DESC, tsl ? kTextureQualityDescriptionStrRefTSL : kTextureQualityDescriptionStrRef);
    });
    describeOnFocus(controls.BTN_ANTIALIAS, [this]() {
        describe(*_advancedGraphicsControls.LB_DESC, kAntiAliasingDescription);
    });
    describeOnFocus(controls.BTN_ANISOTROPY, [this, tsl]() {
        describeForNextStart(*_advancedGraphicsControls.LB_DESC, tsl ? kAnisotropyDescriptionStrRefTSL : kAnisotropyDescriptionStrRef);
    });
    describeOnFocus(controls.CB_SOFTSHADOWS, [this, tsl]() {
        describe(*_advancedGraphicsControls.LB_DESC, tsl ? kSoftShadowsDescriptionStrRefTSL : kSoftShadowsDescriptionStrRef);
    });
    describeOnFocus(controls.CB_VSYNC, [this, tsl]() {
        describe(*_advancedGraphicsControls.LB_DESC, tsl ? kVSyncDescriptionStrRefTSL : kVSyncDescriptionStrRef);
    });
    controls.SLI_GUISCALE->setOnSelectionChanged([this](bool selected) {
        _advancedGraphicsControls.SLI_GUISCALE->setThumbPulsing(selected);
        if (selected) {
            describeForNextStart(*_advancedGraphicsControls.LB_DESC, kGUIScaleDescription);
        }
    });

    controls.BTN_DEFAULT->setOnClick([this]() {
        const graphics::GraphicsOptions defaults;
        _advancedGraphics.fxaa = defaults.fxaa;
        _advancedGraphics.softShadows = defaults.softShadows;
        _advancedGraphics.vsync = defaults.vsync;
        _advancedGraphics.start.textureQuality = defaults.textureQuality;
        _advancedGraphics.start.anisotropicFiltering = defaults.anisotropicFiltering;
        _advancedGraphics.start.guiScale = defaults.guiScale;
        showAdvancedGraphics();
    });
    // OK, like Escape, keeps the changes; Cancel drops them.
    controls.BTN_BACK->setOnClick([this]() {
        keepAdvancedGraphics();
    });
    controls.BTN_CANCEL->setOnClick([this]() {
        closeModalPanel();
    });
}

// The options the running game can change apply at once, Soft Shadows
// bringing shadows with them, and the rest are kept for the next start.
void OptionsMenu::keepAdvancedGraphics() {
    auto &options = _game.options().graphics;
    options.fxaa = _advancedGraphics.fxaa;
    options.softShadows = _advancedGraphics.softShadows;
    if (_advancedGraphics.softShadows) {
        options.shadows = true;
    }
    options.vsync = _advancedGraphics.vsync;
    _advancedGraphics.start.save(_game.options().game.configurationPath);
    showGraphicsOptions();
    closeModalPanel();
}

void OptionsMenu::addInterfaceSizeSlider() {
    const auto gff = _services.resource.gffs.get(guiResRef("optgraphics"), ResType::Gui);
    if (!gff) {
        throw ResourceNotFoundException("GUI not found: " + guiResRef("optgraphics"));
    }
    const auto graphicsLayout = resource::generated::parseGUI(*gff);
    auto layoutOf = [&graphicsLayout](const std::string &tag) {
        auto control = std::find_if(graphicsLayout.CONTROLS.begin(), graphicsLayout.CONTROLS.end(), [&tag](const auto &control) {
            return control.TAG == tag;
        });
        if (control == graphicsLayout.CONTROLS.end()) {
            throw ResourceNotFoundException("GUI control not found: " + tag);
        }
        return *control;
    };
    auto label = layoutOf("LBL_GAMMA");
    auto slider = layoutOf("SLI_GAMMA");
    const auto &lastRow = _advancedGraphicsControls.CB_VSYNC->authoredExtent();
    const int sliderOffset = slider.EXTENT.TOP - label.EXTENT.TOP;

    // The row is the gamma row's layout under the last row of this page, with
    // an ID of this page's own and links among this page's controls: the
    // label takes no keys, and the slider sits between V-Sync and what
    // V-Sync led down to.
    const int sliderId {_advancedGraphicsGUI->unusedControlId()};
    auto &vsync = *_advancedGraphicsControls.CB_VSYNC;
    const int belowId {vsync.moveTo(Control::MoveDirection::Down)};
    label.ID = -1;
    label.MOVETO = resource::generated::GUI_CONTROLS_MOVETO();
    slider.ID = sliderId;
    slider.MOVETO = resource::generated::GUI_CONTROLS_MOVETO();
    slider.MOVETO.UP = vsync.id();
    slider.MOVETO.DOWN = belowId;

    label.TAG = "LBL_GUISCALE";
    label.EXTENT.TOP = lastRow.top + lastRow.height + kGUIScaleRowGap;
    label.TEXT->STRREF = static_cast<uint32_t>(-1);
    label.TEXT->TEXT = guiScaleLabel(kGUIScaleSteps);
    slider.TAG = "SLI_GUISCALE";
    slider.EXTENT.TOP = label.EXTENT.TOP + sliderOffset;
    slider.MAXVALUE = kGUIScaleSteps;
    slider.CURVALUE = kGUIScaleSteps;

    auto labelControl = std::shared_ptr<Control>(_advancedGraphicsGUI->newControl(ControlType::Label, label.TAG));
    labelControl->load(label);
    _advancedGraphicsGUI->addControlToFront(labelControl, IGUI::ControlCoordinates::Authored);
    auto sliderControl = std::shared_ptr<Control>(_advancedGraphicsGUI->newControl(ControlType::Slider, slider.TAG));
    sliderControl->load(slider);
    _advancedGraphicsGUI->addControlToFront(sliderControl, IGUI::ControlCoordinates::Authored);
    _advancedGraphicsControls.LBL_GUISCALE = std::static_pointer_cast<Label>(labelControl);
    _advancedGraphicsControls.SLI_GUISCALE = std::static_pointer_cast<Slider>(sliderControl);

    vsync.setMoveTo(Control::MoveDirection::Down, sliderId);
    // Without a link down from V-Sync, or an ID of its own, nothing below
    // leads up to it.
    if (belowId < 0 || vsync.id() < 0) {
        return;
    }
    // What V-Sync led down to leads up to the slider in its place.
    const auto below = _advancedGraphicsGUI->findControlById(belowId);
    if (below && below->get().moveTo(Control::MoveDirection::Up) == vsync.id()) {
        below->get().setMoveTo(Control::MoveDirection::Up, sliderId);
    }
}

void OptionsMenu::openAdvancedGraphicsPanel() {
    const auto &options = _game.options().graphics;
    _advancedGraphics.fxaa = options.fxaa;
    _advancedGraphics.softShadows = options.softShadows;
    _advancedGraphics.vsync = options.vsync;
    _advancedGraphics.start = StartGraphicsOptions::load(_game.options().game.configurationPath, options);
    // The page offers the levels it names; a configured anisotropy beyond
    // them shows as the nearest.
    auto &anisotropy = _advancedGraphics.start.anisotropicFiltering;
    anisotropy = std::clamp(anisotropy, 0, kAnisotropyLevels - 1);
    showAdvancedGraphics();
    openFocusedPage(_advancedGraphicsGUI, *_advancedGraphicsControls.BTN_ANTIALIAS, {},
                    [this] { keepAdvancedGraphics(); });
}

void OptionsMenu::showAdvancedGraphics() {
    const auto &controls = _advancedGraphicsControls;
    const auto &choices = _advancedGraphics;
    const bool tsl = _game.isTSL();
    auto &strings = _services.resource.strings;
    auto showLevel = [](Button &name, Button &left, Button &right, const std::string &text, int level, int levels) {
        name.setTextMessage(text);
        left.setVisible(level > 0);
        right.setVisible(level < levels - 1);
    };

    const int quality = textureQualityLevel(choices.start.textureQuality);
    showLevel(*controls.BTN_TEXQUAL, *controls.BTN_TEXQUALLEFT, *controls.BTN_TEXQUALRIGHT,
              strings.getText((tsl ? kTextureQualityNameStrRefsTSL : kTextureQualityNameStrRefs).at(quality)),
              quality, kTextureQualityLevels);
    showLevel(*controls.BTN_ANTIALIAS, *controls.BTN_ANTIALIASLEFT, *controls.BTN_ANTIALIASRIGHT,
              choices.fxaa ? kFXAAName : strings.getText(tsl ? kNoAntiAliasingStrRefTSL : kNoAntiAliasingStrRef),
              choices.fxaa ? 1 : 0, 2);
    const int anisotropy = choices.start.anisotropicFiltering;
    showLevel(*controls.BTN_ANISOTROPY, *controls.BTN_ANISOTROPYLEFT, *controls.BTN_ANISOTROPYRIGHT,
              strings.getText((tsl ? kAnisotropyNameStrRefsTSL : kAnisotropyNameStrRefs).at(anisotropy)),
              anisotropy, kAnisotropyLevels);
    controls.CB_SOFTSHADOWS->setOn(choices.softShadows);
    controls.CB_VSYNC->setOn(choices.vsync);
    const int step = guiScaleStep(choices.start.guiScale);
    controls.SLI_GUISCALE->setValue(step);
    controls.LBL_GUISCALE->setTextMessage(guiScaleLabel(controls.SLI_GUISCALE->value()));
}

// Sound

static constexpr int kMusicVolumeDescriptionStrRef = 42311;
static constexpr int kVoiceVolumeDescriptionStrRef = 42312;
static constexpr int kSoundVolumeDescriptionStrRef = 42313;
static constexpr int kMovieVolumeDescriptionStrRef = 47921;
// KotOR's Default gives movies all of their volume; TSL's the others' level.
static constexpr int kK1DefaultMovieVolume = 100;

void OptionsMenu::loadSoundPanel() {
    _soundGUI = loadPage("optsound");
    followKeyboard(*_soundGUI, {"BTN_BACK", "BTN_DEFAULT"});
    auto find = [this](const std::string &tag) { return _soundGUI->findControl(tag); };
    auto &controls = _soundControls;
    controls.BTN_ADVANCED = std::static_pointer_cast<Button>(find("BTN_ADVANCED"));
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    controls.SLI_FX = std::static_pointer_cast<Slider>(find("SLI_FX"));
    controls.SLI_MOVIE = std::static_pointer_cast<Slider>(find("SLI_MOVIE"));
    controls.SLI_MUSIC = std::static_pointer_cast<Slider>(find("SLI_MUSIC"));
    controls.SLI_VO = std::static_pointer_cast<Slider>(find("SLI_VO"));

    // A volume follows its slider as it moves, sounds already playing
    // included, and describes itself when the slider gains focus.
    const std::array<std::tuple<std::shared_ptr<Slider>, AudioType, int>, 4> sliders {{
        {controls.SLI_MUSIC, AudioType::Music, kMusicVolumeDescriptionStrRef},
        {controls.SLI_VO, AudioType::Voice, kVoiceVolumeDescriptionStrRef},
        {controls.SLI_FX, AudioType::Sound, kSoundVolumeDescriptionStrRef},
        {controls.SLI_MOVIE, AudioType::Movie, kMovieVolumeDescriptionStrRef},
    }};
    for (const auto &[slider, type, strRef] : sliders) {
        slider->setOnValueChanged([this, type = type](int value) {
            _services.audio.mixer.setVolume(type, value);
        });
        slider->setOnSelectionChanged([this, slider = slider.get(), strRef = strRef](bool selected) {
            slider->setThumbPulsing(selected);
            if (selected) {
                describe(*_soundControls.LB_DESC, strRef);
            }
        });
    }

    controls.BTN_ADVANCED->setOnClick([this]() {
        openAdvancedSoundPanel();
    });
    controls.BTN_DEFAULT->setOnClick([this]() {
        const AudioOptions defaults;
        auto &mixer = _services.audio.mixer;
        mixer.setVolume(AudioType::Music, defaults.musicVolume);
        mixer.setVolume(AudioType::Voice, defaults.voiceVolume);
        mixer.setVolume(AudioType::Sound, defaults.soundVolume);
        mixer.setVolume(AudioType::Movie, _game.isTSL() ? defaults.movieVolume : kK1DefaultMovieVolume);
        showVolumes();
    });
    controls.BTN_BACK->setOnClick([this]() {
        closeModalPanel();
    });
}

void OptionsMenu::openSoundPanel() {
    showVolumes();
    openFocusedPage(_soundGUI, *_soundControls.SLI_MUSIC);
}

void OptionsMenu::showVolumes() {
    const auto &options = _game.options().audio;
    _soundControls.SLI_MUSIC->setValue(options.musicVolume);
    _soundControls.SLI_VO->setValue(options.voiceVolume);
    _soundControls.SLI_FX->setValue(options.soundVolume);
    _soundControls.SLI_MOVIE->setValue(options.movieVolume);
}

// Advanced sound

// The talk tables describe this row as a choice of Creative EAX versions, so
// the page has text of its own.
static const std::string kEnvironmentalEffectsName {"Environmental Effects"};
static const std::string kEnvironmentalEffectsDescription {
    "Environmental Effects\n\n"
    "Reverb: each room gives the sounds in it an echo of its own.\n"
    "Muffling: walls and doors muffle the sounds behind them.\n"
    "Distance: far-off sounds grow duller, not just quieter.\n\n"
    "On: all three.\n"
    "Off: none of them. Far-off sounds still grow quieter."};
// It says "sound setup" as the build can lack the effects extension as well as
// the device.
static const std::string kNoEnvironmentalEffectsNote {"Unavailable: this sound setup has no effects support."};

void OptionsMenu::loadAdvancedSoundPanel() {
    _advancedSoundGUI = loadPage("optsoundadv");
    followKeyboard(*_advancedSoundGUI, {"BTN_BACK", "BTN_DEFAULT", "BTN_CANCEL"});
    auto find = [this](const std::string &tag) { return _advancedSoundGUI->findControl(tag); };
    auto &controls = _advancedSoundControls;
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_CANCEL = std::static_pointer_cast<Button>(find("BTN_CANCEL"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    // The layout's top row, Force Software's checkbox, holds the switch.
    controls.CB_ENVEFFECTS = std::static_pointer_cast<ToggleButton>(find("CB_FORCESOFTWARE"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    showCheckBoxes(*_advancedSoundGUI);

    // The EAX level row has no job. TSL's arrow keys stop on hidden controls
    // but pass over disabled ones.
    for (const auto &tag : {"BTN_EAX", "BTN_EAXLEFT", "BTN_EAXRIGHT"}) {
        const auto control = find(tag);
        control->setVisible(false);
        control->setDisabled(true);
    }

    controls.CB_ENVEFFECTS->setTextMessage(kEnvironmentalEffectsName);
    controls.CB_ENVEFFECTS->setOnClick([this]() {
        _environmentalEffects = !_environmentalEffects;
        showAdvancedSound();
    });
    controls.CB_ENVEFFECTS->setOnSelectionChanged([this](bool selected) {
        if (selected) {
            describe(*_advancedSoundControls.LB_DESC, kEnvironmentalEffectsDescription);
        }
    });
    controls.BTN_DEFAULT->setOnClick([this]() {
        _environmentalEffects = AudioOptions().environmentalEffects;
        showAdvancedSound();
    });
    // OK, like Escape, keeps the page's choice; Cancel drops it.
    controls.BTN_BACK->setOnClick([this]() {
        keepAdvancedSound();
    });
    controls.BTN_CANCEL->setOnClick([this]() {
        closeModalPanel();
    });
}

void OptionsMenu::openAdvancedSoundPanel() {
    _environmentalEffects = _game.options().audio.environmentalEffects;
    showAdvancedSound();
    // A disabled checkbox never takes focus, so the page says why as it opens.
    auto keep = [this] { keepAdvancedSound(); };
    if (_game.environmentalEffectsAvailable()) {
        openFocusedPage(_advancedSoundGUI, *_advancedSoundControls.CB_ENVEFFECTS, {}, std::move(keep));
    } else {
        _advancedSoundGUI->clearActiveControl();
        openModalPanel(_advancedSoundGUI, {}, std::move(keep));
        describe(*_advancedSoundControls.LB_DESC,
                 std::string(kEnvironmentalEffectsDescription) + "\n\n" + kNoEnvironmentalEffectsNote);
    }
}

void OptionsMenu::keepAdvancedSound() {
    _game.setEnvironmentalEffects(_environmentalEffects);
    closeModalPanel();
}

void OptionsMenu::showAdvancedSound() {
    auto &effects = *_advancedSoundControls.CB_ENVEFFECTS;
    // Where the device renders no effects, the box shows them off, as they
    // are heard, and takes no clicks.
    const bool available = _game.environmentalEffectsAvailable();
    effects.setOn(_environmentalEffects && available);
    effects.setDisabled(!available);
    const glm::vec3 disabledColor = _game.isTSL() ? kTSLColorDisabledText : kK1ColorDisabledText;
    effects.showAsCheckBox(available ? checkBoxColor(_game.isTSL()) : disabledColor, checkBoxHilightColor(_game.isTSL()));
}

// Mouse

static constexpr int kMouseSensitivityDescriptionStrRef = 48013;
static constexpr int kMouseSensitivityDescriptionStrRefTSL = 48721;
static constexpr int kReverseButtonsDescriptionStrRef = 48450;
static constexpr int kReverseButtonsDescriptionStrRefTSL = 48722;

void OptionsMenu::loadMousePanel() {
    _mouseGUI = loadPage("optmouse");
    followKeyboard(*_mouseGUI, {"BTN_BACK", "BTN_DEFAULT"});
    auto find = [this](const std::string &tag) { return _mouseGUI->findControl(tag); };
    auto &controls = _mouseControls;
    controls.BTN_BACK = std::static_pointer_cast<Button>(find("BTN_BACK"));
    controls.BTN_DEFAULT = std::static_pointer_cast<Button>(find("BTN_DEFAULT"));
    controls.CB_REVBUTTONS = std::static_pointer_cast<ToggleButton>(find("CB_REVBUTTONS"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    controls.SLI_MOUSESEN = std::static_pointer_cast<Slider>(find("SLI_MOUSESEN"));
    showCheckBoxes(*_mouseGUI);

    // The sensitivity and the reversed buttons change at once; the
    // configuration is written when the options close.
    controls.SLI_MOUSESEN->setOnValueChanged([this](int value) {
        _game.options().game.mouse.sensitivity = value;
    });
    const bool tsl = _game.isTSL();
    const int descriptionStrRef = tsl ? kMouseSensitivityDescriptionStrRefTSL : kMouseSensitivityDescriptionStrRef;
    controls.SLI_MOUSESEN->setOnSelectionChanged([this, descriptionStrRef](bool selected) {
        _mouseControls.SLI_MOUSESEN->setThumbPulsing(selected);
        if (selected) {
            describe(*_mouseControls.LB_DESC, descriptionStrRef);
        }
    });
    controls.CB_REVBUTTONS->setOnClick([this]() {
        _mouseControls.CB_REVBUTTONS->toggle();
        _game.setReverseMouseButtons(_mouseControls.CB_REVBUTTONS->isOn());
    });
    const int reverseStrRef = tsl ? kReverseButtonsDescriptionStrRefTSL : kReverseButtonsDescriptionStrRef;
    controls.CB_REVBUTTONS->setOnSelectionChanged([this, reverseStrRef](bool selected) {
        if (selected) {
            describe(*_mouseControls.LB_DESC, reverseStrRef);
        }
    });
    controls.BTN_DEFAULT->setOnClick([this]() {
        const MouseOptions defaults;
        _game.options().game.mouse.sensitivity = defaults.sensitivity;
        _game.setReverseMouseButtons(defaults.reverseButtons);
        showMouseOptions();
    });
    controls.BTN_BACK->setOnClick([this]() {
        closeModalPanel();
    });
}

void OptionsMenu::openMousePanel() {
    showMouseOptions();
    openFocusedPage(_mouseGUI, *_mouseControls.SLI_MOUSESEN);
}

void OptionsMenu::showMouseOptions() {
    const auto &mouse = _game.options().game.mouse;
    _mouseControls.SLI_MOUSESEN->setValue(mouse.sensitivity);
    _mouseControls.CB_REVBUTTONS->setOn(mouse.reverseButtons);
}

// Keyboard configuration

// The page shows the two-key rows, each A row before its B row, then the
// single-key rows, of the input events the title knows.
static constexpr int kKeymapTwoKeyRows = InputEvents::lastTwoKey - InputEvents::firstTwoKey + 1;
// A row's key is drawn in a box this wide at the row's right end, this far
// from the row's name, in the list's authored pixels.
static constexpr int kKeymapKeyBoxWidth = 195;
// It is wider while it names a controller's button as well.
static constexpr int kKeymapKeyAndButtonBoxWidth = 240;
static constexpr int kKeymapKeyBoxGap = 2;

void OptionsMenu::loadKeymapPanel() {
    _keymapGUI = loadPage("optkeymapping");
    // The filters never take the keyboard.
    followKeyboard(*_keymapGUI, {"BTN_Filter_Move", "BTN_Filter_Game", "BTN_Filter_Mini"});
    auto find = [this](const std::string &tag) { return _keymapGUI->findControl(tag); };
    auto &controls = _keymapControls;
    controls.BTN_Accept = std::static_pointer_cast<Button>(find("BTN_Accept"));
    controls.BTN_Cancel = std::static_pointer_cast<Button>(find("BTN_Cancel"));
    controls.BTN_Default = std::static_pointer_cast<Button>(find("BTN_Default"));
    controls.BTN_Filter_Game = std::static_pointer_cast<Button>(find("BTN_Filter_Game"));
    controls.BTN_Filter_Mini = std::static_pointer_cast<Button>(find("BTN_Filter_Mini"));
    controls.BTN_Filter_Move = std::static_pointer_cast<Button>(find("BTN_Filter_Move"));
    controls.LST_EventList = std::static_pointer_cast<ListBox>(find("LST_EventList"));
    _keymapFilterColors = {controls.BTN_Filter_Move->text().color, controls.BTN_Filter_Game->text().color,
                           controls.BTN_Filter_Mini->text().color};

    // Choosing a filter ends a binding.
    controls.BTN_Filter_Move->setOnClick([this]() {
        captureKeymapKey(std::nullopt);
        showKeymapFilter(0, true);
    });
    controls.BTN_Filter_Game->setOnClick([this]() {
        captureKeymapKey(std::nullopt);
        showKeymapFilter(1, true);
    });
    controls.BTN_Filter_Mini->setOnClick([this]() {
        captureKeymapKey(std::nullopt);
        showKeymapFilter(2, true);
    });
    // A click or Return on a row that can change binds the next key to it; a
    // click on another row ends the binding before it.
    auto &list = *controls.LST_EventList;
    list.setOnSelectedItemChanged([this](int) {
        captureKeymapKey(std::nullopt);
    });
    list.setOnItemClick([this](const std::string &tag) {
        const size_t row = static_cast<size_t>(std::stoi(tag));
        if (!_keymapRows.at(row).fixed) {
            captureKeymapKey(row);
        }
    });
    // A row's tooltip is its description; the wait starts again on each row
    // the pointer moves onto.
    list.setOnPointedItemChanged([this](int index) {
        std::string text;
        if (index >= 0 && index < static_cast<int>(_keymapShown.size())) {
            text = _services.resource.strings.getText(_keymapRows[_keymapShown[static_cast<size_t>(index)]].descriptionStrRef);
        }
        _keymapControls.LST_EventList->setTooltip(std::move(text));
        _services.gui.guis.tooltip().restart();
    });
    // Default gives every row that can change the keymap's key and, while a
    // controller is connected, its first button; Accept keeps the changes and
    // Cancel drops them.
    controls.BTN_Default->setOnClick([this]() {
        for (size_t i = 0; i < _keymapRows.size(); ++i) {
            auto &row = _keymapRows[i];
            if (row.fixed) {
                continue;
            }
            setKeymapRow(row, row.takesKey ? _game.keymapDefaultKey(row.label) : 0,
                         _game.isControllerConnected() ? Game::keymapDefaultButton(row.label) : row.button);
            row.touched = true;
        }
        for (size_t i = 0; i < _keymapShown.size(); ++i) {
            showKeymapRow(_keymapShown[i]);
        }
    });
    controls.BTN_Accept->setOnClick([this]() {
        acceptKeymap();
    });
    controls.BTN_Cancel->setOnClick([this]() {
        closeModalPanel();
    });
}

void OptionsMenu::openKeymapPanel() {
    readKeymapRows();
    auto &controls = _keymapControls;
    // A row is twice as high as its text, in the font now chosen, and its
    // frame.
    auto &list = *controls.LST_EventList;
    const auto &proto = list.protoItem();
    list.setItemHeight(2 * (proto.idealTextHeight(1) + std::max(proto.borderDimension(), proto.hilightDimension())));
    controls.BTN_Filter_Move->setTextColor(_keymapFilterColors[0]);
    controls.BTN_Filter_Game->setTextColor(_keymapFilterColors[1]);
    controls.BTN_Filter_Mini->setTextColor(_keymapFilterColors[2]);
    showKeymapFilter(0, false);
    // The page enters the control under the pointer as it opens, and then
    // its list holds the keyboard. Closing the page, by Cancel, Escape or
    // leaving the options, ends a binding.
    _keymapGUI->clearActiveControl();
    openModalPanel(_keymapGUI, [this]() {
        captureKeymapKey(std::nullopt);
    });
    _keymapGUI->setActiveControl(list);
}

// The events of the action menus, which a controller's buttons alone make.
static bool isActionMenuRow(const std::string &label) {
    static const std::set<std::string> kLabels {"action246", "action247", "action248", "action249", "action250"};
    return kLabels.count(label) != 0;
}

// A row shows unless it is disabled, or neither can be remapped nor must be
// shown; one that must be shown is fixed, whether or not it can be remapped.
// The action menus' rows are read disabled or not, for a controller's buttons.
void OptionsMenu::readKeymapRows() {
    _keymapRows.clear();
    auto keymap = _services.resource.twoDas.get("keymap");
    if (!keymap) {
        return;
    }
    std::vector<std::string> labels;
    for (int i = 0; i < kKeymapTwoKeyRows; ++i) {
        const std::string event = std::to_string(InputEvents::firstTwoKey + i);
        labels.push_back("action" + event + "a");
        labels.push_back("action" + event + "b");
    }
    const int lastSingle = _game.isTSL() ? InputEvents::lastMappedTSL : InputEvents::lastMappedK1;
    for (int event = InputEvents::firstMapped; event <= lastSingle; ++event) {
        labels.push_back("action" + std::to_string(event));
    }
    for (const auto &label : labels) {
        const int index = keymap->indexByLabel(label);
        if (index == -1) {
            continue;
        }
        const bool remappable = keymap->getInt(index, "remappable", 0) != 0;
        const bool forceDisplay = keymap->getInt(index, "forcedisplay", 0) != 0;
        const bool enabled = keymap->getInt(index, "disabled", 0) != 1;
        if ((!remappable && !forceDisplay) || (!enabled && !isActionMenuRow(label))) {
            continue;
        }
        KeymapRow row;
        row.label = label;
        row.takesKey = enabled;
        row.filter = keymap->getInt(index, "page", 0);
        row.sortPosition = keymap->getInt(index, "sortpos", -1);
        row.nameStrRef = keymap->getInt(index, "actionstrref", -1);
        row.descriptionStrRef = keymap->getInt(index, "descstrref", -1);
        // Rows that share an input class cannot share a key.
        row.inputClasses = Game::inputClassesOfRow(*keymap, index);
        row.buttonClasses = Game::buttonClassesOfRow(*keymap, label);
        row.fixed = forceDisplay;
        row.originalKey = enabled ? _game.keymapRowKey(label) : 0;
        row.key = row.originalKey;
        row.originalButton = _game.keymapRowButton(label);
        row.button = row.originalButton;
        _keymapRows.push_back(std::move(row));
    }
}

// The filter's rows go in their sort order, rows that sort alike in the order
// read. The chosen filter is drawn in KotOR's yellow or TSL's highlight; once
// a filter has been chosen, the others are drawn in KotOR's blue or TSL's text
// colour.
void OptionsMenu::showKeymapFilter(int filter, bool chosenByPlayer) {
    const bool tsl = _game.isTSL();
    const glm::vec3 chosen {tsl ? kTSLColorNewHighlight : kGUIColorHilight};
    const glm::vec3 other {tsl ? kTSLColorNewText : kK1ColorStandardBlue};
    auto &controls = _keymapControls;
    const std::array<Button *, 3> buttons {controls.BTN_Filter_Move.get(), controls.BTN_Filter_Game.get(), controls.BTN_Filter_Mini.get()};
    for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
        if (i == filter) {
            buttons[static_cast<size_t>(i)]->setTextColor(chosen);
            _keymapGUI->setChosenControl(*buttons[static_cast<size_t>(i)]);
        } else if (chosenByPlayer) {
            buttons[static_cast<size_t>(i)]->setTextColor(other);
        }
    }

    // A row that takes no key shows while a controller is connected.
    _keymapFilter = filter;
    _keymapForController = _game.isControllerConnected();
    _keymapShown.clear();
    for (size_t i = 0; i < _keymapRows.size(); ++i) {
        if (_keymapRows[i].filter == filter && (_keymapRows[i].takesKey || _keymapForController)) {
            _keymapShown.push_back(i);
        }
    }
    std::stable_sort(_keymapShown.begin(), _keymapShown.end(), [this](size_t a, size_t b) {
        return _keymapRows[a].sortPosition < _keymapRows[b].sortPosition;
    });
    // The rows go, and the description of the one the pointer was on with them.
    auto &list = *controls.LST_EventList;
    list.clearItems();
    list.setTooltip({});
    for (size_t row : _keymapShown) {
        list.addItem(keymapItem(row));
    }
}

void OptionsMenu::setKeymapRow(KeymapRow &row, int key, std::optional<input::KeyCode> button) {
    row.key = key;
    row.button = button;
    row.changed = row.key != row.originalKey || row.button != row.originalButton;
}

// The key comes first and the button after it. A row with a button alone has a
// dash for its key.
std::string OptionsMenu::keymapKeyText(const KeymapRow &row) const {
    const auto button = row.button ? _game.buttonName(*row.button) : std::nullopt;
    if (!button) {
        return _game.keyName(row.key);
    }
    return (row.key != 0 ? _game.keyName(row.key) : "-") + " / " + *button;
}

// A row names its action, and its key in a box at its right end, "None Set"
// for none. Once its key has been set or its binding ended, a changed row is
// framed in KotOR's purple or TSL's bonus colour and another in KotOR's blue or
// TSL's green; a fixed row is otherwise framed grey with its name dimmed. The row
// being bound frames its key in KotOR's yellow or TSL's highlight, pulsing.
ListBox::Item OptionsMenu::keymapItem(size_t index) const {
    const auto &row = _keymapRows[index];
    const bool tsl = _game.isTSL();
    ListBox::Item item;
    item.tag = std::to_string(index);
    item.text = _services.resource.strings.getText(row.nameStrRef);
    ListBox::Item::SideBox box;
    box.text = keymapKeyText(row);
    box.width = _keymapForController ? kKeymapKeyAndButtonBoxWidth : kKeymapKeyBoxWidth;
    box.gap = kKeymapKeyBoxGap;
    std::optional<glm::vec3> frame;
    if (row.touched) {
        frame = row.changed ? (tsl ? kTSLColorNewBonus : kColorPurple) : (tsl ? kTSLColorNewGreen : kK1ColorStandardBlue);
        item.borderColor = frame;
        box.borderColor = frame;
    } else if (row.fixed) {
        item.borderColor = kColorDisabledIcon;
    }
    if (row.fixed) {
        item.textColor = tsl ? kTSLColorDisabledText : kK1ColorDisabledText;
        item.hilightColor = kColorDisabledIcon;
    }
    if (_keymapCapture == index) {
        box.borderColor = tsl ? kTSLColorNewHighlight : kGUIColorHilight;
        box.pulsing = true;
    }
    item.sideBox = std::move(box);
    return item;
}

void OptionsMenu::showKeymapRow(size_t row) {
    const auto shown = std::find(_keymapShown.begin(), _keymapShown.end(), row);
    if (shown == _keymapShown.end()) {
        return;
    }
    auto item = keymapItem(row);
    _keymapControls.LST_EventList->updateItem(static_cast<int>(shown - _keymapShown.begin()), [&item](ListBox::Item &listed) {
        listed.borderColor = item.borderColor;
        listed.textColor = item.textColor;
        listed.hilightColor = item.hilightColor;
        listed.sideBox = std::move(item.sideBox);
    });
}

// While a row is being bound every keyboard key and controller's button goes to
// it, and the pointer leaves it chosen until another row is clicked. A row stops
// being bound once a key is set, Escape or Start is pressed, another row or a
// filter is clicked, a controller comes or goes or the page closes, and then
// shows whether it changed.
void OptionsMenu::captureKeymapKey(std::optional<size_t> row) {
    if (_keymapCapture && _keymapCapture != row) {
        const size_t previous = *_keymapCapture;
        _keymapCapture.reset();
        _keymapRows[previous].touched = true;
        showKeymapRow(previous);
    }
    _keymapCapture = row;
    _keymapControls.LST_EventList->setSelectionMode(row ? ListBox::SelectionMode::OnClick : ListBox::SelectionMode::OnHover);
    if (!row) {
        _game.stopCapturingKeys();
        return;
    }
    _game.captureKeys([this](input::KeyCode code) {
        bindCapturedKey(code);
    });
    showKeymapRow(*row);
}

// Escape ends the binding with a click. A key the player may not bind is
// passed over and the binding goes on. Another key is set with a click, and
// leaves every other row with that key that shares an input class with the row
// without one. A controller's button does the same among the buttons, but two
// rows that both had it to begin with may both have it.
void OptionsMenu::bindCapturedKey(input::KeyCode code) {
    if (!_keymapCapture) {
        return;
    }
    if (code == input::KeyCode::Escape) {
        captureKeymapKey(std::nullopt);
        playClickSound();
        return;
    }
    const size_t bound = *_keymapCapture;
    auto &row = _keymapRows[bound];
    const auto key = row.takesKey ? _game.bindableKeyOf(code) : std::nullopt;
    const bool isButton = Game::isBindableButton(code, row.buttonClasses);
    if (!key && !isButton) {
        return;
    }
    const bool hadButton = isButton && Game::keymapDefaultButton(row.label) == code;
    for (size_t i = 0; i < _keymapRows.size(); ++i) {
        auto &other = _keymapRows[i];
        if (i == bound) {
            continue;
        }
        const bool sharesKey = key && other.key == *key && (other.inputClasses & row.inputClasses) != 0;
        const bool sharesButton = isButton && other.button == code && (other.buttonClasses & row.buttonClasses) != 0 &&
                                  !(hadButton && Game::keymapDefaultButton(other.label) == code);
        if (!sharesKey && !sharesButton) {
            continue;
        }
        setKeymapRow(other, sharesKey ? 0 : other.key, sharesButton ? std::nullopt : other.button);
        other.touched = true;
        showKeymapRow(i);
    }
    setKeymapRow(row, key.value_or(row.key), isButton ? std::optional(code) : row.button);
    captureKeymapKey(std::nullopt);
    playClickSound();
}

void OptionsMenu::acceptKeymap() {
    std::map<std::string, int> keys;
    std::map<std::string, std::optional<input::KeyCode>> buttons;
    for (const auto &row : _keymapRows) {
        if (row.fixed) {
            continue;
        }
        if (row.key != row.originalKey) {
            keys[row.label] = row.key;
        }
        if (row.button != row.originalButton) {
            buttons[row.label] = row.button;
        }
    }
    if (!keys.empty() || !buttons.empty()) {
        _game.bindKeymapKeys(keys, buttons);
    }
    closeModalPanel();
}

} // namespace game

} // namespace reone
