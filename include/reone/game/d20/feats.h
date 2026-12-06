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

#include <array>
#include <functional>
#include <optional>
#include <set>
#include <vector>

#include "reone/resource/types.h"

#include "../types.h"

#include "feat.h"

namespace reone {

namespace resource {

class IStrings;
class ITwoDAs;
class ITextures;

} // namespace resource

namespace game {

class CreatureAttributes;
class CreatureClass;
class IRaces;
class ISkills;

struct FeatDisplayEntry {
    FeatType type {FeatType::Invalid};
    FeatType chainRoot {FeatType::Invalid};
    int tier {0};
    int visualIndex {0};
};

/**
 * A row of the feat chart: a feat without prerequisites, then a feat that
 * follows it with no second prerequisite and one that follows it with a
 * second prerequisite. An empty column holds FeatType::Invalid.
 */
using FeatChartRow = std::array<FeatType, 3>;

/** A character choosing feats, on the feats screen or by recommendation. */
struct FeatChoice {
    /** The character as it is with the level it gains. */
    const CreatureAttributes &attributes;
    /** The class the level is gained in. */
    const CreatureClass &clazz;
    /** The normal feat picks the choice can fill; 0 for none. */
    int normalPicks {0};
    /** The bonus feat picks the choice can fill; 0 for none. */
    int bonusPicks {0};
    /**
     * The feats the character's effects give it: they count as held for
     * prerequisites, though not as held feats it cannot choose again.
     */
    const std::set<FeatType> &effectFeats;
    /** The feats chosen so far. */
    std::reference_wrapper<const std::set<FeatType>> chosen;
    /** The character's tag; in TSL, Bao-Dur and Kreia cannot choose the feats their columns never grant them. */
    std::string tag;
    /**
     * The level a feat's minimum character level is measured against; none
     * for the character's total level.
     */
    std::optional<int> level;

    /** @return the same choice with \p other as the feats chosen so far */
    FeatChoice withChosen(const std::set<FeatType> &other) const {
        FeatChoice result(*this);
        result.chosen = other;
        return result;
    }
};

class IFeats {
public:
    virtual ~IFeats() = default;

    virtual std::shared_ptr<Feat> get(FeatType type) const = 0;

    /**
     * @return the feats, normal and bonus, the coming level of the class
     *         offers to choose; \p attributes are the character's before the level
     */
    virtual int getLevelUpChoiceCount(const CreatureAttributes &attributes, const CreatureClass &clazz) const = 0;

    /**
     * @return the feats the character can choose, in feat order: every feat
     *         it does not hold or has not chosen whose requirements it meets
     *         and that its class lists as a normal or a bonus feat, while the
     *         picks of that kind, less those the chosen feats take, last
     */
    virtual std::vector<FeatType> getChoosableFeats(const FeatChoice &choice) const = 0;

    /**
     * @param effectFeats the feats the character's effects give it
     * @return whether the character holds, through its feats or its
     *         effects, or has chosen, the feats the feat needs: each of its
     *         prerequisites, and one of its alternative prerequisites when it
     *         has any
     */
    virtual bool hasPrerequisites(FeatType type, const CreatureAttributes &attributes, const std::set<FeatType> &effectFeats, const std::set<FeatType> &chosen) const = 0;

    virtual std::vector<FeatDisplayEntry> getLevelUpDisplayEntries(const CreatureAttributes &attributes, const CreatureClass &clazz) const = 0;

    /**
     * The rows of the feat chart, ordered by their first feat.
     *
     * A feat without prerequisites starts a row when the character owns it or
     * it is in the class's table (every list value but 4), and also it is a
     * granted feat the character owns, a normal pick of the class (a bonus
     * pick on the bonus feats screen), or, for one of TSL's companions,
     * marked in that companion's column. Its followers are the feats whose
     * first prerequisite it is that the character owns or that are in the
     * class's table, or, in a row a companion's column starts, all of them. A
     * feat named by string 0 is never shown, nor in TSL are Complex Unarmed
     * Animations and Mine Immunity; TSL's Bao-Dur and Kreia never see the
     * feats their columns mark as never granted.
     * KotOR has none of the companion rules.
     *
     * @param clazz the class the character gains its new level in
     * @param tag the character's tag, for TSL's companion rules
     * @param bonus true on the bonus feats screen
     */
    virtual std::vector<FeatChartRow> getFeatChart(
        const CreatureAttributes &attributes,
        const CreatureClass &clazz,
        const std::string &tag,
        bool bonus) const = 0;

