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
#include <limits>
#include <optional>
#include <set>

#include "reone/game/combatfeedback.h"
#include "reone/game/combattables.h"
#include "reone/game/d20/class.h"
#include "reone/game/effect/abilitydecrease.h"
#include "reone/game/effect/abilityincrease.h"
#include "reone/game/effect/acdecrease.h"
#include "reone/game/effect/acincrease.h"
#include "reone/game/effect/assureddeflection.h"
#include "reone/game/effect/assuredhit.h"
#include "reone/game/effect/attackdecrease.h"
#include "reone/game/effect/attackincrease.h"
#include "reone/game/effect/blasterdeflectionincrease.h"
#include "reone/game/effect/bonusfeat.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/damage.h"
#include "reone/game/effect/damagedecrease.h"
#include "reone/game/effect/damageimmunitydecrease.h"
#include "reone/game/effect/damageimmunityincrease.h"
#include "reone/game/effect/damageincrease.h"
#include "reone/game/effect/damageresistance.h"
#include "reone/game/effect/disguise.h"
#include "reone/game/effect/factionmodifier.h"
#include "reone/game/effect/forceresistancedecrease.h"
#include "reone/game/effect/forceresistanceincrease.h"
#include "reone/game/effect/haste.h"
#include "reone/game/effect/heal.h"
#include "reone/game/effect/immunity.h"
#include "reone/game/effect/modifyattacks.h"
#include "reone/game/effect/movementspeeddecrease.h"
#include "reone/game/effect/movementspeedincrease.h"
#include "reone/game/effect/purealignmentpowers.h"
#include "reone/game/effect/regenerate.h"
#include "reone/game/effect/savingthrowdecrease.h"
#include "reone/game/effect/savingthrowincrease.h"
#include "reone/game/effect/skilldecrease.h"
#include "reone/game/effect/skillincrease.h"
#include "reone/game/effect/temporaryforcepoints.h"
#include "reone/game/effect/temporaryhitpoints.h"
#include "reone/game/effect/vpregenmodifier.h"
#include "reone/game/forcerules.h"
#include "reone/game/game.h"
#include "reone/game/object.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/reputes.h"

