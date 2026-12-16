/*
 * Copyright (c) 2025 The reone project contributors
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

#include "reone/game/attack.h"

#include <algorithm>
#include <cassert>
#include <initializer_list>
#include <limits>
#include <stdexcept>

#include <boost/algorithm/string.hpp>

#include "reone/game/action/movetoobject.h"
#include "reone/game/animations.h"
#include "reone/game/combatfeedback.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/effect/abilitydecrease.h"
#include "reone/game/effect/acdecrease.h"
#include "reone/game/effect/assassinate.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/death.h"
#include "reone/game/effect/destroyshields.h"
#include "reone/game/effect/forcejump.h"
#include "reone/game/effect/forcepushed.h"
#include "reone/game/effect/immunity.h"
#include "reone/game/effect/movementspeeddecrease.h"
#include "reone/game/effect/poison.h"
#include "reone/game/effect/stunned.h"
#include "reone/game/effect/visual.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/physicalcombatrules.h"
#include "reone/game/projectiles.h"
#include "reone/game/shaperules.h"
#include "reone/game/visualeffects.h"
#include "reone/graphics/animation.h"
#include "reone/scene/collision.h"
#include "reone/scene/graph.h"
#include "reone/system/arrayref.h"
#include "reone/system/randomutil.h"

namespace reone {

namespace game {

static constexpr int kUnarmedCriticalThreat = 1;
static constexpr float kSpecialAttackDefensePenaltyDuration = 3.0f;
static constexpr float kCriticalStrikeStunDuration = 6.0f;
static constexpr float kPowerAttackKnockdownDuration = 0.1f;
// Standard physical attack actions request a 1500-ms pause.
static constexpr int kPhysicalAttackPauseMilliseconds = 1500;
// A Force jump needs the target ten metres away or more, and the attacker's
// eye line to it clear from the eye height above each of them.
static constexpr float kForceJumpMinimumDistance2 = 100.0f;
static constexpr float kAttackEyeOffset = 0.01f;
static constexpr int kNoAttackSightStrRef = 1516;
// Reach is measured with a tenth of a metre to spare in TSL.
static constexpr float kAttackReachAllowance = 0.1f;
// An attacker outside the party stands off unless the square of its distance
// is at least the square of the desired distance less this.
static constexpr float kAttackStandOffAllowance = 0.2f;
// Square of the distance beyond which a party member says it moves to attack.
static constexpr float kMovingToAttackMessageDistance2 = 0.25f;
// Square of the distance beyond which an attacker runs to a door's stand-off
// point.
static constexpr float kDoorStandOffRunDistance2 = 3.0f;
// The turret that takes up attacks without ever swinging.
static constexpr const char *kNonSwingingTurretTag = "g_turretbl002";
// TSL Echani Strike I-III.
static constexpr int kEchaniStrikeFeat = 209;
// The ranks before TSL feats 221-223, whose unarmed hit may slow its target,
// and 228-230, whose ranged critical hit may assassinate it.
static constexpr int kSlowingUnarmedFeatBase = 220;
static constexpr int kAssassinateFeatBase = 227;
// The unarmed slowing hit's damage slot, movement penalty and duration.
static constexpr size_t kElectricalDamageSlot = 7;
static constexpr int kUnarmedSlowPercent = 50;
static constexpr float kUnarmedSlowDuration = 6.0f;
// The effect codes the combat feedback names a feat's effect by.
static constexpr int kEffectCodeConfusion = 1;
static constexpr int kEffectCodeFear = 2;
static constexpr int kEffectCodeStun = 4;
static constexpr int kEffectCodeParalysis = 5;
static constexpr int kEffectCodeSleep = 6;
static constexpr int kEffectCodeKnockdown = 14;
// Visual effects, effect icons and the drain of item on-hit properties.
static constexpr int kShieldBreakerVisual = 8001;
static constexpr int kAbilityDrainVisual = 91;
static constexpr int kAbilityDrainIcon = 28;
static constexpr int kAbilityDrainAmount = 1;
static constexpr int kAbilityDrainSeconds = 30;
static constexpr int kPoisonIcon = 23;
static constexpr int kSlayVisual = 50;

bool isPhysicalAttackFeat(FeatType feat) {
    switch (feat) {
    case FeatType::CriticalStrike:
    case FeatType::ImprovedCriticalStrike:
    case FeatType::MasterCriticalStrike:
    case FeatType::Flurry:
    case FeatType::ImprovedFlurry:
    case FeatType::WhirlwindAttack:
    case FeatType::PowerAttack:
    case FeatType::ImprovedPowerAttack:
    case FeatType::MasterPowerAttack:
    case FeatType::RapidShot:
    case FeatType::ImprovedRapidShot:
    case FeatType::MultiShot:
    case FeatType::SniperShot:
    case FeatType::ImprovedSniperShot:
    case FeatType::MasterSniperShot:
    case FeatType::PowerBlast:
    case FeatType::ImprovedPowerBlast:
    case FeatType::MasterPowerBlast:
    case FeatType::ShieldBreaker:
        return true;
    default:
        return false;
    }
}

bool isAttackTargetDown(const Object &target) {
    if (target.isDead()) {
        return true;
    }
    const auto *creature = dyn_cast<const Creature>(&target);
    return creature && creature->isTemporarilyDead();
}

static int getBaseCriticalThreat(const std::shared_ptr<Item> &weapon) {
    return weapon ? weapon->criticalThreat() : kUnarmedCriticalThreat;
}

static int getCriticalThreat(const std::shared_ptr<Item> &weapon, int threatBonus) {
    int threat = getBaseCriticalThreat(weapon);
    if (weapon && weapon->hasActiveProperty(ItemProperty::Keen)) {
        threat *= 2;
    }
    return threat + threatBonus;
}

struct AttackResolution {
    AttackResultType result {AttackResultType::Invalid};
    int roll {0};
    DefenseBreakdown defenseBreakdown;
    bool naturalTwenty {false};
    bool naturalOne {false};
    bool coupDeGrace {false};
    int criticalThreatThreshold {0};
    bool criticalThreatened {false};
    int criticalConfirmationRoll {0};
    int criticalConfirmationBonus {0};
    bool criticalConfirmed {false};
    // A confirmed critical hit the target's immunity turned into an ordinary hit.
    bool criticalHitImmune {false};
};

static AttackResolution computeAttack(
    const Creature &attacker,
    const Object &target,
    int attackBonus,
    int criticalThreat,
    int damageFlags,
    bool ranged,
    std::optional<AttackResultType> forcedResult,
    DeflectionBreakdown &deflection) {

    AttackResolution resolution;

    // Determine defense of a target
    const auto *targetCreature = dyn_cast<Creature>(&target);
    if (targetCreature) {
        resolution.defenseBreakdown = targetCreature->getDefenseBreakdown(
            attacker,
            damageFlags);
    }
    int defense = resolution.defenseBreakdown.total;

    // Consume the d20 before applying Coup de Grace's automatic result.
    resolution.roll = randomInt(1, 20);

    // Only a KotOR melee attack looks for a helpless target to finish off. The
    // attack is marked before its result is decided, a cutscene attack's too.
    resolution.coupDeGrace = !attacker.game().isTSL() &&
                             !ranged &&
                             targetCreature &&
                             targetCreature->isDebilitated() &&
                             targetCreature->attributes().getAggregateLevel() <= 4 &&
                             !targetCreature->isPartyMember();

    // A cutscene attack takes its result as given once the target's defense
    // is known; it keeps no roll and has no critical threat.
    if (forcedResult) {
        resolution.result = *forcedResult;
        resolution.roll = 0;
        return resolution;
    }

    if (resolution.coupDeGrace) {
        resolution.result = AttackResultType::AutomaticHit;
        resolution.roll = 20;
        return resolution;
    }

    if (attacker.hasAssuredHit()) {
        resolution.result = AttackResultType::HitSuccessful;
        debug(LogChannel::GameCombat, "computeAttack: assured hit: roll(%d)", resolution.roll);
        return resolution;
    }

    if (ranged && targetCreature) {
        resolution.result = targetCreature->resolveRangedDefense(
            attacker, damageFlags, resolution.roll + attackBonus, deflection);
        if (resolution.result != AttackResultType::Invalid) {
            return resolution;
        }
    }

    if (resolution.roll == 1) {
        resolution.result = AttackResultType::Miss;
        resolution.naturalOne = true;
        debug(LogChannel::GameCombat, "computeAttack: miss: roll(1)");
        return resolution;
    }

    if (resolution.roll != 20 &&
        (resolution.roll + attackBonus) < defense) {
        resolution.result = AttackResultType::Miss;
        debug(LogChannel::GameCombat, "computeAttack: miss: roll(%d), bonus(%d), defense(%d)", resolution.roll, attackBonus, defense);
        return resolution;
    }

    resolution.naturalTwenty = resolution.roll == 20;

    auto rightHand = attacker.getEquippedItem(InventorySlots::rightWeapon);
    bool rightHandLightsaber = rightHand && rightHand->isLightsaber();

    // Critical threat. In TSL, Soresu and Ataru move the final threshold,
    // after the weapon's threat, Keen and the special attack's threat are
    // combined.
    resolution.criticalThreatThreshold = getCriticalThreatThreshold(
        attacker.game().isTSL(),
        rightHandLightsaber,
        attacker.currentForm(),
        21 - criticalThreat);
    if (resolution.roll >= resolution.criticalThreatThreshold) {
        resolution.criticalThreatened = true;

        // Critical confirmation. Juyo contributes to confirmation only, not to
        // the original attack roll or the stored d20 result.
        resolution.criticalConfirmationRoll = randomInt(1, 20);
        resolution.criticalConfirmationBonus = getCriticalConfirmationBonus(
            attacker.game().isTSL(),
            rightHandLightsaber,
            attacker.currentForm());
        if ((resolution.criticalConfirmationRoll +
             resolution.criticalConfirmationBonus +
             attackBonus) >= defense) {
            resolution.criticalConfirmed = true;

            bool criticalHitImmune =
                targetCreature && targetCreature->hasEffectImmunity(
                                      ImmunityType::CriticalHit, attacker);
            resolution.criticalHitImmune = criticalHitImmune;
            if (!criticalHitImmune) {
                resolution.result = AttackResultType::CriticalHit;
                debug(LogChannel::GameCombat, "computeAttack: critical hit: roll(%d), confirmation(%d),"
                                              " bonus(%d), defense(%d), critical threat(%d)",
                      resolution.roll, resolution.criticalConfirmationRoll, attackBonus, defense, criticalThreat);
                return resolution;
            }
        }
    }

    resolution.result = AttackResultType::HitSuccessful;
    debug(LogChannel::GameCombat, "computeAttack: hit: roll(%d), bonus(%d), defense(%d),"
                                  " critical threat(%d)",
          resolution.roll, attackBonus, defense, criticalThreat);

    return resolution;
}

static int rollDamageDice(int numDice, int die) {
    int result = 0;
    for (int i = 0; i < numDice; ++i) {
        result += randomInt(1, die);
    }
    return result;
}

static int getResolvedCriticalMultiplier(
    const Creature &attacker,
    const std::shared_ptr<Item> &weapon,
    FeatType feat) {

    int baseMultiplier = weapon ? weapon->criticalHitMultiplier() : 2;
    auto rightHand = attacker.getEquippedItem(InventorySlots::rightWeapon);
    bool rightHandLightsaber = rightHand && rightHand->isLightsaber();
    bool tsl = attacker.game().isTSL();
    return baseMultiplier +
           getPowerAttackCriticalMultiplierBonus(tsl, feat) +
           getCriticalMultiplierBonus(
               tsl,
               rightHandLightsaber,
               attacker.currentForm());
}

/**
 * Rolls the damage of a hit with \p weapon. \p handType names the kind of
 * hand-specific modifiers an extra attack takes; \p handDiceMultiplier
 * multiplies their dice.
 */
static void computeWeaponDamage(
    const Creature &attacker, const Object &target, const std::shared_ptr<Item> &weapon,
    AttackBuffer::Source source, bool creatureWeapon, std::optional<AttackBonus> handType, AttackResultType result,
    bool criticalConfirmed, int criticalMultiplier, int handDiceMultiplier, int damageBonus, int sneakDice,
    DamagePacket &damage, DamageBreakdown &breakdown) {

    int multiplier = result == AttackResultType::CriticalHit
                         ? criticalMultiplier
                         : 1;
    bool offHand = source == AttackBuffer::Source::Offhand;
    PhysicalDamageBonus physicalBonus = attacker.getPhysicalDamageBonus(
        weapon,
        offHand);

    int baseDamage = 0;
    int amount = multiplier * (damageBonus + physicalBonus.total());
    if (!weapon->hasActiveProperty(ItemProperty::NoDamage)) {
        // A creature weapon's dice come from its Monster Damage property.
        const auto dice = creatureWeapon ? weapon->monsterDamageDice()
                                         : std::make_pair(weapon->numDice(), weapon->dieToRoll());
        for (int multiple = 0; multiple < multiplier; ++multiple) {
            baseDamage += rollDamageDice(dice.first, dice.second);
        }
        baseDamage *= attacker.getPhysicalDamageAutoBalanceFactor();
    }
    amount += baseDamage;
    // The sneak attack dice join the base damage once, whatever the critical.
    const int sneakDamage = rollDamageDice(sneakDice, 6);
    amount += sneakDamage;
    breakdown.sneakAttack = sneakDamage;

    int massiveCriticalDamage = attacker.getMassiveCriticalDamage(
        weapon, result == AttackResultType::CriticalHit);
    amount += massiveCriticalDamage;

    breakdown.strengthModifier =
        multiplier * physicalBonus.damageAbilityModifier;
    breakdown.weaponSpecialization =
        multiplier * physicalBonus.weaponSpecialization;
    breakdown.combatFeatDamage = multiplier * physicalBonus.combatFeatDamage;
    breakdown.preciseShotDamage = multiplier * physicalBonus.preciseShotDamage;
    breakdown.formDamage = multiplier * physicalBonus.formDamage;
    breakdown.otherSpecialBonus =
        multiplier * (damageBonus + physicalBonus.furyDamage) +
        massiveCriticalDamage;
    breakdown.criticalMultiplier = criticalConfirmed
                                       ? criticalMultiplier
                                       : 0;

    DamageType type = getPrimaryDamageType(weapon->damageFlags());
    if (baseDamage > 0) {
        breakdown.addRawDamage(baseDamage, type);
    }
    damage.addPhysicalBase(amount, type);
    damage.setDamageFlags(weapon->damageFlags());
    damage.setBaseDamageAmounts(breakdown.rawDamageSlots);
    const auto targetCreature = Creature::asCreature(target);
    attacker.addPhysicalDamageModifiers(
        damage,
        breakdown,
        targetCreature,
        weapon,
        offHand,
        handDiceMultiplier,
        DamageDiceRoll::Rolled,
        handType);
    damage.setPower(attacker.calculateDamagePower(
        targetCreature,
        weapon,
        offHand,
        handType));
    damage.setCutsDoors(weapon->cutsDoors());

    debug(LogChannel::GameCombat, "computeWeaponDamage: %s -> %s (%d)", attacker.tag(), target.tag(), damage.total());
}

/**
 * Whether \p attacker is a party member striking during a conversation. Such
 * a hit deals no damage, applies no item on-hit property, shows no hit visual
 * and makes no call-out.
 */
static bool isPartyHitInConversation(const Creature &attacker) {
    return attacker.game().isDialogUnderWay() && attacker.isPartyMember();
}

static void computeUnarmedDamage(
    const Creature &attacker, const Object &target, PhysicalAttackKind kind, std::optional<AttackBonus> handType,
    int damageFlags, const std::shared_ptr<Item> &unarmedGloves, AttackResultType result, bool criticalConfirmed, int criticalMultiplier,
    int damageBonus, int sneakDice, DamagePacket &damage, DamageBreakdown &breakdown) {

    int multiplier = result == AttackResultType::CriticalHit
                         ? criticalMultiplier
                         : 1;
    PhysicalDamageBonus physicalBonus = attacker.getPhysicalDamageBonus(
        nullptr,
        false,
        unarmedGloves);
    // The unarmed feat dice belong to unarmed attacks only, not to an empty
    // left creature slot.
    if (kind != PhysicalAttackKind::Unarmed && kind != PhysicalAttackKind::ExtraUnarmed) {
        physicalBonus.unarmedDice209 = 0;
        physicalBonus.unarmedDice212 = 0;
    }

    auto featDamage = rollUnarmedFeatDamage(
        physicalBonus.unarmedDice209, physicalBonus.unarmedDice212,
        [](int die) { return randomInt(1, die); });
    int baseDamage = 0;
    int amount = multiplier * (damageBonus + physicalBonus.total() + featDamage.total());
    breakdown.unarmedFeatDamage209 = multiplier * featDamage.rank209;
    breakdown.unarmedFeatDamage212 = multiplier * featDamage.rank212;
    for (int multiple = 0; multiple < multiplier; ++multiple) {
        baseDamage += randomInt(1, getOrdinaryUnarmedDamageDie(
                                       attacker.game().isTSL(), attacker.size()));
    }
    baseDamage *= attacker.getPhysicalDamageAutoBalanceFactor();
    amount += baseDamage;
    const int sneakDamage = rollDamageDice(sneakDice, 6);
    amount += sneakDamage;
    breakdown.sneakAttack = sneakDamage;

    int massiveCriticalDamage = attacker.getMassiveCriticalDamage(
        nullptr, result == AttackResultType::CriticalHit);
    amount += massiveCriticalDamage;

    breakdown.strengthModifier =
        multiplier * physicalBonus.damageAbilityModifier;
    breakdown.weaponSpecialization =
        multiplier * physicalBonus.weaponSpecialization;
    breakdown.combatFeatDamage = multiplier * physicalBonus.combatFeatDamage;
    breakdown.preciseShotDamage = multiplier * physicalBonus.preciseShotDamage;
    breakdown.formDamage = multiplier * physicalBonus.formDamage;
    breakdown.otherSpecialBonus =
        multiplier * (damageBonus + physicalBonus.furyDamage) +
        massiveCriticalDamage;
    breakdown.criticalMultiplier = criticalConfirmed
                                       ? criticalMultiplier
                                       : 0;

    const DamageType type = getPrimaryDamageType(damageFlags);
    if (baseDamage > 0) {
        breakdown.addRawDamage(baseDamage, type);
    }
    damage.addPhysicalBase(amount, type);
    damage.setDamageFlags(damageFlags);
    damage.setBaseDamageAmounts(breakdown.rawDamageSlots);
    const auto targetCreature = Creature::asCreature(target);
    attacker.addPhysicalDamageModifiers(
        damage,
        breakdown,
        targetCreature,
        nullptr,
        false,
        multiplier,
        DamageDiceRoll::Rolled,
        handType);
    damage.setPower(attacker.calculateDamagePower(
        targetCreature,
        nullptr,
        false,
        handType));

    debug(LogChannel::GameCombat, "computeUnarmedDamage: %s -> %s (%d)", attacker.tag(), target.tag(), damage.total());
}

static bool grantsExtraMainHandAttack(FeatType feat) {
    switch (feat) {
    case FeatType::Flurry:
    case FeatType::ImprovedFlurry:
    case FeatType::WhirlwindAttack:
    case FeatType::RapidShot:
    case FeatType::ImprovedRapidShot:
    case FeatType::MultiShot:
        return true;
    default:
        return false;
    }
}

static int getSpecialAttackThreatBonus(
    FeatType feat,
    const std::shared_ptr<Item> &weapon) {

    int multiplier = 0;
    switch (feat) {
    case FeatType::CriticalStrike:
    case FeatType::SniperShot:
        multiplier = 1;
        break;
    case FeatType::ImprovedCriticalStrike:
    case FeatType::ImprovedSniperShot:
        multiplier = 2;
        break;
    case FeatType::MasterCriticalStrike:
    case FeatType::MasterSniperShot:
        multiplier = 3;
        break;
    default:
        break;
    }
    return multiplier * getBaseCriticalThreat(weapon);
}

static bool isForceJumpFeat(FeatType feat) {
    return feat == FeatType::ForceJump || feat == FeatType::ForceJumpAdvanced || feat == FeatType::ForceJumpMastery;
}

/**
 * The feat a round's attacks are made with: none in a guard stance. With a
 * right-hand weapon it is the requested feat. Without one, KotOR makes plain
 * attacks; TSL keeps Shield Breaker, and a feat other than a Force Jump for a
 * holder of the complex unarmed animations.
 */
static FeatType getRoundAttackFeat(const Creature &attacker, FeatType feat) {
    if (feat == FeatType::Invalid || attacker.inGuardStance()) {
        return FeatType::Invalid;
    }
    if (attacker.getEquippedItem(InventorySlots::rightWeapon)) {
        return feat;
    }
    if (!attacker.game().isTSL()) {
        return FeatType::Invalid;
    }
    if (feat == FeatType::ShieldBreaker) {
        return feat;
    }
    return !isForceJumpFeat(feat) && attacker.hasEffectiveFeat(FeatType::ComplexUnarmedAnims) ? feat : FeatType::Invalid;
}

namespace {

/**
 * A round's attack counts. The round's count of attacks and its on-hand count
 * are each kept in a byte: the first attacks up to the on-hand count are
 * on-hand attacks, the rest off-hand ones. While the on-hand count is below
 * zero, the on-hand attacks are extra attacks.
 */
struct RoundAttackCounts {
    int total {0};
    int onHand {0};
    bool extra {false};
};

} // namespace

static RoundAttackCounts getRoundAttackCounts(int onHandAttacks, int offHandAttacks) {
    RoundAttackCounts counts;
    counts.total = (onHandAttacks + offHandAttacks) & 0xff;
    counts.onHand = std::min(counts.total, onHandAttacks & 0xff);
    counts.extra = onHandAttacks < 0;
    return counts;
}

