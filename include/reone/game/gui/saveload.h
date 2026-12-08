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

#include <filesystem>
#include <functional>
#include <map>
#include <optional>

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/control/togglebutton.h"
#include "reone/gui/textinput.h"

#include "../gui.h"
#include "../savedgame.h"

namespace reone {

namespace game {

class TestGameModule;
struct SaveResult;

namespace detail {

enum class SaveBrowserActivation {
    None,
    /** The name box opens empty. */
    SaveNew,
    /** The overwrite question comes first, then the name box with the save's name. */
    SaveExisting,
    /** The load is asked about first. */
    ConfirmLoad,
    Load
};

/**
 * The saves the list offers, in its order, from the saves in folder order.
 * Saving leaves out the quick save and the autosave. K1 keeps the folder
 * order. TSL leaves out folders without SAVEGAME.sav and lists the newest
 * save first by its timestamp; a save without one counts as made \p now,
 * which is 0 from the main menu.
 */
std::vector<SavedGame> prepareSaveBrowserEntries(
    std::vector<SavedGame> saves,
    bool tsl,
    SaveLoadMode mode,
    uint64_t now);

/** Whether choosing the save loads it: not for a save made as the game restarted. */
bool isLoadable(const SavedGame &save);

/**
 * What activating a row does; save is empty for the new-save row. Nothing
 * while a save asked for is pending, and nothing for a save that is not
 * loadable. Loading from the in-game menu asks first; from the main menu or
 * after death it loads at once.
 */
SaveBrowserActivation evaluateSaveBrowserActivation(
    SaveLoadMode mode,
    bool pending,
    std::optional<std::reference_wrapper<const SavedGame>> save);

/** With no saves to load, the screen closes as it opens. */
bool closesEmptyList(SaveLoadMode mode, size_t saveCount);

enum class SaveBrowserExit {
    MainMenu,
    /** The in-game menu, back on its Options tab. */
    OptionsTab,
    DeathScreen,
    EndGame
};

/**
 * Where leaving the screen goes. Back from the load after death ends the
 * game, and a list emptied there by a delete returns to the death screen.
 * Otherwise every way out goes where Back does.
 */
SaveBrowserExit saveBrowserExit(SaveLoadMode mode, bool back);

/**
 * The planet and the area of an area name, split at its first '-'. TSL drops
 * one space after it when present; K1 drops the character on either side.
 * With no '-' the whole name is the planet.
 */
std::pair<std::string, std::string> splitAreaName(const std::string &areaName, bool tsl);

/** After a delete the row at the same place is selected, or the last one. */
int selectionAfterDelete(int previous, int count);

/** What a save that failed or was refused tells the player. */
std::string saveFailureMessage(const SaveResult &result);

/** Free space a save asks for, in bytes: more when the options were never written. */
uint64_t requiredSaveSpace(bool optionsWritten);

} // namespace detail

class SaveLoad : public GameGUI {
public:
    /** The save name takes typing while it is asked for. */
    bool wantsTextInput() const override { return modalPanelOpen(); }

    SaveLoad(Game &game, ServicesView &services) :
        GameGUI(game, services) {
        _resRef = guiResRef("saveload");
    }

    /** Open in the current mode: the list is built and its first row selected. */
    void refresh();

    void setMode(SaveLoadMode mode);

    /** Saves the list offers, before the character filter; valid after refresh(). */
    size_t savedGameCount() const { return _saves.size(); }

    /**
     * The most recent loadable save that names the current character, one
     * without a timestamp only when no other does, or none; valid after
     * refresh() opens the screen for loading in TSL, until the saves are read
     * again.
     */
    std::optional<std::reference_wrapper<const SavedGame>> mostRecentSave() const;

    /**
     * Takes the result of a save once it is over: the save asked for here is
     * no longer awaited, and a message box says so when it failed.
     */
    void saveEnded(const SaveResult &result);

