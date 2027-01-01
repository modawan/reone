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

#include <algorithm>
#include <cmath>
#include <limits>

#include "reone/game/action/changefacing.h"
#include "reone/game/action/drive.h"
#include "reone/game/action/follow.h"
#include "reone/game/action/followleader.h"
#include "reone/game/action/followowner.h"
#include "reone/game/action/jumptolocation.h"
#include "reone/game/action/jumptoobject.h"
#include "reone/game/action/moveawayfromlocation.h"
#include "reone/game/action/moveawayfromobject.h"
#include "reone/game/action/movetolocation.h"
#include "reone/game/action/movetoobject.h"
#include "reone/game/action/movetopoint.h"
#include "reone/game/action/randomwalk.h"
#include "reone/game/action/wait.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/object.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/savedruntime.h"
#include "reone/game/worldtime.h"

#include "commonactions.h"

namespace reone {

namespace game {

// A jump lands on the first safe spot within this distance of its destination.
static constexpr float kJumpSearchRadius = 20.0f;
// A forced move that runs out of time puts the mover down on its destination
// only when that spot itself is safe.
static constexpr float kForcedPointJumpRadius = 1.0f;
// A range check in front of an action aimed at a point counts the walker as
// in range up to this much beyond its range.
static constexpr float kRangeCheckSlack = 0.01f;
// A range check's eighth parameter, which it may leave out: its walk may end
// in a clear line.
static constexpr size_t kRangeCheckClearLineParameter = 7;

// Facing along a direction; a direction too short to have one faces along +x.
static float facingAlong(const glm::vec3 &direction) {
    static constexpr float kShortestDirection = 1e-9f;
    if (glm::length(direction) < kShortestDirection) {
        return facingAlong(glm::vec3(1.0f, 0.0f, 0.0f));
    }
    return -std::atan2(direction.x, direction.y);
}

// A jump onto a waypoint takes its facing. A jump to a door lands behind the
// door's closed-state use point nearest its back, twice the jumper's creature
// personal space further back, facing away from the door. A jump onto anything
// else lands on it facing along +x. The trail keeps the facing the jumper had
// before it jumped. Returns whether the jumper found a spot to land on.
static bool jumpToObject(Creature &jumper, Object &target, bool clearLine, Game &game) {
    glm::vec3 destination {target.position()};
    float facing;
    if (target.type() == ObjectType::Waypoint) {
        facing = target.getFacing();
    } else if (auto *door = dyn_cast<Door>(&target)) {
        const float doorFacing = door->getFacing();
        const glm::vec3 doorForward {-std::sin(doorFacing), std::cos(doorFacing), 0.0f};
        const float spacing = 2.0f * jumper.creaturePersonalSpace();
        destination = door->nearestActionPoint(door->position() - doorForward, true) - spacing * doorForward;
        facing = facingAlong(destination - door->position());
    } else {
        facing = facingAlong(glm::vec3(1.0f, 0.0f, 0.0f));
    }
    return jumpToPositionFacing(jumper, destination, facing, jumper.getFacing(), kJumpSearchRadius, clearLine, game);
}

MoveToObjectAction::MoveToObjectAction(
    Game &game, ServicesView &services, std::shared_ptr<Object> moveTo,
    bool run, float range, bool force, float timeout, bool pointPath, std::optional<float> checkRange,
    std::optional<ApproachFlags> approachFlags, std::optional<float> pathOffset) :
    Action(game, services, ActionType::MoveToObject),
    _moveTo(std::move(moveTo)),
    _run(run),
    _range(range),
    _force(force),
    _pointPath(pointPath),
    _timeout(timeout),
    _checkRange(checkRange),
    _approachFlags(approachFlags),
    _pathOffset(pathOffset) {
    requireRuntimeObject(_moveTo);
    if (_moveTo) {
        _forcedState.destination = _moveTo->position();
    }
}

MoveToObjectAction::MoveToObjectAction(
    Game &game, ServicesView &services, std::shared_ptr<Object> moveTo,
    bool run, float range, float timeout, ForcedState forcedState, bool force, SavedMoveCommand::Carried carried) :
    Action(game, services, ActionType::MoveToObject),
    _moveTo(std::move(moveTo)),
    _run(run),
    _range(range),
    _force(force),
    _pointPath(true),
    _timeout(timeout),
    _forcedState(std::move(forcedState)),
    _carried(carried) {
    requireRuntimeObject(_moveTo);
}

// The time, on the walker's own clock, a forced walk of \p timeout seconds,
// above zero, begun now runs out at. A forced walk whose timeout is not above
// zero has no deadline and walks as an ordinary walk; an endless one runs out
// at the last its saved day holds.
static uint64_t forcedWalkDeadline(const Game &game, const Object &walker, float timeout) {
    return getCalendarTimeAfter(game.activeTimeMilliseconds(walker), getWholeMilliseconds(timeout),
                                game.millisecondsPerWorldDay(), SavedMoveCommand::kLastExpiryDay);
}

// A move order ends a push or leap carrying the creature.
void MoveToObjectAction::onQueued(Object &actor) {
    if (auto *creature = dyn_cast<Creature>(&actor)) {
        creature->endForcedMove();
    }
}

void MoveToObjectAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    // Conversations owned by doors/placeables can queue creature actions on
    // those objects. Such actors have nothing to move, so discard safely.
    auto creatureActor = _game.getObjectById<Creature>(actor.id());
    if (!creatureActor) {
        complete();
        return;
    }
    // Moving to an object releases the mover's orientation lock.
    creatureActor->setOrientationLock(script::kObjectInvalid);

    // A door or placeable is walked to at the mover's use point for it. The
    // move sets out for the object with its range, takes the use point and
    // range the first time either differs, and keeps them from then on.
    const bool toUsePoint = _moveTo &&
                            (_moveTo->type() == ObjectType::Door || _moveTo->type() == ObjectType::Placeable);
    if (toUsePoint) {
        if (!_approach) {
            _approach = Creature::UseApproach {{_moveTo->position(), _range}};
        }
        _approach->follow(creatureActor->useRange(*_moveTo, false, _pathOffset));
    }
    auto destination = [&]() {
        return toUsePoint ? _approach->use.point : _moveTo->position();
    };

