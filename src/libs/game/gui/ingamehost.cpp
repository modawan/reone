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

#include "reone/game/gui/ingamehost.h"

#include <algorithm>
#include <array>

#include "reone/game/gui/portraitmarks.h"
#include "reone/game/types.h"
#include "reone/graphics/context.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static void tintK2TopNavigationIcon(const std::shared_ptr<ImageButton> &button, const glm::vec3 &baseColor) {
    if (!button) {
        return;
    }
    button->setBorderColor(baseColor);
}

static void configureTopNavigationIcon(const std::shared_ptr<ImageButton> &button) {
    if (!button) {
        return;
    }
    button->setSelectable(false);
    button->setSharpenBorderFillAlpha(true);
}

void InGameMenuHost::preload(IGUI &gui) {
    // Chain the base: without it this GUI - the top navigation icon strip
    // among it - missed the game-wide scaled mode and floated unscaled over
    // the scaled subscreens.
    PresentationGUI::preload(gui);
    if (isTSL()) {
        gui.setResolution(800, 600);
    }
}

void InGameMenuHost::onGUILoaded() {
    bindControls();

    configureTopNavigationIcon(_controls.LBLH_EQU);
    configureTopNavigationIcon(_controls.LBLH_INV);
    configureTopNavigationIcon(_controls.LBLH_CHA);
    configureTopNavigationIcon(_controls.LBLH_ABI);
    configureTopNavigationIcon(_controls.LBLH_MSG);
    configureTopNavigationIcon(_controls.LBLH_JOU);
    configureTopNavigationIcon(_controls.LBLH_MAP);
    configureTopNavigationIcon(_controls.LBLH_OPT);

    if (isTSL()) {
        tintK2TopNavigationIcon(_controls.LBLH_EQU, _baseColor);
        tintK2TopNavigationIcon(_controls.LBLH_INV, _baseColor);
        tintK2TopNavigationIcon(_controls.LBLH_CHA, _baseColor);
        tintK2TopNavigationIcon(_controls.LBLH_ABI, _baseColor);
        tintK2TopNavigationIcon(_controls.LBLH_MSG, _baseColor);
        tintK2TopNavigationIcon(_controls.LBLH_JOU, _baseColor);
        tintK2TopNavigationIcon(_controls.LBLH_MAP, _baseColor);
        tintK2TopNavigationIcon(_controls.LBLH_OPT, _baseColor);
        // The main portrait's level-up mark pulses its fill.
        _controls.LBL_LEVELUP1->setBorderPulsing(false, true);
        refreshK2Footer(currentFooter());
        // A small footer portrait hands control to its party member.
        if (_changeCharacter) {
            _controls.BTN_CHANGE2->setOnClick([this]() { changeCharacter(1); });
            _controls.BTN_CHANGE3->setOnClick([this]() { changeCharacter(2); });
        }
    }

    // _controls.BTN_EQU->setVisible(false);
    // _controls.BTN_INV->setVisible(false);
    // _controls.BTN_CHAR->setVisible(false);
    // _controls.BTN_ABI->setVisible(false);
    // _controls.BTN_MSG->setVisible(false);
    // _controls.BTN_JOU->setVisible(false);
    // _controls.BTN_MAP->setVisible(false);
    // _controls.BTN_OPT->setVisible(false);

    _controls.BTN_EQU->setOnClick([this]() {
        navigate(InGameMenuTab::Equipment);
    });
    _controls.BTN_INV->setOnClick([this]() {
        navigate(InGameMenuTab::Inventory);
    });
    _controls.BTN_CHAR->setOnClick([this]() {
        navigate(InGameMenuTab::Character);
    });
    _controls.BTN_ABI->setOnClick([this]() {
        navigate(InGameMenuTab::Abilities);
    });
    _controls.BTN_MSG->setOnClick([this]() {
        if (isTSL()) {
            navigate(InGameMenuTab::Party);
        } else {
            navigate(InGameMenuTab::Messages);
        }
    });
    _controls.BTN_JOU->setOnClick([this]() {
        navigate(InGameMenuTab::Journal);
    });
    _controls.BTN_MAP->setOnClick([this]() {
        navigate(InGameMenuTab::Map);
    });
    _controls.BTN_OPT->setOnClick([this]() {
        navigate(InGameMenuTab::Options);
    });
    // The page buttons never take the keyboard as the pointer comes onto
    // them; the shown page's holds it.
    if (isTSL()) {
        followKeyboard(*_gui, {"BTN_CHANGE2", "BTN_CHANGE3", "BTN_EQU", "BTN_INV", "BTN_CHAR", "BTN_MAP", "BTN_ABI",
                               "BTN_JOU", "BTN_OPT", "BTN_MSG"});
    } else {
        followKeyboard(*_gui, {"BTN_EQU", "BTN_INV", "BTN_CHAR", "BTN_MAP", "BTN_ABI", "BTN_JOU", "BTN_OPT", "BTN_MSG"});
    }

    updateTabButtons();
}

