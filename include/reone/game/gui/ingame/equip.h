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
#include "reone/gui/control/imagebutton.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../../presentationgui.h"
#include "itemview.h"

namespace reone {

namespace game {

class Equipment : public PresentationGUI {
public:
    enum class Slot {
        None,
        Implant,
        Head,
        Hands,
        ArmL,
        Body,
        ArmR,
        WeapL,
        Belt,
        WeapR,
        WeapL2,
        WeapR2
    };

    Equipment(resource::GameID gameId, const graphics::GraphicsOptions &options,
              PresentationServices services, std::shared_ptr<IEquipmentMenuBacking> backing,
              std::function<void()> onExit) :
        PresentationGUI(gameId, options, services), _backing(std::move(backing)), _onExit(std::move(onExit)) {
        _resRef = guiResRef("equip");
    }

    void setBacking(std::shared_ptr<IEquipmentMenuBacking> backing);
    /** Called when a slot opens its list of items. */
    void setOnSlotOpened(std::function<void()> callback) { _onSlotOpened = std::move(callback); }
    /** Shows a message box, as when a slot will not open. */
    void setOnMessage(std::function<void(const std::string &)> callback) { _onMessage = std::move(callback); }
    /**
     * Shows the character's equipment with no list open, the slot whose
     * button last held the keyboard entered again.
     */
    void refresh();
    /**
     * The page shows the character now led, and the slot entered stays
     * entered, listing the new character's items. No item list is open, as
     * one disables the footer's portraits; one that were would close with
     * nothing put on.
     */
    void refreshCharacter() override;
    /**
     * Escape closes an open item list. Over an open list the party key does
     * nothing; with no list open it sounds, then passes control on, or shows
     * the next companion while the roster is browsed.
     */
    bool handle(const input::Event &event) override;
    /** Whether a slot's item list is open. */
    bool itemListOpen() const { return _selectedSlot != Slot::None; }
    void update(float dt) override;
    /** Shows the equipment with the body slot's list open, when it opens. */
    void openItems();
    /** The screen opens: the backing chooses whose equipment it shows. */
    void beginSession();
    /** The screen closes, closing an open list with nothing put on and leaving any roster browsing. */
    void endSession();
    /** Whether the screen browses the roster rather than the party. */
    bool browsingRoster() const { return _view.subject.rosterBrowse; }
    /** While the roster is browsed, the character shown, if it still exists. */
    std::shared_ptr<Creature> browsedCharacter() const { return _backing ? _backing->browsedCharacter() : nullptr; }
    /** While the roster is browsed, the roster index of the companion shown; -1 for the player or otherwise. */
    int browsedRosterIndex() const { return _backing ? _backing->browsedRosterIndex() : -1; }

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_CHANGE1;
        std::shared_ptr<gui::Button> BTN_CHANGE2;
        std::shared_ptr<gui::Button> BTN_CHARLEFT;
        std::shared_ptr<gui::Button> BTN_CHARRIGHT;
        std::shared_ptr<gui::Button> BTN_EQUIP;
        std::shared_ptr<gui::Button> BTN_INV_ARM_L;
        std::shared_ptr<gui::Button> BTN_INV_ARM_R;
        std::shared_ptr<gui::Button> BTN_INV_BELT;
        std::shared_ptr<gui::Button> BTN_INV_BODY;
        std::shared_ptr<gui::Button> BTN_INV_HANDS;
        std::shared_ptr<gui::Button> BTN_INV_HEAD;
        std::shared_ptr<gui::Button> BTN_INV_IMPLANT;
        std::shared_ptr<gui::Button> BTN_INV_WEAP_L;
        std::shared_ptr<gui::Button> BTN_INV_WEAP_L2;
        std::shared_ptr<gui::Button> BTN_INV_WEAP_R;
        std::shared_ptr<gui::Button> BTN_INV_WEAP_R2;
        std::shared_ptr<gui::Button> BTN_NEXTNPC;
        std::shared_ptr<gui::Button> BTN_PREVNPC;
        std::shared_ptr<gui::Button> BTN_SWAPWEAPONS;
        std::shared_ptr<gui::Label> LBL_ATKL;
        std::shared_ptr<gui::Label> LBL_ATKL2;
        std::shared_ptr<gui::Label> LBL_ATKR;
        std::shared_ptr<gui::Label> LBL_ATKR2;
        std::shared_ptr<gui::Label> LBL_ATTACKMOD;
        std::shared_ptr<gui::Label> LBL_ATTACK_INFO;
        std::shared_ptr<gui::Label> LBL_BACK1;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_CANTEQUIP;
        std::shared_ptr<gui::Label> LBL_DAMAGE;
        std::shared_ptr<gui::Label> LBL_DAMTEXT;
        std::shared_ptr<gui::Label> LBL_DEF;
        std::shared_ptr<gui::Label> LBL_DEF_BACK;
        std::shared_ptr<gui::Label> LBL_DEF_INFO;
        std::shared_ptr<gui::Label> LBL_DEF_TEXT;
        std::shared_ptr<gui::Label> LBL_INV_ARM_L;
        std::shared_ptr<gui::Label> LBL_INV_ARM_R;
        std::shared_ptr<gui::Label> LBL_INV_BELT;
        std::shared_ptr<gui::Label> LBL_INV_BODY;
        std::shared_ptr<gui::Label> LBL_INV_HANDS;
        std::shared_ptr<gui::Label> LBL_INV_HEAD;
        std::shared_ptr<gui::Label> LBL_INV_IMPLANT;
        std::shared_ptr<gui::Label> LBL_INV_WEAP_L;
        std::shared_ptr<gui::Label> LBL_INV_WEAP_L2;
        std::shared_ptr<gui::Label> LBL_INV_WEAP_R;
        std::shared_ptr<gui::Label> LBL_INV_WEAP_R2;
        std::shared_ptr<gui::Label> LBL_PORTRAIT;
        std::shared_ptr<gui::Label> LBL_PORT_BORD;
        std::shared_ptr<gui::Label> LBL_SELECTTITLE;
        std::shared_ptr<gui::Label> LBL_SLOTNAME;
        std::shared_ptr<gui::Label> LBL_TITLE;
        std::shared_ptr<gui::Label> LBL_TOHIT;
        std::shared_ptr<gui::Label> LBL_TOHITL;
        std::shared_ptr<gui::Label> LBL_TOHITL2;
        std::shared_ptr<gui::Label> LBL_TOHITR;
        std::shared_ptr<gui::Label> LBL_TOHITR2;
        std::shared_ptr<gui::Label> LBL_TXTBAR;
        std::shared_ptr<gui::Label> LBL_VITALITY;
        std::shared_ptr<gui::ListBox> LB_DESC;
        std::shared_ptr<gui::ListBox> LB_ITEMS;
    };

