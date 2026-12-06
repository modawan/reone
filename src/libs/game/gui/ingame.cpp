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

#include "reone/game/gui/ingame.h"

#include <algorithm>
#include <array>

#include "reone/game/d20/classes.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/ingame/itembacking.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/game/types.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

/** The tutorial windows that the in-game menu's screens bring. */
static constexpr int kEquipSlotTutorial = 11;
static constexpr int kMessagesTutorial = 12;
static constexpr int kMapTutorial = 13;
static constexpr int kInventoryTutorial = 20;

void InGameMenu::init() {
    _host = std::make_unique<InGameMenuHost>(_game.gameId(), _game.options().graphics,
        _presentation, [this](InGameMenuTab tab) { navigate(tab); }, [this]() { return footer(); },
        [this](int member) { changeCharacter(member); });
    _host->init();
    loadEquipment();
    loadInventory();
    loadCharacter();
    loadAbilities();
    loadPartySelection();
    loadMessages();
    loadJournal();
    loadMap();
    loadOptions();
}

void InGameMenu::loadEquipment() {
    _equip = std::make_shared<Equipment>(_game.gameId(), _game.options().graphics,
        _presentation, _services.resource.strings, newEquipmentMenuBacking(_game, _services),
        [this]() { _game.openInGame(); });
    _equip->setOnSlotOpened([this]() { _game.requestTutorialWindow(kEquipSlotTutorial); });
    _equip->setOnMessage([this](const std::string &message) { _game.showMessagePopup(message); });
    _equip->init();
    _host->registerScreen(InGameMenuTab::Equipment, _equip);
}

void InGameMenu::loadInventory() {
    _inventory = std::make_shared<InventoryMenu>(_game.gameId(), _game.options().graphics,
        _presentation, newInventoryMenuBacking(_game, _services),
        [this]() { _game.openInGame(); });
    _inventory->setOnMessage([this](int strRef) { _game.showMessagePopup(_services.resource.strings.getText(strRef)); });
    _inventory->init();
    _host->registerScreen(InGameMenuTab::Inventory, _inventory);
}

void InGameMenu::loadCharacter() {
    _character = std::make_shared<CharacterMenu>(_game, *this, _services);
    _character->init();
    _host->registerScreen(InGameMenuTab::Character, _character);
}

void InGameMenu::loadAbilities() {
    _abilities = std::make_shared<AbilitiesMenu>(_game, _services);
    _abilities->init();
    _host->registerScreen(InGameMenuTab::Abilities, _abilities);
}

void InGameMenu::loadPartySelection() {
    if (!_game.isTSL()) {
        return;
    }
    _partySelect = std::make_shared<PartySelection>(_game, _services);
    _partySelect->init();
    _host->registerScreen(InGameMenuTab::Party, _partySelect);
}

void InGameMenu::loadMessages() {
    _messages = std::make_shared<MessagesMenu>(_game, _services);
    _messages->init();
    _host->registerScreen(InGameMenuTab::Messages, _messages);
}

void InGameMenu::loadJournal() {
    _journal = std::make_shared<JournalMenu>(_game, _services);
    _journal->init();
    _host->registerScreen(InGameMenuTab::Journal, _journal);
}

void InGameMenu::loadMap() {
    _map = std::make_shared<MapMenu>(_game, _services);
    _map->init();
    _host->registerScreen(InGameMenuTab::Map, _map);
}

void InGameMenu::loadOptions() {
    _options = std::make_shared<OptionsMenu>(_game, _services, true);
    _options->init();
    _host->registerScreen(InGameMenuTab::Options, _options);
}

void InGameMenu::leaveTab(InGameMenuTab next) {
    if (next != InGameMenuTab::Equipment) {
        closeEquipment();
    }
    const InGameMenuTab left = activeTab();
    if (left == next) {
        return;
    }
    if (left == InGameMenuTab::Inventory) {
        _inventory->markViewedItemsSeen();
    } else if (left == InGameMenuTab::Journal) {
        _journal->markReadQuestsSeen();
    }
}

void InGameMenu::closeEquipment() {
    if (_equipmentOpen) {
        _equip->endSession();
    }
    _equipmentOpen = false;
}

int InGameMenu::inventoryCharacter() const {
    return _equipmentOpen ? _equip->browsedRosterIndex() : -1;
}

std::shared_ptr<Creature> InGameMenu::equipmentCharacter() const {
    if (!_equipmentOpen || !_equip->browsingRoster()) {
        return _game.party().getLeader();
    }
    return _equip->browsedCharacter();
}

void InGameMenu::openEquipment() {
    leaveTab(InGameMenuTab::Equipment);
    if (!_equipmentOpen) {
        _equip->beginSession();
        _equipmentOpen = true;
    }
    _equip->update();
    _host->changeTab(InGameMenuTab::Equipment);
}

void InGameMenu::openEquipmentItems() {
    leaveTab(InGameMenuTab::Equipment);
    if (!_equipmentOpen) {
        _equip->beginSession();
        _equipmentOpen = true;
    }
    _equip->openItems();
    _host->changeTab(InGameMenuTab::Equipment);
}

void InGameMenu::openInventory() {
    leaveTab(InGameMenuTab::Inventory);
    _inventory->refreshPortraits();
    _inventory->refreshItems();
    _host->changeTab(InGameMenuTab::Inventory);
    _game.requestTutorialWindow(kInventoryTutorial);
}

void InGameMenu::openCharacter() {
    leaveTab(InGameMenuTab::Character);
    _character->open();
    _host->changeTab(InGameMenuTab::Character);
}

void InGameMenu::openAbilities() {
    leaveTab(InGameMenuTab::Abilities);
    _abilities->refreshControls();
    _host->changeTab(InGameMenuTab::Abilities);
}

