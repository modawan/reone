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

#include "reone/resource/format/gffreader.h"
#include "reone/scene/animeventlistener.h"
#include "reone/scene/node/walkmesh.h"

#include "../object.h"

#include "lock.h"
#include "trap.h"

namespace reone {

namespace game {

class Creature;
class Trigger;
struct AttackEventFields;

class Door : public Object, public scene::IAnimationEventListener {
public:
    /** How far above the door its locked sound plays. */
    static constexpr float kLockedSoundHeight = 1.5f;

    Door(
        uint32_t id,
        std::string sceneName,
        Game &game,
        ServicesView &services) :
        Object(
            id,
            ObjectType::Door,
            std::move(sceneName),
            game,
            services) {
    }

    static bool classof(const Object *from) {
        return from->type() == ObjectType::Door;
    }

    std::string getOnSpellCastAt() const override { return _onSpellCastAt; }

    void loadFromBlueprint(const std::string &resRef);
    void deserialize(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext);

    bool isSelectable() const override;
    void damage(
        int amount,
        const std::shared_ptr<Object> &damager) override;
    void update(float dt) override;

    /**
     * Swings the door open away from the opener: to its first side when the
     * opener stands in front of the door, otherwise, or with no opener, to its
     * second. A door linked to another door swings that door to the same side.
     */
    void open(std::optional<std::reference_wrapper<const Object>> opener = std::nullopt);
    /** Swings the door shut, and the door it is linked to with it. */
    void close();
    /**
     * Shuts the door alone: it blocks the doorway at once, moving no one out
     * of it, while its leaf swings shut. A door whose type shows no model is
     * destroyed instead.
     */
    void shutAtOnce();
    /** Runs the script for being closed, with the closer as the last to close the door. */
    void onClosed(uint32_t closerId);

    /**
     * Resting state the door last physically reached. A door in transition
     * still reports the state it is leaving, because that is where it still
     * stands, and its collision, pose and open flag all follow from it.
     */
    DoorState state() const { return _state; }

    /** Transition the door is playing, if any. */
    DoorTransition transition() const { return _transition; }
    /** The state the door is in or, while it swings or waits to, the state its latest swing leads to. */
    DoorState actionState() const;

    /**
     * True while the latest swing the door was given opens it, playing or
     * waiting. Until the door moves, the doorway still blocks and isOpen is
     * still false.
     */
    bool isOpening() const {
        const DoorTransition latest = latestTransition();
        return latest == DoorTransition::Opening1 || latest == DoorTransition::Opening2;
    }

    /**
     * True while the latest swing the door was given shuts it, playing or
     * waiting. Until the door moves, the doorway is still passable and isOpen
     * is still true.
     */
    bool isClosing() const { return latestTransition() == DoorTransition::Closing; }

    /** Destruction animation and pending deletion do not change the HP predicate. */
    bool isDead() const override { return !_plot && currentHitPoints() <= 0; }
    bool isLocked() const { return _lock.isLocked(); }
    bool isStatic() const { return _static; }
    bool isNotBlastable() const { return _notBlastable; }

    /** The door's lock; its locked sound plays a metre and a half above the door. */
    Lock &lock() { return _lock; }
    const Lock &lock() const { return _lock; }
    std::optional<std::reference_wrapper<Lock>> findLock() override { return std::ref(_lock); }
    std::optional<std::reference_wrapper<const Lock>> findLock() const override { return std::cref(_lock); }

    void onOpen(uint32_t triggererId);
    /**
     * The door failed to open for the opener: its script for that runs, and a
     * door still locked tells the opener so, unless quiet or the door is to
     * open itself.
     */
    void onFailToOpen(uint32_t openerId, bool quiet);
    /**
     * The door is clicked: the clicker becomes the entering object. A door
     * linked to another module passes the party as Area::passTransition()
     * says, hearing the click again with the transition's number
     * (\p transition). Any other door runs its click script with the clicker
     * as the clicking object.
     */
    void receiveClick(const std::shared_ptr<Object> &clicker, std::optional<int> transition = std::nullopt);

    const std::string &getOnOpen() const { return _onOpen; }
    const std::string &getOnFailToOpen() const { return _onFailToOpen; }
    void setOnDialog(std::string onDialog) { _onDialog = std::move(onDialog); }

    /**
     * The object the door last saw come at it: one it failed to open for, one
     * that tried its lock, one that set off its trap or one that went through
     * it to another area. Kept until the next such event.
     */
    uint32_t lastEnteredId() const { return _lastEnteredId; }
    /** Keep \p objectId as the object that last came at this one. */
    void setLastEnteredId(uint32_t objectId) { _lastEnteredId = objectId; }
    /** The object that last opened the door; kObjectInvalid before any did. */
    uint32_t lastOpenedBy() const { return _lastOpenedBy; }
    /** The object that last closed the door; kObjectInvalid before any did. */
    uint32_t lastClosedBy() const { return _lastClosedBy; }

