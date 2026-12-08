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

#include "reone/game/gui/ingame/equip.h"

#include "reone/game/gui/sounds.h"
#include "reone/game/itemdescription.h"
#include "reone/input/event.h"
#include "reone/resource/provider/textures.h"

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

// The opacity a weapon that takes both hands shows with in the off hand's slot.
static constexpr float kSharedWeaponAlpha = 0.25f;

// The back button's label over an open slot's items; over the overview it is Close.
static constexpr int kStrRefCancelButton = 1581;
// KotOR titles an open slot's item list.
static constexpr int kStrRefK1SelectTitle = 38154;

static const std::unordered_map<Equipment::Slot, std::string> g_slotNames = {
    {Equipment::Slot::Implant, "IMPLANT"},
    {Equipment::Slot::Head, "HEAD"},
    {Equipment::Slot::Hands, "HANDS"},
    {Equipment::Slot::ArmL, "ARM_L"},
    {Equipment::Slot::Body, "BODY"},
    {Equipment::Slot::ArmR, "ARM_R"},
    {Equipment::Slot::WeapL, "WEAP_L"},
    {Equipment::Slot::Belt, "BELT"},
    {Equipment::Slot::WeapR, "WEAP_R"},
    {Equipment::Slot::WeapL2, "WEAP_L2"},
    {Equipment::Slot::WeapR2, "WEAP_R2"}};

// A slot's name, and its name on a droid.
struct SlotNameStrRefs {
    int normal;
    int droid;
};

static const std::unordered_map<Equipment::Slot, SlotNameStrRefs> kSlotStrRefs = {
    {Equipment::Slot::Implant, {31388, 41811}},
    {Equipment::Slot::Head, {31375, 41810}},
    {Equipment::Slot::Hands, {31383, 41811}},
    {Equipment::Slot::ArmL, {31376, 41814}},
    {Equipment::Slot::Body, {31380, 41813}},
    {Equipment::Slot::ArmR, {31377, 41814}},
    {Equipment::Slot::WeapL, {31378, 31378}},
    {Equipment::Slot::Belt, {31382, 41812}},
    {Equipment::Slot::WeapR, {31379, 31379}},
    {Equipment::Slot::WeapL2, {31378, 31378}},
    {Equipment::Slot::WeapR2, {31379, 31379}}};

// A row framed as unusable is framed in red.
static std::optional<glm::vec3> rowFrameColor(const ItemRefusal &refusal) {
    return refusal.framed ? std::make_optional(kColorRed) : std::nullopt;
}