bool AttackBuffer::addPhysicalAttacks(Creature &attacker, Object &target,
                                      FeatType feat) {
    const auto generation = ++_signalGeneration;
    // The requested feat still adds its extra attack when the round's attacks
    // are made without it.
    _feat = getRoundAttackFeat(attacker, feat);
    _discharges.clear();
    _nextDischarge = 0;
    _targetWorkReleased = false;
    _roundHistory.reset();
    _roundFields.reset();
    _recordRoll = 0;
    _recordModifier = 0;
    _recordDeflection = DeflectionBreakdown {};

    const bool tsl = attacker.game().isTSL();
    _cutsceneHitsAtRelease = _cutscene && tsl;
    // At most two extra attacks count. K1 counts none below zero; TSL has no
    // floor, so its on-hand count can fall below zero.
    const int bonusAttacks = std::clamp(attacker.modifiedAttacks(), tsl ? std::numeric_limits<int>::min() : 0, 2);
    int mainHandAttacks = 1 + bonusAttacks;
    if (grantsExtraMainHandAttack(feat)) {
        ++mainHandAttacks;
    }

    const auto main = attacker.getEquippedItem(InventorySlots::rightWeapon);
    if (grantsJuyoExtraOnHandAttack(tsl, main && main->isLightsaber(), attacker.currentForm())) {
        ++mainHandAttacks;
    }

    attacker.beginCombatAttack(target, _feat);
    if (generation != _signalGeneration) {
        return false;
    }
    // A ranged right-hand weapon makes the round ranged.
    if (main && main->isRanged()) {
        return addRangedAttacks(attacker, target, main, attacker.getOffhandAttackWeapon(), mainHandAttacks);
    }

    // A melee round also keeps one record, which each hit takes over when it is released.
    _roundHistory = std::make_shared<AttackHistory>();
    _roundHistory->type = static_cast<int>(_feat);
    _roundFields = std::make_shared<AttackEventFields>();

    // Later attacks take the first attack's type, which a feat without uses
    // left has cleared.
    auto selectedFeat = [&]() {
        return _attacks.empty() ? _feat : static_cast<FeatType>(_attacks.front().history->type);
    };
    size_t logicalIndex = 0;
    // With both hands empty, creature weapons replace the unarmed attacks. Every
    // attack uses the left creature weapon; the right and bite slots never attack.
    const bool creatureWeapons = !main && !attacker.getEquippedItem(InventorySlots::leftWeapon) &&
                                 (attacker.getEquippedItem(InventorySlots::cWeaponL) ||
                                  attacker.getEquippedItem(InventorySlots::cWeaponR) ||
                                  attacker.getEquippedItem(InventorySlots::cWeaponB));
    const auto creatureWeapon = creatureWeapons ? attacker.getEquippedItem(InventorySlots::cWeaponL)
                                                : std::shared_ptr<Item>();
    // An unarmed round has no offhand attack.
    const auto offhand = main ? attacker.getOffhandAttackWeapon() : std::shared_ptr<Item>();
    const auto counts = getRoundAttackCounts(mainHandAttacks, offhand ? 1 : 0);
    for (int i = 0; i < counts.onHand; ++i) {
        // Modified, feat, and form attacks are included in the on-hand count. They retain
        // the on-hand classification rather than becoming separate extra attacks.
        if (creatureWeapons) {
            const auto kind = creatureWeapon ? PhysicalAttackKind::CreatureWeapon : PhysicalAttackKind::None;
            if (!addPhysicalAttack(attacker, target, creatureWeapon, Source::Main, kind,
                                   logicalIndex++, selectedFeat(), creatureWeapon))
                return false;
            continue;
        }
        const auto kind = main ? (counts.extra ? PhysicalAttackKind::ExtraMainHand : PhysicalAttackKind::MainHand)
                               : (counts.extra ? PhysicalAttackKind::ExtraUnarmed : PhysicalAttackKind::Unarmed);
        if (!addPhysicalAttack(attacker, target, main, Source::Main, kind,
                               logicalIndex++, selectedFeat(), main))
            return false;
    }
    if (counts.total > counts.onHand &&
        !addPhysicalAttack(attacker, target, offhand, Source::Offhand,
                           PhysicalAttackKind::Offhand, logicalIndex,
                           selectedFeat(), offhand))
        return false;
    return true;
}

void AttackBuffer::appendTargetEffect(Attack &attack, std::shared_ptr<Effect> effect,
                                      DurationType durationType, float duration) {
    effect->setSaveFacingCreator(attack.sourceActor.resolve());
    auto instance = effect->saveFacingInstance();
    instance.effect = std::move(effect);
    instance.setDuration(durationType, duration);
    attack.targetEffects.push_back(std::move(instance));
}

void AttackBuffer::resolveUnarmedPassive(Attack &attack, Creature &attacker, Creature &target) {
    if (attack.kind != PhysicalAttackKind::Unarmed &&
        attack.kind != PhysicalAttackKind::ExtraUnarmed)
        return;

    // This family (221-223) is distinct from the base-damage feat families.
    int rank = 0;
    for (int candidate = 3; candidate != 0; --candidate) {
        if (attacker.hasEffectiveFeat(static_cast<FeatType>(kSlowingUnarmedFeatBase + candidate))) {
            rank = candidate;
            break;
        }
    }
    if (rank == 0 || !isAttackSuccessful(attack.result)) {
        return;
    }

    int amount = 0;
    for (int die = 0; die < rank; ++die) {
        amount += randomInt(1, 6);
    }
    appendTargetEffect(attack, DamageEffect::fromResolvedAttackAmount(amount, kElectricalDamageSlot),
                       DurationType::Instant, 0.0f);

    // The damage is dealt whatever the target's immunity, chance or save
    // against the slow.
    auto movement = attacker.game().newEffect<MovementSpeedDecreaseEffect>(kUnarmedSlowPercent);
    movement->setCategory(EffectCategory::Magical);
    movement->setSaveFacingCreator(attack.sourceActor.resolve());
    if (target.isEffectLinkImmune(*movement)) {
        return;
    }
    // The chance is 10, 15 or 20 percent by rank.
    const int proc = randomInt(0, 99);
    if ((rank == 1 && proc >= 10) || (rank == 2 && proc >= 15) ||
        (rank == 3 && proc > 19))
        return;
    const int dc = attacker.getSpellLevel(false) + 15;
    if (rollDeferredSave(attack, attacker, target, dc) == SavingThrowResult::Failed) {
        appendTargetEffect(attack, std::move(movement), DurationType::Temporary, kUnarmedSlowDuration);
    }
}

// A feat or passive's saving throw is reported with the hit: its save line,
// and the record the hit's effect-application line reads.
SavingThrowResult AttackBuffer::rollDeferredSave(Attack &attack, const Creature &attacker, Creature &target, int dc) {
    const auto save = target.getSavingThrowBreakdown(SavingThrow::Fortitude, SavingThrowType::All, attacker);
    const int roll = randomInt(1, 20);
    const int total = roll + save.total();
    const auto result = target.getSavingThrowResult(total, dc, SavingThrowType::All, attacker);
    attack.deferredFeedback.emplace_back(
        SavingThrowFeedback {SavingThrow::Fortitude, save.base, save.modifier, roll, dc, SavingThrowType::All});
    auto &record = attack.saveRecord;
    record.saveType = static_cast<int>(SavingThrow::Fortitude);
    record.saveMode = 0;
    record.saveRoll = roll;
    record.modifierTotal = save.modifier;
    record.baseSave = save.base;
    record.finalTotal = total;
    record.difficultyClass = dc;
    record.outcome = static_cast<int>(result);
    return result;
}

// TSL Echani Strike I-III may knock down on the first unarmed hit, unless a
// feat already knocked down or stunned the target. The save comes before the
// chance.
void AttackBuffer::resolveEchaniKnockdown(Attack &attack, Creature &attacker, Creature &target, bool special) {
    if (!isAttackSuccessful(attack.result) || special ||
        (attack.kind != PhysicalAttackKind::Unarmed && attack.kind != PhysicalAttackKind::ExtraUnarmed))
        return;
    int chance = 0;
    if (attacker.hasEffectiveFeat(static_cast<FeatType>(kEchaniStrikeFeat + 2))) {
        chance = 20;
    } else if (attacker.hasEffectiveFeat(static_cast<FeatType>(kEchaniStrikeFeat + 1))) {
        chance = 15;
    } else if (attacker.hasEffectiveFeat(static_cast<FeatType>(kEchaniStrikeFeat))) {
        chance = 10;
    }
    if (chance == 0) {
        return;
    }
    auto effect = attacker.game().newEffect<ForcePushedEffect>();
    effect->setSaveFacingCreator(attack.sourceActor.resolve());
    const int dc = attacker.getSpellLevel(false) + 15;
    if (!target.isEffectLinkImmune(*effect) &&
        rollDeferredSave(attack, attacker, target, dc) == SavingThrowResult::Failed &&
        randomInt(0, 99) < chance) {
        appendTargetEffect(attack, std::move(effect), DurationType::Temporary, kPowerAttackKnockdownDuration);
        attack.effectCode = kEffectCodeKnockdown;
    }
    attack.reportsEffectOutcome = true;
}

void AttackBuffer::resolveAssassinatePassive(Attack &attack, Creature &attacker, Creature &target) {
    if (!attacker.hasAssassinateWeaponPresentation()) {
        return;
    }
    int rank = 0;
    for (int candidate = 3; candidate != 0; --candidate) {
        if (attacker.hasEffectiveFeat(static_cast<FeatType>(kAssassinateFeatBase + candidate))) {
            rank = candidate;
            break;
        }
    }
    if (rank == 0 || attack.result != AttackResultType::CriticalHit || randomInt(0, 99) > 19) {
        return;
    }
    auto effect = attacker.game().newEffect<AssassinateEffect>(rank);
    effect->setSaveFacingCreator(attack.sourceActor.resolve());
    if (target.isEffectLinkImmune(*effect)) {
        return;
    }
    const int dc = attacker.getSpellLevel(false) + 10;
    if (rollDeferredSave(attack, attacker, target, dc) == SavingThrowResult::Failed) {
        appendTargetEffect(attack, std::move(effect), DurationType::Instant, 0.0f);
    }
}

bool AttackBuffer::resolvePostRoll(Attack &attack, size_t logicalIndex,
                                   Creature &attacker, Object &target) {
    if (logicalIndex != 0) {
        return true;
    }
    const auto generation = _signalGeneration;
    const bool tsl = attacker.game().isTSL();
    auto *targetCreature = dyn_cast<Creature>(&target);
    // In TSL the unarmed and assassinate passives come before the feat's
    // remaining uses are checked.
    if (tsl && targetCreature) {
        if (attack.ranged) {
            resolveAssassinatePassive(attack, attacker, *targetCreature);
        } else {
            resolveUnarmedPassive(attack, attacker, *targetCreature);
        }
    }
    if (generation != _signalGeneration) {
        return false;
    }

    // A feat without uses left makes the rolled attack an ordinary one;
    // nothing is spent, refused or rolled again. TSL does not check an
    // ordinary attack; K1 checks it as it does a feat.
    if ((!tsl || attack.history->type != 0) &&
        attacker.featRemainingUses(static_cast<FeatType>(attack.history->type)) == 0) {
        attack.history->type = 0;
        if (tsl && !attack.ranged && targetCreature) {
            resolveEchaniKnockdown(attack, attacker, *targetCreature, false);
        }
        return generation == _signalGeneration;
    }
    const auto feat = static_cast<FeatType>(attack.history->type);
    const int penalty = attack.ranged ? getRangedSpecialAttackDefensePenalty(tsl, feat)
                                      : getMeleeSpecialAttackDefensePenalty(tsl, feat);
    if (penalty != 0) {
        auto effect = attacker.game().newEffect<ACDecreaseEffect>(penalty, ACBonus::Dodge,
                                                                  kPhysicalDamageTypeFlags);
        effect->setSaveFacingCreator(attack.sourceActor.resolve());
        attacker.applyEffect(std::move(effect), DurationType::Temporary,
                             kSpecialAttackDefensePenaltyDuration);
        // Applying the penalty may cancel or rebuild the round; this attack
        // then goes no further.
        if (generation != _signalGeneration) {
            return false;
        }
    }
    if (!targetCreature) {
        return true;
    }

    if (attack.ranged) {
        const int level = attacker.getSpellLevel(false);
        if (isRangedSniperFeat(feat) && isAttackSuccessful(attack.result)) {
            // Sniper Shot's DC adds the Intelligence modifier to the level.
            const int dc = level + attacker.getEffectiveAbilityModifier(Ability::Intelligence);
            auto effect = attacker.game().newEffect<StunnedEffect>();
            effect->setSaveFacingCreator(attack.sourceActor.resolve());
            if (!targetCreature->isEffectLinkImmune(*effect) &&
                rollDeferredSave(attack, attacker, *targetCreature, dc) == SavingThrowResult::Failed) {
                appendTargetEffect(attack, std::move(effect), DurationType::Temporary,
                                   kCriticalStrikeStunDuration);
                attack.effectCode = kEffectCodeStun;
            }
            attack.reportsEffectOutcome = true;
        } else if (tsl && isRangedPowerBlastFeat(feat) && attack.result == AttackResultType::CriticalHit) {
            // Armour does not limit this Dexterity modifier.
            const int dexterity = attacker.getDexterityModifier(false);
            const int dc = level + 2 * dexterity;
            auto effect = attacker.game().newEffect<ForcePushedEffect>();
            effect->setSaveFacingCreator(attack.sourceActor.resolve());
            if (!targetCreature->isEffectLinkImmune(*effect) &&
                rollDeferredSave(attack, attacker, *targetCreature, dc) == SavingThrowResult::Failed) {
                appendTargetEffect(attack, std::move(effect), DurationType::Temporary,
                                   kPowerAttackKnockdownDuration);
                attack.effectCode = kEffectCodeKnockdown;
            }
            attack.reportsEffectOutcome = true;
        }
        return generation == _signalGeneration;
    }

    // A melee feat's effects follow the roll, as a ranged feat's do.
    const int level = attacker.getSpellLevel(false);
    const int strength = attacker.getEffectiveAbilityModifier(Ability::Strength);
    // A knockdown or stun from the feat keeps Echani Strike from knocking down.
    bool special = false;
    if (shouldAttemptPowerAttackKnockdown(tsl, feat, attack.result)) {
        const int dc = getMeleeSpecialAttackSaveDC(tsl, feat, level, strength);
        auto effect = attacker.game().newEffect<ForcePushedEffect>();
        effect->setSaveFacingCreator(attack.sourceActor.resolve());
        if (!targetCreature->isEffectLinkImmune(*effect) &&
            rollDeferredSave(attack, attacker, *targetCreature, dc) == SavingThrowResult::Failed) {
            appendTargetEffect(attack, std::move(effect), DurationType::Temporary,
                               kPowerAttackKnockdownDuration);
            attack.effectCode = kEffectCodeKnockdown;
            special = true;
        }
        attack.reportsEffectOutcome = true;
    } else if (shouldAttemptCriticalStrikeStun(feat, attack.result)) {
        // Stun immunity is decided when the stun is applied, after the save.
        const int dc = getMeleeSpecialAttackSaveDC(tsl, feat, level, strength);
        auto effect = attacker.game().newEffect<StunnedEffect>();
        effect->setSaveFacingCreator(attack.sourceActor.resolve());
        if (!targetCreature->isEffectLinkImmune(*effect) &&
            rollDeferredSave(attack, attacker, *targetCreature, dc) == SavingThrowResult::Failed) {
            appendTargetEffect(attack, std::move(effect), DurationType::Temporary,
                               kCriticalStrikeStunDuration);
            attack.effectCode = kEffectCodeStun;
            special = true;
        }
        attack.reportsEffectOutcome = true;
    } else if (tsl && feat == FeatType::ShieldBreaker && isAttackSuccessful(attack.result)) {
        // Shield Breaker shows its visual and strips the target's Force shields.
        auto visual = attacker.game().newEffect<VisualEffect>(kShieldBreakerVisual, false, attacker.services());
        visual->setCategory(EffectCategory::Magical);
        appendTargetEffect(attack, std::move(visual), DurationType::Instant, 0.0f);
        appendTargetEffect(attack, attacker.game().newEffect<DestroyShieldsEffect>(), DurationType::Instant, 0.0f);
    }
    if (tsl) {
        resolveEchaniKnockdown(attack, attacker, *targetCreature, special);
    }
    return generation == _signalGeneration;
}

// nDamage takes the slot of the damage flag and the base amount; the slot
// holds no negative amount.
static void setCutsceneDamage(DamagePacket &damage, int amount, int damageFlags) {
    std::array<int, 14> slots;
    slots.fill(-1);
    const auto slot = getScriptDamageSlot(damageFlags);
    if (slot < slots.size()) {
        slots[slot] = std::max(0, amount);
    }
    damage.setDamageFlags(damageFlags);
    damage.setBaseDamageAmounts(slots);
    damage.addPhysicalBase(amount, getPrimaryDamageType(damageFlags));
}

// The damage a hit deals: the amounts of its typed slots once resolved, or
// the packet as it stands while a returned bolt waits to meet its shooter.
static int getHitDamageTotal(const DamagePacket &damage) {
    if (!damage.isResolved()) {
        return damage.total();
    }
    int total = 0;
    for (size_t slot = 0; slot < 14; ++slot) {
        const int amount = damage.resolution().damageAmounts[slot];
        if (amount >= 0) {
            total += amount;
        }
    }
    return total;
}

enum class SneakAttackOutcome {
    None,
    Marked,
    Immune
};

static constexpr float kSneakAttackRangedReach = 10.0f;
static constexpr double kSneakAttackFrontArcCosine = 0.707;

/**
 * Sneak attack marks the round's attack record; a marked record adds the
 * sneak attack dice to each damage roll of the round. A target caught
 * helpless or unaware is tested for immunity first; a flanked target is not.
 */
static SneakAttackOutcome resolveSneakAttack(const Creature &attacker, const Creature &target, bool ranged) {
    if (attacker.sneakAttackDice() == 0) {
        return SneakAttackOutcome::None;
    }

    const float distance = ranged ? glm::distance(attacker.position(), target.position()) : 0.0f;
    // A helpless target, meditation included, is caught.
    bool caught = target.isDebilitated(true);
    if (!caught && !target.perception().sees(attacker.id())) {
        caught = !ranged || distance <= kSneakAttackRangedReach;
    }
    if (caught) {
        if (target.hasEffectImmunity(ImmunityType::SneakAttack, attacker) ||
            target.hasEffectImmunity(ImmunityType::CriticalHit, attacker)) {
            return SneakAttackOutcome::Immune;
        }
        return SneakAttackOutcome::Marked;
    }

    const glm::vec3 toAttacker = shape::normalize(attacker.position() - target.position());
    const float facing = target.getFacing();
    const glm::vec3 front = shape::normalize(glm::vec3(-std::sin(facing), std::cos(facing), 0.0f));
    const double cosine = static_cast<double>(glm::dot(toAttacker, front));
    if (cosine >= kSneakAttackFrontArcCosine) {
        return SneakAttackOutcome::None;
    }
    if (ranged && distance > kSneakAttackRangedReach) {
        return SneakAttackOutcome::None;
    }
    return SneakAttackOutcome::Marked;
}

bool AttackBuffer::recordSneakAttack(const Attack &attack) const {
    return _roundFields ? _roundFields->sneakAttack : attack.eventFields->sneakAttack;
}

static std::optional<int> getItemOnHitEffectOutcomeType(
    ItemOnHitSubtype subtype) {

    switch (subtype) {
    case ItemOnHitSubtype::Confusion:
        return kEffectCodeConfusion;
    case ItemOnHitSubtype::Fear:
        return kEffectCodeFear;
    case ItemOnHitSubtype::Stun:
        return kEffectCodeStun;
    case ItemOnHitSubtype::Paralyze:
        return kEffectCodeParalysis;
    case ItemOnHitSubtype::Sleep:
        return kEffectCodeSleep;
    case ItemOnHitSubtype::Slow:
    case ItemOnHitSubtype::AbilityDrain:
    case ItemOnHitSubtype::ItemPoison:
    case ItemOnHitSubtype::SlayRG:
    case ItemOnHitSubtype::SlayAG:
    case ItemOnHitSubtype::InstantDeath:
    case ItemOnHitSubtype::Knockdown:
        return std::nullopt;
    }
    assert(false && "unsupported item on-hit subtype");
    return std::nullopt;
}

static void applyStandalone(Object &target, const std::shared_ptr<Effect> &effect,
                            const std::shared_ptr<Object> &creator,
                            DurationType type, float duration = 0.0f) {
    effect->setSaveFacingCreator(creator);
    target.applyEffect(effect, type, duration);
}

static EffectInstance prepareOnHitEffect(Object &target, const std::shared_ptr<Effect> &effect,
                                         const std::shared_ptr<Object> &creator, float duration,
                                         DurationType type = DurationType::Temporary,
                                         EffectCategory category = EffectCategory::Extraordinary) {
    effect->setSaveFacingCreator(creator);
    auto record = effect->saveFacingInstance();
    record.effect = effect;
    record.id = target.game().allocateEffectId();
    record.setDuration(type, duration);
    record.setCategory(category);
    record.exposed = 1;
    return record;
}

static void applyItemOnHitApplication(const ItemOnHitApplication &application, Object &target,
                                      Game &game, ServicesView &services) {
    auto *creature = dyn_cast<Creature>(&target);
    if (!creature || creature->isDead()) {
        return;
    }
    const auto creator = application.creator.resolve();
    StateApplicationResult result = StateApplicationResult::Rejected;
    CreatureState state = CreatureState::None;
    switch (application.subtype) {
    case ItemOnHitSubtype::Sleep:
        state = CreatureState::Sleep;
        break;
    case ItemOnHitSubtype::Stun:
        state = CreatureState::Stun;
        break;
    case ItemOnHitSubtype::Paralyze:
        state = CreatureState::Paralysis;
        break;
    case ItemOnHitSubtype::Confusion:
        state = CreatureState::Confusion;
        break;
    case ItemOnHitSubtype::Fear:
        state = CreatureState::Fear;
        break;
    case ItemOnHitSubtype::Slow:
        applySlowPackage(target, application.duration, creator);
        break;
    case ItemOnHitSubtype::AbilityDrain: {
        // An immune target still shows the drain; the decrease refuses itself.
        if (application.parameter < 0 || application.parameter > 5)
            return;
        const auto duration = static_cast<float>(kAbilityDrainSeconds);
        applyStandalone(target, std::make_shared<VisualEffectMarkerEffect>(kAbilityDrainVisual), creator,
                        DurationType::Temporary, duration);
        auto record = prepareOnHitEffect(target, std::make_shared<AbilityDecreaseEffect>(static_cast<Ability>(application.parameter), kAbilityDrainAmount), creator, duration);
        target.applyEffect(record);
        target.applyEffect(record.linkedChild(std::make_shared<EffectIconMarkerEffect>(kAbilityDrainIcon)));
        break;
    }
    case ItemOnHitSubtype::ItemPoison: {
        auto record = prepareOnHitEffect(target,
                                         std::make_shared<PoisonEffect>(static_cast<Poison>(application.parameter)),
                                         creator, 0.0f, DurationType::Permanent, EffectCategory::Magical);
        // The linked icon is applied even when the poison is refused and
        // removed; the two share an id, so removing the poison removes the icon.
        target.applyEffect(record);
        target.applyEffect(record.linkedChild(std::make_shared<EffectIconMarkerEffect>(kPoisonIcon)));
        break;
    }
    case ItemOnHitSubtype::SlayRG:
    case ItemOnHitSubtype::SlayAG:
        // The target's race or alignment was matched when the property was rolled.
        applyStandalone(target, std::make_shared<VisualEffectMarkerEffect>(kSlayVisual), creator, DurationType::Instant);
        applyStandalone(target, std::make_shared<DeathEffect>(false, true, false), creator, DurationType::Instant);
        break;
    case ItemOnHitSubtype::Knockdown:
        if (game.isTSL())
            applyStandalone(target, std::make_shared<ForcePushedEffect>(), creator,
                            DurationType::Temporary, kPowerAttackKnockdownDuration);
        break;
    case ItemOnHitSubtype::InstantDeath:
        // The death is not magical, so death immunity does not stop it.
        applyStandalone(target, std::make_shared<DeathEffect>(false, true, false), creator, DurationType::Instant);
        break;
    }
    if (state != CreatureState::None) {
        result = applyStatePackage(target, state, application.duration, creator);
        // An immune target is told by the state itself.
        if (result == StateApplicationResult::Applied && application.emitEffectOutcome) {
            addAttackEffectOutcomeFeedback(game, creator, target, application.effectOutcome);
        }
    }
}