    Controls _controls;

    std::unordered_map<Equipment::Slot, std::shared_ptr<gui::Label>> _lblInv;
    std::unordered_map<Equipment::Slot, std::shared_ptr<gui::Button>> _btnInv;

    std::shared_ptr<IEquipmentMenuBacking> _backing;
    std::function<void()> _onExit;
    std::function<void()> _onSlotOpened;
    std::function<void(const std::string &)> _onMessage;
    EquipmentView _view;
    std::vector<MenuItemView> _listedItems;
    std::optional<uint64_t> _awaitingRevision;
    /** The awaited request clears the slot. */
    bool _awaitingClear {false};
    /**
     * The row of the open list last chosen, or selected when it opened; its
     * description is the one shown.
     */
    int _chosenRow {-1};

    /** Takes the awaited request's result, which closes the list. */
    void receiveEquipmentResult();

    Slot _selectedSlot {Slot::None};
    Slot _activeSlot {Slot::None};
    /**
     * The slot whose button last held the keyboard, the body's before any
     * other: entered again whenever the screen is shown.
     */
    Slot _keyboardSlot {Slot::Body};

    void onGUILoaded() override;

    void bindControls() {
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_EQUIP = findControl<gui::Button>("BTN_EQUIP");
        _controls.BTN_INV_ARM_L = findControl<gui::Button>("BTN_INV_ARM_L");
        _controls.BTN_INV_ARM_R = findControl<gui::Button>("BTN_INV_ARM_R");
        _controls.BTN_INV_BELT = findControl<gui::Button>("BTN_INV_BELT");
        _controls.BTN_INV_BODY = findControl<gui::Button>("BTN_INV_BODY");
        _controls.BTN_INV_HANDS = findControl<gui::Button>("BTN_INV_HANDS");
        _controls.BTN_INV_HEAD = findControl<gui::Button>("BTN_INV_HEAD");
        _controls.BTN_INV_IMPLANT = findControl<gui::Button>("BTN_INV_IMPLANT");
        _controls.BTN_INV_WEAP_L = findControl<gui::Button>("BTN_INV_WEAP_L");
        _controls.BTN_INV_WEAP_L2 = findControl<gui::Button>("BTN_INV_WEAP_L2");
        _controls.BTN_INV_WEAP_R = findControl<gui::Button>("BTN_INV_WEAP_R");
        _controls.BTN_INV_WEAP_R2 = findControl<gui::Button>("BTN_INV_WEAP_R2");
        _controls.LBL_ATKL = findControl<gui::Label>("LBL_ATKL");
        _controls.LBL_ATKL2 = findControl<gui::Label>("LBL_ATKL2");
        _controls.LBL_ATKR = findControl<gui::Label>("LBL_ATKR");
        _controls.LBL_ATKR2 = findControl<gui::Label>("LBL_ATKR2");
        _controls.LBL_ATTACKMOD = findControl<gui::Label>("LBL_ATTACKMOD");
        _controls.LBL_ATTACK_INFO = findControl<gui::Label>("LBL_ATTACK_INFO");
        _controls.LBL_BACK1 = findControl<gui::Label>("LBL_BACK1");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_CANTEQUIP = findControl<gui::Label>("LBL_CANTEQUIP");
        _controls.LBL_DAMAGE = findControl<gui::Label>("LBL_DAMAGE");
        _controls.LBL_DAMTEXT = findControl<gui::Label>("LBL_DAMTEXT");
        _controls.LBL_DEF = findControl<gui::Label>("LBL_DEF");
        _controls.LBL_DEF_BACK = findControl<gui::Label>("LBL_DEF_BACK");
        _controls.LBL_DEF_INFO = findControl<gui::Label>("LBL_DEF_INFO");
        _controls.LBL_DEF_TEXT = findControl<gui::Label>("LBL_DEF_TEXT");
        _controls.LBL_INV_ARM_L = findControl<gui::Label>("LBL_INV_ARM_L");
        _controls.LBL_INV_ARM_R = findControl<gui::Label>("LBL_INV_ARM_R");
        _controls.LBL_INV_BELT = findControl<gui::Label>("LBL_INV_BELT");
        _controls.LBL_INV_BODY = findControl<gui::Label>("LBL_INV_BODY");
        _controls.LBL_INV_HANDS = findControl<gui::Label>("LBL_INV_HANDS");
        _controls.LBL_INV_HEAD = findControl<gui::Label>("LBL_INV_HEAD");
        _controls.LBL_INV_IMPLANT = findControl<gui::Label>("LBL_INV_IMPLANT");
        _controls.LBL_INV_WEAP_L = findControl<gui::Label>("LBL_INV_WEAP_L");
        _controls.LBL_INV_WEAP_L2 = findControl<gui::Label>("LBL_INV_WEAP_L2");
        _controls.LBL_INV_WEAP_R = findControl<gui::Label>("LBL_INV_WEAP_R");
        _controls.LBL_INV_WEAP_R2 = findControl<gui::Label>("LBL_INV_WEAP_R2");
        _controls.LBL_PORTRAIT = findControl<gui::Label>("LBL_PORTRAIT");
        _controls.LBL_PORT_BORD = findControl<gui::Label>("LBL_PORT_BORD");
        _controls.LBL_SELECTTITLE = findControl<gui::Label>("LBL_SELECTTITLE");
        _controls.LBL_SLOTNAME = findControl<gui::Label>("LBL_SLOTNAME");
        _controls.LBL_TITLE = findControl<gui::Label>("LBL_TITLE");
        _controls.LBL_TOHIT = findControl<gui::Label>("LBL_TOHIT");
        _controls.LBL_TOHITL = findControl<gui::Label>("LBL_TOHITL");
        _controls.LBL_TOHITL2 = findControl<gui::Label>("LBL_TOHITL2");
        _controls.LBL_TOHITR = findControl<gui::Label>("LBL_TOHITR");
        _controls.LBL_TOHITR2 = findControl<gui::Label>("LBL_TOHITR2");
        _controls.LBL_TXTBAR = findControl<gui::Label>("LBL_TXTBAR");
        _controls.LBL_VITALITY = findControl<gui::Label>("LBL_VITALITY");
        _controls.LB_DESC = findControl<gui::ListBox>("LB_DESC");
        _controls.LB_ITEMS = findControl<gui::ListBox>("LB_ITEMS");
        if (isTSL()) {
            // Only TSL's screen swaps weapon sets and pages the roster.
            _controls.BTN_NEXTNPC = findControl<gui::Button>("BTN_NEXTNPC");
            _controls.BTN_PREVNPC = findControl<gui::Button>("BTN_PREVNPC");
            _controls.BTN_SWAPWEAPONS = findControl<gui::Button>("BTN_SWAPWEAPONS");
        } else {
            // Only KotOR's screen has portrait buttons of its own; TSL's are
            // the menu's footer.
            _controls.BTN_CHANGE1 = findControl<gui::Button>("BTN_CHANGE1");
            _controls.BTN_CHANGE2 = findControl<gui::Button>("BTN_CHANGE2");
            _controls.BTN_CHARLEFT = findControl<gui::Button>("BTN_CHARLEFT");
            _controls.BTN_CHARRIGHT = findControl<gui::Button>("BTN_CHARRIGHT");
        }
    }