void Equipment::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();

    for (auto &slotName : g_slotNames) {
        if ((slotName.first == Slot::WeapL2 || slotName.first == Slot::WeapR2) && !isTSL()) {
            continue;
        }
        _lblInv[slotName.first] = findControl<Label>("LBL_INV_" + slotName.second);
        if (_lblInv[slotName.first]) {
            _lblInv[slotName.first]->setSharpenBorderFillAlpha(true);
        }
        _btnInv[slotName.first] = findControl<Button>("BTN_INV_" + slotName.second);
    }

    turnK1PartyArrowRight();
    if (isTSL()) {
        fillK2SectionStrip(_controls.LBL_BAR1, _controls.LBL_BAR2);
        // The roster buttons show the next or previous companion, the slot
        // last entered entered again.
        _controls.BTN_NEXTNPC->setOnClick([this]() {
            if (_backing) {
                _backing->nextCharacter();
            }
            showAgain();
        });
        _controls.BTN_PREVNPC->setOnClick([this]() {
            if (_backing) {
                _backing->previousCharacter();
            }
            showAgain();
        });
        _controls.BTN_SWAPWEAPONS->setOnClick([this]() { swapWeapons(); });
    } else {
        // The portraits beside the shown character give control to the
        // members they show.
        _controls.BTN_CHANGE1->setOnClick([this]() { changeCharacter(1); });
        _controls.BTN_CHANGE2->setOnClick([this]() { changeCharacter(2); });
        // The arrows beside them, where the screen has them.
        if (_controls.BTN_CHARLEFT) {
            _controls.BTN_CHARLEFT->setOnClick([this]() { pressPortraitArrow(false); });
        }
        if (_controls.BTN_CHARRIGHT) {
            _controls.BTN_CHARRIGHT->setOnClick([this]() { pressPortraitArrow(true); });
        }
    }
    _controls.LB_DESC->setVisible(false);
    _controls.LB_DESC->setProtoMatchContent(true);
    _controls.LBL_CANTEQUIP->setVisible(false);
    updateK2LoadoutOverlayVisibility(true);

    configureItemsListBox();

    // The equip button is shown only over an open slot's items.
    _controls.BTN_EQUIP->setOnClick([this]() {
        confirmSelectedRow();
    });
    _controls.BTN_BACK->setOnClick([this]() {
        if (_selectedSlot == Slot::None) {
            if (_onExit) {
                _onExit();
            }
        } else {
            cancelList();
        }
    });

    for (auto &slotButton : _btnInv) {
        auto slot = slotButton.first;
        // KotOR's slot buttons pulse their hilight's fill; TSL's never pulse.
        slotButton.second->setHilightPulsing(false, !isTSL());
        slotButton.second->setOnClick([this, slot]() {
            if (openSlot(slot) && _onSlotOpened) {
                _onSlotOpened();
            }
        });
        slotButton.second->setOnSelectionChanged([this, slot](bool selected) {
            if (!selected) {
                return;
            }
            // One slot is lit at a time, the one listed: another the pointer
            // rests on goes out until the pointer moves.
            for (auto &[other, button] : _btnInv) {
                if (other != slot) {
                    button->setSelected(false);
                }
            }
            _keyboardSlot = slot;
            activateSlot(slot);
            nameSlot(slot);
        });
    }
    // A slot keeps the keyboard, and its hilight, until another takes it; the
    // other buttons never take it.
    if (isTSL()) {
        followKeyboard(*_gui, {"BTN_EQUIP", "BTN_BACK", "BTN_SWAPWEAPONS", "BTN_PREVNPC", "BTN_NEXTNPC"});
    } else {
        followKeyboard(*_gui, {"BTN_EQUIP", "BTN_BACK", "BTN_CHANGE1", "BTN_CHANGE2", "BTN_CHARLEFT", "BTN_CHARRIGHT"});
    }
    // The body slot holds the keyboard until another control takes it.
    _gui->setActiveControl(*_btnInv.at(Slot::Body));
}

void Equipment::configureItemsListBox() {
    _controls.LB_ITEMS->setItemsInteractive(false);
    // K2's equipment list uses its tighter two-pixel gap.
    useItemList(*_controls.LB_ITEMS, *_controls.LB_DESC, isTSL() ? 2 : 8);
    _controls.LB_ITEMS->setOnItemDoubleClick([this](const std::string &) {
        confirmSelectedRow();
    });
}

// The chosen row of the open list is described.
void Equipment::updateCandidateDescription() {
    _controls.LB_DESC->clearItems();
    if (_selectedSlot == Slot::None) {
        return;
    }
    if (_chosenRow >= 0 && _chosenRow < static_cast<int>(_listedItems.size())) {
        const auto &item = _listedItems[_chosenRow];
        _controls.LB_DESC->addTextLinesAsItems(item.description);
        showRefusal(item.refusal.strRef);
    }
}

// An item the screen will not equip says why, and Equip is disabled and
// shown unusable; KotOR's attack, defense and vitality give way to the
// message.
void Equipment::showRefusal(int strRef) {
    const bool refused {strRef != 0};
    _controls.LBL_CANTEQUIP->setTextMessage(refused ? interfaceText(strRef) : "");
    _controls.LBL_CANTEQUIP->setVisible(refused);
    _controls.BTN_EQUIP->setDisabled(refused);
    showButtonUsable(*_controls.BTN_EQUIP, !refused);
    if (isTSL()) {
        return;
    }
    for (const auto &label : {_controls.LBL_ATKL, _controls.LBL_ATKR, _controls.LBL_DEF, _controls.LBL_TOHITL,
                              _controls.LBL_TOHITR, _controls.LBL_VITALITY, _controls.LBL_ATTACK_INFO,
                              _controls.LBL_DEF_INFO, _controls.LBL_TOHIT, _controls.LBL_DAMAGE}) {
        label->setVisible(!refused);
    }
}

