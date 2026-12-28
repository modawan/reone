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

#include "reone/game/gui/chargen/powers.h"

#include <algorithm>

#include "reone/game/d20/class.h"
#include "reone/game/d20/recommended.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/chargen/iconselection.h"
#include "reone/game/gui/chargen/panel.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/listbox.h"
#include "reone/resource/strings.h"

using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kStrRefPower = 42488;
static constexpr int kStrRefPowerKnown = 42185;
static constexpr int kStrRefPowerUnavailable = 42186;
static constexpr int kStrRefPowerGranted = 111634;
static constexpr int kStrRefPowerDeniedToCompanion = 42470;
static constexpr int kStrRefNoPicksLeft = 42529;
static constexpr int kStrRefRecommendedPowers = 42257;
static constexpr int kStrRefPicksLeft = 125861;
static constexpr int kStrRefPicksLeftK1 = 48210;

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "ACCEPT_BTN", "BACK_BTN", "LBL_POWER", "LB_DESC", "LB_POWERS", "MAIN_TITLE_LBL",
    "RECOMMENDED_BTN", "REMAINING_BOX_LBL", "REMAINING_SELECTIONS_LBL", "SELECTIONS_REMAINING_LBL", "SELECT_BTN", "SUB_TITLE_LBL"};
/** The controls the panel also shows in KotOR. */
static const std::unordered_set<std::string> kK1PanelControls {"DESC_LBL"};
/** The controls the panel also shows in TSL. */
static const std::unordered_set<std::string> kTSLPanelControls {"LBL_BAR1", "LBL_BAR2"};

void CharGenPowers::onGUILoaded() {
    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kTSLPanelControls : kK1PanelControls);
    _defaultPowerNameText = _controls.LBL_POWER->text().text;
    const std::string power = " " + _services.resource.strings.getText(kStrRefPower);
    _selectText = _services.resource.strings.getText(CharacterGeneration::kSelectStrRef) + power;
    _removeText = _services.resource.strings.getText(CharacterGeneration::kRemoveStrRef) + power;
    _selectHilightTextColor = _controls.SELECT_BTN->text().selectedColor;

    setUpChargenDescription(_game, *_controls.SELECTIONS_REMAINING_LBL, *_controls.LB_DESC);

    IconSelectionCallbacks callbacks;
    callbacks.onItemFocus = [this](const std::string &item) {
        onPowerFocused(item);
    };
    callbacks.onItemFocusCleared = [this]() {
        resetFocusedPowerName();
        refreshSelectButton(PowerStatus::Unavailable);
    };
    callbacks.onItemDoubleClick = [this](const std::string &item) {
        onPowerActivated(item);
    };
    _controls.ICONCHAIN_POWERS = addIconSelectionChain(
        *_gui,
        _game,
        _services,
        "ICONCHAIN_POWERS",
        *_controls.LB_POWERS,
        _hilightColor,
        std::move(callbacks));

    _controls.LB_POWERS->setVisible(false);
    _controls.SELECT_BTN->setOnClick([this]() {
        activateFocusedPower();
    });
    _controls.SELECT_BTN->setVisible(true);
    _controls.RECOMMENDED_BTN->setOnClick([this]() {
        recommendPowers();
    });
    _controls.ACCEPT_BTN->setOnClick([this]() {
        accept();
    });
    _controls.BACK_BTN->setOnClick([this]() {
        _charGen.openSteps();
    });
    followKeyboard(*_gui, {"RECOMMENDED_BTN", "SELECT_BTN", "ACCEPT_BTN", "BACK_BTN"});
}

void CharGenPowers::reset(bool levelUp) {
    const CreatureAttributes &attributes = _charGen.character().attributes;
    const auto [clazz, classLevel] = _charGen.levelledClass();
    _powerGain = clazz->getPowerGain(classLevel);

    // A level-up is the leader's. Only a creature flagged as the player
    // character, also a companion standing in for it, may pick Affect Mind
    // and Dominate; recommendations go to a creature levelling as the player
    // character. A new character is the player character, balanced between
    // the light and dark sides.
    std::shared_ptr<Creature> levelled(levelUp ? _game.party().getLeader() : nullptr);
    _isPC = !levelled || levelled->isPC();
    _playerCharacter = !levelled || levelled->levelsAsPlayerCharacter();
    _goodEvil = levelled ? levelled->goodEvil() : CharacterGeneration::kNewCharacterGoodEvil;
    // The powers the coming level grants are known from the start of the
    // level-up; the levelled creature does not know them yet. A new
    // character is granted none.
    _grantedPowers.clear();
    if (levelled) {
        for (auto power : attributes.spells()) {
            if (!levelled->attributes().hasSpell(power)) {
                _grantedPowers.insert(power);
            }
        }
    }

    _selectedPowers.clear();
    _chart = _services.game.spells.getPowerChart(*clazz);
    refreshAvailablePowers();
    _controls.LB_DESC->clearItems();
    resetFocusedPowerName();
    refreshControls();
    refreshIconChain();
}

