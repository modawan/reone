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

#include "reone/game/d20/classes.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/ingame/itembacking.h"
#include "reone/game/gui/portraitmarks.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/game/types.h"
#include "reone/resource/strings.h"

using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

/** The tutorial windows that the in-game menu's screens bring. */
static constexpr int kEquipSlotTutorial = 11;
static constexpr int kMessagesTutorial = 12;
static constexpr int kMapTutorial = 13;
static constexpr int kInventoryTutorial = 20;
/** The message TSL's footer portrait buttons show on the party selection tab, which refuses the change. */
static constexpr int kPartySelectionNoChangeStrRef = 119903;

void InGameMenu::init() {
    _host = std::make_unique<InGameMenuHost>(_game.gameId(), _game.options().graphics, _presentation, [this](InGameMenuTab tab) { navigate(tab); }, [this]() { return footer(); }, [this](int place) { return changeCharacterFromFooter(place); });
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
    loadTooltips();
}

/** KotOR's character change buttons' string; the first names the change-character key. */
static constexpr int kChangeCharacterStrRef = 38693;

void InGameMenu::loadTooltips() {
    for (const auto &tooltip : _game.isTSL() ? kPageButtonTooltipsTSL : kPageButtonTooltipsK1) {
        _host->setControlTooltip(tooltip.tag, _game.tooltipText(tooltip.strRef, tooltip.inputEvent));
    }
    if (_game.isTSL()) {
        // A controller's layouts show the buttons that change the page and the
        // character.
        _host->setShownButton("LBL_LEFT_ARROW", _game.menuButtonOf(InputEvents::previousMenuPage));
        _host->setShownButton("LBL_RIGHT_ARROW", _game.menuButtonOf(InputEvents::nextMenuPage));
        for (PresentationGUI *screen : {static_cast<PresentationGUI *>(_equip.get()), static_cast<PresentationGUI *>(_inventory.get()),
                                        static_cast<PresentationGUI *>(_character.get()), static_cast<PresentationGUI *>(_abilities.get())}) {
            screen->setShownButton("LBL_BLACK", _game.menuButtonOf(InputEvents::changeCharacter));
        }
        return;
    }
    const auto setChangeTooltips = [this](PresentationGUI &screen) {
        screen.setControlTooltip("BTN_CHANGE1", _game.tooltipText(kChangeCharacterStrRef, InputEvents::changeCharacter));
        screen.setControlTooltip("BTN_CHANGE2", _game.tooltipText(kChangeCharacterStrRef, kNoInputEvent));
    };
    setChangeTooltips(*_equip);
    setChangeTooltips(*_inventory);
    setChangeTooltips(*_character);
    setChangeTooltips(*_abilities);
}

