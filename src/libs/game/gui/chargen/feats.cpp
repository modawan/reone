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

#include "reone/game/gui/chargen/feats.h"

#include "reone/game/gui/chargen/iconselection.h"
#include "reone/game/gui/chargen/panel.h"

#include "reone/game/d20/class.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/recommended.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/listbox.h"
#include "reone/resource/strings.h"

#include <algorithm>

using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

/** The subtitle of the choice of bonus feats. */
static constexpr int kBonusFeatsTitleStrRef = 1316;

/**
 * The word the select button names a feat with, and the title of the box
 * naming the recommended feats.
 */
static constexpr int kFeatStrRef = 42487;
static constexpr int kRecommendedFeatsStrRef = 42256;

/**
 * The messages for a pick: no feats left to choose, a feat the level grants,
 * a feat already held, and one that cannot be chosen.
 */
static constexpr int kNoPicksLeftStrRef = 42530;
static constexpr int kGrantedFeatStrRef = 42183;
static constexpr int kOwnedFeatStrRef = 42182;
static constexpr int kUnavailableFeatStrRef = 42184;

/** The message for an accept while a feat can still be chosen. */
static constexpr int kK1FeatsLeftStrRef = 48215;
static constexpr int kTSLFeatsLeftStrRef = 48730;

static IconChain::State getIconState(CharGenFeats::FeatStatus status) {
    switch (status) {
    case CharGenFeats::FeatStatus::Owned:
    case CharGenFeats::FeatStatus::Granted:
        return IconChain::State::Owned;
    case CharGenFeats::FeatStatus::Available:
    case CharGenFeats::FeatStatus::Chosen:
        return IconChain::State::Selectable;
    default:
        return IconChain::State::Locked;
    }
}

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "BTN_ACCEPT", "BTN_BACK", "BTN_RECOMMENDED", "BTN_SELECT", "LBL_NAME", "LB_DESC",
    "LB_FEATS", "MAIN_TITLE_LBL", "REMAINING_BOX_LBL", "STD_REMAINING_SELECTIONS_LBL", "STD_SELECTIONS_REMAINING_LBL", "SUB_TITLE_LBL"};
/** The controls the panel also shows in KotOR. */
static const std::unordered_set<std::string> kK1PanelControls {"DESC_LBL"};
/** The controls the panel also shows in TSL. */
static const std::unordered_set<std::string> kTSLPanelControls {"LBL_BAR1", "LBL_BAR2"};

void CharGenFeats::onGUILoaded() {
    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kTSLPanelControls : kK1PanelControls);
    _defaultFeatNameText = _controls.LBL_NAME->text().text;
    _defaultMainTitleText = _controls.MAIN_TITLE_LBL->text().text;
    _defaultSubTitleText = _controls.SUB_TITLE_LBL->text().text;
    std::string featText(_services.resource.strings.getText(kFeatStrRef));
    _selectText = _services.resource.strings.getText(CharacterGeneration::kSelectStrRef) + " " + featText;
    _removeText = _services.resource.strings.getText(CharacterGeneration::kRemoveStrRef) + " " + featText;
    _selectHilightTextColor = _controls.BTN_SELECT->text().selectedColor;

    setUpChargenDescription(_game, *_controls.STD_SELECTIONS_REMAINING_LBL, *_controls.LB_DESC);

    IconSelectionCallbacks callbacks;
    callbacks.onItemFocus = [this](const std::string &item) {
        onFeatFocused(item);
    };
    callbacks.onItemFocusCleared = [this]() {
        resetFocusedFeatName();
        refreshSelectButton(FeatStatus::Unavailable);
    };
    callbacks.onItemDoubleClick = [this](const std::string &item) {
        onFeatActivated(item);
    };
    _controls.ICONCHAIN_FEATS = addIconSelectionChain(
        *_gui,
        _game,
        _services,
        "ICONCHAIN_FEATS",
        *_controls.LB_FEATS,
        _hilightColor,
        std::move(callbacks));
    _controls.ICONCHAIN_FEATS->setVisible(false);

    _controls.LB_FEATS->setVisible(false);

    _controls.BTN_ACCEPT->setOnClick([this]() {
        accept();
    });
    _controls.BTN_BACK->setOnClick([this]() {
        _selectedFeats.clear();
        // On a level-up, Back returns to the level-up panel, which enters
        // the feats step again and so takes back the level's feats, the
        // normal feats accepted before its bonus feats among them.
        _charGen.openSteps();
    });
    _controls.BTN_SELECT->setOnClick([this]() {
        activateFocusedFeat();
    });
    _controls.BTN_RECOMMENDED->setOnClick([this]() {
        recommendFeats();
    });
    followKeyboard(*_gui, {"BTN_ACCEPT", "BTN_RECOMMENDED", "BTN_BACK", "BTN_SELECT"});
}