static int getInventorySlot(Equipment::Slot slot) {
    switch (slot) {
    case Equipment::Slot::Implant:
        return InventorySlots::implant;
    case Equipment::Slot::Head:
        return InventorySlots::head;
    case Equipment::Slot::Hands:
        return InventorySlots::hands;
    case Equipment::Slot::ArmL:
        return InventorySlots::leftArm;
    case Equipment::Slot::Body:
        return InventorySlots::body;
    case Equipment::Slot::ArmR:
        return InventorySlots::rightArm;
    case Equipment::Slot::WeapL:
        return InventorySlots::leftWeapon;
    case Equipment::Slot::Belt:
        return InventorySlots::belt;
    case Equipment::Slot::WeapR:
        return InventorySlots::rightWeapon;
    case Equipment::Slot::WeapL2:
        return InventorySlots::leftWeapon2;
    case Equipment::Slot::WeapR2:
        return InventorySlots::rightWeapon2;
    default:
        throw std::invalid_argument("Equipment: invalid slot: " + std::to_string(static_cast<int>(slot)));
    }
}

// A newly selected row of the open list is described, once the row the
// selection moved off is left, and nothing is put on. The row selected when
// the list opens is only shown.
void Equipment::chooseSelectedRow() {
    if (_selectedSlot == Slot::None || !_backing) {
        return;
    }
    const int index = _controls.LB_ITEMS->selectedItemIndex();
    if (index < 0 || index >= static_cast<int>(_listedItems.size()) || index == _chosenRow) {
        return;
    }
    leaveRow(_chosenRow);
    _chosenRow = index;
    updateCandidateDescription();
    showChosenValues();
    playClickSound();
}

// Over an open list KotOR shows the values as they would be with the chosen
// row's item on; TSL hides them there.
void Equipment::showChosenValues() {
    const bool preview = !isTSL() && _selectedSlot != Slot::None && chosenRowUsable();
    showEquipment(preview ? _backing->previewEquipment(_listedItems[_chosenRow].handle) : _backing->readEquipmentStats());
}

bool Equipment::chosenRowUsable() const {
    return _chosenRow >= 0 && _chosenRow < static_cast<int>(_listedItems.size()) &&
           !_listedItems[_chosenRow].refusal.refused();
}

// OK, a double click or Return puts the chosen row's item on, or takes off
// what the slot holds, and closes the list once that is answered. A row that
// cannot be put on keeps the list open, showing why.
void Equipment::confirmSelectedRow() {
    chooseSelectedRow();
    if (_selectedSlot == Slot::None || !_backing || _awaitingRevision || !chosenRowUsable()) {
        return;
    }
    const auto handle = _listedItems[_chosenRow].handle;
    _awaitingRevision = _view.revision;
    _awaitingClear = handle == 0;
    _backing->equip(_view.revision, handle, getInventorySlot(_selectedSlot));
    receiveEquipmentResult();
}

void Equipment::receiveEquipmentResult() {
    if (!_backing || !_awaitingRevision) {
        return;
    }
    const auto result = _backing->equipmentResult();
    if (!result || result->revision != *_awaitingRevision) {
        return;
    }
    // Putting an item on or clearing the slot sounds when it changed something.
    if (result->outcome == EquipmentRequestOutcome::Applied) {
        auto sound = _awaitingClear ? _presentation.sounds.getInventoryDrop() : _presentation.sounds.getInventorySelect();
        _audioSource = _presentation.sounds.play(sound);
    }
    closeList();
}

// Escape, or Back, closes the list with nothing changed.
void Equipment::cancelList() {
    playClickSound();
    closeList();
}