    if (isForced() && !_forcedState.active) {
        _forcedState.active = true;
        if (_moveTo) {
            _forcedState.destination = destination();
        }
        _forcedState.areaId = _game.module()->area()->id();
        _forcedState.expiryMilliseconds = forcedWalkDeadline(_game, actor, _timeout);
    }

    auto dest = _moveTo ? destination() : _forcedState.destination;

    if (isForced() && _forcedState.active) {
        bool expired =
            _game.activeTimeMilliseconds(actor) >= _forcedState.expiryMilliseconds;
        if (expired) {
            // Out of time, the mover jumps to the object as a jump to it does.
            jumpToObject(*creatureActor, *_moveTo, true, _game);
            creatureActor->stopWalking();
            complete();
            return;
        }
    }

    std::optional<std::reference_wrapper<const Object>> pathTarget;
    if (_moveTo) {
        pathTarget = *_moveTo;
    }
    // A walk to an object ends where the mover stands once it is within its
    // use range of the object, or, for a range check, near enough to it; then
    // any check is taken.
    const bool reached = creatureActor->walkToward(pathTarget, dest, _run, _range, dt, pathTarget,
                                                   _approachFlags && _approachFlags->clearLineWalk != 0, _pathOffset);
    if (!reached) {
        // No path leads any nearer the object (a locked room, off the
        // walkmesh): give up, as a walk to a point does, rather than planning
        // again every frame and holding the creature's queue for good. A
        // forced mover jumps to the object without waiting for its deadline.
        if (creatureActor->navigationFailed()) {
            if (isForced()) {
                jumpToObject(*creatureActor, *_moveTo, true, _game);
            }
            complete();
        }
        return;
    }
    if (_checkRange && _moveTo) {
        const float useRange = creatureActor->useRange(*_moveTo, false, _pathOffset).range;
        if (!creatureActor->isInUseRange(*_moveTo, std::max(0.0f, *_checkRange - useRange), _pathOffset)) {
            if (!_moveTo->spatialArea() && !isa<Creature>(*_moveTo)) {
                complete();
                return;
            }
            // A walk ended by a creature in the way, one the mover cannot get
            // round or whose ring holds the walk's end, ends the move where
            // the mover stands. Setting out again would meet the same creature
            // every frame and hold the rest of the queue for good: a script's
            // ActionResumeConversation behind the move, say. A forced move
            // carries on to its deadline and jumps instead.
            if (!_force && creatureActor->walkEndedAtCreature()) {
                complete();
                return;
            }
            // Short of the check, the mover sets out afresh for the current
            // use point with the move's range.
            if (toUsePoint) {
                _approach = Creature::UseApproach {creatureActor->useRange(*_moveTo)};
                _approach->use.range = _range;
            }
            return;
        }
    }
    complete();
}

// A forced walk under way saves its deadline as the day and time a save
// splits it into. One not yet begun saves its timeout, an endless one as the
// longest a float holds, which the walk caps as it begins; a walk that is not
// forced saves as an ordinary walk.
static void saveForcing(SavedMoveCommand &command, bool forced, bool active, float timeout, uint64_t deadline,
                        const Game &game) {
    if (!forced) {
        return;
    }
    if (active) {
        command.forcedActive = true;
        command.expiryDay = game.calendarDay(deadline);
        command.expiryTime = game.calendarTimeOfDay(deadline);
    } else {
        command.forcedPending = true;
        command.timeout = std::min(timeout, std::numeric_limits<float>::max());
    }
}

// A move to an object in range always carries a move flag of 1.
static constexpr int32_t kMoveToObjectFlags = 1;
// A MoveToObject command has five parameters; the range check in front of an
// attack, a cast or an item use has two more.
static constexpr size_t kMoveToObjectParameterCount = 5;

std::optional<SavedActionRecord> MoveToObjectAction::saveFacingState() const {
    // A move to an object within a range is saved as a MoveToObject command; a
    // forced move, or one along a point path, as a MoveToPoint command.
    if (!_moveTo || !std::isfinite(_range)) {
        return std::nullopt;
    }

    if (usesPointPath()) {
        // A forced walk under way never saves as the unbegun (0, 0) day and time.
        if ((isForced() && _forcedState.active && _forcedState.expiryMilliseconds == 0) ||
            (!_force && !_pointPath && _timeout >= 0.0f)) {
            return std::nullopt;
        }
        SavedMoveCommand command;
        command.destination = _forcedState.active ? _forcedState.destination : _moveTo->position();
        // A move not yet begun is in the current area.
        command.area = SavedObjectReference::fromRuntimeId(
            _forcedState.areaId != kSavedRuntimeInvalidObjectId ? _forcedState.areaId : _game.module()->area()->id());
        command.target = SavedObjectReference::fromRuntimeId(_moveTo->id());
        command.run = _run;
        command.carried = _carried;
        command.range = _range;
        saveForcing(command, isForced(), _forcedState.active, _timeout, _forcedState.expiryMilliseconds, _game);
        SavedActionRecord result;
        command.toAction(result);
        return result;
    }

    return savedCommand(*_moveTo, _run, _range, _checkRange.value_or(_range), _approachFlags);
}

SavedActionRecord MoveToObjectAction::savedCommand(
    const Object &target,
    bool run,
    float range,
    float checkRange,
    const std::optional<ApproachFlags> &approachFlags) {

    auto result = SavedActionRecord::command(SavedActionType::MoveToObject, {
                                                                                {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(target.id())},
                                                                                {kSavedIntegerParameter, int32_t {run ? 1 : 0}},
                                                                                {kSavedFloatParameter, range},
                                                                                {kSavedFloatParameter, checkRange},
                                                                                {kSavedIntegerParameter, kMoveToObjectFlags},
                                                                            });
    if (approachFlags) {
        result.parameters.push_back({kSavedIntegerParameter, int32_t {approachFlags->objectsInLine}});
        result.parameters.push_back({kSavedIntegerParameter, int32_t {approachFlags->clearLineWalk}});
        result.declaredParameterCount = static_cast<uint16_t>(result.parameters.size());
    }
    return result;
}

std::shared_ptr<Action> MoveToObjectAction::restore(const SavedActionRecord &record, Game &game) {
    auto target = record.objectParameter(0).boundObject();
    const int32_t run = record.integerParameter(1);
    const float moveRange = record.floatParameter(2);
    const float checkRange = record.floatParameter(3);
    const int32_t moveFlags = record.integerParameter(4);
    if (!target || (run != 0 && run != 1) ||
        !std::isfinite(moveRange) || moveRange < 0.0f ||
        !std::isfinite(checkRange) || checkRange < 0.0f ||
        moveFlags != kMoveToObjectFlags) {
        return nullptr;
    }
    std::optional<ApproachFlags> approachFlags;
    if (record.parameters.size() > kMoveToObjectParameterCount) {
        approachFlags = ApproachFlags {record.integerParameter(5), record.integerParameter(6)};
    }
    return game.newAction<MoveToObjectAction>(std::move(target), run != 0, moveRange, false, -1.0f, false, checkRange, approachFlags);
}

// A move order lets go of the orientation lock and ends a push or leap
// carrying the creature.
void MoveToLocationAction::onQueued(Object &actor) {
    if (auto *creature = dyn_cast<Creature>(&actor)) {
        creature->setOrientationLock(script::kObjectInvalid);
        creature->endForcedMove();
    }
}

void MoveToLocationAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    if (!_destination) {
        complete();
        return;
    }
    auto creatureActor = _game.getObjectById<Creature>(actor.id());
    if (!creatureActor) {
        complete();
        return;
    }
    glm::vec3 destination {_destination->position()};

