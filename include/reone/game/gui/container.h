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

#include "../gui.h"

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../helditems.h"
#include "../object.h"
#include "../runtimeref.h"

namespace reone {

namespace game {

class ContainerGUI : public GameGUI {
public:
    ContainerGUI(Game &game, ServicesView &services) :
        GameGUI(game, services) {
        _resRef = guiResRef("container");
    }

    /**
     * Shows a container's inventory. Whether OK takes everything is settled
     * as its items are first listed.
     */
    void open(std::shared_ptr<Object> container);
    /**
     * Escape closes the screen as Cancel does and, while the container's
     * items are shown, Return as OK does; their repeats do nothing.
     */
    bool handle(const input::Event &event) override;
    void update(float dt) override;

    bool displays(const Object &object) const { return _container.resolve().get() == &object; }
    /** The screen is closed from outside: the controlled creature takes everything left. */
    void closeTakingAll();

private:
    struct Controls {
        std::shared_ptr<gui::Button> BTN_CANCEL;
        std::shared_ptr<gui::Button> BTN_GIVEITEMS;
        std::shared_ptr<gui::Button> BTN_OK;
        std::shared_ptr<gui::Label> LBL_MESSAGE;
        std::shared_ptr<gui::Label> LBL_OK;
        std::shared_ptr<gui::ListBox> LB_ITEMS;
    };

    Controls _controls;

    enum class Mode {
        ContainerToPlayer,
        PlayerToContainer,
    };

    Mode _mode {Mode::ContainerToPlayer};
    RuntimeObjectRef<Object> _container;
    /**
     * The list shows the container as it is once the world update in which
     * the screen opened has finished, its open and used scripts included.
     */
    bool _itemsListed {false};
    /**
     * Whether the container held items as they were first listed, its open
     * script having run: OK then takes everything it holds.
     */
    bool _heldItemsWhenListed {false};
    /** The stacks the list shows, to tell when what it lists has changed. */
    HeldItems _listed;

    std::string _giveItemMsg;
    std::string _getItemsMsg;

    void onGUILoaded() override;

    /** The container shown; throws once it is no longer a live object. */
    Object &container() const;

    void bindControls() {
        _controls.BTN_CANCEL = findControl<gui::Button>("BTN_CANCEL");
        _controls.BTN_GIVEITEMS = findControl<gui::Button>("BTN_GIVEITEMS");
        _controls.BTN_OK = findControl<gui::Button>("BTN_OK");
        _controls.LBL_MESSAGE = findControl<gui::Label>("LBL_MESSAGE");
        _controls.LBL_OK = findControl<gui::Label>("LBL_OK");
        _controls.LB_ITEMS = findControl<gui::ListBox>("LB_ITEMS");
    }

    void configureItemsListBox();
    /** Which of its source's items the list shows: the list of items to give leaves out credits and plot items. */
    static std::function<bool(const Item &)> listedItems(bool giving);
    /** Lists every item \p source holds; the list of items to give leaves out credits and plot items. */
    void populateItems(Object &source, bool giving);
    /** Sets the caption, the texts of OK and of the switch button, and whether the list's entries can be picked, for \p mode. */
    void showMode(Mode mode);
    /** The caption over the container's items, for what it holds. */
    int takeCaption(const Object &container) const;
    /** Shows the string \p strRef as the caption over the list. */
    void showCaption(int strRef);
    /** Shows the string \p strRef on OK, and on the label beside it where the layout has one. */
    void showOkText(int strRef);
    /** Taking from \p container: its caption, and OK's text for whether OK takes everything. */
    void showTakeTexts(const Object &container);
    void switchMode();
    /** The leader gives the container the item of the list entry \p entry. */
    void queueGiveOfEntry(const std::string &entry);
    /**
     * Lists what the list shows again once it has changed, as when a give
     * has gone through, keeping the scroll offset and the selected row.
     */
    void refreshItems();
    /** Closes the container's inventory, taking everything in it when \p takeAll, and returns to the game. */
    void close(bool takeAll = false);
};

} // namespace game

} // namespace reone