    void configureItemsListBox();
    void updateCandidateDescription();
    /** Says why the open list's chosen item cannot be put on, or with 0 that it can. */
    void showRefusal(int strRef);
    void updateEquipment();
    /** Show the view's equipped items and values in the slots and value labels. */
    void showEquipment(const EquipmentView &view);
    void updateK2LoadoutOverlayVisibility(bool visible);
    /** Lists the items of the view, read for the active slot. */
    void updateItems(EquipmentView view);
    void updatePortraits();
    /** The slot's view: its equipment and what its list holds; nothing without a backing. */
    EquipmentView readSlot(Slot slot) const;
    /** Enters the slot and lists its items, from \p read when the slot was just read. */
    void activateSlot(Slot slot, std::optional<EquipmentView> read = std::nullopt);
    /** Names the slot in LBL_SLOTNAME; a droid's slots have names of their own. */
    void nameSlot(Slot slot);
    /**
     * Opens the slot's list, from \p read when the slot was just read, or
     * with Slot::None shows the overview; the caller then enters a slot.
     */
    void selectSlot(Slot slot, std::optional<EquipmentView> read = std::nullopt);
    /**
     * Opens the slot's list, from \p read when the slot was just read, or
     * says in a message box why it will not open.
     * @return whether the list opened
     */
    bool openSlot(Slot slot, std::optional<EquipmentView> read = std::nullopt);
    /**
     * KotOR's portrait buttons: control goes to the member the button shows,
     * party place \p count, or while the roster is browsed the screen shows
     * the button's companion.
     */
    void changeCharacter(int count);
    /**
     * KotOR's arrows: while the roster is browsed they page the portrait
     * buttons through it; otherwise control passes on to the next living
     * member, or back to the previous.
     */
    void pressPortraitArrow(bool right);
    /**
     * Shows the character, its equipment and the entered slot's items as they
     * now are, as after a change of character.
     */
    void showAgain();
    /** How the screen changes character: through its backing, which also browses the roster. */
    MenuCharacterChange characterChange();