void CharGenFeats::reset(bool levelUp, bool bonus, std::set<FeatType> originalFeats, std::vector<FeatType> grantedFeats) {
    _levelUp = levelUp;
    _bonus = bonus;
    _originalFeats = std::move(originalFeats);
    _grantedFeats = std::move(grantedFeats);
    // A level-up character's effects give it feats; a new character has none.
    _effectFeats = levelUp ? _game.party().getLeader()->effectFeats() : std::set<FeatType>();
    _chart.clear();
    _selectedFeats.clear();
    _availableFeats.clear();
    _controls.LB_DESC->clearItems();
    resetFocusedFeatName();

    auto &strings = _services.resource.strings;
    _controls.MAIN_TITLE_LBL->setTextMessage(levelUp ? strings.getText(CharacterGeneration::kLevelUpTitleStrRef) : _defaultMainTitleText);
    _controls.SUB_TITLE_LBL->setTextMessage(bonus ? strings.getText(kBonusFeatsTitleStrRef) : _defaultSubTitleText);

    loadChart();
    buildAvailableFeats();

    refreshControls();

    // The top-left feat is focused and described from the start, and the
    // chart holds the keyboard, so the arrows move through it.
    if (!_chart.empty()) {
        std::string topLeft(chartTag(static_cast<int>(_chart.front()[0])));
        _controls.ICONCHAIN_FEATS->focusItem(topLeft);
    }
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_controls.ICONCHAIN_FEATS);
}

bool CharGenFeats::handle(const input::Event &event) {
    // A controller has West to choose the feat, and accepts with South.
    const bool controller = event.type == input::EventType::KeyDown && event.key.gamepadKey != input::KeyCode::Unknown;
    return clickOnEnter(*this, event, controller ? "BTN_ACCEPT" : "BTN_SELECT") || GameGUI::handle(event);
}

CreatureAttributes CharGenFeats::choiceAttributes() const {
    return _levelUp ? _charGen.levelledAttributes() : _charGen.character().attributes;
}

void CharGenFeats::loadChart() {
    CreatureAttributes attributes(choiceAttributes());
    const auto &[clazz, classLevel] = attributes.classLevels().back();

    // The level's feats: the screen offers its normal feats, or its bonus
    // feats.
    _normalFeats = clazz->getFeatGain(classLevel);
    _bonusFeats = clazz->getBonusFeatGain(classLevel);
    _points = _bonus ? _bonusFeats : _normalFeats;
    _remaining = _points;
    _chart = _services.game.feats.getFeatChart(attributes, *clazz, choiceTag(), _bonus);
}

std::string CharGenFeats::choiceTag() const {
    return _levelUp ? _game.party().getLeader()->tag() : kObjectTagPlayer;
}

FeatChoice CharGenFeats::makeChoice(const CreatureAttributes &attributes, const std::set<FeatType> &chosen, int normalPicks, int bonusPicks) const {
    return FeatChoice {
        attributes,
        *attributes.classLevels().back().first,
        normalPicks,
        bonusPicks,
        _effectFeats,
        chosen,
        choiceTag()};
}

