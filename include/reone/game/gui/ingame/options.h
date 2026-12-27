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

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "reone/graphics/types.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/control/slider.h"
#include "reone/gui/control/togglebutton.h"

#include "../../gui.h"
#include "../../menupresentation.h"

namespace reone {

namespace game {

/**
 * The options: a front page whose buttons open the option pages. The in-game
 * options are a tab of the in-game menu and add Load Game, Save Game and Exit
 * Game; the main menu's options are a screen of their own. A page opens over
 * the page that opened it and takes the input until it closes.
 */
class OptionsMenu : public GameGUI {
public:
    OptionsMenu(Game &game, ServicesView &services, bool inGame) :
        GameGUI(game, services),
        _inGame(inGame) {
        _resRef = guiResRef(inGame ? "optionsingame" : "optionsmain");
    }

    /** The front page comes up: an option takes the keyboard, the one under the pointer or else the first. */
    void focusFrontPage();
    bool handle(const input::Event &event) override;
    void update(float dt) override;
    /** Leaving the options writes them to the configuration. */
    void clearSelection() override;

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_AUTOPAUSE;
        std::shared_ptr<gui::Button> BTN_FEEDBACK;
        std::shared_ptr<gui::Button> BTN_GAMEPLAY;
        std::shared_ptr<gui::Button> BTN_GRAPHICS;
        std::shared_ptr<gui::Button> BTN_SOUND;
        std::shared_ptr<gui::Label> LBL_TITLE;
        std::shared_ptr<gui::ListBox> LB_DESC;
    };

    /** The buttons only the in-game options have. */
    struct InGameControls {
        std::shared_ptr<gui::Button> BTN_EXIT;
        std::shared_ptr<gui::Button> BTN_LOADGAME;
        std::shared_ptr<gui::Button> BTN_QUIT;
        std::shared_ptr<gui::Button> BTN_SAVEGAME;
    };

    /** The autopause options page, opened from BTN_AUTOPAUSE. */
    struct AutoPauseControls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        std::shared_ptr<gui::ToggleButton> CB_ACTIONMENU;
        std::shared_ptr<gui::ToggleButton> CB_ENDROUND;
        std::shared_ptr<gui::ToggleButton> CB_ENEMYSIGHTED;
        std::shared_ptr<gui::ToggleButton> CB_MINESIGHTED;
        std::shared_ptr<gui::ToggleButton> CB_PARTYKILLED;
        std::shared_ptr<gui::ToggleButton> CB_TRIGGERS;
        std::shared_ptr<gui::ListBox> LB_DETAILS;
    };

