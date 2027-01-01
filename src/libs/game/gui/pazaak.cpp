/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "reone/game/gui/pazaak.h"

#include "reone/game/game.h"
#include "reone/game/pazaaksession.h"

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/strings.h"
#include "reone/system/logutil.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "reone/game/gui/sounds.h"

namespace reone {

namespace game {

using namespace gui;
using namespace pazaak;

const char *pazaakAudioResRef(PazaakPresentationEventType event) {
    switch (event) {
    case PazaakPresentationEventType::TurnStarted:
        return "mgs_startturn";
    case PazaakPresentationEventType::MainDeckDrawn:
        return "mgs_drawmain";
    case PazaakPresentationEventType::HandCardPlayed:
        return "mgs_playside";
    case PazaakPresentationEventType::PlayerSetWon:
        return "mgs_winset";
    case PazaakPresentationEventType::PlayerSetLost:
        return "mgs_loseset";
    case PazaakPresentationEventType::PlayerMatchWon:
        return "mgs_winmatch";
    case PazaakPresentationEventType::PlayerMatchLost:
        return "mgs_losematch";
    case PazaakPresentationEventType::SetTied:
        return nullptr;
    default:
        return nullptr;
    }
}

// The box that ends a set or the match.
std::optional<int> pazaakResultStrRef(PazaakPresentationEventType event) {
    switch (event) {
    case PazaakPresentationEventType::PlayerSetWon:
        return 32334;
    case PazaakPresentationEventType::PlayerSetLost:
        return 32335;
    case PazaakPresentationEventType::PlayerMatchWon:
        return 32336;
    case PazaakPresentationEventType::PlayerMatchLost:
        return 32337;
    case PazaakPresentationEventType::SetTied:
        return 32338;
    default:
        return std::nullopt;
    }
}

namespace {

constexpr glm::vec3 kTSLPazaakGold {0.8f, 0.65f, 0.2f};
// The games' cyan, which End Turn and Stand flash for the player; they flash
// red for the opponent.
constexpr glm::vec3 kFlashCyan {0.4f, 1.0f, 1.0f};
constexpr float kFlashDuration = 0.8f;
// A flash swings between the dim colour and its own 3.75 times a second.
constexpr float kFlashRate = 23.561945f;
// A dimmed card shows its art at two thirds of its brightness.
constexpr glm::vec3 kDimmedCardColor {0.667f};

std::string signedText(int value) {
    return std::string(value >= 0 ? "+" : "") + std::to_string(value);
}

std::string cardText(const CardDefinition &card,
                     CardSign selectedSign = CardSign::Positive,
                     int selectedValue = 1) {
    switch (card.behavior()) {
    case CardBehavior::FixedPositive:
        return "+" + std::to_string(card.magnitude());
    case CardBehavior::FixedNegative:
        return "-" + std::to_string(card.magnitude());
    case CardBehavior::SignSelectable:
        return std::string(selectedSign == CardSign::Positive ? "+" : "-") +
               std::to_string(card.magnitude());
    // Every special card shares one artwork face, so its identifying label is
    // drawn in the card's value window using the authored symbols.
    case CardBehavior::Tiebreaker:
        return "\xB1" "1T";
    case CardBehavior::ValueChange:
        return signedText(selectedValue);
    case CardBehavior::Double:
        return "D";
    case CardBehavior::FlipTwoFour:
        return "2&4";
    case CardBehavior::FlipThreeSix:
        return "3&6";
    default:
        return "";
    }
}

// One coherent title policy for card art: KotOR I uses the lbl_card* family;
// KotOR II uses the PC (_p) pcards_* family that accompanies the *_p GUI
// layouts. Colour derives from explicit provenance, never signed value.
std::string kotorTwoCardTexture(const char *family) {
    return std::string(family) + "_p";
}

// Family assignment follows the shipped artwork: pcards_generic is the green
// mandatory main-deck card, pcards_gold is the special card, pcards_pos/neg are
// the blue/red numbered side cards, and pcards_dblpos/dblneg are the split
// blue/red states of a sign-selectable card.
std::string mainDeckTexture(bool tsl) {
    return tsl ? kotorTwoCardTexture("pcards_generic") : "lbl_cardstand";
}
std::string specialCardTexture(bool tsl) {
    return tsl ? kotorTwoCardTexture("pcards_gold") : "lbl_cardrarem";
}
std::string positiveCardTexture(bool tsl) {
    return tsl ? kotorTwoCardTexture("pcards_pos") : "lbl_cardmpos";
}
std::string negativeCardTexture(bool tsl) {
    return tsl ? kotorTwoCardTexture("pcards_neg") : "lbl_cardmneg";
}
std::string cardBackTexture(bool tsl) {
    return tsl ? kotorTwoCardTexture("pcards_back") : "lbl_cardback";
}
std::string cardHiliteTexture(bool tsl) {
    return tsl ? kotorTwoCardTexture("pcards_hilite") : "lbl_cardhilite";
}
std::string pipTexture(bool won, bool tsl) {
    if (tsl) {
        return won ? "pz_playerliteon" : "pz_playerliteoff";
    }
    return won ? "lbl_winmark02" : "lbl_winmark01";
}
std::string turnLightTexture(bool tsl) { return tsl ? "pz_playerliteon" : "lbl_pazaakturn"; }

std::string signedSideTexture(bool positive, bool tsl) {
    if (tsl) {
        return kotorTwoCardTexture(positive ? "pcards_dblpos" : "pcards_dblneg");
    }
    return positive ? "lbl_cardrarem" : "lbl_cardraref";
}

std::string handCardTexture(const CardDefinition &card, CardSign sign, bool tsl) {
    switch (card.behavior()) {
    case CardBehavior::FixedPositive:
        return positiveCardTexture(tsl);
    case CardBehavior::FixedNegative:
        return negativeCardTexture(tsl);
    case CardBehavior::SignSelectable:
        return signedSideTexture(sign == CardSign::Positive, tsl);
    default:
        // Special cards: Double, both flips, Tiebreaker and Value Change.
        return specialCardTexture(tsl);
    }
}

std::string collectionCardText(const CardDefinition &card) {
    // Card text is drawn one glyph per byte, so the plus-minus sign is a single
    // byte of the font's code page rather than a multi-byte sequence.
    if (card.behavior() == CardBehavior::SignSelectable) {
        return "\xB1" + std::to_string(card.magnitude());
    }
    if (card.behavior() == CardBehavior::ValueChange) {
        // Uncommitted, the card advertises the range it can take.
        return "1\xB1" "2";
    }
    return cardText(card);
}

// A board card's appearance comes from where it came from, never from its final
// numeric value: a mandatory main-deck draw keeps the main-deck face, and a side
// card keeps its own family's face once played.
std::string boardCardTexture(const PazaakBoardSlot &slot, bool tsl) {
    if (slot.source == PlayedCardSource::MainDeck) {
        return mainDeckTexture(tsl);
    }
    switch (slot.behavior.value_or(CardBehavior::FixedPositive)) {
    case CardBehavior::FixedNegative:
        return negativeCardTexture(tsl);
    case CardBehavior::SignSelectable:
        return signedSideTexture(slot.value >= 0, tsl);
    case CardBehavior::Double:
    case CardBehavior::FlipTwoFour:
    case CardBehavior::FlipThreeSix:
    case CardBehavior::Tiebreaker:
    case CardBehavior::ValueChange:
        return specialCardTexture(tsl);
    default:
        return positiveCardTexture(tsl);
    }
}

std::string boardCardText(const PazaakBoardSlot &slot) {
    if (slot.source == PlayedCardSource::MainDeck) {
        return std::to_string(slot.value);
    }
    if (slot.behavior == CardBehavior::FlipTwoFour) {
        return "2&4";
    }
    if (slot.behavior == CardBehavior::FlipThreeSix) {
        return "3&6";
    }
    return signedText(slot.value);
}

std::string twoDigitIndex(size_t index) {
    std::ostringstream stream;
    stream << (index / 6) << (index % 6);
    return stream.str();
}

void clearCard(Control &button, Control &label) {
    button.setBorderFill("");
    button.setHilightFill("");
    button.setHilightOverBorder(false);
    button.setSelected(false);
    button.setTextMessage("");
    button.setDisabled(true);
    label.setTextMessage("");
    label.setVisible(false);
}

void setCardFace(
    Control &button,
    Control &label,
    const std::string &texture,
    const std::string &text,
    bool interactive,
    bool tsl) {

    button.setBorderFill(texture);
    button.setTextMessage("");
    button.setDisabled(!interactive);
    button.setHilightOverBorder(true);
    button.setHilightFill(cardHiliteTexture(tsl));
    // A card's hilight fill pulses.
    button.setHilightPulsing(false, true);
    button.setSelected(false);
    label.setTextMessage(text);
    label.setVisible(true);
}

// The card's art is tinted by its frame colour.
void setCardDimmed(Control &button, bool dimmed) {
    button.setBorderColor(dimmed ? kDimmedCardColor : glm::vec3(1.0f));
}

// A side's board cards dim once it has stood.
void setBoardSlot(
    Control &button,
    Control &label,
    const PazaakBoardSlot &slot,
    bool dimmed,
    bool tsl) {

    if (!slot.occupied) {
        clearCard(button, label);
        return;
    }
    setCardFace(
        button,
        label,
        boardCardTexture(slot, tsl),
        boardCardText(slot),
        false,
        tsl);
    setCardDimmed(button, dimmed);
}

glm::vec3 actionColor(bool enabled, bool tsl) {
    if (tsl) {
        return enabled ? kTSLPazaakGold : kTSLColorDisabledText;
    }
    return enabled ? kK1ColorBlue : kK1ColorDisabledText;
}

// End Turn, Stand and the side deck's Accept keep their text colour under
// the pointer. TSL colours their frames too.
void setActionColor(Button &button, const glm::vec3 &color, bool tsl) {
    button.setTextColor(color);
    button.setSelectedTextColor(color);
    if (tsl) {
        button.setBorderColor(color);
    }
}

} // namespace

PazaakWagerGUI::PazaakWagerGUI(Game &game, ServicesView &services) :
    GameGUI(game, services) {
    _resRef = guiResRef("pazaakwager");
}

// The stakes, a newline and the player's credits.
static constexpr int kMaximumWagerStrRef = 32321;
static constexpr int kCreditsStrRef = 38600;
// A held arrow first repeats after half a second, then fifteen times a second.
static constexpr float kWagerRepeatDelay = 0.5f;
static constexpr float kWagerRepeatInterval = 1.0f / 15.0f;

// The wager is a box drawn over the side deck, whose backdrop shows behind
// it, so it has none of its own. TSL's layout is a 640x480 screen, centred
// on the side deck's 800x600 one.
void PazaakWagerGUI::onGUILoaded() {
    _gui->setHilightFollowsKeyboard(true);
    centerRootInCanvas(_game.isTSL() ? 800 : 640, _game.isTSL() ? 600 : 480);
    auto button = [this](const std::string &tag) {
        auto control = findControl<Button>(tag);
        if (!control) {
            throw std::runtime_error("Missing Pazaak button: " + tag);
        }
        return control;
    };
    auto label = [this](const std::string &tag) {
        auto control = findControl<Label>(tag);
        if (!control) {
            throw std::runtime_error("Missing Pazaak label: " + tag);
        }
        return control;
    };
    _controls.less = button("BTN_LESS");
    _controls.more = button("BTN_MORE");
    _controls.quit = button("BTN_QUIT");
    _controls.wager = button("BTN_WAGER");
    _controls.maximum = label("LBL_MAXIMUM");
    _controls.wagerValue = label("LBL_WAGERVAL");

    // No button takes the keyboard. The arrows step the wager as they are
    // pressed, and again while held.
    for (const auto &control : {_controls.less, _controls.more, _controls.quit, _controls.wager}) {
        control->setTakesKeyboardOnHover(false);
    }
    for (const auto &step : {_controls.less, _controls.more}) {
        step->setOnSelectionChanged([this, step](bool selected) {
            if (selected) {
                _hoveredStep = step;
            } else if (_hoveredStep == step) {
                _hoveredStep.reset();
            }
        });
    }
    _controls.wager->setOnClick([this]() {
        if (auto session = _game.pazaakSession(); session && session->confirmWager()) {
            _game.showPazaakSetup();
        }
    });
    _controls.quit->setOnClick([this]() {
        _game.queryPazaakQuit();
    });
    refresh();
}

void PazaakWagerGUI::stepWager(bool more) {
    auto session = _game.pazaakSession();
    if (!session) {
        return;
    }
    const int before = session->wager();
    if (more) {
        session->increaseWager();
    } else {
        session->decreaseWager();
    }
    if (session->wager() != before) {
        _services.game.guiSounds.play(_services.game.guiSounds.getOnEnter());
        refresh();
    }
}

// The arrow keys step the wager, Up and Right raising it; Return wagers and
// Escape asks whether to quit.
bool PazaakWagerGUI::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown) {
        switch (event.key.code) {
        case input::KeyCode::Left:
        case input::KeyCode::Down:
            stepWager(false);
            return true;
        case input::KeyCode::Right:
        case input::KeyCode::Up:
            stepWager(true);
            return true;
        case input::KeyCode::Return:
        case input::KeyCode::KeypadEnter:
            if (!event.key.repeat) {
                _heldStep.reset();
                _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
                if (auto session = _game.pazaakSession(); session && session->confirmWager()) {
                    _game.showPazaakSetup();
                }
            }
            return true;
        case input::KeyCode::Escape:
            if (!event.key.repeat) {
                _heldStep.reset();
                _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
                _game.queryPazaakQuit();
            }
            return true;
        default:
            break;
        }
    }
    // The pointer's control is taken afresh at the press: a box that was up
    // took the pointer's moves.
    if (event.type == input::EventType::MouseButtonDown && event.button.button == input::MouseButton::Left) {
        hoverOnOpening({event.button.x, event.button.y});
    }
    if (event.type == input::EventType::MouseButtonDown && event.button.button == input::MouseButton::Left &&
        _hoveredStep) {
        _heldStep = _hoveredStep;
        _stepRepeatIn = kWagerRepeatDelay;
        stepWager(_heldStep == _controls.more);
    } else if (event.type == input::EventType::MouseButtonUp && event.button.button == input::MouseButton::Left) {
        _heldStep.reset();
    }
    return GameGUI::handle(event);
}

