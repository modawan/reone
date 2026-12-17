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
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "reone/game/galaxymapstate.h"
#include "reone/game/runtimeref.h"
#include "reone/game/types.h"
#include "reone/input/event.h"

namespace reone {

namespace resource {
class TwoDA;
}

namespace game {

class Area;
class Creature;
class Game;
class Item;
class Object;

/** Party slots, the leader's included. */
constexpr int kPartyFollowSlots = 3;

enum class XPSource {
    Plot,
    Combat,
    Stealth, /**< an area's pool; its payer shows the status summary */
    Console,
    Skill, /**< disarming and recovering mines */
    Script /**< a script award naming a creature outside the party, a class gained, or in KotOR a quest a script sets */
};

/**
 * An amount of experience worked out in floats, kept within int range; a NaN
 * gives the least int.
 */
int experienceInRange(float xp);

enum class RosterKind {
    Npc,
    Puppet,
};

/** Save-wide identity of a companion record, independent of every ObjectId. */
struct RosterIdentity {
    RosterKind kind {RosterKind::Npc};
    int slot {-1};

    bool operator<(const RosterIdentity &rhs) const {
        return std::tie(kind, slot) < std::tie(rhs.kind, rhs.slot);
    }

    bool operator==(const RosterIdentity &rhs) const {
        return kind == rhs.kind && slot == rhs.slot;
    }

    bool operator!=(const RosterIdentity &rhs) const {
        return !operator==(rhs);
    }
};

/**
 * A party AI style (aiscripts.2da): its name, description and AI state. A
 * blank name or state reads as 0; a style without a description (TSL's table
 * has none) has none (-1).
 */
struct AIScriptRow {
    int nameStrRef {-1};
    int descriptionStrRef {-1};
    int state {-1};
};

class Party {
public:
    // The Pazaak card types a collection counts: KotOR I has eighteen, KotOR
    // II twenty-three.
    static constexpr size_t kK1PazaakCardTypes = 18;
    static constexpr size_t kK2PazaakCardTypes = 23;
    static constexpr size_t kMaxPazaakCardTypes = kK2PazaakCardTypes;
    static constexpr size_t kK1PazaakSideDeckSize = 10;
    using PazaakCardCounts = std::array<int, kMaxPazaakCardTypes>;
    using PazaakSideDeck = std::array<int, kK1PazaakSideDeckSize>;
    static constexpr size_t kK1NpcCount = 9;
    static constexpr size_t kK2NpcCount = 12;
    static constexpr size_t kMaxNpcCount = kK2NpcCount;
    static constexpr size_t kMaxPuppetCount = 3;
    /** The selectability answered for a slot that is not available. */
    static constexpr int kUnavailableSelectability = 255;
    static constexpr size_t kGalaxyPlanetCount = 16;
    /** PT_TUT_WND_SHOWN holds one bit per tutorial window: six bytes in KotOR, 33 in TSL. */
    static constexpr size_t kK1TutorialShownBytes = 6;
    static constexpr size_t kTutorialShownBytes = 33;
    /** The combat-mode line shown while the player drives the leader. */
    static constexpr int kMovingCombatMessage = 42476;
    /** The combat-mode line shown while the leader moves to attack its target. */
    static constexpr int kMovingToAttackCombatMessage = 42477;

    // Forfeit conditions: no Force powers, no items, no item but a shield.
    static constexpr int kForfeitNoForcePowers = 1;
    static constexpr int kForfeitNoItems = 2;
    static constexpr int kForfeitNoItemButShield = 128;
    /** The saved influence of a party NPC whose influence was never set. */
    static constexpr int kInfluenceNeverSet = -1;

    struct PersistedState {
        std::string pcName;
        uint32_t itemComponent {0};
        uint32_t itemChemical {0};
        std::array<uint32_t, 3> swoopUpgrades {};
        uint32_t playedSeconds {0};
        int controlledNpc {-1};
        bool soloMode {false};
        std::vector<int> memberIds;
        int leader {-1};
        std::vector<int> puppetIds;
        std::array<bool, kMaxNpcCount> npcAvailable {};
        /** Each slot's selectability, as a script last set it. */
        std::array<int, kMaxNpcCount> npcSelectable {};
        std::array<int, kMaxNpcCount> influence {};
        std::array<bool, kMaxPuppetCount> puppetAvailable {};
        std::array<int, kMaxPuppetCount> puppetSelectable {};
        int aiState {0};
        int followState {0};
        uint32_t galaxyPointCount {0};
        std::array<bool, kGalaxyPlanetCount> planetAvailable {};
        std::array<bool, kGalaxyPlanetCount> planetSelectable {};
        int selectedPlanet {-1};
        bool mapDisabled {false};
        bool regenerationDisabled {false};
        /** The tutorial windows already shown. */
        std::set<int> tutorialsShown;
        /** The forfeit conditions scripts set, and the last one a party member broke (TSL). */
        int forfeitConditions {0};
        int forfeitViolation {0};
        /** What scripts scale the cost of an item by, by its tag. */
        std::map<std::string, float> itemCostMultipliers;
        /** What the cost of every other item is scaled by, by base item; 1 past the last. */
        std::vector<float> baseItemCostMultipliers;