    /**
     * While the save name box is up it takes the input: Enter or the keypad's
     * Enter answers it as OK, Escape as Cancel, and the rest types into it
     * while it holds the keyboard. The arrow keys do nothing there. Otherwise
     * Escape goes back, in KotOR Left and Right change the character, and
     * Enter acts on the list's selected row.
     */
    bool handle(const input::Event &event) override;

    friend class TestGameModule;

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_DELETE;
        std::shared_ptr<gui::Button> BTN_CHARLEFT;
        std::shared_ptr<gui::Button> BTN_CHARRIGHT;
        std::shared_ptr<gui::Button> BTN_FILTER;
        std::shared_ptr<gui::Button> BTN_SAVELOAD;
        std::shared_ptr<gui::ToggleButton> CB_CLOUDSAVE;
        std::shared_ptr<gui::Label> LBL_AREANAME;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_BAR3;
        std::shared_ptr<gui::Label> LBL_BAR4;
        std::shared_ptr<gui::Label> LBL_PANELNAME;
        std::shared_ptr<gui::Label> LBL_PCNAME;
        std::shared_ptr<gui::Label> LBL_PLANETNAME;
        std::shared_ptr<gui::Label> LBL_PM1;
        std::shared_ptr<gui::Label> LBL_PM2;
        std::shared_ptr<gui::Label> LBL_PM3;
        std::shared_ptr<gui::Label> LBL_SCREENSHOT;
        std::shared_ptr<gui::Label> LBL_TIMEPLAYED;
        std::shared_ptr<gui::ListBox> LB_GAMES;
    };

    Controls _controls;

    SaveLoadMode _mode {SaveLoadMode::Save};
    /** The listed saves, in list order, before the character filter. */
    std::vector<SavedGame> _saves;
    /**
     * The characters the saves name, in list order; the list shows one
     * character's saves at a time. Empty without the character arrows.
     */
    std::vector<std::string> _characters;
    /** The character whose saves the list shows; none until the list is first built. */
    std::optional<std::string> _character;
    /** Whether the list keeps to one character's saves: not when the map layout has no BTN_UP for the arrows. */
    bool _characterFilterAvailable {true};
    /** Whether the characters have been named since the screen last opened. */
    bool _charactersNamed {false};
    struct ArchivedCharacter {
        std::filesystem::file_time_type written;
        std::string name;
    };
    /** KotOR's character names by save directory, read again only when the archive is rewritten. */
    std::map<std::filesystem::path, ArchivedCharacter> _archivedCharacters;
    /** The picture label's text colour as the layout gives it. */
    glm::vec3 _screenshotTextColor {1.0f};

    struct SaveNameControls {
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_OK;
        std::shared_ptr<gui::Label> EDITBOX;
    };
    std::shared_ptr<gui::IGUI> _saveNameGUI;
    SaveNameControls _saveNameControls;
    TextBuffer _saveNameBuffer;
    gui::TextInput _saveNameInput {
        _saveNameBuffer, gui::TextInputFlags::console};
    /** The slot of the save the name box writes over; none for a new save. */
    std::optional<uint32_t> _saveNameSlot;
    /** The folder of the save the name box writes over; none for a new save. */
    std::optional<std::filesystem::path> _saveNameDirectory;
    /** The save asked for here, until its result is in. */
    std::optional<uint64_t> _pendingRequestId;

    void onGUILoaded() override;

