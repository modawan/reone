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

#include "reone/gui/control/label.h"
#include "reone/gui/control/progressbar.h"
#include "reone/gui/control/togglebutton.h"

#include "../gui.h"
#include "ingamehost.h"
#include "partyselect.h"

#include "ingame/abilities.h"
#include "ingame/character.h"
#include "ingame/equip.h"
#include "ingame/inventory.h"
#include "ingame/journal.h"
#include "ingame/map.h"
#include "ingame/messages.h"
#include "ingame/options.h"

namespace reone {

namespace game {

class Creature;

class InGameMenu : public GameGUI {
public:
    InGameMenu(Game &game, ServicesView &services) :
        GameGUI(game, services) {
        _resRef = guiResRef("top");
    }

    void init() override;
    void clearSelection() override;
    /** Gives the page buttons, and KotOR's character change buttons, their tooltips, naming their keys as bound now. */
    void loadTooltips();

    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void render() override;
    bool coversScreen() const override;
    /** The menu and the page shown hover what is under the pointer. */
    void hoverOnOpening(glm::ivec2 pointer) override;

    /** The page shown; TSL's messages show as the journal's page. */
    InGameMenuTab activeTab() const;
    /** Whether a modal panel of the page shown is over the menu. */
    bool isPageCovered() const;

    /** Whether the menu has a page for \p tab: KotOR has no party selection. */
    bool offers(InGameMenuTab tab) const;
    /** Opens the page of \p tab, one the menu offers. */
    void open(InGameMenuTab tab);
    /** Opens the equipment page with its item list open. */
    void openEquipmentItems();
    /**
     * The menu leaves its tab for \p next (None when the menu closes): the
     * equipment screen ends its session, and what the inventory and the
     * journal showed as new and the player looked at is no longer new. A page
     * opened again is not left: in TSL the journal stays as its messages
     * open.
     */
    void leaveTab(InGameMenuTab next);
    /** The roster index of the companion the equipment screen browses; -1 for the player or when it browses none. */
    int inventoryCharacter() const;
    /** The character the equipment screen shows: the browsed roster member, or else the leader. */
    std::shared_ptr<Creature> equipmentCharacter() const;

    /**
     * Moves the shown menu to the page of \p tab, as its page button does:
     * the page shown already changes nothing (TSL's messages show as the
     * journal's page); another page opens, the page
     * bar's keyboard enters its button with the sound of entering it, the
     * page hovers what is under the pointer and the page-change script runs.
     */
    void navigate(InGameMenuTab tab);

private:
    /** End the equipment screen's session and forget the character it browsed. */
    void closeEquipment();
    /** Leave the tab shown for equipment, and open the equipment screen's session. */
    void beginEquipmentSession();

    void openEquipment();
    void openInventory();
    void openCharacter();
    void openAbilities();
    void openPartySelection();
    void openMessages();
    void openJournal();
    void openMap();
    void openOptions();

    std::unique_ptr<InGameMenuHost> _host;
    /** The equipment screen's session is open. */
    bool _equipmentOpen {false};
    std::shared_ptr<CharacterMenu> _character;
    std::shared_ptr<Equipment> _equip;
    std::shared_ptr<InventoryMenu> _inventory;
    std::shared_ptr<AbilitiesMenu> _abilities;
    std::shared_ptr<PartySelection> _partySelect;
    std::shared_ptr<MessagesMenu> _messages;
    std::shared_ptr<JournalMenu> _journal;
    std::shared_ptr<MapMenu> _map;
    std::shared_ptr<OptionsMenu> _options;

    InGameMenuFooter footer() const;
    /** The page \p tab shows: TSL's messages show as the journal's page. */
    InGameMenuTab pageOf(InGameMenuTab tab) const;
    /**
     * TSL's footer portrait buttons: control goes to the member at party
     * place \p place; the party selection tab refuses.
     * @return whether another member now leads
     */
    bool changeCharacterFromFooter(int place);

    void loadCharacter();
    void loadEquipment();
    void loadInventory();
    void loadAbilities();
    void loadPartySelection();
    void loadMessages();
    void loadJournal();
    void loadMap();
    void loadOptions();
};

/**
 * The sub-screen id scripts are answered for an in-game menu tab, one more
 * than its place in the menu: equipment 1, inventory 2, character 3,
 * abilities 4, messages 5, journal 6, map 7, options 8. Map, options and
 * messages differ from their SUBSCREEN_ID_* constants in nwscript.nss. None
 * and the party selection have no sub-screen id and give 0.
 */
int subScreenId(InGameMenuTab tab);

} // namespace game

} // namespace reone