    // A range check is made once, as the walk sets out.
    if (_checksRange) {
        _checksRange = false;
        const float reach = _closeRange + kRangeCheckSlack;
        if (creatureActor->getSquareDistanceTo(glm::vec2(destination)) <= reach * reach) {
            complete();
            return;
        }
    }

    if (isForced() && !_forcedState.active) {
        _forcedState.active = true;
        _forcedState.areaId = _game.module()->area()->id();
        _forcedState.expiryMilliseconds = forcedWalkDeadline(_game, actor, _timeout);
    }

    // Out of time, or with no way there, a forced mover is put down on its
    // destination, facing along +x, if that spot is safe and still in the area
    // the move began in; otherwise it stays where it is.
    const auto putDown = [&]() {
        if (_game.module()->area()->id() == _forcedState.areaId) {
            const float facing = facingAlong(glm::vec3(1.0f, 0.0f, 0.0f));
            jumpToPositionFacing(*creatureActor, destination, facing, facing, kForcedPointJumpRadius, true, _game);
        }
    };
    if (isForced() && _game.activeTimeMilliseconds(actor) >= _forcedState.expiryMilliseconds) {
        putDown();
        creatureActor->stopWalking();
        complete();
        return;
    }

    bool reached = creatureActor->navigateTo(destination, _run, _closeRange, dt, std::nullopt, _straight);
    // A forced move whose walk ends short, against a door or a creature in
    // the way, sets out again until its deadline. The door can open, or the
    // creature move on, after the walk gets there.
    if (reached && !(isForced() && creatureActor->walkEndedShort())) {
        complete();
    } else if (creatureActor->navigationFailed()) {
        if (isForced()) {
            putDown();
        }
        complete();
    }
}

std::optional<SavedActionRecord> MoveToLocationAction::saveFacingState() const {
    if (!_destination || !std::isfinite(_destination->position().x) ||
        !std::isfinite(_destination->position().y) ||
        !std::isfinite(_destination->position().z) ||
        (isForced() && _forcedState.active && _forcedState.expiryMilliseconds == 0)) {
        return std::nullopt;
    }

    // A move not yet begun is in the current area.
    const auto area = SavedObjectReference::fromRuntimeId(
        _forcedState.areaId != kSavedRuntimeInvalidObjectId ? _forcedState.areaId : _game.module()->area()->id());
    if (_checksRange) {
        const glm::vec3 &point = _destination->position();
        return SavedActionRecord::command(SavedActionType::PointRangeCheck, {
                                                                                {kSavedFloatParameter, point.x},
                                                                                {kSavedFloatParameter, point.y},
                                                                                {kSavedFloatParameter, point.z},
                                                                                {kSavedObjectParameter, area},
                                                                                {kSavedObjectParameter, SavedObjectReference()},
                                                                                {kSavedIntegerParameter, int32_t {_run ? 1 : 0}},
                                                                                {kSavedFloatParameter, _closeRange},
                                                                                {kSavedIntegerParameter, int32_t {_carried.clearLine ? 1 : 0}},
                                                                            });
    }

    SavedMoveCommand command;
    command.destination = _destination->position();
    command.area = area;
    command.target = SavedObjectReference::fromRuntimeId(_offsetFromId);
    command.offset = _offset;
    command.run = _run;
    command.straight = _straight;
    command.carried = _carried;
    command.range = _closeRange;
    // A zero absolute deadline is rejected above, so a forced walk under way
    // never saves as the unbegun (0, 0) day and time.
    saveForcing(command, isForced(), _forcedState.active, _timeout, _forcedState.expiryMilliseconds, _game);
    SavedActionRecord result;
    command.toAction(result);
    return result;
}

std::shared_ptr<Action> MoveToLocationAction::restore(const SavedActionRecord &record, Game &game) {
    const auto command = SavedMoveCommand::fromAction(record);
    const auto area = std::dynamic_pointer_cast<Area>(command->area.boundObject());
    if (!area) {
        return nullptr;
    }
    const uint64_t expiryMilliseconds = game.toWorldMilliseconds(command->expiryDay, command->expiryTime);
    const bool forced = command->forcedPending || command->forcedActive;
    const float timeout = command->forcedPending ? command->timeout : 0.0f;
    auto target = command->target.boundObject();
    if (!command->target.isInvalid() && !target) {
        return nullptr;
    }
    // A walk to a point reckoned from an object walks to the point itself.
    if (!target || command->offset != glm::vec2(0.0f)) {
        ForcedState state;
        state.areaId = area->id();
        state.active = command->forcedActive;
        state.expiryMilliseconds = expiryMilliseconds;
        auto location = std::make_shared<Location>(command->destination, 0.0f);
        auto result = game.newAction<MoveToLocationAction>(std::move(location), command->run, forced, timeout, state,
                                                           command->range, command->straight);
        result->_carried = command->carried;
        if (target) {
            result->_offsetFromId = target->id();
            result->_offset = command->offset;
        }
        return result;
    }
    MoveToObjectAction::ForcedState state;
    state.destination = command->destination;
    state.areaId = area->id();
    state.active = command->forcedActive;
    state.expiryMilliseconds = expiryMilliseconds;
    return game.newAction<MoveToObjectAction>(std::move(target), command->run, command->range, timeout, state, forced,
                                              command->carried);
}

