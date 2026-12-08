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
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../../gui.h"
#include "../../journal.h"

namespace reone {

namespace gui {

class Button;

}

namespace game {

class JournalMenu : public GameGUI {
public:
    JournalMenu(Game &game, ServicesView &services) :
        GameGUI(game, services) {
        _resRef = guiResRef("journal");
    }

    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void render() override;
    void clearSelection() override;

    /** The quest items panel has its title where the in-game menu's navigation is. */
    bool coversInGameMenu() const override { return _questItemsOpen; }

    /**
     * The journal opens in the sort last chosen; after a quest arrived or
     * moved on, in order received for this opening alone, unless the lists
     * are swapped while it shows.
     */
    void open();
    /** Reload the quest list from the journal. */
    void refresh();
    /** The quests the player read while the journal was shown are no longer new. */
    void markReadQuestsSeen();

private:
    friend class JournalMenuTestAccess;

    /** How the quest list is sorted, in the order KotOR's sort button steps through. */
    enum class Sort {
        /** The quest that arrived or moved on last comes first. */
        OrderReceived,
        Name,
        /** The most urgent first. */
        Priority,
        /** By planet number, the highest first. */
        Planet,
    };

    /** The sort after the given one, from the last back to the first. */
    static Sort nextSort(Sort sort);

    struct Controls {
        std::shared_ptr<gui::Button> BTN_EXIT;
        std::shared_ptr<gui::Button> BTN_FILTER_NAME;
        std::shared_ptr<gui::Button> BTN_FILTER_PLANET;
        std::shared_ptr<gui::Button> BTN_FILTER_PRIORITY;
        std::shared_ptr<gui::Button> BTN_FILTER_TIME;
        std::shared_ptr<gui::Button> BTN_MESSAGES;
        std::shared_ptr<gui::Button> BTN_QUESTITEMS;
        std::shared_ptr<gui::Button> BTN_SORT;
        std::shared_ptr<gui::Button> BTN_SWAPTEXT;
        std::shared_ptr<gui::Label> LBL_BAR1;
        std::shared_ptr<gui::Label> LBL_BAR2;
        std::shared_ptr<gui::Label> LBL_BAR3;
        std::shared_ptr<gui::Label> LBL_BAR4;
        std::shared_ptr<gui::Label> LBL_BAR5;
        std::shared_ptr<gui::ListBox> LBL_ITEM_DESCRIPTION;
        std::shared_ptr<gui::Label> LBL_TITLE;
        std::shared_ptr<gui::ListBox> LB_ITEMS;
    };

    struct QuestItemsControls {
        std::shared_ptr<gui::Button> BTN_BACK;
        std::shared_ptr<gui::Label> LBL_TITLE;
        std::shared_ptr<gui::ListBox> LB_ITEMS;
        std::shared_ptr<gui::ListBox> LB_ITEM_DESCRIPTION;
    };

    struct Row {
        const Journal::Quest *quest;
        const resource::JRL::Category *category;
        /** The quest's name as the journal holds it, which the name sort compares. */
        std::string name;
    };

    Controls _controls;
    /** The sort shown. */
    Sort _sort {Sort::OrderReceived};
    /**
     * The list shows the completed quests rather than the active ones, as
     * the journal last showed (Journal::showsCompleted).
     */
    bool _showCompleted {false};
    /** The plot ID of the quest whose entry is shown; empty for none. */
    std::string _shownQuest;
    /** The plot IDs of the quests read while the journal is shown. */
    std::vector<std::string> _readQuests;

    std::shared_ptr<gui::IGUI> _questItemsGUI;
    QuestItemsControls _questItemsControls;
    /** The descriptions of the quest items listed, row by row. */
    std::vector<std::string> _questItemDescriptions;
    bool _questItemsOpen {false};

    void onGUILoaded() override;
    void setSort(Sort sort);
    static void sortRows(std::vector<Row> &rows, Sort sort);
    /**
     * Show the completed quests in place of the active ones, or the other way
     * round; later openings keep the sort shown.
     */
    void swapQuests();
    /** Name the list shown and its sort on the title, the swap and the sort buttons. */
    void updateListControls();

    void refreshEntryText(const std::string &plotId);

    /** Load KotOR's quest items panel with the journal, and wire its list and Back button. */
    void loadQuestItemsPanel();
    /** List the player's quest items, the first selected and described. */
    void openQuestItemsPanel();
    void closeQuestItemsPanel();
    void showQuestItemDescription(int row);
    void onEntered(const std::string &control) override;

    void bindControls() {
        _controls.BTN_EXIT = findControl<gui::Button>("BTN_EXIT");
        _controls.BTN_FILTER_NAME = findControl<gui::Button>("BTN_FILTER_NAME");
        _controls.BTN_FILTER_PLANET = findControl<gui::Button>("BTN_FILTER_PLANET");
        _controls.BTN_FILTER_PRIORITY = findControl<gui::Button>("BTN_FILTER_PRIORITY");
        _controls.BTN_FILTER_TIME = findControl<gui::Button>("BTN_FILTER_TIME");
        _controls.BTN_MESSAGES = findControl<gui::Button>("BTN_MESSAGES");
        _controls.BTN_QUESTITEMS = findControl<gui::Button>("BTN_QUESTITEMS");
        _controls.BTN_SORT = findControl<gui::Button>("BTN_SORT");
        _controls.BTN_SWAPTEXT = findControl<gui::Button>("BTN_SWAPTEXT");
        _controls.LBL_BAR1 = findControl<gui::Label>("LBL_BAR1");
        _controls.LBL_BAR2 = findControl<gui::Label>("LBL_BAR2");
        _controls.LBL_BAR3 = findControl<gui::Label>("LBL_BAR3");
        _controls.LBL_BAR4 = findControl<gui::Label>("LBL_BAR4");
        _controls.LBL_BAR5 = findControl<gui::Label>("LBL_BAR5");
        _controls.LBL_ITEM_DESCRIPTION = findControl<gui::ListBox>("LBL_ITEM_DESCRIPTION");
        _controls.LBL_TITLE = findControl<gui::Label>("LBL_TITLE");
        _controls.LB_ITEMS = findControl<gui::ListBox>("LB_ITEMS");
    }
};

} // namespace game

} // namespace reone
