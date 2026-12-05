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

#include "reone/game/gui/chargen/abilities.h"

#include <array>

#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/recommended.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/resource/strings.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kStartingPoints = 30;
static constexpr int kMaxAbilityScore = 18;
/** The points a level-up gives to spend on abilities. */
static constexpr int kLevelUpPoints = 1;

/** TSL's title of the points a level-up has left. */
static constexpr int kLevelUpPointsRemainingStrRef = 210;
static constexpr int kPointsRemainingStrRef = 48729;
static constexpr int kK1PointsRemainingStrRef = 48217;
static constexpr int kMinimumScoreStrRef = 42180;
static constexpr int kMaximumScoreStrRef = 42181;

static const std::unordered_map<Ability, int> g_descStrRefByAbility {
    {Ability::Strength, 222},
    {Ability::Dexterity, 223},
    {Ability::Constitution, 224},
    {Ability::Intelligence, 226},
    {Ability::Wisdom, 225},
    {Ability::Charisma, 227}};

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "BTN_ACCEPT", "BTN_BACK", "BTN_RECOMMENDED", "STR_LBL", "STR_MINUS_BTN", "STR_PLUS_BTN",
    "STR_POINTS_BTN", "DEX_LBL", "DEX_MINUS_BTN", "DEX_PLUS_BTN", "DEX_POINTS_BTN", "CON_LBL",
    "CON_MINUS_BTN", "CON_PLUS_BTN", "CON_POINTS_BTN", "INT_LBL", "INT_MINUS_BTN", "INT_PLUS_BTN",
    "INT_POINTS_BTN", "WIS_LBL", "WIS_MINUS_BTN", "WIS_PLUS_BTN", "WIS_POINTS_BTN", "CHA_LBL",
    "CHA_MINUS_BTN", "CHA_PLUS_BTN", "CHA_POINTS_BTN", "COST_LBL", "COST_POINTS_LBL", "LB_DESC",
    "MAIN_TITLE_LBL", "REMAINING_BOX_LBL", "REMAINING_SELECTIONS_LBL", "SELECTIONS_REMAINING_LBL", "SUB_TITLE_LBL"};
/** The controls the panel also shows in KotOR. */
static const std::unordered_set<std::string> kK1PanelControls {"DESC_LBL", "LBL_ABILITY_MOD", "LBL_MODIFIER"};
/** The controls the panel also shows in TSL. */
static const std::unordered_set<std::string> kTSLPanelControls {
    "LBL_BAR1", "LBL_BAR2", "LBL_BAR3", "LBL_BAR4", "LBL_BONUS_STR", "LBL_BONUS_DEX",
    "LBL_BONUS_CON", "LBL_BONUS_INT", "LBL_BONUS_WIS", "LBL_BONUS_CHA", "LBL_PORTRAIT"};

void CharGenAbilities::onGUILoaded() {
    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kTSLPanelControls : kK1PanelControls);

    setUpChargenDescription(_game, *_controls.SELECTIONS_REMAINING_LBL, *_controls.LB_DESC);

    _mainTitle = _controls.MAIN_TITLE_LBL->text().text;
    _selectionsRemainingTitle = _controls.SELECTIONS_REMAINING_LBL->text().text;
    // KotOR draws the selected ability yellow and the others blue; TSL draws
    // the selected ability in the highlight colour and the others in the
    // colour the layout gives the Strength label.
    _focusedRowColor = _game.isTSL() ? kTSLColorNewHighlight : kColorYellow;
    _rowColor = _game.isTSL() ? _controls.STR_LBL->text().color : kK1ColorBlue;

    _controls.BTN_ACCEPT->setOnClick([this]() {
        onAcceptButtonClick();
    });
    _controls.BTN_BACK->setOnClick([this]() {
        _charGen.openSteps();
    });
    _controls.BTN_RECOMMENDED->setOnClick([this]() {
        onRecommendedButtonClick();
    });

    // Pointing at a score selects its ability: the row lights up and the
    // ability's description and the cost of its next point are shown, and the
    // hovered row's name and points pulse. Every minus and plus button lowers
    // or raises the selected ability.
    for (Ability ability : kAbilities) {
        auto controls = getAbilityControls(ability);
        controls.points->setOnSelectionChanged([this, ability](bool selected) {
            auto row = getAbilityControls(ability);
            row.label->setTextPulsing(selected);
            row.points->setTextPulsing(selected);
            if (selected) {
                focusAbility(ability);
            }
        });
        controls.minus->setOnClick([this]() {
            lowerSelected();
        });
        controls.plus->setOnClick([this]() {
            raiseSelected();
        });
    }
    // A score keeps the keyboard, and its hilight, until another takes it;
    // the plus and minus buttons never take it.
    followKeyboard(*_gui, {"BTN_ACCEPT", "BTN_RECOMMENDED", "BTN_BACK",
                           "STR_MINUS_BTN", "STR_PLUS_BTN", "DEX_MINUS_BTN", "DEX_PLUS_BTN",
                           "CON_MINUS_BTN", "CON_PLUS_BTN", "INT_MINUS_BTN", "INT_PLUS_BTN",
                           "WIS_MINUS_BTN", "WIS_PLUS_BTN", "CHA_MINUS_BTN", "CHA_PLUS_BTN"});
}

