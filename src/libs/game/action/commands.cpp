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

#include <cmath>
#include <optional>

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/action/appear.h"
#include "reone/game/action/docommand.h"
#include "reone/game/action/playanimation.h"
#include "reone/game/action/playsound.h"
#include "reone/game/action/surrendertoenemies.h"
#include "reone/game/action/wait.h"
#include "reone/game/animationutil.h"
#include "reone/game/game.h"
#include "reone/game/modulesnapshot.h"
#include "reone/game/object.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/savedruntime.h"
#include "reone/game/script/savedsituation.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/resref.h"
#include "reone/script/executioncontext.h"
#include "reone/script/executionstate.h"
#include "reone/script/program.h"
#include "reone/script/virtualmachine.h"
#include "reone/system/exception/validation.h"

using namespace reone::script;
using namespace reone::scene;

namespace reone {

namespace game {

void runCommandAsActor(const ExecutionContext &command, Object &actor) {
    auto executionCtx = std::make_unique<ExecutionContext>(command);

    // ExecutionContext may be applied to another actor - update the Caller
    // argument to match. We keep other arguments intact because this is a
    // continuation of the original context.
    //
    // For example, if a context starts as an onOpen script of a door, saves
    // state, and reassigns itself via AssignCommand to a character - this
    // continuation should to keep LastOpenedBy argument and return it via
    // GetLastOpenedBy routine.
    //
    // Besides the Caller, scripts do not seem to use other arguments with
    // AssignCommand.

    bool foundCaller = false;
    for (Argument &arg : executionCtx->args) {
        if (arg.kind == script::ArgKind::Caller) {
            arg.var.objectId = actor.id();
            foundCaller = true;
            break;
        }
    }
    if (!foundCaller) {
        executionCtx->args.emplace_back(script::ArgKind::Caller,
                                        Variable::ofObject(actor.id()));
    }

    std::shared_ptr<ScriptProgram> program(command.savedState->program);
    // The command runs as part of the script it came from, which the log names.
    std::optional<ScriptRunner::NamedRun> named;
    if (auto *runner = actor.game().scriptRunnerOrNull()) {
        named.emplace(*runner, program->name());
    }
    VirtualMachine(program, std::move(executionCtx)).run();
}

void DoCommandAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    runCommandAsActor(*_actionToDo, actor);
    complete();
}

std::optional<SavedActionRecord> DoCommandAction::saveFacingState() const {
    if (!_actionToDo || !_actionToDo->savedState ||
        !_actionToDo->savedState->program) {
        throw ValidationException("DoCommand action has no serializable continuation");
    }

    auto continuation = SavedScriptContinuation::fromRuntime(
        _actionToDo->savedState,
        _actionToDo->savedState->program->name(),
        _game);
    std::string error;
    auto situation = exportScriptSituation(*continuation, error);
    if (!situation) {
        const auto &state = *_actionToDo->savedState;
        std::ostringstream message;
        message << "DoCommand continuation is not serializable: " << error
                << "; script=\"" << state.program->name() << '\"'
                << " continuationProvenance=absent"
                << " continuationOrigin=runtime-created"
                << " globals=" << state.globals.size()
                << " locals=" << state.locals.size()
                << " runtimeBP=" << state.globals.size()
                << " runtimeSP=" << state.globals.size() + state.locals.size()
                << " instructionOffset=" << state.insOffset;
        throw ValidationException(message.str());
    }

    SavedActionRecord result;
    result.actionId = static_cast<uint32_t>(SavedActionType::DoCommand);
    result.declaredParameterCount = 1;
    result.parameters = {SavedActionParameter {
        static_cast<uint32_t>(SavedActionParameterType::ScriptSituation),
        std::move(*situation)}};
    return result;
}

// An animation the actor has no clip for still takes a second.
static constexpr float kNoClipSeconds = 1.0f;
static constexpr float kCoalescingSeconds = 30.0f;
// The animation constants a negative duration plays at once, none of them
// negative: in KotOR those up to this one, in TSL those below the first and
// from the second on.
static constexpr int kLastImmediateAnimation = 32;
static constexpr int kFirstQueuedAnimationTSL = 47;
static constexpr int kFirstImmediateDialogAnimationTSL = 10001;

// The animation ID a PlayAnimation constant stands for on its caller.
static int callerAnimationId(const Game &game, Object &caller, int constant) {
    if (auto *creature = dyn_cast<Creature>(&caller)) {
        return scriptAnimationId(constant, game.isTSL(), creature->modelType() != Creature::ModelType::Creature);
    }
    if (isa<Placeable>(caller)) {
        return placeableScriptAnimationId(constant);
    }
    return constant;
}

void requestScriptAnimation(Game &game, Object &caller, int constant, float speed, float seconds, bool replaceActions) {
    auto *creature = dyn_cast<Creature>(&caller);
    if (creature && game.isConversationSpeakerOrListener(caller)) {
        creature->playScriptAnimation(
            creature->getScriptAnimation(callerAnimationId(game, caller, static_cast<int>(AnimationType::LoopingPause))), 1.0f);
    }
    const int animation = callerAnimationId(game, caller, constant);
    if (seconds < 0.0f) {
        const bool direct = constant >= 0 && (game.isTSL() ? (constant < kFirstQueuedAnimationTSL || constant >= kFirstImmediateDialogAnimationTSL)
                                                           : constant <= kLastImmediateAnimation);
        if (direct) {
            showAnimation(caller, animation);
        }
        return;
    }
    if (!caller.isCommandable()) {
        return;
    }
    auto action = game.newAction<PlayAnimationAction>(animation, speed, seconds);
    if (replaceActions) {
        caller.clearAllActions();
        caller.addActionOnTop(std::move(action));
    } else {
        caller.addAction(std::move(action));
    }
}

void showAnimation(Object &object, int animation) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->playScriptAnimation(creature->getScriptAnimation(animation), 1.0f);
    } else if (auto *placeable = dyn_cast<Placeable>(&object)) {
        placeable->setStateAnimation(animation);
    } else if (auto *door = dyn_cast<Door>(&object)) {
        door->setStateAnimation(animation);
    }
}

