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

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../../d20/feats.h"
#include "../../types.h"
#include "../../gui.h"

namespace reone {

namespace gui {

class Button;
class IconChain;

}

namespace game {

class CharacterGeneration;

class CharGenFeats : public GameGUI {
public:
    /** A feat's place on the screen. */
    enum class FeatStatus {
        Available,
        Chosen,
        Granted,
        Owned,
        Unavailable
    };

    CharGenFeats(
        CharacterGeneration &charGen,
        Game &game,
        ServicesView &services) :
        GameGUI(game, services),
        _charGen(charGen) {
        _resRef = guiResRef("ftchrgen");
    }

    /**
     * Opens the screen's choice of feats.
     *
     * @param levelUp true for a level-up, false for a new character
     * @param bonus true for the choice of the level's bonus feats, false for
     *        that of its normal feats
     * @param originalFeats the feats the character held before the screen
     *        granted the level's feats
     * @param grantedFeats the feats the screen's grant listed that are not
     *        among the original feats, each once
     */
    void reset(bool levelUp, bool bonus, std::set<FeatType> originalFeats, std::vector<FeatType> grantedFeats);

    /** @return the feats still to choose */
    int remainingPicks() const { return _remaining; }

    /** @return the feats the screen's grant listed that are not among the original feats, each once, in the grant's order */
    const std::vector<FeatType> &grantedFeats() const { return _grantedFeats; }

    /**
     * Accepts the chosen feats, unless feats are still to choose and one can
     * be chosen. After the normal feats, a level with bonus feats goes on to
     * their choice.
     */
    void accept();

    /** Selects the first selectable grid entry, for scripted captures. */
    void selectFirstEntryForCapture();

    /** Return clicks Select, picking the focused feat; the arrows go on to the chart. */
    bool handle(const input::Event &event) override;

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_ACCEPT;
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_RECOMMENDED;
        std::shared_ptr<gui::Button> BTN_SELECT;
        std::shared_ptr<gui::Label> DESC_LBL;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_NAME;
        std::shared_ptr<gui::IconChain> ICONCHAIN_FEATS;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::ListBox> LB_FEATS;
        std::shared_ptr<gui::Label> MAIN_TITLE_LBL;
        std::shared_ptr<gui::Label> STD_REMAINING_SELECTIONS_LBL;
        std::shared_ptr<gui::Label> STD_SELECTIONS_REMAINING_LBL;
        std::shared_ptr<gui::Label> SUB_TITLE_LBL;
    };

    Controls _controls;

    CharacterGeneration &_charGen;
    /** The feat chart, a row per chain of feats. */
    std::vector<FeatChartRow> _chart;
    /** The feats chosen on the screen. */
    std::set<FeatType> _selectedFeats;
    /** The feats held before the screen granted the level's feats. */
    std::set<FeatType> _originalFeats;
    /** The feats the screen's grant listed that are not among the original feats, each once, in the grant's order. */
    std::vector<FeatType> _grantedFeats;
    /** The feats the character's effects give it. */
    std::set<FeatType> _effectFeats;
    /** The feats that can be chosen; a choice adds to them and a removal rebuilds them. */
    std::set<FeatType> _availableFeats;
    std::string _defaultFeatNameText;
    std::string _defaultMainTitleText;
    std::string _defaultSubTitleText;
    std::string _selectText;
    std::string _removeText;
    /** The Select button's own highlighted text colour. */
    std::optional<glm::vec3> _selectHilightTextColor;
    /** The level's normal and bonus feats. */
    int _normalFeats {0};
    int _bonusFeats {0};
    /** The feats the screen offers to choose: the normal or the bonus feats. */
    int _points {0};
    /** The feats still to choose. */
    int _remaining {0};
    bool _levelUp {false};
    bool _bonus {false};

    void onGUILoaded() override;

    void bindControls() {
        _controls.BTN_ACCEPT = findControl<gui::Button>("BTN_ACCEPT");
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_RECOMMENDED = findControl<gui::Button>("BTN_RECOMMENDED");
        _controls.BTN_SELECT = findControl<gui::Button>("BTN_SELECT");
        _controls.DESC_LBL = findControl<gui::Label>("DESC_LBL");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_NAME = findControl<gui::Label>("LBL_NAME");
        _controls.LB_DESC = findControl<gui::ListBox>("LB_DESC");
        _controls.LB_FEATS = findControl<gui::ListBox>("LB_FEATS");
        _controls.MAIN_TITLE_LBL = findControl<gui::Label>("MAIN_TITLE_LBL");
        _controls.STD_REMAINING_SELECTIONS_LBL = findControl<gui::Label>("STD_REMAINING_SELECTIONS_LBL");
        _controls.STD_SELECTIONS_REMAINING_LBL = findControl<gui::Label>("STD_SELECTIONS_REMAINING_LBL");
        _controls.SUB_TITLE_LBL = findControl<gui::Label>("SUB_TITLE_LBL");
    }

    /** Loads the level's picks and the feat chart. */
    void loadChart();
    /** @return the character as the feats screen counts it: with its coming level on a level-up */
    CreatureAttributes choiceAttributes() const;
    /** Adds the feats that can now be chosen to those that could. */
    void buildAvailableFeats();
    /** @return the feat's place on the screen */
    FeatStatus getFeatStatus(FeatType feat) const;
    /** Responds to a pick of the feat: chooses it, takes it back or says why it cannot be chosen. */
    void pickFeat(FeatType feat);
    /** Chooses an available feat, using a pick. */
    void addChosenFeat(FeatType feat);
    /** Takes the feat back, and with it every chosen feat left without its prerequisites. */
    void removeChosenFeat(FeatType feat);
    /** Shows the message in a message box. */
    void showMessage(int strRef);
    /**
     * @return the choice of the screen's feats, with the chosen feats as
     *         \p chosen and the normal and bonus picks counted as given
     */
    FeatChoice makeChoice(const CreatureAttributes &attributes, const std::set<FeatType> &chosen, int normalPicks, int bonusPicks) const;
    /** @return the tag of the character choosing: the levelled leader's, or the new player character's */
    std::string choiceTag() const;
    /** Replaces the chosen feats with the recommended ones, and names them in a box. */
    void recommendFeats();
    void refreshControls();
    void refreshSelectionControls();
    void refreshIconChain();
    /**
     * Updates the icon chain's states, selection and links after a pick,
     * keeping its focus, which it scrolls into view and describes again. A
     * feat's arrow is hidden while it is unavailable.
     */
    void refreshIconChainStates();
    /** Shows the select button as selecting or removing the feat, dimmed when it can do neither. */
    void refreshSelectButton(FeatStatus status);
    void updateCharacter();
    void showFeatDescription(FeatType feat);
    void resetFocusedFeatName();
    void onFeatFocused(const std::string &feat);
    void onFeatActivated(const std::string &feat);
    void activateFocusedFeat();
};

} // namespace game

} // namespace reone