    /** The feedback options page, opened from BTN_FEEDBACK. Its rows are built in code, one per option. */
    struct FeedbackControls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        std::shared_ptr<gui::Label> LBL_TITLE;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::ListBox> LB_OPTIONS;
    };

    /** A row of the feedback options page: the option it flips, its name and its description. */
    struct FeedbackRow {
        bool FeedbackOptions::*option {nullptr};
        int nameStrRef {0};
        int descriptionStrRef {0};
    };

    /**
     * The gameplay options page, opened from BTN_GAMEPLAY. The difficulty
     * level, companions levelling up, mouse look, autosave, the reversed
     * minigame axis, combat movement and TSL's reversed in-game axis are
     * handled, and BTN_MOUSE opens the mouse settings; the other options are
     * drawn as laid out.
     */
    struct GameplayControls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        std::shared_ptr<gui::Button> BTN_DIFFICULTY;
        std::shared_ptr<gui::Button> BTN_DIFFLEFT;
        std::shared_ptr<gui::Button> BTN_DIFFRIGHT;
        std::shared_ptr<gui::ToggleButton> CB_AUTOSAVE;
        std::shared_ptr<gui::Button> BTN_MOUSE;
        std::shared_ptr<gui::ToggleButton> CB_DISABLEMOVE;
        std::shared_ptr<gui::ToggleButton> CB_INVERTCAM;
        std::shared_ptr<gui::ToggleButton> CB_LEVELUP;
        std::shared_ptr<gui::ToggleButton> CB_REVERSE;
        /** TSL only. */
        std::shared_ptr<gui::ToggleButton> CB_REVERSE_INGAME;
        std::shared_ptr<gui::Label> LBL_TITLE;
        std::shared_ptr<gui::ListBox> LB_DESC;
    };

    /**
     * The graphics options page, opened from BTN_GRAPHICS. The brightness,
     * shadows and grass are handled, and TSL's Force Speed where the layout
     * has it; the other controls are drawn as laid out.
     */
    struct GraphicsControls {
        std::shared_ptr<gui::Button> BTN_ADVANCED;
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        std::shared_ptr<gui::Button> BTN_RESOLUTION;
        /** TSL only, and only in some of its layouts. */
        std::shared_ptr<gui::ToggleButton> CB_FORCESPEED;
        std::shared_ptr<gui::ToggleButton> CB_GRASS;
        std::shared_ptr<gui::ToggleButton> CB_SHADOWS;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::Slider> SLI_GAMMA;
    };

    /**
     * The screen resolution list, opened from the graphics page's
     * BTN_RESOLUTION: the display modes the game can start in. A click on a
     * row, Return or OK keeps the chosen one for the next start; Cancel and
     * Escape leave the list.
     */
    struct ResolutionControls {
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_OK;
        std::shared_ptr<gui::ListBox> LB_RESOLUTIONS;
    };

    /**
     * The advanced graphics options page, opened from the graphics page's
     * BTN_ADVANCED, with an Interface Size slider below its own rows. Its
     * changes wait for OK (BTN_BACK) or Escape; Cancel drops them. OK applies
     * Anti-aliasing, Soft Shadows and V-Sync at once, and keeps Texture
     * Quality, Anisotropy and Interface Size for the next start. Frame Buffer
     * Effects is drawn as laid out.
     */
    struct AdvancedGraphicsControls {
        std::shared_ptr<gui::Button> BTN_ANISOTROPY;
        std::shared_ptr<gui::Button> BTN_ANISOTROPYLEFT;
        std::shared_ptr<gui::Button> BTN_ANISOTROPYRIGHT;
        std::shared_ptr<gui::Button> BTN_ANTIALIAS;
        std::shared_ptr<gui::Button> BTN_ANTIALIASLEFT;
        std::shared_ptr<gui::Button> BTN_ANTIALIASRIGHT;
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        std::shared_ptr<gui::Button> BTN_TEXQUAL;
        std::shared_ptr<gui::Button> BTN_TEXQUALLEFT;
        std::shared_ptr<gui::Button> BTN_TEXQUALRIGHT;
        std::shared_ptr<gui::ToggleButton> CB_SOFTSHADOWS;
        std::shared_ptr<gui::ToggleButton> CB_VSYNC;
        std::shared_ptr<gui::ListBox> LB_DESC;
        /** The interface size label and slider, which the page's layout lacks. */
        std::shared_ptr<gui::Label> LBL_GUISCALE;
        std::shared_ptr<gui::Slider> SLI_GUISCALE;
    };

    /** The advanced graphics page's choices as it shows them, until OK keeps them. */
    struct AdvancedGraphicsChoices {
        bool fxaa {false};
        bool softShadows {false};
        bool vsync {false};
        /** Texture Quality, Anisotropy and Interface Size, with the display mode the next start keeps. */
        StartGraphicsOptions start;
    };

    /** The sound options page, opened from BTN_SOUND: a volume slider for each kind of audio. */
    struct SoundControls {
        std::shared_ptr<gui::Button> BTN_ADVANCED;
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::Slider> SLI_FX;
        std::shared_ptr<gui::Slider> SLI_MOVIE;
        std::shared_ptr<gui::Slider> SLI_MUSIC;
        std::shared_ptr<gui::Slider> SLI_VO;
    };

    /**
     * The advanced sound options page, opened from the sound page's
     * BTN_ADVANCED: the Environmental Effects switch. Its changes wait for OK
     * (BTN_BACK) or Escape; Cancel drops them.
     */
    struct AdvancedSoundControls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        /** The layout's CB_FORCESOFTWARE. */
        std::shared_ptr<gui::ToggleButton> CB_ENVEFFECTS;
        std::shared_ptr<gui::ListBox> LB_DESC;
    };

    /** The mouse settings page, opened from the gameplay page's BTN_MOUSE: the sensitivity and reversed buttons. */
    struct MouseControls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DEFAULT;
        std::shared_ptr<gui::ToggleButton> CB_REVBUTTONS;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::Slider> SLI_MOUSESEN;
    };

    struct KeymapControls {
        std::shared_ptr<gui::Button> BTN_Accept;
        std::shared_ptr<gui::Button> BTN_Cancel;
        std::shared_ptr<gui::Button> BTN_Default;
        std::shared_ptr<gui::Button> BTN_Filter_Game;
        std::shared_ptr<gui::Button> BTN_Filter_Mini;
        std::shared_ptr<gui::Button> BTN_Filter_Move;
        std::shared_ptr<gui::ListBox> LST_EventList;
    };

    /** A keymap.2da row the keyboard configuration page shows, and the key the page gives it. */
    struct KeymapRow {
        /** The row's label, lower case: "action209", "action280a". */
        std::string label;
        /** The filter that shows the row: movement, game or minigame. */
        int filter {0};
        /** Where the row stands among its filter's. */
        int sortPosition {-1};
        int nameStrRef {-1};
        int descriptionStrRef {-1};
        /** The input classes whose keys the row's key must not share, one bit each. */
        int inputClasses {0};
        /** The same for a controller's button. */
        int buttonClasses {0};
        /** Shown, but its key cannot be changed. */
        bool fixed {false};
        /** A keyboard key can make the row's event; else a controller's button alone. */
        bool takesKey {true};
        /** The key the row has as the page opens, and the key the page gives it, by number; 0 for none. */
        int originalKey {0};
        int key {0};
        /** The same for a controller's button. */
        std::optional<input::KeyCode> originalButton;
        std::optional<input::KeyCode> button;
        bool changed {false};
        /** The row's key was set or its binding ended, so its frames show whether it changed. */
        bool touched {false};
    };

    bool _inGame;
    Controls _controls;
    InGameControls _inGameControls;
    /** The main menu's options' Close button. */
    std::shared_ptr<gui::Button> _mainMenuBack;
    /** The front page's options, first to last. */
    std::vector<std::shared_ptr<gui::Button>> _frontOptions;

    std::shared_ptr<gui::IGUI> _autoPauseGUI;
    AutoPauseControls _autoPauseControls;

    std::shared_ptr<gui::IGUI> _feedbackGUI;
    FeedbackControls _feedbackControls;
    std::vector<FeedbackRow> _feedbackRows;
    /** The row whose description the page shows, or -1 before any. */
    int _feedbackDescribedRow {-1};

    std::shared_ptr<gui::IGUI> _gameplayGUI;
    GameplayControls _gameplayControls;

    std::shared_ptr<gui::IGUI> _graphicsGUI;
    GraphicsControls _graphicsControls;

    std::shared_ptr<gui::IGUI> _resolutionGUI;
    ResolutionControls _resolutionControls;
    /** The modes the resolution list offers, by row. */
    std::vector<graphics::DisplayMode> _displayModes;

    std::shared_ptr<gui::IGUI> _advancedGraphicsGUI;
    AdvancedGraphicsControls _advancedGraphicsControls;
    AdvancedGraphicsChoices _advancedGraphics;

    std::shared_ptr<gui::IGUI> _soundGUI;
    SoundControls _soundControls;

    std::shared_ptr<gui::IGUI> _advancedSoundGUI;
    AdvancedSoundControls _advancedSoundControls;
    /** Whether the advanced sound page has environmental effects on, until OK keeps it. */
    bool _environmentalEffects {false};

    std::shared_ptr<gui::IGUI> _mouseGUI;
    MouseControls _mouseControls;

    std::shared_ptr<gui::IGUI> _keymapGUI;
    KeymapControls _keymapControls;
    std::vector<KeymapRow> _keymapRows;
    /** The filters' text colours in the layout: movement's, game's and minigame's. */
    std::array<glm::vec3, 3> _keymapFilterColors {};
    /** The rows of the filter shown, by list row, as indices into the page's rows. */
    std::vector<size_t> _keymapShown;
    /** The filter shown, and whether its rows were shown with a controller connected. */
    int _keymapFilter {0};
    bool _keymapForController {false};
    /** The row a key is being bound to, as an index into the page's rows. */
    std::optional<size_t> _keymapCapture;

    void onGUILoaded() override;
    /**
     * A click on a checkbox, or on a row of the feedback list, sounds as a
     * checkbox; a click on the resolution list's row, or Return on it, keeps
     * that mode.
     */
    void onClick(const std::string &control) override;
    /** Whether \p control is a checkbox, or a list of them, on the top page. */
    bool isCheckBoxOnTopPage(const std::string &control) const;

    /** Bind the front page's buttons and show each one's description as it gains focus. */
    void loadFrontPage();
    /** Load an option page's layout, failing when the game has none. */
    std::shared_ptr<gui::IGUI> loadPage(const std::string &name);
    /**
     * Opens \p page modally with \p first holding the keyboard, lit and
     * described, and the control under the pointer entered: other than a list,
     * it takes the keyboard in \p first's place where it takes it on hover.
     * \p leave and \p escape are as openModalPanel's.
     */
    void openFocusedPage(std::shared_ptr<gui::IGUI> page, gui::Control &first, std::function<void()> leave = {},
                         std::function<void()> escape = {});
    /**
     * Left or Right steps the level the keyboard holds on the top page, as
     * the level's arrow does: the difficulty, or an advanced graphics level.
     *
     * @return whether a level holds the keyboard
     */
    bool stepFocusedLevel(bool right);
    /** Keep the mode the resolution list has selected for the next start, and leave the list. */
    void keepResolution();
    /** OK on the advanced graphics page: apply and keep its choices, and leave it. */
    void keepAdvancedGraphics();
    /** OK on the advanced sound page: keep its choice, and leave it. */
    void keepAdvancedSound();
    /** Show \p strRef in a page's description box. */
    void describe(gui::ListBox &box, int strRef);
    void describe(gui::ListBox &box, const std::string &text);
    /** Show \p strRef in a page's description box, as the text overload does. */
    void describeForNextStart(gui::ListBox &box, int strRef);
    /** The text, and in an English game the note that the option takes effect at the next start. */
    void describeForNextStart(gui::ListBox &box, const std::string &text);

    /** Load the feedback options page and wire its rows and buttons. */
    void loadFeedbackPanel();
    /** Open the feedback page on the current options, describing its first row. */
    void openFeedbackPanel();
    /** List one row per feedback option, checked when the option is on. */
    void showFeedbackOptions();
    void showFeedbackDescription(int row);

    /** Load the gameplay options page and wire its buttons. */
    void loadGameplayPanel();
    /** Open the gameplay page on the current options, the difficulty holding the keyboard (openFocusedPage). */
    void openGameplayPanel();
    /** Show the difficulty and each checkbox as the options have them. */
    void showGameplayOptions();
    /** Step the difficulty level down or up, within the levels the player can pick. */
    void lowerDifficulty();
    void raiseDifficulty();
    /** Show the difficulty level's name, with an arrow on each side that has a level to step to. */
    void showDifficulty();

    /** Load the autopause options page and wire its checkboxes and buttons. */
    void loadAutoPausePanel();
    /** Open the autopause page on the current options, its first checkbox holding the keyboard (openFocusedPage). */
    void openAutoPausePanel();
    /** The autopause checkbox states become the current options. */
    void keepAutoPauseOptions();
    void showAutoPauseOptions(const AutoPauseOptions &options);

    /** Load the graphics options page and wire its checkboxes and buttons. */
    void loadGraphicsPanel();
    /** Open the graphics page on the current options, the brightness holding the keyboard (openFocusedPage). */
    void openGraphicsPanel();
    void showGraphicsOptions();

    /** Load the screen resolution list and wire its buttons. */
    void loadResolutionPanel();
    /** Open the list on the display's modes, the one the game starts in chosen. */
    void openResolutionPanel();

    /** Load the advanced graphics options page and wire its controls. */
    void loadAdvancedGraphicsPanel();
    /** Add the Interface Size label and slider below the page's last row, drawn as the graphics page's Brightness. */
    void addInterfaceSizeSlider();
    /** Open the advanced graphics page on the current options, Anti-aliasing holding the keyboard (openFocusedPage). */
    void openAdvancedGraphicsPanel();
    /** Show the page's choices: each level's name between its arrows, the checkboxes and the slider. */
    void showAdvancedGraphics();

    /** Load the sound options page and wire its sliders and buttons. */
    void loadSoundPanel();
    /** Open the sound page on the current volumes, the music volume holding the keyboard (openFocusedPage). */
    void openSoundPanel();
    void showVolumes();

    /** Load the advanced sound options page and wire its controls. */
    void loadAdvancedSoundPanel();
    /**
     * Open the advanced sound page on the current options, the environmental
     * effects holding the keyboard (openFocusedPage), or where the device renders
     * none, described with the reason.
     */
    void openAdvancedSoundPanel();
    /**
     * Show the environmental effects as the page holds them. Where the device
     * renders none, the checkbox is off and disabled.
     */
    void showAdvancedSound();

    /** Load the mouse settings page and wire its slider and buttons. */
    void loadMousePanel();
    /** Open the mouse page on the current options, the sensitivity holding the keyboard (openFocusedPage). */
    void openMousePanel();
    void showMouseOptions();

    /** Load the keyboard configuration page and wire its filters, rows and buttons. */
    void loadKeymapPanel();
    /** Open the keyboard configuration page on the keys bound now, on its movement filter. */
    void openKeymapPanel();
    /** Read the rows the page shows, with their keys now. */
    void readKeymapRows();
    /** Show a filter's rows, its button lit, and the others unlit when \p chosenByPlayer. */
    void showKeymapFilter(int filter, bool chosenByPlayer);
    /** Draw a page row's list row again: its key, its frames and its key's frame. */
    void showKeymapRow(size_t row);
    /** Gives a row a key and a controller's button, and notes whether that changes it. */
    void setKeymapRow(KeymapRow &row, int key, std::optional<input::KeyCode> button);
    /** What a row's key and, while a controller is connected, its button are called. */
    std::string keymapKeyText(const KeymapRow &row) const;
    /** A row's list row as the page draws it. */
    gui::ListBox::Item keymapItem(size_t row) const;
    /** Bind the next key to \p row, or to none, which ends a binding. */
    void captureKeymapKey(std::optional<size_t> row);
    /** A key or a controller's button pressed while a row is being bound. */
    void bindCapturedKey(input::KeyCode code);
    /** Give each changed row its key, and close the page. */
    void acceptKeymap();

    /** Every toggle on an options page, and every row of its option list, is a checkbox drawn in the GUI's colours. */
    void showCheckBoxes(gui::IGUI &panel);
    void showCheckBox(gui::Control &control);

    /** Write every option the pages change to the configuration. */
    void saveOptions();

    void bindControls() {
        _controls.BTN_AUTOPAUSE = findControl<gui::Button>("BTN_AUTOPAUSE");
        _controls.BTN_FEEDBACK = findControl<gui::Button>("BTN_FEEDBACK");
        _controls.BTN_GAMEPLAY = findControl<gui::Button>("BTN_GAMEPLAY");
        _controls.BTN_GRAPHICS = findControl<gui::Button>("BTN_GRAPHICS");
        _controls.BTN_SOUND = findControl<gui::Button>("BTN_SOUND");
        _controls.LBL_TITLE = findControl<gui::Label>("LBL_TITLE");
        _controls.LB_DESC = findControl<gui::ListBox>("LB_DESC");
        if (_inGame) {
            _inGameControls.BTN_EXIT = findControl<gui::Button>("BTN_EXIT");
            _inGameControls.BTN_LOADGAME = findControl<gui::Button>("BTN_LOADGAME");
            _inGameControls.BTN_QUIT = findControl<gui::Button>("BTN_QUIT");
            _inGameControls.BTN_SAVEGAME = findControl<gui::Button>("BTN_SAVEGAME");
        } else {
            _mainMenuBack = findControl<gui::Button>("BTN_BACK");
        }
    }
};

} // namespace game

} // namespace reone
