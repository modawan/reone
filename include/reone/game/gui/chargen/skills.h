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

#include <set>

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../../d20/attributes.h"
#include "../../d20/skills.h"
#include "../../gui.h"

#include "panel.h"

namespace reone {

namespace gui {

class Button;
class Label;
class ListBox;

} // namespace gui

namespace game {

class CharacterGeneration;

/** A new character as it is levelled: under player character rules, not a droid, tagged as the player. */
inline const LevellingCreature kNewCharacterLevelling {true, false, kObjectTagPlayer};

class CharGenSkills : public CharGenPointsScreen {
public:
    CharGenSkills(
        CharacterGeneration &charGen,
        Game &game,
        ServicesView &services) :
        CharGenPointsScreen(game, services),
        _charGen(charGen) {
        _resRef = guiResRef("skchrgen");
    }

    /**
     * Start the screen from the character's ranks. A new game starts every
     * rank at zero with the first level's points; a level-up adds the new
     * level's points to those left unspent before.
     */
    void reset(bool newGame);

    /** Selects the first skill's rank, as pointing at it does. */
    void selectFirstEntryForCapture();

private:
    struct Controls {
        std::shared_ptr<gui::Label> AWARENESS_LBL;
        std::shared_ptr<gui::Button> AWARENESS_POINTS_BTN;
        std::shared_ptr<gui::Button> AWA_MINUS_BTN;
        std::shared_ptr<gui::Button> AWA_PLUS_BTN;
        std::shared_ptr<gui::Button> BTN_ACCEPT;
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_RECOMMENDED;
        std::shared_ptr<gui::Label> CLASSSKL_LBL;
        std::shared_ptr<gui::Label> COMPUTER_USE_LBL;
        std::shared_ptr<gui::Button> COMPUTER_USE_POINTS_BTN;
        std::shared_ptr<gui::Button> COM_MINUS_BTN;
        std::shared_ptr<gui::Button> COM_PLUS_BTN;
        std::shared_ptr<gui::Label> COST_LBL;
        std::shared_ptr<gui::Label> COST_POINTS_LBL;
        std::shared_ptr<gui::Label> DEMOLITIONS_LBL;
        std::shared_ptr<gui::Button> DEMOLITIONS_POINTS_BTN;
        std::shared_ptr<gui::Button> DEM_MINUS_BTN;
        std::shared_ptr<gui::Button> DEM_PLUS_BTN;
        std::shared_ptr<gui::Label> DESC_LBL;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::Label> MAIN_TITLE_LBL;
        std::shared_ptr<gui::Label> PERSUADE_LBL;
        std::shared_ptr<gui::Button> PERSUADE_POINTS_BTN;
        std::shared_ptr<gui::Button> PER_MINUS_BTN;
        std::shared_ptr<gui::Button> PER_PLUS_BTN;
        std::shared_ptr<gui::Label> REMAINING_SELECTIONS_LBL;
        std::shared_ptr<gui::Label> REPAIR_LBL;
        std::shared_ptr<gui::Button> REPAIR_POINTS_BTN;
        std::shared_ptr<gui::Button> REP_MINUS_BTN;
        std::shared_ptr<gui::Button> REP_PLUS_BTN;
        std::shared_ptr<gui::Label> SECURITY_LBL;
        std::shared_ptr<gui::Button> SECURITY_POINTS_BTN;
        std::shared_ptr<gui::Button> SEC_MINUS_BTN;
        std::shared_ptr<gui::Button> SEC_PLUS_BTN;
        std::shared_ptr<gui::Label> SELECTIONS_REMAINING_LBL;
        std::shared_ptr<gui::Label> STEALTH_LBL;
        std::shared_ptr<gui::Button> STEALTH_POINTS_BTN;
        std::shared_ptr<gui::Button> STE_MINUS_BTN;
        std::shared_ptr<gui::Button> STE_PLUS_BTN;
        std::shared_ptr<gui::Label> SUB_TITLE_LBL;
        std::shared_ptr<gui::Label> TREAT_INJURY_LBL;
        std::shared_ptr<gui::Button> TREAT_INJURY_POINTS_BTN;
        std::shared_ptr<gui::Button> TRE_MINUS_BTN;
        std::shared_ptr<gui::Button> TRE_PLUS_BTN;
    };