void PazaakWagerGUI::update(float dt) {
    GameGUI::update(dt);
    if (!_heldStep) {
        return;
    }
    _stepRepeatIn -= dt;
    while (_heldStep && _stepRepeatIn < 0.0f) {
        _stepRepeatIn += kWagerRepeatInterval;
        stepWager(_heldStep == _controls.more);
    }
}

// The title is the layout's own.
void PazaakWagerGUI::refresh() {
    auto session = _game.pazaakSession();
    if (!session) {
        return;
    }
    auto &strings = _services.resource.strings;
    _controls.wagerValue->setTextMessage(std::to_string(session->wager()));
    _controls.maximum->setTextMessage(
        strings.getText(kMaximumWagerStrRef) + " " + std::to_string(session->wagerLimit()) + "\n" +
        strings.getText(kCreditsStrRef) + " " + std::to_string(session->availableCredits()));
}

PazaakSetupGUI::PazaakSetupGUI(Game &game, ServicesView &services) :
    GameGUI(game, services) {
    _resRef = guiResRef("pazaaksetup");
}

// The place among \p cards of the one that holds the keyboard.
template <size_t Size>
static std::optional<size_t> keyboardSlot(const IGUI &gui, const std::array<std::shared_ptr<Button>, Size> &cards) {
    const auto active = gui.activeControl();
    for (size_t i = 0; active && i < cards.size(); ++i) {
        if (cards[i].get() == &active->get()) {
            return i;
        }
    }
    return std::nullopt;
}

