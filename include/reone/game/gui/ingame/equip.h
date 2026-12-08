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
#include "reone/resource/strings.h"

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
              PresentationServices services, resource::IStrings &strings,
              std::shared_ptr<IEquipmentMenuBacking> backing, std::function<void()> onExit) :
        PresentationGUI(gameId, options, services), _strings(strings),
        _backing(std::move(backing)), _onExit(std::move(onExit)) {
        _resRef = guiResRef("equip");
    }

    void setBacking(std::shared_ptr<IEquipmentMenuBacking> backing);
    /** Called when a slot opens its list of items. */
    void setOnSlotOpened(std::function<void()> callback) { _onSlotOpened = std::move(callback); }
    /** Shows a message box, as when a slot will not open. */
    void setOnMessage(std::function<void(const std::string &)> callback) { _onMessage = std::move(callback); }
    void update();
    /** The page shows the character now led, as after a change of its own (showChangedCharacter). */
    void refreshCharacter() override { showChangedCharacter(); }
    /**
     * Escape closes an open item list; with none open, the party key sounds
     * and gives control to the next member standing.
     */
    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void openItems();
    /** The screen opens: the backing chooses whose equipment it shows. */
    void beginSession();
    /** The screen closes, leaving any roster browsing. */
    void endSession();
    /** Whether the screen pages through the roster rather than the party. */
    bool browsingRoster() const { return _backing && _backing->browsingRoster(); }
    /** While the roster is browsed, the character shown, if it still exists. */
    std::shared_ptr<Creature> browsedCharacter() const { return _backing ? _backing->browsedCharacter() : nullptr; }
    /** While the roster is browsed, the roster index of the companion shown; -1 for the player or otherwise. */
    int browsedRosterIndex() const { return _backing ? _backing->browsedRosterIndex() : -1; }

private:
    static constexpr int kNumControlsBar = 5;

    struct Controls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Button> BTN_CHANGE1;
        std::shared_ptr<gui::Button> BTN_CHANGE2;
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
        std::shared_ptr<gui::Label> LBL_BAR3;
        std::shared_ptr<gui::Label> LBL_BAR4;
        std::shared_ptr<gui::Label> LBL_BAR5;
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

    std::vector<std::shared_ptr<gui::Label>> _lblBar;
    std::unordered_map<Equipment::Slot, std::shared_ptr<gui::Label>> _lblInv;
    std::unordered_map<Equipment::Slot, std::shared_ptr<gui::Button>> _btnInv;

    resource::IStrings &_strings;
    std::shared_ptr<IEquipmentMenuBacking> _backing;
    std::function<void()> _onExit;
    std::function<void()> _onSlotOpened;
    std::function<void(const std::string &)> _onMessage;
    EquipmentView _view;
    std::vector<MenuItemView> _listedItems;
    std::optional<uint64_t> _awaitingRevision;

    void receiveEquipmentResult();

    Slot _selectedSlot {Slot::None};
    Slot _activeSlot {Slot::None};
    int _selectedItemIdx {-1};

    void onGUILoaded() override;

    void bindControls() {
        _controls.BTN_BACK = findControl<gui::Button>("BTN_BACK");
        _controls.BTN_CHANGE1 = findControl<gui::Button>("BTN_CHANGE1");
        _controls.BTN_CHANGE2 = findControl<gui::Button>("BTN_CHANGE2");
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
        _controls.BTN_NEXTNPC = findControl<gui::Button>("BTN_NEXTNPC");
        _controls.BTN_PREVNPC = findControl<gui::Button>("BTN_PREVNPC");
        _controls.BTN_SWAPWEAPONS = findControl<gui::Button>("BTN_SWAPWEAPONS");
        _controls.LBL_ATKL = findControl<gui::Label>("LBL_ATKL");
        _controls.LBL_ATKL2 = findControl<gui::Label>("LBL_ATKL2");
        _controls.LBL_ATKR = findControl<gui::Label>("LBL_ATKR");
        _controls.LBL_ATKR2 = findControl<gui::Label>("LBL_ATKR2");
        _controls.LBL_ATTACKMOD = findControl<gui::Label>("LBL_ATTACKMOD");
        _controls.LBL_ATTACK_INFO = findControl<gui::Label>("LBL_ATTACK_INFO");
        _controls.LBL_BACK1 = findControl<gui::Label>("LBL_BACK1");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_BAR3 = findControl<gui::Label>("LBL_BAR3");
        _controls.LBL_BAR4 = findControl<gui::Label>("LBL_BAR4");
        _controls.LBL_BAR5 = findControl<gui::Label>("LBL_BAR5");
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
    }

    void configureItemsListBox();
    void clearCandidateDescription();
    void updateCandidateDescription();
    void updateEquipment();
    void updateK2LoadoutOverlayVisibility(bool visible);
    void updateItems();
    void updatePortraits();
    void activateSlot(Slot slot);
    void selectSlot(Slot slot);
    /** The pointer or the keyboard is on the slot's button: the list shows its items, and the label its name. */
    void enterSlot(Slot slot);
    /**
     * Shows the character after a change of character: an open item list
     * closes; with none open, the slot entered stays entered, listing its
     * items for the character now shown.
     */
    void showChangedCharacter();
    /** Give control to the party member at party place \p place, when it is standing, with the entry sound. */
    void changeCharacter(int place);
    /** Give control to the \p count-th member standing after the leader, with the entry sound; a negative count counts back. */
    void stepCharacter(int count);

    std::shared_ptr<graphics::Texture> getEmptySlotIcon(Slot slot) const;
    /** The interface string of strRef, its tokens resolved; empty without a backing. */
    std::string interfaceText(int strRef) const;

    void confirmSelectedCandidate();
    void confirmCandidateItem(const std::string &item);
    void onItemsListBoxItemClick(const std::string &item);
};

} // namespace game

} // namespace reone