    /** The controls of one skill's row. */
    struct SkillRow {
        /** The row's skill. */
        SkillType skill;
        /** The skill's name. */
        gui::Label &label;
        /** The skill's rank; pointing at it selects the skill. */
        gui::Button &points;
        /** Takes a rank off the selected skill. */
        gui::Button &minus;
        /** Adds a rank to the selected skill. */
        gui::Button &plus;
    };

    Controls _controls;

    CharacterGeneration &_charGen;
    CreatureAttributes _attributes;
    /**
     * Ranks and points the screen opened with. Ranks cannot be lowered below
     * their starting values, and Recommended starts again from them.
     */
    std::map<SkillType, int> _startingRanks;
    int _startingPoints {0};
    int _points {0};
    /** The total level the maximum ranks are measured by. */
    int _allocationLevel {1};
    /** The creature levelled; a new character until the screen is reset. */
    LevellingCreature _levelled {kNewCharacterLevelling};
    /** The feats the levelled creature's effects give it; none for a new character. */
    std::set<FeatType> _effectFeats;
    /** The selected skill, which every minus and plus button changes. */
    SkillType _focusedSkill {SkillType::ComputerUse};
    /** The title the screen is authored with, shown outside a level-up. */
    std::string _mainTitle;

    void onGUILoaded() override;

    void bindControls() {
        _controls.AWARENESS_LBL = findControl<gui::Label>("AWARENESS_LBL");
        _controls.AWARENESS_POINTS_BTN = findControl<gui::Button>("AWARENESS_POINTS_BTN");
        _controls.AWA_MINUS_BTN = findControl<gui::Button>("AWA_MINUS_BTN");
        _controls.AWA_PLUS_BTN = findControl<gui::Button>("AWA_PLUS_BTN");
        _controls.BTN_ACCEPT = findControl<gui::Button>("BTN_ACCEPT");
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_RECOMMENDED = findControl<gui::Button>("BTN_RECOMMENDED");
        _controls.CLASSSKL_LBL = findControl<gui::Label>("CLASSSKL_LBL");
        _controls.COMPUTER_USE_LBL = findControl<gui::Label>("COMPUTER_USE_LBL");
        _controls.COMPUTER_USE_POINTS_BTN = findControl<gui::Button>("COMPUTER_USE_POINTS_BTN");
        _controls.COM_MINUS_BTN = findControl<gui::Button>("COM_MINUS_BTN");
        _controls.COM_PLUS_BTN = findControl<gui::Button>("COM_PLUS_BTN");
        _controls.COST_LBL = findControl<gui::Label>("COST_LBL");
        _controls.COST_POINTS_LBL = findControl<gui::Label>("COST_POINTS_LBL");
        _controls.DEMOLITIONS_LBL = findControl<gui::Label>("DEMOLITIONS_LBL");
        _controls.DEMOLITIONS_POINTS_BTN = findControl<gui::Button>("DEMOLITIONS_POINTS_BTN");
        _controls.DEM_MINUS_BTN = findControl<gui::Button>("DEM_MINUS_BTN");
        _controls.DEM_PLUS_BTN = findControl<gui::Button>("DEM_PLUS_BTN");
        _controls.DESC_LBL = findControl<gui::Label>("DESC_LBL");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LB_DESC = findControl<gui::ListBox>("LB_DESC");
        _controls.MAIN_TITLE_LBL = findControl<gui::Label>("MAIN_TITLE_LBL");
        _controls.PERSUADE_LBL = findControl<gui::Label>("PERSUADE_LBL");
        _controls.PERSUADE_POINTS_BTN = findControl<gui::Button>("PERSUADE_POINTS_BTN");
        _controls.PER_MINUS_BTN = findControl<gui::Button>("PER_MINUS_BTN");
        _controls.PER_PLUS_BTN = findControl<gui::Button>("PER_PLUS_BTN");
        _controls.REMAINING_SELECTIONS_LBL = findControl<gui::Label>("REMAINING_SELECTIONS_LBL");
        _controls.REPAIR_LBL = findControl<gui::Label>("REPAIR_LBL");
        _controls.REPAIR_POINTS_BTN = findControl<gui::Button>("REPAIR_POINTS_BTN");
        _controls.REP_MINUS_BTN = findControl<gui::Button>("REP_MINUS_BTN");
        _controls.REP_PLUS_BTN = findControl<gui::Button>("REP_PLUS_BTN");
        _controls.SECURITY_LBL = findControl<gui::Label>("SECURITY_LBL");
        _controls.SECURITY_POINTS_BTN = findControl<gui::Button>("SECURITY_POINTS_BTN");
        _controls.SEC_MINUS_BTN = findControl<gui::Button>("SEC_MINUS_BTN");
        _controls.SEC_PLUS_BTN = findControl<gui::Button>("SEC_PLUS_BTN");
        _controls.SELECTIONS_REMAINING_LBL = findControl<gui::Label>("SELECTIONS_REMAINING_LBL");
        _controls.STEALTH_LBL = findControl<gui::Label>("STEALTH_LBL");
        _controls.STEALTH_POINTS_BTN = findControl<gui::Button>("STEALTH_POINTS_BTN");
        _controls.STE_MINUS_BTN = findControl<gui::Button>("STE_MINUS_BTN");
        _controls.STE_PLUS_BTN = findControl<gui::Button>("STE_PLUS_BTN");
        _controls.SUB_TITLE_LBL = findControl<gui::Label>("SUB_TITLE_LBL");
        _controls.TREAT_INJURY_LBL = findControl<gui::Label>("TREAT_INJURY_LBL");
        _controls.TREAT_INJURY_POINTS_BTN = findControl<gui::Button>("TREAT_INJURY_POINTS_BTN");
        _controls.TRE_MINUS_BTN = findControl<gui::Button>("TRE_MINUS_BTN");
        _controls.TRE_PLUS_BTN = findControl<gui::Button>("TRE_PLUS_BTN");
    }