// Escape asks whether to quit. The arrows keep to the available cards or to the
// chosen ones, so a controller's triggers go from one to the other, and its
// Start accepts.
bool PazaakSetupGUI::handle(const input::Event &event) {
    if (event.type != input::EventType::KeyDown) {
        return GameGUI::handle(event);
    }
    if (!event.key.repeat) {
        switch (event.key.code) {
        case input::KeyCode::Escape:
            _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
            _game.queryPazaakQuit();
            return true;
        case input::KeyCode::GamepadStart:
            if (!_controls.accept->isDisabled()) {
                _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
                _controls.accept->handleClick(0, 0);
            }
            return true;
        case input::KeyCode::GamepadLeftTrigger:
            turnToAvailable();
            return true;
        case input::KeyCode::GamepadRightTrigger:
            turnToChosen();
            return true;
        case input::KeyCode::GamepadNorth:
            // It is for a card, and not for a button the pointer was last on.
            if (!keyboardSlot(*_gui, _controls.availableButtons) && !keyboardSlot(*_gui, _controls.chosenButtons)) {
                turnToAvailable();
                return true;
            }
            break;
        default:
            break;
        }
    }
    const bool taken = GameGUI::handle(event);
    // The last chosen card given back leaves its slot empty.
    if (const auto slot = keyboardSlot(*_gui, _controls.chosenButtons); slot && _controls.chosenButtons[*slot]->isDisabled()) {
        turnToChosen();
    }
    return taken;
}

void PazaakSetupGUI::turnToAvailable() {
    const auto &card = _controls.availableButtons[_lastAvailable];
    if (!card || keyboardSlot(*_gui, _controls.availableButtons)) {
        return;
    }
    _services.game.guiSounds.play(_services.game.guiSounds.getOnEnter());
    _gui->selectActiveControl(*card);
}

void PazaakSetupGUI::turnToChosen() {
    const auto session = _game.pazaakSession();
    if (!session) {
        return;
    }
    const auto slot = keyboardSlot(*_gui, _controls.chosenButtons);
    if (slot && !_controls.chosenButtons[*slot]->isDisabled()) {
        return;
    }
    const size_t count = session->chosenCards().size();
    if (count == 0) {
        turnToAvailable();
        return;
    }
    if (const auto available = keyboardSlot(*_gui, _controls.availableButtons)) {
        _lastAvailable = *available;
    }
    // The available card last taken is lit no more.
    _selectedAvailable.reset();
    refresh();
    _services.game.guiSounds.play(_services.game.guiSounds.getOnEnter());
    _gui->selectActiveControl(*_controls.chosenButtons[count - 1]);
}

static constexpr int kConfirmSideDeckStrRef = 32322;
static constexpr int kAddCardStrRef = 38601;
static constexpr int kRemoveCardStrRef = 38602;

// The help TSL gives a card type the player owns, when the pointer is over
// it among the available cards.
static std::optional<int> cardHelpStrRef(const CardDefinition &card) {
    switch (card.behavior()) {
    case CardBehavior::FixedPositive:
        return 128418;
    case CardBehavior::FixedNegative:
        return 128419;
    case CardBehavior::SignSelectable:
        return 128420;
    case CardBehavior::ValueChange:
        return 128421;
    case CardBehavior::Double:
        return 128422;
    case CardBehavior::Tiebreaker:
        return 128423;
    case CardBehavior::FlipTwoFour:
        return 128424;
    case CardBehavior::FlipThreeSix:
        return 128425;
    default:
        return std::nullopt;
    }
}

// A chosen card, or an available one the player owns none of, clears it.
void PazaakSetupGUI::describeCard(std::optional<size_t> collectionIndex) {
    auto session = _game.pazaakSession();
    if (!_controls.help || !session) {
        return;
    }
    std::optional<int> strRef;
    const auto &collection = session->collection();
    if (collectionIndex && *collectionIndex < collection.size() && collection[*collectionIndex].copies > 0) {
        strRef = cardHelpStrRef(collection[*collectionIndex].definition);
    }
    _controls.help->setTextMessage(strRef ? _services.resource.strings.getText(*strRef) : "");
}

void PazaakSetupGUI::nameCardAction(int strRef) {
    if (_controls.cardAction) {
        _controls.cardAction->setTextMessage(_services.resource.strings.getText(strRef));
    }
}