void applyItemOnHitApplications(std::vector<ItemOnHitApplication> applications, Object &target,
                                Game &game, ServicesView &services) {
    for (const auto &application : applications) {
        applyItemOnHitApplication(application, target, game, services);
    }
}

namespace {
// The current attack type reads this record while it is resolved. A round
// rebuilt meanwhile keeps the record it set.
struct ResolvingAttackScope {
    std::shared_ptr<AttackHistory> &current;
    std::shared_ptr<AttackHistory> record;
    ResolvingAttackScope(std::shared_ptr<AttackHistory> &current,
                         const std::shared_ptr<AttackHistory> &record) :
        current(current), record(record) { current = record; }
    ~ResolvingAttackScope() {
        if (current == record) {
            current.reset();
        }
    }
};
} // namespace

bool AttackBuffer::addPhysicalAttack(
    Creature &attacker,
    Object &target,
    const std::shared_ptr<Item> &weapon,
    Source source,
    PhysicalAttackKind kind,
    size_t logicalIndex,
    FeatType feat,
    const std::shared_ptr<Item> &dischargeWeapon) {

    const auto generation = _signalGeneration;
    const bool offHand = source == Source::Offhand;
    // Every attack of a round with a ranged right-hand weapon is ranged; a
    // round with an empty right hand is melee.
    const auto rightHand = attacker.getEquippedItem(InventorySlots::rightWeapon);
    const bool ranged = rightHand && rightHand->isRanged();
    const bool tsl = attacker.game().isTSL();
    const auto targetCreature = Creature::asCreature(target);
    // A creature weapon threatens and multiplies as an empty hand does.
    const bool creatureWeapon = kind == PhysicalAttackKind::CreatureWeapon;
    const auto handWeapon = creatureWeapon ? std::shared_ptr<Item>() : weapon;
    const auto gloves = handWeapon ? std::shared_ptr<Item>() : attacker.getEquippedItem(InventorySlots::hands);
    const auto criticalWeapon = handWeapon ? handWeapon : gloves;
    // An unarmed attack takes its Weapon Focus and Specialization from the gloves.
    const auto unarmedGloves = kind == PhysicalAttackKind::Unarmed || kind == PhysicalAttackKind::ExtraUnarmed
                                   ? gloves
                                   : std::shared_ptr<Item>();
    // With only the right or bite creature slot filled, no item attacks.
    const auto attackItem = kind == PhysicalAttackKind::None ? std::shared_ptr<Item>() : weapon ? weapon
                                                                                                : gloves;
    // An extra attack names its own kind of hand-specific modifiers.
    const auto handType = kind == PhysicalAttackKind::ExtraMainHand  ? std::optional<AttackBonus>(AttackBonus::ExtraOnhand)
                          : kind == PhysicalAttackKind::ExtraUnarmed ? std::optional<AttackBonus>(AttackBonus::ExtraUnarmed)
                                                                     : std::nullopt;
    AttackBonusBreakdown bonus = attacker.getAttackBonusBreakdown(targetCreature, weapon, offHand, handType, unarmedGloves);
    attacker.addPartyLeadershipTerms(bonus, targetCreature);
    // The feat's attack bonus, which the attacking item's Rapid Shot and
    // Sniper Shot properties change.
    bonus.featBonus = getMeleeSpecialAttackRollBonus(tsl, feat) +
                      getRangedSpecialAttackRollBonus(tsl, feat,
                                                      criticalWeapon && criticalWeapon->rapidShotBonus(),
                                                      criticalWeapon && criticalWeapon->sniperBonus());
    const int attackRollBonus = bonus.total();
    const int threat = getCriticalThreat(criticalWeapon, getSpecialAttackThreatBonus(feat, criticalWeapon));
    // An unarmed hit is of the gloves' damage type; with no item, bludgeoning.
    const int damageFlags = attackItem ? attackItem->damageFlags() : static_cast<int>(DamageType::Bludgeoning);
    const auto forcedResult = _cutscene
                                  ? std::optional<AttackResultType>(static_cast<AttackResultType>(_cutscene->result))
                                  : std::nullopt;
    const auto resolution = computeAttack(attacker, target, attackRollBonus, threat, damageFlags, ranged, forcedResult,
                                          _recordDeflection);
    // The record takes the roll and the modifier added to it; a cutscene
    // attack leaves both at zero but keeps its bonus terms for the breakdown.
    _recordRoll = resolution.roll;
    _recordModifier = _cutscene ? 0 : attackRollBonus;

    Attack attack(source, ranged, std::move(bonus));
    attack.kind = kind;
    attack.history->type = static_cast<int>(feat);
    ResolvingAttackScope resolving(_resolvingHistory, attack.history);
    attack.sourceActor = attacker.game().getObjectById(attacker.id());
    for (const auto &[slot, item] : attacker.equipment()) {
        if (item == attackItem) {
            attack.sourceItem = item;
            break;
        }
    }
    attack.result = resolution.result;
    attack.roll = resolution.roll;
    attack.defenseBreakdown = resolution.defenseBreakdown;
    attack.naturalTwenty = resolution.naturalTwenty;
    attack.naturalOne = resolution.naturalOne;
    attack.coupDeGrace = resolution.coupDeGrace;
    attack.criticalThreat.threshold = resolution.criticalThreatThreshold;
    attack.criticalThreat.threatened = resolution.criticalThreatened;
    attack.criticalThreat.confirmationRoll = resolution.criticalConfirmationRoll;
    attack.criticalThreat.confirmationBonus = resolution.criticalConfirmationBonus;
    attack.criticalThreat.confirmed = resolution.criticalConfirmed;
    if (targetCreature) {
        switch (resolveSneakAttack(attacker, targetCreature->get(), ranged)) {
        case SneakAttackOutcome::Marked:
            // The round's record keeps the marker until the record is cleared.
            attack.eventFields->sneakAttack = true;
            if (_roundFields) {
                _roundFields->sneakAttack = true;
            }
            break;
        case SneakAttackOutcome::Immune:
            attack.deferredFeedback.emplace_back(SneakAttackImmunityFeedback {});
            break;
        case SneakAttackOutcome::None:
            break;
        }
    }
    if (resolution.criticalHitImmune) {
        attack.deferredFeedback.emplace_back(CriticalHitImmunityFeedback {});
    }
    if (!resolvePostRoll(attack, logicalIndex, attacker, target)) {
        return false;
    }

    attack.rolledHitLike = isAttackSuccessful(attack.result) ||
                           attack.result == AttackResultType::Parried ||
                           attack.result == AttackResultType::Deflected ||
                           attack.result == AttackResultType::ShieldHit;
    // A ranged miss may still be intercepted, after the feat and passive
    // work, by the weapon in the hand that fires the discharge.
    if (ranged && targetCreature &&
        (attack.result == AttackResultType::Miss || attack.result == AttackResultType::AttackResisted ||
         attack.result == AttackResultType::AttackFailed)) {
        const auto interception = targetCreature->get().resolveRangedMiss(attacker, dischargeWeapon);
        if (interception != AttackResultType::Invalid) {
            attack.result = interception;
        }
    }
    const auto resolvedFeat = static_cast<FeatType>(attack.history->type);
    if (resolution.criticalConfirmed) {
        attack.criticalThreat.multiplier = getResolvedCriticalMultiplier(attacker, handWeapon, resolvedFeat);
    }
    const int damageBonus = getMeleeSpecialAttackDamageBonus(tsl, resolvedFeat) +
                            getRangedSpecialAttackDamageBonus(tsl, resolvedFeat);
    if (_cutscene) {
        // The forced damage is dealt as it is, in the attacking item's damage
        // slot, by a hit (and by a returned bolt).
        if (isAttackSuccessful(attack.result) || (ranged && attack.result == AttackResultType::Deflected)) {
            setCutsceneDamage(attack.damage, _cutscene->damage, damageFlags);
            if (attack.result != AttackResultType::Deflected) {
                attack.damage.resolveUnmitigated();
            }
        }
    } else if ((isAttackSuccessful(attack.result) || attack.result == AttackResultType::Deflected) &&
               !isPartyHitInConversation(attacker)) {
        const int sneakDice = recordSneakAttack(attack) ? attacker.sneakAttackDice() : 0;
        if (weapon) {
            // A critical multiplies the hand-specific damage dice by the
            // on-hand weapon's multiplier, whichever hand attacks.
            const int handDiceMultiplier =
                attack.result == AttackResultType::CriticalHit
                    ? getResolvedCriticalMultiplier(attacker, attacker.getEquippedItem(InventorySlots::rightWeapon), resolvedFeat)
                    : 1;
            computeWeaponDamage(attacker, target, weapon, source, creatureWeapon, handType, attack.result,
                                resolution.criticalConfirmed, attack.criticalThreat.multiplier, handDiceMultiplier,
                                damageBonus, sneakDice, attack.damage, attack.damageBreakdown);
        } else {
            computeUnarmedDamage(attacker, target, kind, handType, damageFlags, unarmedGloves, attack.result, resolution.criticalConfirmed,
                                 attack.criticalThreat.multiplier, damageBonus, sneakDice, attack.damage, attack.damageBreakdown);
        }
    }
    if (generation != _signalGeneration) {
        return false;
    }
    // Exhausting a protection pool can remove the defenses linked to it, so
    // this hit is mitigated before the next attack reads the target; its
    // damage is still dealt when the hit is released.
    if (!resolveDamage(attacker, target, attack)) {
        return false;
    }
    // A confirmed critical hit makes the attacker call out. A cutscene hit, a
    // hit on a plot target and a party member's hit during a conversation do not.
    if (!_cutscene && attack.result == AttackResultType::CriticalHit && !target.plotFlag() &&
        !isPartyHitInConversation(attacker) && attacker.isHeardByLeader())
        attacker.playSound(resource::SoundSetEntry::CriticalHit);
    // A ranged hit that deals no damage tells the attacker, once a round, that
    // its weapon cannot hurt the target.
    if (ranged && (isAttackSuccessful(attack.result) || attack.result == AttackResultType::Deflected) &&
        getHitDamageTotal(attack.damage) <= 0 && !attacker.weaponIneffectiveReported() &&
        !attacker.isWeaponEffective(target, attack.kind == PhysicalAttackKind::Offhand)) {
        attack.deferredFeedback.emplace_back(WeaponIneffectiveFeedback {});
        attacker.setWeaponIneffectiveReported(true);
    }
    _attacks.emplace_back(std::move(attack));
    return true;
}

static bool isHitLikeRangedResult(AttackResultType result) {
    return isAttackSuccessful(result) ||
           result == AttackResultType::Parried ||
           result == AttackResultType::Deflected ||
           result == AttackResultType::ShieldHit;
}

// Flight time of a blaster bolt: 42 units per second, truncated to milliseconds.
static int projectileDelayMilliseconds(const glm::vec3 &from, const glm::vec3 &to) {
    return static_cast<int>(glm::distance(from, to) / 42.0f * 1000.0f);
}

/**
 * Where a bolt from \p shooter that misses \p target ends: aimed beside the
 * target, lower with distance, extended 1000 units and stopped by the first
 * line-of-sight obstruction. It scatters wider when the target's own current
 * record holds a shield hit, as it does for a bolt bouncing back to its shooter.
 */
static glm::vec3 projectileMissLocation(const Object &shooter, const Object &target, Game &game) {
    float spread = 0.40002f;
    float scale = 1.0f;
    if (const auto *creature = dyn_cast<Creature>(&target)) {
        spread = creature->personalSpace() * 0.6667f;
        if (creature->currentCombatAttackResult() == AttackResultType::ShieldHit) {
            const int first = randomInt(0, 2);
            const int second = randomInt(0, 2);
            scale = static_cast<float>(first + second + randomInt(0, 2));
        }
    }
    const glm::vec3 offset = shooter.position() - target.position();
    const float length = glm::length(offset);
    const glm::vec3 direction = length > 0.0f ? offset / length : glm::vec3(0.0f);
    glm::vec3 side {direction.y, -direction.x, 0.0f};
    if (randomInt(0, 1) != 0) {
        side = -side;
    }
    glm::vec3 aim = target.position() + side * (scale * spread);
    const float falloff = glm::dot(offset, offset) * 1.5f / 100.0f;
    const float wobble = static_cast<float>(randomInt(0, 999)) / 1000.0f * falloff * 0.75f;
    aim.z += 1.5f - falloff / 1.5f + wobble;
    const glm::vec3 origin = shooter.position() + glm::vec3(0.0f, 0.0f, Object::kEyeHeight);
    const glm::vec3 toAim = aim - origin;
    const float aimLength = glm::length(toAim);
    const glm::vec3 end = origin + (aimLength > 0.0f ? toAim / aimLength : glm::vec3(0.0f)) * 1000.0f;
    scene::Collision collision;
    if (game.module()->area()->graph().testLineOfSight(origin, end, collision)) {
        return collision.intersection;
    }
    return end;
}

bool AttackBuffer::addRangedAttacks(
    Creature &attacker,
    Object &target,
    const std::shared_ptr<Item> &main,
    const std::shared_ptr<Item> &offhand,
    int mainHandAttacks) {

    const auto generation = _signalGeneration;
    // A cutscene attack's animation is the discharge row.
    const auto spec = attacker.services().game.projectiles.discharge(
        _cutscene ? _cutscene->animation : rangedAttackAnimation(static_cast<int>(_feat), attacker.getWieldType(), attacker.modelType() == Creature::ModelType::Creature),
        attacker);
    // A ranged round keeps one attack record. Each discharge takes a snapshot
    // of it when resolved and writes the snapshot back when released.
    _roundHistory = std::make_shared<AttackHistory>();
    _roundHistory->type = static_cast<int>(_feat);
    _roundFields = std::make_shared<AttackEventFields>();
    _roundFields->ranged = true;
    auto roundShots = spec ? spec->shots : std::vector<ProjectileSpec::Shot>();
    const auto *targetCreature = dyn_cast<Creature>(&target);
    const auto counts = getRoundAttackCounts(mainHandAttacks, offhand ? 1 : 0);
    // Every attack of the round is made. Those beyond the animation's shots
    // leave with its last one, or at once when it has none, each from its own
    // hand: first the hand whose attacks the animation's shots fall short of,
    // the main hand before the off hand. A cutscene attack fires only its
    // animation's shots.
    if (!_cutscene) {
        const int lastShotTime = roundShots.empty() ? 0 : roundShots.back().timeMilliseconds;
        const int onHandAttacks = std::max(mainHandAttacks, 0);
        const int offHandAttacks = offhand ? 1 : 0;
        const auto shotsOf = [&roundShots](int hand) {
            return static_cast<int>(std::count_if(roundShots.begin(), roundShots.end(), [hand](const auto &shot) {
                return shot.hand == hand;
            }));
        };
        int missing = onHandAttacks + offHandAttacks - static_cast<int>(roundShots.size());
        int onHandShort = std::max(0, onHandAttacks - shotsOf(0));
        int offHandShort = std::max(0, offHandAttacks - shotsOf(1));
        for (; missing > 0; --missing) {
            int hand = 0;
            if (onHandShort > 0) {
                --onHandShort;
            } else if (offHandShort > 0) {
                --offHandShort;
                hand = 1;
            }
            roundShots.push_back({lastShotTime, hand});
        }
    }
    int hitShots = counts.total;
    size_t logicalIndex = 0;
    const int shots = static_cast<int>(roundShots.size());
    for (int shotIndex = 0; shotIndex < shots; ++shotIndex) {
        const auto &shot = roundShots[shotIndex];
        Discharge discharge;
        discharge.timeMilliseconds = shot.timeMilliseconds;
        discharge.hand = shot.hand;
        const auto handWeapon = shot.hand == 0   ? attacker.getEquippedItem(InventorySlots::rightWeapon)
                                : shot.hand == 1 ? attacker.getEquippedItem(InventorySlots::leftWeapon)
                                                 : nullptr;
        // The round's attacks take random discharges; the rest are misses.
        if (randomInt(0, shots - shotIndex - 1) < hitShots) {
            --hitShots;
            const bool off = static_cast<int>(logicalIndex) >= counts.onHand;
            const auto feat = _attacks.empty() ? _feat : static_cast<FeatType>(_attacks.front().history->type);
            if (!addPhysicalAttack(
                    attacker,
                    target,
                    off ? offhand : main,
                    off ? Source::Offhand : Source::Main,
                    off            ? PhysicalAttackKind::Offhand
                    : counts.extra ? PhysicalAttackKind::ExtraMainHand
                                   : PhysicalAttackKind::MainHand,
                    logicalIndex,
                    feat,
                    handWeapon)) {
                return false;
            }
            discharge.attack = static_cast<int>(logicalIndex++);
            discharge.result = _attacks.back().result;
            // A hit shot sets the record's attack type and hand; miss discharges
            // inherit whatever the record holds.
            _roundHistory->type = _attacks.back().history->type;
            _roundFields->weaponAttackType = static_cast<int>(_attacks.back().kind);
        } else if (targetCreature) {
            const auto interception = targetCreature->resolveRangedMiss(attacker, handWeapon);
            if (interception != AttackResultType::Invalid) {
                discharge.result = interception;
            }
        }
        if (isHitLikeRangedResult(discharge.result)) {
            discharge.endpoint = target.position();
        } else {
            discharge.endpoint = projectileMissLocation(attacker, target, attacker.game());
        }
        discharge.delayMilliseconds = projectileDelayMilliseconds(attacker.position(), discharge.endpoint);
        discharge.attackType = _roundHistory->type;
        discharge.weaponAttackType = _roundFields->weaponAttackType;
        discharge.recordRoll = _recordRoll;
        discharge.recordModifier = _recordModifier;
        _roundFields->result = discharge.result;
        _roundFields->rangedTarget = {discharge.endpoint.x, discharge.endpoint.y, discharge.endpoint.z};
        _roundFields->reactionDelay = discharge.delayMilliseconds;
        _discharges.push_back(discharge);
        if (generation != _signalGeneration) {
            return false;
        }
    }
    return true;
}