bool InGameMenuHost::handle(const input::Event &event) {
    auto tabGui = getActiveTabGUI();
    const bool key = event.type == input::EventType::KeyDown || event.type == input::EventType::KeyUp;
    if (key && !(tabGui && tabGui->coversInGameMenu())) {
        const bool taken = tabGui && tabGui->handle(event);
        // Return and Enter would click the bar's button for the page shown.
        const bool enter = event.key.code == input::KeyCode::Return || event.key.code == input::KeyCode::KeypadEnter;
        if (enter) {
            return taken;
        }
        return _gui->handle(event) || taken;
    }
    if (tabGui && tabGui->handle(event)) {
        return true;
    }
    return _gui->handle(event);
}

void InGameMenuHost::hoverOnOpening(glm::ivec2 pointer) {
    PresentationGUI::hoverOnOpening(pointer);
    if (auto tabGui = getActiveTabGUI()) {
        tabGui->hoverOnOpening(pointer);
    }
}

void InGameMenuHost::update(float dt) {
    PresentationGUI::update(dt);

    // The footer is read once a frame, for both its views.
    const InGameMenuFooter footer = currentFooter();
    refreshK2Footer(footer);
    pulseNewIndicators(footer);

    auto tabGui = getActiveTabGUI();
    if (tabGui) {
        tabGui->update(dt);
    }
}

bool InGameMenuHost::coversScreen() const {
    auto tabGui = getActiveTabGUI();
    return (tabGui && tabGui->coversScreen()) || PresentationGUI::coversScreen();
}

void InGameMenuHost::render() {
    auto tabGui = getActiveTabGUI();
    if (tabGui) {
        tabGui->render();
        if (tabGui->coversInGameMenu()) {
            return;
        }
    }
    PresentationGUI::render();
}

// The stacks are drawn as the HUD draws the leader's, in the main portrait.
void InGameMenuHost::renderEffectStacks(IContext &context) {
    if (!isTSL() || !_gui) {
        return;
    }
    if (auto tabGui = getActiveTabGUI(); tabGui && tabGui->coversInGameMenu()) {
        return;
    }
    const auto &portrait = _controls.LBL_CHAR1->extent();
    const glm::ivec2 screenSize {_graphicsOptions.width, _graphicsOptions.height};
    const glm::ivec2 &controlOffset = _gui->controlOffset();
    const float scalar = _gui->scale();
    _gui->withRenderPass([&](scene::IRenderPass &pass) {
        renderEffectStack(*_controls.LBL_CMBTEFCTINC1, portrait, _beneficialEffects, true, true, scalar, screenSize,
                          controlOffset, pass, context);
        renderEffectStack(*_controls.LBL_CMBTEFCTRED1, portrait, _harmfulEffects, true, false, scalar, screenSize,
                          controlOffset, pass, context);
    });
}

void InGameMenuHost::clearSelection() {
    PresentationGUI::clearSelection();
    if (auto tabGui = getActiveTabGUI()) {
        tabGui->clearSelection();
    }
}

void InGameMenuHost::changeTab(InGameMenuTab tab) {
    if (tab != InGameMenuTab::None && !available(tab))
        return;
    auto gui = getActiveTabGUI();
    if (gui) {
        gui->clearSelection();
    }
    _tab = tab;
    if (!_gui)
        return;
    updateTabButtons();
    refreshK2Footer(currentFooter());
}

void InGameMenuHost::pulseNewIndicators(const InGameMenuFooter &footer) {
    if (_controls.LBLH_INV) {
        _controls.LBLH_INV->setBorderPulsing(false, footer.newItems);
    }
    if (_controls.LBLH_JOU) {
        _controls.LBLH_JOU->setBorderPulsing(false, footer.newJournalEntries);
    }
}