void PazaakSetupGUI::onGUILoaded() {
    loadBackground(BackgroundType::Pazaak);
    _gui->setHilightFollowsKeyboard(true);
    auto button = [this](const std::string &tag) {
        auto control = findControl<Button>(tag);
        if (!control) {
            throw std::runtime_error("Missing Pazaak button: " + tag);
        }
        return control;
    };
    auto label = [this](const std::string &tag) {
        auto control = findControl<Label>(tag);
        if (!control) {
            throw std::runtime_error("Missing Pazaak label: " + tag);
        }
        return control;
    };
    _controls.accept = button("BTN_ATEXT");
    // K1's setup has an "Add card" button (BTN_YTEXT); K2's setup omits it (a
    // card is added by clicking it in the available grid), so it is optional.
    _controls.cancel = findControl<Button>("BTN_YTEXT");
    _controls.clear = findControl<Button>("BTN_CLEARCARDS");
    _controls.help = findControl<Label>("LBL_HELP");
    if (_game.isTSL()) {
        _controls.cardAction = findControl<Label>("LBL_YTEXT");
    }
    auto session = _game.pazaakSession();
    size_t requiredAvailableSlots = session ? session->collection().size() : 0;
    for (size_t i = 0; i < _controls.availableButtons.size(); ++i) {
        std::string suffix(twoDigitIndex(i));
        _controls.availableButtons[i] = findControl<Button>("BTN_AVAIL" + suffix);
        _controls.availableLabels[i] = findControl<Label>("LBL_AVAIL" + suffix);
        _controls.availableCounts[i] = findControl<Label>("LBL_AVAILNUM" + suffix);
        if (!_controls.availableButtons[i] ||
            !_controls.availableLabels[i] ||
            !_controls.availableCounts[i]) {
            if (i < requiredAvailableSlots) {
                throw std::runtime_error(
                    "Missing Pazaak collection slot: " + suffix);
            }
            break;
        }
        _controls.availableButtons[i]->setOnSelectionChanged([this, i](bool selected) {
            if (selected) {
                describeCard(i);
                nameCardAction(kAddCardStrRef);
            }
        });
        _controls.availableButtons[i]->setOnClick([this, i]() {
            _selectedAvailable = i;
            if (auto session = _game.pazaakSession()) {
                session->selectCard(i);
            }
            refresh();
        });
        _controls.availableButtons[i]->setDragCarried({*_controls.availableLabels[i]});
        _controls.availableButtons[i]->setOnDrop([this, i]() {
            dropAvailable(i);
        });
    }
    for (size_t i = 0; i < _controls.chosenButtons.size(); ++i) {
        std::string suffix(std::to_string(i));
        _controls.chosenButtons[i] = button("BTN_CHOSEN" + suffix);
        _controls.chosenLabels[i] = label("LBL_CHOSEN" + suffix);
        _controls.chosenButtons[i]->setOnSelectionChanged([this](bool selected) {
            if (selected) {
                describeCard(std::nullopt);
                nameCardAction(kRemoveCardStrRef);
            }
        });
        _controls.chosenButtons[i]->setOnClick([this, i]() {
            if (auto session = _game.pazaakSession()) {
                session->removeChosenCard(i);
                refresh();
            }
        });
        _controls.chosenButtons[i]->setDragCarried({*_controls.chosenLabels[i]});
        _controls.chosenButtons[i]->setOnDrop([this, i]() {
            dropChosen(i);
        });
    }
    if (_controls.clear) {
        _controls.clear->setOnClick([this]() {
            if (auto session = _game.pazaakSession()) {
                session->clearChosenCards();
                refresh();
            }
        });
    }
    // Accept asks whether to play with the side deck chosen.
    _controls.accept->setOnClick([this]() {
        auto session = _game.pazaakSession();
        if (!session || !session->canConfirmSetup()) {
            return;
        }
        auto play = [this]() {
            if (auto session = _game.pazaakSession(); session && session->confirmSetup()) {
                _game.showPazaakBoard();
            }
        };
        if (!_game.showConfirmPopup(_services.resource.strings.getText(kConfirmSideDeckStrRef), play, {},
                                    _game.pazaakPopupColors())) {
            play();
        }
    });
    if (_controls.cancel) {
        _controls.cancel->setOnClick([this]() {
            if (auto session = _game.pazaakSession(); session && _selectedAvailable) {
                session->selectCard(*_selectedAvailable);
                refresh();
            }
        });
    }
    // The titles and buttons keep the layout's text.
    if (_controls.help) {
        _controls.help->setTextMessage("");
    }
    linkCardMoves();
    refresh();
}

// The arrows move round the chosen cards in two rows of five, and round the
// available cards: KotOR's three columns of six, TSL's four rows of six,
// the last card left out.
void PazaakSetupGUI::linkCardMoves() {
    using Direction = Control::MoveDirection;
    auto link = [](auto &cards, size_t from, Direction direction, size_t to) {
        if (cards[from] && cards[to]) {
            cards[from]->setMoveTo(direction, cards[to]->id());
        }
    };
    auto &chosen = _controls.chosenButtons;
    for (size_t i = 0; i < chosen.size(); ++i) {
        link(chosen, i, Direction::Left, (i + 9) % 10);
        link(chosen, i, Direction::Right, (i + 1) % 10);
        link(chosen, i, Direction::Up, (i + 8) % 10);
        link(chosen, i, Direction::Down, (i + 2) % 10);
    }
    auto &available = _controls.availableButtons;
    if (_game.isTSL()) {
        static constexpr size_t kCount = 24;
        for (size_t i = 0; i < kCount; ++i) {
            link(available, i, Direction::Up, (i + 18) % kCount);
            link(available, i, Direction::Down, (i + 6) % kCount);
            link(available, i, Direction::Left, 6 * (i / 6) + (i + 5) % 6);
            link(available, i, Direction::Right, 6 * (i / 6) + (i + 1) % 6);
        }
        link(available, 17, Direction::Down, 5);
        link(available, 5, Direction::Up, 17);
        link(available, 22, Direction::Right, 18);
        link(available, 18, Direction::Left, 22);
    } else {
        static constexpr size_t kCount = 18;
        for (size_t i = 0; i < kCount; ++i) {
            link(available, i, Direction::Left, (i + 12) % kCount);
            link(available, i, Direction::Right, (i + 6) % kCount);
            link(available, i, Direction::Up, 6 * (i / 6) + (i + 5) % 6);
            link(available, i, Direction::Down, 6 * (i / 6) + (i + 1) % 6);
        }
    }
}

void PazaakSetupGUI::placeKeyboard() {
    if (_controls.availableButtons[0]) {
        _gui->setActiveControl(*_controls.availableButtons[0]);
    }
}

std::optional<size_t> PazaakSetupGUI::chosenSlotUnderPointer() const {
    for (size_t i = 0; i < _controls.chosenButtons.size(); ++i) {
        if (_gui->isPointerOver(*_controls.chosenButtons[i])) {
            return i;
        }
    }
    return std::nullopt;
}