// The list leaves its chosen row before the backing lets go of its rows. The
// slot whose list closes takes the keyboard and stays entered. KotOR clears
// the list's title.
void Equipment::closeList() {
    leaveRow(_chosenRow);
    _awaitingRevision.reset();
    updateEquipment();
    const Slot slot = _selectedSlot;
    selectSlot(Slot::None);
    giveKeyboard(slot);
    if (!isTSL()) {
        _controls.LBL_SELECTTITLE->setTextMessage("");
    }
}

// The button's selection enters the slot, so it is let go first in case the
// pointer left it selected.
void Equipment::giveKeyboard(Slot slot) {
    auto &button = *_btnInv.at(slot);
    _gui->clearActiveControl();
    button.setSelected(false);
    _gui->selectActiveControl(button);
}

// TSL swaps the controlled character's weapon sets, except while an item
// list is open or the roster is browsed. The slots show the swap once it is
// made.
void Equipment::swapWeapons() {
    if (_selectedSlot != Slot::None || browsingRoster() || !_backing) {
        return;
    }
    _backing->switchWeapons();
    _controls.BTN_SWAPWEAPONS->setDisabled(_backing->weaponSwapCoolingDown());
}

std::string Equipment::interfaceText(int strRef) const {
    return _backing ? _backing->interfaceText(strRef) : std::string();
}

void Equipment::setBacking(std::shared_ptr<IEquipmentMenuBacking> backing) {
    _backing = std::move(backing);
    _view = {};
    _listedItems.clear();
    _awaitingRevision.reset();
    if (_gui) {
        refresh();
    }
}

// A row of the open list clicks as the selection moves onto it; a double click
// on it then makes no sound but the item's.
void Equipment::onClick(const std::string &control) {
    if (control == _controls.LB_ITEMS->tag()) {
        return;
    }
    PresentationGUI::onClick(control);
}

void Equipment::onEntered(const std::string &control) {
    PresentationGUI::onEntered(control);
    if (control == _controls.LB_ITEMS->tag() && _selectedSlot != Slot::None) {
        chooseSelectedRow();
    }
}

void Equipment::onSelectionChanged(const std::string &control, bool selected) {
    PresentationGUI::onSelectionChanged(control, selected);
    if (control == _controls.LB_ITEMS->tag() && !selected && _selectedSlot != Slot::None) {
        leaveRow(_chosenRow);
    }
}

void Equipment::leaveRow(int row) {
    if (_backing && row >= 0 && row < static_cast<int>(_listedItems.size())) {
        _backing->leaveItem(_listedItems[row].handle);
    }
}

void Equipment::beginSession() {
    if (_backing) {
        _backing->beginEquipment();
    }
}

void Equipment::endSession() {
    // Leaving the screen closes an open list with nothing changed.
    if (_selectedSlot != Slot::None) {
        closeList();
    }
    if (_backing) {
        _backing->endEquipment();
    }
    _view.subject.rosterBrowse = false;
}

void Equipment::refresh() {
    // A fresh presentation session must not react to the previous session's result.
    _awaitingRevision.reset();
    updateEquipment();
    selectSlot(Slot::None);
    // The slot whose button last held the keyboard is entered again.
    giveKeyboard(_keyboardSlot);
}

bool Equipment::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape &&
        _selectedSlot != Slot::None) {
        cancelList();
        return true;
    }
    if (isPartyKey(event)) {
        if (_selectedSlot != Slot::None) {
            // The party key does nothing over an open list.
            return true;
        }
        if (changeCharacterOnKey(characterChange())) {
            showAgain();
        }
        return true;
    }
    return PresentationGUI::handle(event);
}

MenuCharacterChange Equipment::characterChange() {
    return MenuCharacterChange {
        [this]() { return browsingRoster(); },
        [this]() {
            if (!_backing) {
                return false;
            }
            const int shown = _backing->browsedRosterIndex();
            _backing->nextCharacter();
            return _backing->browsedRosterIndex() != shown;
        },
        [this](int count) {
            if (_backing) {
                _backing->showPortraitCharacter(count);
            }
        },
        [this](int count) { return _backing && _backing->changeCharacter(count); },
        [this](int place) { return _backing && _backing->changeToMember(place); }};
}