void AttackBuffer::saveContinuation(SavedPhysicalAction &saved, const Game &game) const {
    using G = resource::Gff;
    using F = G::Field;
    std::vector<std::shared_ptr<G>> attacks;
    saved.sources.clear();
    saved.targetEffects.clear();
    saved.histories.clear();
    for (const auto &a : _attacks) {
        std::vector<std::shared_ptr<G>> values, slots;
        // Value 39, once a stance's defense, stays at 0 so that every later
        // value keeps its place in saves.
        const int fields[] = {static_cast<int>(a.source), static_cast<int>(a.ranged), static_cast<int>(a.result), static_cast<int>(a.roll), static_cast<int>(a.naturalTwenty), static_cast<int>(a.naturalOne), static_cast<int>(a.coupDeGrace), static_cast<int>(a.criticalThreat.threshold), static_cast<int>(a.criticalThreat.threatened), static_cast<int>(a.criticalThreat.confirmationRoll), static_cast<int>(a.criticalThreat.confirmationBonus), static_cast<int>(a.criticalThreat.confirmed), static_cast<int>(a.criticalThreat.multiplier), static_cast<int>(a.impactTimeMilliseconds), static_cast<int>(a.signaled), static_cast<int>(a.onHitResolved), static_cast<int>(a.attackBonusBreakdown.baseAttackBonus), static_cast<int>(a.attackBonusBreakdown.strengthModifier), static_cast<int>(a.attackBonusBreakdown.dexterityModifier), static_cast<int>(a.attackBonusBreakdown.dualWieldPenalty), static_cast<int>(a.attackBonusBreakdown.smallOffhandBonus), static_cast<int>(a.attackBonusBreakdown.featBonus), static_cast<int>(a.attackBonusBreakdown.duelingFeat), static_cast<int>(a.attackBonusBreakdown.duelingBonus), static_cast<int>(a.attackBonusBreakdown.closeProximityRangedBonus), static_cast<int>(a.attackBonusBreakdown.meleeOnRangedBonus), static_cast<int>(a.attackBonusBreakdown.weaponFocusBonus), static_cast<int>(a.attackBonusBreakdown.targetingBonus), static_cast<int>(a.attackBonusBreakdown.superiorWeaponFocusBonus), static_cast<int>(a.attackBonusBreakdown.formBonus), static_cast<int>(a.attackBonusBreakdown.dualStrikeBonus), static_cast<int>(a.attackBonusBreakdown.effectBonus), static_cast<int>(a.defenseBreakdown.total), static_cast<int>(a.defenseBreakdown.armor), static_cast<int>(a.defenseBreakdown.dexterity), static_cast<int>(a.defenseBreakdown.classDefense), static_cast<int>(a.defenseBreakdown.natural), static_cast<int>(a.defenseBreakdown.dodgeAndDeflection), static_cast<int>(a.defenseBreakdown.feat), 0, static_cast<int>(a.defenseBreakdown.form), static_cast<int>(a.defenseBreakdown.debilitationPenalty), static_cast<int>(a.damageBreakdown.strengthModifier), static_cast<int>(a.damageBreakdown.otherSpecialBonus), static_cast<int>(a.damageBreakdown.sneakAttack), static_cast<int>(a.damageBreakdown.weaponSpecialization), static_cast<int>(a.damageBreakdown.combatFeatDamage), static_cast<int>(a.damageBreakdown.preciseShotDamage), static_cast<int>(a.damageBreakdown.formDamage), static_cast<int>(a.damageBreakdown.unarmedFeatDamage209), static_cast<int>(a.damageBreakdown.unarmedFeatDamage212), static_cast<int>(a.damageBreakdown.criticalMultiplier), static_cast<int>(a.attackBonusBreakdown.inspireFollowersBonus), static_cast<int>(a.attackBonusBreakdown.leaderCharismaBonus), static_cast<int>(a.attackBonusBreakdown.crushOppositionPenalty), a.effectsAfterOnHit == std::numeric_limits<size_t>::max() ? -1 : static_cast<int>(a.effectsAfterOnHit), static_cast<int>(a.reportsEffectOutcome), a.effectCode, a.saveRecord.saveType, a.saveRecord.saveRoll, a.saveRecord.modifierTotal, a.saveRecord.baseSave, a.saveRecord.finalTotal, a.saveRecord.difficultyClass, a.saveRecord.outcome, a.damageBreakdown.effectDamage};
        for (int value : fields) {
            values.push_back(G::Builder().type(0).field(F::newInt("Value", value)).build());
        }
        for (int value : a.damageBreakdown.rawDamageSlots) {
            slots.push_back(G::Builder().type(0).field(F::newInt("Value", value)).build());
        }
        SavedWeaponImpact onHit;
        onHit.applications = a.onHitApplications;
        onHit.feedback = a.deferredFeedback;
        auto g = G::Builder().type(0).field(F::newList("Values", std::move(values))).field(F::newList("DamageSlots", std::move(slots))).field(F::newStruct("Packet", a.damage.saveContinuation())).field(F::newStruct("OnHit", onHit.toGff())).build();
        attacks.push_back(std::move(g));
        for (const auto &object : {std::static_pointer_cast<Object>(a.sourceItem.resolve()), a.sourceActor.resolve()}) {
            auto ref = SavedObjectReference::fromRuntimeId(object ? object->id() : script::kObjectInvalid);
            game.bindSavedObjectReference(ref);
            saved.sources.push_back(std::move(ref));
        }
        saved.targetEffects.push_back(a.targetEffects);
        SavedCombatAttack history;
        history.history = std::make_shared<AttackHistory>(*a.history);
        history.fields = std::make_shared<AttackEventFields>(*a.eventFields);
        saved.histories.push_back(std::move(history));
    }
    std::vector<std::shared_ptr<G>> discharges;
    for (const auto &d : _discharges) {
        discharges.push_back(G::Builder().type(0).field(F::newInt("Time", d.timeMilliseconds)).field(F::newInt("Hand", d.hand)).field(F::newInt("Attack", d.attack)).field(F::newInt("Result", static_cast<int>(d.result))).field(F::newFloat("X", d.endpoint.x)).field(F::newFloat("Y", d.endpoint.y)).field(F::newFloat("Z", d.endpoint.z)).field(F::newInt("Delay", d.delayMilliseconds)).field(F::newInt("AttackType", d.attackType)).field(F::newInt("WeaponAttackType", d.weaponAttackType)).field(F::newInt("RecordRoll", d.recordRoll)).field(F::newInt("RecordModifier", d.recordModifier)).build());
    }
    saved.roundRecord.reset();
    if (_roundHistory) {
        SavedCombatAttack record;
        record.history = std::make_shared<AttackHistory>(*_roundHistory);
        record.fields = std::make_shared<AttackEventFields>(*_roundFields);
        saved.roundRecord = std::move(record);
    }
    saved.state = G::Builder().type(0).field(F::newInt("Feat", static_cast<int>(_feat))).field(F::newInt("Pending", static_cast<int>(_pendingMeleeAttacks))).field(F::newByte("Prepared", _meleeSequencePrepared)).field(F::newList("Attacks", std::move(attacks))).field(F::newList("Discharges", std::move(discharges))).field(F::newInt("NextDischarge", static_cast<int>(_nextDischarge))).field(F::newByte("TargetReleased", _targetWorkReleased)).field(F::newInt("RecordRoll", _recordRoll)).field(F::newInt("RecordModifier", _recordModifier)).build();
}

void AttackBuffer::restoreContinuation(const SavedPhysicalAction &saved) {
    ++_signalGeneration;
    _resolvingHistory.reset();
    _attacks.clear();
    _recordRoll = saved.state->getInt("RecordRoll");
    _recordModifier = saved.state->getInt("RecordModifier");
    _recordDeflection = DeflectionBreakdown {};
    _feat = static_cast<FeatType>(saved.state->getInt("Feat", -1));
    _pendingMeleeAttacks = saved.state->getInt("Pending");
    _meleeSequencePrepared = saved.state->getBool("Prepared");
    _discharges.clear();
    for (const auto &g : saved.state->getList("Discharges")) {
        Discharge d;
        d.timeMilliseconds = g->getInt("Time");
        d.hand = g->getInt("Hand");
        d.attack = g->getInt("Attack", -1);
        d.result = static_cast<AttackResultType>(g->getInt("Result", static_cast<int>(AttackResultType::Miss)));
        d.endpoint = glm::vec3(g->getFloat("X"), g->getFloat("Y"), g->getFloat("Z"));
        d.delayMilliseconds = g->getInt("Delay");
        d.attackType = g->getInt("AttackType");
        d.weaponAttackType = g->getInt("WeaponAttackType");
        d.recordRoll = g->getInt("RecordRoll");
        d.recordModifier = g->getInt("RecordModifier");
        _discharges.push_back(d);
    }
    _roundHistory.reset();
    _roundFields.reset();
    if (saved.roundRecord) {
        _roundHistory = std::make_shared<AttackHistory>(*saved.roundRecord->history);
        _roundFields = std::make_shared<AttackEventFields>(*saved.roundRecord->fields);
    }
    _nextDischarge = std::min(static_cast<size_t>(std::max<int32_t>(0, saved.state->getInt("NextDischarge"))), _discharges.size());
    _targetWorkReleased = saved.state->getBool("TargetReleased");
    size_t index = 0;
    for (const auto &g : saved.state->getList("Attacks")) {
        const auto &values = g->getList("Values");
        auto value = [&](size_t i) { return i < values.size() ? values[i]->getInt("Value") : 0; };
        auto packet = g->findStruct("Packet");
        auto &a = _attacks.emplace_back(
            Source::Main, false, AttackBonusBreakdown {},
            packet ? DamagePacket::restoreContinuation(*packet) : DamagePacket());
        a.source = static_cast<decltype(a.source)>(value(0));
        a.ranged = static_cast<decltype(a.ranged)>(value(1));
        a.result = static_cast<decltype(a.result)>(value(2));
        a.roll = static_cast<decltype(a.roll)>(value(3));
        a.naturalTwenty = static_cast<decltype(a.naturalTwenty)>(value(4));
        a.naturalOne = static_cast<decltype(a.naturalOne)>(value(5));
        a.coupDeGrace = static_cast<decltype(a.coupDeGrace)>(value(6));
        a.criticalThreat.threshold = static_cast<decltype(a.criticalThreat.threshold)>(value(7));
        a.criticalThreat.threatened = static_cast<decltype(a.criticalThreat.threatened)>(value(8));
        a.criticalThreat.confirmationRoll = static_cast<decltype(a.criticalThreat.confirmationRoll)>(value(9));
        a.criticalThreat.confirmationBonus = static_cast<decltype(a.criticalThreat.confirmationBonus)>(value(10));
        a.criticalThreat.confirmed = static_cast<decltype(a.criticalThreat.confirmed)>(value(11));
        a.criticalThreat.multiplier = static_cast<decltype(a.criticalThreat.multiplier)>(value(12));
        a.impactTimeMilliseconds = static_cast<decltype(a.impactTimeMilliseconds)>(value(13));
        a.signaled = static_cast<decltype(a.signaled)>(value(14));
        a.onHitResolved = static_cast<decltype(a.onHitResolved)>(value(15));
        a.attackBonusBreakdown.baseAttackBonus = static_cast<decltype(a.attackBonusBreakdown.baseAttackBonus)>(value(16));
        a.attackBonusBreakdown.strengthModifier = static_cast<decltype(a.attackBonusBreakdown.strengthModifier)>(value(17));
        a.attackBonusBreakdown.dexterityModifier = static_cast<decltype(a.attackBonusBreakdown.dexterityModifier)>(value(18));
        a.attackBonusBreakdown.dualWieldPenalty = static_cast<decltype(a.attackBonusBreakdown.dualWieldPenalty)>(value(19));
        a.attackBonusBreakdown.smallOffhandBonus = static_cast<decltype(a.attackBonusBreakdown.smallOffhandBonus)>(value(20));
        a.attackBonusBreakdown.featBonus = static_cast<decltype(a.attackBonusBreakdown.featBonus)>(value(21));
        a.attackBonusBreakdown.duelingFeat = static_cast<decltype(a.attackBonusBreakdown.duelingFeat)>(value(22));
        a.attackBonusBreakdown.duelingBonus = static_cast<decltype(a.attackBonusBreakdown.duelingBonus)>(value(23));
        a.attackBonusBreakdown.closeProximityRangedBonus = static_cast<decltype(a.attackBonusBreakdown.closeProximityRangedBonus)>(value(24));
        a.attackBonusBreakdown.meleeOnRangedBonus = static_cast<decltype(a.attackBonusBreakdown.meleeOnRangedBonus)>(value(25));
        a.attackBonusBreakdown.weaponFocusBonus = static_cast<decltype(a.attackBonusBreakdown.weaponFocusBonus)>(value(26));
        a.attackBonusBreakdown.targetingBonus = static_cast<decltype(a.attackBonusBreakdown.targetingBonus)>(value(27));
        a.attackBonusBreakdown.superiorWeaponFocusBonus = static_cast<decltype(a.attackBonusBreakdown.superiorWeaponFocusBonus)>(value(28));
        a.attackBonusBreakdown.formBonus = static_cast<decltype(a.attackBonusBreakdown.formBonus)>(value(29));
        a.attackBonusBreakdown.dualStrikeBonus = static_cast<decltype(a.attackBonusBreakdown.dualStrikeBonus)>(value(30));
        a.attackBonusBreakdown.effectBonus = static_cast<decltype(a.attackBonusBreakdown.effectBonus)>(value(31));
        a.defenseBreakdown.total = static_cast<decltype(a.defenseBreakdown.total)>(value(32));
        a.defenseBreakdown.armor = static_cast<decltype(a.defenseBreakdown.armor)>(value(33));
        a.defenseBreakdown.dexterity = static_cast<decltype(a.defenseBreakdown.dexterity)>(value(34));
        a.defenseBreakdown.classDefense = static_cast<decltype(a.defenseBreakdown.classDefense)>(value(35));
        a.defenseBreakdown.natural = static_cast<decltype(a.defenseBreakdown.natural)>(value(36));
        a.defenseBreakdown.dodgeAndDeflection = static_cast<decltype(a.defenseBreakdown.dodgeAndDeflection)>(value(37));
        a.defenseBreakdown.feat = static_cast<decltype(a.defenseBreakdown.feat)>(value(38));
        a.defenseBreakdown.form = static_cast<decltype(a.defenseBreakdown.form)>(value(40));
        a.defenseBreakdown.debilitationPenalty = static_cast<decltype(a.defenseBreakdown.debilitationPenalty)>(value(41));
        a.damageBreakdown.strengthModifier = static_cast<decltype(a.damageBreakdown.strengthModifier)>(value(42));
        a.damageBreakdown.otherSpecialBonus = static_cast<decltype(a.damageBreakdown.otherSpecialBonus)>(value(43));
        a.damageBreakdown.sneakAttack = static_cast<decltype(a.damageBreakdown.sneakAttack)>(value(44));
        a.damageBreakdown.weaponSpecialization = static_cast<decltype(a.damageBreakdown.weaponSpecialization)>(value(45));
        a.damageBreakdown.combatFeatDamage = static_cast<decltype(a.damageBreakdown.combatFeatDamage)>(value(46));
        a.damageBreakdown.preciseShotDamage = static_cast<decltype(a.damageBreakdown.preciseShotDamage)>(value(47));
        a.damageBreakdown.formDamage = static_cast<decltype(a.damageBreakdown.formDamage)>(value(48));
        a.damageBreakdown.unarmedFeatDamage209 = static_cast<decltype(a.damageBreakdown.unarmedFeatDamage209)>(value(49));
        a.damageBreakdown.unarmedFeatDamage212 = static_cast<decltype(a.damageBreakdown.unarmedFeatDamage212)>(value(50));
        a.damageBreakdown.criticalMultiplier = static_cast<decltype(a.damageBreakdown.criticalMultiplier)>(value(51));
        a.attackBonusBreakdown.inspireFollowersBonus = value(52);
        a.attackBonusBreakdown.leaderCharismaBonus = value(53);
        a.attackBonusBreakdown.crushOppositionPenalty = value(54);
        a.effectsAfterOnHit = value(55) < 0 ? std::numeric_limits<size_t>::max()
                                            : static_cast<size_t>(value(55));
        a.reportsEffectOutcome = value(56) != 0;
        a.effectCode = value(57);
        a.saveRecord.saveType = value(58);
        a.saveRecord.saveRoll = value(59);
        a.saveRecord.modifierTotal = value(60);
        a.saveRecord.baseSave = value(61);
        a.saveRecord.finalTotal = value(62);
        a.saveRecord.difficultyClass = value(63);
        a.saveRecord.outcome = value(64);
        a.damageBreakdown.effectDamage = value(65);
        const auto &slots = g->getList("DamageSlots");
        for (size_t n = 0; n < std::min(slots.size(), a.damageBreakdown.rawDamageSlots.size()); ++n) {
            a.damageBreakdown.rawDamageSlots[n] = slots[n]->getInt("Value");
        }
        a.sourceItem = std::dynamic_pointer_cast<Item>(saved.sources[index * 2].boundObject());
        a.sourceActor = saved.sources[index * 2 + 1].boundObject();
        a.targetEffects = saved.targetEffects[index];
        for (auto &effect : a.targetEffects) {
            effect.restoring = false;
        }
        a.history = std::make_shared<AttackHistory>(*saved.histories[index].history);
        a.eventFields = std::make_shared<AttackEventFields>(*saved.histories[index].fields);
        a.kind = static_cast<PhysicalAttackKind>(a.eventFields->weaponAttackType);
        if (auto p = g->findStruct("OnHit")) {
            auto onHit = SavedWeaponImpact::fromGff(*p, SerializedIdentityContext {});
            a.onHitApplications = std::move(onHit.applications);
            a.deferredFeedback = std::move(onHit.feedback);
            for (auto &application : a.onHitApplications) {
                application.creator = a.sourceActor;
            }
        }
        ++index;
    }
}

void AttackSchedule::saveContinuation(resource::Gff &g) const {
    using F = resource::Gff::Field;
    g.fields().push_back(F::newInt("Phase", _state));
    g.fields().push_back(F::newByte("Melee", _melee));
    g.fields().push_back(F::newByte("Ranged", _ranged));
}
void AttackSchedule::restoreContinuation(const resource::Gff &g) {
    static constexpr int kDamageDonePhase = 4;
    const int phase = g.getInt("Phase");
    if (phase == WaitAttack) {
        _state = WaitAttack;
    } else if (phase >= kDamageDonePhase) {
        _state = Finish;
    } else {
        _state = Attack;
    }
    _melee = g.getBool("Melee");
    _ranged = g.getBool("Ranged");
    // Earlier saves keep the swing's clock beside its phase.
    _swingElapsedAtLoadMilliseconds.reset();
    if (int32_t elapsed = 0; g.readInt(elapsed, "MeleeElapsed")) {
        _swingElapsedAtLoadMilliseconds = elapsed;
    }
}

int AttackSchedule::pauseLeftAtLoadMilliseconds() const {
    if (!_swingElapsedAtLoadMilliseconds || !releasing()) {
        return 0;
    }
    // A swing whose pause had run still lands what it has left.
    return std::max(1, kPhysicalAttackPauseMilliseconds - *_swingElapsedAtLoadMilliseconds);
}

static bool producesItemOnHitEffects(AttackResultType result) {
    return isAttackSuccessful(result) ||
           result == AttackResultType::Deflected;
}

void AttackBuffer::resolveItemOnHitProperties(
    const Creature &attacker,
    Object &target,
    Attack &attack) {

    if (attack.onHitResolved) {
        return;
    }
    attack.onHitResolved = true;
    const auto sourceItem = attack.sourceItem.resolve();
    if (!sourceItem || !producesItemOnHitEffects(attack.result)) {
        return;
    }

    auto *targetCreature = dyn_cast<Creature>(&target);
    if (!targetCreature) {
        return;
    }

    for (const ItemOnHitProperty &property :
         sourceItem->itemOnHitProperties()) {
        // A slay property works, and has its save rolled, only against a
        // creature of its group.
        if ((property.subtype == ItemOnHitSubtype::SlayRG &&
             !matchesSlayRacialGroup(static_cast<int>(targetCreature->racialType()), property.parameter)) ||
            (property.subtype == ItemOnHitSubtype::SlayAG &&
             !targetCreature->isInAlignmentGroup(property.parameter))) {
            continue;
        }
        if (property.appliesStateForDuration &&
            (property.chance <= 0 || property.duration <= 0.0f)) {
            continue;
        }

        if (property.appliesStateForDuration || property.chance != 100) {
            int chanceRoll = randomInt(0, 99);
            if (chanceRoll >= property.chance) {
                continue;
            }
        }

        std::optional<int> effectOutcomeType =
            getItemOnHitEffectOutcomeType(property.subtype);
        if (effectOutcomeType) {
            for (ItemOnHitApplication &pending :
                 attack.onHitApplications) {
                pending.emitEffectOutcome = false;
            }
        }

        EffectOutcomeBreakdown effectOutcome;
        bool saved = false;
        if (property.savingThrow != SavingThrow::None) {
            SavingThrowBreakdown save =
                targetCreature->getSavingThrowBreakdown(
                    property.savingThrow,
                    property.savingThrowType, attacker);
            int roll = randomInt(1, 20);
            int total = roll + save.total();
            const auto result = targetCreature->getSavingThrowResult(total, property.difficultyClass,
                                                                     property.savingThrowType, attacker);
            saved = result != SavingThrowResult::Failed;

            attack.deferredFeedback.emplace_back(SavingThrowFeedback {
                property.savingThrow,
                save.base,
                save.modifier,
                roll,
                property.difficultyClass,
                property.savingThrowType,
            });

            if (effectOutcomeType) {
                effectOutcome.present = true;
                effectOutcome.saveType =
                    static_cast<int>(property.savingThrow);
                effectOutcome.effectType = *effectOutcomeType;
                effectOutcome.saveMode = 0;
                effectOutcome.saveRoll = roll;
                effectOutcome.modifierTotal = save.modifier;
                effectOutcome.baseSave = save.base;
                effectOutcome.finalTotal = total;
                effectOutcome.difficultyClass =
                    property.difficultyClass;
                effectOutcome.outcome = static_cast<int>(result);
            }
        }
        if (saved) {
            continue;
        }

        if (property.subtype == ItemOnHitSubtype::AbilityDrain &&
            property.parameter >= static_cast<int>(Ability::Strength) &&
            property.parameter <= static_cast<int>(Ability::Charisma)) {
            attack.deferredFeedback.emplace_back(AbilityDrainFeedback {
                static_cast<Ability>(property.parameter),
                kAbilityDrainAmount,
                kAbilityDrainSeconds,
            });
        }

        attack.onHitApplications.emplace_back(ItemOnHitApplication {
            property.subtype,
            property.duration,
            property.parameter,
            attack.sourceActor,
            effectOutcome,
            effectOutcomeType.has_value(),
        });
    }
}

bool AttackBuffer::resolveDamage(
    const Creature &attacker,
    Object &target,
    Attack &attack) {

    const auto generation = _signalGeneration;
    // A cutscene hit, a hit on a plot target and a party member's hit during
    // a conversation apply no item on-hit property and show no hit or
    // deflection visual.
    const bool takesEffect = !_cutscene && !target.plotFlag() && !isPartyHitInConversation(attacker);
    if (attack.result == AttackResultType::Deflected) {
        // A returned shot does not consume the defender's finite pools. Its
        // item on-hit properties still resolve against the defender.
        attack.effectsAfterOnHit = attack.targetEffects.size();
        if (takesEffect) {
            resolveItemOnHitProperties(attacker, target, attack);
            appendHitVisuals(attacker, attack);
        }
        return generation == _signalGeneration;
    }
    if (!attack.damage.empty() && !attack.damage.isResolved()) {
        attack.damage.resolvePhysical(target, attacker);
        // Mitigation lines travel with the round's first release: a ranged
        // round's first discharge, a melee round's first hit.
        for (const auto &feedback : attack.damage.resolution().mitigationFeedback) {
            attack.deferredFeedback.emplace_back(feedback);
        }
    }
    if (generation != _signalGeneration) {
        return false;
    }
    // Item on-hit effects take effect before the hit visuals and the death
    // that follow them.
    attack.effectsAfterOnHit = attack.targetEffects.size();
    if (takesEffect) {
        resolveItemOnHitProperties(attacker, target, attack);
        appendHitVisuals(attacker, attack);
    }
    if (!attack.ranged && attack.damage.isResolved()) {
        attack.eventFields->killingBlow = getHitDamageTotal(attack.damage) >= target.currentHitPoints();
        if (attack.coupDeGrace && isa<Creature>(target)) {
            auto death = std::make_shared<DeathEffect>(false, true, false);
            death->setSaveFacingCreator(attack.sourceActor.resolve());
            auto instance = death->saveFacingInstance();
            instance.effect = std::move(death);
            instance.setDuration(DurationType::Instant, 0.0f);
            attack.targetEffects.push_back(std::move(instance));
        }
    }
    return generation == _signalGeneration;
}