std::shared_ptr<Action> MoveToLocationAction::restoreRangeCheck(const SavedActionRecord &record, Game &game) {
    const glm::vec3 point {record.floatParameter(0), record.floatParameter(1), record.floatParameter(2)};
    const float range = record.floatParameter(6);
    if (!std::dynamic_pointer_cast<Area>(record.objectParameter(3).boundObject()) ||
        !record.objectParameter(4).isInvalid() ||
        !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z) ||
        !std::isfinite(range) || range < 0.0f) {
        return nullptr;
    }
    auto result = game.newAction<MoveToLocationAction>(std::make_shared<Location>(point, 0.0f),
                                                       record.integerParameter(5) != 0, false, -1.0f, range);
    result->_checksRange = true;
    result->_carried.clearLine = record.parameters.size() > kRangeCheckClearLineParameter &&
                                 record.integerParameter(kRangeCheckClearLineParameter) != 0;
    return result;
}

void MoveToPointAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto creatureActor = _game.getObjectById<Creature>(actor.id());
    if (!creatureActor) {
        complete();
        return;
    }

    std::optional<std::reference_wrapper<const Object>> goal;
    if (_goal) {
        goal = *_goal;
    }
    // A walk that finds no way to its point ends where the walker stands.
    if (creatureActor->walkToward(goal, _point, _run, _range, dt, goal, false) ||
        creatureActor->navigationFailed()) {
        complete();
    }
}

// The walk is kept as an ordinary walk to its point in the current area,
// ending as near the point as it does.
std::optional<SavedActionRecord> MoveToPointAction::saveFacingState() const {
    SavedMoveCommand command;
    command.destination = _point;
    command.area = SavedObjectReference::fromRuntimeId(_game.module()->area()->id());
    command.run = _run;
    command.range = _range;
    SavedActionRecord result;
    command.toAction(result);
    return result;
}

// A driven step is tried at most this many times.
static constexpr int kDriveTries = 6;
// How far a driven creature standing where it does not fit looks for a spot
// that does: square rings out to about a metre.
static constexpr float kDriveNudgeRadius = -1.01f;

// The driven creature steps along a straight line to a point a step ahead,
// its personal space swept along it against walls, doors, placeables and
// creatures. A companion or puppet in the way is pushed aside first; when
// someone is still in the way and the creature stands where it does not fit,
// it first moves to the nearest spot that does. A step that meets a wall's
// face, a door's or placeable's, or a creature, is projected onto it from
// where it is stopped; one that meets a corner sidesteps it, at a pace that
// does not hang on the frame rate. A creature that starts with a wall within
// its personal space, as a walk can leave it, steps as a walk does, so that it
// can always move off. The creature steps only to a point it can walk
// straight to, and stays where it is once six lines have failed, or when two
// walls in a row face against each other across its path with no corner
// between them.
static void stepDriven(Game &game, Area &area, const std::shared_ptr<Creature> &creature, const glm::vec2 &dir, float speed, float dt) {
    using ContactKind = graphics::Walkmesh::ContactKind;
    // A step that meets a corner is tried again across the drive at this
    // pace, in metres a second; one that meets a corner between two walls
    // facing against each other, at half of it.
    static constexpr float kCornerSidestepSpeed = 3.6f;
    static constexpr float kWedgedSidestepSpeed = 1.8f;
    const float step = speed * dt;
    const glm::vec3 start {creature->position()};
    glm::vec3 target {start.x + dir.x * step, start.y + dir.y * step, start.z};
    const glm::vec2 back {-dir};
    // Left of the drive.
    const glm::vec2 across {-dir.y, dir.x};
    glm::vec2 previousNormal {0.0f};
    const auto testStep = [&area, &creature](const glm::vec3 &to) {
        auto line = area.testDirectLine(*creature, creature->position(), to);
        if (line.contact == ContactKind::StartInside) {
            line = area.testWalkStep(*creature, creature->position(), to);
        }
        return line;
    };
    for (int attempt = 1;; ++attempt) {
        auto line = testStep(target);
        if (line.result == Area::DirectLine::CreatureBlocked) {
            creature->pushAside(*game.getObjectById<Creature>(line.blocker->get().id()), creature->position(), target, dir);
            line = testStep(target);
            if (line.result == Area::DirectLine::CreatureBlocked && !area.isSafeLocationPoint(creature->position(), *creature)) {
                if (auto spot = area.computeSafeLocation(creature->position(), kDriveNudgeRadius, *creature, true)) {
                    creature->setPosition(*spot);
                    area.determineObjectRoom(*creature);
                }
                line = testStep(target);
            }
        }
        if (line.result == Area::DirectLine::Clear) {
            // The room under the step is looked for from height 0, or where
            // floors lie over others from the creature's height.
            area.stepCreatureTo(creature, glm::vec3(glm::vec2(target), area.roomLookupHeight(creature->position().z)), Area::MoveFacing::Keep);
            return;
        }
        // A step that leaves the rooms goes nowhere.
        if (line.result == Area::DirectLine::LeavesRooms || attempt == kDriveTries) {
            return;
        }
        const glm::vec2 normal {line.normal};
        const glm::vec3 position {creature->position()};
        const bool corner = line.contact == ContactKind::Corner;
        // Which side of the drive a wall's normal lies on.
        const auto side = [&back](const glm::vec2 &n) {
            return glm::dot(back, glm::vec2(-n.y, n.x));
        };
        const bool wedged = attempt > 1 && ((side(normal) > 0.0f && side(previousNormal) < 0.0f) ||
                                            (side(normal) < 0.0f && side(previousNormal) > 0.0f));
        // A step that meets a corner sidesteps it across the drive; between
        // two walls facing against each other only a corner leaves a way.
        if (wedged || corner) {
            if (wedged && !corner) {
                return;
            }
            // A corner whose normal points right of the drive is sidestepped
            // to the right, away from it; between walls facing against each
            // other, the other way.
            const float sidestep = (wedged ? kWedgedSidestepSpeed : kCornerSidestepSpeed) * dt;
            const bool normalRight = dir.y * normal.x - dir.x * normal.y > 0.0f;
            const float sign = wedged ? (normalRight ? 1.0f : -1.0f) : (normalRight ? -1.0f : 1.0f);
            target = position + glm::vec3(across * (sign * sidestep), 0.0f);
        } else {
            // A step that meets a wall's face, or a creature, is projected
            // onto it from where it is stopped: what lies past the stop
            // point keeps only its part along the wall.
            const glm::vec3 beyond {target - line.stopPoint};
            target -= glm::vec3(normal, 0.0f) * glm::dot(glm::vec3(normal, 0.0f), beyond);
        }
        previousNormal = normal;
    }
}