namespace reone {

namespace game {

// The most a creature's speed can be lowered, in percent.
static constexpr int kMaxMovementSpeedDecrease = 99;

EffectApplicationResult AbilityIncreaseEffect::onApply(Object &object, EffectInstance &instance) {
    // A restored effect is kept on the dead and dying; the other checks apply
    // as ever, whatever the effect's duration.
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Rejected;
    }
    return admitsAbilityEffect(!instance.restoring && creature->isDead(),
                               !instance.restoring && creature->isTemporarilyDead(),
                               instance.integerParameter(1), false, creature->plotFlag())
               ? EffectApplicationResult::Retained
               : EffectApplicationResult::Rejected;
}

namespace {

enum class PureAlignmentClassGroup {
    None,
    Force,
    Strength,
    Vitality
};

// Consulars and their prestige classes draw on the Force, Guardians and theirs
// on strength, Sentinels and theirs on vitality. KotOR has only the base classes.
PureAlignmentClassGroup pureAlignmentClassGroup(ClassType clazz, bool tsl) {
    switch (clazz) {
    case ClassType::JediConsular:
        return PureAlignmentClassGroup::Force;
    case ClassType::JediGuardian:
        return PureAlignmentClassGroup::Strength;
    case ClassType::JediSentinel:
        return PureAlignmentClassGroup::Vitality;
    case ClassType::JediMaster:
    case ClassType::SithLord:
        return tsl ? PureAlignmentClassGroup::Force : PureAlignmentClassGroup::None;
    case ClassType::JediWeaponMaster:
    case ClassType::SithMarauder:
        return tsl ? PureAlignmentClassGroup::Strength : PureAlignmentClassGroup::None;
    case ClassType::JediWatchman:
    case ClassType::SithAssassin:
        return tsl ? PureAlignmentClassGroup::Vitality : PureAlignmentClassGroup::None;
    default:
        return PureAlignmentClassGroup::None;
    }
}

// The bonuses of the pure alignment powers; their damage bonus and poison
// immunity count against every race.
constexpr int kPureAlignmentAbilityBonus = 3;
constexpr int kPureEvilDamageBonus = 8;
constexpr int kPureEvilDamageType = 3;
constexpr int kAllRacesSelector = 28;

} // namespace

EffectApplicationResult PureAlignmentPowersEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Rejected;
    }
    const bool tsl = object.game().isTSL();
    const bool good = type() == EffectType::PureGoodPowers;
    // The powers' bonuses are laid afresh whenever they are applied, restored
    // powers included.
    const auto child = [&instance](const std::shared_ptr<Effect> &effect) {
        auto result = instance.linkedChild(effect);
        result.markGeneratedForLoad();
        result.restoring = false;
        return result;
    };
    const auto raiseAbility = [&](Ability ability) {
        object.applyEffect(child(std::make_shared<AbilityIncreaseEffect>(ability, kPureAlignmentAbilityBonus)));
    };

    // Only the player character gains by them, whoever is being controlled,
    // and once for each group its classes are of: a Guardian and its prestige
    // class share one bonus.
    if (creature->isPC()) {
        std::set<PureAlignmentClassGroup> groups;
        for (const auto &[clazz, level] : creature->attributes().classLevels()) {
            groups.insert(pureAlignmentClassGroup(clazz->type(), tsl));
        }
        for (const auto group : groups) {
            switch (group) {
            case PureAlignmentClassGroup::Force:
                // The evil powers' Force points are part of the maximum.
                if (good) {
                    raiseAbility(tsl ? Ability::Wisdom : Ability::Charisma);
                }
                break;
            case PureAlignmentClassGroup::Strength:
                if (good) {
                    raiseAbility(Ability::Strength);
                } else {
                    // One increase for the main hand, one for the off hand.
                    for (int hand : {1, 2}) {
                        auto damage = child(std::make_shared<DamageIncreaseEffect>(
                            kPureEvilDamageBonus, static_cast<DamageType>(kPureEvilDamageType)));
                        damage.setIntegerParameter(2, kAllRacesSelector);
                        damage.setIntegerParameter(5, hand);
                        object.applyEffect(std::move(damage));
                    }
                }
                break;
            case PureAlignmentClassGroup::Vitality:
                if (good) {
                    raiseAbility(Ability::Constitution);
                } else if (tsl) {
                    raiseAbility(Ability::Dexterity);
                } else {
                    auto immunity = child(std::make_shared<ImmunityEffect>(ImmunityType::Poison));
                    immunity.setIntegerParameter(1, kAllRacesSelector);
                    object.applyEffect(std::move(immunity));
                }
                break;
            case PureAlignmentClassGroup::None:
                break;
            }
        }
    }

    const int icon = good ? kPureGoodEffectIcon : (tsl ? kPureEvilEffectIcon : kKotorPureEvilEffectIcon);
    object.applyEffect(child(std::make_shared<EffectIconMarkerEffect>(icon)));
    return EffectApplicationResult::Retained;
}

EffectApplicationResult AbilityDecreaseEffect::onApply(Object &object, EffectInstance &instance) {
    // A restored effect is kept on the dead and dying; the other checks apply
    // as ever, whatever the effect's duration.
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Rejected;
    }
    auto creator = instance.boundCreator();
    const bool immune = creature->hasEffectImmunity(ImmunityType::AbilityDecrease,
                                                    Creature::asCreature(creator));
    return !immune && admitsAbilityEffect(!instance.restoring && creature->isDead(),
                                          !instance.restoring && creature->isTemporarilyDead(),
                                          instance.integerParameter(1), true, creature->plotFlag())
               ? EffectApplicationResult::Retained
               : EffectApplicationResult::Rejected;
}

EffectApplicationResult ACIncreaseEffect::onApply(Object &object, EffectInstance &instance) {
    if (isa<Creature>(&object) && instance.integerParameter(1) <= 0) {
        return EffectApplicationResult::Rejected;
    }
    return EffectApplicationResult::Retained;
}