    // Traps

    bool isTrapped() const { return _trap.isArmed(); }
    /** Whether the object counts among the area's traps; see Trap::countsAsAreaTrap(). */
    bool countsAsAreaTrap() const { return _trap.countsAsAreaTrap(); }
    /** The trap flag as it is kept; see Trap::trapFlag. */
    uint8_t trapFlag() const { return _trap.trapFlag(); }
    bool trapDisarmable() const { return _trap.isDisarmable(); }
    bool trapDetectable() const { return _trap.isDetectable(); }
    int ownerDemolitionsSkill() const { return _trap.ownerDemolitionsSkill(); }
    bool trapOneShot() const { return _trap.isOneShot(); }
    int trapBaseType() const { return _trap.type(); }
    const std::string &trapKeyTag() const { return _lock.keyName(); }
    int trapDetectDC() const { return _trap.detectDC(_game); }
    int trapDisarmDC() const { return _trap.disarmDC(_game); }
    const Trap &trap() const { return _trap; }
    std::optional<std::reference_wrapper<Trap>> findTrap() override { return std::ref(_trap); }
    std::optional<std::reference_wrapper<const Trap>> findTrap() const override { return std::cref(_trap); }
    TrapDetection &trapDetection() { return _trap.detection(); }
    const TrapDetection &trapDetection() const { return _trap.detection(); }
    /** Hostile when neither faction nor standing is shared with the creature. */
    bool isTrapHostileTo(const Creature &creature) const { return Trap::isHostileTo(*this, _faction, creature); }
    /** An armed trap goes off on the caller; forced firing skips the standing test. */
    void triggerTrap(const std::shared_ptr<Creature> &caller, bool force);
    /** Arm a set mine; the linked mine trigger marks the trap in the world (TSL). */
    void armMine(int trapType, int detectDC, int disarmDC, int ownerDemolitionsSkill,
                 const std::shared_ptr<Trigger> &linkedMine,
                 const std::shared_ptr<Creature> &setter, int blastBonus, bool blast);
    /** The trap goes off on the caller, the caller's mine blows at the lock, or the door it blew open swings. */
    void receiveMineSignal(const std::shared_ptr<Creature> &caller, const MineSignal &signal);

    // END Traps

    int genericType() const { return _genericType; }
    /** The doortypes.2da row, the low byte of the appearance; 0 for a generic door. */
    uint8_t appearance() const { return _appearance; }
    Faction faction() const { return _faction; }
    /** The door's own saving throw from its template; effects never change it. */
    int savingThrow(SavingThrow save) const;
    void setFaction(Faction faction) { _faction = faction; }
    const std::string &linkedToModule() const { return _linkedToModule; }
    const std::string &linkedTo() const { return _linkedTo; }
    uint8_t linkedToFlags() const { return _linkedToFlags; }
    /** The door leads to another door or to a waypoint. */
    bool isLinked() const;
    /**
     * The door this one is linked to: for a door linked to a door or a
     * waypoint in its own module, the first object of the linked tag there, if
     * that is a door. It is looked up once and kept while it exists.
     */
    std::shared_ptr<Door> linkedDoor();
    const std::string &transitionDestin() const { return _transitionDestin.str(); }
    const resource::LocString &transitionDestination() const { return _transitionDestin; }
    /** The bounds of the door's closed walkmesh across the ground, as four points in its own frame; none without one. */
    const std::vector<glm::vec3> &outline() const { return _outline; }
    /**
     * Whether \p point stands within the door's outline, the bounds of its
     * closed walkmesh, across the ground, and where floors lie over others,
     * at the level of the door's position (see Area::isAtLevelOf).
     */
    bool isInOutline(const glm::vec3 &point) const;
    /**
     * Notes whether \p creature stands within the door's outline. When
     * \p announce is set, the leader stepping into it clicks the door and
     * another party member is not counted in it until it leads; otherwise
     * the creature is only counted.
     */
    void updateOutlineOccupancy(const Creature &creature, bool announce);
    /** Forget a creature leaving the world, clicking nothing. */
    void forgetOutlineOccupant(uint32_t objectId) { _outlineOccupants.erase(objectId); }