bool DriveAction::runs(const Creature &creature) const {
    return _run && !creature.isRunLimited();
}

float DriveAction::speed(const Creature &creature) const {
    if (_speed) {
        return *_speed;
    }
    return runs(creature) ? creature.runSpeed() : creature.walkSpeed();
}

void DriveAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    // Only a creature drives; a drive on anything else ends at once.
    auto creature = _game.getObjectById<Creature>(actor.id());
    if (!creature) {
        complete();
        return;
    }
    const bool run = runs(*creature);
    // Driving releases the creature's orientation lock and ends its engaged
    // exchange, and the creature faces where it is steered.
    creature->dropOrientationLock();
    creature->setEngagedExchange(false);
    creature->setFacing(-glm::atan(_direction.x, _direction.y));
    stepDriven(_game, *_game.module()->area(), creature, _direction, speed(*creature), dt);
    creature->setMovementType(run ? Creature::MovementType::Run : Creature::MovementType::Walk);
    creature->setRunning(run);

    _timeLeft -= dt;
    if (_timeLeft <= 0.0f) {
        creature->setMovementType(Creature::MovementType::None);
        complete();
    }
}

// A saved drive keeps its movement as flags, forward at a walk or at a run,
// and the time it has left as slices of 0.4 seconds.
static constexpr int32_t kDriveWalkFlags = 1;
static constexpr int32_t kDriveRunFlags = 3;
static constexpr float kDriveSliceSeconds = 0.4f;

// A drive is kept as where it was given, its heading in tenths of a degree, a
// path number, its movement, the slices it has left and whether its way is
// still to be worked out, which a drive under way has done.
std::optional<SavedActionRecord> DriveAction::saveFacingState() const {
    const float degrees = glm::degrees(std::atan2(_direction.y, _direction.x));
    const int32_t heading = static_cast<int32_t>((degrees < 0.0f ? degrees + 360.0f : degrees) * 10.0f);
    const int32_t slices = static_cast<int32_t>(std::ceil(_timeLeft / kDriveSliceSeconds));
    return SavedActionRecord::command(SavedActionType::Drive, {
                                                                  {kSavedFloatParameter, _start.x},
                                                                  {kSavedFloatParameter, _start.y},
                                                                  {kSavedIntegerParameter, heading},
                                                                  {kSavedIntegerParameter, int32_t {0}},
                                                                  {kSavedIntegerParameter, _run ? kDriveRunFlags : kDriveWalkFlags},
                                                                  {kSavedIntegerParameter, slices},
                                                                  {kSavedIntegerParameter, int32_t {0}},
                                                              });
}

std::shared_ptr<Action> DriveAction::restore(const SavedActionRecord &record, Game &game) {
    const float heading = glm::radians(record.integerParameter(2) / 10.0f);
    return game.newAction<DriveAction>(glm::vec2(std::cos(heading), std::sin(heading)),
                                       (record.integerParameter(4) & kDriveRunFlags) == kDriveRunFlags,
                                       glm::vec2(record.floatParameter(0), record.floatParameter(1)),
                                       record.integerParameter(5) * kDriveSliceSeconds);
}

// A creature moving away pauses this long before each leg, less when the
// player controls it.
static constexpr float kMoveAwayLegPause = 0.3f;
static constexpr float kControlledMoveAwayLegPause = 0.1f;

// Sends the creature on its way to the point that takes it the range away from
// a threat, ahead of the action that sent it: a short pause, then a walk in a
// straight line onto the point. The action runs again once the creature gets
// there.
static void moveAwayFrom(Game &game, const Action &action, Creature &creature, const glm::vec3 &threat, float range, bool run) {
    const glm::vec3 point = game.module()->area()->computeAwayPoint(creature, threat, range);
    auto leg = game.newAction<MoveToLocationAction>(std::make_shared<Location>(point, 0.0f), run, false, -1.0f, 0.0f, true);
    creature.addActionBefore(action, leg);
    const bool controlled = game.party().getLeader().get() == &creature;
    creature.addActionBefore(*leg, game.newAction<WaitAction>(controlled ? kControlledMoveAwayLegPause : kMoveAwayLegPause));
}

void MoveAwayFromObject::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto &creature = static_cast<Creature &>(actor);
    // Every other move away from the same object queued for the creature is
    // cleared with its group.
    creature.cancelActionGroups([this](const Action &other) {
        return &other != this && other.type() == ActionType::MoveAwayFromObject &&
               static_cast<const MoveAwayFromObject &>(other)._fleeFrom == _fleeFrom;
    });
    // It is done when the object has left the area, when it is out of range
    // of it, or when it has set off as often as it may.
    if (!_game.module()->area()->isObjectResident(*_fleeFrom) ||
        creature.getSquareDistanceTo(*_fleeFrom) > _moveAwayRange * _moveAwayRange ||
        _attemptsLeft <= 0) {
        complete();
        return;
    }
    --_attemptsLeft;
    moveAwayFrom(_game, *this, creature, _fleeFrom->position(), _moveAwayRange, _run);
}

void MoveAwayFromLocation::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto &creature = static_cast<Creature &>(actor);
    // A creature out of range of the location is done.
    if (creature.getSquareDistanceTo(_moveAwayFrom->position()) > _moveAwayRange * _moveAwayRange) {
        complete();
        return;
    }
    moveAwayFrom(_game, *this, creature, _moveAwayFrom->position(), _moveAwayRange, _run);
}