EffectApplicationResult ACDecreaseEffect::onApply(
    Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    if (instance.integerParameter(1) <= 0 || creature->plotFlag()) {
        return EffectApplicationResult::Rejected;
    }
    auto creator = instance.boundCreator();
    return creature->hasEffectImmunity(ImmunityType::AcDecrease, Creature::asCreature(creator))
               ? EffectApplicationResult::Rejected
               : EffectApplicationResult::Retained;
}

EffectApplicationResult AttackIncreaseEffect::onApply(Object &object, EffectInstance &instance) {
    if (isa<Creature>(&object) && instance.integerParameter(0) <= 0) {
        return EffectApplicationResult::Rejected;
    }
    return EffectApplicationResult::Retained;
}

EffectApplicationResult AttackDecreaseEffect::onApply(
    Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    if (instance.integerParameter(0) <= 0 || creature->plotFlag()) {
        return EffectApplicationResult::Rejected;
    }
    auto creator = instance.boundCreator();
    return creature->hasEffectImmunity(ImmunityType::AttackDecrease, Creature::asCreature(creator))
               ? EffectApplicationResult::Rejected
               : EffectApplicationResult::Retained;
}

EffectApplicationResult AssuredHitEffect::onApply(Object &object, EffectInstance &) {
    auto *creature = dyn_cast<Creature>(&object);
    return creature && creature->applyAssuredHit()
               ? EffectApplicationResult::Retained
               : EffectApplicationResult::Rejected;
}

void AssuredHitEffect::onRemove(Object &object, const EffectInstance &) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->removeAssuredHit();
    }
}

EffectApplicationResult AssuredDeflectionEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    return creature && creature->applyAssuredDeflection(instance.integerParameter(0))
               ? EffectApplicationResult::Retained
               : EffectApplicationResult::Rejected;
}

void AssuredDeflectionEffect::onRemove(Object &object, const EffectInstance &) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->removeAssuredDeflection();
    }
}

EffectApplicationResult BlasterDeflectionIncreaseEffect::onApply(Object &object, EffectInstance &) {
    // Deflection reads the kept record; applying it changes nothing else.
    return EffectApplicationResult::Retained;
}

EffectApplicationResult DamageIncreaseEffect::onApply(Object &, EffectInstance &) {
    // Attack damage reads retained increases when it is rolled.
    return EffectApplicationResult::Retained;
}

EffectApplicationResult DamageDecreaseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    const auto creator = instance.boundCreator();
    if (creature && creature->hasEffectImmunity(ImmunityType::DamageDecrease, Creature::asCreature(creator))) {
        return EffectApplicationResult::Rejected;
    }
    return EffectApplicationResult::Retained;
}

// Damage immunity is the sum of every change with the same damage types, the
// increases less the decreases.
static int sumImmunityChangesWithout(const Object &object, const EffectInstance &instance) {
    int sum = 0;
    for (const EffectInstance &applied : object.effects()) {
        if (applied.applicationOrder == instance.applicationOrder ||
            applied.integerParameter(0) != instance.integerParameter(0)) {
            continue;
        }
        if (applied.type() == EffectType::DamageImmunityIncrease) {
            sum += applied.integerParameter(1);
        } else if (applied.type() == EffectType::DamageImmunityDecrease) {
            sum -= applied.integerParameter(1);
        }
    }
    return sum;
}

EffectApplicationResult DamageImmunityIncreaseEffect::onApply(
    Object &object, EffectInstance &instance) {
    const int percentImmunity = instance.integerParameter(1);
    if (percentImmunity < 0) {
        return EffectApplicationResult::Rejected;
    }
    object.setDamageImmunity(instance.integerParameter(0), sumImmunityChangesWithout(object, instance) + percentImmunity);
    return EffectApplicationResult::Retained;
}

void DamageImmunityIncreaseEffect::onRemove(Object &object, const EffectInstance &instance) {
    object.setDamageImmunity(instance.integerParameter(0), sumImmunityChangesWithout(object, instance));
}

