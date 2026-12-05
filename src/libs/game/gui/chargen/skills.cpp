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

#include "reone/game/gui/chargen/skills.h"

#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/skills.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/resource/strings.h"

using namespace reone::audio;

using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kStrRefClassSkill = 38152;
static constexpr int kStrRefCrossClassSkill = 38153;
static constexpr int kStrRefUnspentPoints = 41815;
static constexpr int kStrRefMaxClassSkillRank = 42178;
static constexpr int kStrRefMaxCrossClassSkillRank = 42179;
static constexpr int kStrRefNotEnoughPoints = 42464;
static constexpr int kStrRefNotForNPC = 42469;
static constexpr int kStrRefNotForDroid = 42471;

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "BTN_ACCEPT", "BTN_BACK", "BTN_RECOMMENDED", "CLASSSKL_LBL", "COST_LBL", "COST_POINTS_LBL",
    "LB_DESC", "MAIN_TITLE_LBL", "REMAINING_BOX_LBL", "REMAINING_SELECTIONS_LBL", "SELECTIONS_REMAINING_LBL", "SUB_TITLE_LBL",
    "COMPUTER_USE_LBL", "COMPUTER_USE_POINTS_BTN", "COM_MINUS_BTN", "COM_PLUS_BTN", "DEMOLITIONS_LBL", "DEMOLITIONS_POINTS_BTN",
    "DEM_MINUS_BTN", "DEM_PLUS_BTN", "STEALTH_LBL", "STEALTH_POINTS_BTN", "STE_MINUS_BTN", "STE_PLUS_BTN",
    "AWARENESS_LBL", "AWARENESS_POINTS_BTN", "AWA_MINUS_BTN", "AWA_PLUS_BTN", "PERSUADE_LBL", "PERSUADE_POINTS_BTN",
    "PER_MINUS_BTN", "PER_PLUS_BTN", "REPAIR_LBL", "REPAIR_POINTS_BTN", "REP_MINUS_BTN", "REP_PLUS_BTN",
    "SECURITY_LBL", "SECURITY_POINTS_BTN", "SEC_MINUS_BTN", "SEC_PLUS_BTN", "TREAT_INJURY_LBL", "TREAT_INJURY_POINTS_BTN",
    "TRE_MINUS_BTN", "TRE_PLUS_BTN"};
/** The controls the panel also shows in KotOR. */
static const std::unordered_set<std::string> kK1PanelControls {"DESC_LBL"};
/** The controls the panel also shows in TSL. */
static const std::unordered_set<std::string> kTSLPanelControls {"LBL_BAR1", "LBL_BAR2"};

void CharGenSkills::onGUILoaded() {
    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kTSLPanelControls : kK1PanelControls);

    _mainTitle = _controls.MAIN_TITLE_LBL->text().text;

    // Pointing at a rank selects its skill. Every minus and plus button
    // lowers or raises the selected skill.
    for (auto &row : rows()) {
        SkillType skill = row.skill;
        gui::Label &label = row.label;
        gui::Button &points = row.points;
        row.points.setOnSelectionChanged([this, skill, &label, &points](bool selected) {
            onSkillPointsSelectionChanged(skill, label, points, selected);
        });
        row.minus.setOnClick([this]() {
            lowerSelected();
        });
        row.plus.setOnClick([this]() {
            raiseSelected();
        });
    }

    setUpChargenDescription(_game, *_controls.SELECTIONS_REMAINING_LBL, *_controls.LB_DESC);

    _controls.BTN_RECOMMENDED->setOnClick([this]() {
        onRecommendedButtonClick();
    });
    _controls.BTN_ACCEPT->setOnClick([this]() {
        // Points may be left unspent once the player confirms; they are
        // kept for the next level-up.
        if (_points > 0) {
            _game.showConfirmPopup(
                _services.resource.strings.getText(kStrRefUnspentPoints),
                [this]() { accept(); });
            return;
        }
        accept();
    });
    _controls.BTN_BACK->setOnClick([this]() {
        _charGen.openSteps();
    });
    // A rank keeps the keyboard, and its hilight, until another takes it;
    // the plus and minus buttons never take it.
    followKeyboard(*_gui, {"BTN_ACCEPT", "BTN_RECOMMENDED", "BTN_BACK",
                           "COM_MINUS_BTN", "COM_PLUS_BTN", "DEM_MINUS_BTN", "DEM_PLUS_BTN",
                           "STE_MINUS_BTN", "STE_PLUS_BTN", "AWA_MINUS_BTN", "AWA_PLUS_BTN",
                           "PER_MINUS_BTN", "PER_PLUS_BTN", "REP_MINUS_BTN", "REP_PLUS_BTN",
                           "SEC_MINUS_BTN", "SEC_PLUS_BTN", "TRE_MINUS_BTN", "TRE_PLUS_BTN"});
}

