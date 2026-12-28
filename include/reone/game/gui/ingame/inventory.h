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

#include "../../presentationgui.h"
#include "itemview.h"

namespace reone {

namespace gui {

class Button;
class Label;
class ListBox;

} // namespace gui

namespace graphics {

class Texture;

}

namespace game {

class InventoryMenu : public PresentationGUI {
public:
    InventoryMenu(resource::GameID gameId, const graphics::GraphicsOptions &options,
                  PresentationServices services, std::shared_ptr<IInventoryMenuBacking> backing,
                  std::function<void()> onExit) :
        PresentationGUI(gameId, options, services), _backing(std::move(backing)), _onExit(std::move(onExit)) {
        _resRef = guiResRef("inventory");
    }

    void setBacking(std::shared_ptr<IInventoryMenuBacking> backing);
    /** Shows a message box, as when an entry's item cannot be used. */
    void setOnMessage(std::function<void(const std::string &)> callback) { _onMessage = std::move(callback); }

    /**
     * The party key sounds, then passes control on to the next living
     * member, the roster browsed or not.
     */
    bool handle(const input::Event &event) override;
    void update(float dt) override;

    /**
     * The inventory opens: in KotOR's roster-browsing modules it browses the
     * roster from the leader. It is read as refresh reads it.
     */
    void open();
    /** Reads the inventory again: shows its subject, and lists its items from the first, selected. */
    void refresh();
    /** The page shows the character now led, as refresh does. */
    void refreshCharacter() override { refresh(); }
    /** The new items selected while the inventory was shown stop being new. */
    void markViewedItemsSeen();

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_ALL;
        std::shared_ptr<gui::Button> BTN_ARMOR;
        std::shared_ptr<gui::Button> BTN_CHANGE1;
        std::shared_ptr<gui::Button> BTN_CHANGE2;
        std::shared_ptr<gui::Button> BTN_CHARLEFT;
        std::shared_ptr<gui::Button> BTN_CHARRIGHT;
        std::shared_ptr<gui::Button> BTN_DATAPADS;
        std::shared_ptr<gui::Button> BTN_EXIT;
        std::shared_ptr<gui::Button> BTN_MISC;
        std::shared_ptr<gui::Button> BTN_QUESTITEMS;
        std::shared_ptr<gui::Button> BTN_QUESTS;
        std::shared_ptr<gui::Button> BTN_USEABLE;
        std::shared_ptr<gui::Button> BTN_USEITEM;
        std::shared_ptr<gui::Button> BTN_WEAPONS;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_BAR3;
        std::shared_ptr<gui::Label> LBL_BAR4;
        std::shared_ptr<gui::Label> LBL_BAR5;
        std::shared_ptr<gui::Label> LBL_BAR6;
        std::shared_ptr<gui::Label> LBL_BGPORT;
        std::shared_ptr<gui::Label> LBL_BGSTATS;
        std::shared_ptr<gui::Label> LBL_CREDITS;
        std::shared_ptr<gui::Label> LBL_CREDITS_VALUE;
        std::shared_ptr<gui::Label> LBL_DEF;
        std::shared_ptr<gui::Label> LBL_FILTER;
        std::shared_ptr<gui::Label> LBL_INV;
        std::shared_ptr<gui::Label> LBL_PORT;
        std::shared_ptr<gui::Label> LBL_VIT;
        std::shared_ptr<gui::ListBox> LB_DESCRIPTION;
        std::shared_ptr<gui::ListBox> LB_ITEMS;
    };

    Controls _controls;
    InventoryFilter _filter {InventoryFilter::All};
    int _selectedItemIdx {-1};
    std::vector<MenuItemView> _listedItems;
    InventoryView _view;
    std::shared_ptr<IInventoryMenuBacking> _backing;
    std::function<void()> _onExit;
    std::function<void(const std::string &)> _onMessage;
    /** KotOR's use button's authored border colour, shown while the list has items. */
    glm::vec3 _useItemBorderColor {1.0f};