void CharGenFeats::buildAvailableFeats() {
    CreatureAttributes attributes(choiceAttributes());
    // A feat can be chosen while there is a pick of the screen's kind,
    // counting one more than the level gains, so feats still show as
    // available once the picks are spent. The other kind's picks are its own
    // screen's.
    const int picks = _points > 0 ? _points + 1 : 0;
    for (auto feat : _services.game.feats.getChoosableFeats(makeChoice(attributes, _selectedFeats, _bonus ? 0 : picks, _bonus ? picks : 0))) {
        _availableFeats.insert(feat);
    }
}

void CharGenFeats::recommendFeats() {
    // The recommendation takes back every chosen feat, then chooses the
    // class's recommended feats for the screen's normal or bonus picks, and
    // a box names them.
    _selectedFeats.clear();
    _remaining = _points;
    _availableFeats.clear();
    buildAvailableFeats();

    CreatureAttributes attributes(choiceAttributes());
    const std::set<FeatType> noFeats;
    const int picks = _bonus ? _bonusFeats : _normalFeats;
    auto recommended = reone::game::recommendFeats(
        _services.game.feats, makeChoice(attributes, noFeats, _bonus ? 0 : _normalFeats, _bonus ? _bonusFeats : 0), picks);
    for (auto feat : recommended) {
        addChosenFeat(feat);
    }
    refreshSelectionControls();
    refreshIconChainStates();
    _charGen.infoBox().showFeats(kRecommendedFeatsStrRef, recommended);
}

CharGenFeats::FeatStatus CharGenFeats::getFeatStatus(FeatType feat) const {
    if (_availableFeats.count(feat) > 0) {
        return FeatStatus::Available;
    }
    if (_selectedFeats.count(feat) > 0) {
        return FeatStatus::Chosen;
    }
    if (_originalFeats.count(feat) > 0) {
        return FeatStatus::Owned;
    }
    if (std::find(_grantedFeats.begin(), _grantedFeats.end(), feat) != _grantedFeats.end()) {
        return FeatStatus::Granted;
    }
    return FeatStatus::Unavailable;
}

void CharGenFeats::pickFeat(FeatType feat) {
    switch (getFeatStatus(feat)) {
    case FeatStatus::Available:
        if (_remaining == 0) {
            showMessage(kNoPicksLeftStrRef);
            return;
        }
        addChosenFeat(feat);
        break;
    case FeatStatus::Chosen:
        removeChosenFeat(feat);
        break;
    case FeatStatus::Granted:
        showMessage(kGrantedFeatStrRef);
        return;
    case FeatStatus::Owned:
        showMessage(kOwnedFeatStrRef);
        return;
    case FeatStatus::Unavailable:
        showMessage(kUnavailableFeatStrRef);
        return;
    }
    refreshSelectionControls();
    refreshIconChainStates();
}

void CharGenFeats::addChosenFeat(FeatType feat) {
    _availableFeats.erase(feat);
    _selectedFeats.insert(feat);
    --_remaining;
    buildAvailableFeats();
}

void CharGenFeats::removeChosenFeat(FeatType feat) {
    CreatureAttributes attributes(choiceAttributes());
    _selectedFeats.erase(feat);
    ++_remaining;
    for (auto it = _selectedFeats.begin(); it != _selectedFeats.end();) {
        if (_services.game.feats.hasPrerequisites(*it, attributes, _effectFeats, _selectedFeats)) {
            ++it;
            continue;
        }
        _selectedFeats.erase(it);
        ++_remaining;
        it = _selectedFeats.begin();
    }
    _availableFeats.clear();
    buildAvailableFeats();
}

void CharGenFeats::showMessage(int strRef) {
    _game.showMessagePopup(_services.resource.strings.getText(strRef));
}

void CharGenFeats::accept() {
    if (_remaining > 0 && !_availableFeats.empty()) {
        showMessage(_game.isTSL() ? kTSLFeatsLeftStrRef : kK1FeatsLeftStrRef);
        return;
    }
    updateCharacter();
    if (!_bonus && _bonusFeats > 0) {
        _charGen.openBonusFeats();
        return;
    }
    _charGen.acceptScreen();
}

