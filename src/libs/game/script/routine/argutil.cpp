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

#include "reone/game/script/routine/argutil.h"

#include "reone/game/effect.h"
#include "reone/game/event.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/sound.h"
#include "reone/game/script/routine/context.h"
#include "reone/game/talent.h"
#include "reone/game/types.h"
#include "reone/script/executioncontext.h"
#include "reone/script/routine/exception/argmissing.h"
#include "reone/script/routine/exception/argument.h"

using namespace reone::script;

namespace reone {

namespace game {

static void throwIfMissing(const std::vector<Variable> &args, int index) {
    if (index < 0 || index >= args.size()) {
        throw RoutineArgumentMissingException(str(boost::format("Argument index out of range: %d/%d") % index % static_cast<int>(args.size())));
    }
}

static void throwIfUnexpectedType(VariableType expected, VariableType actual) {
    if (actual != expected) {
        throw RoutineArgumentException(str(boost::format("Expected argument of type %d, but got %d") % static_cast<int>(expected) % static_cast<int>(actual)));
    }
}

static inline void throwIfInvalidObject(uint32_t objectId, const std::shared_ptr<Object> &object) {
    if (!object) {
        throw RoutineArgumentException(str(boost::format("Id %u does not reference a valid object") % objectId));
    }
}

static inline void throwIfObjectNotCreature(const std::shared_ptr<Object> &object) {
    if (object->type() != ObjectType::Creature) {
        throw RoutineArgumentException(str(boost::format("Object %u is not a creature") % object->id()));
    }
}

static inline void throwIfObjectNotDoor(const std::shared_ptr<Object> &object) {
    if (object->type() != ObjectType::Door) {
        throw RoutineArgumentException(str(boost::format("Object %u is not a door") % object->id()));
    }
}

static inline void throwIfObjectNotPlaceable(const std::shared_ptr<Object> &object) {
    if (object->type() != ObjectType::Placeable) {
        throw RoutineArgumentException(str(boost::format("Object %u is not a placeable") % object->id()));
    }
}

static inline void throwIfObjectNotItem(const std::shared_ptr<Object> &object) {
    if (object->type() != ObjectType::Item) {
        throw RoutineArgumentException(str(boost::format("Object %u is not an item") % object->id()));
    }
}

static inline void throwIfObjectNotSound(const std::shared_ptr<Object> &object) {
    if (object->type() != ObjectType::Sound) {
        throw RoutineArgumentException(str(boost::format("Object %u is not a sound") % object->id()));
    }
}

static inline void throwIfObjectNotArea(const std::shared_ptr<Object> &object) {
    if (object->type() != ObjectType::Area) {
        throw RoutineArgumentException(str(boost::format("Object %u is not an area") % object->id()));
    }
}

static inline void throwIfInvalidEvent(const std::shared_ptr<Event> &event) {
    if (!event) {
        throw RoutineArgumentException("Invalid event");
    }
}

static inline void throwIfInvalidTalent(const std::shared_ptr<Talent> &talent) {
    if (!talent || talent->type() == TalentType::Invalid) {
        throw RoutineArgumentException("Invalid talent");
    }
}

std::shared_ptr<Object> getCaller(const RoutineContext &ctx) {
    uint32_t id = kObjectInvalid;
    if (const Variable *caller = ctx.execution.findArg(ArgKind::Caller)) {
        id = caller->objectId;
    }

    auto object = ctx.game.getObjectById(id);
    throwIfInvalidObject(id, object);
    return object;
}

int getInt(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Int, args[index].type);
    return args[index].intValue;
}

float getFloat(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Float, args[index].type);
    return args[index].floatValue;
}

std::string getString(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::String, args[index].type);
    return args[index].strValue;
}

glm::vec3 getVector(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Vector, args[index].type);
    return args[index].vecValue;
}

std::shared_ptr<Object> getObject(const std::vector<Variable> &args, int index, const RoutineContext &ctx) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Object, args[index].type);

    uint32_t objectId = args[index].objectId;
    if (objectId == kObjectSelf) {
        if (const Variable *caller = ctx.execution.findArg(ArgKind::Caller)) {
            objectId = caller->objectId;
        }
    }
    auto object = ctx.game.getObjectById(objectId);
    throwIfInvalidObject(objectId, object);

    return object;
}

std::shared_ptr<Effect> getEffect(const std::vector<Variable> &args, int index) {
    auto effect = getEffectOrNull(args, index);
    if (!effect) {
        throw RoutineArgumentException("Invalid effect");
    }
    return effect;
}

std::shared_ptr<Effect> getEffectOrNull(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Effect, args[index].type);
    auto effect = std::static_pointer_cast<Effect>(args[index].engineType);
    if (!effect || effect->type() == EffectType::Invalid) {
        return nullptr;
    }
    // A script effect is passed by value: a routine that transforms it must
    // not change the caller's effect.
    return effect->cloneEffect();
}