        PersistedState() {
            npcSelectable.fill(1);
            influence.fill(kInfluenceNeverSet);
            puppetSelectable.fill(1);
        }
    };

    struct Member {
        int npc {0};
        std::shared_ptr<Creature> creature;
        RuntimeObjectRef<Object> lastTarget;
        /** The member's last combat-mode line; none is the idle line. */
        std::optional<int> combatMessage;
        /** When the member joined: later members count higher. */
        uint32_t joinOrder {0};
    };

    Party(Game &game) :
        _game(game) {
        resetFollowSlots();
    }

    /**
     * Read the party's tables: each roster slot's share of experience
     * (npc.2da), the party AI styles (aiscripts.2da) and, in TSL, the
     * companions' base influence (influence.2da).
     */
    void init();

    bool handle(const input::Event &event);

    // Clear the player, party members, available NPCs and set all other fields
    // to their default values.
    void reset();

    // Retire instantiated creature bindings while preserving save-wide logical
    // state. A later runtime reconstruction phase can materialize those
    // bindings again from the committed working state.
    void retireRuntimeSession();

    void clear();
    /**
     * The count-th member after the leader neither dead nor downed, counted
     * round the party, takes the lead, as changing character does: the
     * change-character key (\p count 1), the in-game menus' arrows, and the
     * leader's death. A negative count counts back as many members
     * standing: KotOR's left portrait arrow (-1). The lead goes straight to
     * that member, the party's order kept, in one leader change.
     * @param sound whether the select sound plays when another member leads
     * @return whether another member now leads (changeLeader)
     */
    bool changeToNextLivingMember(int count, bool sound);
    /**
     * The member at party place \p place (1 or 2: the ones the HUD's and the
     * in-game menus' portrait buttons show) takes the lead (changeLeader)
     * when it can: it is there, neither dead nor downed.
     * @param sound whether the select sound plays when it takes the lead
     * @return whether another member now leads (changeLeader)
     */
    bool changeToMember(int place, bool sound);

    bool isEmpty() const;
    bool isSoloMode() const { return _persistedState.soloMode; }

    int getSize() const;
    std::shared_ptr<Creature> getLeader() const;

    /** The combat-mode line shown while no other combat message is being presented. */
    int idleCombatMessage() const;
    /**
     * Post a member's combat-mode line. Each member keeps its last line; only
     * the controlled member's line is presented.
     *
     * @param creature the member the line is about
     * @param strref the line's string reference
     */
    void setCombatMessage(const Creature &creature, int strref);

    std::shared_ptr<Creature> player() const { return _player; }
    std::shared_ptr<Creature> actualPlayer() const { return _actualPlayer ? _actualPlayer : _player; }
    /** The player character's name as saves record it. */
    std::string playerCharacterName() const;
    const std::vector<Member> &members() const { return _members; }
    /** The leader's slot remembers the current target; the pass writes it every frame. */
    void setLeaderLastTarget(RuntimeObjectRef<Object> target) {
        if (!_members.empty()) {
            _members.front().lastTarget = std::move(target);
        }
    }

    const PersistedState &persistedState() const { return _persistedState; }
    /** The party-wide AI style scripts set and read. */
    int aiStyle() const { return _persistedState.aiState; }
    void setAIStyle(int style) { _persistedState.aiState = style; }
    /** Whether the party's map is disabled (TSL). */
    bool isMapDisabled() const { return _persistedState.mapDisabled; }
    /** Disables or enables the party's map (TSL). */
    void setMapDisabled(bool disabled) { _persistedState.mapDisabled = disabled; }
    bool isHealthRegenerationDisabled() const { return _persistedState.regenerationDisabled; }
    void setHealthRegenerationDisabled(bool disabled) { _persistedState.regenerationDisabled = disabled; }
    bool isTutorialShown(int id) const { return _persistedState.tutorialsShown.count(id) != 0; }
    void setTutorialShown(int id) { _persistedState.tutorialsShown.insert(id); }
    int forfeitConditions() const { return _persistedState.forfeitConditions; }
    void setForfeitConditions(int conditions) { _persistedState.forfeitConditions = conditions; }
    int lastForfeitViolation() const { return _persistedState.forfeitViolation; }
    void setLastForfeitViolation(int condition) { _persistedState.forfeitViolation = condition; }
    float itemCostMultiplier(const Item &item) const;
    /** Scales the cost of every item with the tag, in lower case, by the multiplier. */
    void setItemCostMultiplier(const std::string &tag, float multiplier) {
        _persistedState.itemCostMultipliers.insert_or_assign(tag, multiplier);
    }

    /**
     * A companion's base influence by its tag (influence.2da, TSL); none for a
     * tag the table does not name, and always none in KotOR, which has no
     * influence.
     */
    std::optional<int> baseInfluence(const std::string &tag) const;
    /** The npc.2da share of experience of a row, read as a whole percentage; a blank cell, or a row outside the table, is none. */
    int percentXP(int row) const;
    /**
     * The npc.2da share of experience of a row as the cell reads, fractions
     * kept, as kill experience reads its general share; a blank cell, or a
     * row outside the table, is none.
     */
    float percentXPFraction(int row) const;
    /** The party AI styles, in table order. */
    const std::vector<AIScriptRow> &aiScripts() const { return _aiScripts; }