    /**
     * The rows of the skills, in the order the screen lists them, which is
     * the skills' own order: a skill's value indexes its row.
     */
    std::vector<SkillRow> rows() const;

    /**
     * Shows the points left, each skill's rank, each skill's minus while its
     * rank is above its starting rank, and each skill's plus unless the
     * creature may not raise the skill or its rank is the panel's maximum.
     */
    void refreshControls();
    /** Colour the rows, and describe the focused skill with its class skill status and cost. */
    void refreshFocus();
    void updateCharacter();
    /** Keep the ranks and the unspent points, and move on. */
    void accept();

    /** Whether the creature levelled may not raise the skill. */
    bool isRestricted(SkillType skill) const;
    /**
     * The highest rank the panel offers for the skill: that of a class skill
     * when the panel counts it as one (CreatureAttributes::isClassSkill),
     * otherwise that of a cross-class skill.
     */
    int panelMaxSkillRank(SkillType skill) const;

    /** Spends the points again on the class's recommended skills, from the starting ranks. */
    void onRecommendedButtonClick();
    /**
     * Lowers the selected skill a rank, down to its starting rank, refunding
     * its cost.
     */
    void onMinusButtonClick() override;
    /**
     * Raises the selected skill a rank when it is below the panel's maximum
     * and the points cover its cost, unless the skills screen refuses the
     * skill (skillRaiseRefusal); otherwise names what is short.
     */
    void onPlusButtonClick() override;
    /**
     * Selects the skill whose rank the pointer comes onto; the row's name and
     * rank pulse while the pointer is on it.
     */
    void onSkillPointsSelectionChanged(SkillType skill, gui::Label &label, gui::Button &points, bool selected);
};

} // namespace game

} // namespace reone