    /** The door takes its destroyed pose. */
    void enterDestroyedState();
    /** The sound of the door's destruction, as its death swing plays it. */
    void playDestroyedSound();
    /**
     * Shows animation \p id on the door until its open state next changes: a
     * looping row as a loop, after the swing from the loop shown (a closed
     * door swings open, a door swings shut into its closed loop and dies
     * into its dead one), unless it shows that loop already; any other row
     * once, after which the door shows the loop it showed before. A clip the
     * model lacks shows nothing.
     */
    void setStateAnimation(int id);
    /**
     * The length in seconds, at natural speed, of the clip animation \p id
     * shows on the door; 0 when the model lacks it.
     */
    float animationLength(int id) const;
    /** Animation \p id plays once on the door: its row is a one-shot. */
    bool playsAnimationOnce(int id) const;
    /** A damaged signal reached the door: the damager is recorded and the damaged script runs. */
    void receiveDamagedSignal(const std::shared_ptr<Object> &damager);
    /** A death signal reached the door: the killer is recorded and the death script runs. */
    void receiveDeathSignal(uint32_t killerId);
    /**
     * An attack reached the door: it is recorded, the melee-attacked script
     * runs, and an armed trap goes off on an attacker close by.
     */
    void receiveAttackEvent(uint32_t attackerId, std::optional<std::reference_wrapper<const AttackEventFields>> fields);

    void setLocked(bool locked) { _lock.setLocked(locked); }

    /** Whether a creature steps right up to the door's use point to use it while it is locked. */
    bool isPreciseUse() const { return _preciseUse; }
    /** Whether the door's look blocks sight (a see-through door does not block a sight line that may pass one). */
    bool blocksSight() const { return _blocksSight; }
    /** The armour type, in lower case, the door's look sounds as when struck (placeableobjsnds.2da). */
    const std::string &soundArmorType() const { return _soundArmorType; }

    /**
     * The point a creature at from goes to in order to use the door: of the
     * two use points of the state the door stands in (or, with closed, of its
     * closed state), the nearer one over walkable ground, else the farther
     * one over walkable ground; then, for a door not closed, a
     * point of the closed state that is nearer still and over walkable
     * ground. When no point qualifies, the nearer use point of the state, or
     * the door's position when the state has none.
     */
    glm::vec3 nearestActionPoint(const glm::vec3 &from, bool closed) const;

    // Walkmeshes

    std::shared_ptr<scene::WalkmeshSceneNode> walkmeshOpen1() const { return _walkmeshOpen1; }
    std::shared_ptr<scene::WalkmeshSceneNode> walkmeshOpen2() const { return _walkmeshOpen2; }
    std::shared_ptr<scene::WalkmeshSceneNode> walkmeshClosed() const { return _walkmeshClosed; }
    /** The box round all of the door's walkmeshes, closed and open both ways, where it stands. */
    graphics::AABB collisionBounds() const;

    // END Walkmeshes

    void applyDamageEffect(
        int amount,
        const std::shared_ptr<Object> &damager,
        std::optional<DamageReaction> reaction) override;

    /** A swing's "door" event brings the door to where it is swinging. */
    void onEventSignalled(const std::string &name) override;

private:
    friend class ModuleSnapshotBuilder;
    friend class TestGameModule;

    // Serializable
    resource::LocString _locName;
    uint8_t _appearance {0};
    uint8_t _genericType {0};
    DoorState _state {DoorState::Closed};
    Faction _faction {Faction::Invalid};
    uint8_t _fort {0};
    uint8_t _will {0};
    uint8_t _ref {0};
    uint8_t _secretDoorDC {0};
    uint16_t _portraitId {0};
    uint8_t _hardness {0};

    std::string _onClosed;
    std::string _onDamaged;
    std::string _onDeath;
    std::string _onMeleeAttacked;
    std::string _onOpen;
    std::string _onSpellCastAt;
    std::string _onClick;
    std::string _onFailToOpen;
    std::string _onDialog;

    Trap _trap {Trap::Carrier::Door};
    Lock _lock {LockDifficulty::Standard};
    uint32_t _lastEnteredId {script::kObjectInvalid};
    uint32_t _lastOpenedBy {script::kObjectInvalid};
    uint32_t _lastClosedBy {script::kObjectInvalid};
    uint8_t _linkedToFlags {0};
    std::string _linkedTo;
    std::string _linkedToModule;
    uint16_t _loadScreenId {0};
    resource::LocString _description;
    bool _static {false};
    bool _notBlastable {false};
    resource::LocString _transitionDestin;
    /** Whether the door is drawn in its tint colour. */
    uint8_t _useTweakColor {0};
    /** The door's tint colour, a 0xBBGGRR value. */
    uint32_t _tweakColor {0};
    // END Serializable

