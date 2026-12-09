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

#include "../presentationgui.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/imagebutton.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/progressbar.h"
#include <array>

namespace reone::graphics {

class IContext;

}

namespace reone::game {

struct InGameMenuFooter {
    struct Member {
        bool present {false};
        /** The member's portrait, by name; empty for none. */
        std::string portrait;
        bool levelUp {false};
    };
    std::array<Member, 3> members;
    bool subjectPresent {false};
    bool subjectDebilitated {false};
    /** The beneficial and harmful effects the main portrait stacks; none while it shows a mark. */
    int beneficialEffects {0};
    int harmfulEffects {0};
    /** Whether a poison effect holds the subject, which turns its vitality bar green. */
    bool subjectPoisoned {false};
    std::string name;
    std::array<std::string, 2> classes;
    std::array<std::string, 2> levels;
    /** The subject's hit points and maximum hit points, which the vitality bar shows. */
    int hitPoints {0};
    int maxHitPoints {0};
    /** The subject's force points and maximum force points, which the force bar shows. */
    int forcePoints {0};
    int maxForcePoints {0};
    /** Whether the portrait buttons may change character now. */
    bool canChangeCharacter {true};
    /** Whether the party's items hold one not yet seen, which pulses the inventory's plate. */
    bool newItems {false};
    /** Whether the journal has a quest not yet read, which pulses the journal's plate. */
    bool newJournalEntries {false};
};

/** Common menu chrome and routing. The owner supplies availability and policy. */
class InGameMenuHost : public PresentationGUI {
public:
    InGameMenuHost(resource::GameID gameId, const graphics::GraphicsOptions &options,
                   PresentationServices services,
                   std::function<void(InGameMenuTab)> navigate,
                   std::function<InGameMenuFooter()> footer = {},
                   std::function<bool(int)> changeCharacter = {}) :
        PresentationGUI(gameId, options, services), _navigate(std::move(navigate)), _footer(std::move(footer)), _changeCharacter(std::move(changeCharacter)) {
        _resRef = guiResRef("top");
    }

    /**
     * A key goes to the page shown and then to the page bar, whose keyboard
     * holder takes it too, unless a modal panel of the page is up; Return and
     * Enter go to the page alone, as the bar's buttons take no keyboard of
     * their own. Any other event goes to the page, and to the bar when the
     * page does not take it.
     */
    bool handle(const input::Event &event) override;
    /** The menu and the page shown hover what is under the pointer. */
    void hoverOnOpening(glm::ivec2 pointer) override;
    void update(float dt) override;
    void render() override;
    /** The page shown or the menu's own frame covers the screen. */
    bool coversScreen() const override;
    /**
     * Draws TSL's effect stacks over the main portrait, above the bar, unless
     * the page covers the bar.
     */
    void renderEffectStacks(graphics::IContext &context);
    /** Leaving the menu also leaves its active tab. */
    void clearSelection() override;

    void registerScreen(InGameMenuTab tab, std::shared_ptr<PresentationGUI> screen);
    void setEnabled(InGameMenuTab tab, bool enabled);
    bool available(InGameMenuTab tab) const;
    void changeTab(InGameMenuTab tab);
    InGameMenuTab activeTab() const { return _tab; }
    /** Whether a modal panel of the page shown is over the menu. */
    bool isPageCovered() const;
    /**
     * The page bar's keyboard moves to the button of the page shown, which is
     * selected; nothing changes for a page without a button of its own. The
     * button sounds as it is entered when \p sound and the keyboard moved.
     */
    void selectTabButton(bool sound);

private:
    /** A footer portrait at \p place (1 or 2) was clicked: control may change, and when it does the page shown shows its character again. */
    void changeCharacter(int place);

