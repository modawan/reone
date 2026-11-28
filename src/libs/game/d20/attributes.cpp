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

#include "reone/game/d20/attributes.h"

#include <algorithm>
#include <cassert>

#include "reone/game/d20/class.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/recommended.h"
#include "reone/game/d20/skills.h"
#include "reone/game/d20/spells.h"

namespace reone {

namespace game {

// A creature whose record gives no ability score has a base of 0; the
// effective score is still at least kMinimumAbilityScore.
static constexpr int kDefaultAbilityScore = 0;
static constexpr int kDefaultSkillRank = 0;

void CreatureAttributes::addFeat(FeatType type) {
    if (_feats.insert(type).second) {
        _featOrder.push_back(type);
    }
}

void CreatureAttributes::removeFeat(FeatType type) {
    _feats.erase(type);
    _featOrder.erase(std::remove(_featOrder.begin(), _featOrder.end(), type), _featOrder.end());
    _spentFeatUses.erase(type);
}

int CreatureAttributes::spentFeatUses(FeatType type) const {
    const auto found = _spentFeatUses.find(type);
    return found == _spentFeatUses.end() ? 0 : found->second;
}

void CreatureAttributes::spendFeatUse(FeatType type) {
    ++_spentFeatUses[type];
}

void CreatureAttributes::addSpell(SpellType type) {
    addSpell(type, getEffectiveClass());
}

void CreatureAttributes::addSpell(SpellType type, ClassType owner) {
    auto &known = _classSpells[owner];
    if (std::find(known.begin(), known.end(), type) == known.end()) {
        known.push_back(type);
    }
    _spells.insert(type);
}

void CreatureAttributes::removeSpell(SpellType type) {
    for (auto &[owner, known] : _classSpells) {
        known.erase(std::remove(known.begin(), known.end(), type), known.end());
    }
    _spells.erase(type);
}

const std::vector<SpellType> &CreatureAttributes::spellsForClass(ClassType owner) const {
    static const std::vector<SpellType> empty;
    const auto found = _classSpells.find(owner);
    return found == _classSpells.end() ? empty : found->second;
}

int CreatureAttributes::getAbilityScore(Ability ability) const {
    auto it = _abilityScores.find(ability);
    return it != _abilityScores.end() ? it->second : kDefaultAbilityScore;
}

int CreatureAttributes::getAbilityModifier(Ability ability) const {
    return getAbilityModifierFromScore(getAbilityScore(ability));
}

int CreatureAttributes::getAbilityPointCost(Ability ability) const {
    return getAbilityPointCostFromScore(getAbilityScore(ability));
}

int CreatureAttributes::strength() const {
    return getAbilityScore(Ability::Strength);
}

int CreatureAttributes::dexterity() const {
    return getAbilityScore(Ability::Dexterity);
}

int CreatureAttributes::constitution() const {
    return getAbilityScore(Ability::Constitution);
}

int CreatureAttributes::intelligence() const {
    return getAbilityScore(Ability::Intelligence);
}

int CreatureAttributes::wisdom() const {
    return getAbilityScore(Ability::Wisdom);
}

int CreatureAttributes::charisma() const {
    return getAbilityScore(Ability::Charisma);
}

void CreatureAttributes::setAbilityScore(Ability ability, int score) {
    _abilityScores[ability] = score;
}

void CreatureAttributes::addClassLevels(CreatureClass *clazz, int levels) {
    for (int i = 0; i < static_cast<int>(_classLevels.size()); ++i) {
        if (_classLevels[i].first == clazz) {
            _classLevels[i].second += levels;
            return;
        }
    }
    _classLevels.push_back(std::make_pair(clazz, levels));
}

CreatureAttributes CreatureAttributes::withComingLevel() const {
    assert(!_classLevels.empty());
    CreatureAttributes result(*this);
    result.addClassLevels(_classLevels.back().first, 1);
    return result;
}

ClassType CreatureAttributes::getClassByPosition(int position) const {
    return position > 0 && (position - 1) < static_cast<int>(_classLevels.size()) ? _classLevels[static_cast<size_t>(position) - 1].first->type() : ClassType::Invalid;
}

ClassType CreatureAttributes::getEffectiveClass() const {
    return _classLevels.empty() ? ClassType::Invalid : _classLevels.back().first->type();
}

int CreatureAttributes::getLevelByPosition(int position) const {
    return position > 0 && (position - 1) < static_cast<int>(_classLevels.size()) ? _classLevels[static_cast<size_t>(position) - 1].second : 0;
}

int CreatureAttributes::getClassLevel(ClassType clazz) const {
    auto maybeClassLevel = std::find_if(
        _classLevels.begin(), _classLevels.end(),
        [&clazz](auto &classLevel) { return classLevel.first->type() == clazz; });

    return maybeClassLevel != _classLevels.end() ? maybeClassLevel->second : 0;
}

int CreatureAttributes::getAggregateHitDie() const {
    int result = 0;
    for (auto &pair : _classLevels) {
        result += pair.second * pair.first->hitdie();
    }
    return result;
}

// War Veteran's vitality, which counts once for the level history and for
// every level otherwise.
static constexpr int kWarVeteranHitPoints = 25;

int conditioningSavingThrowBonus(const std::function<bool(FeatType)> &hasFeat) {
    if (hasFeat(FeatType::LightningReflexes)) {
        return 3;
    }
    if (hasFeat(FeatType::IronWill)) {
        return 2;
    }
    return hasFeat(FeatType::GreatFortitude) ? 1 : 0;
}

static int toughnessHitPointsPerLevel(const std::function<bool(FeatType)> &hasVitalityFeat) {
    if (hasVitalityFeat(FeatType::MasterToughness)) {
        return 2;
    }
    return hasVitalityFeat(FeatType::Toughness) ? 1 : 0;
}

int CreatureAttributes::getLevelHistoryMaxHitPoints(const std::function<int(int)> &levelHitDie,
                                                    int constitutionModifier,
                                                    const std::function<bool(FeatType)> &hasVitalityFeat) const {
    const int level = getAggregateLevel();
    const int toughness = toughnessHitPointsPerLevel(hasVitalityFeat);
    int result = 0;
    for (int i = 0; i < level; ++i) {
        result += std::max(1, levelHitDie(i) + constitutionModifier) + toughness;
    }
    return result + (hasVitalityFeat(FeatType::WarVeteran) ? kWarVeteranHitPoints : 0);
}

int CreatureAttributes::getMaxHitPoints(int baseHitPoints, int constitutionModifier,
                                        const std::function<bool(FeatType)> &hasVitalityFeat) const {
    const int level = getAggregateLevel();
    if (level <= 0) {
        return std::max(0, baseHitPoints);
    }

    int featHitPointsPerLevel = toughnessHitPointsPerLevel(hasVitalityFeat);
    const int maximum = std::max(level, baseHitPoints + constitutionModifier * level);

    // War Veteran counts for every level.
    if (hasVitalityFeat(FeatType::WarVeteran)) {
        featHitPointsPerLevel += kWarVeteranHitPoints;
    }
    if (hasVitalityFeat(FeatType::MasterWookieEndurance)) {
        featHitPointsPerLevel += 4;
    } else if (hasVitalityFeat(FeatType::ImprovedWookieEndurance)) {
        featHitPointsPerLevel += 3;
    } else if (hasVitalityFeat(FeatType::WookieEndurance)) {
        featHitPointsPerLevel += 2;
    }
    return maximum + featHitPointsPerLevel * level;
}

int CreatureAttributes::getAggregateLevel() const {
    int result = 0;
    for (auto &pair : _classLevels) {
        result += pair.second;
    }
    return result;
}

int CreatureAttributes::getJediLevel() const {
    int result = 0;
    for (auto &pair : _classLevels) {
        if (pair.first->isJedi()) {
            result += pair.second;
        }
    }
    return result;
}

// A class without levels yet adds no attack or saving throw bonus.
int CreatureAttributes::getAggregateAttackBonus() const {
    int result = 0;
    for (auto &pair : _classLevels) {
        if (pair.second == 0) {
            continue;
        }
        result += pair.first->getAttackBonus(pair.second);
    }
    return result;
}

int CreatureAttributes::getAggregateDefenseBonus(bool tsl) const {
    int result = 0;
    for (auto &pair : _classLevels) {
        if (pair.second == 0 && tsl) {
            continue;
        }
        result += pair.first->getDefenseBonus(pair.second);
    }
    return result;
}

SavingThrows CreatureAttributes::getAggregateSavingThrows() const {
    SavingThrows result;
    result.fortitude = 0;
    result.reflex = 0;
    result.will = 0;
    for (auto &pair : _classLevels) {
        if (pair.second == 0) {
            continue;
        }
        auto classThrows = pair.first->getSavingThrows(pair.second);
        result.fortitude += classThrows.fortitude;
        result.reflex += classThrows.reflex;
        result.will += classThrows.will;
    }
    return result;
}

int CreatureAttributes::getSkillRank(SkillType skill) const {
    auto it = _skillRanks.find(skill);
    return it != _skillRanks.end() ? it->second : kDefaultSkillRank;
}

int CreatureAttributes::computerUse() const {
    return getSkillRank(SkillType::ComputerUse);
}

int CreatureAttributes::demolitions() const {
    return getSkillRank(SkillType::Demolitions);
}

int CreatureAttributes::stealth() const {
    return getSkillRank(SkillType::Stealth);
}

int CreatureAttributes::awareness() const {
    return getSkillRank(SkillType::Awareness);
}

int CreatureAttributes::persuade() const {
    return getSkillRank(SkillType::Persuade);
}

int CreatureAttributes::repair() const {
    return getSkillRank(SkillType::Repair);
}

int CreatureAttributes::security() const {
    return getSkillRank(SkillType::Security);
}

int CreatureAttributes::treatInjury() const {
    return getSkillRank(SkillType::TreatInjury);
}

void CreatureAttributes::setSkillRank(SkillType skill, int rank) {
    _skillRanks[skill] = rank;
}

static std::optional<FeatType> getClassSkillFeat(SkillType skill) {
    switch (skill) {
    case SkillType::ComputerUse:
        return FeatType::ClassSkillComputerUse;
    case SkillType::Demolitions:
        return FeatType::ClassSkillDemolitions;
    case SkillType::Stealth:
        return FeatType::ClassSkillStealth;
    case SkillType::Awareness:
        return FeatType::ClassSkillAwareness;
    case SkillType::Repair:
        return FeatType::ClassSkillRepair;
    case SkillType::Security:
        return FeatType::ClassSkillSecurity;
    case SkillType::TreatInjury:
        return FeatType::ClassSkillTreatInjury;
    default:
        return std::nullopt;
    }
}

bool CreatureAttributes::isClassSkillIn(const CreatureClass &clazz, SkillType skill, const std::set<FeatType> &effectFeats, bool tsl) const {
    return clazz.isClassSkill(skill) || (tsl && hasClassSkillFeat(skill, effectFeats));
}

bool CreatureAttributes::isClassSkill(SkillType skill, const std::set<FeatType> &effectFeats, bool tsl) const {
    return std::any_of(_classLevels.begin(), _classLevels.end(), [&](const auto &pair) {
        return pair.first->hasSkills() && isClassSkillIn(*pair.first, skill, effectFeats, tsl);
    });
}

bool CreatureAttributes::hasClassSkillFeat(SkillType skill, const std::set<FeatType> &effectFeats) const {
    auto feat = getClassSkillFeat(skill);
    return feat && hasFeat(*feat, effectFeats);
}

// The points one rank of a skill costs: none when no class can use it.
static constexpr int kClassSkillCost = 1;
static constexpr int kCrossClassSkillCost = 2;
static constexpr int kUnusableSkillCost = 0;

// A class skill's highest rank is this far above the total level.
static constexpr int kSkillRankLevelBonus = 3;

int CreatureAttributes::maxSkillRank(bool classSkill, int totalLevel) {
    int maxClassSkillRank = totalLevel + kSkillRankLevelBonus;
    return classSkill ? maxClassSkillRank : maxClassSkillRank / 2;
}

int CreatureAttributes::skillRankCost(bool classSkill) {
    return classSkill ? kClassSkillCost : kCrossClassSkillCost;
}

int CreatureAttributes::getSkillPointCost(const Skill &rules, SkillType skill, const std::set<FeatType> &effectFeats, bool tsl) const {
    return canClassesUseSkill(rules, *this) ? skillRankCost(isClassSkill(skill, effectFeats, tsl)) : kUnusableSkillCost;
}

bool CreatureAttributes::canRaiseSkillRank(SkillType skill, bool classSkill, int level, int points) const {
    return points >= skillRankCost(classSkill) && getSkillRank(skill) < maxSkillRank(classSkill, level);
}

bool CreatureAttributes::raiseSkillRank(SkillType skill, bool classSkill, int level, int &points) {
    if (!canRaiseSkillRank(skill, classSkill, level, points)) {
        return false;
    }
    setSkillRank(skill, getSkillRank(skill) + 1);
    points -= skillRankCost(classSkill);
    return true;
}

bool CreatureAttributes::increaseSkillRank(const Skill &rules, SkillType skill, int &points, int totalLevel, const std::set<FeatType> &effectFeats, bool tsl) {
    return canClassesUseSkill(rules, *this) &&
           raiseSkillRank(skill, isClassSkill(skill, effectFeats, tsl), totalLevel, points);
}

std::vector<FeatType> addLevelGrantedFeats(
    CreatureAttributes &attributes,
    const IFeats &feats,
    std::optional<RacialType> race,
    int experience,
    const std::string &tag) {

    // What the level grants depends on the levels it reaches.
    CreatureAttributes levelled(attributes.withComingLevel());
    const auto granted = feats.addGrantedFeats(levelled, race, experience, tag, false);
    for (FeatType feat : levelled.featOrder()) {
        attributes.addFeat(feat);
    }
    return granted;
}

std::vector<SpellType> addLevelGrantedPowers(
    CreatureAttributes &attributes,
    const ISpells &spells,
    const std::function<bool(SpellType, ClassType)> &canLearnPower) {

    // A granted power is known through the newest class, whatever another
    // class knows already.
    CreatureAttributes levelled(attributes.withComingLevel());
    const ClassType newest = attributes.getEffectiveClass();
    const auto granted = spells.addGrantedPowers(levelled);
    for (SpellType power : granted) {
        if (canLearnPower(power, newest)) {
            attributes.addSpell(power, newest);
        }
    }
    return granted;
}

void chooseAutoLevelUp(
    CreatureAttributes &attributes,
    const IFeats &feats,
    const ISpells &spells,
    const ISkills &skills,
    const AutoLevelUpCreature &creature,
    bool tsl) {

    assert(!attributes.classLevels().empty());
    CreatureClass &clazz = *attributes.classLevels().back().first;
    const int newClassLevel = attributes.classLevels().back().second + 1;
    // The new character level, which several rules are measured by.
    const int level = attributes.getAggregateLevel() + 1;

    // The feats are chosen on the creature as it is before the level, with
    // the feats the level grants.
    CreatureAttributes unlevelled(attributes);

    const int intelligenceModifier = attributes.getAbilityModifier(Ability::Intelligence);
    int points = attributes.unspentSkillPoints() + clazz.skillPointsForLevel(intelligenceModifier, level == 1, tsl);
    addAutoLevelUpSkills(skills, attributes, clazz, points, level, creature, creature.effectFeats, tsl);
    attributes.setUnspentSkillPoints(points);

    addLevelGrantedFeats(attributes, feats, std::nullopt, 0, creature.tag);
    for (FeatType feat : attributes.featOrder()) {
        unlevelled.addFeat(feat);
    }

    // The recommended feats fill the level's normal and bonus picks, each
    // feat's minimum level measured by the new character level; a pick no
    // ranked feat can take takes the lowest row that can.
    const std::set<FeatType> noFeatsChosen;
    FeatChoice choice {
        unlevelled,
        clazz,
        clazz.getFeatGain(newClassLevel),
        clazz.getBonusFeatGain(newClassLevel),
        creature.effectFeats,
        noFeatsChosen,
        creature.tag,
        level};
    for (FeatType feat : recommendFeats(feats, choice, choice.normalPicks + choice.bonusPicks, true)) {
        attributes.addFeat(feat);
    }

    // Only a spell-casting class gains powers, those the level grants and
    // those chosen for it; a power the creature cannot learn in the class is
    // not added.
    if (clazz.isSpellCaster()) {
        const auto grantedPowers = addLevelGrantedPowers(attributes, spells, creature.canLearnPower);
        const std::set<SpellType> granted {grantedPowers.begin(), grantedPowers.end()};
        const auto chosen = spells.getAutoLevelUpPowers(
            attributes,
            clazz,
            creature.alignment,
            clazz.getPowerGain(newClassLevel),
            creature.pcRules,
            granted,
            creature.knowsAffordablePower);
        for (SpellType power : chosen) {
            if (creature.canLearnPower(power, clazz.type())) {
                attributes.addSpell(power, clazz.type());
            }
        }
    }

    if (gainsAbilityPoint(level)) {
        const Ability ability = recommendLevelUpAbility(clazz, attributes);
        attributes.setAbilityScore(ability, attributes.getAbilityScore(ability) + 1);
    }
}

} // namespace game

} // namespace reone
