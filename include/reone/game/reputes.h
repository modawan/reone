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

#include "types.h"

namespace reone {

namespace resource {

class ITwoDAs;
class Gff;
class TwoDA;

}

namespace game {

class Creature;
class Game;
class Object;

/** The least reputation a faction can have toward another. */
constexpr int kMinReputation = 0;
/** The friendliest reputation a faction can have toward another. */
constexpr int kMaxReputation = 100;
/** The reputation held when nothing says otherwise: a neutral's. */
constexpr int kNeutralReputation = 50;
/** A reputation of at most this is an enemy's. */
constexpr int kHighestEnemyReputation = 10;
/** A reputation of at least this is a friend's; those between are neutral. */
constexpr int kLowestFriendReputation = 90;

/** @return whether the reputation is an enemy's */
constexpr bool isEnemyReputation(int reputation) {
    return reputation <= kHighestEnemyReputation;
}

/** @return whether the reputation is a friend's */
constexpr bool isFriendReputation(int reputation) {
    return reputation >= kLowestFriendReputation;
}

/** @return whether the reputation is neither an enemy's nor a friend's */
constexpr bool isNeutralReputation(int reputation) {
    return !isEnemyReputation(reputation) && !isFriendReputation(reputation);
}

class IReputes {
public:
    struct FactionDefinition {
        std::string name;
        uint32_t parentId {std::numeric_limits<uint32_t>::max()};
        bool global {true};
    };

    struct State {
        std::vector<FactionDefinition> factions;
        std::vector<std::string> labels;
        std::vector<std::vector<int>> values;
    };

    virtual ~IReputes() = default;

    virtual State baseState() const = 0;
    /** A copy of every faction and standing, for a save to hold. */
    virtual State state() const = 0;
    virtual size_t factionCount() const = 0;
    virtual std::optional<State> parse(const resource::Gff &gff) const = 0;
    virtual void replace(State state) = 0;

    /**
     * Reputation is directed: it is the source faction's disposition toward the
     * target faction, and the reverse relationship is independent of it. Only
     * NPC factions are regarded: a relationship with the player faction is
     * read from the player faction's side.
     */
    virtual int getReputation(Faction sourceFaction, Faction targetFaction) const = 0;
    virtual void adjustReputation(Faction sourceFaction, Faction targetFaction, int adjustment) = 0;

    /**
     * Whether the source creature regards the target creature as an enemy
     * (isEnemyReputation), a friend (isFriendReputation) or neutral
     * (isNeutralReputation), by getObjectReputation(source, target): a party
     * member counts as the player faction.
     */
    virtual bool getIsEnemy(const Creature &source, const Creature &target) const = 0;
    virtual bool getIsFriend(const Creature &source, const Creature &target) const = 0;
    virtual bool getIsNeutral(const Creature &source, const Creature &target) const = 0;
};

class Reputes : public IReputes, boost::noncopyable {
public:
    Reputes(resource::ITwoDAs &twoDas) :
        _twoDas(twoDas) {
    }

    /**
     * Read the base factions and standings (repute.2da), which every base and
     * saved state is built on, and take the base state.
     */
    void init();

    State baseState() const override;
    State state() const override;
    size_t factionCount() const override { return _factions.size(); }
    std::optional<State> parse(const resource::Gff &gff) const override;
    void replace(State state) override;

    const std::vector<FactionDefinition> &factions() const { return _factions; }

    int getReputation(Faction sourceFaction, Faction targetFaction) const override;
    void adjustReputation(Faction sourceFaction, Faction targetFaction, int adjustment) override;

    bool getIsEnemy(const Creature &source, const Creature &target) const override;
    bool getIsFriend(const Creature &source, const Creature &target) const override;
    bool getIsNeutral(const Creature &source, const Creature &target) const override;

private:
    resource::ITwoDAs &_twoDas;
    /** The base factions' labels, lower case, in table order. */
    std::vector<std::string> _baseLabels;
    /**
     * The base standings: row r holds faction r's standing toward each
     * faction c. A standing the table does not give is 100.
     */
    std::vector<std::vector<int>> _baseStandings;
    std::vector<FactionDefinition> _factions;
    std::vector<std::string> _factionLabels;
    std::vector<std::vector<int>> _factionValues;

    /** The standings of \p factionCount factions: the base ones, and 100 where there are none. */
    std::vector<std::vector<int>> baseValues(size_t factionCount) const;
};

/**
 * The faction of a creature, door, placeable, trigger or encounter; other
 * objects have none. A companion joins the player's faction when it becomes
 * available to the party.
 */
std::optional<Faction> getObjectFaction(const Object &object);

/**
 * How the receiver regards the other object, from 0 to 100. An area of effect
 * stands for its creator. Objects without a faction are regarded at 50 and an
 * object regards itself at 100. A relationship with the player faction is
 * read from its side, and a party member counts as the player faction.
 */
int getObjectReputation(const Object &receiver, const Object &other, const Game &game);

} // namespace game

} // namespace reone
