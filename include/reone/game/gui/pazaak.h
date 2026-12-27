/*
 * Copyright (c) 2026 The reone project contributors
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
#include "../pazaaksession.h"

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"

#include <array>
#include <optional>

namespace reone {

namespace game {

const char *pazaakAudioResRef(PazaakPresentationEventType event);
std::optional<int> pazaakResultStrRef(PazaakPresentationEventType event);

class PazaakWagerGUI : public GameGUI {
public:
    PazaakWagerGUI(Game &game, ServicesView &services);

    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void refresh();

private:
    struct Controls {
        std::shared_ptr<gui::Button> less;
        std::shared_ptr<gui::Button> more;
        std::shared_ptr<gui::Button> quit;
        std::shared_ptr<gui::Button> wager;
        std::shared_ptr<gui::Label> maximum;
        std::shared_ptr<gui::Label> wagerValue;
    };

    Controls _controls;
    // The arrow button the pointer is over, and the one held down.
    std::shared_ptr<gui::Button> _hoveredStep;
    std::shared_ptr<gui::Button> _heldStep;
    float _stepRepeatIn {0.0f};

    void onGUILoaded() override;
    void stepWager(bool more);
};

class PazaakSetupGUI : public GameGUI {
public:
    PazaakSetupGUI(Game &game, ServicesView &services);

    bool handle(const input::Event &event) override;
    void refresh();
    /** Gives the keyboard to the first available card. */
    void placeKeyboard();

private:
    struct Controls {
        std::shared_ptr<gui::Button> accept;
        std::shared_ptr<gui::Button> cancel;
        std::shared_ptr<gui::Button> clear;
        std::shared_ptr<gui::Label> help;
        /** What a controller's North does to the lit card, in a layout made for one. */
        std::shared_ptr<gui::Label> cardAction;
        std::array<std::shared_ptr<gui::Button>, 24> availableButtons;
        std::array<std::shared_ptr<gui::Label>, 24> availableLabels;
        std::array<std::shared_ptr<gui::Label>, 24> availableCounts;
        std::array<std::shared_ptr<gui::Button>, pazaak::kSideDeckSize> chosenButtons;
        std::array<std::shared_ptr<gui::Label>, pazaak::kSideDeckSize> chosenLabels;
    };

    Controls _controls;
    std::optional<size_t> _selectedAvailable;
    /** The available card that held the keyboard before a chosen one took it. */
    size_t _lastAvailable {0};

    void onGUILoaded() override;
    /** Gives the keyboard to the available card that last held it. */
    void turnToAvailable();
    /** Gives the keyboard to the last chosen card, or with none chosen to an available one. */
    void turnToChosen();
    /** Links the cards' arrow keys as the game does. */
    void linkCardMoves();
    void describeCard(std::optional<size_t> collectionIndex);
    /** Names what North does to the lit card, where the layout says so. */
    void nameCardAction(int strRef);
    /** A collection card dropped on a chosen slot takes that slot. */
    void dropAvailable(size_t collectionIndex);
    /**
     * A chosen card dropped on another chosen slot changes places with it,
     * and one dropped on the collection goes back to it.
     */
    void dropChosen(size_t chosenIndex);
    /** The chosen slot under the pointer, filled or not. */
    std::optional<size_t> chosenSlotUnderPointer() const;
};

class PazaakBoardGUI : public GameGUI {
public:
    PazaakBoardGUI(Game &game, ServicesView &services);

    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void refresh();
    /** Flashes and clicks for the opponent's stand or end of turn. */
    void showOpponentEvent(PazaakOpponentEvent event);

private:
    struct Controls {
        std::shared_ptr<gui::Button> endTurn;
        std::shared_ptr<gui::Button> stand;
        std::shared_ptr<gui::Button> forfeit;
        // Per-hand-slot sign switch, and its authored legend/icon.
        std::array<std::shared_ptr<gui::Button>, pazaak::kHandSize> flip;
        std::shared_ptr<gui::Label> flipLegend;
        std::shared_ptr<gui::Label> flipIcon;
        // Per-hand-slot KotOR II Value Change switch (optional; absent in KotOR I).
        std::array<std::shared_ptr<gui::Button>, pazaak::kHandSize> change;
        std::shared_ptr<gui::Label> changeLegend;
        std::shared_ptr<gui::Label> changeIcon;
        std::array<std::shared_ptr<gui::Button>, pazaak::kBoardSize> opponentBoardButtons;
        std::array<std::shared_ptr<gui::Label>, pazaak::kBoardSize> opponentBoardLabels;
        std::array<std::shared_ptr<gui::Button>, pazaak::kHandSize> opponentHandButtons;
        std::array<std::shared_ptr<gui::Label>, pazaak::kHandSize> opponentHandLabels;
        std::array<std::shared_ptr<gui::Button>, pazaak::kBoardSize> playerBoardButtons;
        std::array<std::shared_ptr<gui::Label>, pazaak::kBoardSize> playerBoardLabels;
        std::array<std::shared_ptr<gui::Button>, pazaak::kHandSize> playerHandButtons;
        std::array<std::shared_ptr<gui::Label>, pazaak::kHandSize> playerHandLabels;
        std::array<std::shared_ptr<gui::Label>, pazaak::kSetWinsForMatch> opponentScores;
        std::array<std::shared_ptr<gui::Label>, pazaak::kSetWinsForMatch> playerScores;
        std::shared_ptr<gui::Label> opponentName;
        std::shared_ptr<gui::Label> opponentTotal;
        std::shared_ptr<gui::Label> opponentTurn;
        std::shared_ptr<gui::Label> playerName;
        std::shared_ptr<gui::Label> playerTotal;
        std::shared_ptr<gui::Label> playerTurn;
    };

    // End Turn or Stand flashing from the dim colour to its own, for the
    // time left.
    struct Flash {
        float remaining {-1.0f};
        glm::vec3 color {1.0f};
    };

    Controls _controls;
    Flash _endTurnFlash;
    Flash _standFlash;
    // The side whose turn light was lit last: true for the player.
    std::optional<bool> _playerLit;
    // The state the board showed last, to give End Turn the keyboard as a
    // set starts.
    std::optional<PazaakBoardState> _shownState;

    void onGUILoaded() override;
    void startFlash(Flash &flash, const glm::vec3 &color);
    /** Colours End Turn or Stand as enabled or not, or by its flash. */
    void colorActionButton(gui::Button &button, const Flash &flash);
    /** The card still held before or after the one that holds the keyboard, wrapping; the first or last when none does. */
    std::optional<size_t> nextHeldCard(bool previous) const;
    /** Whether a card still held has the keyboard; if none has, gives it to the first, if there is one. */
    bool turnToHand();
    void refreshAfterCommand(pazaak::ActionError error);
    /** Plays the hand card, asking first while the tutorial asks. */
    void playHandCard(size_t handIndex);
    /**
     * Turns the hand card's sign, for a card whose sign can be chosen.
     * @return whether it turned
     */
    bool flipHandCard(size_t handIndex);
    /**
     * Leaves a set both sides ended on nine cards, or asks whether to
     * forfeit.
     * @return whether it left or asked
     */
    bool leaveOrForfeit();
    void playPendingAudio();
    void playAudio(const std::string &resRef);
};

} // namespace game

} // namespace reone
