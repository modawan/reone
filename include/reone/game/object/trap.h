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

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../object.h"

namespace reone {

namespace resource {

class Gff;
class ITwoDAs;

} // namespace resource

namespace game {

class Creature;
class Game;
class Trigger;

/** A trap type (traps.2da). A blank cell, or a type outside the table, has no value, but for the model. */
struct TrapTypeRow {
    /** The script that runs when the trap goes off. */
    std::string script;
    /** The model a trap trigger shows; v_mnfrag for a blank cell or a type outside the table. */
    std::string model {"v_mnfrag"};
    /** The trap kit a recovered mine gives back. */
    std::string kitResRef;
    /** The sound of a mine going off as it is removed; empty when blank. */
    std::string explosionSound;
    std::optional<int> nameStrRef;
    std::optional<int> setDC;
    std::optional<int> detectDCMod;
    std::optional<int> disarmDCMod;
};

/** The blast of a mine set on a locked object, as it goes off. */
struct MineBlast {
    /** The creature that set the mine; none once it is gone. */
    std::shared_ptr<Creature> setter;
    /** The setter's Demolitions rank. */
    int rank {0};
    /** The bonus of the mine's type. */
    int bonus {0};
    /** The blast's check: half the rank, the mine's bonus and a roll of 20. */
    int total {0};
    /** The lock's DC the check is against. */
    int lockDC {0};
    /** Whether the blast breaks the lock. */
    bool opens {false};
};

/**
 * What a door or placeable is told about the mine on it (script event 26). Its
 * trap goes off on the caller, or a mine the caller set blows at its lock, or
 * a door whose lock was blown swings open.
 */
struct MineSignal {
    /** Whether the trap goes off on a caller it is not hostile to. */
    bool force {false};
    /** Whether the mine blows at the lock. */
    bool blast {false};
    /** The blast's bonus, of the mine's type. */
    int blastBonus {0};
    /** Whether the door swings open. */
    bool opensDoor {false};

    MineSignal() = default;
    /** Read a signal from its event's integers; one the event lacks is 0. */
    explicit MineSignal(const std::vector<int32_t> &integers);

    /** Send the signal to the door or placeable after a delay. */
    void queue(Object &target, const Object &caller, uint32_t delayMilliseconds) const;
};

/**
 * The trap a door, a placeable or a trap trigger carries: its type and
 * scripts, whether it is armed, can be found and can be disarmed, its DCs and
 * who has found it. A door or placeable can also be armed with a mine set on
 * it, which in TSL stands for a mine trigger in the world and may try to blow
 * the object's lock.
 */
class Trap {
public:
    /** The object that carries the trap. */
    enum class Carrier {
        Door,
        Placeable,
        Trigger
    };

    explicit Trap(Carrier carrier);

    /** Reads every trap type in traps.2da, by row. */
    static std::vector<TrapTypeRow> readTypes(resource::ITwoDAs &twoDas);

    /**
     * Whether the trap on an object of the faction is hostile to the
     * creature: the object does not regard it as a friend, and is not of its
     * faction. A trap goes off only on a creature it is hostile to.
     */
    static bool isHostileTo(const Object &trapped, Faction faction, const Creature &creature);

    /** Tell the player that a trap went off. */
    static void reportTriggered(Game &game);

    /** Read the fields every trapped record shares: type, flags, scripts and the setter's Demolitions skill. */
    void deserialize(const resource::Gff &gff);

    /** An empty or "default" trap script means the trap type's own script. */
    void resolveTriggeredScript(const Game &game);

    /** Read the armed flag, the DCs and the linked mine trigger a door or placeable record keeps. */
    void deserializeArming(const resource::Gff &gff, const SerializedIdentityContext &identityContext);

    /** Find the linked mine trigger a saved record named. */
    void bindSavedReferences(const Game &game);

    /** Take the DCs of the trap's type; a blank cell keeps the current one. */
    void loadTypeDCs(const Game &game);

    /** Read the DCs a saved trap trigger keeps; one its record lacks stays as it is. */
    void deserializeMineDCs(const resource::Gff &gff);

    /**
     * The DC to find the trap. In TSL the difficulty shifts it, by -5 on easy
     * and +5 on hard, to no less than 1. KotOR reads it as stored.
     */
    int detectDC(const Game &game) const;

    /** The DC to disarm the trap, shifted for difficulty as the detect DC is. */
    int disarmDC(const Game &game) const;

    /** The DCs as they are stored and saved, before any difficulty shift. */
    int storedDetectDC() const { return _detectDC; }
    int storedDisarmDC() const { return _disarmDC; }

    /**
     * The trap goes off on the caller, unless the caller is immune to traps
     * or, without force, is not hostile to it. An armed trap tells the player
     * when the caller is the controlled creature, runs its script, is lost
     * from sight and, when one-shot, is spent. A door's armed trap takes its
     * mine with it, a placeable's only when one-shot; an unarmed trap keeps
     * its mine.
     */
    void spring(Object &owner, Faction faction, const Creature &caller, bool force);

    /** An armed trap goes off on the attacker who strikes it from close by. */
    void springOnStrike(Object &owner, Faction faction, uint32_t attackerId);