    void bindControls() {
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_DELETE = findControl<gui::Button>("BTN_DELETE");
        _controls.BTN_FILTER = findControl<gui::Button>("BTN_FILTER");
        _controls.BTN_SAVELOAD = findControl<gui::Button>("BTN_SAVELOAD");
        _controls.CB_CLOUDSAVE = findControl<gui::ToggleButton>("CB_CLOUDSAVE");
        _controls.LBL_AREANAME = findControl<gui::Label>("LBL_AREANAME");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_BAR3 = findControl<gui::Label>("LBL_BAR3");
        _controls.LBL_BAR4 = findControl<gui::Label>("LBL_BAR4");
        _controls.LBL_PANELNAME = findControl<gui::Label>("LBL_PANELNAME");
        _controls.LBL_PCNAME = findControl<gui::Label>("LBL_PCNAME");
        _controls.LBL_PLANETNAME = findControl<gui::Label>("LBL_PLANETNAME");
        _controls.LBL_PM1 = findControl<gui::Label>("LBL_PM1");
        _controls.LBL_PM2 = findControl<gui::Label>("LBL_PM2");
        _controls.LBL_PM3 = findControl<gui::Label>("LBL_PM3");
        _controls.LBL_SCREENSHOT = findControl<gui::Label>("LBL_SCREENSHOT");
        _controls.LBL_TIMEPLAYED = findControl<gui::Label>("LBL_TIMEPLAYED");
        _controls.LB_GAMES = findControl<gui::ListBox>("LB_GAMES");
    }

    /** Reads the saves the list offers in the current mode, and names their characters. */
    void loadSaves();
    /**
     * Fills the list with the shown character's saves, selects and describes
     * the row selectedRow or the last, and gives the list the keyboard.
     */
    void listSavedGames(int selectedRow);
    /**
     * KotOR's layout has no control to change the character: arrows are
     * added either side of the title, made from the map layout's BTN_UP.
     * A map layout without it adds none, and the list shows every save.
     */
    void addCharacterArrows();
    /**
     * Names the characters as the screen opens; until it opens again, the
     * names and the shown one stay. Without the character arrows it names
     * none.
     */
    void refreshCharacters();
    /** The list moves \p step characters on, wrapping at either end. */
    void showNextCharacter(int step);
    /**
     * Whether the list shows the save: it names the shown character, or no
     * character at all. With no character shown, every save is listed.
     */
    bool isListed(const SavedGame &save) const;
    /** Shows the save of a row, or the new-save row, in the description panel and colours the buttons. */
    void describeRow(int row);
    /** Shows \p button usable or not, in its text and border colours. */
    void colourButton(gui::Button &button, bool usable) const;
    /** Saves over, saves into, or loads the save of a row. */
    void activateRow(int row);
    /** Leaves the screen as Back does. */
    void back();
    /** Leaves the screen once a save is asked for or the list is emptied. */
    void exitScreen();
    /** Leaves the screen for where the mode goes back to, by Back or otherwise. */
    void leave(bool back);
    /** Whether there is room for a new save, saying so when there is not. */
    bool hasSaveSpace();
    /**
     * Opens the name box for a save over the one in \p slot, or for a new
     * save without one, holding \p name: the box takes the keyboard,
     * sounding as it is entered, and the panel hovers what is under the
     * pointer.
     */
    void showSaveName(std::optional<uint32_t> slot, const std::string &name,
                      std::optional<std::filesystem::path> directory = std::nullopt);
    /** Whether the save name box holds the keyboard, and so takes typing. */
    bool saveNameBoxHoldsKeyboard() const;
    /** Closes the name box; the control under the pointer loses its hilight. */
    void hideSaveName();
    /** Whether \p result ends the save awaited, which is then no longer awaited. */
    bool consumeTerminalResult(const std::optional<SaveResult> &result);
    void confirmSaveName();
    /**
     * Asks for a save under a name, over the save in \p slot or, without one,
     * into a new slot, then leaves the screen.
     */
    void writeGame(std::optional<uint32_t> slot, const std::string &name,
                   std::optional<std::filesystem::path> directory = std::nullopt);
    /** Loads a listed save. */
    void loadGame(const SavedGame &save);
    void deleteGame(int row);

    /** The text of a save's row. */
    std::string rowText(const SavedGame &save);
    /** The date and time a save was made, as its row gives it; none for a save without a date. */
    std::string dateText(const SavedGame &save);
    /** The time a save without a timestamp counts as made: now, or 0 from the main menu. */
    uint64_t undatedSaveTime() const;
    /** The listed save a row shows; none for the new-save row and for no row. */
    std::optional<std::reference_wrapper<const SavedGame>> rowSave(int row) const;
};

} // namespace game

} // namespace reone