void Equipment::changeCharacter(int count) {
    if (changeCharacterOnButton(count, characterChange())) {
        showAgain();
    }
}

void Equipment::pressPortraitArrow(bool right) {
    if (!browsingRoster()) {
        if (changeCharacterOnArrow(right, characterChange())) {
            showAgain();
        }
        return;
    }
    if (!_backing) {
        return;
    }
    _backing->pagePortraits(right);
    _view.subject = _backing->readEquipmentStats().subject;
    updatePortraits();
}

void Equipment::refreshCharacter() {
    if (_selectedSlot != Slot::None) {
        closeList();
    }
    showAgain();
}

void Equipment::showAgain() {
    _awaitingRevision.reset();
    updateEquipment();
    updatePortraits();
    activateSlot(_activeSlot);
    if (_activeSlot != Slot::None) {
        nameSlot(_activeSlot);
    }
}

void Equipment::nameSlot(Slot slot) {
    const auto &strRefs = kSlotStrRefs.at(slot);
    _controls.LBL_SLOTNAME->setTextMessage(interfaceText(_view.droid ? strRefs.droid : strRefs.normal));
}

// Objects still run their actions under the menu, a weapon swap among them,
// and an item put on can run a script, so the slots and values are read
// afresh every frame, whether or not a list is open. When the character
// shown, what it wears or the party's items change other than by a request,
// the slot entered lists its items again, and an open list closes with nothing
// put on.
void Equipment::update(float dt) {
    PresentationGUI::update(dt);
    receiveEquipmentResult();
    if (_backing) {
        if (!_backing->viewChanged()) {
            showChosenValues();
        } else if (_selectedSlot == Slot::None) {
            showAgain();
        } else {
            closeList();
        }
    }
    // TSL's swap button rests while the controlled character's last swap
    // holds the next back.
    if (isTSL()) {
        _controls.BTN_SWAPWEAPONS->setDisabled(!_backing || _backing->weaponSwapCoolingDown());
    }
}

void Equipment::openItems() {
    _keyboardSlot = Slot::Body;
    refresh();
    // The refresh has just read the body slot.
    openSlot(Slot::Body, _view);
}

bool Equipment::openSlot(Slot slot, std::optional<EquipmentView> read) {
    auto view = read ? std::move(*read) : readSlot(slot);
    // A slot that will not open says why in a message box.
    if (!view.slotAvailable) {
        if (view.slotRefusalStrRef != 0 && _onMessage) {
            _onMessage(interfaceText(view.slotRefusalStrRef));
        }
        return false;
    }
    selectSlot(slot, std::move(view));
    return true;
}

// KotOR shows a portrait button for each member after the leader, or while
// the roster is browsed for the companions the browse puts on them, but none
// over an open list. The arrows beside them show with the members' buttons,
// or while the roster is browsed when the browse has them.
void Equipment::updatePortraits() {
    if (isTSL()) {
        return;
    }
    const auto &subject = _view.subject;
    _controls.LBL_PORTRAIT->setBorderFill(subject.portrait);
    showPortraitButtons(_selectedSlot == Slot::None ? subject.portraitButtons : MenuPortraitButtons {},
                        *_controls.BTN_CHANGE1, *_controls.BTN_CHANGE2,
                        optionalControl(_controls.BTN_CHARLEFT), optionalControl(_controls.BTN_CHARRIGHT));
}