    /** Whether npc names a party NPC slot. */
    static bool isNpcSlot(int npc) { return npc >= 0 && npc < static_cast<int>(kMaxNpcCount); }
    /** A party NPC's influence (TSL); none while never set. */
    std::optional<int> influence(int npc) const {
        const int value = _persistedState.influence.at(static_cast<size_t>(npc));
        return value == kInfluenceNeverSet ? std::nullopt : std::optional<int>(value);
    }
    void setInfluence(int npc, int value) { _persistedState.influence.at(static_cast<size_t>(npc)) = value; }

    /** Roster index of the actor standing in for the PC, or kNpcPlayer. */
    int controlledNpc() const { return _persistedState.controlledNpc; }

    /**
     * Hand control to a creature.
     *
     * Temporary control is a roster NPC taking the player's place: the
     * outgoing actor leaves the party rather than being demoted to a
     * companion. The incoming creature occupies the leading slot exactly
     * once, however it was represented before, and becomes a player
     * character. The character switch takes the outgoing actor out of the
     * world and removes the other companions before handing control over.
     */
    void setControlledMember(int npc, const std::shared_ptr<Creature> &creature);
    void setPersistedState(PersistedState state);
    /** Persisted party-table fields replace all bindings. */
    void loadPersistedState(PersistedState state);

    /**
     * Hand the lead to a member, with no select sound. For kNpcPlayer a
     * downed player character is stood up first, even when it already leads.
     *
     * @param npc roster NPC number, or kNpcPlayer for the player character
     * @return false when an NPC number names no member, true otherwise
     */
    bool setPartyLeader(int npc);
    /**
     * Hand the lead to the first member that is a player character, with no
     * select sound; nothing changes when no member is one. One that already
     * leads a party of more than one takes the party's items again.
     */
    void leadWithPlayerCharacter();
    /**
     * Hand the lead to the member at an index: the members ahead of it move
     * to the back in their order.
     *
     * @param sound whether the new leader makes its select sound
     */
    void setPartyLeaderByIndex(int index, bool sound);
    /**
     * The player hands the lead to the member at \p index in one leader
     * change, as changing character does: the members ahead of it move to
     * the back in their order, and a new leader's drive starts at rest.
     *
     * @param sound whether the new leader makes its select sound
     * @return whether another member now leads, this one or the one a leader's
     *         script handed the lead on to: never for an index outside the
     *         party or an entry naming nothing
     */
    bool changeLeader(int index, bool sound = true);
    /**
     * The player character takes the lead, with no select sound, as a
     * conversation's hand-off gives it: a new leader's drive starts at rest.
     */
    void changeLeaderToPlayerCharacter();
    void setPlayer(const std::shared_ptr<Creature> &player);
    void setActualPlayer(const std::shared_ptr<Creature> &player) { _actualPlayer = player; }
    /** Leaving solo mode ends the party's stealth. */
    void setSoloMode(bool value);
    /** End stealth for the controlled creature and the other members; quiet as Creature::setStealthMode. */
    void endStealth(bool quiet = false);
    /** Members other than the player's own creature. */
    int companionCount() const;
    /** Companions travelling with the party: neither the player character nor a companion standing in for it. */
    bool isCompanion(const Member &member) const;

    // Members

    /**
     * @param npc NPC number or kNpcPlayer for the player character
     */
    bool addMember(int npc, std::shared_ptr<Creature> creature);

    /**
     * Take a companion out of the party.
     *
     * @param npc NPC number of the companion
     * @param handOverLead whether a companion that leads first hands the lead
     *        to the player character, as it does when a script or the party
     *        selection removes it, but not when control changes hands
     * @return whether the companion was a follower and has left
     */
    bool removeMember(int npc, bool handOverLead = false);

    bool isMember(int npc) const;
    bool isMember(const Object &object) const;
    /**
     * Whether the object moves the party between modules: only the player
     * character or the current leader does.
     */
    bool movesBetweenModules(const Object &object) const;
    /**
     * Whether the party may travel between areas and, in TSL, change its
     * members: in KotOR while it keeps together, in TSL while nobody in it
     * is down.
     */
    bool isReadyToTravel() const;
    /** Whether a member of the party takes part in combat directly. */
    bool isInCombat() const;
    /**
     * Let a traveller set off while the party is ready to travel; otherwise
     * the transition-refused script runs on the traveller.
     *
     * @return whether the traveller may set off
     */
    bool admitTraveller(const Object &traveller);
    /**
     * Whether a companion travels with the party as a follower. A follower
     * whose creature was destroyed still does: its place stays, naming
     * nothing. Neither the player character nor a companion standing in for
     * it is a follower.
     */
    bool isFollower(int npc) const;

    /**
     * Whether this exact Creature is retained by Party/session lifetime across
     * a module boundary instead of belonging to the outgoing module graph.
     */
    bool isRetainedRuntimeRepresentation(const Creature &creature) const;

