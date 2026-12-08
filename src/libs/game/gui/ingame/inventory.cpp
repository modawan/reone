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

#include "reone/game/gui/ingame/inventory.h"

#include <algorithm>

#include "reone/game/itemdescription.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/input/event.h"

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kStrRefK1InventoryTitle = 32171;
static constexpr int kStrRefK1ShowFilter = 42359;

// The names of KotOR's inventory filters.
static constexpr int kStrRefNewItems = 42165;
static constexpr int kStrRefQuestItems = 41818;
static constexpr int kStrRefUtilityItems = 41819;
static constexpr int kStrRefUseableItems = 41820;
static constexpr int kStrRefEquippableItems = 41821;
static constexpr int kStrRefAllItems = 41822;

static InventoryFilter nextK1Filter(InventoryFilter filter) {
    switch (filter) {
    case InventoryFilter::All:
        return InventoryFilter::New;
    case InventoryFilter::New:
        return InventoryFilter::Quest;
    case InventoryFilter::Quest:
        return InventoryFilter::Equippable;
    case InventoryFilter::Equippable:
        return InventoryFilter::Utility;
    case InventoryFilter::Utility:
        return InventoryFilter::Useable;
    default:
        // Useable comes back round to All.
        return InventoryFilter::All;
    }
}

static int k1FilterName(InventoryFilter filter) {
    switch (filter) {
    case InventoryFilter::New:
        return kStrRefNewItems;
    case InventoryFilter::Quest:
        return kStrRefQuestItems;
    case InventoryFilter::Equippable:
        return kStrRefEquippableItems;
    case InventoryFilter::Utility:
        return kStrRefUtilityItems;
    case InventoryFilter::Useable:
        return kStrRefUseableItems;
    default:
        return kStrRefAllItems;
    }
}

// The title names the shown filter after the inventory's name; the filter
// button offers the next one.
static std::string k1FilterTitle(const IInventoryMenuBacking &backing, InventoryFilter filter) {
    return backing.interfaceText(kStrRefK1InventoryTitle) + " - " + backing.interfaceText(k1FilterName(filter));
}

static std::string k1NextFilterAction(const IInventoryMenuBacking &backing, InventoryFilter filter) {
    return backing.interfaceText(kStrRefK1ShowFilter) + " " + backing.interfaceText(k1FilterName(nextK1Filter(filter)));
}

void InventoryMenu::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();

    if (_controls.LBL_CREDITS_VALUE) {
        _controls.LBL_CREDITS_VALUE->setVisible(false);
    }
    // The use button activates the selected entry, whatever it looks like.
    if (_controls.BTN_USEITEM) {
        if (_controls.BTN_USEITEM->hasBorder()) {
            _useItemBorderColor = _controls.BTN_USEITEM->border().color;
        }
        _controls.BTN_USEITEM->setOnClick([this]() {
            activateSelectedItem();
        });
    }
    if (_controls.BTN_EXIT) {
        _controls.BTN_EXIT->setOnClick([this]() {
            if (_onExit) {
                _onExit();
            }
        });
    }

    configureItemsListBox();
    // The filter last chosen, in this session or an earlier one.
    if (_backing) {
        _filter = _backing->filter();
    }
    configureFilterControls();
    if (isTSL()) {
        fillK2SectionStrip(_controls.LBL_BAR1, _controls.LBL_BAR2);
    }
    _controls.LB_DESCRIPTION->setProtoMatchContent(true);

    if (!isTSL()) {
        _controls.BTN_CHANGE1->setOnClick([this]() {
            changeCharacter(1);
        });
        _controls.BTN_CHANGE2->setOnClick([this]() {
            changeCharacter(2);
        });
        // The arrows beside them, where the screen has them.
        turnK1PartyArrowRight();
        if (_controls.BTN_CHARLEFT) {
            _controls.BTN_CHARLEFT->setOnClick([this]() {
                pressPortraitArrow(false);
            });
        }
        if (_controls.BTN_CHARRIGHT) {
            _controls.BTN_CHARRIGHT->setOnClick([this]() {
                pressPortraitArrow(true);
            });
        }
    }
    // The buttons never take the keyboard from the list.
    if (isTSL()) {
        followKeyboard(*_gui, {"BTN_ALL", "BTN_DATAPADS", "BTN_WEAPONS", "BTN_ARMOR", "BTN_USEABLE", "BTN_QUESTS",
                               "BTN_MISC", "BTN_EXIT", "BTN_USEITEM"});
    } else {
        followKeyboard(*_gui, {"BTN_EXIT", "BTN_USEITEM", "BTN_QUESTITEMS", "BTN_CHANGE1", "BTN_CHANGE2", "BTN_CHARLEFT",
                               "BTN_CHARRIGHT"});
    }
}