std::optional<SavedActionRecord> MoveAwayFromObject::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::MoveAwayFromObject, {
                                                                               {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(_fleeFrom->id())},
                                                                               {kSavedIntegerParameter, int32_t {_run ? 1 : 0}},
                                                                               {kSavedFloatParameter, _moveAwayRange},
                                                                               {kSavedIntegerParameter, int32_t {_attemptsLeft}},
                                                                           });
}

std::shared_ptr<Action> MoveAwayFromObject::restore(const SavedActionRecord &record, Game &game) {
    auto fleeFrom = record.objectParameter(0).boundObject();
    if (!fleeFrom) {
        return nullptr;
    }
    return game.newAction<MoveAwayFromObject>(std::move(fleeFrom), record.integerParameter(1) != 0,
                                              record.floatParameter(2), record.integerParameter(3));
}

// The record also carries a count of legs, which a move away from a location
// never uses.
static constexpr int32_t kUnusedMoveAwayAttempts = 10;

std::optional<SavedActionRecord> MoveAwayFromLocation::saveFacingState() const {
    const glm::vec3 &position = _moveAwayFrom->position();
    return SavedActionRecord::command(SavedActionType::MoveAwayFromLocation, {
                                                                                 {kSavedFloatParameter, position.x},
                                                                                 {kSavedFloatParameter, position.y},
                                                                                 {kSavedFloatParameter, position.z},
                                                                                 {kSavedIntegerParameter, int32_t {_run ? 1 : 0}},
                                                                                 {kSavedFloatParameter, _moveAwayRange},
                                                                                 {kSavedIntegerParameter, kUnusedMoveAwayAttempts},
                                                                             });
}

std::shared_ptr<Action> MoveAwayFromLocation::restore(const SavedActionRecord &record, Game &game) {
    const glm::vec3 position {record.floatParameter(0), record.floatParameter(1), record.floatParameter(2)};
    return game.newAction<MoveAwayFromLocation>(std::make_shared<Location>(position, 0.0f),
                                                record.integerParameter(3) != 0, record.floatParameter(4));
}

// A follower checks again this long after each walk, a party member sooner.
static constexpr float kFollowPause = 0.25f;
static constexpr float kPartyFollowPause = 0.025f;
// A follower has caught up once its point moves no more than this between
// rounds (squared metres).
static constexpr float kCaughtUp2 = 0.01f;

// The point a distance in front of an object, where it stands and faces.
static glm::vec3 pointInFront(const Object &object, float distance) {
    const float facing = object.getFacing();
    return object.position() + distance * glm::vec3(-std::sin(facing), std::cos(facing), 0.0f);
}

// A follow is saved in the form the follower's place in the party gives: in
// the party, an offset from the follow anchor; otherwise a point in the area.
// Whichever form the follow keeps, the point it heads for now is put in that
// form. A restored follow not yet queued is saved as it was loaded.
static glm::vec2 savedFollowPoint(std::optional<bool> anchored, const glm::vec2 &point, std::optional<uint32_t> followerId,
                                  const Object &followed, Game &game) {
    if (!anchored) {
        return point;
    }
    const Party &party = game.party();
    const glm::vec3 target = *anchored ? party.followAnchorPoint(point) : pointInFront(followed, point.x);
    const auto follower = followerId ? game.getObjectById(*followerId) : nullptr;
    if (follower && party.isMember(*follower)) {
        return *anchored ? point : party.followAnchorOffset(target);
    }
    return glm::vec2(target);
}

// A restored follow or check takes the form of its point from the follower's
// place in the party, and unanchored, its distance back as how far the saved
// point lies from the one followed.
static void settleAnchored(std::optional<bool> &anchored, glm::vec2 &point, Game &game, const Object &follower,
                           const Object &followed) {
    if (anchored) {
        return;
    }
    anchored = game.party().isMember(follower);
    if (!*anchored) {
        point = glm::vec2(glm::distance(glm::vec2(followed.position()), point), 0.0f);
    }
}

void FollowAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto creatureActor = _game.getObjectById<Creature>(actor.id());
    if (!creatureActor) {
        complete();
        return;
    }

    // A follower given its place by the party's follow anchor heads there,
    // anyone else for the point its distance in front of the one it follows,
    // where that one now stands and faces. The point last headed for is kept
    // at zero height.
    Party &party = _game.party();
    const bool member = party.isMember(*creatureActor);
    const glm::vec3 target = *_anchored ? party.followAnchorPoint(_point) : pointInFront(*_follow, _point.x);
    const glm::vec3 moved {target - glm::vec3(_last, 0.0f)};
    const float moved2 = glm::dot(moved, moved);
    bool caughtUp;
    if (_caughtUp) {
        // Caught up, the follower waits until its point moves the follow range.
        const float range = party.followRange();
        if (moved2 < range * range) {
            return;
        }
        caughtUp = false;
    } else {
        caughtUp = moved2 <= kCaughtUp2;
    }

    // The follower walks onto the point, or into use range of the one
    // followed, pauses, and follows again.
    const auto group = creatureActor->actionGroup(*this);
    creatureActor->addActionOnTop(_game.newAction<FollowAction>(_follow, _run, _point, _anchored, caughtUp, glm::vec2(target)));
    creatureActor->addActionOnTop(_game.newAction<WaitAction>(member ? kPartyFollowPause : kFollowPause), group);
    creatureActor->addActionOnTop(_game.newAction<MoveToPointAction>(target, _run, 0.0f, _follow), group);
    complete();
}

void FollowAction::onQueued(Object &actor) {
    _followerId = actor.id();
    settleAnchored(_anchored, _point, _game, actor, *_follow);
}

std::optional<SavedActionRecord> FollowAction::saveFacingState() const {
    // The one followed, a run, the point heading for as saved, whether the
    // follower caught up, and the point last headed for.
    const glm::vec2 point = savedFollowPoint(_anchored, _point, _followerId, *_follow, _game);
    return SavedActionRecord::command(SavedActionType::Follow, {
                                                                   {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(_follow->id())},
                                                                   {kSavedIntegerParameter, int32_t {_run ? 1 : 0}},
                                                                   {kSavedFloatParameter, point.x},
                                                                   {kSavedFloatParameter, point.y},
                                                                   {kSavedIntegerParameter, int32_t {_caughtUp ? 1 : 0}},
                                                                   {kSavedFloatParameter, _last.x},
                                                                   {kSavedFloatParameter, _last.y},
                                                               });
}