EffectApplicationResult DamageImmunityDecreaseEffect::onApply(
    Object &object, EffectInstance &instance) {
    const int percentImmunity = instance.integerParameter(1);
    if (percentImmunity < 0 || object.plotFlag()) {
        return EffectApplicationResult::Rejected;
    }
    auto *target = dyn_cast<Creature>(&object);
    if (target) {
        auto creator = instance.boundCreator();
        if (target->hasEffectImmunity(ImmunityType::DamageImmunityDecrease,
                                      Creature::asCreature(creator))) {
            return EffectApplicationResult::Rejected;
        }
    }
    object.setDamageImmunity(instance.integerParameter(0), sumImmunityChangesWithout(object, instance) - percentImmunity);
    return EffectApplicationResult::Retained;
}

void DamageImmunityDecreaseEffect::onRemove(Object &object, const EffectInstance &instance) {
    object.setDamageImmunity(instance.integerParameter(0), sumImmunityChangesWithout(object, instance));
}

EffectApplicationResult DamageResistanceEffect::onApply(Object &, EffectInstance &) {
    return EffectApplicationResult::Retained;
}

EffectApplicationResult ImmunityEffect::onApply(Object &object, EffectInstance &) {
    // The immunity checks read the kept record; applying it changes nothing else.
    return EffectApplicationResult::Retained;
}

EffectApplicationResult ForceResistanceIncreaseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    const int amount = instance.integerParameter(0);
    if (amount < 0) {
        return EffectApplicationResult::Rejected;
    }
    creature->forceResistance().applyIncrease(amount);
    return EffectApplicationResult::Retained;
}

void ForceResistanceIncreaseEffect::onRemove(Object &object, const EffectInstance &instance) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->forceResistance().rebuildWithout(object.effects(), instance);
    }
}

EffectApplicationResult ForceResistanceDecreaseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    auto creator = instance.boundCreator();
    if (creature->hasEffectImmunity(ImmunityType::ForceResistanceDecrease, Creature::asCreature(creator))) {
        return EffectApplicationResult::Rejected;
    }
    const int amount = instance.integerParameter(0);
    if (amount < 0 || object.plotFlag()) {
        return EffectApplicationResult::Rejected;
    }
    creature->forceResistance().applyDecrease(amount);
    return EffectApplicationResult::Retained;
}

void ForceResistanceDecreaseEffect::onRemove(Object &object, const EffectInstance &instance) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->forceResistance().rebuildWithout(object.effects(), instance);
    }
}

EffectApplicationResult ModifyAttacksEffect::onApply(Object &, EffectInstance &) {
    // A marker: a round counts the attacks it gives (Creature::modifiedAttacks).
    return EffectApplicationResult::Retained;
}

EffectApplicationResult MovementSpeedIncreaseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (creature) {
        instance.setIntegerParameter(0, normalizeMovementSpeedIncrease(instance.integerParameter(0)));
        creature->multiplyMovementRate(getMovementSpeedMultiplier(true, instance.integerParameter(0)));
    }
    return EffectApplicationResult::Retained;
}

void MovementSpeedIncreaseEffect::onRemove(Object &object, const EffectInstance &instance) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->recomputeMovementRate(instance.id);
    }
}

EffectApplicationResult MovementSpeedDecreaseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (creature) {
        // A creature cannot be slowed by all of its speed or more.
        auto creator = instance.boundCreator();
        if (creature->hasEffectImmunity(ImmunityType::MovementSpeedDecrease,
                                        Creature::asCreature(creator)) ||
            instance.integerParameter(0) > kMaxMovementSpeedDecrease || creature->plotFlag()) {
            return EffectApplicationResult::Rejected;
        }
        creature->multiplyMovementRate(getMovementSpeedMultiplier(false, instance.integerParameter(0)));
    }
    return EffectApplicationResult::Retained;
}

void MovementSpeedDecreaseEffect::onRemove(Object &object, const EffectInstance &instance) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->recomputeMovementRate(instance.id);
    }
}