void PazaakSetupGUI::dropAvailable(size_t collectionIndex) {
    auto session = _game.pazaakSession();
    auto slot = chosenSlotUnderPointer();
    if (!session || !slot) {
        return;
    }
    // A filled slot gives its card back; an empty one takes the card as
    // the next chosen.
    if (*slot < session->chosenCards().size()) {
        session->replaceChosenCard(*slot, collectionIndex);
    } else {
        session->selectCard(collectionIndex);
    }
    refresh();
}

void PazaakSetupGUI::dropChosen(size_t chosenIndex) {
    auto session = _game.pazaakSession();
    if (!session) {
        return;
    }
    if (auto slot = chosenSlotUnderPointer()) {
        session->moveChosenCard(chosenIndex, *slot);
        refresh();
        return;
    }
    const bool onCollection = std::any_of(
        _controls.availableButtons.begin(), _controls.availableButtons.end(),
        [this](const auto &button) { return button && _gui->isPointerOver(*button); });
    if (onCollection) {
        session->removeChosenCard(chosenIndex);
        refresh();
    }
}

void PazaakSetupGUI::refresh() {
    auto session = _game.pazaakSession();
    if (!session) {
        return;
    }

    const auto &collection = session->collection();
    for (size_t i = 0; i < _controls.availableButtons.size(); ++i) {
        if (!_controls.availableButtons[i]) {
            continue;
        }
        bool present = i < collection.size();
        _controls.availableButtons[i]->setVisible(present);
        _controls.availableLabels[i]->setVisible(present);
        _controls.availableCounts[i]->setVisible(present);
        if (!present) {
            clearCard(
                *_controls.availableButtons[i],
                *_controls.availableLabels[i]);
            _controls.availableCounts[i]->setVisible(false);
            continue;
        }
        size_t remaining = session->remainingCopies(i);
        std::string text(collectionCardText(collection[i].definition));
        setCardFace(
            *_controls.availableButtons[i],
            *_controls.availableLabels[i],
            handCardTexture(collection[i].definition, CardSign::Positive, _game.isTSL()),
            text,
            remaining > 0,
            _game.isTSL());
        setCardDimmed(*_controls.availableButtons[i], remaining == 0);
        _controls.availableButtons[i]->setDraggable(remaining > 0);
        _controls.availableButtons[i]->setSelected(
            _selectedAvailable && *_selectedAvailable == i);
        _controls.availableCounts[i]->setTextMessage(std::to_string(remaining));
        _controls.availableCounts[i]->setVisible(true);
    }

    const auto &chosen = session->chosenCards();
    for (size_t i = 0; i < _controls.chosenButtons.size(); ++i) {
        bool present = i < chosen.size();
        _controls.chosenButtons[i]->setDraggable(present);
        if (!present) {
            clearCard(*_controls.chosenButtons[i], *_controls.chosenLabels[i]);
            continue;
        }
        const CardDefinition &definition = collection[chosen[i]].definition;
        setCardFace(
            *_controls.chosenButtons[i],
            *_controls.chosenLabels[i],
            handCardTexture(definition, CardSign::Positive, _game.isTSL()),
            collectionCardText(definition),
            true,
            _game.isTSL());
    }
    // The card a controller is on stays lit.
    if (_gui->isForController() || _game.isControllerInUse()) {
        if (const auto card = keyboardSlot(*_gui, _controls.availableButtons)) {
            _controls.availableButtons[*card]->setSelected(true);
        }
        if (const auto slot = keyboardSlot(*_gui, _controls.chosenButtons); slot && *slot < chosen.size()) {
            _controls.chosenButtons[*slot]->setSelected(true);
        }
    }

    const bool complete = session->canConfirmSetup();
    _controls.accept->setDisabled(!complete);
    // Accept is blue in KotOR, pazaak gold in TSL, once the side deck is
    // full, and dim until then.
    setActionColor(*_controls.accept, actionColor(complete, _game.isTSL()), _game.isTSL());
    if (_controls.cancel) {
        _controls.cancel->setDisabled(
            !_selectedAvailable ||
            session->remainingCopies(*_selectedAvailable) == 0 ||
            session->chosenCards().size() >= kSideDeckSize);
    }
    if (_controls.clear) {
        _controls.clear->setDisabled(chosen.empty());
    }
}

// The tutorial's questions before the player's actions, and the totals that
// bring them, the same in both games.
static constexpr int kTutorialStandHelp = 38640;
static constexpr int kTutorialEndTurnHelp = 38641;
static constexpr int kTutorialPlayCardHelp = 38642;
static constexpr int kPlayCardStrRef = 32330;
static constexpr int kEndTurnStrRef = 32332;
static constexpr int kStandStrRef = 32333;
static constexpr int kTutorialEndTurnMinimum = 16;
static constexpr int kTutorialStandMaximum = 13;
static constexpr int kTutorialPlayCardMaximum = 12;

PazaakBoardGUI::PazaakBoardGUI(Game &game, ServicesView &services) :
    GameGUI(game, services) {
    _resRef = guiResRef("pazaakgame");
}

// A set both sides ended on nine cards is left; otherwise the player is
// asked whether to forfeit, on either participant's turn while a set is
// played.
bool PazaakBoardGUI::leaveOrForfeit() {
    auto session = _game.pazaakSession();
    if (session && session->boardProjection().state == PazaakBoardState::UnresolvedBothNine) {
        _game.abortPazaak();
        return true;
    }
    return _game.queryPazaakForfeit();
}

// Whether the player still has the card.
static bool isHeld(const PazaakHandSlot &slot) {
    return slot.occupied && !slot.used && slot.definition;
}

std::optional<size_t> PazaakBoardGUI::nextHeldCard(bool previous) const {
    const auto session = _game.pazaakSession();
    if (!session || !session->match()) {
        return std::nullopt;
    }
    const auto hand = session->boardProjection().playerHand;
    const size_t step = previous ? kHandSize - 1 : 1;
    size_t card = keyboardSlot(*_gui, _controls.playerHandButtons).value_or(previous ? 0 : kHandSize - 1);
    for (size_t i = 0; i < kHandSize; ++i) {
        card = (card + step) % kHandSize;
        if (isHeld(hand[card])) {
            return card;
        }
    }
    return std::nullopt;
}

bool PazaakBoardGUI::turnToHand() {
    const auto session = _game.pazaakSession();
    const auto slot = keyboardSlot(*_gui, _controls.playerHandButtons);
    if (slot && session && session->match() && isHeld(session->boardProjection().playerHand[*slot])) {
        return true;
    }
    if (const auto card = nextHeldCard(false)) {
        _services.game.guiSounds.play(_services.game.guiSounds.getOnEnter());
        _gui->selectActiveControl(*_controls.playerHandButtons[*card]);
    }
    return false;
}