void CharGenFeats::refreshControls() {
    refreshSelectionControls();
    refreshIconChain();
}

void CharGenFeats::refreshSelectionControls() {
    _controls.STD_REMAINING_SELECTIONS_LBL->setTextMessage(std::to_string(_remaining));
}

void CharGenFeats::refreshIconChain() {
    _controls.ICONCHAIN_FEATS->setVisible(true);
    addFeatChartItems(*_controls.ICONCHAIN_FEATS, _chart, _services.game.feats);
    refreshIconChainStates();
}

void CharGenFeats::refreshIconChainStates() {
    for (auto &row : _chart) {
        for (auto feat : row) {
            if (feat == FeatType::Invalid) {
                continue;
            }
            std::string tag(chartTag(static_cast<int>(feat)));
            _controls.ICONCHAIN_FEATS->setItemState(tag, getIconState(getFeatStatus(feat)));
            _controls.ICONCHAIN_FEATS->setItemSelected(tag, _selectedFeats.count(feat) > 0);
        }
    }

    // The arrow into a slot is hidden when its feat is unavailable.
    addFeatChartLinks(*_controls.ICONCHAIN_FEATS, _chart, [this](FeatType feat) {
        return getFeatStatus(feat) != FeatStatus::Unavailable;
    });
    if (const IconChain::Item *item = _controls.ICONCHAIN_FEATS->focusedItem()) {
        _controls.ICONCHAIN_FEATS->focusItem(item->tag);
    }
}

void CharGenFeats::refreshSelectButton(FeatStatus status) {
    bool pickable = status == FeatStatus::Available || status == FeatStatus::Chosen;
    bool removes = status == FeatStatus::Chosen || status == FeatStatus::Granted || status == FeatStatus::Owned;
    _controls.BTN_SELECT->setTextMessage(removes ? _removeText : _selectText);
    styleSelectButton(*_controls.BTN_SELECT, _game.isTSL(), pickable, _selectHilightTextColor);
}

void CharGenFeats::updateCharacter() {
    Character character(_charGen.character());
    for (auto feat : _selectedFeats) {
        character.attributes.addFeat(feat);
    }
    _charGen.setCharacter(std::move(character));
}

void CharGenFeats::showFeatDescription(FeatType feat) {
    std::shared_ptr<Feat> featInfo(_services.game.feats.get(feat));
    if (!featInfo) {
        return;
    }

    _controls.LBL_NAME->setTextMessage(featInfo->name);
    _controls.LB_DESC->clearItems();
    _controls.LB_DESC->addTextLinesAsItems(featInfo->description);
}

void CharGenFeats::resetFocusedFeatName() {
    _controls.LBL_NAME->setTextMessage(_defaultFeatNameText);
}

void CharGenFeats::onFeatFocused(const std::string &feat) {
    auto featType = static_cast<FeatType>(std::stoi(feat));
    showFeatDescription(featType);
    refreshSelectButton(getFeatStatus(featType));
}

void CharGenFeats::onFeatActivated(const std::string &feat) {
    pickFeat(static_cast<FeatType>(std::stoi(feat)));
}

void CharGenFeats::selectFirstEntryForCapture() {
    for (auto &row : _chart) {
        for (auto feat : row) {
            if (feat != FeatType::Invalid && getFeatStatus(feat) == FeatStatus::Available) {
                _controls.ICONCHAIN_FEATS->focusItem(chartTag(static_cast<int>(feat)));
                onFeatActivated(chartTag(static_cast<int>(feat)));
                return;
            }
        }
    }
}

void CharGenFeats::activateFocusedFeat() {
    const IconChain::Item *item = _controls.ICONCHAIN_FEATS->focusedItem();
    if (!item) {
        return;
    }
    onFeatActivated(item->tag);
}

} // namespace game

} // namespace reone