    std::shared_ptr<Creature> getMemberByNPC(int npc) const;
    /** TSL: GetFirstPC starts the walk of the companions in the party that GetNextPC takes. */
    void startPCWalk() {
        _nextPC = 0;
        _pcWalk.clear();
    }
    /**
     * The next companion in the party, in the order they joined, of at most
     * two; none after them. One who leaves the party during the walk keeps its
     * place in it.
     */
    std::shared_ptr<Creature> nextPC();
    /** The companions in the party, the player character and a companion under control left out, in the order they joined. */
    std::vector<int> companionsInJoinOrder() const;
    /** The companions in \p npcs, in the party, joined in that order, before any other member. */
    void setJoinOrder(const std::vector<int> &npcs);
    std::shared_ptr<Creature> getMember(int index) const;
    int getNPCByMemberIndex(int index) const;

    // END Members

    // Roster state and runtime bindings

    /** Whether this title owns the supplied logical roster slot. */
    bool isRosterIdentityValid(const RosterIdentity &identity) const;

    /** Persistent PartyTable availability; independent of runtime binding. */
    bool isRosterAvailable(const RosterIdentity &identity) const;
    bool setRosterAvailable(
        const RosterIdentity &identity,
        bool available,
        bool selectableWhenAdded = true);

    /** Persistent PartyTable selection policy for an available slot. */
    bool isRosterSelectable(const RosterIdentity &identity) const;
    /** The selectability last set for an available slot, as it was given; 255 for a slot not available. */
    int rosterSelectability(const RosterIdentity &identity) const;
    bool setRosterSelectable(
        const RosterIdentity &identity,
        int selectability);

    /**
     * Make a slot available with a detached persistent record of a live
     * creature. A slot already available keeps its record, and false is
     * returned. This does not implicitly bind the supplied module object.
     */
    bool addAvailableRosterRecord(
        const RosterIdentity &identity,
        const std::shared_ptr<Creature> &creature);

    /** As above, with the record copied from an authored UTC. */
    bool addAvailableRosterRecord(
        const RosterIdentity &identity,
        const std::string &blueprint);

    /**
     * A new persistent record replaced the slot's character: drop the runtime
     * creature still bound to the slot (unless it is in the party or is the
     * player), so the next spawn materializes the new record. The dropped
     * creature is destroyed unless it stands in the current area.
     */
    void retireStaleRosterBinding(
        const RosterIdentity &identity,
        const Creature *keep = nullptr);

    bool addAvailableMember(int npc, const std::string &blueprint);
    /**
     * Runtime-construction helper: make a slot available and bind this exact
     * representation. Script AddAvailableNPCByObject deliberately uses
     * addAvailableRosterRecord instead and does not bind its source object.
     */
    bool addAvailableMember(int npc, std::shared_ptr<Creature> creature);
    bool removeAvailableMember(int npc);

    bool isMemberAvailable(int npc) const;
    /** Whether the party's items hold one the player has not yet seen. */
    bool hasNewItems() const;
    std::shared_ptr<Creature> getAvailableMember(int npc) const;
    /**
     * The party is now in module \p name, or in none when it is empty: KotOR's
     * in-game menus browse the roster in three modules and TSL's equipment
     * screen pages through it in one.
     */
    void enterModule(const std::string &name);
    /** Whether KotOR's in-game menus browse the roster in the current module. */
    bool isRosterBrowsed() const { return _rosterBrowsed; }
    /** Whether TSL's equipment screen pages through the roster in the current module. */
    bool isRosterPaged() const { return _rosterPaged; }
    std::shared_ptr<Creature> getAvailableMember(
        int npc, bool loadIfMissing);

    // END Available members

    // Available puppets

    /** K2 counterpart of the runtime-construction helper above. */
    bool addAvailablePuppet(int puppet, std::shared_ptr<Creature> creature);
    std::shared_ptr<Creature> getAvailablePuppet(int puppet) const;
    std::shared_ptr<Creature> getAvailablePuppet(
        int puppet, bool loadIfMissing);