InGameMenuFooter InGameMenuHost::currentFooter() const {
    return _footer ? _footer() : InGameMenuFooter {};
}

void InGameMenuHost::refreshK2Footer(const InGameMenuFooter &footer) {
    if (!isTSL()) {
        return;
    }

    auto hide = [](const auto &control) {
        if (control) {
            control->setVisible(false);
        }
    };

    hide(_controls.LBL_LEFT_ARROW);
    hide(_controls.LBL_RIGHT_ARROW);
    hide(_controls.LBL_CMBTEFCTINC1);
    hide(_controls.LBL_CMBTEFCTINC2);
    hide(_controls.LBL_CMBTEFCTINC3);
    hide(_controls.LBL_CMBTEFCTRED1);
    hide(_controls.LBL_CMBTEFCTRED2);
    hide(_controls.LBL_CMBTEFCTRED3);
    hide(_controls.LBL_DEBILATATED1);
    hide(_controls.LBL_DEBILATATED2);
    hide(_controls.LBL_DEBILATATED3);
    hide(_controls.LBL_DISABLED1);
    hide(_controls.LBL_DISABLED2);
    hide(_controls.LBL_DISABLED3);
    hide(_controls.LBL_DISABLE1);
    hide(_controls.LBL_DISABLE2);
    hide(_controls.LBL_DISABLE3);

    // A portrait button shows for each member after the leader, on every tab.
    std::array<std::shared_ptr<Button>, 2> changeButtons {_controls.BTN_CHANGE2, _controls.BTN_CHANGE3};
    for (int i = 0; i < 2; ++i) {
        changeButtons[i]->setVisible(footer.members[i + 1].present);
    }
    std::array<std::shared_ptr<Label>, 3> backLabels {
        _controls.LBL_BACK1,
        _controls.LBL_BACK2,
        _controls.LBL_BACK3};
    std::array<std::shared_ptr<Label>, 3> portraitLabels {
        _controls.LBL_CHAR1,
        _controls.LBL_CHAR2,
        _controls.LBL_CHAR3};
    std::array<std::shared_ptr<Label>, 3> levelUpLabels {
        _controls.LBL_LEVELUP1,
        _controls.LBL_LEVELUP2,
        _controls.LBL_LEVELUP3};

    for (int i = 0; i < 3; ++i) {
        const auto &member = footer.members[i];
        if (!member.present) {
            hide(backLabels[i]);
            hide(portraitLabels[i]);
            hide(levelUpLabels[i]);
            continue;
        }

        backLabels[i]->setVisible(true);
        portraitLabels[i]->setVisible(true);
        portraitLabels[i]->setBorderFill(member.portrait);
        levelUpLabels[i]->setVisible(member.levelUp);
    }

    _beneficialEffects = footer.beneficialEffects;
    _harmfulEffects = footer.harmfulEffects;
    if (!footer.subjectPresent) {
        hide(_controls.LBL_CHARNAME);
        hide(_controls.LBL_TOP_CLASS1);
        hide(_controls.LBL_TOP_CLASS1LEVEL);
        hide(_controls.LBL_TOP_CLASS2);
        hide(_controls.LBL_TOP_CLASS2LEVEL);
        hide(_controls.PB_VIT1);
        hide(_controls.PB_FORCE1);
        return;
    }

    _controls.LBL_CHARNAME->setVisible(true);
    _controls.LBL_CHARNAME->setTextMessage(footer.name);

    _controls.LBL_TOP_CLASS1->setVisible(true);
    _controls.LBL_TOP_CLASS1->setTextMessage(footer.classes[0]);
    _controls.LBL_TOP_CLASS1LEVEL->setVisible(true);
    _controls.LBL_TOP_CLASS1LEVEL->setTextMessage(footer.levels[0]);
    _controls.LBL_TOP_CLASS2->setVisible(true);
    _controls.LBL_TOP_CLASS2->setTextMessage(footer.classes[1]);
    _controls.LBL_TOP_CLASS2LEVEL->setVisible(true);
    _controls.LBL_TOP_CLASS2LEVEL->setTextMessage(footer.levels[1]);

    _controls.PB_VIT1->setVisible(true);
    _controls.PB_VIT1->setMaxValue(footer.maxHitPoints);
    _controls.PB_VIT1->setCurValue(footer.hitPoints);
    showVitalityPoisoned(*_controls.PB_VIT1, footer.subjectPoisoned);

    _controls.PB_FORCE1->setVisible(true);
    showForcePoints(*_controls.PB_FORCE1, footer.forcePoints, footer.maxForcePoints);

    _controls.LBL_DEBILATATED1->setVisible(footer.subjectDebilitated);
}