    /**
     * The trap is told it was disarmed (script event 24). A trap trigger
     * remembers who disarmed it and runs its disarm script. An armed trap on a
     * door or placeable is disarmed, remembers who and runs its disarm script,
     * and still counts among the area's traps; either way no one is left
     * having found it, and a mine set on it stays.
     *
     * @param owner the object that carries the trap
     * @param disarmerId the one who disarmed it, or no object
     */
    void receiveDisarmSignal(Object &owner, uint32_t disarmerId);

    /** A disarm or recover by skill takes the trap of a door or placeable out of the area's traps. */
    void leaveAreaTraps() { _leftAreaTraps = true; }

    /**
     * Arm a mine set on a door or placeable. A TSL mine stands for the linked
     * mine trigger and cannot be disarmed; a KotOR one can. With blast, the
     * mine tries to blow the object's lock a few seconds later.
     */
    void armMine(
        Object &owner,
        int trapType,
        int detectDC,
        int disarmDC,
        int ownerDemolitionsSkill,
        const std::shared_ptr<Trigger> &linkedMine,
        const std::shared_ptr<Creature> &setter,
        int blastBonus,
        bool blast);

    /**
     * Make this the trap of a mine trigger: the type's script, the given DCs
     * and the setter's Demolitions skill. The mine can be found and disarmed.
     */
    void setUpMine(const Game &game, int trapType, int detectDC, int disarmDC, int ownerDemolitionsSkill);

    /** A mine standing for a trapped door or placeable: neither seen nor disarmed on its own. */
    void hide();

    /**
     * The blast of a mine set on the object, against its lock's DC: none on a
     * trap no longer armed.
     */
    std::optional<MineBlast> mineBlast(const std::shared_ptr<Creature> &setter, int bonus, int lockDC) const;

    /** Report a mine's blast at a door to the player, its check in full. The mine is spent. */
    void reportMineBlast(Game &game, const MineBlast &blast);

    /**
     * Report a mine's blast at a placeable: the setter, when the player
     * controls it, is told only that a trap went off. The mine is spent.
     */
    void reportPlaceableMineBlast(Game &game, const MineBlast &blast);

    /** Whether the trap is armed: its flag is not 0. */
    bool isArmed() const { return _trapFlag != 0; }
    /** The trap flag as it is kept: any value but 0 arms the trap, and some rules ask for exactly 1. */
    uint8_t trapFlag() const { return _trapFlag; }
    bool isDetectable() const { return _detectable; }
    bool isDisarmable() const { return _disarmable; }
    bool isOneShot() const { return _oneShot; }
    int type() const { return _type; }
    int ownerDemolitionsSkill() const { return _ownerDemolitionsSkill; }
    const std::string &triggeredScript() const { return _triggeredScript; }
    const std::string &disarmScript() const { return _disarmScript; }
    /** Who last disarmed the trap, kept from the event that says so while the object is loaded; a save does not keep it. */
    uint32_t disarmer() const { return _disarmer; }
    /** The TSL mine trigger that marks a mine set on the door or placeable; none once it is gone. */
    std::shared_ptr<Trigger> linkedMine() const;
    const SavedObjectReference &linkedMineReference() const { return _linkedMine; }
    /**
     * Whether the trap counts among the area's traps: while armed, and after a
     * disarm signal disarmed it, until a disarm or recover by skill takes it
     * out or the area is loaded again. A mine set on it counts again.
     */
    bool countsAsAreaTrap() const { return !_leftAreaTraps && (isArmed() || _disarmedOnSignal); }
    TrapDetection &detection() { return _detection; }
    const TrapDetection &detection() const { return _detection; }

    void setDisarmDC(int dc) { _disarmDC = dc; }

private:
    /** The kind of object the trap is on, which sets its defaults. */
    Carrier _carrier;

    // Serializable

    int _type {0};
    /** The trap flag, kept as read: any value but 0 arms the trap. */
    uint8_t _trapFlag {0};
    bool _detectable;
    bool _disarmable;
    /** Whether the trap is spent once it goes off; the default depends on the carrier. */
    bool _oneShot;
    int _detectDC {0};
    int _disarmDC {0};
    int _ownerDemolitionsSkill {0};
    std::string _triggeredScript;
    std::string _disarmScript;
    /** The TSL mine trigger that marks a mine set on a door or placeable. */
    SavedObjectReference _linkedMine;

    // END Serializable

    TrapDetection _detection;
    /** Who last disarmed the trap; none until the event that says so. */
    uint32_t _disarmer {script::kObjectInvalid};
    /** Whether a disarm signal disarmed the armed trap. */
    bool _disarmedOnSignal {false};
    /** Whether a disarm or recover by skill took the trap out of the area's traps. */
    bool _leftAreaTraps {false};

    void removeLinkedMine(Game &game);
    /** A mine that went off is spent: disarmed, lost from sight, and its trigger goes. */
    void spendMine(Game &game);
    /** Remembers who disarmed the trap and runs its disarm script. */
    void recordDisarm(Object &owner, uint32_t disarmerId);
};

} // namespace game

} // namespace reone