// From 30 seconds on, the same animation queued right behind it at the same
// speed is dropped. A placeable or door takes the animation as its state on
// every update while the action runs, and keeps it at the end; a creature
// then goes back to its pause or ready pose.
void PlayAnimationAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto *creature = dyn_cast<Creature>(&actor);
    auto *placeable = dyn_cast<Placeable>(&actor);
    auto *door = dyn_cast<Door>(&actor);
    // The clip is looked up only while it is still to be timed or shown.
    std::optional<Creature::ScriptAnimation> animation;
    if (creature && (!_playing || !_shown)) {
        animation = creature->getScriptAnimation(_animation);
    }
    if (_playing) {
        _timer.update(dt);
        if (_workSoundDue) {
            *_workSoundDue -= dt;
        }
    } else {
        float length = 0.0f;
        bool fireForget = false;
        if (animation) {
            length = animation->length;
            fireForget = !animation->loop;
        } else if (placeable) {
            length = placeable->animationLength(_animation);
            fireForget = placeable->playsAnimationOnce(_animation);
        } else if (door) {
            length = door->animationLength(_animation);
            fireForget = door->playsAnimationOnce(_animation);
        }
        float duration = length > 0.0f ? length : kNoClipSeconds;
        if (_speed != 0.0f) {
            duration /= std::abs(_speed);
        }
        if (_durationSeconds > 0.0f && !fireForget) {
            duration = _durationSeconds;
        }
        _timer.reset(duration);
        _playing = true;
        scheduleWorkSound(actor);
        _firstRun = false;
    }
    if (_durationSeconds >= kCoalescingSeconds) {
        actor.removeActionsBehind(*this, [&](const Action &next) {
            if (next.type() != ActionType::PlayAnimation) {
                return false;
            }
            const auto &other = static_cast<const PlayAnimationAction &>(next);
            return other.animation() == _animation && other.speed() == _speed;
        });
    }
    playDueWorkSound();
    if (!_timer.elapsed()) {
        if (placeable) {
            placeable->setStateAnimation(_animation);
        } else if (door) {
            door->setStateAnimation(_animation);
        } else if (!_shown && animation) {
            creature->playScriptAnimation(*animation, _speed);
        }
        _shown = true;
        return;
    }
    if (creature) {
        creature->refreshPauseAnimation();
    }
    complete();
}

// The controlled creature hears a work clip's sound its set time into the
// clip; any other object, or an action taken up again after it had run, hears
// it at once.
void PlayAnimationAction::scheduleWorkSound(const Object &actor) {
    const auto sound = workSound(_animation, _game.isTSL());
    if (!sound) {
        return;
    }
    const bool leader = _game.party().getLeader().get() == &actor;
    _workSoundDue = _firstRun && leader ? sound->delaySeconds : 0.0f;
}

// The sound is not tied to a place, though it plays at the volume of the
// one-shot positional sounds.
void PlayAnimationAction::playDueWorkSound() {
    if (!_workSoundDue || *_workSoundDue > 0.0f) {
        return;
    }
    _workSoundDue.reset();
    const auto sound = workSound(_animation, _game.isTSL());
    if (auto clip = _services.resource.audioClips.get(sound->resRef)) {
        _services.audio.mixer.play(std::move(clip), audio::AudioType::Sound, kSingleShotPositionalSoundGroup);
    }
}