    struct Controls {
        std::shared_ptr<gui::Button> BTN_ABI;
        std::shared_ptr<gui::Button> BTN_CHANGE2;
        std::shared_ptr<gui::Button> BTN_CHANGE3;
        std::shared_ptr<gui::Button> BTN_CHAR;
        std::shared_ptr<gui::Button> BTN_EQU;
        std::shared_ptr<gui::Button> BTN_INV;
        std::shared_ptr<gui::Button> BTN_JOU;
        std::shared_ptr<gui::Button> BTN_MAP;
        std::shared_ptr<gui::Button> BTN_MSG;
        std::shared_ptr<gui::Button> BTN_OPT;
        std::shared_ptr<gui::ImageButton> LBLH_ABI;
        std::shared_ptr<gui::ImageButton> LBLH_CHA;
        std::shared_ptr<gui::ImageButton> LBLH_EQU;
        std::shared_ptr<gui::ImageButton> LBLH_INV;
        std::shared_ptr<gui::ImageButton> LBLH_JOU;
        std::shared_ptr<gui::ImageButton> LBLH_MAP;
        std::shared_ptr<gui::ImageButton> LBLH_MSG;
        std::shared_ptr<gui::ImageButton> LBLH_OPT;
        std::shared_ptr<gui::Label> LBL_BACK1;
        std::shared_ptr<gui::Label> LBL_BACK2;
        std::shared_ptr<gui::Label> LBL_BACK3;
        std::shared_ptr<gui::Label> LBL_CHAR1;
        std::shared_ptr<gui::Label> LBL_CHAR2;
        std::shared_ptr<gui::Label> LBL_CHAR3;
        std::shared_ptr<gui::Label> LBL_CHARNAME;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTINC1;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTINC2;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTINC3;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTRED1;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTRED2;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTRED3;
        std::shared_ptr<gui::Label> LBL_DEBILATATED1;
        std::shared_ptr<gui::Label> LBL_DEBILATATED2;
        std::shared_ptr<gui::Label> LBL_DEBILATATED3;
        std::shared_ptr<gui::Label> LBL_DISABLED1;
        std::shared_ptr<gui::Label> LBL_DISABLED2;
        std::shared_ptr<gui::Label> LBL_DISABLED3;
        std::shared_ptr<gui::Label> LBL_DISABLE1;
        std::shared_ptr<gui::Label> LBL_DISABLE2;
        std::shared_ptr<gui::Label> LBL_DISABLE3;
        std::shared_ptr<gui::Label> LBL_LEVELUP1;
        std::shared_ptr<gui::Label> LBL_LEVELUP2;
        std::shared_ptr<gui::Label> LBL_LEVELUP3;
        std::shared_ptr<gui::Label> LBL_LEFT_ARROW;
        std::shared_ptr<gui::Label> LBL_RIGHT_ARROW;
        std::shared_ptr<gui::Label> LBL_TOP_CLASS1;
        std::shared_ptr<gui::Label> LBL_TOP_CLASS1LEVEL;
        std::shared_ptr<gui::Label> LBL_TOP_CLASS2;
        std::shared_ptr<gui::Label> LBL_TOP_CLASS2LEVEL;
        std::shared_ptr<gui::ProgressBar> PB_FORCE1;
        std::shared_ptr<gui::ProgressBar> PB_VIT1;
    };

    Controls _controls;

    struct Registration {
        std::shared_ptr<PresentationGUI> screen;
        bool enabled {true};
    };
    std::unordered_map<InGameMenuTab, Registration> _screens;
    InGameMenuTab _tab {InGameMenuTab::None};
    std::function<void(InGameMenuTab)> _navigate;
    std::function<InGameMenuFooter()> _footer;
    /** TSL's footer portrait buttons: control goes to the member at the given party place; whether another member now leads. */
    std::function<bool(int)> _changeCharacter;
    /** The main portrait's effect stacks as the footer last showed them. */
    int _beneficialEffects {0};
    int _harmfulEffects {0};

