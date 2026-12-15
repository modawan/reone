/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include "pazaak.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace reone {

namespace game {

enum class PazaakFlowScreen {
    Wager,
    Setup,
    Board,
};

enum class PazaakCompletedResult {
    PlayerWon,
    OpponentWon,
    PlayerForfeited,
};

enum class PazaakBoardState {
    PlayerTurn,
    AwaitingOpponentPolicy,
    SetComplete,
    MatchComplete,
    UnresolvedBothNine,
};

enum class PazaakOpponentEvent {
    None,
    Draw,
    PlayerDraw,
    PlayHandCard,
    EndTurn,
    Stand,
};

enum class PazaakPresentationEventType {
    TurnStarted,
    MainDeckDrawn,
    HandCardPlayed,
    PlayerSetWon,
    PlayerSetLost,
    SetTied,
    PlayerMatchWon,
    PlayerMatchLost,
};

struct PazaakPresentationEvent {
    PazaakPresentationEventType type;
    std::optional<pazaak::Participant> participant;
    /** A main-deck draw took the drawer's total past 20. */
    bool bust {false};
    /** A main-deck draw made the drawer stand. */
    bool stood {false};
};

struct PazaakCollectionCard {
    pazaak::CardDefinition definition;
    size_t copies {0};
    int persistentId {-1};
};

struct PazaakBoardSlot {
    bool occupied {false};
    int value {0};
    pazaak::PlayedCardSource source {pazaak::PlayedCardSource::MainDeck};
    std::optional<pazaak::CardBehavior> behavior;
};

struct PazaakHandSlot {
    bool occupied {false};
    bool hidden {false};
    bool used {false};
    bool playable {false};
    std::optional<pazaak::CardDefinition> definition;
    pazaak::CardSign selectedSign {pazaak::CardSign::Positive};
    // Signed committed value for a ValueChange card: one of +1, +2, -1, -2.
    int selectedValue {1};
};

struct PazaakBoardProjection {
    std::array<PazaakBoardSlot, pazaak::kBoardSize> playerBoard;
    std::array<PazaakBoardSlot, pazaak::kBoardSize> opponentBoard;
    std::array<PazaakHandSlot, pazaak::kHandSize> playerHand;
    std::array<PazaakHandSlot, pazaak::kHandSize> opponentHand;
    std::string playerName;
    std::string opponentName;
    int playerTotal {0};
    int opponentTotal {0};
    uint8_t playerSetWins {0};
    uint8_t opponentSetWins {0};
    bool playerActive {false};
    bool opponentActive {false};
    bool playerStood {false};
    bool opponentStood {false};
    bool canEndTurn {false};
    bool canStand {false};
    PazaakBoardState state {PazaakBoardState::PlayerTurn};
    pazaak::SetResult setResult {pazaak::SetResult::InProgress};

    bool operator==(const PazaakBoardProjection &other) const;
};

struct PazaakSessionParams {
    int opponentDeck {0};
    std::string continuationScript;
    int maximumWager {0};
    bool tutorialRequested {false};
    uint32_t opponentId {0};
    std::string playerName;
    std::string opponentName;
    int availableCredits {0};
    std::vector<PazaakCollectionCard> collection;
    std::vector<size_t> initialChosenCards;
    std::optional<pazaak::SideDeck> opponentSideDeck;
    float resultPresentationDuration {1.5f};
    bool paceAutomaticDraws {false};
    /**
     * After the player's draw or hand card, the player stands when the
     * opponent has stood and the player is ahead, both under 20.
     */
    bool standWhenAhead {false};
};

class PazaakSession {
public:
    using HandSelector = std::function<pazaak::HandSelection(const pazaak::SideDeck &)>;
    using MainDeckFactory = std::function<pazaak::MainDeck()>;
    using FirstParticipantSelector = std::function<pazaak::Participant(size_t setIndex)>;

    PazaakSession(
        PazaakSessionParams params,
        HandSelector playerHandSelector,
        HandSelector opponentHandSelector,
        MainDeckFactory mainDeckFactory,
        FirstParticipantSelector firstParticipantSelector = {});

    /** Development-only card pool; TSL adds its special cards. It does not read or change the inventory. */
    static std::vector<PazaakCollectionCard> makeDebugCollection(bool tsl);
    /** Development-only opponent side deck; it does not change the saved inventory. */
    static pazaak::SideDeck makeDebugOpponentSideDeck(bool tsl);
    /** A fixed selection from the TSL debug collection covering every special-card family. */
    static std::vector<size_t> specialCardShowcaseSelection();