std::vector<std::pair<InGameMenuTab, std::shared_ptr<Button>>> InGameMenuHost::tabButtons() const {
    return {{InGameMenuTab::Equipment, _controls.BTN_EQU}, {InGameMenuTab::Inventory, _controls.BTN_INV}, {InGameMenuTab::Character, _controls.BTN_CHAR}, {InGameMenuTab::Abilities, _controls.BTN_ABI}, {isTSL() ? InGameMenuTab::Party : InGameMenuTab::Messages, _controls.BTN_MSG}, {InGameMenuTab::Journal, _controls.BTN_JOU}, {InGameMenuTab::Map, _controls.BTN_MAP}, {InGameMenuTab::Options, _controls.BTN_OPT}};
}

void InGameMenuHost::selectTabButton(bool sound) {
    for (const auto &[tab, button] : tabButtons()) {
        if (tab != _tab || !button) {
            continue;
        }
        const auto holder = _gui->activeControl();
        const bool moved = !holder || &holder->get() != button.get();
        _gui->selectActiveControl(*button);
        if (sound && moved) {
            playEnterSound();
        }
        return;
    }
}

void InGameMenuHost::updateTabButtons() {
    if (!_gui)
        return;
    for (const auto &[tab, button] : tabButtons()) {
        if (button)
            button->setDisabled(!available(tab));
    }
    _controls.LBLH_EQU->setSelected(_tab == InGameMenuTab::Equipment);
    _controls.LBLH_INV->setSelected(_tab == InGameMenuTab::Inventory);
    _controls.LBLH_CHA->setSelected(_tab == InGameMenuTab::Character);
    _controls.LBLH_ABI->setSelected(_tab == InGameMenuTab::Abilities);
    _controls.LBLH_MSG->setSelected(_tab == (isTSL() ? InGameMenuTab::Party : InGameMenuTab::Messages));
    _controls.LBLH_JOU->setSelected(_tab == InGameMenuTab::Journal || (isTSL() && _tab == InGameMenuTab::Messages));
    _controls.LBLH_MAP->setSelected(_tab == InGameMenuTab::Map);
    _controls.LBLH_OPT->setSelected(_tab == InGameMenuTab::Options);
}

std::shared_ptr<Button> InGameMenuHost::getBtnChange2() {
    return isTSL() ? findControl<Button>("BTN_CHANGE2") : nullptr;
}

std::shared_ptr<Button> InGameMenuHost::getBtnChange3() {
    return isTSL() ? findControl<Button>("BTN_CHANGE3") : nullptr;
}

bool InGameMenuHost::available(InGameMenuTab tab) const {
    auto entry = _screens.find(tab);
    return entry != _screens.end() && entry->second.enabled && entry->second.screen;
}

// A page shows its character again only when control passed: an open item
// list stays open after a click that changes no one.
void InGameMenuHost::changeCharacter(int place) {
    if (!_changeCharacter(place)) {
        return;
    }
    if (auto page = getActiveTabGUI()) {
        page->refreshCharacter();
    }
}

PresentationGUI *InGameMenuHost::getActiveTabGUI() const {
    return available(_tab) ? _screens.at(_tab).screen.get() : nullptr;
}

void InGameMenuHost::registerScreen(InGameMenuTab tab, std::shared_ptr<PresentationGUI> screen) {
    if (tab == _tab)
        changeTab(InGameMenuTab::None);
    _screens[tab].screen = std::move(screen);
    updateTabButtons();
}

void InGameMenuHost::setEnabled(InGameMenuTab tab, bool enabled) {
    if (!enabled && tab == _tab)
        changeTab(InGameMenuTab::None);
    _screens[tab].enabled = enabled;
    updateTabButtons();
}

void InGameMenuHost::navigate(InGameMenuTab tab) {
    if (!available(tab))
        return;
    if (_navigate)
        _navigate(tab);
    else
        changeTab(tab);
}

} // namespace game
} // namespace reone
