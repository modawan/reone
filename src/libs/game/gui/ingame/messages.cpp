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

#include "reone/game/gui/ingame/messages.h"

#include "reone/game/combattables.h"
#include "reone/game/game.h"
#include "reone/game/messagelog.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/gui/control/button.h"
#include "reone/resource/strings.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kStrRefMessages = 1563;
static constexpr int kStrRefDialog = 371;
static constexpr int kStrRefFeedback = 42167;
static constexpr int kStrRefShowFeedback = 42142;
static constexpr int kStrRefShowDialog = 42143;

// In TSL a feedback or combat line, or a conversation line's speaker name,
// holding a token or a note is parsed again when the list shows it, and loses
// its trailing spaces. K1 lists every line as it was logged.
static std::string getTslMessageLine(const Game &game, std::string text) {
    if (text.find_first_of("<{") == std::string::npos) {
        return text;
    }
    text = game.substituteLogTokens(std::move(text));
    text.erase(text.find_last_not_of(' ') + 1);
    return text;
}

// The newest line is selected, which scrolls it into view.
static void selectNewest(ListBox &list) {
    list.setSelectedItemIndex(list.getItemCount() - 1);
}

bool MessagesMenu::handle(const input::Event &event) {
    if (_game.isTSL() && event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape &&
        !event.key.repeat) {
        leave();
        return true;
    }
    return GameGUI::handle(event);
}

// TSL's messages go back to the journal they opened within; KotOR's close
// the menu.
void MessagesMenu::leave() {
    if (_game.isTSL()) {
        _game.openInGameMenu(InGameMenuTab::Journal);
    } else {
        _game.openInGame();
    }
}

void MessagesMenu::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();

    _controls.BTN_EXIT->setOnClick([this]() {
        leave();
    });
    // The log shown holds the keyboard; the buttons never take it.
    if (_game.isTSL()) {
        followKeyboard(*_gui, {"BTN_EXIT", "BTN_DIALOG", "BTN_FEEDBACK", "BTN_COMBAT", "BTN_EFFECTS"});
    } else {
        followKeyboard(*_gui, {"BTN_SHOW", "BTN_EXIT"});
    }
    if (!_game.isTSL()) {
        _controls.BTN_SHOW->setOnClick([this]() {
            toggleMessages();
        });
        setUpList(*_controls.LB_MESSAGES, true);
        setUpList(*_controls.LB_DIALOG, true);
        // The dialog log draws the rows its edges cut; the feedback log only
        // whole rows.
        _controls.LB_DIALOG->setPartRowsDrawn(true);
        return;
    }

    useK2ShellTitle(_controls.LBL_MESSAGES);

    _controls.BTN_DIALOG->setOnClick([this]() {
        setFilter(MessageLog::ShownList::Dialog);
    });
    _controls.BTN_FEEDBACK->setOnClick([this]() {
        setFilter(MessageLog::ShownList::Feedback);
    });
    _controls.BTN_COMBAT->setOnClick([this]() {
        setFilter(MessageLog::ShownList::Combat);
    });
    _controls.BTN_EFFECTS->setOnClick([this]() {
        setFilter(MessageLog::ShownList::Effects);
    });

    for (const auto &list : {_controls.LB_MESSAGES, _controls.LB_COMBAT, _controls.LB_DIALOG}) {
        setUpList(*list, true);
        list->setPartRowsDrawn(true);
    }
    for (const auto &list : {_controls.LB_EFFECTS_GOOD, _controls.LB_EFFECTS_BAD}) {
        setUpList(*list, false);
        list->setPartRowsDrawn(true);
    }
}

// A log's selection moves on a click or an arrow key, an effects list's under
// the pointer. KotOR hilights the selected row with a pulsing yellow frame,
// its text keeping its colour; TSL's frame has no art, and the row's text
// takes the hilight colour.
void MessagesMenu::setUpList(ListBox &list, bool log) {
    list.setProtoMatchContent(true);
    list.setProtoMatchContentFramed(true);
    list.setIconSquares(false);
    if (log) {
        list.setSelectionMode(ListBox::SelectionMode::OnClick);
    }
    list.setBottomAnchoring(true);
    list.protoItem().setHilightColor(_game.isTSL() ? kTSLColorNewHighlight : kK1ColorYellow);
    if (log) {
        list.protoItem().setHilightPulsing(true, false);
    }
    list.setSelectedTextKept(!_game.isTSL());
}

// A double click or Return on a list does nothing, and sounds nothing.
void MessagesMenu::onClick(const std::string &control) {
    for (const auto &list : {_controls.LB_MESSAGES, _controls.LB_DIALOG, _controls.LB_COMBAT,
                             _controls.LB_EFFECTS_GOOD, _controls.LB_EFFECTS_BAD}) {
        if (list && control == list->tag()) {
            return;
        }
    }
    GameGUI::onClick(control);
}