// Escape leaves or forfeits as the forfeit button does, clicking when it acts.
// A controller's arrows go from one card of the hand to the next. Its West plays
// the one that is lit, and lights one first when the pointer was last on
// something else.
bool PazaakBoardGUI::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown && event.key.gamepadKey != input::KeyCode::Unknown &&
        (event.key.code == input::KeyCode::Left || event.key.code == input::KeyCode::Right)) {
        const auto card = nextHeldCard(event.key.code == input::KeyCode::Left);
        if (card && card != keyboardSlot(*_gui, _controls.playerHandButtons)) {
            _services.game.guiSounds.play(_services.game.guiSounds.getOnEnter());
            _gui->selectActiveControl(*_controls.playerHandButtons[*card]);
        }
        return true;
    }
    if (event.type == input::EventType::KeyDown && event.key.gamepadKey == input::KeyCode::GamepadWest && !turnToHand()) {
        return true;
    }
    if (event.type == input::EventType::KeyDown &&
        event.key.code == input::KeyCode::Escape &&
        !event.key.repeat) {
        // Leaving or forfeiting can put the board away, so the sounds are
        // taken first.
        auto &sounds = _services.game.guiSounds;
        if (leaveOrForfeit()) {
            sounds.play(sounds.getOnClick());
        }
        return true;
    }
    return GameGUI::handle(event);
}

void PazaakBoardGUI::onGUILoaded() {
    loadBackground(BackgroundType::Pazaak);
    _gui->setHilightFollowsKeyboard(true);
    auto button = [this](const std::string &tag) {
        auto control = findControl<Button>(tag);
        if (!control) {
            throw std::runtime_error("Missing Pazaak button: " + tag);
        }
        return control;
    };
    auto label = [this](const std::string &tag) {
        auto control = findControl<Label>(tag);
        if (!control) {
            throw std::runtime_error("Missing Pazaak label: " + tag);
        }
        return control;
    };
    _controls.endTurn = button("BTN_XTEXT");
    _controls.stand = button("BTN_YTEXT");
    _controls.opponentName = label("LBL_NPCNAME");
    _controls.opponentTotal = label("LBL_NPCTOTAL");
    _controls.opponentTurn = label("LBL_NPCTURN");
    _controls.playerName = label("LBL_PLRNAME");
    _controls.playerTotal = label("LBL_PLRTOTAL");
    _controls.playerTurn = label("LBL_PLRTURN");

    for (size_t i = 0; i < kHandSize; ++i) {
        std::string suffix(std::to_string(i));
        _controls.flip[i] = findControl<Button>("BTN_FLIP" + suffix);
        _controls.opponentHandButtons[i] = button("BTN_NPCSIDE" + suffix);
        _controls.opponentHandLabels[i] = label("LBL_NPCSIDE" + suffix);
        _controls.playerHandButtons[i] = button("BTN_PLRSIDE" + suffix);
        _controls.playerHandLabels[i] = label("LBL_PLRSIDE" + suffix);

        if (_controls.flip[i]) {
            _controls.flip[i]->setOnClick([this, i]() {
                flipHandCard(i);
            });
        }
        auto &hand = *_controls.playerHandButtons[i];
        hand.setOnClick([this, i]() {
            playHandCard(i);
        });
        // A right click turns the card's sign, as its switch does.
        hand.setOnRightClick([this, i]() {
            if (flipHandCard(i)) {
                _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
            }
        });
        // A card dragged onto the player's side of the board is played.
        hand.setDragCarried({*_controls.playerHandLabels[i]});
        hand.setOnDrop([this, i]() {
            const bool onBoard = std::any_of(
                _controls.playerBoardButtons.begin(), _controls.playerBoardButtons.end(),
                [this](const auto &slot) { return slot && _gui->isPointerOver(*slot); });
            if (onBoard) {
                playHandCard(i);
            }
        });
        _controls.opponentHandButtons[i]->setDisabled(true);
    }
    _controls.forfeit = findControl<Button>("BTN_FORFEITGAME");
    // The KotOR II Value Change switch is per hand slot, like the sign switch.
    // It is optional and absent in KotOR I, so a missing control stays unwired.
    for (size_t i = 0; i < _controls.change.size(); ++i) {
        _controls.change[i] = findControl<Button>("BTN_CHANGE" + std::to_string(i));
        if (!_controls.change[i]) {
            continue;
        }
        _controls.change[i]->setOnClick([this, i]() {
            auto session = _game.pazaakSession();
            if (!session) {
                return;
            }
            // Advance that slot's card through its legal values.
            const auto &states = PazaakSession::valueChangeStates();
            int current = session->boardProjection().playerHand[i].selectedValue;
            size_t next = 0;
            for (size_t s = 0; s < states.size(); ++s) {
                if (states[s] == current) {
                    next = (s + 1) % states.size();
                    break;
                }
            }
            session->selectPlayerCardValue(i, states[next]);
            refresh();
        });
    }
    _controls.flipLegend = findControl<Label>("LBL_FLIPLEGEND");
    _controls.flipIcon = findControl<Label>("LBL_FLIPICON");
    _controls.changeLegend = findControl<Label>("LBL_CHANGELEGEND");
    _controls.changeIcon = findControl<Label>("LBL_CHANGEICON");
    for (size_t i = 0; i < kBoardSize; ++i) {
        std::string suffix(std::to_string(i));
        _controls.opponentBoardButtons[i] = button("BTN_NPC" + suffix);
        _controls.opponentBoardLabels[i] = label("LBL_NPC" + suffix);
        _controls.playerBoardButtons[i] = button("BTN_PLR" + suffix);
        _controls.playerBoardLabels[i] = label("LBL_PLR" + suffix);
    }
    for (size_t i = 0; i < kSetWinsForMatch; ++i) {
        std::string suffix(std::to_string(i));
        _controls.opponentScores[i] = label("LBL_NPCSCORE" + suffix);
        _controls.playerScores[i] = label("LBL_PLRSCORE" + suffix);
    }

    // The tutorial asks before End Turn at 16 or more, and before Stand at
    // 13 or less.
    _controls.endTurn->setOnClick([this]() {
        auto session = _game.pazaakSession();
        if (!session) {
            return;
        }
        auto endTurn = [this]() {
            if (auto session = _game.pazaakSession()) {
                refreshAfterCommand(session->endPlayerTurn());
            }
        };
        const auto projection = session->boardProjection();
        if (projection.canEndTurn) {
            startFlash(_endTurnFlash, kFlashCyan);
        }
        if (projection.canEndTurn && projection.playerTotal >= kTutorialEndTurnMinimum) {
            _game.askPazaakTutorial(kTutorialEndTurnHelp, kEndTurnStrRef, endTurn);
        } else {
            endTurn();
        }
    });
    _controls.stand->setOnClick([this]() {
        auto session = _game.pazaakSession();
        if (!session) {
            return;
        }
        auto stand = [this]() {
            if (auto session = _game.pazaakSession()) {
                refreshAfterCommand(session->standPlayer());
            }
        };
        const auto projection = session->boardProjection();
        if (projection.canStand) {
            startFlash(_standFlash, kFlashCyan);
        }
        if (projection.canStand && projection.playerTotal <= kTutorialStandMaximum) {
            _game.askPazaakTutorial(kTutorialStandHelp, kStandStrRef, stand);
        } else {
            stand();
        }
    });
    if (_controls.forfeit) {
        _controls.forfeit->setOnClick([this]() {
            leaveOrForfeit();
        });
    }
    // The buttons keep the layout's text.
    refresh();
}