    PazaakFlowScreen screen() const { return _screen; }
    int opponentDeck() const { return _params.opponentDeck; }
    const std::string &continuationScript() const { return _params.continuationScript; }
    bool tutorialRequested() const { return _params.tutorialRequested; }
    uint32_t opponentId() const { return _params.opponentId; }
    const pazaak::SideDeck &opponentSideDeck() const { return *_params.opponentSideDeck; }

    int wager() const { return _wager; }
    int wagerLimit() const { return _wagerLimit; }
    /** The credits the player had when the session opened. */
    int availableCredits() const { return _params.availableCredits; }
    void increaseWager();
    void decreaseWager();
    bool confirmWager();

    const std::vector<PazaakCollectionCard> &collection() const { return _params.collection; }
    const std::vector<size_t> &chosenCards() const { return _chosenCards; }
    size_t remainingCopies(size_t collectionIndex) const;
    bool selectCard(size_t collectionIndex);
    bool removeChosenCard(size_t chosenIndex);
    /** Puts a copy of the collection card in place of the chosen card. */
    bool replaceChosenCard(size_t chosenIndex, size_t collectionIndex);
    /**
     * Swaps two chosen cards, or, when \p to lies past the chosen cards,
     * moves the card to the end.
     */
    bool moveChosenCard(size_t from, size_t to);
    void clearChosenCards();
    bool canConfirmSetup() const;
    bool confirmSetup();

    const pazaak::MatchState *match() const { return _match.get(); }
    PazaakBoardProjection boardProjection() const;
    bool selectPlayerCardSign(size_t handIndex, pazaak::CardSign sign);
    /// Sets the committed value of a ValueChange card; value must be +/-1 or +/-2.
    bool selectPlayerCardValue(size_t handIndex, int value);
    /// The four legal ValueChange states, in change-control order (+1, +2, -1, -2).
    static const std::array<int, 4> &valueChangeStates();
    pazaak::ActionError playPlayerHandCard(size_t handIndex);
    pazaak::ActionError endPlayerTurn();
    pazaak::ActionError standPlayer();
    /**
     * Gives the match up at once, on either participant's turn, while a set
     * is being played. The match ends lost, with no result to present.
     */
    bool forfeit();

    // Explicit development seam for deterministic integration tests.
    pazaak::ActionError applyOpponentCommand(const pazaak::Command &command);
    /**
     * Whether a paced step is due: the player's automatic draw, or the
     * opponent's draw or action, in a set being played.
     */
    bool opponentStepDue() const;
    PazaakOpponentEvent advanceOpponentEvent();
    bool advanceResultPresentation(float dt);
    /** Ends a pending result presentation now, as its full time passing would. */
    bool finishResultPresentation();
    /**
     * Ends the match while a set's result is presented, before the next set:
     * won when the player has won more sets than the opponent, otherwise
     * lost.
     */
    bool quitBetweenSets();
    std::vector<PazaakPresentationEvent> takePresentationEvents();

    const std::optional<PazaakCompletedResult> &completedResult() const { return _completedResult; }
    bool terminal() const;
    bool presentationPending() const { return _resultPresentationPending; }

private:
    PazaakSessionParams _params;
    HandSelector _playerHandSelector;
    HandSelector _opponentHandSelector;
    MainDeckFactory _mainDeckFactory;
    FirstParticipantSelector _firstParticipantSelector;
    PazaakFlowScreen _screen {PazaakFlowScreen::Setup};
    int _wager {0};
    int _wagerLimit {0};
    std::vector<size_t> _chosenCards;
    std::unique_ptr<pazaak::MatchState> _match;
    std::array<pazaak::CardSign, pazaak::kHandSize> _selectedSigns;
    std::array<int, pazaak::kHandSize> _selectedValues;
    size_t _setIndex {0};
    bool _resultPresentationPending {false};
    float _resultPresentationElapsed {0.0f};
    std::vector<PazaakPresentationEvent> _presentationEvents;
    std::optional<PazaakCompletedResult> _completedResult;

    static pazaak::HandSelection defaultHandSelection();

    pazaak::SideDeck chosenSideDeck() const;
    /**
     * The player's unused hand card at \p handIndex while a set is under way
     * on the board, whose sign or value can then be chosen; none otherwise.
     */
    std::optional<std::reference_wrapper<const pazaak::HandCard>> heldHandCard(size_t handIndex) const;
    pazaak::ActionError applyPlayerCommand(const pazaak::Command &command);
    pazaak::ActionError applyAcceptedCommand(const pazaak::Command &command);
    void beginResultPresentation();
    void queueTurnStarted(pazaak::Participant participant);
    std::optional<pazaak::PlayHandCardCommand> chooseOpponentHandCard() const;
    pazaak::Command chooseOpponentAction() const;
};

} // namespace game

} // namespace reone