bool CharGenPowers::handle(const input::Event &event) {
    return clickOnEnter(*this, event, "ACCEPT_BTN") || GameGUI::handle(event);
}

int CharGenPowers::remainingPicks() const {
    return _powerGain - static_cast<int>(_selectedPowers.size());
}

CharGenPowers::PowerStatus CharGenPowers::getPowerStatus(SpellType power) const {
    if (_charGen.character().attributes.hasSpell(power) && _grantedPowers.count(power) == 0) {
        return PowerStatus::Known;
    }
    if (_selectedPowers.count(power) > 0) {
        return PowerStatus::Chosen;
    }
    if (_availablePowers.count(power) > 0) {
        return PowerStatus::Available;
    }
    if (_grantedPowers.count(power) > 0) {
        return PowerStatus::Granted;
    }
    return PowerStatus::Unavailable;
}

IconChain::State CharGenPowers::getIconState(SpellType power) const {
    switch (getPowerStatus(power)) {
    case PowerStatus::Known:
    case PowerStatus::Granted:
        return IconChain::State::Owned;
    case PowerStatus::Chosen:
        return IconChain::State::Selectable;
    case PowerStatus::Available:
        return ISpells::isPickDenied(power, _isPC) ? IconChain::State::Locked : IconChain::State::Selectable;
    case PowerStatus::Unavailable:
        return IconChain::State::Locked;
    }
    return IconChain::State::Locked;
}

void CharGenPowers::refreshAvailablePowers() {
    auto candidates = _services.game.spells.getLevelUpCandidates(
        _charGen.character().attributes, *_charGen.levelledClass().first, _selectedPowers);
    _availablePowers = std::set<SpellType>(candidates.begin(), candidates.end());
}

void CharGenPowers::refreshControls() {
    _controls.REMAINING_SELECTIONS_LBL->setTextMessage(std::to_string(remainingPicks()));
}

void CharGenPowers::refreshIconChain() {
    addPowerChartItems(*_controls.ICONCHAIN_POWERS, _chart, _services.game.spells, nullptr);
    refreshIconStates();
    _controls.ICONCHAIN_POWERS->setVisible(true);

    // The top-left power is focused and described on open, and the chart
    // holds the keyboard, so the arrows move through it.
    if (!_chart.empty() && _chart.front().slots[0]) {
        std::string topLeft = chartTag(static_cast<int>(*_chart.front().slots[0]));
        _controls.ICONCHAIN_POWERS->focusItem(topLeft);
    }
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_controls.ICONCHAIN_POWERS);
}

void CharGenPowers::refreshIconStates() {
    for (const auto &row : _chart) {
        for (const auto &power : row.slots) {
            if (!power) {
                continue;
            }
            std::string tag = chartTag(static_cast<int>(*power));
            _controls.ICONCHAIN_POWERS->setItemSelected(tag, getPowerStatus(*power) == PowerStatus::Chosen);
            _controls.ICONCHAIN_POWERS->setItemState(tag, getIconState(*power));
        }
    }
    // The arrow into a slot is hidden when its power is out of reach.
    addPowerChartLinks(*_controls.ICONCHAIN_POWERS, _chart, [this](SpellType power) {
        return getIconState(power) != IconChain::State::Locked;
    });
    if (const IconChain::Item *item = _controls.ICONCHAIN_POWERS->focusedItem()) {
        _controls.ICONCHAIN_POWERS->focusItem(item->tag);
    }
}

void CharGenPowers::updateCharacter() {
    Character character(_charGen.character());
    for (auto power : _selectedPowers) {
        character.attributes.addSpell(power);
    }
    _charGen.setCharacter(std::move(character));
}

void CharGenPowers::pickPower(SpellType power) {
    switch (getPowerStatus(power)) {
    case PowerStatus::Available:
        if (ISpells::isPickDenied(power, _isPC)) {
            showMessage(kStrRefPowerDeniedToCompanion);
            return;
        }
        if (remainingPicks() <= 0) {
            showMessage(kStrRefNoPicksLeft);
            return;
        }
        _selectedPowers.insert(power);
        break;
    case PowerStatus::Chosen:
        removeSelectedPower(power);
        break;
    case PowerStatus::Known:
        showMessage(kStrRefPowerKnown);
        return;
    case PowerStatus::Unavailable:
        showMessage(kStrRefPowerUnavailable);
        return;
    case PowerStatus::Granted:
        // K1 grants no powers this way.
        showMessage(kStrRefPowerGranted);
        return;
    }

    refreshAvailablePowers();
    refreshControls();
    refreshIconStates();
}