    /**
     * The rows of the abilities screen's feat chart, in the same order: each
     * owned feat without a prerequisite, then the owned feats that follow it,
     * in the second column with no second prerequisite and the third with one.
     * A feat the character's effects give it counts as owned. TSL's chart
     * leaves out the feats no character chooses.
     *
     * @param effectFeats the feats the character's effects give it
     */
    virtual std::vector<FeatChartRow> getOwnedFeatChart(const CreatureAttributes &attributes, const std::set<FeatType> &effectFeats) const = 0;

    /**
     * Adds the feats a character is granted with its newest level, which is
     * in the last of its classes. A character at its first level with no
     * experience is granted the race's first-level feats as well, when a
     * race is given. TSL's companion, Unarmed Specialist and new character
     * rules KotOR does not have.
     *
     * @param race the character's race; none for a level gained by an
     *        automatic level-up, which grants no race feats
     * @param experience the character's experience; it counts only with a race
     * @param tag the character's tag; TSL's companions have feats of their own
     * @param newCharacter true for a character being created, which in TSL
     *        also starts with its class's player-character feats and War Veteran
     * @return the feats the grant lists as granted: every feat it grants,
     *         held before or not, except the class's grants of the feats no
     *         TSL character chooses, and War Veteran when it was held
     */
    virtual std::vector<FeatType> addGrantedFeats(CreatureAttributes &attributes, std::optional<RacialType> race, int experience, const std::string &tag, bool newCharacter) const = 0;
};

class Feats : public IFeats, boost::noncopyable {
public:
    Feats(
        resource::ITextures &textures,
        resource::IStrings &strings,
        resource::ITwoDAs &twoDas,
        IRaces &races,
        ISkills &skills) :
        _textures(textures),
        _strings(strings),
        _twoDas(twoDas),
        _races(races),
        _skills(skills) {
    }

    /**
     * Loads every feat.2da row.
     *
     * @param gameId the title, whose grant and choice rules the feats follow
     */
    void init(resource::GameID gameId);

    std::shared_ptr<Feat> get(FeatType type) const override;
    int getLevelUpChoiceCount(const CreatureAttributes &attributes, const CreatureClass &clazz) const override;
    std::vector<FeatType> getChoosableFeats(const FeatChoice &choice) const override;
    bool hasPrerequisites(FeatType type, const CreatureAttributes &attributes, const std::set<FeatType> &effectFeats, const std::set<FeatType> &chosen) const override;
    std::vector<FeatDisplayEntry> getLevelUpDisplayEntries(const CreatureAttributes &attributes, const CreatureClass &clazz) const override;
    std::vector<FeatChartRow> getFeatChart(
        const CreatureAttributes &attributes,
        const CreatureClass &clazz,
        const std::string &tag,
        bool bonus) const override;
    std::vector<FeatChartRow> getOwnedFeatChart(const CreatureAttributes &attributes, const std::set<FeatType> &effectFeats) const override;
    std::vector<FeatType> addGrantedFeats(CreatureAttributes &attributes, std::optional<RacialType> race, int experience, const std::string &tag, bool newCharacter) const override;

private:
    /**
     * The feats a chart walks, in feat order: without prerequisites, then
     * with one, then with two. A feat named by string 0 is left out, and in
     * TSL so are the feats no character chooses.
     */
    std::vector<FeatType> chartOrder() const;

    std::unordered_map<FeatType, std::shared_ptr<Feat>> _feats;
    /** The feats in feat order. */
    std::vector<FeatType> _featOrder;
    /** Whether the table is TSL's, whose grant and choice rules KotOR does not have. */
    bool _tsl {false};

    // Services

    resource::ITextures &_textures;
    resource::IStrings &_strings;
    resource::ITwoDAs &_twoDas;
    IRaces &_races;
    ISkills &_skills;

    // END Services

    /**
     * @return whether the character can choose the feat: the feat choice rule
     *         of getChoosableFeats for one feat
     */
    bool canChooseFeat(FeatType type, const FeatChoice &choice) const;

    /**
     * @return whether the character meets the feat's requirements: character
     *         level, base attack bonus, base ability scores, prerequisite
     *         feats and the skill it must be able to use
     */
    bool meetsRequirements(const Feat &feat, const FeatChoice &choice) const;
};

} // namespace game

} // namespace reone