// While KotOR browses the roster, the inventory's portrait buttons show the
// companion they show, passing no control on; otherwise they pass control
// on. The party key passes it on either way. The items are listed afresh.
MenuCharacterChange InventoryMenu::characterChange() {
    return MenuCharacterChange {
        [this]() { return _view.subject.rosterBrowse; },
        [this]() { return _backing && _backing->changeCharacter(1); },
        [this](int count) {
            if (_backing) {
                _backing->showPortraitCharacter(count);
            }
        },
        [this](int count) { return _backing && _backing->changeCharacter(count); },
        [this](int place) { return _backing && _backing->changeToMember(place); }};
}

void InventoryMenu::changeCharacter(int count) {
    if (changeCharacterOnButton(count, characterChange())) {
        refresh();
    }
}

// While KotOR browses the roster, the arrows page the portrait buttons;
// otherwise they pass control on.
void InventoryMenu::pressPortraitArrow(bool right) {
    if (_view.subject.rosterBrowse) {
        if (_backing) {
            _backing->pagePortraits(right);
        }
        refreshInPlace();
        return;
    }
    if (changeCharacterOnArrow(right, characterChange())) {
        refresh();
    }
}

bool InventoryMenu::handle(const input::Event &event) {
    if (isPartyKey(event)) {
        // With no one to change to, the list keeps its place.
        if (changeCharacterOnKey(characterChange())) {
            refresh();
        }
        return true;
    }
    return PresentationGUI::handle(event);
}

void InventoryMenu::configureItemsListBox() {
    // A click selects and describes a row, and a double click or Return uses
    // its item. K2 uses the five-pixel gap established by its menu layout.
    useItemList(*_controls.LB_ITEMS, *_controls.LB_DESCRIPTION, isTSL() ? 5 : 8);
    _controls.LB_ITEMS->setOnSelectedItemChanged([this](int) {
        updateItemDescription();
    });
    _controls.LB_ITEMS->setOnItemDoubleClick([this](const std::string &) {
        activateSelectedItem();
    });
    // The item list holds the keyboard until the pointer gives it to another control.
    _gui->setActiveControl(*_controls.LB_ITEMS);
}

void InventoryMenu::configureFilterControls() {
    if (isTSL()) {
        if (_controls.BTN_ALL) {
            _controls.BTN_ALL->setOnClick([this]() {
                setFilter(InventoryFilter::All);
            });
        }
        if (_controls.BTN_DATAPADS) {
            _controls.BTN_DATAPADS->setOnClick([this]() {
                setFilter(InventoryFilter::Datapad);
            });
        }
        if (_controls.BTN_WEAPONS) {
            _controls.BTN_WEAPONS->setOnClick([this]() {
                setFilter(InventoryFilter::Weapon);
            });
        }
        if (_controls.BTN_ARMOR) {
            _controls.BTN_ARMOR->setOnClick([this]() {
                setFilter(InventoryFilter::Armor);
            });
        }
        if (_controls.BTN_USEABLE) {
            _controls.BTN_USEABLE->setOnClick([this]() {
                setFilter(InventoryFilter::Useable);
            });
        }
        if (_controls.BTN_QUESTS) {
            _controls.BTN_QUESTS->setOnClick([this]() {
                setFilter(InventoryFilter::Quest);
            });
        }
        if (_controls.BTN_MISC) {
            _controls.BTN_MISC->setOnClick([this]() {
                setFilter(InventoryFilter::Misc);
            });
        }
    } else if (_controls.BTN_QUESTITEMS) {
        _controls.BTN_QUESTITEMS->setDisabled(false);
        _controls.BTN_QUESTITEMS->setOnClick([this]() {
            advanceK1Filter();
        });
    }

    updateFilterControls();
}

void InventoryMenu::open() {
    if (_backing) {
        _backing->openInventory();
    }
    // The row selected as the inventory last closed was left then.
    _selectedItemIdx = -1;
    refresh();
}

void InventoryMenu::refresh() {
    // The selection goes to the first row, and so leaves the row it was on.
    leaveItemRow();
    _view = _backing ? _backing->readInventory(_filter) : InventoryView {};
    showSubject();
    listItems(0, 0);
}

void InventoryMenu::refreshInPlace() {
    const int offset = _controls.LB_ITEMS->getItemOffset();
    const int descriptionOffset = _controls.LB_DESCRIPTION->getItemOffset();
    const int selected = _controls.LB_ITEMS->selectedItemIndex();
    const uint64_t identity =
        selected >= 0 && selected < static_cast<int>(_listedItems.size()) ? _listedItems[selected].identity : 0;
    _view = _backing ? _backing->readInventory(_filter) : InventoryView {};
    showSubject();
    const auto kept = std::find_if(_view.items.begin(), _view.items.end(), [identity](const auto &item) {
        return identity != 0 && item.identity == identity;
    });
    if (kept == _view.items.end()) {
        listItems(-1, offset);
        return;
    }
    listItems(static_cast<int>(kept - _view.items.begin()), offset);
    _controls.LB_DESCRIPTION->restoreItemOffset(descriptionOffset);
}