    void preload(gui::IGUI &gui) override;
    void onGUILoaded() override;
    void bindControls() {
        _controls.BTN_ABI = findControl<gui::Button>("BTN_ABI");
        _controls.BTN_CHANGE2 = findControl<gui::Button>("BTN_CHANGE2");
        _controls.BTN_CHANGE3 = findControl<gui::Button>("BTN_CHANGE3");
        _controls.BTN_CHAR = findControl<gui::Button>("BTN_CHAR");
        _controls.BTN_EQU = findControl<gui::Button>("BTN_EQU");
        _controls.BTN_INV = findControl<gui::Button>("BTN_INV");
        _controls.BTN_JOU = findControl<gui::Button>("BTN_JOU");
        _controls.BTN_MAP = findControl<gui::Button>("BTN_MAP");
        _controls.BTN_MSG = findControl<gui::Button>("BTN_MSG");
        _controls.BTN_OPT = findControl<gui::Button>("BTN_OPT");
        _controls.LBLH_ABI = findControl<gui::ImageButton>("LBLH_ABI");
        _controls.LBLH_CHA = findControl<gui::ImageButton>("LBLH_CHA");
        _controls.LBLH_EQU = findControl<gui::ImageButton>("LBLH_EQU");
        _controls.LBLH_INV = findControl<gui::ImageButton>("LBLH_INV");
        _controls.LBLH_JOU = findControl<gui::ImageButton>("LBLH_JOU");
        _controls.LBLH_MAP = findControl<gui::ImageButton>("LBLH_MAP");
        _controls.LBLH_MSG = findControl<gui::ImageButton>("LBLH_MSG");
        _controls.LBLH_OPT = findControl<gui::ImageButton>("LBLH_OPT");
        _controls.LBL_BACK1 = findControl<gui::Label>("LBL_BACK1");
        _controls.LBL_BACK2 = findControl<gui::Label>("LBL_BACK2");
        _controls.LBL_BACK3 = findControl<gui::Label>("LBL_BACK3");
        _controls.LBL_CHAR1 = findControl<gui::Label>("LBL_CHAR1");
        _controls.LBL_CHAR2 = findControl<gui::Label>("LBL_CHAR2");
        _controls.LBL_CHAR3 = findControl<gui::Label>("LBL_CHAR3");
        _controls.LBL_CHARNAME = findControl<gui::Label>("LBL_CHARNAME");
        _controls.LBL_CMBTEFCTINC1 = findControl<gui::Label>("LBL_CMBTEFCTINC1");
        _controls.LBL_CMBTEFCTINC2 = findControl<gui::Label>("LBL_CMBTEFCTINC2");
        _controls.LBL_CMBTEFCTINC3 = findControl<gui::Label>("LBL_CMBTEFCTINC3");
        _controls.LBL_CMBTEFCTRED1 = findControl<gui::Label>("LBL_CMBTEFCTRED1");
        _controls.LBL_CMBTEFCTRED2 = findControl<gui::Label>("LBL_CMBTEFCTRED2");
        _controls.LBL_CMBTEFCTRED3 = findControl<gui::Label>("LBL_CMBTEFCTRED3");
        _controls.LBL_DEBILATATED1 = findControl<gui::Label>("LBL_DEBILATATED1");
        _controls.LBL_DEBILATATED2 = findControl<gui::Label>("LBL_DEBILATATED2");
        _controls.LBL_DEBILATATED3 = findControl<gui::Label>("LBL_DEBILATATED3");
        _controls.LBL_DISABLED1 = findControl<gui::Label>("LBL_DISABLED1");
        _controls.LBL_DISABLED2 = findControl<gui::Label>("LBL_DISABLED2");
        _controls.LBL_DISABLED3 = findControl<gui::Label>("LBL_DISABLED3");
        _controls.LBL_DISABLE1 = findControl<gui::Label>("LBL_DISABLE1");
        _controls.LBL_DISABLE2 = findControl<gui::Label>("LBL_DISABLE2");
        _controls.LBL_DISABLE3 = findControl<gui::Label>("LBL_DISABLE3");
        _controls.LBL_LEVELUP1 = findControl<gui::Label>("LBL_LEVELUP1");
        _controls.LBL_LEVELUP2 = findControl<gui::Label>("LBL_LEVELUP2");
        _controls.LBL_LEVELUP3 = findControl<gui::Label>("LBL_LEVELUP3");
        _controls.LBL_LEFT_ARROW = findControl<gui::Label>("LBL_LEFT_ARROW");
        _controls.LBL_RIGHT_ARROW = findControl<gui::Label>("LBL_RIGHT_ARROW");
        _controls.LBL_TOP_CLASS1 = findControl<gui::Label>("LBL_TOP_CLASS1");
        _controls.LBL_TOP_CLASS1LEVEL = findControl<gui::Label>("LBL_TOP_CLASS1LEVEL");
        _controls.LBL_TOP_CLASS2 = findControl<gui::Label>("LBL_TOP_CLASS2");
        _controls.LBL_TOP_CLASS2LEVEL = findControl<gui::Label>("LBL_TOP_CLASS2LEVEL");
        _controls.PB_FORCE1 = findControl<gui::ProgressBar>("PB_FORCE1");
        _controls.PB_VIT1 = findControl<gui::ProgressBar>("PB_VIT1");
    }

    void navigate(InGameMenuTab tab);
    /** The bar's page buttons, each with the page it opens. */
    std::vector<std::pair<InGameMenuTab, std::shared_ptr<gui::Button>>> tabButtons() const;
    void updateTabButtons();
    /** The footer the owner supplies; an empty one without an owner's. */
    InGameMenuFooter currentFooter() const;
    void refreshK2Footer(const InGameMenuFooter &footer);
    /** The inventory's and the journal's plates pulse their fill while there is something new. */
    void pulseNewIndicators(const InGameMenuFooter &footer);
    PresentationGUI *getActiveTabGUI() const;
};

} // namespace reone::game
