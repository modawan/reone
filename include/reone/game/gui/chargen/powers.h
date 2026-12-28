/*
 * Copyright (c) 2026 The reone project contributors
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

#include "reone/gui/control/button.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../../d20/spells.h"
#include "../../gui.h"

namespace reone {

namespace game {

class CharacterGeneration;

class CharGenPowers : public GameGUI {
public:
    CharGenPowers(
        CharacterGeneration &charGen,
        Game &game,
        ServicesView &services) :
        GameGUI(game, services),
        _charGen(charGen) {
        _resRef = guiResRef("pwrlvlup");
    }

    /**
     * Starts the screen with no power chosen, for the level the character
     * is gaining in its class: the leader's on a \p levelUp, else a new
     * player character's.
     */
    void reset(bool levelUp);

    /** Selects the first available power on the chart, for scripted captures. */
    void selectFirstEntryForCapture();

    /** Return clicks Accept; the arrows go on to the chart. */
    bool handle(const input::Event &event) override;

private:
    /** How the screen treats a power, in the order the checks are made. */
    enum class PowerStatus {
        /** Known before this level-up. */
        Known,
        Chosen,
        /** Offered by this level-up. */
        Available,
        /** Granted by this level-up. */
        Granted,
        Unavailable
    };

    struct Controls {
        std::shared_ptr<gui::Button> ACCEPT_BTN;
        std::shared_ptr<gui::Button> BACK_BTN;
        std::shared_ptr<gui::Label> DESC_LBL;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_POWER;
        std::shared_ptr<gui::IconChain> ICONCHAIN_POWERS;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::ListBox> LB_POWERS;
        std::shared_ptr<gui::Label> MAIN_TITLE_LBL;
        std::shared_ptr<gui::Button> RECOMMENDED_BTN;
        std::shared_ptr<gui::Label> REMAINING_SELECTIONS_LBL;
        std::shared_ptr<gui::Label> SELECTIONS_REMAINING_LBL;
        std::shared_ptr<gui::Button> SELECT_BTN;
        std::shared_ptr<gui::Label> SUB_TITLE_LBL;
    };

    Controls _controls;

    CharacterGeneration &_charGen;
    /** The power chart, a row per chain of powers. */
    std::vector<PowerChartRow> _chart;
    /** The powers that can be chosen with the current picks. */
    std::set<SpellType> _availablePowers;
    /** The powers the coming level grants that the creature did not know. */
    std::set<SpellType> _grantedPowers;
    std::set<SpellType> _selectedPowers;
    std::string _defaultPowerNameText;
    std::string _selectText;
    std::string _removeText;
    /** The Select button's own highlighted text colour. */
    std::optional<glm::vec3> _selectHilightTextColor;
    /** The powers to choose. */
    int _powerGain {0};
    /** Whether the creature levels up under the player character's rules, for recommendations. */
    bool _playerCharacter {true};
    /** Whether the creature is flagged as the player character, which may pick every power. */
    bool _isPC {true};
    /** The levelled creature's good/evil, which the recommendations follow. */
    int _goodEvil {0};

    void onGUILoaded() override;

    void bindControls() {
        _controls.ACCEPT_BTN = findControl<gui::Button>("ACCEPT_BTN");
        _controls.BACK_BTN = findControl<gui::Button>("BACK_BTN");
        _controls.DESC_LBL = findControl<gui::Label>("DESC_LBL");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_POWER = findControl<gui::Label>("LBL_POWER");
        _controls.LB_DESC = findControl<gui::ListBox>("LB_DESC");
        _controls.LB_POWERS = findControl<gui::ListBox>("LB_POWERS");
        _controls.MAIN_TITLE_LBL = findControl<gui::Label>("MAIN_TITLE_LBL");
        _controls.RECOMMENDED_BTN = findControl<gui::Button>("RECOMMENDED_BTN");
        _controls.REMAINING_SELECTIONS_LBL = findControl<gui::Label>("REMAINING_SELECTIONS_LBL");
        _controls.SELECTIONS_REMAINING_LBL = findControl<gui::Label>("SELECTIONS_REMAINING_LBL");
        _controls.SELECT_BTN = findControl<gui::Button>("SELECT_BTN");
        _controls.SUB_TITLE_LBL = findControl<gui::Label>("SUB_TITLE_LBL");
    }

    /** The picks the level has left: its power gain less the chosen powers. */
    int remainingPicks() const;
    /** How the screen treats the power now. */
    PowerStatus getPowerStatus(SpellType power) const;
    /** How the power's node is drawn: owned, selectable or locked. */
    gui::IconChain::State getIconState(SpellType power) const;

    /** Recomputes the powers the level offers alongside the chosen ones. */
    void refreshAvailablePowers();
    /** Shows the picks left. */
    void refreshControls();
    /** Fills the chart, then focuses and describes its top-left power. */
    void refreshIconChain();
    /**
     * Redraws each node's state and the arrows into the reachable ones, and
     * scrolls the focused power into view and describes it again.
     */
    void refreshIconStates();
    /** Gives the character the chosen powers. */
    void updateCharacter();
    /** Chooses or takes back the power, or names why it cannot be chosen. */
    void pickPower(SpellType power);
    /** Takes back the power, and with it every chosen power that needed it. */
    void removeSelectedPower(SpellType power);
    /** Replaces the picks with the recommended powers, and names them in a box. */
    void recommendPowers();
    /** Takes the chosen powers and moves on, unless picks are left while powers are offered. */
    void accept();
    /** Shows the string in a message box. */
    void showMessage(int strRef);
    /** Names and describes the power, and sets the Select button for it. */
    void describePower(SpellType power);
    /** Shows the select button as selecting or removing the power, dimmed when it can do neither. */
    void refreshSelectButton(PowerStatus status);
    void resetFocusedPowerName();
    void onPowerFocused(const std::string &power);
    void onPowerActivated(const std::string &power);
    void activateFocusedPower();
};

} // namespace game

} // namespace reone