void Equipment::selectSlot(Slot slot, std::optional<EquipmentView> read) {
    bool noneSelected = slot == Slot::None;

    for (auto &lbl : _lblInv) {
        lbl.second->setVisible(noneSelected);
    }
    for (auto &btn : _btnInv) {
        btn.second->setVisible(noneSelected);
    }

    _controls.LB_DESC->setVisible(!noneSelected);
    _controls.LBL_SLOTNAME->setVisible(noneSelected);
    // Over the overview the back button closes the screen and is its only
    // button; over a slot's items it goes back, beside the equip button.
    _controls.BTN_BACK->setTextMessage(interfaceText(noneSelected ? kCloseStrRef : kStrRefCancelButton));
    _controls.BTN_EQUIP->setVisible(!noneSelected);
    if (!isTSL() && !noneSelected) {
        _controls.LBL_SELECTTITLE->setTextMessage(interfaceText(kStrRefK1SelectTitle));
    }
    updateK2LoadoutOverlayVisibility(noneSelected);

    if (!isTSL()) {
        _controls.LBL_PORT_BORD->setVisible(noneSelected);
        _controls.LBL_PORTRAIT->setVisible(noneSelected);
        _controls.LBL_TXTBAR->setVisible(noneSelected);
    }
    _selectedSlot = slot;
    updatePortraits();

    if (noneSelected) {
        updateCandidateDescription();
        return;
    }
    activateSlot(slot, std::move(read));
    // An opened slot's item list takes the keyboard.
    _gui->setActiveControl(*_controls.LB_ITEMS);
}

void Equipment::updateK2LoadoutOverlayVisibility(bool visible) {
    if (!isTSL()) {
        return;
    }

    auto setVisible = [visible](auto &control) {
        if (control) {
            control->setVisible(visible);
        }
    };

    // While the roster is browsed the roster buttons stand in for the swap
    // button; an open item list hides both.
    _controls.BTN_SWAPWEAPONS->setVisible(visible && !browsingRoster());
    for (const auto &button : {_controls.BTN_NEXTNPC, _controls.BTN_PREVNPC}) {
        button->setVisible(visible && browsingRoster());
    }
    // K2's normal loadout/stat art overlaps the candidate description panel.
    setVisible(_controls.LBL_ATKL);
    setVisible(_controls.LBL_ATKL2);
    setVisible(_controls.LBL_ATKR);
    setVisible(_controls.LBL_ATKR2);
    setVisible(_controls.LBL_ATTACKMOD);
    setVisible(_controls.LBL_BACK1);
    setVisible(_controls.LBL_DAMAGE);
    setVisible(_controls.LBL_DAMTEXT);
    setVisible(_controls.LBL_DEF);
    setVisible(_controls.LBL_DEF_BACK);
    setVisible(_controls.LBL_DEF_TEXT);
    setVisible(_controls.LBL_TOHIT);
    setVisible(_controls.LBL_TOHITL);
    setVisible(_controls.LBL_TOHITL2);
    setVisible(_controls.LBL_TOHITR);
    setVisible(_controls.LBL_TOHITR2);
}

EquipmentView Equipment::readSlot(Slot slot) const {
    if (!_backing) {
        return EquipmentView {};
    }
    return _backing->readEquipment(slot == Slot::None ? -1 : getInventorySlot(slot));
}

void Equipment::activateSlot(Slot slot, std::optional<EquipmentView> read) {
    _activeSlot = slot;
    _controls.LB_ITEMS->setItemsInteractive(_selectedSlot != Slot::None);
    showRefusal(0);
    updateItems(read ? std::move(*read) : readSlot(slot));
    updateCandidateDescription();
}

void Equipment::updateEquipment() {
    _view = _backing ? _backing->readEquipmentOverview() : EquipmentView {};
    showEquipment(_view);
}