CharGenAbilities::AbilityControls CharGenAbilities::getAbilityControls(Ability ability) const {
    // The rows in the order of the abilities' numbers.
    const std::array<AbilityControls, kAbilities.size()> rows {{{_controls.STR_LBL, _controls.STR_POINTS_BTN, _controls.STR_MINUS_BTN, _controls.STR_PLUS_BTN, _controls.LBL_BONUS_STR},
                                                                {_controls.DEX_LBL, _controls.DEX_POINTS_BTN, _controls.DEX_MINUS_BTN, _controls.DEX_PLUS_BTN, _controls.LBL_BONUS_DEX},
                                                                {_controls.CON_LBL, _controls.CON_POINTS_BTN, _controls.CON_MINUS_BTN, _controls.CON_PLUS_BTN, _controls.LBL_BONUS_CON},
                                                                {_controls.INT_LBL, _controls.INT_POINTS_BTN, _controls.INT_MINUS_BTN, _controls.INT_PLUS_BTN, _controls.LBL_BONUS_INT},
                                                                {_controls.WIS_LBL, _controls.WIS_POINTS_BTN, _controls.WIS_MINUS_BTN, _controls.WIS_PLUS_BTN, _controls.LBL_BONUS_WIS},
                                                                {_controls.CHA_LBL, _controls.CHA_POINTS_BTN, _controls.CHA_MINUS_BTN, _controls.CHA_PLUS_BTN, _controls.LBL_BONUS_CHA}}};
    return rows[static_cast<int>(ability)];
}

void CharGenAbilities::reset(bool newGame) {
    _levelUp = !newGame;
    _attributes = _charGen.character().attributes;
    _points = newGame ? kStartingPoints : kLevelUpPoints;

    if (newGame) {
        for (Ability ability : kAbilities) {
            _attributes.setAbilityScore(ability, CharacterGeneration::kMinAbilityScore);
        }
        _controls.MAIN_TITLE_LBL->setTextMessage(_mainTitle);
    } else {
        _controls.MAIN_TITLE_LBL->setTextMessage(_services.resource.strings.getText(CharacterGeneration::kLevelUpTitleStrRef));
    }
    // KotOR's level-up keeps the layout's title of the points left, in the
    // game's language; TSL's has its own.
    _controls.SELECTIONS_REMAINING_LBL->setTextMessage(
        !newGame && _game.isTSL() ? _services.resource.strings.getText(kLevelUpPointsRemainingStrRef) : _selectionsRemainingTitle);
    for (Ability ability : kAbilities) {
        _startingScores[static_cast<size_t>(ability)] = _attributes.getAbilityScore(ability);
    }

    if (_game.isTSL()) {
        _controls.LBL_PORTRAIT->setBorderFill(_charGen.characterPortrait(false));
    }

    _focusedAbility = Ability::Strength;
    refreshControls();
    // Strength's score holds the keyboard as the panel opens.
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_controls.STR_POINTS_BTN);
}

void CharGenAbilities::refreshControls() {
    _controls.REMAINING_SELECTIONS_LBL->setTextMessage(std::to_string(_points));

    for (Ability ability : kAbilities) {
        auto controls = getAbilityControls(ability);
        int score = _attributes.getAbilityScore(ability);
        controls.points->setTextMessage(std::to_string(score));

        // Outside a level-up minus shows unless the score is 8, and plus
        // unless it is 18. A level-up has no maximum, and a score goes back no
        // further than where it started.
        if (_levelUp) {
            controls.minus->setVisible(score > _startingScores[static_cast<size_t>(ability)]);
            controls.plus->setVisible(true);
        } else {
            controls.minus->setVisible(score != CharacterGeneration::kMinAbilityScore);
            controls.plus->setVisible(score != kMaxAbilityScore);
        }

        // TSL shows every modifier, K1 only that of the selected ability.
        if (_game.isTSL()) {
            controls.bonus->setTextMessage(getModifierText(ability));
        }
    }

    focusAbility(_focusedAbility);
}