EffectApplicationResult SavingThrowIncreaseEffect::onApply(Object &object, EffectInstance &instance) {
    if (isa<Creature>(&object) && instance.integerParameter(0) <= 0) {
        return EffectApplicationResult::Rejected;
    }
    return EffectApplicationResult::Retained;
}

EffectApplicationResult SavingThrowDecreaseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    auto creator = instance.boundCreator();
    const bool immune = creature->hasEffectImmunity(ImmunityType::SavingThrowDecrease,
                                                    Creature::asCreature(creator));
    return instance.integerParameter(0) > 0 && !creature->plotFlag() && !immune
               ? EffectApplicationResult::Retained
               : EffectApplicationResult::Rejected;
}

EffectApplicationResult BonusFeatEffect::onApply(Object &object, EffectInstance &) {
    return isa<Creature>(&object) ? EffectApplicationResult::Retained : EffectApplicationResult::Rejected;
}

EffectApplicationResult SkillIncreaseEffect::onApply(Object &object, EffectInstance &instance) {
    return isa<Creature>(&object) && instance.integerParameter(1) >= 0
               ? EffectApplicationResult::Retained
               : EffectApplicationResult::Rejected;
}

EffectApplicationResult SkillDecreaseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature || instance.integerParameter(1) < 0 || object.plotFlag()) {
        return EffectApplicationResult::Rejected;
    }
    const auto creator = instance.boundCreator();
    return creature->hasEffectImmunity(ImmunityType::SkillDecrease, Creature::asCreature(creator))
               ? EffectApplicationResult::Rejected
               : EffectApplicationResult::Retained;
}

EffectApplicationResult TemporaryHitPointsEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    creature->addTemporaryHitPoints(instance.integerParameter(0), instance.restoring);
    return EffectApplicationResult::Retained;
}

void TemporaryHitPointsEffect::onRemove(Object &object, const EffectInstance &instance) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->removeTemporaryHitPoints(instance.integerParameter(0));
    }
}

EffectApplicationResult TemporaryForcePointsEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    creature->addTemporaryForcePoints(instance.integerParameter(0), instance.restoring);
    return EffectApplicationResult::Retained;
}

void TemporaryForcePointsEffect::onRemove(Object &object, const EffectInstance &instance) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->removeTemporaryForcePoints(instance.integerParameter(0));
    }
}

EffectApplicationResult RegenerateEffect::onApply(Object &object, EffectInstance &instance) {
    if (isa<Creature>(&object)) {
        // Every application starts the interval afresh, a restored one
        // included, on the creature's own time, which it heals by.
        const auto &game = object.game();
        instance.setIntegerParameter(2, static_cast<int>(game.activeTimeDay(object)));
        instance.setIntegerParameter(3, static_cast<int>(game.activeTimeOfDay(object)));
    }
    return EffectApplicationResult::Retained;
}