void InGameMenu::openPartySelection() {
    leaveTab(InGameMenuTab::Party);
    // The tab being left lets go of what it showed before the party screen
    // brings its companions into being.
    _host->changeTab(InGameMenuTab::Party);
    _partySelect->prepare(PartySelectionContext());
}

void InGameMenu::openMessages() {
    leaveTab(InGameMenuTab::Messages);
    _messages->refresh();
    _messages->resetFilter();
    _host->changeTab(InGameMenuTab::Messages);
    _game.requestTutorialWindow(kMessagesTutorial);
}

void InGameMenu::openJournal() {
    leaveTab(InGameMenuTab::Journal);
    _journal->refresh();
    _host->changeTab(InGameMenuTab::Journal);
}

void InGameMenu::openMap() {
    leaveTab(InGameMenuTab::Map);
    _map->refreshControls();
    _host->changeTab(InGameMenuTab::Map);
    _game.requestTutorialWindow(kMapTutorial);
}

void InGameMenu::openOptions() {
    leaveTab(InGameMenuTab::Options);
    _host->changeTab(InGameMenuTab::Options);
}

void InGameMenu::clearSelection() { if (_host) _host->clearSelection(); }

// The page on show takes a key first, so that a page's own keys and its text
// entry come before the menu's; a page key then switches to its page.
bool InGameMenu::handle(const input::Event &event) {
    if (_host->handle(event)) {
        return true;
    }
    if (event.type != input::EventType::KeyDown || event.key.repeat) {
        return false;
    }
    auto page = _game.menuPageForKey(event.key.code);
    if (!page || *page == activeTab() || !_host->available(*page)) {
        return false;
    }
    navigate(*page);
    return true;
}
void InGameMenu::update(float dt) { _host->update(dt); }
void InGameMenu::render() { _host->render(); }
std::shared_ptr<Button> InGameMenu::getBtnChange2() { return _host->getBtnChange2(); }
std::shared_ptr<Button> InGameMenu::getBtnChange3() { return _host->getBtnChange3(); }

InGameMenuTab InGameMenu::activeTab() const { return _host ? _host->activeTab() : InGameMenuTab::None; }

void InGameMenu::navigate(InGameMenuTab tab) {
    switch (tab) {
    case InGameMenuTab::Equipment: openEquipment(); break;
    case InGameMenuTab::Inventory: openInventory(); break;
    case InGameMenuTab::Character: openCharacter(); break;
    case InGameMenuTab::Abilities: openAbilities(); break;
    case InGameMenuTab::Party: openPartySelection(); break;
    case InGameMenuTab::Messages: openMessages(); break;
    case InGameMenuTab::Journal: openJournal(); break;
    case InGameMenuTab::Map: openMap(); break;
    case InGameMenuTab::Options: openOptions(); break;
    default: break;
    }
}

void InGameMenu::changeCharacter(int member) {
    if (!_game.party().selectStandingMember(member)) {
        return;
    }
    switch (activeTab()) {
    case InGameMenuTab::Equipment:
    case InGameMenuTab::Inventory:
    case InGameMenuTab::Character:
    case InGameMenuTab::Abilities:
        navigate(activeTab());
        break;
    default:
        break;
    }
}

InGameMenuFooter InGameMenu::footer() const {
    InGameMenuFooter view;
    view.newItems = _game.party().hasNewItems();
    view.newJournalEntries = _game.journal().hasNewEntries();
    for (int i = 0; i < 3; ++i) {
        auto member = _game.party().getMember(i);
        if (member)
            view.members[i] = {true, member->portraitResRefForGoodEvil(), member->isLevelUpPending()};
    }
    auto leader = equipmentCharacter();
    if (_equipmentOpen && _equip->browsingRoster()) {
        view.members = {};
        if (leader) {
            view.members[0] = {true, leader->portraitResRefForGoodEvil(), leader->isLevelUpPending()};
        }
    }
    if (!leader) return view;
    view.subjectPresent = true;
    // A fallen character or one with a level-up pending shows no helpless mark.
    view.subjectDebilitated = !leader->isDead() && !leader->isTemporarilyDead() &&
                              !leader->isLevelUpPending() && leader->isDebilitated();
    view.name = leader->name();
    // TSL shows the character's name with its actions hidden, resolved for
    // that character.
    if (_game.isTSL()) {
        view.name = _game.substituteLogTokens(std::move(view.name), *leader);
    }
    auto &attributes = leader->attributes();
    for (int i = 0; i < 2; ++i) {
        auto clazz = attributes.getClassByPosition(i + 1);
        auto level = attributes.getLevelByPosition(i + 1);
        view.classes[i] = clazz == ClassType::Invalid ? std::string() : _services.game.classes.get(clazz)->name();
        view.levels[i] = level == 0 ? std::string() : std::to_string(level);
    }
    int hp = leader->maxHitPoints();
    view.vitalityPercent = hp > 0 ? std::clamp(100 * leader->currentHitPoints() / hp, 0, 100) : 0;
    return view;
}

int subScreenId(InGameMenuTab tab) {
    switch (tab) {
    case InGameMenuTab::Equipment:
        return 1;
    case InGameMenuTab::Inventory:
        return 2;
    case InGameMenuTab::Character:
        return 3;
    case InGameMenuTab::Abilities:
        return 4;
    case InGameMenuTab::Map:
        return 5;
    case InGameMenuTab::Journal:
        return 6;
    case InGameMenuTab::Options:
        return 7;
    case InGameMenuTab::Messages:
        return 8;
    default:
        return 0;
    }
}

} // namespace game
} // namespace reone