Variable invalidEffect(const RoutineContext &ctx) {
    return Variable::ofEffect(ctx.game.newEffect<Effect>(EffectType::Invalid));
}

std::shared_ptr<Event> getEvent(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Event, args[index].type);
    auto event = std::static_pointer_cast<Event>(args[index].engineType);
    throwIfInvalidEvent(event);
    return event;
}

std::shared_ptr<Location> getLocationArgument(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Location, args[index].type);
    auto location = std::static_pointer_cast<Location>(args[index].engineType);
    // A location never set is the origin, facing 0.
    if (!location) {
        return std::make_shared<Location>(glm::vec3(0.0f), 0.0f);
    }
    return location;
}

std::shared_ptr<Effect> getAnyEffectOrNull(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Effect, args[index].type);
    auto effect = std::static_pointer_cast<Effect>(args[index].engineType);
    return effect ? effect->cloneEffect() : nullptr;
}

std::shared_ptr<Talent> getTalent(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Talent, args[index].type);
    auto talent = std::static_pointer_cast<Talent>(args[index].engineType);
    throwIfInvalidTalent(talent);
    return talent;
}

std::shared_ptr<ExecutionContext> getAction(const std::vector<Variable> &args, int index) {
    throwIfMissing(args, index);
    throwIfUnexpectedType(VariableType::Action, args[index].type);
    return args[index].context;
}

int getIntOrElse(const std::vector<Variable> &args, int index, int defValue) {
    if (index < 0 || index >= args.size()) {
        return defValue;
    }
    throwIfUnexpectedType(VariableType::Int, args[index].type);
    return args[index].intValue;
}

float getFloatOrElse(const std::vector<Variable> &args, int index, float defValue) {
    if (index < 0 || index >= args.size()) {
        return defValue;
    }
    throwIfUnexpectedType(VariableType::Float, args[index].type);
    return args[index].floatValue;
}

std::string getStringOrElse(const std::vector<Variable> &args, int index, std::string defValue) {
    if (index < 0 || index >= args.size()) {
        return defValue;
    }
    throwIfUnexpectedType(VariableType::String, args[index].type);
    return args[index].strValue;
}

glm::vec3 getVectorOrElse(const std::vector<Variable> &args, int index, glm::vec3 defValue) {
    if (index < 0 || index >= args.size()) {
        return defValue;
    }
    throwIfUnexpectedType(VariableType::Vector, args[index].type);
    return args[index].vecValue;
}

std::shared_ptr<Object> getObjectOrNull(const std::vector<Variable> &args, int index, const RoutineContext &ctx) {
    if (index < 0 || index >= args.size()) {
        return nullptr;
    }
    throwIfUnexpectedType(VariableType::Object, args[index].type);

    uint32_t objectId = args[index].objectId;
    if (objectId == kObjectSelf) {
        const Variable *caller = ctx.execution.findArg(ArgKind::Caller);
        objectId = caller ? caller->objectId : kObjectInvalid;
    }

    // An optional object parameter is declared as OBJECT_INVALID in nwscript,
    // so scripts routinely pass an id that references nothing. That is what
    // this overload exists to express -- yield null instead of failing the
    // routine and halting the script around it.
    return objectId == kObjectSelf ? nullptr : ctx.game.getObjectById(objectId);
}

std::shared_ptr<Object> getObjectOrCaller(const std::vector<Variable> &args, int index, const RoutineContext &ctx) {
    if (index < 0 || index >= args.size()) {
        return getCaller(ctx);
    } else {
        return getObject(args, index, ctx);
    }
}

bool isScriptAbility(int ability) {
    return ability >= static_cast<int>(Ability::Strength) && ability <= static_cast<int>(Ability::Charisma);
}

std::shared_ptr<Creature> checkCreature(const std::shared_ptr<Object> &object) {
    throwIfObjectNotCreature(object);
    return std::static_pointer_cast<Creature>(object);
}

std::shared_ptr<Door> checkDoor(const std::shared_ptr<Object> &object) {
    throwIfObjectNotDoor(object);
    return std::static_pointer_cast<Door>(object);
}

std::shared_ptr<Placeable> checkPlaceable(const std::shared_ptr<Object> &object) {
    throwIfObjectNotPlaceable(object);
    return std::static_pointer_cast<Placeable>(object);
}

std::shared_ptr<Item> checkItem(const std::shared_ptr<Object> &object) {
    throwIfObjectNotItem(object);
    return std::static_pointer_cast<Item>(object);
}

std::shared_ptr<Sound> checkSound(const std::shared_ptr<Object> &object) {
    throwIfObjectNotSound(object);
    return std::static_pointer_cast<Sound>(object);
}

std::shared_ptr<Area> checkArea(const std::shared_ptr<Object> &object) {
    throwIfObjectNotArea(object);
    return std::static_pointer_cast<Area>(object);
}

} // namespace game

} // namespace reone