void RegenerateEffect::onUpdate(Object &object, const EffectInstance &instance, float dt) {
    auto *creature = dyn_cast<Creature>(&object);
    auto &game = object.game();
    if (object.isDead()) {
        return;
    }
    // Nothing regenerates on a party member at no vitality.
    if (creature && creature->isTemporarilyDead()) {
        return;
    }
    // A full pool regenerates no more.
    const int selector = instance.integerParameter(4);
    if (creature && selector == HealEffect::kForcePointsResource) {
        if (creature->currentForceWithoutTemporary() >= creature->maxForcePoints()) {
            return;
        }
    } else if (object.currentHitPointsWithoutTemporary() >= object.maxHitPoints()) {
        return;
    }

    // Regeneration runs on the creature's own time, which a time stop may
    // leave running. The time since the last heal must exceed the interval,
    // which is short and fixed for an interval of 0, whatever the frame rate.
    // With an interval below 0 it never heals. A last heal ahead of now counts
    // from now.
    int interval = instance.integerParameter(1);
    if (interval < 0) {
        return;
    }
    if (interval == 0) {
        interval = kShortestIntervalMilliseconds;
    }
    const uint64_t now = game.activeTimeMilliseconds(object);
    uint32_t healDay = static_cast<uint32_t>(instance.integerParameter(2));
    uint32_t healTime = static_cast<uint32_t>(instance.integerParameter(3));
    if (game.clampStamp(healDay, healTime, now)) {
        if (auto record = object.findEffectApplication(instance.applicationOrder)) {
            record->get().setIntegerParameter(2, static_cast<int>(healDay));
            record->get().setIntegerParameter(3, static_cast<int>(healTime));
        }
    }
    const uint64_t elapsed = game.millisecondsSince(now, healDay, healTime);
    const uint64_t step = static_cast<uint64_t>(interval);
    if (elapsed <= step) {
        return;
    }
    // A frame longer than the interval gives a heal for each whole interval
    // gone by, so a slow frame heals as a fast one would; the next interval is
    // timed from when the last of them was due. The clock, which counts whole
    // milliseconds, may move one more than the frame has. A longer gap missed
    // no heals and gives one: a pool that was full, a party member that was
    // down, a time skip. Nothing is due past the end of a temporary effect,
    // which the frame may reach beyond.
    const bool frameLong = elapsed <= step + getWholeMilliseconds(dt) + 1;
    uint64_t heals = 1;
    if (isWorldTimeStamped(healDay, healTime) && frameLong) {
        const uint64_t last = instance.durationType() == DurationType::Temporary
                                  ? std::min(now, game.toWorldMilliseconds(instance.expiryDay, instance.expiryTime))
                                  : now;
        heals = game.millisecondsSince(last, healDay, healTime) / step;
        if (heals == 0) {
            return;
        }
    }
    game.advanceStamp(healDay, healTime, heals * step, now);
    const int64_t amount = static_cast<int64_t>(instance.integerParameter(0)) * static_cast<int64_t>(heals);

    auto heal = std::make_shared<HealEffect>(static_cast<int>(std::clamp<int64_t>(
        amount, std::numeric_limits<int>::min(), std::numeric_limits<int>::max())));
    auto child = heal->saveFacingInstance();
    child.effect = heal;
    child.setDuration(DurationType::Instant, 0.0f);
    child.setIntegerParameter(1, selector);
    if (game.isTSL()) {
        child.setIntegerParameter(2, 1);
    }
    child.creatorId = instance.creatorId;
    child.creator = instance.creator;
    // The heal takes the spell its creator is casting now, not the
    // regeneration's.
    if (auto creator = instance.boundCreator()) {
        child.spellId = creator->effectSpellId();
    }
    // The heal can change the effect list, which \p instance is part of, so
    // the regeneration is found again before the time of the heal is kept.
    const uint64_t order = instance.applicationOrder;
    object.applyEffect(std::move(child));
    if (auto record = object.findEffectApplication(order)) {
        record->get().setIntegerParameter(2, static_cast<int>(healDay));
        record->get().setIntegerParameter(3, static_cast<int>(healTime));
    }
}

EffectApplicationResult VPRegenModifierEffect::onApply(Object &, EffectInstance &) {
    // A marker: vitality regeneration reads its percentage.
    return EffectApplicationResult::Retained;
}

namespace {

// Haste makes a creature half again as fast, with a dodge bonus to its
// defence; slow halves its speed, keeps it from running and costs it defence,
// attack and Reflex.
constexpr int kHasteSpeedPercent = 150;
constexpr int kHasteDefenceBonus = 4;
constexpr int kSlowSpeedPercent = 50;
constexpr int kSlowPenalty = 2;

void changeHasteSlowInternal(Object &object, HasteSlowTransition transition,
                             std::optional<std::reference_wrapper<const EffectInstance>> applyingRoot) {
    if (transition.before == transition.after) {
        return;
    }
    if (transition.before != 0) {
        const auto previousType = transition.before > 0 ? SavedEffectTypes::hasteInternal : SavedEffectTypes::slowInternal;
        for (const auto &record : object.effects()) {
            if (record.serializedType > previousType) {
                break;
            }
            if (record.serializedType == previousType) {
                const auto id = record.id;
                object.removeEffectsById(id);
                break;
            }
        }
    } else {
        object.applyEffect(makeHasteSlowInternal(transition.after, applyingRoot));
    }
}

} // namespace