void CharGenAbilities::focusAbility(Ability ability) {
    _focusedAbility = ability;

    for (Ability other : kAbilities) {
        auto controls = getAbilityControls(other);
        glm::vec3 color {other == ability ? _focusedRowColor : _rowColor};
        controls.label->setTextColor(color);
        controls.points->setTextColor(color);
    }

    _controls.COST_POINTS_LBL->setTextMessage(std::to_string(getPointCost(_attributes.getAbilityScore(ability))));
    if (!_game.isTSL()) {
        _controls.LBL_ABILITY_MOD->setTextMessage(getModifierText(ability));
    }

    std::string description(_services.resource.strings.getText(g_descStrRefByAbility.at(ability)));
    _controls.LB_DESC->clearItems();
    _controls.LB_DESC->addTextLinesAsItems(description);
}

int CharGenAbilities::getPointCost(int score) const {
    // A level-up point always raises a score by one. Outside a level-up the
    // cost of the next point follows the score's modifier: 1 up to 13, 2 at
    // 14 and 15, and 3 from 16.
    if (_levelUp) {
        return kLevelUpPoints;
    }
    return getAbilityPointCostFromScore(score);
}

std::string CharGenAbilities::getModifierText(Ability ability) const {
    int modifier = _attributes.getAbilityModifier(ability);
    if (modifier > 0) {
        return "+" + std::to_string(modifier);
    }
    if (modifier < 0) {
        return std::to_string(modifier);
    }
    return "-";
}

void CharGenAbilities::showMessage(int strRef) {
    _game.showMessagePopup(_services.resource.strings.getText(strRef));
}

void CharGenAbilities::updateCharacter() {
    Character character(_charGen.character());
    for (Ability ability : kAbilities) {
        character.attributes.setAbilityScore(ability, _attributes.getAbilityScore(ability));
    }
    _charGen.setCharacter(std::move(character));
}

void CharGenAbilities::onAcceptButtonClick() {
    // Every point must be spent, the level-up point included.
    if (_points > 0) {
        showMessage(_game.isTSL() ? kPointsRemainingStrRef : kK1PointsRemainingStrRef);
        return;
    }
    updateCharacter();
    _charGen.acceptScreen();
}

void CharGenAbilities::onRecommendedButtonClick() {
    // A level-up puts its point into the class's primary ability. Otherwise
    // the class's recommended scores replace the chosen ones, which TSL
    // allows at any time and K1 only while points remain.
    if (_points <= 0 && (_levelUp || !_game.isTSL())) {
        return;
    }
    ClassType classType = _charGen.character().attributes.getEffectiveClass();
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(classType));
    if (_levelUp) {
        // A level-up's point is not held back by any score.
        const Ability ability = recommendLevelUpAbility(*clazz, _attributes);
        _attributes.setAbilityScore(ability, _attributes.getAbilityScore(ability) + 1);
    } else {
        for (Ability ability : kAbilities) {
            _attributes.setAbilityScore(ability, clazz->defaultAttributes().getAbilityScore(ability));
        }
    }
    _points = 0;
    refreshControls();
}

void CharGenAbilities::onMinusButtonClick() {
    // Lowering a score refunds what raising it to that score cost. Creation
    // lowers no score below 8, saying so, and a level-up none below where it
    // started.
    const Ability ability = _focusedAbility;
    const int score = _attributes.getAbilityScore(ability);
    const int floor = _levelUp ? _startingScores[static_cast<size_t>(ability)] : CharacterGeneration::kMinAbilityScore;
    if (score <= floor) {
        if (!_levelUp) {
            showMessage(kMinimumScoreStrRef);
        }
        return;
    }
    _points += getPointCost(score - 1);
    _attributes.setAbilityScore(ability, score - 1);
    refreshControls();
}

void CharGenAbilities::onPlusButtonClick() {
    // Outside a level-up no score is raised past 18, which is said.
    const Ability ability = _focusedAbility;
    if (_points <= 0) {
        return;
    }
    const int score = _attributes.getAbilityScore(ability);
    if (!_levelUp && score >= kMaxAbilityScore) {
        showMessage(kMaximumScoreStrRef);
        return;
    }
    const int cost = getPointCost(score);
    if (_points < cost) {
        return;
    }
    _points -= cost;
    _attributes.setAbilityScore(ability, score + 1);
    refreshControls();
}

} // namespace game

} // namespace reone