std::shared_ptr<Action> FollowAction::restore(const SavedActionRecord &record, Game &game) {
    auto target = record.objectParameter(0).boundObject();
    if (!target) {
        return nullptr;
    }
    return game.newAction<FollowAction>(std::move(target), record.integerParameter(1) != 0,
                                        glm::vec2(record.floatParameter(2), record.floatParameter(3)), std::nullopt,
                                        record.integerParameter(4) != 0,
                                        glm::vec2(record.floatParameter(5), record.floatParameter(6)));
}

void FollowCheckAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    actor.addActionOnTop(_game.newAction<FollowCheckAction>(_follow, _run, _point, _anchored));
    actor.addActionOnTop(_game.newAction<FollowAction>(_follow, _run, _point, _anchored, false, glm::vec2(actor.position())));
    complete();
}

void FollowCheckAction::onQueued(Object &actor) {
    _followerId = actor.id();
    settleAnchored(_anchored, _point, _game, actor, *_follow);
}

std::optional<SavedActionRecord> FollowCheckAction::saveFacingState() const {
    // The one followed, a run and the point heading for as saved.
    const glm::vec2 point = savedFollowPoint(_anchored, _point, _followerId, *_follow, _game);
    return SavedActionRecord::command(SavedActionType::FollowCheck, {
                                                                        {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(_follow->id())},
                                                                        {kSavedIntegerParameter, int32_t {_run ? 1 : 0}},
                                                                        {kSavedFloatParameter, point.x},
                                                                        {kSavedFloatParameter, point.y},
                                                                    });
}

std::shared_ptr<Action> FollowCheckAction::restore(const SavedActionRecord &record, Game &game) {
    auto target = record.objectParameter(0).boundObject();
    if (!target) {
        return nullptr;
    }
    return game.newAction<FollowCheckAction>(std::move(target), record.integerParameter(1) != 0,
                                             glm::vec2(record.floatParameter(2), record.floatParameter(3)), std::nullopt);
}

static constexpr float kGlanceDistance = 8.0f;

void FollowLeaderAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    // The party has no leader while it is empty: before it is first populated,
    // after a module transition resets it, and once the last member is removed
    // by RemovePartyMember. A FollowLeader action queued on a creature can still
    // be executed in those windows, so there is nothing to follow and the action
    // is dropped instead of dereferencing a null leader.
    auto leader = _game.party().getLeader();
    if (!leader) {
        complete();
        return;
    }

    // Only a party member other than the leader follows; for it the action
    // keeps running once it has caught up.
    auto creatureActor = _game.getObjectById<Creature>(actor.id());
    if (!creatureActor || creatureActor == leader || !_game.party().isMember(*creatureActor)) {
        complete();
        return;
    }

    // Following never ends of itself, so an action queued behind it, such as
    // a conversation a script starts, takes its place.
    if (actor.hasActionsBehind(*this)) {
        complete();
        return;
    }

    glm::vec3 destination {leader->position()};
    float distance2 = creatureActor->getSquareDistanceTo(glm::vec2(destination));
    bool run = distance2 > kDistanceWalk;

    const glm::vec2 before {creatureActor->position()};
    creatureActor->navigateTo(destination, run, kDefaultFollowDistance, dt);
    glanceAtLeader(*creatureActor, leader, before != glm::vec2(creatureActor->position()));
}

// A follower on the move faces where it went and stops looking. One standing
// still looks at the leader, and turns toward a leader beside it, outside the
// head arc but not behind; its facing stays, only its model turns.
void FollowLeaderAction::glanceAtLeader(Creature &follower, const std::shared_ptr<Creature> &leader, bool moved) {
    const float facing = follower.getFacing();
    const glm::vec3 forward {-std::sin(facing), std::cos(facing), 0.0f};
    if (moved) {
        _game.party().noteFollowerFacing(follower, forward);
        follower.lookAt(nullptr, kGlanceDistance);
        return;
    }
    const glm::vec3 offset {leader->position() - follower.position()};
    if (glm::length(offset) > 0.0f) {
        const glm::vec3 toLeader {glm::normalize(offset)};
        if (std::abs(glm::dot(forward, toLeader)) < std::cos(glm::radians(follower.headTurnHorizontal()))) {
            _game.party().noteFollowerFacing(follower, toLeader);
        }
    }
    follower.lookAt(leader, kGlanceDistance);
}

std::optional<SavedActionRecord> FollowLeaderAction::saveFacingState() const {
    // The command carries no target or formation: it follows whoever leads
    // the party, in the party's formation.
    return SavedActionRecord::command(SavedActionType::FollowLeader, {});
}

std::shared_ptr<Action> FollowLeaderAction::restore(const SavedActionRecord &record, Game &game) {
    return game.newAction<FollowLeaderAction>();
}

// A puppet keeps near its owner. Within the range, measured across the ground,
// it waits; farther away it runs to the owner, behind whatever else it was
// told to do, and then follows again. The order never ends by itself; a
// creature that is no longer a puppet drops it.
void FollowOwnerAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto &puppet = cast<Creature>(actor);
    // Only a puppet follows its owner, and it gives up when it is not free to
    // move, even where the order can no longer be cleared.
    if (!puppet.isPuppet() || (puppet.effectAIStateMask() & Creature::kAIStateMove) == 0) {
        complete();
        return;
    }
    auto owner = _game.party().puppetOwner(puppet);
    if (!owner || puppet.getSquareDistanceTo(glm::vec2(owner->position())) < _range * _range) {
        return;
    }
    puppet.addAction(_game.newAction<MoveToObjectAction>(owner, true, _range, false, -1.0f, true));
    puppet.addAction(_game.newAction<FollowOwnerAction>(_range));
    complete();
}

std::optional<SavedActionRecord> FollowOwnerAction::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::FollowOwner, {{kSavedFloatParameter, _range}});
}

std::shared_ptr<Action> FollowOwnerAction::restore(const SavedActionRecord &record, Game &game) {
    return game.newAction<FollowOwnerAction>(record.floatParameter(0));
}