EffectApplicationResult HasteSlowEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature) {
        return EffectApplicationResult::Retained;
    }
    const auto creator = instance.boundCreator();
    // A slow checks immunity even when restored; a haste does not.
    if (instance.serializedType == SavedEffectTypes::slow &&
        hasSlowImmunity(*creature, Creature::asCreature(creator))) {
        addSlowImmunityFeedback(object.game(), creator, *creature);
        return EffectApplicationResult::Rejected;
    }
    changeHasteSlowInternal(object, getHasteSlowTransition(object.effects(), instance.serializedType, false), instance);
    return EffectApplicationResult::Retained;
}

void HasteSlowEffect::onRemove(Object &object, const EffectInstance &instance) {
    if (isa<Creature>(&object)) {
        changeHasteSlowInternal(object, getHasteSlowTransition(object.effects(), instance.serializedType, true), std::nullopt);
    }
}

EffectInstance HasteSlowInternalEffect::saveFacingInstance() const {
    auto record = Effect::saveFacingInstance();
    record.serializedType = _haste ? SavedEffectTypes::hasteInternal : SavedEffectTypes::slowInternal;
    return record;
}

EffectApplicationResult HasteSlowInternalEffect::onApply(Object &object, EffectInstance &instance) {
    if (!isa<Creature>(&object)) {
        return EffectApplicationResult::Retained;
    }
    std::vector<EffectInstance> members;
    if (_haste) {
        members.push_back(instance.linkedChild(std::make_shared<MovementSpeedIncreaseEffect>(kHasteSpeedPercent)));
        members.push_back(instance.linkedChild(std::make_shared<ACIncreaseEffect>(kHasteDefenceBonus, ACBonus::Dodge, kPhysicalDamageTypeFlags)));
    } else {
        members = {
            instance.linkedChild(std::make_shared<MovementSpeedDecreaseEffect>(kSlowSpeedPercent)),
            instance.linkedChild(std::make_shared<ACDecreaseEffect>(kSlowPenalty, ACBonus::Dodge, kPhysicalDamageTypeFlags)),
            instance.linkedChild(std::make_shared<AttackDecreaseEffect>(kSlowPenalty, AttackBonus::Misc)),
            instance.linkedChild(std::make_shared<SavingThrowDecreaseEffect>(static_cast<int>(SavingThrow::Reflex), kSlowPenalty, SavingThrowType::All)),
            instance.linkedChild(std::make_shared<LimitMovementSpeedEffect>())};
    }
    for (auto &member : members) {
        member.markGeneratedForLoad();
    }
    object.applyEffectPackage(members);
    return EffectApplicationResult::Retained;
}

EffectApplicationResult DisguiseEffect::onApply(Object &object, EffectInstance &instance) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature || (!instance.restoring && creature->isDead())) {
        return EffectApplicationResult::Rejected;
    }
    // A new disguise ends the one before it.
    for (const auto &record : object.effects()) {
        if (record.serializedType != SavedEffectTypes::disguise || record.id == instance.id) {
            continue;
        }
        object.removeEffectsById(record.id);
        break;
    }
    creature->applyDisguiseAppearance(instance.integerParameter(0), !instance.restoring);
    return EffectApplicationResult::Retained;
}

void DisguiseEffect::onRemove(Object &object, const EffectInstance &) {
    auto *creature = dyn_cast<Creature>(&object);
    if (!creature || (creature->isDead() && !creature->actsAsPC() && object.isDestroyable())) {
        return;
    }
    creature->removeDisguiseAppearance();
}

