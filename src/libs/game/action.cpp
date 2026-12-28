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

#include "reone/game/action.h"

#include <algorithm>

#include "reone/game/action/castspell.h"
#include "reone/game/action/movetoobject.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/attack.h"
#include "reone/game/d20/spell.h"
#include "reone/game/object.h"
#include "reone/system/logutil.h"

namespace reone {

namespace game {

void Action::requireRuntimeObject(const std::shared_ptr<Object> &object) {
    if (object) {
        _runtimeDependencies.emplace_back(object);
    }
}

bool Action::runtimeDependenciesLive() const {
    return std::all_of(
        _runtimeDependencies.begin(),
        _runtimeDependencies.end(),
        [](const auto &reference) { return reference.resolve() != nullptr; });
}

void Action::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    warn("Action execution not implemented: " + std::to_string(static_cast<int>(_type)), LogChannel::Game);
    complete();
}

uint32_t Action::serializedActionId() const {
    if (_savedAction) {
        return _savedAction->actionId;
    }
    auto type = SavedActionType::Invalid;
    switch (_type) {
    case ActionType::MoveToPoint:
    case ActionType::MoveToLocation:
        type = SavedActionType::MoveToPoint;
        break;
    case ActionType::MoveAwayFromObject:
        type = SavedActionType::MoveAwayFromObject;
        break;
    case ActionType::JumpToLocation:
        type = SavedActionType::JumpToLocation;
        break;
    case ActionType::SpeakString:
        type = SavedActionType::SpeakString;
        break;
    case ActionType::ResumeConversation:
        type = SavedActionType::ResumeConversation;
        break;
    case ActionType::SpeakStringByStrRef:
        type = SavedActionType::SpeakStringByStrRef;
        break;
    case ActionType::GiveItem:
        type = SavedActionType::GiveItem;
        break;
    case ActionType::TakeItem:
        type = SavedActionType::TakeItem;
        break;
    case ActionType::MoveAwayFromLocation:
        type = SavedActionType::MoveAwayFromLocation;
        break;
    case ActionType::JumpToObject:
        type = SavedActionType::JumpToObject;
        break;
    case ActionType::OrientCamera:
        type = SavedActionType::OrientCamera;
        break;
    case ActionType::Drive:
        type = SavedActionType::Drive;
        break;
    case ActionType::Appear:
        type = SavedActionType::Appear;
        break;
    case ActionType::BarkString:
        type = SavedActionType::BarkString;
        break;
    case ActionType::SurrenderToEnemies:
        type = SavedActionType::SurrenderToEnemies;
        break;
    case ActionType::DoorSaber:
        type = SavedActionType::DoorSaber;
        break;
    case ActionType::PlayAnimation:
        type = SavedActionType::PlayAnimation;
        break;
    case ActionType::EquipItem:
        type = SavedActionType::EquipItem;
        break;
    case ActionType::UnequipItem:
        type = SavedActionType::UnequipItem;
        break;
    case ActionType::AttackObject:
        type = SavedActionType::AttackObject;
        break;
    case ActionType::UseFeat:
        // A physical attack feat is an attack; any other feat use is no
        // command a save represents.
        if (isPhysicalAttackFeat(static_cast<const UseFeatAction &>(*this).feat())) {
            type = SavedActionType::AttackObject;
        }
        break;
    case ActionType::CastSpellAtObject:
    case ActionType::CastSpellAtLocation:
        // An item use is queued as its own command, apart from a cast.
        type = static_cast<const CastSpellAction &>(*this).item() ? SavedActionType::ItemCastSpell
                                                                  : SavedActionType::CastSpell;
        break;
    case ActionType::MoveToObject:
        type = static_cast<const MoveToObjectAction &>(*this).usesPointPath() ? SavedActionType::MoveToPoint : SavedActionType::MoveToObject;
        break;
    case ActionType::PickUpItem:
        type = SavedActionType::PickUpItem;
        break;
    case ActionType::PutDownItem:
        type = SavedActionType::PutDownItem;
        break;
    case ActionType::OpenDoor:
        type = SavedActionType::OpenDoor;
        break;
    case ActionType::CloseDoor:
        type = SavedActionType::CloseDoor;
        break;
    case ActionType::PlaySound:
        type = SavedActionType::PlaySound;
        break;
    case ActionType::StartConversation:
        type = SavedActionType::StartConversation;
        break;
    case ActionType::Wait:
        type = SavedActionType::Wait;
        break;
    case ActionType::DoCommand:
        type = SavedActionType::DoCommand;
        break;
    case ActionType::RandomWalk:
        type = SavedActionType::RandomWalk;
        break;
    case ActionType::OpenLock:
        type = SavedActionType::OpenLock;
        break;
    case ActionType::Lock:
        type = SavedActionType::Lock;
        break;
    case ActionType::OpenContainer:
        type = SavedActionType::OpenContainer;
        break;
    case ActionType::Follow:
        type = SavedActionType::Follow;
        break;
    case ActionType::ForceFollowObject:
        type = SavedActionType::FollowCheck;
        break;
    case ActionType::FollowLeader:
        type = SavedActionType::FollowLeader;
        break;
    case ActionType::FollowOwner:
        type = SavedActionType::FollowOwner;
        break;
    default:
        break;
    }
    return static_cast<uint32_t>(type);
}

std::optional<int> scriptActionNumber(uint32_t actionId, bool tsl) {
    switch (static_cast<SavedActionType>(actionId)) {
    case SavedActionType::MoveToPoint:
        return 0;
    case SavedActionType::PickUpItem:
        return 1;
    case SavedActionType::PutDownItem:
        return 2;
    case SavedActionType::AttackObject:
        return 3;
    case SavedActionType::CastSpell:
        return 4;
    case SavedActionType::OpenDoor:
        return 5;
    case SavedActionType::CloseDoor:
        return 6;
    case SavedActionType::StartConversation:
        return 7;
    case SavedActionType::DisarmMine:
        return 8;
    case SavedActionType::RecoverMine:
        return 9;
    case SavedActionType::FlagMine:
        return 10;
    case SavedActionType::ExamineMine:
        return 11;
    case SavedActionType::SetMine:
        return 12;
    case SavedActionType::Wait:
        return 36;
    case SavedActionType::OpenLock:
        return 13;
    case SavedActionType::Lock:
        return 14;
    case SavedActionType::OpenContainer:
        return 15;
    case SavedActionType::AnimalEmpathy:
        return 16;
    case SavedActionType::Rest:
        return 17;
    case SavedActionType::Taunt:
        return 18;
    case SavedActionType::ItemCastSpell:
        return 19;
    case SavedActionType::Counterspell:
        return 31;
    case SavedActionType::PickPocket:
        return 34;
    case SavedActionType::Follow:
        return 35;
    case SavedActionType::Heal:
        return 33;
    case SavedActionType::FollowLeader:
        return 38;
    case SavedActionType::CombatDispatch:
        return 39;
    default:
        break;
    }
    if (!tsl) {
        return std::nullopt;
    }
    // The commands TSL adds.
    static constexpr uint32_t kFirstTSLAction = 67;
    if (actionId < kFirstTSLAction || actionId > static_cast<uint32_t>(SavedActionType::SwitchWeapons)) {
        return std::nullopt;
    }
    static constexpr int kFirstTSLScriptAction = 40;
    return kFirstTSLScriptAction + static_cast<int>(actionId - kFirstTSLAction);
}

bool isHostileAction(Action &action) {
    switch (action.type()) {
    case ActionType::AttackObject:
        return true;
    case ActionType::UseFeat:
        return isPhysicalAttackFeat(static_cast<UseFeatAction &>(action).feat());
    case ActionType::CastSpellAtObject:
    case ActionType::CastSpellAtLocation: {
        // Of the casts, only a hostile item use puts its user in combat.
        auto &cast = static_cast<CastSpellAction &>(action);
        return cast.item().has_value() && cast.spell()->hostile;
    }
    default:
        break;
    }
    return false;
}

const char *actionTypeName(ActionType type) {
    switch (type) {
    case ActionType::MoveToPoint:
        return "MoveToPoint";
    case ActionType::PickUpItem:
        return "PickUpItem";
    case ActionType::DropItem:
        return "DropItem";
    case ActionType::AttackObject:
        return "AttackObject";
    case ActionType::CastSpell:
        return "CastSpell";
    case ActionType::OpenDoor:
        return "OpenDoor";
    case ActionType::CloseDoor:
        return "CloseDoor";
    case ActionType::DialogObject:
        return "DialogObject";
    case ActionType::DisableTrap:
        return "DisableTrap";
    case ActionType::RecoverTrap:
        return "RecoverTrap";
    case ActionType::FlagTrap:
        return "FlagTrap";
    case ActionType::ExamineTrap:
        return "ExamineTrap";
    case ActionType::SetTrap:
        return "SetTrap";
    case ActionType::OpenLock:
        return "OpenLock";
    case ActionType::Lock:
        return "Lock";
    case ActionType::UseObject:
        return "UseObject";
    case ActionType::AnimalEmpathy:
        return "AnimalEmpathy";
    case ActionType::Rest:
        return "Rest";
    case ActionType::Taunt:
        return "Taunt";
    case ActionType::ItemCastSpell:
        return "ItemCastSpell";
    case ActionType::CounterSpell:
        return "CounterSpell";
    case ActionType::Heal:
        return "Heal";
    case ActionType::PickPocket:
        return "PickPocket";
    case ActionType::Follow:
        return "Follow";
    case ActionType::Wait:
        return "Wait";
    case ActionType::Sit:
        return "Sit";
    case ActionType::FollowLeader:
        return "FollowLeader";
    case ActionType::FollowOwner:
        return "FollowOwner";
    case ActionType::DoCommand:
        return "DoCommand";
    case ActionType::StartConversation:
        return "StartConversation";
    case ActionType::PauseConversation:
        return "PauseConversation";
    case ActionType::ResumeConversation:
        return "ResumeConversation";
    case ActionType::MoveToObject:
        return "MoveToObject";
    case ActionType::OpenContainer:
        return "OpenContainer";
    case ActionType::JumpToObject:
        return "JumpToObject";
    case ActionType::JumpToLocation:
        return "JumpToLocation";
    case ActionType::RandomWalk:
        return "RandomWalk";
    case ActionType::MoveToLocation:
        return "MoveToLocation";
    case ActionType::MoveAwayFromObject:
        return "MoveAwayFromObject";
    case ActionType::EquipItem:
        return "EquipItem";
    case ActionType::UnequipItem:
        return "UnequipItem";
    case ActionType::SpeakString:
        return "SpeakString";
    case ActionType::PlayAnimation:
        return "PlayAnimation";
    case ActionType::CastSpellAtObject:
        return "CastSpellAtObject";
    case ActionType::GiveItem:
        return "GiveItem";
    case ActionType::TakeItem:
        return "TakeItem";
    case ActionType::ForceFollowObject:
        return "ForceFollowObject";
    case ActionType::CastSpellAtLocation:
        return "CastSpellAtLocation";
    case ActionType::SpeakStringByStrRef:
        return "SpeakStringByStrRef";
    case ActionType::UseFeat:
        return "UseFeat";
    case ActionType::UseSkill:
        return "UseSkill";
    case ActionType::UseTalentOnObject:
        return "UseTalentOnObject";
    case ActionType::UseTalentAtLocation:
        return "UseTalentAtLocation";
    case ActionType::MoveAwayFromLocation:
        return "MoveAwayFromLocation";
    case ActionType::SurrenderToEnemies:
        return "SurrenderToEnemies";
    case ActionType::BarkString:
        return "BarkString";
    case ActionType::SwitchWeapons:
        return "SwitchWeapons";
    case ActionType::PutDownItem:
        return "PutDownItem";
    case ActionType::CombatDispatch:
        return "CombatDispatch";
    case ActionType::CombatStance:
        return "CombatStance";
    case ActionType::Appear:
        return "Appear";
    case ActionType::DoorSaber:
        return "DoorSaber";
    case ActionType::ChangeFacing:
        return "ChangeFacing";
    case ActionType::OrientCamera:
        return "OrientCamera";
    case ActionType::PlaySound:
        return "PlaySound";
    case ActionType::Drive:
        return "Drive";
    case ActionType::Invalid:
        return "Invalid";
    case ActionType::QueueEmpty:
        return "QueueEmpty";
    }
    return "Unknown";
}

} // namespace game

} // namespace reone