// The damage types a hit dealt show the hit visual of damagehitvisual.2da
// (the ranged column for a ranged hit), and a deflected bolt shows the
// deflection. A blank cell names no visual effect.
void AttackBuffer::appendHitVisuals(const Creature &attacker, Attack &attack) {
    static constexpr int kDeflectionVisual = 4023;
    auto &game = attacker.game();
    if (attack.damage.isResolved()) {
        const auto &amounts = attack.damage.resolution().damageAmounts;
        for (int slot = 3; slot < 14; ++slot) {
            if (amounts[slot] <= 0) {
                continue;
            }
            const int id = attacker.services().game.visualEffects.hitVisual(slot, attack.ranged);
            if (id <= 0) {
                continue;
            }
            appendTargetEffect(attack, game.newEffect<VisualEffect>(id, false, attacker.services()),
                               DurationType::Instant, 0.0f);
        }
    }
    // Of the interception results only a deflected shot reaches the damage
    // step, so it alone shows the deflection.
    if (attack.result == AttackResultType::Deflected)
        appendTargetEffect(attack, game.newEffect<VisualEffect>(kDeflectionVisual, false, attacker.services()),
                           DurationType::Instant, 0.0f);
}

// A hit's lines go out before its feat's stun meets the target, whose immunity
// to it is looked up here.
static bool isStunRefused(int effectCode, const Object &target, std::optional<std::reference_wrapper<const Creature>> attacker) {
    const auto *creature = dyn_cast<Creature>(&target);
    return effectCode == kEffectCodeStun && creature &&
           hasStateSpecificImmunity(*creature, CreatureState::Stun, attacker);
}

// A hit whose feat attempted a saving throw reports the effect it applied,
// as soon as the hit is released. A target that saved or is immune takes none.
void AttackBuffer::reportEffectOutcome(Game &game, ServicesView &services, const Object &target, Attack &attack) {
    if (!attack.reportsEffectOutcome) {
        return;
    }
    attack.reportsEffectOutcome = false;
    const auto attacker = attack.sourceActor.resolve();
    if (attack.effectCode == 0 || isStunRefused(attack.effectCode, target, Creature::asCreature(attacker))) {
        return;
    }
    auto record = attack.saveRecord;
    record.present = true;
    record.effectType = attack.effectCode;
    addAttackEffectOutcomeFeedback(game, attacker, target, record);
}

void AttackBuffer::resolve(Creature &attacker, Object &target) {
    // A ranged animation without discharges resolves an empty round.

    // Each hit is already resolved. Publish the round summary without
    // consuming protection again or rerunning post-roll work.
    int resolvedBaseDamage = 0;
    for (const auto &attack : _attacks) {
        // Only the positive damage of resolved hits counts; misses and
        // returned bolts have none resolved against the target.
        if (attack.damage.isResolved()) {
            const int baseDamage = attack.damage.resolvedDamage();
            if (baseDamage > 0) {
                resolvedBaseDamage += baseDamage;
            }
        }
    }
    if (resolvedBaseDamage >= target.currentHitPoints()) {
        attacker.incrementFuryDamageBonus();
    }
    for (auto &attack : _attacks) {
        // The reaction is settled later; the debug texts stay empty.
        auto &fields = *attack.eventFields;
        fields.result = attack.result;
        fields.deflected = attack.result == AttackResultType::Deflected;
        fields.ranged = attack.ranged;
        // A ranged attack publishes the endpoint and flight time of the
        // discharge that carried it.
        const auto discharge = std::find_if(_discharges.begin(), _discharges.end(),
                                            [&](const Discharge &d) { return d.attack == static_cast<int>(&attack - &_attacks.front()); });
        if (attack.ranged && discharge != _discharges.end()) {
            fields.rangedTarget = {discharge->endpoint.x, discharge->endpoint.y, discharge->endpoint.z};
            fields.reactionDelay = discharge->delayMilliseconds;
        }
        // The weapon attack type tells the hand, extra and unarmed attacks apart.
        fields.weaponAttackType = static_cast<int>(attack.kind);
        fields.coupDeGrace = attack.coupDeGrace;
        if (attack.damage.isResolved()) {
            fields.damage = attack.damage.resolution().damageAmounts;
        }
    }
    // Every record carries the round's animation length.
    for (auto &attack : _attacks) {
        attack.eventFields->animationLength = kPhysicalAttackPauseMilliseconds;
    }
    if (_roundFields) {
        _roundFields->animationLength = kPhysicalAttackPauseMilliseconds;
    }
    // Until a hit is released, the melee record holds the last attack resolved,
    // without its damage, which travels with the hit.
    if (_roundFields && !_roundFields->ranged && !_attacks.empty()) {
        const auto &last = _attacks.back();
        _roundHistory->type = last.history->type;
        _roundFields->result = last.eventFields->result;
        _roundFields->weaponAttackType = last.eventFields->weaponAttackType;
        _roundFields->deflected = last.eventFields->deflected;
        _roundFields->coupDeGrace = last.eventFields->coupDeGrace;
        _roundFields->killingBlow = last.eventFields->killingBlow;
        _roundFields->damage.fill(DamageEffect::ApplicationContext::kAbsentDamageAmount);
    }
    // The ranged record keeps the round-level values of its last hit shot;
    // releases only replace the per-discharge snapshot.
    if (_roundFields && _roundFields->ranged) {
        for (const auto &discharge : _discharges) {
            if (discharge.attack < 0 || static_cast<size_t>(discharge.attack) >= _attacks.size()) {
                continue;
            }
            const auto &fields = *_attacks[discharge.attack].eventFields;
            _roundFields->deflected = fields.deflected;
            _roundFields->coupDeGrace = fields.coupDeGrace;
            _roundFields->killingBlow = fields.killingBlow;
        }
    }
}

std::optional<AttackReaction> AttackBuffer::resolveReaction(const Creature &target, bool engaged, bool targetEngaged,
                                                            bool targetHasRoom, bool forced, bool &committed) {
    committed = false;
    const bool ranged = _roundFields && _roundFields->ranged;
    if (!ranged && _attacks.empty()) {
        return std::nullopt;
    }
    const bool anyHit = std::any_of(_attacks.begin(), _attacks.end(),
                                    [](const Attack &attack) { return attack.rolledHitLike; });
    const auto result = recordResult();
    const auto reaction = resolveAttackReaction(target, ranged, result, anyHit, engaged,
                                                targetEngaged, targetHasRoom, forced, committed);
    const int length = committed ? kPhysicalAttackPauseMilliseconds : 0;
    for (auto &attack : _attacks) {
        attack.eventFields->reactionAnimation = reaction;
        attack.eventFields->reactionAnimationLength = length;
    }
    if (_roundFields) {
        _roundFields->reactionAnimation = reaction;
        _roundFields->reactionAnimationLength = length;
    }
    return reaction;
}

static void enqueueAppliedEffect(Module &module, const Game &game, const Object &caller, const Object &target,
                                 EffectInstance effect, uint64_t when) {
    SavedEventRecord event;
    game.setEventDue(event, when);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.caller = SavedObjectReference::fromRuntimeId(caller.id());
    event.eventId = static_cast<uint32_t>(SavedEventType::ApplyEffect);
    event.payload = std::move(effect);
    module.enqueueSaveEvent(std::move(event));
}

static constexpr int kProjectileMissVisualEffect = 4032;

// The impact of a bolt that hits nothing is shown at its endpoint, owned by the area.
static void queueProjectileMissImpact(Game &game, ServicesView &services, const Object &caller,
                                      const glm::vec3 &point, uint64_t when) {
    auto module = game.module();
    auto visual = std::make_shared<VisualEffect>(kProjectileMissVisualEffect, false, services);
    visual->setLocation(point);
    visual->setSaveFacingCreator(game.getObjectById(caller.id()));
    auto instance = visual->saveFacingInstance();
    instance.effect = visual;
    instance.setDuration(DurationType::Instant, 0.0f);
    enqueueAppliedEffect(*module, game, caller, *module->area(), std::move(instance), when);
}

void AttackBuffer::applyDamage(
    Attack &attack,
    Creature &attacker,
    Object &target,
    Game &game,
    uint64_t impactTime) {

    if (attack.damage.empty()) {
        return;
    }
    DamageEffect::ApplicationContext context;
    context.damageAmounts = attack.damage.resolution().damageAmounts;
    context.suppressDamageShields = attack.ranged;
    // The hit's own attack line reports it.
    context.feedbackHandled = true;

    auto effect = game.newEffect<DamageEffect>(
        std::move(attack.damage),
        std::move(context));
    effect->setSaveFacingCreator(attack.sourceActor.resolve());
    auto instance = effect->saveFacingInstance();
    instance.effect = effect;
    instance.setDuration(DurationType::Instant, 0.0f);
    enqueueAppliedEffect(*game.module(), game, attacker, target, std::move(instance), impactTime);
}

void AttackBuffer::applyEffects(
    Attack &attack,
    Creature &attacker,
    Object &target,
    Game &game,
    ServicesView &services,
    uint64_t impactTime,
    std::vector<ItemOnHitApplication> onHit) {

    // Take the hit's work before its damage or effects can change the round.
    auto targetEffects = std::move(attack.targetEffects);
    const size_t split = std::min(attack.effectsAfterOnHit, targetEffects.size());
    const bool deferTargetEffects = !isa<Creature>(target);
    if (!isAttackSuccessful(attack.result)) {
        game.floatingText().addMiss(attacker, target);
    }
    applyDamage(attack, attacker, target, game, impactTime);
    // Non-creature melee recipients receive their effects after weapon damage
    // at the same deadline. Creature melee effects are synchronous. In both
    // cases the emitted hit owns the remaining work. Item on-hit effects come
    // before the hit visuals and the death.
    auto applyTargetEffect = [&](EffectInstance &effect) {
        if (deferTargetEffects) {
            enqueueAppliedEffect(*game.module(), game, attacker, target, std::move(effect), impactTime);
        } else {
            target.applyEffect(std::move(effect));
        }
    };
    for (size_t index = 0; index < split; ++index) {
        applyTargetEffect(targetEffects[index]);
    }
    applyItemOnHitApplications(std::move(onHit), target, game, services);
    for (size_t index = split; index < targetEffects.size(); ++index) {
        applyTargetEffect(targetEffects[index]);
    }
}

void AttackBuffer::publishAttacked(
    const Attack &attack,
    const std::shared_ptr<AttackHistory> &history,
    const std::shared_ptr<AttackEventFields> &fields,
    Game &game,
    const Creature &attacker,
    const Object &target,
    uint64_t when) {

    if (!isa<Creature>(target) && !isa<Door>(target) && !isa<Placeable>(target)) {
        return;
    }
    // The event shares the record; delivery reads its values at that time.
    SavedCombatAttack payload;
    payload.history = history;
    payload.fields = fields;
    payload.reactionObject = SavedObjectReference::fromRuntimeId(target.id());
    const auto weapon = attack.sourceItem.resolve();
    payload.ammoItem = SavedObjectReference::fromRuntimeId(weapon ? weapon->id() : script::kObjectInvalid);
    SavedEventRecord event;
    game.setEventDue(event, when);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.caller = SavedObjectReference::fromRuntimeId(attacker.id());
    event.eventId = static_cast<uint32_t>(SavedEventType::OnMeleeAttacked);
    event.payload = std::move(payload);
    game.module()->enqueueSaveEvent(std::move(event));
}

void AttackBuffer::signalAttack(
    Attack &attack,
    Game &game,
    ServicesView &services,
    Creature &attacker,
    Object &target) {

    if (attack.signaled) {
        return;
    }
    attack.signaled = true;
    const uint64_t impactTime = game.worldTimeMilliseconds();
    // The released hit takes over the round's record; every melee hit,
    // misses included, sends the attacked event with that shared record, and
    // its damage follows in the same instant.
    if (_roundFields) {
        _roundHistory->type = attack.history->type;
        _roundFields->result = attack.eventFields->result;
        _roundFields->weaponAttackType = attack.eventFields->weaponAttackType;
        _roundFields->deflected = attack.eventFields->deflected;
        _roundFields->coupDeGrace = attack.eventFields->coupDeGrace;
        _roundFields->killingBlow = attack.eventFields->killingBlow;
        _roundFields->damage = attack.eventFields->damage;
    }
    _recordRoll = attack.roll;
    _recordModifier = _cutscene ? 0 : attack.attackBonusBreakdown.total();
    publishAttacked(attack,
                    _roundHistory ? _roundHistory : attack.history,
                    _roundFields ? _roundFields : attack.eventFields,
                    game, attacker, target, impactTime);
    addCombatFeedback(game, services, attacker, target, attack);
    reportEffectOutcome(game, services, target, attack);
    addDeflectionFeedback(game, services, attacker, target, attack);
    // A hit sends the feedback the round has gathered, after its damage; a
    // miss leaves it for the next hit.
    auto feedback = isAttackSuccessful(attack.result) ? takeDeferredFeedback()
                                                      : std::vector<DeferredCombatFeedback> {};
    auto applications = std::move(attack.onHitApplications);
    attack.onHitApplications.clear();
    applyEffects(attack, attacker, target, game, services, impactTime, std::move(applications));
    releaseDeferredFeedback(game, attacker, target, impactTime, std::move(feedback));
}

void AttackBuffer::returnDeflected(
    Attack &attack,
    Game &game,
    Creature &attacker,
    Creature &deflector,
    uint64_t impactTime) {

    if (attack.damage.empty()) {
        return;
    }
    // The returned bolt meets the shooter's resistance and immunity when it is
    // released, and the deflector strikes the shooter with damage the shooter
    // created.
    // The shooter is both the receiver and the damager of this resolution, so
    // its mitigation lines join the round's feedback, which the next discharge
    // released carries; after the last discharge they are never shown.
    attack.damage.resolveReturned(attacker);
    for (const auto &feedback : attack.damage.resolution().mitigationFeedback) {
        attack.deferredFeedback.emplace_back(ReturnedMitigationFeedback {feedback});
    }
    DamageEffect::ApplicationContext context;
    context.damageAmounts = attack.damage.resolution().damageAmounts;
    context.suppressDamageShields = true;
    context.feedbackHandled = true;
    auto effect = game.newEffect<DamageEffect>(std::move(attack.damage), std::move(context));
    effect->setSaveFacingCreator(game.getObjectById(attacker.id()));
    auto instance = effect->saveFacingInstance();
    instance.effect = effect;
    instance.setDuration(DurationType::Instant, 0.0f);
    enqueueAppliedEffect(*game.module(), game, deflector, attacker, std::move(instance), impactTime);
}

void AttackBuffer::releaseTargetWork(
    Game &game,
    Creature &attacker,
    Object &target,
    uint64_t impactTime) {

    // Take the round's work before any of it can change the round. Attack by
    // attack, the item on-hit work takes effect after the effects that precede
    // it and before the hit visuals and the death that follow it.
    struct AttackWork {
        std::vector<EffectInstance> beforeOnHit;
        std::vector<ItemOnHitApplication> onHit;
        std::vector<EffectInstance> afterOnHit;
    };
    std::vector<AttackWork> work;
    for (auto &attack : _attacks) {
        AttackWork entry;
        const size_t split = std::min(attack.effectsAfterOnHit, attack.targetEffects.size());
        for (size_t index = 0; index < attack.targetEffects.size(); ++index) {
            auto &destination = index < split ? entry.beforeOnHit : entry.afterOnHit;
            destination.push_back(std::move(attack.targetEffects[index]));
        }
        attack.targetEffects.clear();
        entry.onHit = std::move(attack.onHitApplications);
        attack.onHitApplications.clear();
        work.push_back(std::move(entry));
    }
    auto module = game.module();
    for (auto &entry : work) {
        for (auto &effect : entry.beforeOnHit) {
            enqueueAppliedEffect(*module, game, attacker, target, std::move(effect), impactTime);
        }
        if (!entry.onHit.empty()) {
            SavedWeaponImpact onHit;
            onHit.applications = std::move(entry.onHit);
            onHit.source = SavedObjectReference::fromRuntimeId(attacker.id());
            game.bindSavedObjectReference(onHit.source);
            SavedEventRecord event;
            game.setEventDue(event, impactTime);
            event.eventId = static_cast<uint32_t>(SavedEventType::ItemOnHitSpellImpact);
            event.object = SavedObjectReference::fromRuntimeId(target.id());
            event.caller = onHit.source;
            event.payload = std::move(onHit);
            module->enqueueSaveEvent(std::move(event));
        }
        for (auto &effect : entry.afterOnHit) {
            enqueueAppliedEffect(*module, game, attacker, target, std::move(effect), impactTime);
        }
    }
}

std::vector<DeferredCombatFeedback> AttackBuffer::takeDeferredFeedback() {
    std::vector<DeferredCombatFeedback> result;
    for (auto &attack : _attacks) {
        for (auto &feedback : attack.deferredFeedback) {
            result.push_back(std::move(feedback));
        }
        attack.deferredFeedback.clear();
    }
    return result;
}

void AttackBuffer::releaseDeferredFeedback(
    Game &game,
    Creature &attacker,
    Object &target,
    uint64_t impactTime,
    std::vector<DeferredCombatFeedback> feedback) {

    // Each piece travels as its own feedback-log message from the attacker to
    // the target, delivered at the release's impact.
    auto module = game.module();
    for (const auto &record : feedback) {
        SavedEventRecord event;
        game.setEventDue(event, impactTime);
        event.eventId = static_cast<uint32_t>(SavedEventType::FeedbackMessage);
        event.object = SavedObjectReference::fromRuntimeId(target.id());
        event.caller = SavedObjectReference::fromRuntimeId(attacker.id());
        event.payload = CombatFeedbackMessage {record};
        module->enqueueSaveEvent(std::move(event));
    }
}

void AttackBuffer::signalDischarge(
    const Discharge &discharge,
    Game &game,
    ServicesView &services,
    Creature &attacker,
    Object &target) {

    const auto generation = _signalGeneration;
    const uint64_t now = game.worldTimeMilliseconds();
    const uint64_t impactTime = now + static_cast<uint64_t>(discharge.delayMilliseconds);
    auto *targetCreature = dyn_cast<Creature>(&target);
    Attack *attack = discharge.attack >= 0 && static_cast<size_t>(discharge.attack) < _attacks.size()
                         ? &_attacks[discharge.attack]
                         : nullptr;
    // The released discharge writes its snapshot into the round's record.
    // Events already queued for earlier shots of this round share that record.
    if (_roundFields) {
        _roundFields->result = discharge.result;
        _roundHistory->type = discharge.attackType;
        _roundFields->weaponAttackType = discharge.weaponAttackType;
        _roundFields->rangedTarget = {discharge.endpoint.x, discharge.endpoint.y, discharge.endpoint.z};
        _roundFields->reactionDelay = discharge.delayMilliseconds;
        if (attack) {
            _roundFields->damage = attack->eventFields->damage;
        } else {
            _roundFields->damage.fill(DamageEffect::ApplicationContext::kAbsentDamageAmount);
        }
    }
    _recordRoll = discharge.recordRoll;
    _recordModifier = discharge.recordModifier;
    const auto attackType = static_cast<FeatType>(discharge.attackType);
    if (attack) {
        // Only a hit shot carries an attack roll and sends the attacked event.
        attack->signaled = true;
        publishAttacked(*attack,
                        _roundHistory ? _roundHistory : attack->history,
                        _roundFields ? _roundFields : attack->eventFields,
                        game, attacker, target, now);
        addCombatFeedback(game, services, attacker, target, *attack);
    }
    if (attack) {
        reportEffectOutcome(game, services, target, *attack);
        addDeflectionFeedback(game, services, attacker, target, *attack);
    }
    // Every discharge, a miss included, sends the feedback gathered so far,
    // timed to its own impact.
    releaseDeferredFeedback(game, attacker, target, impactTime, takeDeferredFeedback());

    SafeProjectileShot shot;
    shot.endpoint = discharge.endpoint;
    shot.delayMilliseconds = static_cast<uint32_t>(discharge.delayMilliseconds);
    shot.hand = discharge.hand;
    shot.special = isRangedPowerBlastFeat(attackType);
    if (isHitLikeRangedResult(discharge.result)) {
        shot.result = discharge.result;
        if (targetCreature && (discharge.result == AttackResultType::Parried ||
                               discharge.result == AttackResultType::ShieldHit)) {
            // A parried or shielded bolt bounces off towards a miss point.
            shot.endpoint = projectileMissLocation(target, attacker, game);
            const int missedBy = projectileDelayMilliseconds(target.position(), shot.endpoint);
            shot.missedByMilliseconds = static_cast<uint32_t>(missedBy);
            // The bounce is written into the round's record, which queued
            // events of this round still read.
            if (_roundFields) {
                _roundFields->rangedTarget = {shot.endpoint.x, shot.endpoint.y, shot.endpoint.z};
                _roundFields->missedBy = missedBy;
            }
            queueProjectileMissImpact(game, services, target, shot.endpoint, now + static_cast<uint64_t>(missedBy));
        } else if (attack && targetCreature && discharge.result == AttackResultType::Deflected) {
            returnDeflected(*attack, game, attacker, *targetCreature,
                            now + 2 * static_cast<uint64_t>(discharge.delayMilliseconds));
        } else if (attack) {
            applyDamage(*attack, attacker, target, game, impactTime);
        }
        if (generation != _signalGeneration) {
            return;
        }
        if (!_targetWorkReleased) {
            _targetWorkReleased = true;
            releaseTargetWork(game, attacker, target, impactTime);
        }
    } else {
        shot.result = AttackResultType::Miss;
        queueProjectileMissImpact(game, services, attacker, discharge.endpoint, impactTime);
    }
    if (generation != _signalGeneration) {
        return;
    }

    // Every discharge is shown from the weapon in its hand, without an AI event.
    const auto weapon = discharge.hand == 0   ? attacker.getEquippedItem(InventorySlots::rightWeapon)
                        : discharge.hand == 1 ? attacker.getEquippedItem(InventorySlots::leftWeapon)
                                              : nullptr;
    if (weapon) {
        services.game.projectiles.launchSafeProjectile(attacker, target, *weapon, shot, game, services);
    }
}

size_t AttackBuffer::signalReadyRanged(
    uint32_t run,
    bool flush,
    Game &game,
    ServicesView &services,
    Creature &attacker,
    Object &target) {

    // Every discharge that is due goes out; the swing's end releases the rest.
    const auto generation = _signalGeneration;
    size_t signaled = 0;
    while (generation == _signalGeneration && hasPendingDischarges()) {
        const Discharge discharge = _discharges[_nextDischarge];
        if (!flush && static_cast<uint32_t>(discharge.timeMilliseconds) >= run) {
            break;
        }
        // Consume the discharge before releasing it, which may cancel the round.
        ++_nextDischarge;
        ++signaled;
        signalDischarge(discharge, game, services, attacker, target);
    }
    return signaled;
}