namespace {

std::optional<Faction> factionOf(Object &object) {
    if (auto *creature = dyn_cast<Creature>(&object)) {
        return creature->faction();
    }
    if (auto *door = dyn_cast<Door>(&object)) {
        return door->faction();
    }
    if (auto *placeable = dyn_cast<Placeable>(&object)) {
        return placeable->faction();
    }
    if (auto *trigger = dyn_cast<Trigger>(&object)) {
        return trigger->faction();
    }
    return std::nullopt;
}

// Placeables and triggers only record the faction. Creatures and doors change
// membership and drop their actions; a creature that is not dead then forgets
// what it perceived and looks around anew.
void changeFaction(Object &object, Faction faction) {
    if (auto *placeable = dyn_cast<Placeable>(&object)) {
        placeable->setFaction(faction);
        return;
    }
    if (auto *trigger = dyn_cast<Trigger>(&object)) {
        trigger->setFaction(faction);
        return;
    }
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->setFaction(faction);
    } else if (auto *door = dyn_cast<Door>(&object)) {
        door->setFaction(faction);
    }
    object.clearAllActions(true);
    if (auto *creature = dyn_cast<Creature>(&object);
        creature && !creature->isDead() && !creature->isTemporarilyDead()) {
        creature->perceiveAfresh();
    }
}

// The newest faction change in force other than \p instance.
std::optional<std::reference_wrapper<const EffectInstance>> otherFactionChange(const Object &object, const EffectInstance &instance) {
    std::optional<std::reference_wrapper<const EffectInstance>> newest;
    for (const auto &record : object.effects()) {
        if (record.serializedType == SavedEffectTypes::factionModifier && record.hasLiveRuntimeSource() &&
            record.applicationOrder != instance.applicationOrder &&
            (!newest || record.applicationOrder > newest->get().applicationOrder)) {
            newest = std::cref(record);
        }
    }
    return newest;
}

bool isNpcFaction(const Object &object, int faction) {
    if (faction <= static_cast<int>(Faction::Player)) {
        return false;
    }
    return static_cast<size_t>(faction) < object.services().game.reputes.factionCount();
}

} // namespace

EffectApplicationResult FactionModifierEffect::onApply(Object &object, EffectInstance &instance) {
    // While the effect holds a creature, it is confused.
    if (instance.restoring) {
        if (auto *creature = dyn_cast<Creature>(&object)) {
            creature->setConfused(true);
        }
        return EffectApplicationResult::Retained;
    }
    const auto oldFaction = factionOf(object);
    const int newFaction = instance.integerParameter(0);
    if (!oldFaction || !isNpcFaction(object, newFaction)) {
        return EffectApplicationResult::Rejected;
    }
    if (auto *creature = dyn_cast<Creature>(&object); creature && creature->isPC()) {
        return EffectApplicationResult::Rejected;
    }

    const auto other = otherFactionChange(object, instance);
    instance.setIntegerParameter(1, other ? other->get().integerParameter(1) : static_cast<int>(*oldFaction));
    changeFaction(object, static_cast<Faction>(newFaction));
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->setConfused(true);
    }
    return EffectApplicationResult::Retained;
}

void FactionModifierEffect::onRemove(Object &object, const EffectInstance &instance) {
    const auto other = otherFactionChange(object, instance);
    // The end of a confusion power clears the global its script set, unless
    // the same power is still at work on the object.
    const bool powerAtWork = other && other->get().spellId == instance.spellId;
    switch (powerAtWork ? SpellType::All : static_cast<SpellType>(instance.spellId)) {
    case SpellType::BeastConfusion:
        object.game().setGlobalNumber("000_Beast_Conf_Active", 0);
        break;
    case SpellType::Confusion:
        object.game().setGlobalNumber("000_Human_Conf_Active", 0);
        break;
    case SpellType::DroidConfusion:
        object.game().setGlobalNumber("000_Droid_Conf_Active", 0);
        break;
    default:
        break;
    }
    // While another change is in force, the object keeps to that one.
    const auto faction = static_cast<Faction>(other ? other->get().integerParameter(0) : instance.integerParameter(1));
    if (!other || factionOf(object) != faction) {
        changeFaction(object, faction);
    }
    if (auto *creature = dyn_cast<Creature>(&object)) {
        creature->setConfused(other.has_value());
    }
}

} // namespace game

} // namespace reone