void InventoryMenu::showSubject() {
    refreshCredits();
    refreshStats();
    if (isTSL()) {
        return;
    }
    // KotOR shows a portrait button for each member after the leader, and
    // the arrows beside them.
    _controls.LBL_PORT->setBorderFill(_view.subject.portrait);
    showPortraitButtons(_view.subject.portraitButtons, *_controls.BTN_CHANGE1, *_controls.BTN_CHANGE2,
                        optionalControl(_controls.BTN_CHARLEFT), optionalControl(_controls.BTN_CHARRIGHT));
}

void InventoryMenu::refreshCredits() {
    if (!_controls.LBL_CREDITS_VALUE) {
        return;
    }
    _controls.LBL_CREDITS_VALUE->setTextMessage(_view.subject.credits);
    _controls.LBL_CREDITS_VALUE->setVisible(true);
}

// KotOR shows the subject's vitality and defense; TSL's layout has neither.
void InventoryMenu::refreshStats() {
    if (isTSL()) {
        return;
    }
    const bool present = _view.subject.present;
    if (present) {
        showVitality(*_controls.LBL_VIT, _view.subject.currentHitPoints, _view.subject.maxHitPoints);
        _controls.LBL_DEF->setTextMessage(_view.subject.defense);
    } else {
        _controls.LBL_VIT->setTextMessage("");
        _controls.LBL_DEF->setTextMessage("");
    }
    _controls.LBL_VIT->setVisible(present);
    _controls.LBL_DEF->setVisible(present);
}

// KotOR's next filter sounds as it is shown.
void InventoryMenu::advanceK1Filter() {
    playEnterSound();
    setFilter(nextK1Filter(_filter));
}

// A filter button lists the items afresh, from the top, even for the filter
// already shown.
void InventoryMenu::setFilter(InventoryFilter filter) {
    _filter = filter;
    if (_backing) {
        _backing->setFilter(filter);
    }
    updateFilterControls();
    refresh();
}

void InventoryMenu::updateFilterControls() {
    if (isTSL()) {
        updateK2FilterButton(_controls.BTN_ALL, _filter == InventoryFilter::All);
        updateK2FilterButton(_controls.BTN_DATAPADS, _filter == InventoryFilter::Datapad);
        updateK2FilterButton(_controls.BTN_WEAPONS, _filter == InventoryFilter::Weapon);
        updateK2FilterButton(_controls.BTN_ARMOR, _filter == InventoryFilter::Armor);
        updateK2FilterButton(_controls.BTN_USEABLE, _filter == InventoryFilter::Useable);
        updateK2FilterButton(_controls.BTN_QUESTS, _filter == InventoryFilter::Quest);
        updateK2FilterButton(_controls.BTN_MISC, _filter == InventoryFilter::Misc);
        return;
    }

    // The labels come from the backing, which a menu may be left without.
    if (_controls.LBL_INV && _backing) {
        _controls.LBL_INV->setTextMessage(k1FilterTitle(*_backing, _filter));
    }
    if (_controls.BTN_QUESTITEMS) {
        if (_backing) {
            _controls.BTN_QUESTITEMS->setTextMessage(k1NextFilterAction(*_backing, _filter));
        }
        _controls.BTN_QUESTITEMS->setDisabled(false);
    }
}

std::string InventoryMenu::interfaceText(int strRef) const {
    return _backing ? _backing->interfaceText(strRef) : std::string();
}

// Objects run their actions under the menu too, and an item used takes effect
// a moment later: when the subject or its condition, the party's items or who
// is hurt change, the inventory is read again in place, and Use shows itself
// usable again when the subject's fight, and with it the wait between two uses,
// ends. The wait itself does not run under the menu.
void InventoryMenu::update(float dt) {
    PresentationGUI::update(dt);
    if (!_backing) {
        return;
    }
    if (_backing->viewChanged() || _backing->conditionChanged()) {
        refreshInPlace();
        return;
    }
    if (const bool heldBack = _backing->itemUseHeldBack(); heldBack != _view.itemUseHeldBack) {
        _view.itemUseHeldBack = heldBack;
        updateUseItemButton();
    }
}

void InventoryMenu::setBacking(std::shared_ptr<IInventoryMenuBacking> backing) {
    _backing = std::move(backing);
    if (_backing) {
        _filter = _backing->filter();
    }
    _view = {};
    _listedItems.clear();
    if (_gui) {
        updateFilterControls();
        refresh();
    }
}