    /**
     * Publish one materialized creature as the sole runtime binding for a
     * logical roster slot. Existing active-member views of that slot follow
     * the binding; another logical slot may never bind the same creature.
     */
    bool bindRosterCreature(
        const RosterIdentity &identity,
        const std::shared_ptr<Creature> &creature);
    /**
     * The creature standing in the area for TSL companion slot npc, found by the
     * companion's tag, becomes that slot's creature. Returns it; null when no
     * creature with the companion's tag stands in the area.
     */
    std::shared_ptr<Creature> bindPlacedCompanion(int npc, const Area &area);
    bool clearRosterCreature(
        const RosterIdentity &identity,
        const Creature *expected = nullptr);
    bool clearRosterCreature(const Creature &creature);
    /**
     * The creature's member entries keep their places but name nothing, as
     * when the creature is taken out of the world while still in the party.
     * An entry naming nothing in the leading place leaves no one leading.
     */
    void vacateMemberEntries(const Creature &creature);
    /** The creature's member entries leave the party, the places behind them moving up. */
    void removeMemberEntries(const Creature &creature);
    /**
     * The roster slot naming the creature forgets it; the party's follower and
     * puppet lists stay as they are. A companion under control that is
     * forgotten leaves no one under control.
     */
    bool releaseRosterSlot(const Creature &creature);
    /**
     * Forming the party anew brings each follower whose place names nothing
     * back from its roster record, in that place.
     */
    void respawnVacantFollowers();
    /** Rebuilding the party drops the entries that name nothing. */
    void removeVacantMembers();
    /**
     * The creature under control is read as a party member's as the party
     * enters a module from another module: it holds no counts of its own.
     */
    void readPlayerAsMember();
    /**
     * Forms the party again in a module it is carried into from another: the
     * player, when someone is under control, is read as a party member's,
     * every other member but the player character hands the party its own
     * credits, components, chemicals and carried items again.
     */
    void formAgainOnModuleLoad();
    /**
     * At every module load the creature under control takes the party's
     * items: first what it wears, then everything in the shared inventory,
     * which it comes to possess. Each item becomes dropable and pickpocketable
     * when that creature is a player character, and is announced acquired by
     * it to the module, with nothing told; each worn item then tells the
     * module it was put on.
     */
    void takeItemsOnModuleLoad();
    /**
     * The leader takes every item in the shared inventory, as whenever the
     * lead or control passes to a creature: an item it does not possess yet
     * passes to it with nothing announced or told.
     */
    void passItemsToLeader();
    /**
     * A companion already in the world, and not travelling with the party,
     * takes control: it hands the party its own credits, components,
     * chemicals and carried items again.
     */
    void takeControlFromWorld(Creature &creature) { transferInventory(creature); }
    /**
     * A character switch hands control to a creature (setControlledMember);
     * a companion already in the world that isn't travelling with the party
     * then hands the party what it carries (takeControlFromWorld). The party's items
     * pass to the creature now in control, with nothing told, unless it
     * possessed them already, and each is announced kept by it once; the
     * leader then takes them (passItemsToLeader).
     *
     * @param previous the creature in control before, none when there was none
     * @param fromWorld whether the creature is a companion already in the
     *                  world that isn't travelling with the party
     */
    void switchControlTo(
        int npc,
        const std::shared_ptr<Creature> &creature,
        const std::shared_ptr<Creature> &previous,
        bool fromWorld);
    std::shared_ptr<Creature> rosterCreature(
        const RosterIdentity &identity) const;
    std::shared_ptr<Creature> rosterCreature(
        const RosterIdentity &identity,
        bool loadIfMissing);
    std::optional<RosterIdentity> rosterIdentity(
        const Creature &creature) const;

    /** K2 active-puppet and assignment operations. */
    bool addPuppet(int puppet, const std::shared_ptr<Creature> &creature);
    bool removePuppet(int puppet);
    bool isPuppet(int puppet) const;
    bool assignPuppet(int puppet, int npc);
    std::optional<int> assignedNpcForPuppet(int puppet) const;
    std::shared_ptr<Creature> puppetOwner(int puppet) const;
    /** The owner of the puppet the creature is bound to, or none. */
    std::shared_ptr<Creature> puppetOwner(const Creature &puppet) const;

    /** Complete live object graph retained by the session across Areas. */
    std::vector<std::shared_ptr<Object>> runtimeObjects() const;

    // END Available puppets

    // Default party

    void defaultMembers(std::string &member1, std::string &member2, std::string &member3) const;

    // END Default party

    // Held counts
    //
    // Credits, components and chemicals are held by the party for its
    // members, and by any other creature itself.

    int gold() const { return _gold; }
    /** The party's credits rise by amount, up to kMaxHeldCount. */
    void giveGold(int amount);
    /** The party's credits fall by amount, down to none. */
    void takeGold(int amount);

    /** A creature's count: the party's for a party member, its own otherwise. */
    int creatureCount(const Creature &creature, HeldCount count) const;
    /**
     * A creature's count rises by amount, up to kMaxHeldCount. The creature
     * the player controls is told the change. Returns the change.
     */
    int addCreatureCount(Creature &creature, HeldCount count, int amount);
    /** Sets a creature's count, up to kMaxHeldCount. */
    void setCreatureCount(Creature &creature, HeldCount count, int value);
    /**
     * A creature's credits fall by amount, down to none. The creature the
     * player controls is told the change. Returns the change.
     */
    int removeCreatureGold(Creature &creature, int amount);

    // END Held counts

    /** Whether what a creature carries is the party's: a party member's or a player character's. */
    bool holdsPartyItems(const Creature &creature) const;
    /**
     * Credits, chemicals (TSL) and components (TSL) a creature acquires are
     * counted, not kept. So are pazaak cards that come to the party
     * (\p partyHeld); any other creature keeps them.
     */
    bool isCountedItem(const Item &item, bool partyHeld) const;
    /**
     * A creature acquires a counted item: credits, chemicals and components
     * become its counts, a party member's gained through the leader, who is
     * told the change; pazaak cards join the party's collection. The caller
     * discards the item.
     */
    void acquireCountedItem(Creature &acquirer, const Item &item);
    /**
     * The player, read as a party member's, carries a counted item: credits,
     * chemicals and components become the party's, up to kMaxHeldCount, and
     * the player is told each change; pazaak cards join the party's
     * collection. The caller discards the item.
     */
    void acquireCountedItemAsPlayer(Creature &player, const Item &item);
    /**
     * Whether an item \p receiver receives is counted rather than kept: a
     * creature counts what isCountedItem names, and the creature possessing a
     * container item counts the credits put into it, and for the party the
     * pazaak cards too.
     */
    bool countsReceivedItem(const Object &receiver, const Item &item) const;
    /**
     * The creature that counts an item \p receiver receives acquires it, as
     * acquireCountedItem does, except that credits put into a carried
     * container become the carrier's own credits, told as its own gain is.
     * The caller discards the item.
     */
    void acquireReceivedItem(Object &receiver, const Item &item);