    bool _preciseUse {false};
    bool _blocksSight {true};
    /** Whether the door type shows a model; a door without one stays destroyed whatever state it is asked to take. */
    bool _visibleModel {true};
    std::string _soundArmorType;
    /** The sounds of the door's opening, closing and death swings. */
    std::string _openedSound;
    std::string _closedSound;
    std::string _destroyedSound;

    // Walkmeshes

    std::shared_ptr<scene::WalkmeshSceneNode> _walkmeshOpen1;
    std::shared_ptr<scene::WalkmeshSceneNode> _walkmeshOpen2;
    std::shared_ptr<scene::WalkmeshSceneNode> _walkmeshClosed;
    std::vector<glm::vec3> _outline;
    /** The creatures counted as standing within the outline. */
    std::set<uint32_t> _outlineOccupants;

    // END Walkmeshes

    // Scripts

    void runConversationScript() override;

    // END Scripts

    /**
     * The transition in flight. It names an animation to wait on and nothing
     * else: collision, pose and the open flag are read off _state alone, and
     * _state only moves at the swing's door event or its end.
     */
    DoorTransition _transition {DoorTransition::None};
    /**
     * A swing given while another swing or a one-shot plays, and the
     * animations.2da row it plays: it waits for that to end. A later one
     * replaces it.
     */
    std::optional<DoorTransition> _queuedTransition;
    std::optional<int> _queuedSwingRow;
    /** The loop a script set on the door, and its animation; none while the door shows its resting pose. */
    std::string _stateLoop;
    std::optional<int> _stateLoopAnimation;
    /** The one-shot or swing playing before the door's loop. */
    std::string _stateOneShot;
    /** The last animation the door was given, loop or one-shot: a script's, or its open state's. */
    int _lastAnimation {0};
    /** The swing the transition in flight plays; none when it arrives at once. */
    std::string _transitionSwing;
    /** The last one-shot a script set, until a loop or the open state takes over. */
    std::optional<int> _lastStateOneShot;
    /** The door this one is linked to, once found. */
    RuntimeObjectRef<Door> _linkedDoor;

    void runDamagedScript();

    void deserializeAll(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext);
    void loadAppearance();

    /** Put model pose, walkmeshes and the open flag into correspondence with _state. */
    void applyRestingState();
    void applyRestingPose();
    /** Show the pose genericdoors.2da gives a static door of this type, if any. */
    void showStaticAnimation();
    /** The door's open state takes over from the animation a script set. */
    void clearStateAnimation();
    /** The animation of the loop the door shows: a script's, else that of the state it rests in or swings to. */
    int shownLoopAnimation() const;
    /** The animation of open state \p state. */
    static int stateAnimation(DoorState state);
    /** A one-shot a script set gives way, once it ends, to the loop the door showed before. */
    void updateStateAnimation();
    void enableStateWalkmeshes();
    /**
     * Lets a camera through the door unless the state it is in or swinging to
     * is closed and its type shows a model.
     */
    void updateCameraPassage();
    /** Whether the door's type shows a model: doortypes.2da's visiblemodel, for a door with an appearance. */
    bool typeShowsModel() const { return _visibleModel; }
    /** Swings this door alone open to the side the opening names; a door without a visible model stays destroyed. */
    void swingOpen(DoorTransition opening);
    /** Swings this door alone shut; a door without a visible model stays destroyed. */
    void swingShut();
    void beginTransition(DoorTransition transition);
    /** Plays the swing of animations.2da row \p swingRow, if any, for \p transition. */
    void playSwing(DoorTransition transition, std::optional<int> swingRow);
    void playQueuedSwing();
    /** The waiting swing, if any, or else the one playing. */
    DoorTransition latestTransition() const { return _queuedTransition.value_or(_transition); }
    /** The sound a swing of animations.2da row \p swingRow plays, 1.5 m above the door. */
    void playSwingSound(int swingRow);
    /**
     * The door stands where its latest swing leads, though a swing may still
     * play, and moves the creatures it no longer leaves room for.
     */
    void moveToTransitionTarget();
    /** The swing ends: the door moves, then plays the waiting swing or comes to rest. */
    void finishTransition();
    bool isTransitionComplete() const;
    static DoorState transitionTarget(DoorTransition transition);
    /** The two use points of a resting state in the world; none for a destroyed door. */
    std::optional<std::array<glm::vec3, 2>> actionPoints(DoorState state) const;
    void loadOutline(const graphics::Walkmesh &walkmesh);
    void updateTransform() override;
};

/**
 * Whether the player may bash the door open: a locked, selectable door that
 * is neither dead nor plot. Standing toward the door plays no part.
 *
 * @param door the door to bash
 * @return whether the door can be bashed
 */
bool canBashDoor(const Door &door);

} // namespace game

} // namespace reone