void PazaakBoardGUI::playHandCard(size_t handIndex) {
    auto session = _game.pazaakSession();
    if (!session) {
        return;
    }
    auto play = [this, handIndex]() {
        if (auto session = _game.pazaakSession()) {
            refreshAfterCommand(session->playPlayerHandCard(handIndex));
        }
    };
    // The tutorial asks before a side card is played at 12 or less.
    const auto projection = session->boardProjection();
    if (projection.playerHand[handIndex].playable && projection.playerTotal <= kTutorialPlayCardMaximum) {
        _game.askPazaakTutorial(kTutorialPlayCardHelp, kPlayCardStrRef, play);
    } else {
        play();
    }
}

// A Value Change card turns its sign keeping its size.
bool PazaakBoardGUI::flipHandCard(size_t handIndex) {
    auto session = _game.pazaakSession();
    if (!session) {
        return false;
    }
    const auto projection = session->boardProjection();
    const auto &card = projection.playerHand[handIndex];
    if (!card.definition) {
        return false;
    }
    bool flipped = false;
    if (card.definition->isSignSelectable()) {
        const CardSign next = card.selectedSign == CardSign::Positive ? CardSign::Negative : CardSign::Positive;
        flipped = session->selectPlayerCardSign(handIndex, next);
    } else if (card.definition->isValueSelectable()) {
        flipped = session->selectPlayerCardValue(handIndex, -card.selectedValue);
    }
    if (flipped) {
        refresh();
    }
    return flipped;
}

void PazaakBoardGUI::refreshAfterCommand(ActionError error) {
    // MatchState::apply is atomic. Refreshing from the model for both accepted
    // and rejected commands guarantees the GUI never maintains shadow rules.
    refresh();
    if (error == ActionError::None) {
        _game.completePazaakIfReady();
    }
}

void PazaakBoardGUI::refresh() {
    auto session = _game.pazaakSession();
    if (!session) {
        return;
    }
    PazaakBoardProjection projection(session->boardProjection());
    bool tsl = _game.isTSL();

    _controls.playerName->setTextMessage(projection.playerName);
    _controls.opponentName->setTextMessage(projection.opponentName);
    _controls.playerTotal->setTextMessage(std::to_string(projection.playerTotal));
    _controls.opponentTotal->setTextMessage(std::to_string(projection.opponentTotal));

    // The turn light marks the active participant, and stays on the side
    // that was last until a turn starts. KotOR hides the other light, TSL
    // shows it off. Set and match results are shown in a box
    // (playPendingAudio).
    if (projection.playerActive) {
        _playerLit = true;
    } else if (projection.opponentActive) {
        _playerLit = false;
    }
    const std::pair<Label *, bool> lights[] {
        {_controls.playerTurn.get(), _playerLit == true},
        {_controls.opponentTurn.get(), _playerLit == false},
    };
    for (const auto &[light, lit] : lights) {
        light->setTextMessage("");
        light->setVisible(lit || tsl);
        light->setBorderFill(lit ? turnLightTexture(tsl) : (tsl ? "pz_playerliteoff" : ""));
    }

    const bool controller = _gui->isForController() || _game.isControllerInUse();
    // KotOR gives End Turn the keyboard as each set starts, but a controller
    // has buttons for it and for Stand, and the hand the keyboard.
    if (session->match()) {
        const bool setUnderWay = projection.state == PazaakBoardState::PlayerTurn ||
                                 projection.state == PazaakBoardState::AwaitingOpponentPolicy;
        const bool setStarting = !_shownState || *_shownState == PazaakBoardState::SetComplete;
        if (!tsl && !controller && setUnderWay && setStarting) {
            _gui->setActiveControl(*_controls.endTurn);
        }
        _shownState = projection.state;
    }

    for (size_t i = 0; i < kBoardSize; ++i) {
        setBoardSlot(
            *_controls.playerBoardButtons[i],
            *_controls.playerBoardLabels[i],
            projection.playerBoard[i],
            projection.playerStood,
            tsl);
        setBoardSlot(
            *_controls.opponentBoardButtons[i],
            *_controls.opponentBoardLabels[i],
            projection.opponentBoard[i],
            projection.opponentStood,
            tsl);
    }
    // Every switch control is hidden and cleared first, then only the controls
    // belonging to the cards actually holding them are turned back on. Because
    // this runs on every refresh, no control can survive a card being played, a
    // turn ending, a stand, a set or match transition, or a screen reopen, and a
    // control can never leak from one hand slot onto another.
    bool anyFlipShown = false;
    bool anyChangeShown = false;
    for (size_t i = 0; i < kHandSize; ++i) {
        if (_controls.flip[i]) {
            _controls.flip[i]->setVisible(false);
            _controls.flip[i]->setDisabled(true);
            _controls.flip[i]->setSelected(false);
            _controls.flip[i]->setBorderFill("");
            _controls.flip[i]->setTextMessage("");
        }
        if (_controls.change[i]) {
            _controls.change[i]->setVisible(false);
            _controls.change[i]->setDisabled(true);
            _controls.change[i]->setSelected(false);
            _controls.change[i]->setBorderFill("");
            _controls.change[i]->setTextMessage("");
        }
    }

    for (size_t i = 0; i < kHandSize; ++i) {
        const PazaakHandSlot &player = projection.playerHand[i];
        std::string playerText = player.definition
                                     ? cardText(*player.definition, player.selectedSign, player.selectedValue)
                                     : "";
        if (player.occupied && !player.used && player.definition) {
            setCardFace(
                *_controls.playerHandButtons[i],
                *_controls.playerHandLabels[i],
                handCardTexture(*player.definition, player.selectedSign, tsl),
                playerText,
                player.playable,
                tsl);
            // The hand dims but while the player may play from it.
            setCardDimmed(*_controls.playerHandButtons[i], !player.playable);
        } else {
            clearCard(
                *_controls.playerHandButtons[i],
                *_controls.playerHandLabels[i]);
        }
        const bool held = isHeld(player);
        _controls.playerHandButtons[i]->setDraggable(held);

        // Only a sign-selectable card carries a sign switch; fixed cards and the
        // non-switchable specials (Double, both flips, Tiebreaker) carry none.
        // The switches stay on whoever's turn it is.
        if (held &&
            player.definition->behavior() == CardBehavior::SignSelectable &&
            _controls.flip[i]) {
            _controls.flip[i]->setVisible(true);
            _controls.flip[i]->setDisabled(false);
            _controls.flip[i]->setBorderFill(
                player.selectedSign == CardSign::Positive ? "pazflip" : "pazflip2");
            anyFlipShown = true;
        }
        // Only a Value Change card carries a value switch.
        if (held && player.definition->isValueSelectable() && _controls.change[i]) {
            _controls.change[i]->setVisible(true);
            _controls.change[i]->setDisabled(false);
            anyChangeShown = true;
        }

        const PazaakHandSlot &opponent = projection.opponentHand[i];
        if (opponent.occupied && !opponent.used && opponent.hidden) {
            _controls.opponentHandButtons[i]->setBorderFill(cardBackTexture(tsl));
            _controls.opponentHandButtons[i]->setHilightFill("");
            _controls.opponentHandButtons[i]->setSelected(false);
            _controls.opponentHandButtons[i]->setTextMessage("");
            _controls.opponentHandButtons[i]->setDisabled(true);
            _controls.opponentHandLabels[i]->setTextMessage("");
            _controls.opponentHandLabels[i]->setVisible(false);
        } else {
            clearCard(
                *_controls.opponentHandButtons[i],
                *_controls.opponentHandLabels[i]);
        }
    }

    // The switch legends and icons are authored artwork, so they are only shown
    // or hidden alongside their controls and never have text written into them.
    if (_controls.flipLegend) {
        _controls.flipLegend->setVisible(anyFlipShown);
    }
    if (_controls.flipIcon) {
        _controls.flipIcon->setVisible(anyFlipShown);
    }
    if (_controls.changeLegend) {
        _controls.changeLegend->setVisible(anyChangeShown);
    }
    if (_controls.changeIcon) {
        _controls.changeIcon->setVisible(anyChangeShown);
    }

    // All six markers are assigned deterministically on every refresh: the lit
    // texture for a won set, the unlit texture otherwise. This never relies on
    // an authored default, so unearned markers can never go missing and a stale
    // win from a previous match cannot persist into a new one.
    for (size_t i = 0; i < kSetWinsForMatch; ++i) {
        bool playerWon = i < projection.playerSetWins;
        bool opponentWon = i < projection.opponentSetWins;
        _controls.playerScores[i]->setBorderFill(pipTexture(playerWon, tsl));
        _controls.opponentScores[i]->setBorderFill(pipTexture(opponentWon, tsl));
        _controls.playerScores[i]->setTextMessage("");
        _controls.opponentScores[i]->setTextMessage("");
        _controls.playerScores[i]->setVisible(true);
        _controls.opponentScores[i]->setVisible(true);
    }

    // The card a controller is on stays lit, and once it is played the next
    // is.
    const auto slot = keyboardSlot(*_gui, _controls.playerHandButtons);
    if (_game.isControllerInUse() || (_gui->isForController() && (slot || !_gui->activeControl()))) {
        const auto card = slot && isHeld(projection.playerHand[*slot]) ? slot : nextHeldCard(false);
        if (card) {
            _gui->selectActiveControl(*_controls.playerHandButtons[*card]);
            _controls.playerHandButtons[*card]->setSelected(true);
        } else {
            _gui->clearActiveControl();
        }
    }

    _controls.endTurn->setDisabled(!projection.canEndTurn);
    _controls.stand->setDisabled(!projection.canStand);
    colorActionButton(*_controls.endTurn, _endTurnFlash);
    colorActionButton(*_controls.stand, _standFlash);
    playPendingAudio();
}