    // The party's Pazaak collection, a count of each card type, and its side
    // deck, which names card types.
    bool hasValidPazaakData() const { return _pazaakDataValid; }
    const PazaakCardCounts &pazaakCardCounts() const { return _pazaakCardCounts; }
    /// Number of card types the collection counts.
    size_t pazaakCardTypes() const { return _pazaakCardTypes; }
    const PazaakSideDeck &pazaakSideDeck() const { return _pazaakSideDeck; }
    void setPazaakData(
        PazaakCardCounts counts,
        PazaakSideDeck sideDeck,
        size_t cardTypes = kK1PazaakCardTypes);
    void setPazaakSideDeck(PazaakSideDeck sideDeck);
    /** Takes up to count cards of one kind from the collection. */
    void removePazaakCards(int card, int count);
    /** Adds count cards of one kind to the collection. */
    void addPazaakCards(int card, int count);
    /** Establish title-correct durable Party defaults for a fresh new game. */
    void initializeNewGameState();

    // Experience
    //
    // The party pool records every award as paid. Each award pays the
    // companions travelling with the party and the creature under the player's
    // control their own share (npc.2da PercentXP); roster companions who were
    // away catch up with the pool when they are brought into the world.

    int xp() const { return _xp; }

    /**
     * Record an award, with the TSL companion bonus, in the pool and pay it to
     * the travelling companions and the creature under the player's control;
     * feedback and the Status Summary follow the award source. A companion
     * paid then levels up by itself as levelUpByItself rules.
     *
     * @return the award with the bonus; 0 when nothing is awarded
     */
    int awardXP(int amount, XPSource source);
    /** The TSL mentor's bonus on an award. */
    int companionXPBonus(int amount) const;
    /** Set the pool; current members take it as their experience. */
    void setXP(int xp);
    /**
     * A roster companion brought into the world, or in TSL joining the party,
     * is paid up to its joining experience plus its share of the pool. When it
     * is paid, it then levels up by itself as levelUpByItself rules.
     */
    void catchUpExperience(int npc, Creature &creature);
    /**
     * The Auto Level Up NPCs rule: while the option is on, a creature that is
     * not player-created and can level up gains every level it can by itself,
     * its new level floating over it (Creature::autoLevelUp).
     *
     * It is applied at the events that can let a companion level up: to each
     * follower an award pays, to a companion caught up as it is brought into
     * the world, to a TSL companion gaining a class by script, and to every
     * companion when the option is turned on (levelUpCompanionsByThemselves).
     * It also holds for the followers while play shows the main interface
     * (levelUpFollowersByThemselves), as for one knocked out when it was paid.
     */
    void levelUpByItself(Creature &creature);
    /**
     * The player character's new level or alignment moves every companion with
     * a creature through its influence (Creature::recomputeInfluenceAlignment).
     */
    void recomputeCompanionInfluence();
    /** TSL: so does a change in the player character's lasting Charisma modifier. */
    void updateCompanionInfluence();
    /** Every companion travelling with the party levels up by itself (levelUpByItself). */
    void levelUpCompanionsByThemselves();
    /**
     * Every party member standing that is neither under the player's control
     * nor the player character levels up by itself (levelUpByItself).
     */
    void levelUpFollowersByThemselves();

    // END Experience

    /**
     * In TSL a roster companion brought into the world for the party joins
     * the player character's faction.
     */
    void spawnIntoPlayerFaction(Creature &creature) const;

    // Galaxy map
    //
    // Planet availability, selectability and the current travel destination
    // are party-wide runtime state, carried in PARTYTABLE.

    GalaxyMapState &galaxyMap() { return _galaxyMap; }
    const GalaxyMapState &galaxyMap() const { return _galaxyMap; }

    // END Galaxy map

    static constexpr int kDefaultReturnStrRef = 32179;
    static constexpr int kDefaultReturnQueryStrRef = 42120;

    // The map's return button, as a script last set it. Not saved.

    /** Whether the map offers the return. */
    bool isReturnOffered() const { return _returnOffered; }
    /** The button's caption. */
    int returnStrRef() const { return _returnStrRef; }
    /** The question the return asks first. */
    int returnQueryStrRef() const { return _returnQueryStrRef; }
    void setReturn(bool offered, int strRef, int queryStrRef) {
        _returnOffered = offered;
        _returnStrRef = strRef;
        _returnQueryStrRef = queryStrRef;
    }

    // Inventory
    //
    // The party's carried items are held by the player character's creature
    // (actualPlayer).

    // The object that receives an item given to \p receiver: the party's items
    // when the receiver is a creature that draws on them
    // (Creature::itemRepositoryOwner), otherwise the receiver itself.
    std::shared_ptr<Object> sharedInventoryReceiver(const std::shared_ptr<Object> &receiver) const;
    /**
     * An item the party's items receive from anything outside the party, or
     * from nothing, is new to the party until the player looks at it in the
     * inventory. \p receiver is where the item goes, \p source where it came
     * from.
     */
    void noteItemReceived(Item &item, const Object &receiver, const Object *source) const;

    // END Inventory

    // Follow path