    void onGUILoaded() override;
    /** The pointer leaving the item list leaves the selected row. */
    void onSelectionChanged(const std::string &control, bool selected) override;
    /**
     * KotOR's portrait buttons: control goes to the member the button shows,
     * party place \p count; while the roster is browsed they show the
     * companion the button shows, passing none on.
     */
    void changeCharacter(int count);
    /**
     * KotOR's arrows: while the roster is browsed they page the portrait
     * buttons; otherwise control passes on to the next living member, or back
     * to the previous.
     */
    void pressPortraitArrow(bool right);
    /** How the screen changes character: through its backing, which browses the roster in KotOR's browse modules. */
    MenuCharacterChange characterChange();
    void configureItemsListBox();
    void configureFilterControls();
    /** Shows the read subject's portraits, credits and values. */
    void showSubject();
    /**
     * Reads the inventory again, the list keeping its scroll offset and its
     * selected item, and the item's description its own. No row is selected
     * once that item is gone, so that Use does not go on to the item that
     * took its place.
     */
    void refreshInPlace();
    /**
     * Lists the read items from \p offset, or as near as keeps the list full,
     * with the given row selected, in view or not, or none for -1.
     */
    void listItems(int selectedRow, int offset);
    /** The interface string of strRef, its tokens resolved; empty without a backing. */
    std::string interfaceText(int strRef) const;
    void refreshCredits();
    void refreshStats();
    void advanceK1Filter();
    void setFilter(InventoryFilter filter);
    void updateFilterControls();
    /**
     * Describes the row the selection moved to. The row it left and the row it
     * came onto are told to the backing, which keeps track of new items.
     */
    void updateItemDescription();
    /**
     * The row the selection is on is left: the backing is told, and a row
     * whose item stops being new takes the colours of other rows.
     */
    void leaveItemRow();
    void clearItemDescription();
    /** Use the selected entry's item, show why it cannot be used, or do nothing, as the entry says. */
    void activateSelectedItem();
    /** Colour the use button as available only for an entry that uses its item and is not held back. */
    void updateUseItemButton();

    void bindControls() {
        _controls.BTN_ALL = findControl<gui::Button>("BTN_ALL");
        _controls.BTN_ARMOR = findControl<gui::Button>("BTN_ARMOR");
        _controls.BTN_DATAPADS = findControl<gui::Button>("BTN_DATAPADS");
        _controls.BTN_EXIT = findControl<gui::Button>("BTN_EXIT");
        _controls.BTN_MISC = findControl<gui::Button>("BTN_MISC");
        _controls.BTN_QUESTITEMS = findControl<gui::Button>("BTN_QUESTITEMS");
        _controls.BTN_QUESTS = findControl<gui::Button>("BTN_QUESTS");
        _controls.BTN_USEABLE = findControl<gui::Button>("BTN_USEABLE");
        _controls.BTN_USEITEM = findControl<gui::Button>("BTN_USEITEM");
        _controls.BTN_WEAPONS = findControl<gui::Button>("BTN_WEAPONS");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_BAR3 = findControl<gui::Label>("LBL_BAR3");
        _controls.LBL_BAR4 = findControl<gui::Label>("LBL_BAR4");
        _controls.LBL_BAR5 = findControl<gui::Label>("LBL_BAR5");
        _controls.LBL_BAR6 = findControl<gui::Label>("LBL_BAR6");
        _controls.LBL_BGPORT = findControl<gui::Label>("LBL_BGPORT");
        _controls.LBL_BGSTATS = findControl<gui::Label>("LBL_BGSTATS");
        _controls.LBL_CREDITS = findControl<gui::Label>("LBL_CREDITS");
        _controls.LBL_CREDITS_VALUE = findControl<gui::Label>("LBL_CREDITS_VALUE");
        _controls.LBL_DEF = findControl<gui::Label>("LBL_DEF");
        _controls.LBL_FILTER = findControl<gui::Label>("LBL_FILTER");
        _controls.LBL_INV = findControl<gui::Label>("LBL_INV");
        _controls.LBL_PORT = findControl<gui::Label>("LBL_PORT");
        _controls.LBL_VIT = findControl<gui::Label>("LBL_VIT");
        _controls.LB_DESCRIPTION = findControl<gui::ListBox>("LB_DESCRIPTION");
        _controls.LB_ITEMS = findControl<gui::ListBox>("LB_ITEMS");
        if (!isTSL()) {
            // Only KotOR's screen has portrait buttons of its own; TSL's are
            // the menu's footer.
            _controls.BTN_CHANGE1 = findControl<gui::Button>("BTN_CHANGE1");
            _controls.BTN_CHANGE2 = findControl<gui::Button>("BTN_CHANGE2");
            // The arrows beside them, where the screen has them.
            _controls.BTN_CHARLEFT = findControl<gui::Button>("BTN_CHARLEFT");
            _controls.BTN_CHARRIGHT = findControl<gui::Button>("BTN_CHARRIGHT");
        }
    }
};

} // namespace game

} // namespace reone