void AttackBuffer::prepareMeleeSequence(
    const IAnimations &animations,
    const std::vector<std::string> &attackAnimations) {

    ++_signalGeneration;
    assert(!_attacks.empty() && "Physical attack buffer is empty");
    assert(std::none_of(
               _attacks.begin(),
               _attacks.end(),
               [](const Attack &attack) { return attack.ranged; }) &&
           "Ranged attack in melee sequence");
    assert(attackAnimations.size() == _attacks.size() &&
           "melee attack animation count does not match attack count");

    for (size_t index = 0; index < _attacks.size(); ++index) {
        Attack &attack = _attacks[index];
        attack.impactTimeMilliseconds = _cutsceneHitsAtRelease
                                            ? 0
                                            : animations.getMeleeImpactTime(attackAnimations[index], index);
        attack.signaled = false;
    }

    _pendingMeleeAttacks = _attacks.size();
    _meleeSequencePrepared = true;
}

size_t AttackBuffer::signalReadyMelee(
    uint32_t run,
    bool flush,
    Game &game,
    ServicesView &services,
    Creature &attacker,
    Object &target) {

    assert(_meleeSequencePrepared &&
           "melee attack sequence is not prepared");
    // Hits are released in attack order, each once the swing has run past its
    // impact time. The swing's end releases the rest.
    const auto generation = _signalGeneration;
    size_t signaled = 0;
    for (size_t index = 0; index < _attacks.size(); ++index) {
        if (generation != _signalGeneration || !hasPendingMelee()) {
            break;
        }
        Attack &attack = _attacks[index];
        if (attack.signaled) {
            continue;
        }
        if (!flush && static_cast<uint32_t>(attack.impactTimeMilliseconds) >= run) {
            break;
        }
        // Consume the pending hit before releasing it, which may cancel the
        // round and zero the count.
        --_pendingMeleeAttacks;
        ++signaled;
        // The release may retire the round, which ends the loop.
        signalAttack(attack, game, services, attacker, target);
    }
    return signaled;
}

void AttackBuffer::clearSpecialAttacks() {
    // Released shots keep the type they captured; the records lose it.
    if (_resolvingHistory) {
        _resolvingHistory->type = 0;
    }
    if (_roundHistory) {
        _roundHistory->type = 0;
    }
    for (auto &attack : _attacks) {
        attack.history->type = 0;
    }
}

void AttackBuffer::clearHistory() {
    // Retiring the round clears its attack data in place: undelivered events
    // share these records and read the cleared values when delivered. Pending
    // hits and undischarged shots are dropped with it.
    discardPending();
    if (_resolvingHistory) {
        *_resolvingHistory = AttackHistory {};
    }
    _resolvingHistory.reset();
    if (_roundHistory) {
        *_roundHistory = AttackHistory {};
    }
    if (_roundFields) {
        *_roundFields = AttackEventFields {};
    }
    _recordRoll = 0;
    _recordModifier = 0;
    _recordDeflection = DeflectionBreakdown {};
    for (auto &attack : _attacks) {
        *attack.history = AttackHistory {};
        *attack.eventFields = AttackEventFields {};
    }
}

void AttackBuffer::discardPending() {
    ++_signalGeneration;
    for (Attack &attack : _attacks) {
        attack.signaled = true;
    }
    _pendingMeleeAttacks = 0;
    // Undischarged shots are dropped; released bolts and their queued work remain.
    _discharges.clear();
    _nextDischarge = 0;
}

bool AttackBuffer::hasPendingMelee() const {
    return _meleeSequencePrepared && _pendingMeleeAttacks != 0;
}

static constexpr int kStrRefAttackSummary = 42042;
static constexpr int kStrRefAttackSuccessVerb = 42043;
static constexpr int kStrRefAttackFailureVerb = 42044;
static constexpr int kStrRefAttackFeat = 42046;
static constexpr int kStrRefAttackRoll = 42119;
static constexpr int kStrRefAttackRollSuccess = 42133;
static constexpr int kStrRefAttackRollFailure = 42134;
static constexpr int kStrRefAttackBreakdown = 42146;
static constexpr int kStrRefCriticalThreatBreakdown = 42148;
static constexpr int kStrRefDefenseBreakdown = 42149;
static constexpr int kStrRefDamageBreakdown = 42150;
static constexpr int kStrRefStrengthModifier = 42154;
static constexpr int kStrRefOtherDamageBonus = 42155;
static constexpr int kStrRefSneakAttackDamage = 42156;
static constexpr int kStrRefConfirmedCritical = 1511;
static constexpr int kStrRefCriticalThreatConfirmed = 1392;
static constexpr int kStrRefCriticalThreatFailed = 1393;
static constexpr int kStrRefUniversalDamage = 1422;
static constexpr int kStrRefPhysicalDamage = 1423;
static constexpr int kStrRefAcidDamage = 1440;
static constexpr int kStrRefColdDamage = 1441;
static constexpr int kStrRefLightSideDamage = 1442;
static constexpr int kStrRefElectricalDamage = 1443;
static constexpr int kStrRefFireDamage = 1444;
static constexpr int kStrRefDarkSideDamage = 1445;
static constexpr int kStrRefSonicDamage = 1446;
static constexpr int kStrRefIonDamage = 1447;
static constexpr int kStrRefEnergyDamage = 1448;
static constexpr int kStrRefMainhand = 42314;
static constexpr int kStrRefOffhand = 42315;
static constexpr int kStrRefAttackRollComponent = 42316;
static constexpr int kStrRefMeleeOnRangedBonus = 42317;
static constexpr int kStrRefFeatAttackBonus = 42318;
static constexpr int kStrRefCloseProximityRangedBonus = 42330;
static constexpr int kStrRefWeaponFocusBonus = 42331;
static constexpr int kStrRefEffectBonus = 42332;
static constexpr int kStrRefDualWieldPenalty = 42333;
static constexpr int kStrRefSmallOffhandBonus = 42334;
static constexpr int kStrRefDefenseArmor = 42338;
static constexpr int kStrRefDefenseDexterity = 42339;
static constexpr int kStrRefDefenseClass = 42340;
static constexpr int kStrRefDefenseNatural = 42341;
static constexpr int kStrRefDefenseEffects = 42342;
static constexpr int kStrRefDefenseFeat = 42343;
static constexpr int kStrRefWeaponSpecializationDamage = 42363;
static constexpr int kStrRefDexterityModifier = 42375;
static constexpr int kStrRefCriticalDamageMultiplier = 42386;
static constexpr int kStrRefCoupDeGrace = 42303;
static constexpr int kStrRefSneakAttack = 1459;
static constexpr int kStrRefAttackParried = 42411;
static constexpr int kStrRefAttackDeflected = 42421;
static constexpr int kStrRefAutomaticHit = 42390;
static constexpr int kStrRefAutomaticMiss = 42391;
static constexpr int kStrRefAttackEffect = 42030;
static constexpr int kStrRefNotStunned = 42073;
static constexpr int kStrRefBaseAttackBonus = 42392;
static constexpr int kStrRefPoisonDamage = 41902;
static constexpr int kStrRefDefenseDebilitated = 42427;
static constexpr int kStrRefImprovedToughnessDamage = 42433;
static constexpr int kStrRefWookieeEnduranceDamage = 42434;
static constexpr int kStrRefDeflectionBreakdown = 42417;
static constexpr int kStrRefDeflectionBaseAttackBonus = 42419;
static constexpr int kStrRefDeflectionEffects = 42620;
static constexpr int kStrRefDualStrikeBonus = 48201;
static constexpr int kStrRefEffectDamage = 113780;
static constexpr int kStrRefPcCharismaBonus = 126694;

// The attack bonus of Inspire Followers VI and the penalty of Crush
// Opposition VI; the lower ranks give one point.
static constexpr int kInspireFollowersVIBonus = 2;
static constexpr int kCrushOppositionVIPenalty = -2;

static void appendDefenseComponent(
    Game &game,
    ServicesView &services,
    std::string &breakdown,
    int strRef,
    int value) {

    if (value == 0) {
        return;
    }
    breakdown += game.getFeedbackText(strRef,
                                      {{0, std::to_string(value)}});
}

static void appendDamageComponent(
    Game &game,
    ServicesView &services,
    std::string &breakdown,
    int strRef,
    int value) {

    if (value <= 0) {
        return;
    }
    if (!breakdown.empty()) {
        breakdown += " + ";
    }
    breakdown += game.getFeedbackText(strRef,
                                      {{0, std::to_string(value)}});
}

static void appendDamageModifier(
    Game &game,
    ServicesView &services,
    std::string &breakdown,
    const char *separator,
    int strRef,
    int value) {

    breakdown += separator;
    breakdown += game.getFeedbackText(strRef,
                                      {{0, std::to_string(value)}});
}

static std::string getDamageBreakdown(
    Game &game,
    ServicesView &services,
    const DamageBreakdown &values,
    const DamagePacket &damage) {

    const DamageResolution &resolution = damage.resolution();
    int finalDamage = resolution.finalDamage;
    if (finalDamage <= 0) {
        return {};
    }

    // Each damage slot with an amount is its own component, but the three
    // physical slots make one. Energy and physical damage come first; the rest
    // follow in slot order.
    const auto &slots = values.rawDamageSlots;
    std::string breakdown;
    appendDamageComponent(game, services, breakdown, kStrRefEnergyDamage, slots[12]);
    appendDamageComponent(game, services, breakdown, kStrRefPhysicalDamage,
                          std::max(0, slots[0]) + std::max(0, slots[1]) + std::max(0, slots[2]));
    static constexpr std::pair<int, int> kDamageComponents[] {
        {3, kStrRefUniversalDamage},
        {4, kStrRefAcidDamage},
        {5, kStrRefColdDamage},
        {6, kStrRefLightSideDamage},
        {7, kStrRefElectricalDamage},
        {8, kStrRefFireDamage},
        {9, kStrRefDarkSideDamage},
        {10, kStrRefSonicDamage},
        {11, kStrRefIonDamage},
        {13, kStrRefPoisonDamage},
    };
    for (const auto &[slot, strRef] : kDamageComponents) {
        appendDamageComponent(
            game,
            services,
            breakdown,
            strRef,
            slots[slot]);
    }

    if (values.strengthModifier != 0) {
        appendDamageModifier(
            game,
            services,
            breakdown,
            " ",
            kStrRefStrengthModifier,
            values.strengthModifier);
    }
    if (values.weaponSpecialization != 0) {
        appendDamageModifier(
            game,
            services,
            breakdown,
            " ",
            kStrRefWeaponSpecializationDamage,
            values.weaponSpecialization);
    }
    // TSL gives the damage of effects a component of its own; in KotOR it is
    // one of the other bonuses.
    const bool tsl = game.isTSL();
    const int otherDamageBonus = values.otherSpecialBonus + values.combatFeatDamage +
                                 values.preciseShotDamage + values.formDamage +
                                 values.unarmedFeatDamage209 + values.unarmedFeatDamage212 +
                                 (tsl ? 0 : values.effectDamage);
    if (otherDamageBonus > 0) {
        appendDamageModifier(
            game,
            services,
            breakdown,
            " + ",
            kStrRefOtherDamageBonus,
            otherDamageBonus);
    }
    if (tsl && values.effectDamage != 0) {
        appendDamageModifier(
            game,
            services,
            breakdown,
            " + ",
            kStrRefEffectDamage,
            values.effectDamage);
    }
    if (values.sneakAttack > 0) {
        appendDamageModifier(
            game,
            services,
            breakdown,
            " + ",
            kStrRefSneakAttackDamage,
            values.sneakAttack);
    }

    int improvedToughness = resolution.improvedToughnessBonus;
    if (improvedToughness != 0) {
        appendDamageModifier(
            game,
            services,
            breakdown,
            " - ",
            kStrRefImprovedToughnessDamage,
            improvedToughness);
    }
    int wookieeEndurance = resolution.wookieeEnduranceBonus;
    if (wookieeEndurance != 0) {
        appendDamageModifier(
            game,
            services,
            breakdown,
            " - ",
            kStrRefWookieeEnduranceDamage,
            wookieeEndurance);
    }

    std::string finalText;
    if (values.criticalMultiplier > 0) {
        finalText = game.getFeedbackText(kStrRefCriticalDamageMultiplier,
                                         {{0, std::to_string(values.criticalMultiplier)}});
    }
    finalText += std::to_string(finalDamage);

    return game.getFeedbackText(kStrRefDamageBreakdown,
                                {
                                    {0, finalText},
                                    {1, breakdown},
                                });
}

// Each line of an attack's feedback is added once for each of the attacker
// and the target that shares the leader's faction and is within its range.
static void addCombatFeedbackLine(
    Game &game,
    MessageLog::Style style,
    const std::string &line,
    int broadcasts) {

    for (int broadcast = 0; broadcast < broadcasts; ++broadcast) {
        game.messageLog().add(
            MessageLog::kFeedbackMessageType,
            style,
            line,
            MessageLog::Buffer::Combat);
    }
}

static void addDamageBreakdownFeedback(
    Game &game,
    ServicesView &services,
    const DamageBreakdown &values,
    const DamagePacket &damage,
    int broadcasts) {

    if (damage.empty() || !damage.isResolved()) {
        return;
    }

    std::string breakdown = getDamageBreakdown(
        game,
        services,
        values,
        damage);
    if (breakdown.empty()) {
        return;
    }
    addCombatFeedbackLine(game, MessageLog::Style::Normal, breakdown, broadcasts);
}

static std::string getCriticalThreatFeedback(
    Game &game,
    int roll,
    int threshold,
    bool confirmed,
    int confirmationTotal,
    int defense) {

    return game.getFeedbackText(kStrRefCriticalThreatBreakdown,
                                {
                                    {0, std::to_string(roll)},
                                    {1, std::to_string(threshold)},
                                    {2, game.getFeedbackText(
                                            confirmed
                                                ? kStrRefCriticalThreatConfirmed
                                                : kStrRefCriticalThreatFailed)},
                                    {3, std::to_string(confirmationTotal)},
                                    {4, std::to_string(defense)},
                                });
}

static std::string getDefenseFeedback(
    Game &game,
    ServicesView &services,
    const DefenseBreakdown &defenseValues) {

    std::string defenseBreakdown = game.getFeedbackText(kStrRefDefenseBreakdown,
                                                        {{0, std::to_string(defenseValues.total)}});
    appendDefenseComponent(
        game,
        services,
        defenseBreakdown,
        kStrRefDefenseArmor,
        defenseValues.armor);
    appendDefenseComponent(
        game,
        services,
        defenseBreakdown,
        kStrRefDefenseDexterity,
        defenseValues.dexterity);
    appendDefenseComponent(
        game,
        services,
        defenseBreakdown,
        kStrRefDefenseClass,
        defenseValues.classDefense);
    appendDefenseComponent(
        game,
        services,
        defenseBreakdown,
        kStrRefDefenseNatural,
        defenseValues.natural);
    // The effects line also carries the lightsaber form.
    appendDefenseComponent(
        game,
        services,
        defenseBreakdown,
        kStrRefDefenseEffects,
        defenseValues.dodgeAndDeflection + defenseValues.form);
    appendDefenseComponent(
        game,
        services,
        defenseBreakdown,
        kStrRefDefenseFeat,
        defenseValues.feat);
    appendDefenseComponent(
        game,
        services,
        defenseBreakdown,
        kStrRefDefenseDebilitated,
        defenseValues.debilitationPenalty);
    return defenseBreakdown;
}

// A cutscene attack reports no modifier, so its total is its roll.
int AttackBuffer::getAttackTotal(const Attack &attack) const {
    return attack.roll + (_cutscene ? 0 : attack.attackBonusBreakdown.total());
}

std::string AttackBuffer::getAttackSummaryFeedback(
    Game &game,
    ServicesView &services,
    const Creature &attacker,
    const Object &target,
    const Attack &attack) const {

    const std::string &targetName = target.name();
    const int attackTotal = getAttackTotal(attack);
    bool successful = isAttackSuccessful(attack.result);
    std::string feedback = game.getFeedbackText(kStrRefAttackSummary,
                                                {
                                                    {0, attacker.name()},
                                                    {1, game.getFeedbackText(
                                                            successful ? kStrRefAttackSuccessVerb : kStrRefAttackFailureVerb)},
                                                    {2, targetName},
                                                });
    feedback += ". ";

    // Any attack type names its feat.
    if (attack.history->type != 0) {
        auto feat = services.game.feats.get(static_cast<FeatType>(attack.history->type));
        feedback += game.getFeedbackText(kStrRefAttackFeat,
                                         {{0, feat ? feat->name : std::string()}});
        feedback += ". ";
    }

    feedback += game.getFeedbackText(kStrRefAttackRoll,
                                     {
                                         {0, game.getFeedbackText(
                                                 successful ? kStrRefAttackRollSuccess : kStrRefAttackRollFailure)},
                                         {1, std::to_string(attackTotal)},
                                         {2, std::to_string(attack.defenseBreakdown.total)},
                                         {3, std::to_string(
                                                 (attack.damage.empty() || !attack.damage.isResolved())
                                                     ? 0
                                                     : std::max(0, game.scaleDamageForDifficulty(
                                                                       attack.damage.resolvedDamage(),
                                                                       target)))},
                                     });

    // Each suffix is followed by a space. The sneak-attack flag belongs to
    // the round's record.
    auto appendSuffix = [&](int strRef) {
        feedback += game.getFeedbackText(strRef);
        feedback += " ";
    };
    if (attack.criticalThreat.confirmed) {
        appendSuffix(kStrRefConfirmedCritical);
    }
    if (recordSneakAttack(attack)) {
        appendSuffix(kStrRefSneakAttack);
    }
    if (attack.coupDeGrace) {
        appendSuffix(kStrRefCoupDeGrace);
    }
    if (attack.naturalTwenty) {
        appendSuffix(kStrRefAutomaticHit);
    } else if (attack.naturalOne) {
        appendSuffix(kStrRefAutomaticMiss);
    }
    if (attack.result == AttackResultType::Deflected) {
        appendSuffix(kStrRefAttackDeflected);
    } else if (attack.result == AttackResultType::Parried) {
        appendSuffix(kStrRefAttackParried);
    }
    // A feat effect the hit applied closes the line.
    if (attack.effectCode != 0) {
        const int label = isStunRefused(attack.effectCode, target, attacker)
                              ? kStrRefNotStunned
                              : *getEffectOutcomeLabelStrRef(game.isTSL(), attack.effectCode);
        feedback += game.getFeedbackText(kStrRefAttackEffect,
                                         {{0, targetName}, {1, game.getFeedbackText(label)}});
    }
    return feedback;
}

std::string AttackBuffer::getAttackRollFeedback(Game &game, ServicesView &services, const Creature &attacker,
                                                const Attack &attack) const {
    const AttackBonusBreakdown &bonus = attack.attackBonusBreakdown;
    std::string breakdown = game.getFeedbackText(kStrRefAttackBreakdown,
                                                 {
                                                     {0, game.getFeedbackText(
                                                             attack.source == Source::Main
                                                                 ? kStrRefMainhand
                                                                 : kStrRefOffhand)},
                                                     {1, std::to_string(getAttackTotal(attack))},
                                                 });
    breakdown += game.getFeedbackText(kStrRefAttackRollComponent,
                                      {{0, std::to_string(attack.roll)}});

    if (attack.naturalTwenty) {
        breakdown += " ";
        breakdown += game.getFeedbackText(kStrRefAutomaticHit);
        return breakdown;
    }
    if (attack.naturalOne) {
        breakdown += " ";
        breakdown += game.getFeedbackText(kStrRefAutomaticMiss);
        return breakdown;
    }
    breakdown += game.getFeedbackText(kStrRefBaseAttackBonus,
                                      {{0, std::to_string(bonus.baseAttackBonus)}});

    if (bonus.dualWieldPenalty != 0) {
        breakdown += game.getFeedbackText(kStrRefDualWieldPenalty,
                                          {{0, std::to_string(bonus.dualWieldPenalty)}});
    }
    if (bonus.smallOffhandBonus != 0) {
        breakdown += game.getFeedbackText(kStrRefSmallOffhandBonus,
                                          {{0, std::to_string(bonus.smallOffhandBonus)}});
    }
    if (_feat != FeatType::Invalid && bonus.featBonus != 0) {
        auto feat = services.game.feats.get(_feat);
        breakdown += game.getFeedbackText(kStrRefFeatAttackBonus,
                                          {
                                              {0, feat->name},
                                              {1, std::to_string(bonus.featBonus)},
                                          });
    }
    if (bonus.duelingBonus != 0) {
        auto feat = services.game.feats.get(bonus.duelingFeat);
        breakdown += game.getFeedbackText(kStrRefFeatAttackBonus,
                                          {
                                              {0, feat->name},
                                              {1, std::to_string(bonus.duelingBonus)},
                                          });
    }
    if (bonus.closeProximityRangedBonus != 0) {
        breakdown += game.getFeedbackText(kStrRefCloseProximityRangedBonus,
                                          {{0, std::to_string(bonus.closeProximityRangedBonus)}});
    }
    if (bonus.meleeOnRangedBonus != 0) {
        breakdown += game.getFeedbackText(kStrRefMeleeOnRangedBonus,
                                          {{0, std::to_string(bonus.meleeOnRangedBonus)}});
    }
    // The TSL terms follow, each with this attack's own value; a named term
    // reads "name: value".
    const auto appendNamedTerm = [&](const std::string &name, int value) {
        breakdown += game.getFeedbackText(kStrRefFeatAttackBonus, {{0, name}, {1, std::to_string(value)}});
    };
    const auto spellName = [&](SpellType type) {
        auto spell = services.game.spells.get(type);
        assert(spell && "attack bonus power must exist");
        return spell->name;
    };
    if (bonus.dualStrikeBonus != 0) {
        breakdown += game.getFeedbackText(kStrRefDualStrikeBonus, {{0, std::to_string(bonus.dualStrikeBonus)}});
    }
    if (bonus.targetingBonus != 0) {
        // The Targeting bonus is the rank of the highest Targeting feat.
        auto feat = services.game.feats.get(
            static_cast<FeatType>(static_cast<int>(FeatType::Targeting1) + bonus.targetingBonus - 1));
        assert(feat && "targeting feat must exist");
        appendNamedTerm(feat->name, bonus.targetingBonus);
    }
    if (bonus.crushOppositionPenalty != 0) {
        appendNamedTerm(spellName(bonus.crushOppositionPenalty == kCrushOppositionVIPenalty ? SpellType::CrushOppositionVI
                                                                                            : SpellType::CrushOppositionIII),
                        bonus.crushOppositionPenalty);
    }
    if (bonus.inspireFollowersBonus != 0) {
        appendNamedTerm(spellName(bonus.inspireFollowersBonus == kInspireFollowersVIBonus ? SpellType::InspireFollowersVI
                                                                                          : SpellType::InspireFollowersIII),
                        bonus.inspireFollowersBonus);
    }
    if (bonus.leaderCharismaBonus != 0) {
        breakdown += game.getFeedbackText(kStrRefPcCharismaBonus, {{0, std::to_string(bonus.leaderCharismaBonus)}});
    }
    if (bonus.formBonus != 0) {
        appendNamedTerm(spellName(static_cast<SpellType>(attacker.currentForm())), bonus.formBonus);
    }
    if (bonus.dexterityModifier != 0) {
        breakdown += game.getFeedbackText(kStrRefDexterityModifier,
                                          {{0, std::to_string(bonus.dexterityModifier)}});
    } else if (bonus.strengthModifier != 0) {
        breakdown += game.getFeedbackText(kStrRefStrengthModifier,
                                          {{0, std::to_string(bonus.strengthModifier)}});
    }
    // Weapon Focus includes Superior Weapon Focus.
    const int weaponFocus = bonus.weaponFocusBonus + bonus.superiorWeaponFocusBonus;
    if (weaponFocus != 0) {
        breakdown += game.getFeedbackText(kStrRefWeaponFocusBonus, {{0, std::to_string(weaponFocus)}});
    }
    if (bonus.effectBonus != 0) {
        breakdown += game.getFeedbackText(kStrRefEffectBonus,
                                          {{0, std::to_string(bonus.effectBonus)}});
    }
    return breakdown;
}