// TSL frames the slots the character's appearance locks in red.
void Equipment::showEquipment(const EquipmentView &view) {
    for (auto &[slot, label] : _lblInv) {
        const int inventorySlot {getInventorySlot(slot)};
        auto equipped = view.equipment.find(inventorySlot);
        label->setBorderFill(equipped == view.equipment.end() ? getEmptySlotIcon(slot, view.droid) : equipped->second);
        label->setBorderAlpha(view.sharedSlots.count(inventorySlot) > 0 ? kSharedWeaponAlpha : 1.0f);
    }
    if (isTSL()) {
        for (auto &[slot, button] : _btnInv) {
            button->setBorderColor(view.lockedSlots.count(getInventorySlot(slot)) != 0 ? kColorRed : kTSLColorNewGreen);
        }
    }
    showText(*_controls.LBL_ATKR, view.mainDamage);
    showText(*_controls.LBL_ATKL, view.offDamage);
    showText(*_controls.LBL_TOHITL, view.offAttack);
    showText(*_controls.LBL_TOHITR, view.mainAttack);
    if (isTSL()) {
        // Only TSL has a second weapon set, and only some of its equipment
        // layouts label one: equip_p.gui ships the second set's slots without
        // the attack and damage labels beside them.
        auto showLabelText = [](const std::shared_ptr<Label> &control, const std::string &text) {
            if (control) {
                showText(*control, text);
            }
        };
        showLabelText(_controls.LBL_ATKR2, view.mainDamage2);
        showLabelText(_controls.LBL_ATKL2, view.offDamage2);
        showLabelText(_controls.LBL_TOHITL2, view.offAttack2);
        showLabelText(_controls.LBL_TOHITR2, view.mainAttack2);
    } else {
        // KotOR shows a raised damage or attack value in green, others in blue.
        auto color = [](bool raised) { return raised ? kColorGreen : kK1ColorBlue; };
        _controls.LBL_ATKR->setTextColor(color(view.mainDamageRaised));
        _controls.LBL_ATKL->setTextColor(color(view.offDamageRaised));
        _controls.LBL_TOHITL->setTextColor(color(view.offAttackRaised));
        _controls.LBL_TOHITR->setTextColor(color(view.mainAttackRaised));
        showVitality(*_controls.LBL_VITALITY, view.subject.currentHitPoints, view.subject.maxHitPoints);
    }
    showText(*_controls.LBL_DEF, view.subject.defense);
}

// A droid's empty slots show icons of their own, named with a "d" after the "i".
std::shared_ptr<Texture> Equipment::getEmptySlotIcon(Slot slot, bool droid) const {
    std::string name;
    switch (slot) {
    case Slot::Implant:
        name = "implant";
        break;
    case Slot::Head:
        name = "head";
        break;
    case Slot::Hands:
        name = "hands";
        break;
    case Slot::ArmL:
        name = "forearm_l";
        break;
    case Slot::Body:
        name = "armor";
        break;
    case Slot::ArmR:
        name = "forearm_r";
        break;
    case Slot::WeapL:
    case Slot::WeapL2:
        name = "weap_l";
        break;
    case Slot::Belt:
        name = "belt";
        break;
    case Slot::WeapR:
    case Slot::WeapR2:
        name = "weap_r";
        break;
    default:
        return nullptr;
    }

    return _presentation.textures.get(std::string(droid ? "id" : "i") + name, TextureUsage::GUI);
}

void Equipment::updateItems(EquipmentView view) {
    _controls.LB_ITEMS->clearItems();
    _view = std::move(view);
    _listedItems.clear();
    if (_activeSlot != Slot::None) {
        MenuItemView none;
        none.name = interfaceText(kNoItemStrRef);
        none.icon = _presentation.textures.get(kNoItemIconResRef, TextureUsage::GUI);
        _listedItems.push_back(std::move(none));
    }
    _listedItems.insert(_listedItems.end(), _view.items.begin(), _view.items.end());
    bool equipped = false;
    for (const auto &item : _listedItems) {
        auto row = itemRow(item.icon, item.stackSize);
        row.text = item.equipped ? markEquipped(item.name, interfaceText(kEquippedItemStrRef)) : item.name;
        row.frameColor = rowFrameColor(item.refusal);
        // Until a list opens, KotOR's rows and TSL's none row show no frame;
        // their icons keep theirs.
        if (_selectedSlot == Slot::None && (!isTSL() || item.handle == 0)) {
            row.frameAlpha = 0.0f;
            row.iconFrameAlpha = 1.0f;
        }
        _controls.LB_ITEMS->addItem(std::move(row));
        equipped = equipped || item.equipped;
    }
    if (_selectedSlot != Slot::None && _view.slotAvailable) {
        _controls.LB_ITEMS->setSelectedItemIndex(equipped ? 1 : 0);
    }
    _chosenRow = _controls.LB_ITEMS->selectedItemIndex();
}

} // namespace game

} // namespace reone