void PazaakBoardGUI::update(float dt) {
    GameGUI::update(dt);
    const std::pair<Button *, Flash *> flashes[] {
        {_controls.endTurn.get(), &_endTurnFlash},
        {_controls.stand.get(), &_standFlash},
    };
    for (const auto &[button, flash] : flashes) {
        if (button && flash->remaining >= 0.0f) {
            flash->remaining -= dt;
            colorActionButton(*button, *flash);
        }
    }
}

void PazaakBoardGUI::startFlash(Flash &flash, const glm::vec3 &color) {
    flash.remaining = kFlashDuration;
    flash.color = color;
}

// While it flashes, the button's colour swings between the dim colour and
// the flash's; after, it is the enabled or dim colour.
void PazaakBoardGUI::colorActionButton(Button &button, const Flash &flash) {
    const bool tsl = _game.isTSL();
    if (flash.remaining < 0.0f) {
        setActionColor(button, actionColor(!button.isDisabled(), tsl), tsl);
        return;
    }
    const float blend = (std::sin(flash.remaining * kFlashRate) + 1.0f) * 0.5f;
    setActionColor(button, actionColor(false, tsl) * (1.0f - blend) + flash.color * blend, tsl);
}

// KotOR flashes Stand red when the opponent stands, TSL only clicks. Both
// flash End Turn red when the opponent ends its turn.
void PazaakBoardGUI::showOpponentEvent(PazaakOpponentEvent event) {
    auto &sounds = _services.game.guiSounds;
    if (event == PazaakOpponentEvent::Stand) {
        if (!_game.isTSL()) {
            startFlash(_standFlash, kColorRed);
        }
        sounds.play(sounds.getOnClick());
    } else if (event == PazaakOpponentEvent::EndTurn) {
        startFlash(_endTurnFlash, kColorRed);
        sounds.play(sounds.getOnClick());
    }
}

void PazaakBoardGUI::playPendingAudio() {
    auto session = _game.pazaakSession();
    if (!session) {
        return;
    }
    const auto events = session->takePresentationEvents();
    // The tutorial's help comes before a set's result.
    _game.notePazaakTutorial(events);
    for (const PazaakPresentationEvent &event : events) {
        if (const char *resRef = pazaakAudioResRef(event.type)) {
            playAudio(resRef);
        }
        if (event.bust) {
            playAudio("mgs_warnbust");
        }
        // KotOR flashes Stand as the player's draw makes the player stand.
        if (event.stood && event.participant == Participant::One && !_game.isTSL()) {
            startFlash(_standFlash, kFlashCyan);
            colorActionButton(*_controls.stand, _standFlash);
        }
        if (auto strRef = pazaakResultStrRef(event.type)) {
            _game.showPazaakResult(*strRef);
        }
    }
}

void PazaakBoardGUI::playAudio(const std::string &resRef) {
    try {
        auto clip = _services.resource.audioClips.get(resRef);
        if (!clip) {
            warn("Pazaak audio cue is unavailable: " + resRef, LogChannel::Resources);
            return;
        }
        auto source = playInterfaceSound(_services.audio.mixer, std::move(clip));
        if (!source) {
            warn("Pazaak audio cue failed to start: " + resRef, LogChannel::Resources);
            return;
        }
        _audioSource = std::move(source);
    } catch (const std::exception &e) {
        warn(
            "Pazaak audio cue failed to load: " +
                resRef +
                " (" +
                e.what() +
                ")",
            LogChannel::Resources);
    }
}

} // namespace game

} // namespace reone