std::optional<SavedActionRecord> PlayAnimationAction::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::PlayAnimation, {
                                                                          {kSavedIntegerParameter, int32_t {_animation}},
                                                                          {kSavedFloatParameter, _speed},
                                                                          {kSavedFloatParameter, _durationSeconds},
                                                                          {kSavedIntegerParameter, int32_t {_firstRun ? 1 : 0}},
                                                                      });
}

std::shared_ptr<Action> PlayAnimationAction::restore(const SavedActionRecord &record, Game &game) {
    // Any animation ID the command queues comes back; its times and its
    // first-run flag are ones a command carries.
    const float speed = record.floatParameter(1);
    const float duration = record.floatParameter(2);
    const int32_t firstRun = record.integerParameter(3);
    if (!std::isfinite(speed) || !std::isfinite(duration) || (firstRun != 0 && firstRun != 1)) {
        return nullptr;
    }
    return game.newAction<PlayAnimationAction>(record.integerParameter(0), speed, duration, firstRun == 1);
}

void AppearAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    _timer.update(dt);
    if (!_timer.elapsed()) {
        return;
    }
    if (auto *creature = dyn_cast<Creature>(&actor)) {
        creature->resumeStateDrivenAnimation();
    }
    complete();
}

// An appearance taken up again holds the creature for its full two seconds.
std::optional<SavedActionRecord> AppearAction::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::Appear, {});
}

std::shared_ptr<Action> AppearAction::restore(const SavedActionRecord &record, Game &game) {
    return game.newAction<AppearAction>();
}

// The sound plays once, at the actor; from a waypoint, store or encounter it
// plays without a place. It is heard only while the leader stands in the
// actor's area within talk range, and the action ends at once either way.
void PlaySoundAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    const auto leader = _game.party().getLeader();
    const bool heard = leader && actor.spatialArea() && leader->sharesSpatialArea(actor) &&
                       leader->getSquareDistanceTo(actor) <= Area::kTalkRange * Area::kTalkRange;
    if (heard) {
        if (auto clip = _services.resource.audioClips.get(resource::ResRef {_sound}.value())) {
            const auto type = actor.type();
            const bool placeless = type == ObjectType::Waypoint || type == ObjectType::Store || type == ObjectType::Encounter;
            _services.audio.mixer.play(
                std::move(clip),
                audio::AudioType::Sound,
                kScriptedPlaySoundGroup,
                1.0f,
                false,
                placeless ? std::nullopt : std::make_optional(actor.position()));
        }
    }
    complete();
}

std::optional<SavedActionRecord> PlaySoundAction::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::PlaySound, {{kSavedStringParameter, _sound}});
}

std::shared_ptr<Action> PlaySoundAction::restore(const SavedActionRecord &record, Game &game) {
    return game.newAction<PlaySoundAction>(record.stringParameter(0));
}

void WaitAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    _timer.update(dt);
    if (_timer.elapsed()) {
        complete();
    }
}

std::optional<SavedActionRecord> WaitAction::saveFacingState() const {
    SavedActionRecord result;
    result.actionId = static_cast<uint32_t>(SavedActionType::Wait);
    result.declaredParameterCount = 1;
    result.parameters = {SavedActionParameter {
        kSavedFloatParameter,
        _timer.remaining()}};
    return result;
}

std::shared_ptr<Action> WaitAction::restore(const SavedActionRecord &record, Game &game) {
    return game.newAction<WaitAction>(record.floatParameter(0));
}

std::shared_ptr<Action> WaitAction::restoreAfterJump(const SavedActionRecord &record, Game &game) {
    return game.newAction<WaitAction>(kAfterJumpSeconds);
}

// The check's only effect is on the party's own record of who is keeping up,
// which the follow behind it takes care of; it ends at once.
std::shared_ptr<Action> WaitAction::restoreFollowRangeCheck(const SavedActionRecord &record, Game &game) {
    if (!std::dynamic_pointer_cast<Area>(record.objectParameter(3).boundObject())) {
        return nullptr;
    }
    return game.newAction<WaitAction>(0.0f);
}

// Only non-player creatures are given this action; a player character's
// surrender fails.
void SurrenderToEnemiesAction::execute(std::shared_ptr<Action> self, Object &actor, float dt) {
    auto &creature = static_cast<Creature &>(actor);
    if (!creature.actsAsPC()) {
        creature.surrenderToEnemies(false);
    }
    complete();
}

std::optional<SavedActionRecord> SurrenderToEnemiesAction::saveFacingState() const {
    return SavedActionRecord::command(SavedActionType::SurrenderToEnemies, {});
}

std::shared_ptr<Action> SurrenderToEnemiesAction::restore(const SavedActionRecord &record, Game &game) {
    return game.newAction<SurrenderToEnemiesAction>();
}

} // namespace game

} // namespace reone