std::vector<CharGenSkills::SkillRow> CharGenSkills::rows() const {
    return {
        {SkillType::ComputerUse, *_controls.COMPUTER_USE_LBL, *_controls.COMPUTER_USE_POINTS_BTN, *_controls.COM_MINUS_BTN, *_controls.COM_PLUS_BTN},
        {SkillType::Demolitions, *_controls.DEMOLITIONS_LBL, *_controls.DEMOLITIONS_POINTS_BTN, *_controls.DEM_MINUS_BTN, *_controls.DEM_PLUS_BTN},
        {SkillType::Stealth, *_controls.STEALTH_LBL, *_controls.STEALTH_POINTS_BTN, *_controls.STE_MINUS_BTN, *_controls.STE_PLUS_BTN},
        {SkillType::Awareness, *_controls.AWARENESS_LBL, *_controls.AWARENESS_POINTS_BTN, *_controls.AWA_MINUS_BTN, *_controls.AWA_PLUS_BTN},
        {SkillType::Persuade, *_controls.PERSUADE_LBL, *_controls.PERSUADE_POINTS_BTN, *_controls.PER_MINUS_BTN, *_controls.PER_PLUS_BTN},
        {SkillType::Repair, *_controls.REPAIR_LBL, *_controls.REPAIR_POINTS_BTN, *_controls.REP_MINUS_BTN, *_controls.REP_PLUS_BTN},
        {SkillType::Security, *_controls.SECURITY_LBL, *_controls.SECURITY_POINTS_BTN, *_controls.SEC_MINUS_BTN, *_controls.SEC_PLUS_BTN},
        {SkillType::TreatInjury, *_controls.TREAT_INJURY_LBL, *_controls.TREAT_INJURY_POINTS_BTN, *_controls.TRE_MINUS_BTN, *_controls.TRE_PLUS_BTN}};
}

void CharGenSkills::reset(bool newGame) {
    const CreatureAttributes &attributes = _charGen.character().attributes;
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(attributes.getEffectiveClass()));
    _attributes = attributes;
    _allocationLevel = attributes.getAggregateLevel() + (newGame ? 0 : 1);

    // A level that makes the total level 1 gives the first level's points in
    // place of any left unspent.
    const bool firstLevel = _allocationLevel == 1;
    int levelPoints = clazz->skillPointsForLevel(
        attributes.getAbilityModifier(Ability::Intelligence), firstLevel, _game.isTSL());

    if (newGame) {
        for (auto &row : rows()) {
            _attributes.setSkillRank(row.skill, 0);
        }
        _startingPoints = levelPoints;
        _levelled = kNewCharacterLevelling;
        _effectFeats.clear();
        _controls.MAIN_TITLE_LBL->setTextMessage(_mainTitle);
    } else {
        // A level-up adds this level's points to those left unspent before.
        // A creature other than the player character in control levels
        // under the non-player rules.
        _startingPoints = firstLevel ? levelPoints : attributes.unspentSkillPoints() + levelPoints;
        std::shared_ptr<Creature> creature(_game.party().getLeader());
        _levelled = LevellingCreature {creature->levelsAsPlayerCharacter(), creature->racialType() == RacialType::Droid, creature->tag()};
        _effectFeats = creature->effectFeats();
        _controls.MAIN_TITLE_LBL->setTextMessage(_services.resource.strings.getText(CharacterGeneration::kLevelUpTitleStrRef));
    }
    _points = _startingPoints;

    _startingRanks.clear();
    for (auto &row : rows()) {
        _startingRanks[row.skill] = _attributes.getSkillRank(row.skill);
    }

    _focusedSkill = SkillType::ComputerUse;
    refreshControls();
    refreshFocus();
    // The first skill's rank holds the keyboard as the panel opens.
    _gui->clearActiveControl();
    _gui->selectActiveControl(rows().front().points);
}

void CharGenSkills::refreshControls() {
    _controls.REMAINING_SELECTIONS_LBL->setTextMessage(std::to_string(_points));

    for (auto &row : rows()) {
        int rank = _attributes.getSkillRank(row.skill);
        row.points.setTextMessage(std::to_string(rank));
        row.minus.setVisible(rank > _startingRanks.at(row.skill));
        row.plus.setVisible(!isRestricted(row.skill) && rank != panelMaxSkillRank(row.skill));
    }
}