void InventoryMenu::listItems(int selectedRow, int offset) {
    _controls.LB_ITEMS->clearItems();
    _listedItems = _view.items;
    clearItemDescription();
    for (const auto &item : _listedItems) {
        auto row = itemRow(item.icon, item.stackSize);
        row.tag = std::to_string(item.handle);
        row.text = item.equipped ? markEquipped(item.name, interfaceText(kEquippedItemStrRef)) : item.name;
        if (item.newlyAcquired) {
            useNewEntryStyle(row);
        }
        _controls.LB_ITEMS->addItem(std::move(row));
    }
    // Selecting a row scrolls to it, so the offset is put back after.
    _controls.LB_ITEMS->setSelectedItemIndex(selectedRow);
    _controls.LB_ITEMS->restoreItemOffset(offset);
    updateUseItemButton();
}

void InventoryMenu::markViewedItemsSeen() {
    if (_backing) {
        _backing->closeInventory();
    }
}

void InventoryMenu::leaveItemRow() {
    // A TSL row whose item stops being new takes the colours of other rows.
    if (_backing && _selectedItemIdx >= 0 && _selectedItemIdx < static_cast<int>(_listedItems.size()) &&
        _backing->leaveItem(_listedItems[_selectedItemIdx].handle)) {
        _listedItems[_selectedItemIdx].newlyAcquired = false;
        _controls.LB_ITEMS->clearItemColors(_selectedItemIdx);
    }
}

void InventoryMenu::onSelectionChanged(const std::string &control, bool selected) {
    PresentationGUI::onSelectionChanged(control, selected);
    // The pointer leaving the item list leaves the selected row.
    if (control == "LB_ITEMS" && !selected) {
        leaveItemRow();
    }
}

void InventoryMenu::clearItemDescription() {
    _selectedItemIdx = -1;
    _controls.LB_DESCRIPTION->clearItems();
}

void InventoryMenu::updateItemDescription() {
    int selectedItemIdx = _controls.LB_ITEMS->selectedItemIndex();
    if (selectedItemIdx == _selectedItemIdx) {
        return;
    }

    // The selection leaves the row it was on for the new one.
    leaveItemRow();
    _selectedItemIdx = selectedItemIdx;
    if (_backing && selectedItemIdx >= 0 && selectedItemIdx < static_cast<int>(_listedItems.size())) {
        _backing->enterItem(_listedItems[selectedItemIdx].handle);
    }
    _controls.LB_DESCRIPTION->clearItems();

    if (selectedItemIdx >= 0 && selectedItemIdx < static_cast<int>(_listedItems.size())) {
        _controls.LB_DESCRIPTION->addTextLinesAsItems(_listedItems[selectedItemIdx].description);
    }
    updateUseItemButton();
}

// An entry either uses its item at once, shows why it cannot, or does nothing.
// A use refreshes the list in place.
void InventoryMenu::activateSelectedItem() {
    if (!_backing) {
        return;
    }
    const int row = _controls.LB_ITEMS->selectedItemIndex();
    if (row < 0 || row >= static_cast<int>(_listedItems.size())) {
        return;
    }
    const auto &item = _listedItems[row];
    switch (item.activation) {
    case InventoryActivation::Message:
        if (_onMessage) {
            _onMessage(interfaceText(item.messageStrRef));
        }
        break;
    case InventoryActivation::Use:
        if (auto refusal = _backing->useItem(item.handle)) {
            if (_onMessage) {
                _onMessage(interfaceText(*refusal));
            }
            return;
        }
        refreshInPlace();
        break;
    default:
        break;
    }
}

// The use button looks available only for an entry that uses its item, and
// not while, in direct combat, the leader's last item use holds back the next.
void InventoryMenu::updateUseItemButton() {
    if (!_controls.BTN_USEITEM) {
        return;
    }
    const bool usable = _selectedItemIdx >= 0 && _selectedItemIdx < static_cast<int>(_listedItems.size()) &&
                        _listedItems[_selectedItemIdx].activation == InventoryActivation::Use &&
                        !_view.itemUseHeldBack;
    showButtonUsable(*_controls.BTN_USEITEM, usable);
    if (isTSL()) {
        // TSL's usable button's text lights on hover.
        _controls.BTN_USEITEM->setSelectedTextColor(usable ? kTSLColorNewHighlight : kTSLColorNewGreen);
        return;
    }
    // KotOR's frame greys while the list is empty.
    _controls.BTN_USEITEM->setBorderColor(_listedItems.empty() ? kK1ColorDisabledIcon : _useItemBorderColor);
}

} // namespace game

} // namespace reone