// A jump to a location always lands where the jumper could walk straight to
// it from. Having jumped, the jumper holds a moment before its next action.
void JumpToLocationAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    const float facing = objectFacingFromScript(_location->facing());
    if (jumpToPositionFacing(cast<Creature>(actor), _location->position(), facing, facing, kJumpSearchRadius, true, _game)) {
        actor.addActionBefore(*this, _game.newAction<WaitAction>(WaitAction::kAfterJumpSeconds));
    }
    complete();
}

// A jump is kept as the point in the current area, a straight line to it, the
// search radius and the facing.
std::optional<SavedActionRecord> JumpToLocationAction::saveFacingState() const {
    const glm::vec3 &position = _location->position();
    const glm::vec3 orientation = _location->saveOrientation();
    return SavedActionRecord::command(SavedActionType::JumpToLocation, {
                                                                           {kSavedFloatParameter, position.x},
                                                                           {kSavedFloatParameter, position.y},
                                                                           {kSavedFloatParameter, position.z},
                                                                           {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(_game.module()->area()->id())},
                                                                           {kSavedIntegerParameter, int32_t {1}},
                                                                           {kSavedFloatParameter, kJumpSearchRadius},
                                                                           {kSavedFloatParameter, orientation.x},
                                                                           {kSavedFloatParameter, orientation.y},
                                                                       });
}

std::shared_ptr<Action> JumpToLocationAction::restore(const SavedActionRecord &record, Game &game) {
    if (!std::dynamic_pointer_cast<Area>(record.objectParameter(3).boundObject())) {
        return nullptr;
    }
    const glm::vec3 position {record.floatParameter(0), record.floatParameter(1), record.floatParameter(2)};
    const glm::vec3 orientation {record.floatParameter(6), record.floatParameter(7), 0.0f};
    return game.newAction<JumpToLocationAction>(std::make_shared<Location>(position, orientation));
}

// Having jumped, the jumper holds a moment before its next action.
void JumpToObjectAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    if (jumpToObject(cast<Creature>(actor), *_toJumpTo, _walkStraightLine, _game)) {
        actor.addActionBefore(*this, _game.newAction<WaitAction>(WaitAction::kAfterJumpSeconds));
    }
    complete();
}

std::optional<SavedActionRecord> JumpToObjectAction::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::JumpToObject, {
                                                                         {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(_toJumpTo->id())},
                                                                         {kSavedIntegerParameter, int32_t {_walkStraightLine ? 1 : 0}},
                                                                     });
}

std::shared_ptr<Action> JumpToObjectAction::restore(const SavedActionRecord &record, Game &game) {
    auto target = record.objectParameter(0).boundObject();
    if (!target) {
        return nullptr;
    }
    return game.newAction<JumpToObjectAction>(std::move(target), record.integerParameter(1) != 0);
}

void ChangeFacingAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto &creature = cast<Creature>(actor);
    if (_target) {
        creature.turnToward(*_target);
    } else {
        creature.turnToward(_point);
    }
    complete();
}

// A turn is kept as the object faced, or as the point faced.
std::optional<SavedActionRecord> ChangeFacingAction::saveFacingState() const {
    return _target ? savedCommand(*_target) : savedCommand(_point);
}

SavedActionRecord ChangeFacingAction::savedCommand(const Object &target) {
    return SavedActionRecord::command(SavedActionType::FaceObject, {
                                                                       {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(target.id())},
                                                                   });
}

SavedActionRecord ChangeFacingAction::savedCommand(const glm::vec3 &point) {
    return SavedActionRecord::command(SavedActionType::FacePoint, {
                                                                      {kSavedFloatParameter, point.x},
                                                                      {kSavedFloatParameter, point.y},
                                                                      {kSavedFloatParameter, point.z},
                                                                  });
}

std::shared_ptr<Action> ChangeFacingAction::restore(const SavedActionRecord &record, Game &game) {
    if (record.type() == SavedActionType::FacePoint) {
        return game.newAction<ChangeFacingAction>(
            glm::vec3 {record.floatParameter(0), record.floatParameter(1), record.floatParameter(2)});
    }
    auto target = record.objectParameter(0).boundObject();
    if (!target) {
        return nullptr;
    }
    return game.newAction<ChangeFacingAction>(std::move(target));
}

// A walker stands this long after each try at a walk, and this long, without
// walking, while its AI runs at the lowest level.
static constexpr float kRandomWalkPause = 3.0f;
static constexpr float kRandomWalkIdlePause = 15.0f;

// Each time the walk comes up it throws away whatever was queued behind it,
// then goes back behind a pause, and, when it finds a point near its home that
// the walker can walk straight to, behind a walk to that point too. It never
// ends by itself.
void RandomWalkAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    // Only a creature walks; any other object drops the walk.
    auto *walker = dyn_cast<Creature>(&actor);
    if (!walker) {
        complete();
        return;
    }
    walker->removeActionsBehind(*this);
    if (walker->aiLevel() <= 0) {
        walker->addActionBefore(*this, _game.newAction<WaitAction>(kRandomWalkIdlePause));
        return;
    }
    auto pause = _game.newAction<WaitAction>(kRandomWalkPause);
    walker->addActionBefore(*this, pause);
    if (auto point = _game.module()->area()->randomWalkPoint(*walker, _home)) {
        walker->addActionBefore(*pause, _game.newAction<MoveToLocationAction>(
                                            std::make_shared<Location>(*point, 0.0f), false, false, -1.0f, 0.0f, true));
    }
}

std::optional<SavedActionRecord> RandomWalkAction::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::RandomWalk, {
                                                                       {kSavedFloatParameter, _home.x},
                                                                       {kSavedFloatParameter, _home.y},
                                                                       {kSavedFloatParameter, _home.z},
                                                                       {kSavedObjectParameter, SavedObjectReference::fromRuntimeId(_game.module()->area()->id())},
                                                                   });
}

std::shared_ptr<Action> RandomWalkAction::restore(const SavedActionRecord &record, Game &game) {
    if (!std::dynamic_pointer_cast<Area>(record.objectParameter(3).boundObject())) {
        return nullptr;
    }
    return game.newAction<RandomWalkAction>(
        glm::vec3 {record.floatParameter(0), record.floatParameter(1), record.floatParameter(2)});
}

} // namespace game

} // namespace reone