void MessagesMenu::refresh() {
    _controls.LB_DIALOG->clearItems();
    _controls.LB_MESSAGES->clearItems();
    if (_game.isTSL()) {
        _controls.LB_COMBAT->clearItems();
    }

    // A conversation line shows as "speaker: text", or the text alone. The
    // text is shown as it was logged; in TSL the speaker's name is the part
    // parsed as a message line.
    for (const MessageLog::DialogEntry &entry : _game.messageLog().dialogEntries()) {
        gui::ListBox::Item item;
        const std::string speaker = _game.isTSL() ? getTslMessageLine(_game, entry.speaker) : entry.speaker;
        item.text = speaker.empty() ? entry.text : speaker + ": " + entry.text;
        _controls.LB_DIALOG->addItem(std::move(item));
    }
    selectNewest(*_controls.LB_DIALOG);

    // Every line is listed, whatever its type.
    for (const MessageLog::Entry &entry : _game.messageLog().entries()) {
        gui::ListBox::Item item;
        // Lines are resolved when they are written; K1 lists them as written.
        item.text = _game.isTSL() ? getTslMessageLine(_game, entry.text) : entry.text;
        item.textColor = entry.style == MessageLog::Style::Combat
                             ? kTSLColorRed
                             : (_game.isTSL() ? kTSLColorNewText : kK1ColorBlue);
        // The list follows the line's buffer; the colour follows its highlight flag.
        if (_game.isTSL() && entry.buffer == MessageLog::Buffer::Combat) {
            _controls.LB_COMBAT->addItem(std::move(item));
        } else {
            _controls.LB_MESSAGES->addItem(std::move(item));
        }
    }
    selectNewest(*_controls.LB_MESSAGES);
    if (_game.isTSL()) {
        selectNewest(*_controls.LB_COMBAT);
        setFilter(_game.messageLog().shownList());
        return;
    }

    if (_game.messageLog().shownList() == MessageLog::ShownList::Feedback) {
        showFeedbackMessages();
    } else {
        showDialogMessages();
    }
}

void MessagesMenu::showDialogMessages() {
    _controls.LB_MESSAGES->setVisible(false);
    _controls.LB_DIALOG->setVisible(true);
    _gui->setActiveControl(*_controls.LB_DIALOG);
    _controls.LBL_MESSAGES->setTextMessage(
        _services.resource.strings.getText(kStrRefMessages) + " - " +
        _services.resource.strings.getText(kStrRefDialog));
    _controls.BTN_SHOW->setTextMessage(
        _services.resource.strings.getText(kStrRefShowFeedback));
    _game.messageLog().setShownList(MessageLog::ShownList::Dialog);
}

void MessagesMenu::showFeedbackMessages() {
    _controls.LB_DIALOG->setVisible(false);
    _controls.LB_MESSAGES->setVisible(true);
    _gui->setActiveControl(*_controls.LB_MESSAGES);
    _controls.LBL_MESSAGES->setTextMessage(
        _services.resource.strings.getText(kStrRefMessages) + " - " +
        _services.resource.strings.getText(kStrRefFeedback));
    _controls.BTN_SHOW->setTextMessage(
        _services.resource.strings.getText(kStrRefShowDialog));
    _game.messageLog().setShownList(MessageLog::ShownList::Feedback);
}

void MessagesMenu::toggleMessages() {
    if (_game.messageLog().shownList() == MessageLog::ShownList::Feedback) {
        showDialogMessages();
    } else {
        showFeedbackMessages();
    }
}

// The log a list shows takes the keyboard; the effects leave it where it was.
void MessagesMenu::setFilter(MessageLog::ShownList list) {
    _game.messageLog().setShownList(list);
    if (list == MessageLog::ShownList::Effects) {
        refreshEffects();
    }
    refreshFilterVisibility();
    switch (list) {
    case MessageLog::ShownList::Dialog:
        _gui->setActiveControl(*_controls.LB_DIALOG);
        break;
    case MessageLog::ShownList::Feedback:
        _gui->setActiveControl(*_controls.LB_MESSAGES);
        break;
    case MessageLog::ShownList::Combat:
        _gui->setActiveControl(*_controls.LB_COMBAT);
        break;
    default:
        break;
    }
}

// The effects page names the leader's effect icons that have a name, in the
// order of their priority, those that help it apart from those that hinder
// it, the first of each list selected. It is filled each time it is shown.
void MessagesMenu::refreshEffects() {
    _controls.LB_EFFECTS_GOOD->clearItems();
    _controls.LB_EFFECTS_BAD->clearItems();
    auto leader = _game.party().getLeader();
    if (!leader) {
        return;
    }
    for (const EffectIconRow &icon : leader->effectIcons()) {
        // A name below 1 is none.
        if (!icon.nameStrRef || *icon.nameStrRef <= 0) {
            continue;
        }
        gui::ListBox::Item item;
        item.text = _services.resource.strings.getText(*icon.nameStrRef);
        auto &list = icon.good.value_or(false) ? _controls.LB_EFFECTS_GOOD : _controls.LB_EFFECTS_BAD;
        list->addItem(std::move(item));
    }
    _controls.LB_EFFECTS_GOOD->setSelectedItemIndex(0);
    _controls.LB_EFFECTS_BAD->setSelectedItemIndex(0);
}

void MessagesMenu::refreshFilterVisibility() {
    const MessageLog::ShownList shown = _game.messageLog().shownList();
    bool dialog = shown == MessageLog::ShownList::Dialog;
    bool feedback = shown == MessageLog::ShownList::Feedback;
    bool combat = shown == MessageLog::ShownList::Combat;
    bool effects = shown == MessageLog::ShownList::Effects;

    updateK2FilterButton(_controls.BTN_DIALOG, dialog);
    updateK2FilterButton(_controls.BTN_FEEDBACK, feedback);
    updateK2FilterButton(_controls.BTN_COMBAT, combat);
    updateK2FilterButton(_controls.BTN_EFFECTS, effects);

    _controls.LB_DIALOG->setVisible(dialog);
    _controls.LB_MESSAGES->setVisible(feedback);
    _controls.LB_COMBAT->setVisible(combat);
    _controls.LBL_EFFECTS_GOOD->setVisible(effects);
    _controls.LBL_EFFECTS_BAD->setVisible(effects);
    _controls.LB_EFFECTS_GOOD->setVisible(effects);
    _controls.LB_EFFECTS_BAD->setVisible(effects);
}

} // namespace game

} // namespace reone