void CharGenPowers::removeSelectedPower(SpellType power) {
    _selectedPowers.erase(power);

    // A chosen power that relied on the removed one goes with it.
    const CreatureAttributes &attributes = _charGen.character().attributes;
    const CreatureClass &clazz = *_charGen.levelledClass().first;
    bool removed;
    do {
        removed = false;
        for (auto selected : _selectedPowers) {
            std::set<SpellType> others(_selectedPowers);
            others.erase(selected);
            if (!_services.game.spells.isLevelUpCandidate(selected, attributes, clazz, others)) {
                _selectedPowers.erase(selected);
                removed = true;
                break;
            }
        }
    } while (removed);
}

void CharGenPowers::recommendPowers() {
    // A class that casts no spells is recommended no powers.
    const CreatureClass &clazz = *_charGen.levelledClass().first;
    std::vector<SpellType> powers;
    if (clazz.isSpellCaster()) {
        // A character other than the player character is never recommended a
        // power it cannot pick.
        const auto &spells = _services.game.spells;
        const auto &attributes = _charGen.character().attributes;
        powers = reone::game::recommendPowers(
            spells,
            [&](const std::set<SpellType> &chosen) {
                auto candidates = spells.getLevelUpCandidates(attributes, clazz, chosen);
                candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                                [this](SpellType power) { return ISpells::isPickDenied(power, _playerCharacter); }),
                                 candidates.end());
                return candidates;
            },
            _powerGain,
            _goodEvil <= kDarkSideMaxGoodEvil ? Alignment::DarkSide : Alignment::LightSide);
    }

    // The recommendation replaces the current picks, and a box names those
    // it picked.
    _selectedPowers.clear();
    refreshAvailablePowers();
    std::vector<SpellType> picked;
    for (auto power : powers) {
        if (_availablePowers.count(power) > 0) {
            _selectedPowers.insert(power);
            picked.push_back(power);
            refreshAvailablePowers();
        }
    }
    refreshControls();
    refreshIconStates();
    _charGen.infoBox().showPowers(kStrRefRecommendedPowers, picked);
}

void CharGenPowers::accept() {
    // The screen can be left with picks to spare only once nothing more can
    // be chosen: a power the creature may not pick does not count.
    const bool pickable = std::any_of(_availablePowers.begin(), _availablePowers.end(), [this](SpellType power) {
        return !ISpells::isPickDenied(power, _isPC);
    });
    if (remainingPicks() > 0 && pickable) {
        showMessage(_game.isTSL() ? kStrRefPicksLeft : kStrRefPicksLeftK1);
        return;
    }
    updateCharacter();
    _charGen.acceptScreen();
}

void CharGenPowers::showMessage(int strRef) {
    _game.showMessagePopup(_services.resource.strings.getText(strRef));
}

void CharGenPowers::describePower(SpellType power) {
    auto spell = _services.game.spells.get(power);
    _controls.LBL_POWER->setTextMessage(spell->name);
    _controls.LB_DESC->clearItems();
    _controls.LB_DESC->addTextLinesAsItems(spell->description);

    refreshSelectButton(getPowerStatus(power));
}

// Select reads "remove" for a power the character has or has chosen, and is
// coloured as on the feats screen, still answering for a power it cannot
// choose.
void CharGenPowers::refreshSelectButton(PowerStatus status) {
    bool remove = status == PowerStatus::Chosen || status == PowerStatus::Known || status == PowerStatus::Granted;
    bool pickable = status == PowerStatus::Available || status == PowerStatus::Chosen;
    _controls.SELECT_BTN->setTextMessage(remove ? _removeText : _selectText);
    styleSelectButton(*_controls.SELECT_BTN, _game.isTSL(), pickable, _selectHilightTextColor);
}

void CharGenPowers::resetFocusedPowerName() {
    _controls.LBL_POWER->setTextMessage(_defaultPowerNameText);
}

void CharGenPowers::onPowerFocused(const std::string &power) {
    describePower(static_cast<SpellType>(std::stoi(power)));
}

void CharGenPowers::onPowerActivated(const std::string &power) {
    pickPower(static_cast<SpellType>(std::stoi(power)));
}

void CharGenPowers::selectFirstEntryForCapture() {
    for (const auto &row : _chart) {
        for (const auto &power : row.slots) {
            if (power && getPowerStatus(*power) == PowerStatus::Available) {
                _controls.ICONCHAIN_POWERS->focusItem(chartTag(static_cast<int>(*power)));
                pickPower(*power);
                return;
            }
        }
    }
}

void CharGenPowers::activateFocusedPower() {
    const IconChain::Item *item = _controls.ICONCHAIN_POWERS->focusedItem();
    if (!item) {
        return;
    }
    onPowerActivated(item->tag);
}

} // namespace game

} // namespace reone