void CharGenSkills::refreshFocus() {
    bool tsl = _game.isTSL();

    for (auto &row : rows()) {
        bool restricted = isRestricted(row.skill);
        glm::vec3 color;
        glm::vec3 focusedColor;
        if (tsl) {
            // TSL draws a skill the creature may not raise greyed, selected
            // or not, and a class skill in its bonus colour; the selected
            // skill otherwise takes the highlight colour.
            bool classSkill = _attributes.isClassSkill(row.skill, _effectFeats, tsl);
            color = restricted ? kTSLColorDisabledText : (classSkill ? kTSLColorBonus : kTSLColorNewText);
            focusedColor = restricted ? kTSLColorDisabledText : (classSkill ? kTSLColorBonus : kTSLColorNewHighlight);
        } else {
            // KotOR draws a skill the creature may not raise greyed, selected
            // or not, the selected skill yellow and the others blue.
            color = restricted ? kK1ColorDisabledText : kK1ColorBlue;
            focusedColor = restricted ? kK1ColorDisabledText : kColorYellow;
        }
        if (row.skill == _focusedSkill) {
            color = focusedColor;
        }
        row.label.setTextColor(color);
        row.points.setTextColor(color);
    }

    bool classSkill = _attributes.isClassSkill(_focusedSkill, _effectFeats, tsl);
    _controls.CLASSSKL_LBL->setTextMessage(_services.resource.strings.getText(
        classSkill ? kStrRefClassSkill : kStrRefCrossClassSkill));
    if (tsl) {
        _controls.CLASSSKL_LBL->setTextColor(classSkill ? kTSLColorBonus : kTSLColorNewText);
    }
    const Skill &skill = *_services.game.skills.get(_focusedSkill);
    _controls.COST_POINTS_LBL->setTextMessage(std::to_string(_attributes.getSkillPointCost(skill, _focusedSkill, _effectFeats, tsl)));

    _controls.LB_DESC->clearItems();
    _controls.LB_DESC->addTextLinesAsItems(skill.description);
}

int CharGenSkills::panelMaxSkillRank(SkillType skill) const {
    return CreatureAttributes::maxSkillRank(_attributes.isClassSkill(skill, _effectFeats, _game.isTSL()), _allocationLevel);
}

bool CharGenSkills::isRestricted(SkillType skill) const {
    const Skill &rules = *_services.game.skills.get(skill);
    return !canRaiseSkill(rules, skill, _levelled, _game.isTSL());
}

void CharGenSkills::updateCharacter() {
    Character character(_charGen.character());
    for (auto &skillRank : _attributes.skillRanks()) {
        character.attributes.setSkillRank(skillRank.first, skillRank.second);
    }
    character.attributes.setUnspentSkillPoints(_points);
    _charGen.setCharacter(std::move(character));
}

void CharGenSkills::accept() {
    updateCharacter();
    _charGen.acceptScreen();
}

void CharGenSkills::onRecommendedButtonClick() {
    _points = _startingPoints;
    for (auto &[skill, rank] : _startingRanks) {
        _attributes.setSkillRank(skill, rank);
    }
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(_attributes.getEffectiveClass()));
    addRecommendedSkills(
        _services.game.skills, _attributes, *clazz, _points, _allocationLevel,
        _levelled, _effectFeats, _game.isTSL());
    refreshControls();
}

void CharGenSkills::onMinusButtonClick() {
    const SkillType skill = _focusedSkill;
    int rank = _attributes.getSkillRank(skill);
    if (rank <= _startingRanks.at(skill)) {
        return;
    }
    _attributes.setSkillRank(skill, rank - 1);
    _points += _attributes.getSkillPointCost(*_services.game.skills.get(skill), skill, _effectFeats, _game.isTSL());
    refreshControls();
}

void CharGenSkills::onPlusButtonClick() {
    bool tsl = _game.isTSL();
    const SkillType skill = _focusedSkill;

    switch (skillRaiseRefusal(*_services.game.skills.get(skill), skill, _levelled, tsl)) {
    case SkillRaiseRefusal::NotPlayerCharacter:
        _game.showMessagePopup(_services.resource.strings.getText(kStrRefNotForNPC));
        return;
    case SkillRaiseRefusal::Droid:
        _game.showMessagePopup(_services.resource.strings.getText(kStrRefNotForDroid));
        return;
    default:
        break;
    }

    // Below the panel's maximum a rank the points cover is bought;
    // otherwise the message says what is short, the points or the rank.
    const Skill &rules = *_services.game.skills.get(skill);
    const int maxRank = panelMaxSkillRank(skill);
    const bool affordable = _points >= _attributes.getSkillPointCost(rules, skill, _effectFeats, tsl);
    if (_attributes.getSkillRank(skill) < maxRank && affordable) {
        _attributes.increaseSkillRank(rules, skill, _points, _allocationLevel, _effectFeats, tsl);
        refreshControls();
        return;
    }
    if (!affordable) {
        _game.showMessagePopup(_services.resource.strings.getText(kStrRefNotEnoughPoints));
        return;
    }
    // The message names the maximum rank.
    int strRef = _attributes.isClassSkill(skill, _effectFeats, tsl) ? kStrRefMaxClassSkillRank : kStrRefMaxCrossClassSkillRank;
    _game.showMessagePopup(_game.getInterfaceText(strRef, {{0, std::to_string(maxRank)}}));
}

void CharGenSkills::onSkillPointsSelectionChanged(SkillType skill, Label &label, Button &points, bool selected) {
    // The hovered row's name and points pulse.
    label.setTextPulsing(selected);
    points.setTextPulsing(selected);
    if (!selected) {
        return;
    }
    _focusedSkill = skill;
    refreshFocus();
}

void CharGenSkills::selectFirstEntryForCapture() {
    _controls.COMPUTER_USE_POINTS_BTN->setSelected(true);
}

} // namespace game

} // namespace reone