    /** The icon of an empty slot, a droid's or another's. */
    std::shared_ptr<graphics::Texture> getEmptySlotIcon(Slot slot, bool droid) const;
    /** The interface string of strRef, its tokens resolved; empty without a backing. */
    std::string interfaceText(int strRef) const;

    /**
     * Describe the open list's newly selected row, after leaving the row the
     * selection moved off. Nothing is put on.
     */
    void chooseSelectedRow();
    /**
     * Show the values as they are or, over an open list in KotOR, as they
     * would be with the chosen row's item on.
     */
    void showChosenValues();
    /** Whether the open list's chosen row can be put on, or clears the slot. */
    bool chosenRowUsable() const;
    /** Close the open list by Back or Escape, with nothing put on. */
    void cancelList();
    /** Choosing a row of the open list is silent. */
    void onClick(const std::string &control) override;
    /** The selection moving onto a row of the open list describes that row. */
    void onEntered(const std::string &control) override;
    /** The pointer leaving the open list leaves the row last chosen. */
    void onSelectionChanged(const std::string &control, bool selected) override;
    /** A row of the open list is left: in TSL a new item stops being new. */
    void leaveRow(int row);
    /**
     * Leave the chosen row and close the open list; its slot takes the
     * keyboard and stays entered, named, with its items listed. KotOR's list
     * title is cleared.
     */
    void closeList();
    /** The slot's button takes the keyboard, hilighted, which enters and names the slot, silently. */
    void giveKeyboard(Slot slot);
    /** TSL's weapon swap, refused while a list is open or the roster is browsed. */
    void swapWeapons();
    /**
     * OK, or a double click or Return on a row, puts the row's item on and
     * closes the list; a row that cannot be put on leaves the list open.
     */
    void confirmSelectedRow();
};

} // namespace game

} // namespace reone