    /**
     * The leader's walked trail: the last hundred points it moved through
     * with its facing, a point dropped when it moved under half a metre in a
     * clear line, and the last clear point added when the way from the
     * previous one is blocked. Once a follower falls seven metres behind, the
     * trail from the nearest follower on is pulled straight where it can be
     * walked and laid out again a metre apart. Each follower keeps a follow
     * point a follow range back along the trail from the leader, the first
     * follower a metre nearer and the second a metre further, never behind its
     * previous one.
     */
    void recordLeaderStep(const Area &area, const glm::vec3 &position, float facing);
    /**
     * Start the trail over at a point: every follow point becomes that point
     * and members standing where they do not fit move to the nearest spot
     * that does. Seeding first lays the followers' spots behind it.
     */
    void resetFollowPath(Area &area, const glm::vec3 &position, float facing, bool seed);
    /**
     * While no conversation is under way, once the furthest follower falls
     * seven metres behind, the follow points are recomputed; when the nearest
     * follower faces against the leader's way, the formation also swaps sides.
     * The follow anchor follows the leader every update, conversation or not,
     * as updateFollowAnchor() says.
     */
    void updateFollowPath();
    /**
     * The party's follower scripts over \p dt seconds of world time. A
     * follower at least the PartyEscape range from the leader runs
     * k_hen_retreat once that range's seconds have passed since a follower
     * last did; one that leaves 5 m of the leader runs k_hen_exit5m, and one
     * that comes within it k_hen_enter5m.
     */
    void runFollowerScripts(float dt);
    /**
     * The way a following member faces: where it last moved, or the leader
     * it turned to. Its model turns to it, and the party turning back is
     * noticed from it.
     */
    void noteFollowerFacing(const Creature &follower, const glm::vec3 &forward);
    const glm::vec3 &followerFacing(int slot) const { return _followSlots[slot].lastFacing; }
    const glm::vec3 &followPoint(int slot) const { return _followSlots[slot].point; }
    /** Where a slot stands relative to the leader, in the leader's frame with forward along +Y. */
    const glm::vec3 &formationOffset(int slot) const { return _followSlots[slot].formationOffset; }
    /**
     * Where a follower stands at its follow point: its formation offset turned
     * to the facing of the trail step the point lies on.
     */
    glm::vec3 formationSpot(int slot) const;
    /** How far behind the leader the followers keep, by the party's follow state. */
    float followRange() const;
    /**
     * Where an ordered follow sends \p member: its formation offset, a
     * formation spacing further back, to be taken from the follow anchor. None
     * for a creature outside the party.
     */
    std::optional<glm::vec2> forceFollowOffset(const Creature &member) const;
    /** The point \p offset gives from the follow anchor, turned to the anchor's facing. */
    glm::vec3 followAnchorPoint(const glm::vec2 &offset) const;
    /** The offset from the follow anchor that gives \p point (see followAnchorPoint). */
    glm::vec2 followAnchorOffset(const glm::vec3 &point) const;

    // END Follow path

private:
    /** The leader's trail keeps this many steps. */
    static constexpr int kFollowSteps = 100;

    /** How a straight walk along the leader's trail goes. */
    enum class TrailLine {
        Clear,
        /** Something stands in the way. */
        Blocked,
        /** The walk runs out of the rooms before anything stands in its way. */
        LeavesRooms
    };

    /** A point of the leader's trail and the way the leader faced there. */
    struct FollowStep {
        glm::vec3 position {0.0f};
        float facing {0.0f};
    };

    /** A party slot's place in the formation. */
    struct FollowSlot {
        glm::vec3 point {0.0f};
        /** The trail step the point lies on. */
        int index {0};
        glm::vec3 formationOffset {0.0f};
        glm::vec3 lastFacing {0.0f, 1.0f, 0.0f};
    };

    Game &_game;

    // Tables

    /** The npc.2da share of each row, read as a whole number; 0 where the cell is blank. */
    std::vector<int> _percentXP;
    /** The npc.2da share of each row, read with its fraction; 0 where the cell is blank. */
    std::vector<float> _percentXPFraction;
    std::vector<AIScriptRow> _aiScripts;
    /** Each companion's base influence by its lower-case tag (TSL). */
    std::map<std::string, int> _baseInfluence;

    // END Tables

    std::shared_ptr<Creature> _player;
    std::shared_ptr<Creature> _actualPlayer;
    std::map<int, std::shared_ptr<Creature>> _npcBindings;
    /** How far GetNextPC has walked the companions in the party. */
    int _nextPC {0};
    /** The companions of the walk under way, those who left the party since included. */
    std::vector<int> _pcWalk;
    /** The join order the next member to join takes. */
    uint32_t _nextJoinOrder {0};
    std::vector<Member> _members;
    /** Whether the current module browses the roster (KotOR) or pages through it (TSL); see enterModule. */
    bool _rosterBrowsed {false};
    bool _rosterPaged {false};
    int _gold {0};
    int _xp {0};
    GalaxyMapState _galaxyMap;
    bool _returnOffered {true};
    int _returnStrRef {kDefaultReturnStrRef};
    int _returnQueryStrRef {kDefaultReturnQueryStrRef};
    bool _pazaakDataValid {false};
    size_t _pazaakCardTypes {kK1PazaakCardTypes};
    PazaakCardCounts _pazaakCardCounts {};
    PazaakSideDeck _pazaakSideDeck {};
    PersistedState _persistedState;
    std::map<int, std::shared_ptr<Creature>> _puppetBindings;