void AttackBuffer::addCombatFeedback(
    Game &game,
    ServicesView &services,
    const Creature &attacker,
    const Object &target,
    const Attack &attack) const {

    auto leader = game.party().getLeader();
    if (!leader) {
        return;
    }

    bool broadcastFromAttacker = canReceiveCombatFeedback(*leader, attacker);
    const auto *targetCreature = dyn_cast<Creature>(&target);
    bool broadcastFromTarget = targetCreature &&
                               canReceiveCombatFeedback(*leader, *targetCreature);
    int broadcasts = static_cast<int>(broadcastFromAttacker) +
                     static_cast<int>(broadcastFromTarget);
    if (broadcasts == 0) {
        return;
    }

    addCombatFeedbackLine(game, MessageLog::Style::Combat,
                          getAttackSummaryFeedback(game, services, attacker, target, attack), broadcasts);
    addCombatFeedbackLine(game, MessageLog::Style::Normal,
                          getAttackRollFeedback(game, services, attacker, attack), broadcasts);
    if (attack.criticalThreat.threatened) {
        const auto &threat = attack.criticalThreat;
        addCombatFeedbackLine(game, MessageLog::Style::Normal,
                              getCriticalThreatFeedback(game, attack.roll, threat.threshold, threat.confirmed,
                                                        threat.confirmationRoll + threat.confirmationBonus +
                                                            attack.attackBonusBreakdown.total(),
                                                        attack.defenseBreakdown.total),
                              broadcasts);
    }
    // A target without defense reports none.
    if (attack.defenseBreakdown.total != 0) {
        addCombatFeedbackLine(game, MessageLog::Style::Normal,
                              getDefenseFeedback(game, services, attack.defenseBreakdown), broadcasts);
    }
    addDamageBreakdownFeedback(
        game,
        services,
        attack.damageBreakdown,
        attack.damage,
        broadcasts);
}

// A parried, deflected or shielded shot reports the record's last deflection
// roll: the defender, the roll's total and parts, and the shot's score.
void AttackBuffer::addDeflectionFeedback(
    Game &game,
    ServicesView &services,
    const Creature &attacker,
    const Object &target,
    const Attack &attack) const {

    if (attack.result != AttackResultType::Parried && attack.result != AttackResultType::Deflected &&
        attack.result != AttackResultType::ShieldHit) {
        return;
    }
    auto leader = game.party().getLeader();
    if (!leader) {
        return;
    }
    const auto *targetCreature = dyn_cast<Creature>(&target);
    const int broadcasts = static_cast<int>(canReceiveCombatFeedback(*leader, attacker)) +
                           static_cast<int>(targetCreature && canReceiveCombatFeedback(*leader, *targetCreature));
    if (broadcasts == 0) {
        return;
    }

    const DeflectionBreakdown &record = _recordDeflection;
    // A record without a roll reports nothing.
    if (record.roll == 0) {
        return;
    }

    std::string parts;
    const auto appendPart = [&](int strRef, int value) {
        if (value != 0) {
            parts += game.getFeedbackText(strRef, {{0, std::to_string(value)}});
        }
    };
    const auto appendNamedPart = [&](const std::string &name, int value) {
        parts += game.getFeedbackText(kStrRefFeatAttackBonus, {{0, name}, {1, std::to_string(value)}});
    };
    const auto featName = [&](FeatType type) {
        auto feat = services.game.feats.get(type);
        assert(feat && "deflection feat must exist");
        return feat->name;
    };
    const auto spellName = [&](SpellType type) {
        auto spell = services.game.spells.get(type);
        assert(spell && "deflection power must exist");
        return spell->name;
    };
    appendPart(kStrRefAttackRollComponent, record.roll);
    if (record.jediDefenseBonus != 0) {
        appendNamedPart(featName(record.jediDefenseFeat), record.jediDefenseBonus);
    }
    if (record.deflectFeatBonus != 0) {
        appendNamedPart(featName(FeatType::Deflect), record.deflectFeatBonus);
    }
    if (record.shooterFeatPenalty != 0) {
        appendNamedPart(featName(record.shooterFeat), record.shooterFeatPenalty);
    }
    if (record.redirectionBonus != 0) {
        appendNamedPart(spellName(SpellType::ForceRedirection), record.redirectionBonus);
    }
    if (record.formBonus != 0) {
        appendNamedPart(spellName(static_cast<SpellType>(record.form)), record.formBonus);
    }
    appendPart(kStrRefDeflectionBaseAttackBonus, record.baseAttackBonus);
    appendPart(kStrRefDeflectionEffects, record.effects);

    addCombatFeedbackLine(game, MessageLog::Style::Normal,
                          game.getFeedbackText(kStrRefDeflectionBreakdown,
                                               {
                                                   {0, target.name()},
                                                   {1, std::to_string(record.total)},
                                                   {2, parts},
                                                   {3, std::to_string(record.attackTotal)},
                                               }),
                          broadcasts);
}

AttackResultType AttackBuffer::result() const {
    AttackResultType sorted[] {
        AttackResultType::Invalid,
        AttackResultType::Miss,
        AttackResultType::AttackResisted,
        AttackResultType::AttackFailed,
        AttackResultType::Parried,
        AttackResultType::ShieldHit,
        AttackResultType::Deflected,
        AttackResultType::HitSuccessful,
        AttackResultType::CriticalHit,
        AttackResultType::AutomaticHit,
    };
    ArrayRef<AttackResultType> sortedByScore(sorted);

    unsigned bestIndex = 0;

    for (const Attack &attack : _attacks) {
        for (unsigned i = 0; i < sortedByScore.size(); ++i) {
            if (sortedByScore[i] == attack.result) {
                bestIndex = std::max(bestIndex, i);
            }
        }
    }

    return sortedByScore[bestIndex];
}

AttackSchedule::State AttackSchedule::update(const CombatRound &round, Action &action) {
    if (_state == AttackSchedule::WaitAttack && round.canExecute(action)) {
        _state = AttackSchedule::Attack;
    }
    return _state;
}

void AttackSchedule::startMelee() {
    assert(_state == AttackSchedule::Attack &&
           "physical attack schedule has not started");
    // Hits are released as the round's pause runs; its end releases the rest.
    _melee = true;
}

void AttackSchedule::startRanged() {
    assert(_state == AttackSchedule::Attack &&
           "physical attack schedule has not started");
    // Discharges are released as the round's pause runs.
    _ranged = true;
}

static bool isChoreographedExchange(const Creature &attacker, const Creature &target);

AttackApproachStep approachAttackTarget(Creature &attacker, Object &target, float dt, AttackApproach &approach,
                                        Game &game, const Action &parent, bool mayLeap) {
    if (approach.reached) {
        return AttackApproachStep::Reached;
    }

    auto &area = *game.module()->area();
    auto *targetCreature = dyn_cast<Creature>(&target);
    const bool door = target.type() == ObjectType::Door;
    const bool usedObject = door || target.type() == ObjectType::Placeable;
    const bool choreographed = targetCreature && isChoreographedExchange(attacker, *targetCreature);
    const float maxRange = attacker.maxAttackRange(target, choreographed);
    float desired = attacker.desiredAttackRange(target, choreographed);
    // A door or placeable is attacked at the attacker's use point for it.
    const glm::vec3 &targetPosition = target.position();
    const glm::vec3 targetPoint = usedObject ? attacker.useRange(target).point : targetPosition;

    const glm::vec3 eye {attacker.position() + glm::vec3(0.0f, 0.0f, Object::kEyeHeight + kAttackEyeOffset)};
    const glm::vec3 targetEye {targetPoint + glm::vec3(0.0f, 0.0f, Object::kEyeHeight - kAttackEyeOffset)};
    // A ranged attacker sees through a see-through door.
    const auto rightHand = attacker.getEquippedItem(InventorySlots::rightWeapon);
    const bool sight = area.isEyeLineClear(eye, targetEye, attacker, target, rightHand && rightHand->isRanged());
    if (sight) {
        attacker.clearBlockedAttackSight();
    } else if (dt > 0.0f && attacker.noteBlockedAttackSight() && attacker.actsAsPC()) {
        // The player character gives up a target it cannot see; the line
        // reaches the player only while controlling it. Where no time passes,
        // an attacker backing off has not had the chance to move.
        if (game.party().getLeader().get() == &attacker) {
            game.addFeedbackMessage(kNoAttackSightStrRef);
        }
        attacker.clearBlockedAttackSight();
        attacker.clearCurrentAttackTarget();
        auto enemy = Combat::findNearestEnemy(area, attacker,
                                              attacker.maxAttackRange(attacker, false, true), target);
        if (!enemy) {
            attacker.cancelAllCombatModes();
            return AttackApproachStep::Ended;
        }
        game.combat().takeNewAttackTarget(attacker, enemy);
        approach.holdsGround = true;
        return AttackApproachStep::Approaching;
    }

    const glm::vec2 toTarget {glm::vec2(targetPoint) - glm::vec2(attacker.position())};
    const float distance2 = glm::dot(toTarget, toTarget);
    // Standing nearer than the desired distance, the attacker makes for the
    // point that distance from the target on its own side, or for the wall
    // that cuts the way there, and then wants only to be that far away. In
    // TSL a door is always attacked from beyond its use point, twice the
    // desired distance out from the door, and the attacker makes for that
    // point until it is within the desired distance of it.
    const bool doorStandOff = door && game.isTSL();
    glm::vec3 standOff {targetPoint};
    float standOffDistance2 = 0.0f;
    if (distance2 < desired * desired - kAttackStandOffAllowance || doorStandOff) {
        if (doorStandOff) {
            const glm::vec3 outward {targetPoint - targetPosition};
            const float length = glm::length(outward);
            standOff = targetPoint + (length < 1e-9f ? glm::vec3(0.0f) : outward / length) * (2.0f * desired);
        } else {
            const float length = glm::length(toTarget);
            const glm::vec2 direction {length < 1e-9f ? glm::vec2(0.0f) : toTarget / length};
            standOff = glm::vec3(glm::vec2(targetPosition) - direction * desired, targetPosition.z);
        }
        // A wall or a creature on the way cuts the way short where it stands.
        const auto line = area.testDirectLine(attacker, attacker.position(), standOff);
        if (line.result != Area::DirectLine::Clear) {
            standOff = line.stopPoint;
            desired = glm::distance(targetPosition, standOff);
        }
        if (doorStandOff) {
            const glm::vec2 toStandOff {glm::vec2(standOff) - glm::vec2(attacker.position())};
            standOffDistance2 = glm::dot(toStandOff, toStandOff);
        }
    }

    const float reach = maxRange + (game.isTSL() ? kAttackReachAllowance : 0.0f);
    const bool withinReach = distance2 <= reach * reach;
    // In TSL an attacker that cannot move takes up its attack on a creature
    // where it stands, and swings only at one within reach.
    if (game.isTSL() && targetCreature && attacker.isImmobile()) {
        approach.reached = true;
        approach.withoutSwing = distance2 >= reach * reach || boost::iequals(attacker.tag(), kNonSwingingTurretTag);
        return AttackApproachStep::Reached;
    }

    // A party member may attack from nearer than the desired distance. An
    // attacker short of a door's stand-off point is as good as too near.
    const bool nearer = distance2 < desired * desired - kAttackStandOffAllowance;
    const bool shortOfStandOff = doorStandOff && standOffDistance2 > desired * desired;
    const bool tooClose = nearer || shortOfStandOff;
    // The target must be in the attacker's own area.
    const bool sameArea = target.sharesSpatialArea(attacker);
    if (sameArea && withinReach && (!nearer || attacker.isPartyMember()) && sight && !shortOfStandOff) {
        attacker.setMovementType(Creature::MovementType::None);
        attacker.clearPath();
        approach.reached = true;
        return AttackApproachStep::Reached;
    }

    if (approach.holdsGround) {
        attacker.cancelAllCombatModes();
        return AttackApproachStep::Ended;
    }
    // A target in no area is in transit between areas. Only a creature is
    // followed there, and not by one an encounter spawned; it is sought where
    // it was last seen.
    if (!target.spatialArea() && (!targetCreature || attacker.isEncounterCreature())) {
        attacker.cancelAllCombatModes();
        return AttackApproachStep::Ended;
    }
    if (mayLeap && sight) {
        approach.forceJump = resolveForceJumpAttack(attacker, target);
        if (approach.forceJump != FeatType::Invalid) {
            approach.reached = true;
            return AttackApproachStep::Reached;
        }
    }
    // In TSL a party member set to fight at range or stand its ground, unless
    // controlled, only turns to face a target it is not too near.
    const NPCAIStyle style = attacker.aiStyle();
    if (!tooClose && game.isTSL() && (style == NPCAIStyle::PartyRanged || style == NPCAIStyle::PartyStationary) &&
        game.party().getLeader().get() != &attacker) {
        attacker.setDesiredFacingToward(targetPosition);
        return AttackApproachStep::Approaching;
    }
    // A party member moving to attack from beyond half a metre says so.
    if (attacker.isPartyMember() && distance2 > kMovingToAttackMessageDistance2) {
        game.party().setCombatMessage(attacker, Party::kMovingToAttackCombatMessage);
    }
    if (tooClose) {
        // Backing off is walked; a door's stand-off point is run to from
        // farther than the square root of three metres.
        attacker.navigateTo(standOff, doorStandOff && standOffDistance2 > kDoorStandOffRunDistance2, 0.0f, dt);
        return AttackApproachStep::Approaching;
    }
    // The walk of the attack's range check heads for the target with an
    // offset. In KotOR such a walk to a creature ends within the desired
    // distance of it and three tenths of a metre more; a door's use range is
    // the desired distance beyond the attacker's personal space.
    std::optional<float> pathOffset;
    if (targetCreature) {
        pathOffset = desired - targetCreature->creaturePersonalSpace();
    } else if (door) {
        pathOffset = attacker.desiredAttackRange(target);
    }
    // A ranged attacker closes to its reach, a melee one to the desired
    // distance; one already that near with a clear line turns toward the
    // target. With the line blocked it walks on, closing in all the way, but
    // the walk ends within its use range of the target whatever the line, and
    // the attacker then stands there while the line stays blocked. A door
    // or placeable is closed on to the attacker's use range for it at its use
    // point. A walk to a door ends within three times the attacker's personal
    // space of its use point.
    auto weapon = attacker.getEquippedItem(InventorySlots::rightWeapon);
    const bool ranged = weapon && weapon->isRanged();
    float closeTo = ranged ? maxRange : desired;
    if (door) {
        closeTo = attacker.useRange(target, false, pathOffset).range;
    } else if (usedObject) {
        closeTo = attacker.useRange(target).range;
    }
    if (sight && distance2 <= closeTo * closeTo) {
        attacker.setDesiredFacingToward(targetPosition);
        return AttackApproachStep::Approaching;
    }
    // The attacker first runs the attack's range check, queued in front of
    // the attack in its action group: it moves by the usual range and
    // pathfinding rules until the target is within its use range for it
    // lengthened to its reach, in a clear line. Its flags note whether the
    // attacker holds a ranged weapon.
    if (auto targetObject = game.getObjectById(target.id())) {
        auto move = game.newAction<MoveToObjectAction>(
            std::move(targetObject), /*run=*/true, closeTo, /*force=*/false, /*timeout=*/-1.0f, /*pointPath=*/false,
            /*checkRange=*/maxRange, MoveToObjectAction::ApproachFlags::forAttack(ranged), pathOffset);
        attacker.addActionBefore(parent, std::move(move));
    }
    return AttackApproachStep::Approaching;
}

FeatType resolveForceJumpAttack(Creature &attacker, Object &target) {
    auto *targetCreature = dyn_cast<Creature>(&target);
    if (!targetCreature) {
        return FeatType::Invalid;
    }
    const glm::vec3 offset = attacker.position() - target.position();
    if (glm::dot(offset, offset) < kForceJumpMinimumDistance2) {
        return FeatType::Invalid;
    }
    if (!attacker.hasEffectiveFeat(FeatType::ForceJump)) {
        return FeatType::Invalid;
    }
    const auto right = attacker.getEquippedItem(InventorySlots::rightWeapon);
    const auto left = attacker.getEquippedItem(InventorySlots::leftWeapon);
    if (!(right && right->isLightsaber()) && !(left && left->isLightsaber())) {
        return FeatType::Invalid;
    }
    auto &area = *attacker.game().module()->area();
    // Only the target itself may stand on the straight line to it.
    if (area.testDirectLine(attacker, attacker.position(), target.position(), *targetCreature).result !=
        Area::DirectLine::Clear)
        return FeatType::Invalid;
    attacker.applyEffect(attacker.game().newEffect<ForceJumpEffect>(attacker.game().getObjectById(target.id()), 0),
                         DurationType::Instant);
    if (attacker.hasEffectiveFeat(FeatType::ForceJumpMastery)) {
        return FeatType::ForceJumpMastery;
    }
    if (attacker.hasEffectiveFeat(FeatType::ForceJumpAdvanced)) {
        return FeatType::ForceJumpAdvanced;
    }
    return FeatType::ForceJump;
}

bool isCreatureCombat(
    const Creature &attacker,
    const Object &target) {

    if (attacker.modelType() == Creature::ModelType::Creature) {
        return true;
    }

    const auto *targetCreature = dyn_cast<Creature>(&target);
    return targetCreature &&
           targetCreature->modelType() == Creature::ModelType::Creature;
}

static bool hasAnim(const graphics::Model &model, const std::string &anim) {
    if (model.animations().count(anim)) {
        return true;
    }

    if (std::shared_ptr<graphics::Model> super = model.superModel()) {
        return hasAnim(*super, anim);
    }

    return false;
}

static bool modelHasAnimation(const Creature &creature, const std::string &name) {
    auto model = std::dynamic_pointer_cast<scene::ModelSceneNode>(creature.sceneNode());
    return model && !name.empty() && hasAnim(model->model(), name);
}

static int pickRow(std::initializer_list<int> rows) {
    return *(rows.begin() + randomInt(0, static_cast<int>(rows.size()) - 1));
}

// A choreographed exchange needs a held weapon that is neither ranged, a
// stun baton nor of the unarmed class.
static bool holdsChoreographedWeapon(const Creature &creature) {
    const auto weapon = creature.getEquippedItem(InventorySlots::rightWeapon);
    if (!weapon || weapon->isRanged()) {
        return false;
    }
    const int wield = static_cast<int>(weapon->weaponWield());
    return wield != 1 && wield != 8;
}

static bool isChoreographedExchange(const Creature &attacker, const Creature &target) {
    const bool attackerArmed = static_cast<bool>(attacker.getEquippedItem(InventorySlots::rightWeapon));
    const bool targetArmed = static_cast<bool>(target.getEquippedItem(InventorySlots::rightWeapon));
    if (attackerArmed && targetArmed) {
        return holdsChoreographedWeapon(attacker) && holdsChoreographedWeapon(target);
    }
    return !attackerArmed && !targetArmed &&
           attacker.hasEffectiveFeat(FeatType::ComplexUnarmedAnims) &&
           target.hasEffectiveFeat(FeatType::ComplexUnarmedAnims);
}

bool usesEngagedAttackPlaceholder(const Creature &attacker, const Object &target, bool engaged) {
    if (!engaged) {
        return false;
    }
    if (isCreatureCombat(attacker, target)) {
        return true;
    }
    const auto *targetCreature = dyn_cast<Creature>(&target);
    return targetCreature && isChoreographedExchange(attacker, *targetCreature);
}

