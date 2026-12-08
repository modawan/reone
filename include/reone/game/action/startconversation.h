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

#include <optional>

#include "reone/resource/types.h"

#include "../action.h"
#include "../globalfade.h"

namespace reone {

namespace game {

class Creature;

class StartConversationAction : public Action {
public:
    StartConversationAction(Game &game,
                            ServicesView &services,
                            std::shared_ptr<Object> objectToConverse,
                            std::string dialogResRef,
                            bool privateConversation = false,
                            resource::ConversationType conversationType = resource::ConversationType::Cinematic,
                            bool ignoreStartRange = false,
                            std::vector<std::string> namesToIgnore = {},
                            bool useLeader = false,
                            int barkX = -1,
                            int barkY = -1,
                            bool dontClearAllActions = false) :
        Action(game, services, ActionType::StartConversation),
        _objectToConverse(std::move(objectToConverse)),
        _dialogResRef(std::move(dialogResRef)),
        _privateConversation(privateConversation),
        _conversationType(conversationType),
        _ignoreStartRange(ignoreStartRange),
        _namesToIgnore(std::move(namesToIgnore)),
        _useLeader(useLeader),
        _barkX(barkX),
        _barkY(barkY),
        _dontClearAllActions(dontClearAllActions) {
        requireRuntimeObject(_objectToConverse);
    }

    static bool classof(Action *from) {
        return from->type() == ActionType::StartConversation;
    }

    void execute(std::shared_ptr<Action> self, Object &actor, float dt) override;
    bool cancel(std::shared_ptr<Action> self, Object &actor) override;
    void onQueued(Object &actor) override;
    void admit();

    std::optional<SavedActionRecord> saveFacingState() const override;
    /**
     * A saved StartConversation command, with whether its speaker has set off
     * toward the partner and the leader whose place the player character
     * takes; none once the one talked to is gone, or when the dialog name or
     * the private flag is not one a command carries.
     */
    static std::shared_ptr<Action> restore(const SavedActionRecord &record, Game &game);

    bool isStartRangeIgnored() const { return _ignoreStartRange; }

    const std::string &dialogResRef() const { return _dialogResRef; }
    const std::shared_ptr<Object> &target() const { return _objectToConverse; }
    bool isPrivateConversation() const { return _privateConversation; }

private:
    std::shared_ptr<Object> _objectToConverse;
    std::string _dialogResRef;
    bool _privateConversation;
    resource::ConversationType _conversationType;
    bool _ignoreStartRange;
    std::vector<std::string> _namesToIgnore;
    bool _useLeader;
    int _barkX;
    int _barkY;
    bool _dontClearAllActions;
    bool _admitted {false};
    GlobalFade::DialogTicket _fadeDialog;
    /**
     * The leader whose place the player character takes as a party member
     * hands this conversation to it.
     */
    std::shared_ptr<Creature> _transferredFrom;
    /**
     * The player's input is shut off for this hand-off, until it is taken
     * over or ends. Not saved: a load gives the input back.
     */
    bool _holdsPlayerInput {false};
    /** Whether the speaker has set off toward the partner. */
    bool _approaching {false};
    /**
     * The point of the walk under way, halfway from where the speaker set out
     * to the partner's use point, or that use point when no path leads
     * halfway. Not saved: a restored approach sets out afresh unless the
     * partner is within ten metres.
     */
    std::optional<glm::vec3> _walkPoint;
    /** The range the walk under way closes to: the partner's use range and a metre. */
    float _walkRange {0.0f};
    /** No way to the partner at all: the request ends. */
    bool _unreachable {false};

    /** Brings the speaker close enough to its partner; true once it is. */
    bool approach(Creature &speaker, float dt);
    /** A party member other than the player character hands its conversation to it. */
    bool handsOffToPlayer(const std::shared_ptr<Object> &actor) const;
    /** The party stops and the player character, revived if it is down, is given the conversation. */
    void handOffToPlayer();
    /**
     * The player character takes the conversation over in the leader's place,
     * facing the one talked to, and takes the lead; false while the screen
     * still fades.
     */
    bool takeOverFromLeader(Object &actor);
    /** Gives the player's input back if this hand-off shut it off. */
    void releasePlayerInput();
};

} // namespace game

} // namespace reone