    // Follow path

    /** The trail, a ring of steps: the next step is written at the head. */
    std::array<FollowStep, kFollowSteps> _followSteps {};
    int _followHead {0};
    int _followCount {0};
    /** The last point the leader reached in a clear line from the trail. */
    glm::vec3 _lastClearStep {0.0f};
    std::array<FollowSlot, kPartyFollowSlots> _followSlots {};
    /** The point ordered follows of party members are taken from, and its facing. */
    glm::vec3 _followAnchor {0.0f};
    float _followAnchorFacing {0.0f};
    /** Seconds of world time since a follower last ran k_hen_retreat, up to the retreat interval. */
    float _retreatScriptTimer {0.0f};
    /** The player character's Charisma modifier the companions' alignments were last worked out with. */
    std::optional<int> _influenceCharisma;

    // END Follow path

    bool handleGamepadButtonDown(const input::GamepadButtonEvent &event);
    bool handleGamepadButtonUp(const input::GamepadButtonEvent &event);
    bool handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event);
    bool handleKeyDown(const input::KeyEvent &event);

    /**
     * The roster slot forgets its creature, when it binds the expected one or
     * no creature is expected. Returns the creature released.
     */
    std::shared_ptr<Creature> releaseRosterSlot(
        const RosterIdentity &identity,
        std::optional<std::reference_wrapper<const Creature>> expected);
    bool makeRosterAvailableAndBind(
        const RosterIdentity &identity,
        const std::shared_ptr<Creature> &creature);

    // Apply the party XP pool value to every current member's creature XP.
    void syncMembersXP();
    /** Pay a creature its share of an award. */
    void receiveExperience(Creature &creature, int amount);
    /**
     * A companion added to the roster counts as its own level, no longer
     * balanced, and starts from the pool, and from at least its level's
     * experience.
     */
    void applyJoiningExperience(int npc, Creature &creature);
    /**
     * A companion added to the roster joins the player character's faction;
     * a puppet joins the party puppet faction.
     */
    void joinRosterFaction(const RosterIdentity &identity, Creature &creature) const;
    /**
     * A creature hands the party its credits, components and chemicals, and
     * its carried items to the shared inventory; with no one holding that, it
     * keeps the items.
     */
    void transferInventory(Creature &creature);
    /** The count the party holds for its members. */
    int partyCount(HeldCount count) const;
    /** Sets the count the party holds for its members. */
    void setPartyCount(HeldCount count, int value);
    /** A count of \p holder's: the party's when \p partyHeld, its own otherwise. */
    int holderCount(const Creature &holder, HeldCount count, bool partyHeld) const;
    /** Sets a count of \p holder's, up to kMaxHeldCount: the party's when \p partyHeld, its own otherwise. */
    void setHolderCount(Creature &holder, HeldCount count, int value, bool partyHeld);
    /**
     * A count of \p holder's rises by amount, up to kMaxHeldCount: the party's
     * when \p partyHeld, its own otherwise. The player is told the change when
     * \p told. Returns the change.
     */
    int addHolderCount(Creature &holder, HeldCount count, int amount, bool partyHeld, bool told);

    void saveLeaderAttackTarget();
    void onLeaderChanged(const std::shared_ptr<Creature> &previous, bool sound = true);
    /** The player's change of leader: a leader other than \p previous starts with its drive at rest. */
    void restNewLeaderDrive(const std::shared_ptr<Creature> &previous);
    void playLeaderSelectSound();

    void resetFollowSlots();
    int newestStep() const { return _followHead > 0 ? _followHead - 1 : kFollowSteps - 1; }
    static int stepAfter(int step) { return step > kFollowSteps - 2 ? 0 : step + 1; }
    static int stepBefore(int step) { return step > 0 ? step - 1 : kFollowSteps - 1; }
    /**
     * The follow anchor moves to the point half a metre behind the leader,
     * taking the leader's facing, once that point lies ten metres from it.
     */
    void updateFollowAnchor();
    /**
     * The point a distance back along the trail from the leader, not behind
     * the slot's own step, and the step it lies on. False for a trail too short.
     */
    bool pointBackFromStart(float distance, int slot, glm::vec3 &point, int &step) const;
    /**
     * Lay each follower slot's point back along the trail. A slot whose point
     * cannot be laid out takes \p sightedStep as its step when one is given.
     */
    void recalculateFollowPoints(std::optional<int> sightedStep = std::nullopt);
    /** The follower slot whose point lies furthest back along the trail. */
    int furthestFollower() const;
    /** The follower slot whose point lies nearest the leader along the trail. */
    int closestFollower() const;
    /** Squared distance from the leader to the slot's follow point. */
    float followerLag2(int slot) const;
    /**
     * A straight walk the trail can take: clear, or blocked only by a party
     * member. How the walk goes is kept in line.
     */
    bool isTrailLineClear(
        const Area &area, const Creature &walker, const glm::vec3 &from, const glm::vec3 &to, TrailLine &line) const;
    void smoothFollowPath(const Area &area);
    bool turnBack();
};

} // namespace game

} // namespace reone