void InGameMenu::loadEquipment() {
    _equip = std::make_shared<Equipment>(_game.gameId(), _game.options().graphics,
                                         _presentation, newEquipmentMenuBacking(_game, _services),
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
    _inventory->setOnMessage([this](const std::string &message) { _game.showMessagePopup(message); });
    _inventory->init();
    _host->registerScreen(InGameMenuTab::Inventory, _inventory);
}

void InGameMenu::loadCharacter() {
    _character = std::make_shared<CharacterMenu>(_game, _services);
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
    if (left == pageOf(next)) {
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

bool InGameMenu::isPageCovered() const {
    return _host && _host->isPageCovered();
}

InGameMenuTab InGameMenu::activeTab() const {
    return _host ? pageOf(_host->activeTab()) : InGameMenuTab::None;
}

// TSL's messages are shown within the journal's page.
InGameMenuTab InGameMenu::pageOf(InGameMenuTab tab) const {
    return _game.isTSL() && tab == InGameMenuTab::Messages ? InGameMenuTab::Journal : tab;
}

std::shared_ptr<Creature> InGameMenu::equipmentCharacter() const {
    if (!_equipmentOpen || !_equip->browsingRoster()) {
        return _game.party().getLeader();
    }
    return _equip->browsedCharacter();
}

bool InGameMenu::offers(InGameMenuTab tab) const {
    return _host && _host->available(tab);
}

void InGameMenu::open(InGameMenuTab tab) {
    switch (tab) {
    case InGameMenuTab::Equipment:
        openEquipment();
        break;
    case InGameMenuTab::Inventory:
        openInventory();
        break;
    case InGameMenuTab::Character:
        openCharacter();
        break;
    case InGameMenuTab::Abilities:
        openAbilities();
        break;
    case InGameMenuTab::Party:
        openPartySelection();
        break;
    case InGameMenuTab::Messages:
        openMessages();
        break;
    case InGameMenuTab::Journal:
        openJournal();
        break;
    case InGameMenuTab::Map:
        openMap();
        break;
    case InGameMenuTab::Options:
        openOptions();
        break;
    default:
        break;
    }
}

void InGameMenu::beginEquipmentSession() {
    leaveTab(InGameMenuTab::Equipment);
    if (!_equipmentOpen) {
        _equip->beginSession();
        _equipmentOpen = true;
    }
}

void InGameMenu::openEquipment() {
    beginEquipmentSession();
    _equip->refresh();
    _host->changeTab(InGameMenuTab::Equipment);
}

void InGameMenu::openEquipmentItems() {
    beginEquipmentSession();
    _equip->openItems();
    _host->changeTab(InGameMenuTab::Equipment);
}

void InGameMenu::openInventory() {
    leaveTab(InGameMenuTab::Inventory);
    _inventory->open();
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
    // The view is shown once the tab is, as it selects its first entries
    // and asks for its tutorial.
    _host->changeTab(InGameMenuTab::Abilities);
    _abilities->open();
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
    _host->changeTab(InGameMenuTab::Messages);
    _game.requestTutorialWindow(kMessagesTutorial);
}

// TSL's journal is as its messages left it when they close.
void InGameMenu::openJournal() {
    const bool messagesClose = _game.isTSL() && _game.currentScreen() == Game::Screen::InGameMenu &&
                               _host->activeTab() == InGameMenuTab::Messages;
    leaveTab(InGameMenuTab::Journal);
    if (!messagesClose) {
        _journal->open();
    }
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
    _options->focusFrontPage();
}

void InGameMenu::clearSelection() { if (_host) _host->clearSelection(); }

bool InGameMenu::handle(const input::Event &event) { return _host->handle(event); }
void InGameMenu::update(float dt) {
    // A controller's layouts show the button that changes the character while
    // there is another to change to.
    if (_game.isTSL()) {
        const bool several = _game.party().getSize() > 1 || _equip->browsingRoster();
        for (PresentationGUI *screen : {static_cast<PresentationGUI *>(_equip.get()), static_cast<PresentationGUI *>(_inventory.get()),
                                        static_cast<PresentationGUI *>(_character.get()), static_cast<PresentationGUI *>(_abilities.get())}) {
            screen->showControl("LBL_BLACK", several && !(screen == _equip.get() && _equip->itemListOpen()));
        }
    }
    _host->update(dt);
}

bool InGameMenu::coversScreen() const {
    return _host->coversScreen();
}

void InGameMenu::render() {
    _host->render();
    _host->renderEffectStacks(_services.graphics.context);
}

// The page bar's keyboard is on the shown page's button as the menu comes up.
void InGameMenu::hoverOnOpening(glm::ivec2 pointer) {
    _host->selectTabButton(false);
    _host->hoverOnOpening(pointer);
}

// The page shown already changes nothing, but TSL's journal button over the
// messages the journal shows goes back to the journal, as the messages' own
// button does. Another page the top bar moves to gives the bar's keyboard to
// its button, with the sound of entering it, and runs the page-change script.
void InGameMenu::navigate(InGameMenuTab tab) {
    const auto previous = activeTab();
    if (tab == previous) {
        if (_host->activeTab() != tab) {
            open(tab);
            hoverOnOpening(_game.pointerForOpening());
        }
        return;
    }
    open(tab);
    if (activeTab() == previous) {
        return;
    }
    _host->selectTabButton(true);
    // The page opened hovers what is under the pointer.
    hoverOnOpening(_game.pointerForOpening());
    _game.onInGameMenuPageChanged();
}

// Party selection refuses the change. Control has passed when another member
// leads, even one a leader's script handed it on to; the host then has the
// page shown show its character again.
bool InGameMenu::changeCharacterFromFooter(int place) {
    if (_host->activeTab() == InGameMenuTab::Party) {
        _game.showMessagePopup(_services.resource.strings.getText(kPartySelectionNoChangeStrRef));
        return false;
    }
    return changeMenuCharacterByPortrait(place);
}

InGameMenuFooter InGameMenu::footer() const {
    InGameMenuFooter view;
    // An open equipment list disables the portrait buttons.
    view.canChangeCharacter = !(_host->activeTab() == InGameMenuTab::Equipment && _equip->itemListOpen());
    view.newItems = _game.party().hasNewItems();
    view.newJournalEntries = _game.journal().hasNewEntries();
    for (int i = 0; i < 3; ++i) {
        auto member = _game.party().getMember(i);
        if (member && member->isRuntimeLive()) {
            view.members[i] = {true, member->portraitResRefForGoodEvil(), member->isLevelUpPending()};
        }
    }
    // While equipment browses the roster, the main portrait shows the browsed
    // character; the party's change buttons stay.
    auto leader = equipmentCharacter();
    if (_equipmentOpen && _equip->browsingRoster() && leader) {
        view.members[0] = {true, leader->portraitResRefForGoodEvil(), leader->isLevelUpPending()};
    }
    if (!leader) return view;
    view.subjectPresent = true;
    // A fallen character or one with a level-up pending shows no helpless mark.
    const PortraitState state = portraitState(*leader);
    view.subjectDebilitated = state == PortraitState::Debilitated;
    // A fallen subject shows no level-up mark, and one with a mark shows no
    // effect stacks.
    if (view.members[0].present) {
        view.members[0].levelUp = state == PortraitState::LevelUp;
    }
    if (state == PortraitState::Normal) {
        const auto counts = leader->effectStackCounts();
        view.beneficialEffects = counts.positive;
        view.harmfulEffects = counts.negative;
    }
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
    view.hitPoints = leader->currentHitPoints();
    view.maxHitPoints = leader->maxHitPoints();
    view.subjectPoisoned = leader->isPoisoned();
    view.forcePoints = leader->currentForce();
    view.maxForcePoints = leader->maxForcePoints();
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
    case InGameMenuTab::Messages:
        return 5;
    case InGameMenuTab::Journal:
        return 6;
    case InGameMenuTab::Map:
        return 7;
    case InGameMenuTab::Options:
        return 8;
    default:
        return 0;
    }
}

} // namespace game
} // namespace reone
