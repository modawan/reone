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

#include <algorithm>
#include <optional>

#include "d20/spell.h"
#include "effect.h"
#include "types.h"

namespace reone {

namespace game {

/**
 * A creature's Force resistance: the strongest increase less the strongest
 * decrease, at least zero.
 */
struct ForceResistanceState {
    int increase {0};
    int decrease {0};

    /** The resistance a Force power is tested against. */
    int value() const { return std::max(0, increase - decrease); }

    void applyIncrease(int amount) { increase = std::max(increase, amount); }
    void applyDecrease(int amount) { decrease = std::max(decrease, amount); }

    /** Takes the strongest of each from the effects left once \p removed goes. */
    template <class Records>
    void rebuildWithout(const Records &records, const EffectInstance &removed) {
        increase = 0;
        decrease = 0;
        for (const auto &record : records) {
            if (record.applicationOrder == removed.applicationOrder) {
                continue;
            }
            if (record.serializedType == SavedEffectTypes::forceResistanceIncrease) {
                applyIncrease(record.integerParameter(0));
            } else if (record.serializedType == SavedEffectTypes::forceResistanceDecrease) {
                applyDecrease(record.integerParameter(0));
            }
        }
    }
};

/**
 * Tests a power of user type \p userType against a creature's Force
 * resistance: 1 when the creature resists, 0 when it does not or, in TSL, the
 * power is a special ability, -1 for any other power that is not a Force power.
 */
template <class Roll>
int resolveForceResistance(int userType, bool tsl, int resistance, int casterLevel, Roll &&roll) {
    if (tsl && userType == kSpellUserTypeSpecialAbility) {
        return 0;
    }
    if (userType != kSpellUserTypeForcePower) {
        return -1;
    }
    if (resistance <= 0) {
        return 0;
    }
    return resistance > casterLevel + roll() ? 1 : 0;
}

/** Whether a creature of class \p type uses the Force. */
inline bool isForceUsingClass(ClassType type, bool tsl) {
    return (type >= ClassType::JediGuardian && type <= ClassType::JediSentinel) ||
           (tsl && type >= ClassType::JediWeaponMaster && type <= ClassType::SithAssassin);
}

/**
 * The saved vitality or Force points of a creature other than the player
 * character, taken back from its base and ability modifier: the saved value
 * plus the ability term or, when the ability term cannot raise the pool above
 * one point per level, the level less the saved damage.
 */
inline int rebuildSavedPool(int saved, int base, int modifier, int level) {
    if (base + modifier * level > level) {
        return saved + modifier * level;
    }
    return saved < base ? level - (base - saved) : level;
}

/**
 * The Force point maximum of a Jedi: its base and \p bonuses, plus the
 * ability modifiers for each level, and at least one point per level.
 */
inline int forcePointMaximum(int base, int level, int wisdomModifier, int charismaModifier, bool tsl, int bonuses) {
    int modifier = wisdomModifier + (tsl ? 0 : charismaModifier);
    return std::max(level, base + level * modifier + bonuses);
}

/** Spends \p amount from \p temporary first, and returns what is left to spend. */
inline int consumeTemporaryResource(int &temporary, int amount) {
    amount = std::max(0, amount);
    if (temporary >= amount) {
        temporary -= amount;
        return 0;
    }
    int remainder = amount - temporary;
    temporary = 0;
    return remainder;
}

/** What the Force point cost of a power is worked out from. */
struct ForcePointCostTerms {
    /** The power's own Force point cost. */
    int base {0};
    /** The forceadjust.2da multiplier for a light or dark power; 1 otherwise. */
    float alignmentMultiplier {1.0f};
    bool tsl {false};
    int charismaModifier {0};
    /** The creature's good-evil value. */
    int alignment {0};
    int roomRating {0};
    CombatForm form {CombatForm::None};
};

/**
 * The alignment multiplier a cost is multiplied by: TSL lowers one above 1
 * by 0.05 per point of Charisma modifier, down to 1.
 */
inline float effectiveAlignmentCostMultiplier(const ForcePointCostTerms &terms) {
    if (terms.tsl && terms.alignmentMultiplier > 1.0f && terms.charismaModifier > 0) {
        return std::max(1.0f, terms.alignmentMultiplier - 0.05f * terms.charismaModifier);
    }
    return terms.alignmentMultiplier;
}

/** Whether a combat form raises Force point costs by a fifth (TSL). */
inline bool raisesForcePointCost(CombatForm form) {
    return form == CombatForm::ForceIIPotency || form == CombatForm::ForceIVMastery;
}

/**
 * The Force point cost of a power before the form raise: multiplied by the
 * alignment multiplier; TSL then adjusts it by the room's Force rating for a
 * light or dark creature and makes it at least 1. A power without a cost
 * costs nothing.
 */
inline int alignedForcePointCost(const ForcePointCostTerms &terms) {
    if (terms.base <= 0) {
        return 0;
    }
    auto cost = static_cast<int>(static_cast<float>(terms.base) * effectiveAlignmentCostMultiplier(terms));
    if (!terms.tsl) {
        return cost;
    }
    int roomAdjustment = terms.roomRating / 20;
    if (terms.alignment >= kLightSideMinGoodEvil) {
        cost -= roomAdjustment;
    } else if (terms.alignment < kNeutralGoodEvil) {
        cost += roomAdjustment;
    }
    return std::max(1, cost);
}

/**
 * The Force point cost of a power after alignment, Charisma and room, raised
 * by a fifth in TSL's Force potency and mastery forms.
 */
inline int adjustedForcePointCost(const ForcePointCostTerms &terms) {
    int cost = alignedForcePointCost(terms);
    if (terms.tsl && cost > 0 && raisesForcePointCost(terms.form)) {
        cost = static_cast<int>(cost * 1.2f);
    }
    return cost;
}

/**
 * The minimum range the power menu gives a power whose range tag names no
 * range, which is what working out its cost leaves behind: in KotOR the
 * alignment multiplier; in TSL, for a power with a cost, the multiplier after
 * the Charisma step, or in the potency and mastery forms the cost before the
 * raise times 1.2. A TSL power without a cost leaves no defined value and is
 * given no minimum.
 */
inline std::optional<float> unrangedPowerMinimumRange(const ForcePointCostTerms &terms) {
    if (!terms.tsl) {
        return terms.alignmentMultiplier;
    }
    if (terms.base <= 0) {
        return std::nullopt;
    }
    if (raisesForcePointCost(terms.form)) {
        return static_cast<float>(alignedForcePointCost(terms)) * 1.2f;
    }
    return effectiveAlignmentCostMultiplier(terms);
}

/** What a Force power costs a creature, in Force points and, under Force Body or Body Fuel, vitality. */
struct ForcePointCharge {
    int spentForce {0};
    int spentHitPoints {0};
};

/**
 * The charge for a power of \p cost. Force Body of level 0 to 2 takes half,
 * two fifths or three tenths of the cost from Force points and as much from
 * vitality, so the higher levels pay less in all. Without it, Force points pay
 * the whole cost.
 */
inline ForcePointCharge forcePointCharge(int cost, int forceBodyLevel) {
    cost = std::max(0, cost);
    if (forceBodyLevel < 0 || forceBodyLevel > 2) {
        return {cost, 0};
    }
    const int share = cost * (50 - 10 * forceBodyLevel) / 100;
    return {share, share};
}

/** The charge for a power of \p cost under Body Fuel, which is paid in vitality alone. */
inline ForcePointCharge bodyFuelCharge(int cost) {
    return {0, std::max(0, cost)};
}

/**
 * Whether a creature with \p force Force points and \p hp vitality can pay
 * \p charge. Paying in vitality must leave at least one point.
 */
inline bool canPayForcePointCharge(const ForcePointCharge &charge, int force, int hp) {
    return force >= charge.spentForce && (charge.spentHitPoints == 0 || hp > charge.spentHitPoints);
}

/** A creature's Force points and vitality, each with its temporary part. */
struct ForcePointPools {
    int force;
    int temporaryForce;
    int hitPoints;
    int temporaryHitPoints;
};

/**
 * Pays \p charge from \p pools, temporary points first, each pool stopping
 * at zero: the payment never fails.
 */
inline void payForcePointCharge(ForcePointPools &pools, const ForcePointCharge &charge) {
    if (int remainder = consumeTemporaryResource(pools.temporaryForce, charge.spentForce); remainder > 0) {
        pools.force = std::max(0, pools.force - remainder);
    }
    if (int remainder = consumeTemporaryResource(pools.temporaryHitPoints, charge.spentHitPoints); remainder > 0) {
        pools.hitPoints = std::max(0, pools.hitPoints - remainder);
    }
}

} // namespace game

} // namespace reone