// The row of a melee swing for the attack variant \p idx. The random tables
// are drawn on every call.
static int meleeAttackRow(const Creature &attacker, const Object &target, bool engagedPlaceholder,
                          FeatType attackType, int idx, const IAnimations &animations) {
    const bool tsl = attacker.game().isTSL();
    const bool creatureModel = attacker.modelType() == Creature::ModelType::Creature;
    const bool creatureCombat = isCreatureCombat(attacker, target);
    auto wield = attacker.getWieldType();
    if (wield == CreatureWieldType::HandToHandComplex) {
        wield = CreatureWieldType::HandToHand;
    }
    const bool complexUnarmed = tsl && attacker.hasEffectiveFeat(FeatType::ComplexUnarmedAnims);

    if (attackType != FeatType::Invalid && !creatureModel) {
        auto family = [&](int baton, std::initializer_list<int> single, std::initializer_list<int> twin,
                          std::initializer_list<int> dual, std::initializer_list<int> unarmed) {
            switch (wield) {
            case CreatureWieldType::StunBaton:
                return baton;
            case CreatureWieldType::SingleSword:
                return tsl ? pickRow(single) : *single.begin();
            case CreatureWieldType::DoubleBladedSword:
                return tsl ? pickRow(twin) : *twin.begin();
            case CreatureWieldType::DualSwords:
                return tsl ? pickRow(dual) : *dual.begin();
            case CreatureWieldType::HandToHand:
                return tsl ? pickRow(unarmed) : 0;
            default:
                return 0;
            }
        };
        // The rows are those of animations.2da: a stun baton row, then the
        // TSL choices for each wield, of which K1 takes the first.
        switch (attackType) {
        case FeatType::CriticalStrike:
        case FeatType::ImprovedCriticalStrike:
        case FeatType::MasterCriticalStrike:
            return family(87, {113, 392, 393}, {154, 413, 414}, {195, 434, 435}, {494, 495, 496});
        case FeatType::Flurry:
        case FeatType::MasterFlurry:
        case FeatType::ImprovedFlurry:
            return family(88, {114, 394, 395}, {155, 415, 416}, {196, 436, 437}, {497, 498, 499});
        case FeatType::ImprovedPowerAttack:
        case FeatType::PowerAttack:
        case FeatType::MasterPowerAttack:
            return family(87, {115, 396, 397}, {156, 417, 418}, {197, 438, 439}, {500, 501, 502});
        case FeatType::ForceJump:
        case FeatType::ForceJumpAdvanced:
        case FeatType::ForceJumpMastery:
            switch (wield) {
            case CreatureWieldType::SingleSword:
                return 386;
            case CreatureWieldType::DoubleBladedSword:
                return 387;
            case CreatureWieldType::DualSwords:
                return 388;
            default:
                return 0;
            }
        case FeatType::ShieldBreaker:
            return tsl ? 562 : 0;
        default:
            return 0;
        }
    }

    if (creatureModel) {
        if (engagedPlaceholder && modelHasAnimation(attacker, animations.getNameById(282))) {
            return 282 + idx;
        }
        return 276 + idx;
    }
    if (!engagedPlaceholder) {
        switch (wield) {
        case CreatureWieldType::StunBaton:
            return 87 + idx;
        case CreatureWieldType::SingleSword:
            return tsl ? pickRow({122, 123, 410, 411, 412}) : 122 + idx;
        case CreatureWieldType::DoubleBladedSword:
            return tsl ? pickRow({163, 164, 431, 432, 433}) : 163 + idx;
        case CreatureWieldType::DualSwords:
            return tsl ? pickRow({204, 205, 452, 453, 454}) : 204 + idx;
        case CreatureWieldType::HandToHand:
            return complexUnarmed ? pickRow({521, 522, 523, 524, 525}) : 247 + idx;
        default:
            return 0;
        }
    }
    if (creatureCombat) {
        switch (wield) {
        case CreatureWieldType::StunBaton:
            return 87 + idx;
        case CreatureWieldType::SingleSword:
            return 125 + idx;
        case CreatureWieldType::DoubleBladedSword:
            return 166 + idx;
        case CreatureWieldType::DualSwords:
            return 207 + idx;
        case CreatureWieldType::HandToHand:
            return complexUnarmed ? 527 + idx : 247 + idx;
        default:
            return 0;
        }
    }
    switch (wield) {
    case CreatureWieldType::StunBaton:
        return 87 + idx % 2;
    case CreatureWieldType::SingleSword:
        return 94 + idx;
    case CreatureWieldType::DoubleBladedSword:
        return 135 + idx;
    case CreatureWieldType::DualSwords:
        return 176 + idx;
    case CreatureWieldType::HandToHand: {
        if (!complexUnarmed) {
            return 247 + idx % 2;
        }
        const int level = attacker.getSpellLevel(false);
        const int count = level > 9 ? 5 : level > 6 ? 4
                                      : level > 3   ? 3
                                                    : 2;
        return 477 + idx % count;
    }
    default:
        return 0;
    }
}

void releasePhysicalHits(AttackSchedule &schedule, AttackBuffer &attacks, Game &game, ServicesView &services,
                         Creature &attacker, const std::shared_ptr<Object> &target, int swingLeftMilliseconds, bool flush) {
    if (!schedule.releasing()) {
        return;
    }
    if (flush) {
        schedule.finishRelease();
    }
    if (!target) {
        return;
    }
    // A hit comes due by how far the swing has run.
    const auto run = static_cast<uint32_t>(std::max(0, kPhysicalAttackPauseMilliseconds - swingLeftMilliseconds));
    if (schedule.isMelee()) {
        attacks.signalReadyMelee(run, flush, game, services, attacker, *target);
    } else {
        attacks.signalReadyRanged(run, flush, game, services, attacker, *target);
    }
}

std::optional<PhysicalAttackSwing> beginPhysicalAttack(
    Creature &attacker, Object &target,
    const IAnimations &animations, AttackBuffer &attacks, FeatType feat, bool engages, bool swings) {

    // The exchange is engaged, and its partner held, before the round is
    // rolled; then the swing holds its own creature's round for its pause.
    auto &combat = attacker.game().combat();
    const bool inRound = combat.ownsRound(attacker);
    const bool engaged = engages && combat.engagePhysicalTarget(attacker, target, kPhysicalAttackPauseMilliseconds);
    // Starting the partner's round afresh may have ended the attacker's, and
    // the attack with it.
    if (inRound && !combat.ownsRound(attacker)) {
        return std::nullopt;
    }
    combat.pauseForSwing(attacker, kPhysicalAttackPauseMilliseconds);
    PhysicalAttackSwing swing;
    swing.engaged = engaged;
    // An attack taken up without a swing rolls nothing.
    if (!swings) {
        return swing;
    }
    if (!attacks.addPhysicalAttacks(attacker, target, feat)) {
        return std::nullopt;
    }
    // A swing that rolls its attacks shortens its own creature's round by its
    // length; an attack taken up without a swing does not.
    combat.shortenRounds(attacker, kPhysicalAttackPauseMilliseconds);
    // An attack on the player's creature brings a running stealth experience loss forward.
    if (const auto victim = Creature::asCreature(target)) {
        attacker.hastenStealthXPTimer(victim->get());
    }
    // A ranged main-hand weapon makes the swing ranged, whatever the off hand holds.
    const auto main = attacker.getEquippedItem(InventorySlots::rightWeapon);
    swing.ranged = main && main->isRanged();
    // A ranged animation plays even when its row resolves no discharge.
    if (!swing.ranged && attacks.attackCount() == 0) {
        return swing;
    }

    swing.engagedPlaceholder = usesEngagedAttackPlaceholder(attacker, target, engaged);
    const auto attackType = attacks.feat();
    swing.attackType = attackType;
    if (swing.ranged) {
        swing.animations.push_back(animations.getNameById(static_cast<uint32_t>(rangedAttackAnimation(
            static_cast<int>(attackType), attacker.getWieldType(),
            attacker.modelType() == Creature::ModelType::Creature))));
        swing.clip = swing.animations.front();
        return swing;
    }
    // A cutscene attack swings its forced row, times every hit by it and shows it.
    if (attacks.cutscene()) {
        const auto forced = animations.getNameById(static_cast<uint32_t>(attacks.cutscene()->animation));
        swing.animations.assign(attacks.attackCount(), forced);
        swing.clip = forced;
        return swing;
    }
    // Each logical melee attack draws its own variant and row, which only
    // time its hit. The one swing shown takes the variant the last attack
    // drew, its random table drawn again.
    const bool cinematic = swing.engagedPlaceholder && !isCreatureCombat(attacker, target);
    int variant = 0;
    for (size_t index = 0; index < attacks.attackCount(); ++index) {
        variant = attacker.selectMeleeAttackVariant(cinematic) - 1;
        const int row = meleeAttackRow(attacker, target, swing.engagedPlaceholder, attackType, variant, animations);
        swing.animations.push_back(animations.getNameById(static_cast<uint32_t>(row)));
    }
    swing.clip = animations.getNameById(static_cast<uint32_t>(
        meleeAttackRow(attacker, target, swing.engagedPlaceholder, attackType, variant, animations)));
    return swing;
}

std::optional<AttackReaction> resolveAttackReaction(const Creature &target, bool ranged, AttackResultType result,
                                                    bool anyHit, bool engaged, bool targetEngaged,
                                                    bool targetHasRoom, bool forced, bool &committed) {
    committed = false;
    const bool debilitated = target.isUnableToReact();
    std::optional<AttackReaction> reaction;
    if (ranged) {
        bool saber = false;
        if (const auto weapon = target.getEquippedItem(InventorySlots::rightWeapon)) {
            saber = weapon->isLightsaber();
        }
        if (const auto weapon = target.getEquippedItem(InventorySlots::leftWeapon)) {
            saber = saber || weapon->isLightsaber();
        }
        if (!anyHit && !saber && targetEngaged) {
            reaction = AttackReaction::Dodge;
        }
        if (debilitated) {
            return std::nullopt;
        }
        // A reaction without room or engagement stays on the record uncommitted.
        committed = targetHasRoom && engaged;
        return reaction;
    }
    switch (result) {
    case AttackResultType::HitSuccessful:
    case AttackResultType::CriticalHit:
    case AttackResultType::AutomaticHit:
        reaction = AttackReaction::Damage;
        break;
    case AttackResultType::Parried:
    case AttackResultType::Deflected:
    case AttackResultType::ShieldHit:
        reaction = AttackReaction::Parry;
        break;
    case AttackResultType::Miss:
    case AttackResultType::AttackResisted:
    case AttackResultType::AttackFailed:
        reaction = AttackReaction::Dodge;
        break;
    default:
        break;
    }
    // A forced attack skips the room test.
    if (debilitated || !(targetHasRoom || forced) || !engaged) {
        return std::nullopt;
    }
    committed = true;
    return reaction;
}

// The rate that stretches the attacker's swing over the round's animation
// length.
static float swingRate(const Creature &attacker, const std::string &swing) {
    if (auto model = std::dynamic_pointer_cast<scene::ModelSceneNode>(attacker.sceneNode())) {
        if (auto anim = model->model().getAnimation(swing)) {
            return anim->length() * 1000.0f / static_cast<float>(kPhysicalAttackPauseMilliseconds);
        }
    }
    return 0.0f;
}

void showAttackReaction(Creature &attacker, Object &target, const std::string &swing,
                        std::optional<AttackReaction> reaction, bool engagedPlaceholder, bool ranged,
                        const IAnimations &animations) {
    if (!reaction) {
        return;
    }
    auto *targetCreature = dyn_cast<Creature>(&target);
    if (!targetCreature) {
        return;
    }
    // The reaction column follows the target's wield: none for a creature
    // model; the unarmed column becomes the complex one in TSL when the
    // attacker has the complex unarmed animations.
    CreatureWieldType wield = targetCreature->modelType() == Creature::ModelType::Creature
                                  ? CreatureWieldType::None
                                  : targetCreature->getWieldType();
    if (wield == CreatureWieldType::HandToHand || wield == CreatureWieldType::HandToHandComplex) {
        wield = attacker.game().isTSL() && attacker.hasEffectiveFeat(FeatType::ComplexUnarmedAnims)
                    ? CreatureWieldType::HandToHandComplex
                    : CreatureWieldType::HandToHand;
    }
    const auto clip = animations.getReactionAnimation(swing, wield, *reaction);
    if (clip.empty()) {
        return;
    }
    // The reaction lasts the round's animation length at the rate that
    // stretches the attacker's swing over it.
    const float rate = swingRate(attacker, swing);
    // An engaged melee exchange ends the target's current one-shot and takes
    // its layers off first; otherwise the reaction is queued only over a
    // looping animation.
    if (!ranged && engagedPlaceholder) {
        targetCreature->abortFireForgetAnimation(true);
    } else if (!targetCreature->currentClipLoops()) {
        return;
    }
    targetCreature->addFireForgetAnimation(clip, kPhysicalAttackPauseMilliseconds, rate, false);
}

// The ready weapon classes the special attack visuals tell apart.
static constexpr int kSingleBladeWeaponClass = static_cast<int>(CreatureWieldType::SingleSword);
static constexpr int kDoubleBladeWeaponClass = static_cast<int>(CreatureWieldType::DoubleBladedSword);
static constexpr int kTwoBladesWeaponClass = static_cast<int>(CreatureWieldType::DualSwords);
static constexpr int kTwoPistolsWeaponClass = static_cast<int>(CreatureWieldType::DualPistols);

// The visualeffects.2da rows a special attack shows on its weapons: a melee
// feat has one for a single blade or two blades and another for a double
// blade; a ranged feat has one for any weapon.
struct SpecialAttackVisualRows {
    FeatType attackType;
    int blade;
    std::optional<int> doubleBlade;
};

static constexpr SpecialAttackVisualRows kSpecialAttackVisualRows[] {
    {FeatType::ImprovedPowerAttack, 4027, 4012},
    {FeatType::MasterPowerAttack, 4028, 4019},
    {FeatType::ImprovedCriticalStrike, 4025, 4014},
    {FeatType::MasterCriticalStrike, 4026, 4018},
    {FeatType::ImprovedFlurry, 4030, 4021},
    {FeatType::MasterFlurry, 4031, 4017},
    {FeatType::ImprovedPowerBlast, 4013, std::nullopt},
    {FeatType::MasterPowerBlast, 4029, std::nullopt},
    {FeatType::SniperShot, 4038, std::nullopt},
    {FeatType::ImprovedSniperShot, 4015, std::nullopt},
    {FeatType::MasterSniperShot, 4020, std::nullopt},
    {FeatType::ImprovedRapidShot, 4022, std::nullopt},
    {FeatType::MultiShot, 4016, std::nullopt},
};

// The visual effect a special attack shows on its weapons, by the weapon
// class: a melee feat shows nothing with a weapon other than blades; a ranged
// feat shows its visual whatever the weapon. The first ranks of Power Attack,
// Critical Strike, Flurry, Power Blast and Rapid Shot show none, nor does any
// other attack.
static std::optional<int> getSpecialAttackVisual(FeatType attackType, int weaponClass) {
    const auto rows = std::find_if(std::begin(kSpecialAttackVisualRows), std::end(kSpecialAttackVisualRows),
                                   [attackType](const auto &entry) { return entry.attackType == attackType; });
    if (rows == std::end(kSpecialAttackVisualRows)) {
        return std::nullopt;
    }
    if (!rows->doubleBlade) {
        return rows->blade;
    }
    if (weaponClass == kDoubleBladeWeaponClass) {
        return rows->doubleBlade;
    }
    if (weaponClass == kSingleBladeWeaponClass || weaponClass == kTwoBladesWeaponClass) {
        return rows->blade;
    }
    return std::nullopt;
}

SpecialAttackVisuals::~SpecialAttackVisuals() {
    clear();
}

void SpecialAttackVisuals::detach(Attached &attached) {
    if (attached.model && attached.hook) {
        attached.hook->removeChild(*attached.model);
    }
    attached = Attached {};
}

static constexpr std::array<const char *, 2> kSpecialAttackHands {"rhand", "lhand"};
static constexpr std::array<int, 2> kSpecialAttackSlots {InventorySlots::rightWeapon, InventorySlots::leftWeapon};

// The effect's impact model hangs from the weapon's bullet hook for a ranged
// attack and from the weapon's root otherwise. A weapon without its node
// shows nothing.
static std::optional<std::reference_wrapper<scene::ModelNodeSceneNode>> getSpecialAttackHook(
    scene::ModelSceneNode &weapon, bool ranged) {
    auto *hook = ranged ? weapon.getNodeByName("bullethook") : weapon.getNodeByNumber(weapon.model().rootNode()->number());
    if (!hook) {
        return std::nullopt;
    }
    return *hook;
}

void SpecialAttackVisuals::show(Creature &attacker, FeatType attackType, bool ranged) {
    const int weaponClass = attacker.getReadyWeaponClass();
    const auto row = getSpecialAttackVisual(attackType, weaponClass);
    if (!row) {
        return;
    }
    auto body = std::dynamic_pointer_cast<scene::ModelSceneNode>(attacker.sceneNode());
    if (!body) {
        return;
    }
    const auto desc = attacker.services().game.visualEffects.get(static_cast<uint32_t>(*row));
    assert(desc && "special attack visual must exist");
    const auto &impactModel = desc->get().impactModel;
    if (!impactModel) {
        return;
    }
    // Two blades or two pistols show the visual on both weapons.
    const bool bothHands = weaponClass == kTwoBladesWeaponClass || weaponClass == kTwoPistolsWeaponClass;
    for (size_t hand = 0; hand < (bothHands ? kSpecialAttackSlots.size() : 1); ++hand) {
        auto item = attacker.getEquippedItem(kSpecialAttackSlots[hand]);
        auto *weapon = dynamic_cast<scene::ModelSceneNode *>(body->getAttachment(kSpecialAttackHands[hand]));
        if (!item || !weapon) {
            continue;
        }
        auto &attached = _hands[hand];
        detach(attached);
        const auto hook = getSpecialAttackHook(*weapon, ranged);
        if (!hook) {
            continue;
        }
        attached.weapon = item;
        attached.ranged = ranged;
        attached.hook = &hook->get();
        attached.model = body->graph().newModel(impactModel, scene::ModelUsage::Projectile);
        attached.hook->addChild(*attached.model);
        attached.model->playAnimation("impact");
    }
}

void SpecialAttackVisuals::clear() {
    for (auto &attached : _hands) {
        detach(attached);
    }
}

void SpecialAttackVisuals::update() {
    for (auto &attached : _hands) {
        if (attached.model && attached.model->isAnimationFinished()) {
            detach(attached);
        }
    }
}

void SpecialAttackVisuals::detachFromBody() {
    for (auto &attached : _hands) {
        if (attached.model && attached.hook) {
            attached.hook->removeChild(*attached.model);
        }
        attached.hook = nullptr;
    }
}

void SpecialAttackVisuals::reattachToBody(const Creature &attacker, scene::ModelSceneNode &body) {
    for (size_t hand = 0; hand < _hands.size(); ++hand) {
        auto &attached = _hands[hand];
        if (!attached.model) {
            continue;
        }
        auto item = attacker.getEquippedItem(kSpecialAttackSlots[hand]);
        auto *weapon = dynamic_cast<scene::ModelSceneNode *>(body.getAttachment(kSpecialAttackHands[hand]));
        const auto hook = item && item == attached.weapon.lock() && weapon ? getSpecialAttackHook(*weapon, attached.ranged)
                                                                           : std::nullopt;
        if (!hook) {
            detach(attached);
            continue;
        }
        attached.hook = &hook->get();
        attached.hook->addChild(*attached.model);
    }
}

void presentPhysicalAttack(
    Creature &attacker, Object &target,
    const IAnimations &animations, AttackBuffer &attacks,
    const PhysicalAttackSwing &swing) {

    auto *targetCreature = dyn_cast<Creature>(&target);
    auto &combat = attacker.game().combat();
    // A partner engaged by this attack takes part in an engaged exchange.
    // Only a creature reacts. A reaction that takes the target's time
    // shortens the target's round by the swing's length.
    bool committed = false;
    const auto reaction = targetCreature
                              ? attacks.resolveReaction(*targetCreature, swing.engaged,
                                                        swing.engaged || combat.isEngaged(*targetCreature),
                                                        combat.hasReactionRoom(*targetCreature, attacker), attacks.cutscene().has_value(),
                                                        committed)
                              : std::nullopt;
    if (committed) {
        combat.shortenRounds(*targetCreature, kPhysicalAttackPauseMilliseconds);
    }
    if (swing.animations.empty()) {
        return;
    }
    // The round's one swing ends the attacker's one-shot and takes its layers
    // off, then waits in its queue to last the round's animation length,
    // carrying the attack its hit shows.
    attacker.markAnimationChosen();
    attacker.abortFireForgetAnimation(true);
    attacker.addFireForgetAnimation(swing.clip, kPhysicalAttackPauseMilliseconds, swingRate(attacker, swing.clip),
                                    false, AnimationSource(),
                                    SwingAttack {target.id(), attacks.recordResult(), swing.ranged,
                                                 static_cast<PhysicalAttackKind>(attacks.recordWeaponAttackType()), attacks.recordKillingBlow()});
    // A special attack's visual on the weapons starts with the swing.
    attacker.specialAttackVisuals().show(attacker, swing.attackType, swing.ranged);
    // A melee attacker grunts as it swings: the leader always, anyone else
    // one time in five.
    if (!swing.ranged && (attacker.game().party().getLeader().get() == &attacker || randomInt(0, 4) == 0)) {
        attacker.playSound(static_cast<resource::SoundSetEntry>(
            static_cast<int>(resource::SoundSetEntry::AttackGrunt1) + randomInt(0, 2)));
    }
    // An engaged exchange blocks the leader's rest pose drive until its next
    // swing that is not engaged, or until it moves by input.
    attacker.setEngagedExchange(swing.engagedPlaceholder);
    // Its one reaction is paired with the swing.
    showAttackReaction(attacker, target, swing.clip, reaction,
                       swing.engagedPlaceholder, swing.ranged, animations);
}

DamageBreakdown::DamageBreakdown() {
    rawDamageSlots.fill(-1);
}

void DamageBreakdown::addRawDamage(int amount, DamageType type) {
    const int damageFlags = static_cast<int>(type);
    if (damageFlags <= 0) {
        throw std::invalid_argument("Damage breakdown type must be positive");
    }
    const auto slot = getDirectDamageSlot(damageFlags);
    if (slot >= 14) {
        throw std::invalid_argument("Damage breakdown type is out of range");
    }
    int &current = rawDamageSlots[slot];
    int result;
    if (current > 0) {
        result = current + amount;
        if (result <= 0) {
            result = 1;
        }
    } else {
        result = std::max(amount, 0);
    }
    current = result;
}

bool isMeleeWieldType(CreatureWieldType type) {
    switch (type) {
    case CreatureWieldType::SingleSword:
    case CreatureWieldType::DoubleBladedSword:
    case CreatureWieldType::DualSwords:
        return true;
    default:
        return false;
    }
}

bool isAttackSuccessful(AttackResultType result) {
    switch (result) {
    case AttackResultType::HitSuccessful:
    case AttackResultType::CriticalHit:
    case AttackResultType::AutomaticHit:
        return true;
    default:
        return false;
    }
}

} // namespace game

} // namespace reone
