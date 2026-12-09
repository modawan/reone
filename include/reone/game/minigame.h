/*
 * Copyright (c) 2020-2026 The reone project contributors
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
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "reone/graphics/animation.h"
#include "reone/graphics/keyframetrack.h"
#include "reone/input/event.h"
#include "reone/system/framerate.h"

namespace reone {

namespace graphics {

class Model;

}

namespace resource {

namespace generated {

struct ARE;

}

} // namespace resource

namespace game {

enum class MinigameType {
    None = 0,
    SwoopRace = 1,
    Turret = 2,
    Unknown
};

inline MinigameType minigameTypeFromUint(uint32_t value) {
    switch (value) {
    case 0:
        return MinigameType::None;
    case 1:
        return MinigameType::SwoopRace;
    case 2:
        return MinigameType::Turret;
    default:
        return MinigameType::Unknown;
    }
}

inline const char *minigameTypeName(MinigameType t) {
    switch (t) {
    case MinigameType::None:
        return "none";
    case MinigameType::SwoopRace:
        return "swooprace";
    case MinigameType::Turret:
        return "turret";
    default:
        return "unknown";
    }
}

struct MinigameModelSpec {
    std::string resRef;

    // Authored "RotatingModel": the player's models flagged here take its
    // offset, a turret's aim or a swoop bike's steering; the rest stay fixed in
    // the track frame. On the K1 turret the gun and HUD models rotate while the
    // Ebon Hawk hull does not.
    bool rotating {false};
};

struct MinigameBulletSpec {
    std::string modelResRef;
    std::string collisionSound;
    uint32_t damage {0};
    float lifespan {0.0f};    // seconds before the bullet is culled
    float rateOfFire {0.0f};  // seconds between shots from the owning bank
    float speed {0.0f};       // world units per second
    uint32_t targetType {0};  // 1 = player, 2 = enemies
};

struct MinigameGunBankSpec {
    uint32_t bankId {0};
    std::string gunModelResRef;
    std::string fireSound;
    MinigameBulletSpec bullet;

    // Enemy-only aiming parameters; zero on player banks.
    float horizSpread {0.0f};
    float vertSpread {0.0f};
    float inaccuracy {0.0f};
    float sensingRadius {0.0f};
};

struct MinigameSoundSpec {
    std::string death;
    std::string engine;
};

/**
 * Script slots of a player or enemy (a "follower"). Each holds a script
 * resref; empty means the slot is unused. OnAccelerate and OnBrake are the
 * accelerate and brake (jump) keys of the K2 swoop races.
 */
struct MinigameFollowerScriptSpec {
    std::string onCreate;
    std::string onHitBullet;
    std::string onHitFollower;
    std::string onAnimEvent;
    std::string onHeartbeat;
    std::string onDamage;
    std::string onDeath;
    std::string onFire;
    std::string onHitObstacle;
    std::string onTrackLoop;
    std::string onAccelerate;
    std::string onBrake;
    std::string onHitWorld;
};

// Script slots of an obstacle: a subset of the follower slots.
struct MinigameObstacleScriptSpec {
    std::string onCreate;
    std::string onHitBullet;
    std::string onHitFollower;
    std::string onAnimEvent;
    std::string onHeartbeat;
};

/**
 * Script slots of a minigame object, in the order of the follower script
 * struct. Obstacles only have the first five, and do not run OnCreate.
 */
enum class MinigameSlot {
    OnCreate = 0,
    OnHitBullet,
    OnHitFollower,
    OnAnimEvent,
    OnHeartbeat,
    OnDamage,
    OnDeath,
    OnFire,
    OnHitObstacle,
    OnTrackLoop,
    OnAccelerate,
    OnBrake,
    OnHitWorld,
    Count
};

constexpr size_t kMinigameSlotCount = static_cast<size_t>(MinigameSlot::Count);

/** One script resref per slot, indexed by MinigameSlot; empty for an unused slot. */
using MinigameScripts = std::array<std::string, kMinigameSlotCount>;

const char *minigameSlotName(MinigameSlot slot);

MinigameScripts minigameScripts(const MinigameFollowerScriptSpec &spec);
MinigameScripts minigameScripts(const MinigameObstacleScriptSpec &spec);

/**
 * Player acceleration in speed units per second, from the authored speed
 * range and Accel_Secs (the seconds to go from minimum to maximum speed).
 * Accel_Secs 0 gives the whole range in one second; a negative value gives -1.
 */
float minigameAccelerationPerSecond(float minimumSpeed, float maximumSpeed, float accelSecs);

/**
 * Whether a follower takes \p loops as the times its track plays. The player
 * takes any number or, for ever, -1; an enemy only 1 or -1. A follower keeps
 * the count it has over one it does not take.
 */
bool minigameTakesLoops(bool player, int loops);

/**
 * The sound priority group of a minigame object's sounds: the player's play in
 * the default group, everyone else's in the minigame enemies' group.
 */
int minigameSoundGroup(bool player);

/**
 * The gain a death sound plays at: a little under full volume, but for the
 * accelerator pad's, which plays at full volume.
 */
float minigameDeathSoundGain(const std::string &resRef);

/**
 * The scale of an engine sound's gain at the volume a script set, out of
 * audio::kMaxVolume. It follows the curve of positional sounds
 * (audio::kPositionalGainExponent), as an engine is one.
 */
float minigameEngineGainScale(int volume);

struct MinigamePlayerSpec {
    std::string cameraResRef;
    std::string trackResRef;
    std::vector<MinigameModelSpec> models;
    std::vector<MinigameGunBankSpec> gunBanks;
    float minimumSpeed {0.0f};
    float maximumSpeed {0.0f};
    float accelSecs {0.0f};

    // Derived from the speed range and accelSecs at parse time, see
    // minigameAccelerationPerSecond.
    float accelPerSecond {0.0f};

    float sphereRadius {0.0f};
    uint32_t hitPoints {0};
    uint32_t maxHitPoints {0};
    float invincePeriod {0.0f};
    int bumpDamage {0};
    int numLoops {0};
    bool cameraRotate {false};
    MinigameSoundSpec sounds;
    MinigameFollowerScriptSpec scripts;

    // Placement of the player actor relative to its track hook, and of the
    // aim/target point relative to the actor.
    glm::vec3 startOffset {0.0f};
    glm::vec3 targetOffset {0.0f};

    /**
     * Tunnel bounds are angular limits in degrees. Swoop races use them for
     * lean and rotation; turrets use X for pitch and Z for yaw.
     */
    float tunnelXPos {0.0f};
    float tunnelXNeg {0.0f};
    float tunnelYPos {0.0f};
    float tunnelYNeg {0.0f};
    float tunnelZPos {0.0f};
    float tunnelZNeg {0.0f};

    // Per-axis "unbounded" flags. A non-zero component means the matching
    // tunnel limits do not apply (the K1 turret sets Z, giving free 360 yaw).
    glm::vec3 tunnelInfinite {0.0f};
};

struct MinigameEnemySpec {
    std::string trackResRef;
    std::vector<MinigameModelSpec> models;
    std::vector<MinigameGunBankSpec> gunBanks;
    uint32_t hitPoints {0};
    uint32_t maxHitPoints {0};
    float sphereRadius {0.0f};
    float invincePeriod {0.0f};
    int bumpDamage {0};
    int numLoops {0};
    bool trigger {false};
    MinigameSoundSpec sounds;
    MinigameFollowerScriptSpec scripts;

    // Kept for call sites that only need the creation hook.
    std::string onCreate;
};

struct MinigameObstacleSpec {
    std::string name;
    MinigameObstacleScriptSpec scripts;
};

/**
 * Minigame mouse-axis bindings: the axis of the aim each mouse axis turns, 1
 * the pitch, 2 the roll and 3 the yaw, or 0 for none, and whether it turns it
 * the other way. A TSL swoop race takes the X axis's binding for the axis of
 * the offset that the steering moves the bike along at once.
 */
struct MinigameMouseSpec {
    uint32_t axisX {0};
    uint32_t axisY {0};
    bool flipAxisX {false};
    bool flipAxisY {false};
};

// Passive data parsed from the .are MiniGame struct. Stored on Area.
struct MinigameSpec {
    MinigameType type {MinigameType::None};
    float cameraViewAngle {0.0f};
    float nearClip {0.0f};
    float farClip {0.0f};
    float lateralAccel {0.0f};
    float movementPerSec {0.0f};
    bool useInertia {false};
    uint32_t bumpPlane {0};
    bool doBumping {false};
    std::string music; // resref of the music played during the minigame
    MinigameMouseSpec mouse;
    MinigamePlayerSpec player;
    std::vector<MinigameEnemySpec> enemies;
    std::vector<MinigameObstacleSpec> obstacles;

    // Unique track resrefs referenced by player and enemies.
    // Derived at parse time; not stored separately in the .are format.
    std::vector<std::string> trackResRefs;
};

/**
 * Convert the MiniGame struct of a parsed .are into engine-side metadata.
 *
 * Returns nullopt when the area declares no minigame (Type 0).
 */
std::optional<MinigameSpec> parseMinigameSpec(const resource::generated::ARE &are);

/**
 * The path of a minigame track: where the track model's "modelhook" node is
 * at each time of the model's "track" animation. Actors ride the hook.
 *
 * Position keys are offsets from the hook's rest position and orientation
 * keys replace its rest orientation, as when the animation plays on the
 * model. Times before the first key give the first key, and times past the
 * last key give the last key.
 */
class MinigameTrack {
public:
    MinigameTrack() = default;

    /**
     * @param position where the track is placed in the world
     * @param parent rest pose of the hook's parent in the track model
     * @param restPosition rest position of the hook in its parent
     * @param restOrientation rest orientation of the hook in its parent
     * @param positions position keys of the hook in the "track" animation
     * @param orientations orientation keys of the hook in the "track" animation
     * @param length length of the "track" animation in seconds
     * @param events events of the "track" animation
     * @param modelName name of the track model, which raises the events
     */
    MinigameTrack(const glm::vec3 &position,
                  const glm::mat4 &parent,
                  glm::vec3 restPosition,
                  glm::quat restOrientation,
                  graphics::KeyframeTrack<glm::vec3> positions,
                  graphics::KeyframeTrack<glm::quat> orientations,
                  float length,
                  std::vector<graphics::Animation::Event> events = {},
                  std::string modelName = {});

    /** A track of length 0 whose hook stays at a world position. */
    static MinigameTrack fixed(const glm::vec3 &position);

    /** World transform of the hook at a time of the track animation. */
    glm::mat4 hookAt(float time) const;

    float length() const { return _length; }
    const std::vector<graphics::Animation::Event> &events() const { return _events; }
    const std::string &modelName() const { return _modelName; }

private:
    /** World transform of the hook's parent. */
    glm::mat4 _base {1.0f};
    glm::vec3 _restPosition {0.0f};
    glm::quat _restOrientation {1.0f, 0.0f, 0.0f, 0.0f};
    graphics::KeyframeTrack<glm::vec3> _positions;
    graphics::KeyframeTrack<glm::quat> _orientations;
    float _length {0.0f};
    std::vector<graphics::Animation::Event> _events;
    std::string _modelName;
};

/** The tag of a custom animation event ("custom_<tag>"), which runs OnAnimEvent; none for any other event. */
std::optional<std::string> minigameCustomEvent(const std::string &event);

/**
 * Build the path of the "modelhook" node of a track model placed at
 * \p placement (the LYT track position). A model without a "track" animation
 * gives a track of length 0, whose hook stays at its rest pose.
 *
 * Returns nullopt when the model has no "modelhook" node.
 */
std::optional<MinigameTrack> buildMinigameTrack(const graphics::Model &model, const glm::vec3 &placement);

/**
 * A minigame track plays at speed / 100: at speed 100 an actor rides the
 * hook at the rate the animation was authored.
 */
constexpr float kMinigameTrackRateDivisor = 100.0f;

// The pull on a TSL swoop bike, units per second squared: KotOR's bikes do not
// leave the track. A jump at the speed the TSL jump script gives (30) is about
// 1.3 s in the air.
constexpr float kMinigameGravity = 45.8f;

/**
 * The share of a curve's centripetal acceleration (forward speed times turn
 * rate) that pushes a swoop bike to the outside of the curve in KotOR when the
 * area sets UseInertia: 1 is all of it, as if the bike kept its momentum.
 */
constexpr float kMinigameCurveDrift = 1.0f;

/**
 * The swoop bike's lean, -1 = full left .. +1 = full right. Full steering takes
 * it from level to full in kMinigameLeanTime seconds, and half steering in twice
 * that. It goes back to level as fast as with full steering when the steering is
 * let go. Steering the other way starts the lean again from level on the new
 * side. On TSL a race whose lateral acceleration is 0 does not lean.
 */
constexpr float kMinigameLeanTime = 0.25f;

/**
 * The outward acceleration on a swoop bike, along the hook's X axis, as its
 * track hook moves from \p previousHook to \p hook in \p dt seconds (see
 * kMinigameCurveDrift). The hook's X axis is the steering axis and Z is up;
 * a left turn pushes toward +X.
 */
float minigameCurveDrift(const glm::mat4 &previousHook, const glm::mat4 &hook, float dt);

/**
 * Player intent for a minigame. The keyboard and mouse handlers of the view
 * write it; the session reads it once per update.
 */
struct MinigameInput {
    // Lateral steering (swoop), -1 = full left .. +1 = full right.
    float steer {0.0f};

    // Presses of fire that wait. An update acts on one. The K1 swoop races shift
    // gear in the player's OnFire.
    int fire {0};

    // The same of accelerate and brake. The K2 swoop races shift gear on
    // accelerate and jump on brake.
    int accelerate {0};
    int brake {0};
};

/** Where a minigame's key moves the player. */
enum class MinigameDirection {
    Up,
    Down,
    Left,
    Right
};

/**
 * The keys held in a minigame that move the player. Each direction has an
 * arrow and a key of its own, either of which moves that way. Opposite
 * directions held together cancel out, and one of them let go leaves the
 * other.
 */
class MinigameKeys {
public:
    void press(input::KeyCode key, MinigameDirection direction) { _held[key] = direction; }
    void release(input::KeyCode key) { _held.erase(key); }
    void clear() { _held.clear(); }

    /** -1 to the left, +1 to the right, 0 neither way. */
    int horizontal() const {
        return isHeld(MinigameDirection::Right) - isHeld(MinigameDirection::Left);
    }
    /** -1 down, +1 up, 0 neither way. */
    int vertical() const {
        return isHeld(MinigameDirection::Up) - isHeld(MinigameDirection::Down);
    }

private:
    std::map<input::KeyCode, MinigameDirection> _held;

    bool isHeld(MinigameDirection direction) const {
        return std::any_of(_held.begin(), _held.end(), [direction](const auto &held) { return held.second == direction; });
    }
};

/**
 * How a minigame's player moves: its speed along its track, and its offset
 * from the track, kept inside a tunnel. A swoop bike's offset is a position
 * from the track's hook. A turret's is its aim in degrees: x the pitch, y the
 * roll and z the yaw.
 */
class MinigamePlayerMotion {
public:
    MinigamePlayerMotion() = default;
    /** Takes the area's values for the minigame as a whole; loadPlayer takes the player's. */
    MinigamePlayerMotion(const MinigameSpec &spec, bool tsl);

    /** Takes the player's speeds, origin and tunnel from the area. */
    void loadPlayer(const MinigamePlayerSpec &player);

    MinigameType type() const { return _type; }
    bool isTSL() const { return _tsl; }
    void setTSL(bool tsl) { _tsl = tsl; }

    // Along the track

    float speed() const { return _speed; }
    float minSpeed() const { return _minSpeed; }
    float maxSpeed() const { return _maxSpeed; }
    /** How fast the speed moves toward the maximum, per second. */
    float acceleration() const { return _acceleration; }
    /** How fast the track plays: at 1 as authored, at a speed of 100; at 0 while it is held. */
    float trackRate() const { return _trackHeld ? 0.0f : _trackSpeed / kMinigameTrackRateDivisor; }
    bool isTrackPlaying() const { return _trackPlaying; }

    /** Sets the speed, at which a held track plays on. */
    void setSpeed(float speed);
    /** KotOR ignores a minimum below 0. */
    void setMinSpeed(float speed);
    /** A maximum below 0 is ignored. */
    void setMaxSpeed(float speed);
    /** An acceleration below 0, which would move the speed away from the maximum, is ignored. */
    void setAcceleration(float acceleration);
    /** A track that starts is no longer held. */
    void setTrackPlaying(bool playing) {
        _trackPlaying = playing;
        _trackHeld = false;
    }
    /**
     * Moves the speed toward the maximum, which it does not pass. The track
     * plays the step at the mean speed over it, so that how far the player gets
     * does not depend on the frame rate.
     */
    void accelerate(float dt);

    // END Along the track

    // Off the track

    const glm::vec3 &offset() const { return _offset; }
    const glm::vec3 &origin() const { return _origin; }
    const glm::vec3 &tunnelPositive() const { return _tunnelPositive; }
    const glm::vec3 &tunnelNegative() const { return _tunnelNegative; }
    const glm::vec3 &tunnelInfinite() const { return _tunnelInfinite; }
    float lateralAcceleration() const { return _lateralAcceleration; }
    /** The speed the offset's velocity settles at under full steering. */
    float lateralTopSpeed() const { return _lateralTopSpeed; }
    const glm::vec3 &lateralVelocity() const { return _lateralVelocity; }
    float jumpSpeed() const { return _jumpSpeed; }
    /** Whether a swoop bike is down on the floor of its tunnel. */
    bool isGrounded() const { return _tunnelInfinite.z == 0.0f && _offset.z <= _origin.z + _tunnelNegative.z; }

    /** Sets the offset, kept in the tunnel. */
    void setOffset(const glm::vec3 &offset) { _offset = keepInTunnel(offset); }
    /** Moves the origin, and the offset to it while the track does not play. */
    void setOrigin(const glm::vec3 &origin);
    void setTunnelPositive(const glm::vec3 &limits) { _tunnelPositive = limits; }
    void setTunnelNegative(const glm::vec3 &limits) { _tunnelNegative = limits; }
    void setTunnelInfinite(const glm::vec3 &axes) { _tunnelInfinite = axes; }
    /** A lateral acceleration below 0, which would steer the wrong way, is 0. */
    void setLateralAcceleration(float acceleration) { _lateralAcceleration = glm::max(0.0f, acceleration); }
    void setLateralVelocity(const glm::vec3 &velocity) { _lateralVelocity = velocity; }
    /**
     * Steers the offset along one axis for a step. The velocity v follows
     *   dv/dt = L * input - (L / M) * v + push
     * with L the lateral acceleration, M the top lateral speed and \p input from
     * -1 to +1. It is integrated exactly, so neither the velocity nor the
     * distance depends on how many steps a time is split into. Where the tunnel
     * stops the offset, the velocity stops too.
     */
    void steer(int axis, float input, float push, float dt);
    /** A swoop bike's vertical speed (TSL): a jump, which gravity brings down to the tunnel's floor. */
    void setJumpSpeed(float speed) { _jumpSpeed = speed; }
    /**
     * Pushes the player (TSL): \p force's Z becomes the jump speed and its X
     * the velocity along X. The lateral acceleration becomes as strong as the
     * force along X, whichever way that pushes.
     */
    void applyForce(const glm::vec3 &force);
    /**
     * Stops the player (TSL): the track is held until the speed next changes,
     * and the player sits still in the middle of it, without lateral
     * acceleration. The minigame takes the track back to its start.
     */
    void stopAtStart();
    /**
     * Each axis of \p offset between the origin plus the tunnel's negative
     * and positive limits. An infinite axis has no limits; on a turret it
     * wraps into [0, 360).
     */
    glm::vec3 keepInTunnel(glm::vec3 offset) const;

    // END Off the track

private:
    MinigameType _type {MinigameType::None};
    bool _tsl {false};

    float _speed {100.0f};
    /** The speed the track plays at: the mean one over the last step. */
    float _trackSpeed {100.0f};
    float _minSpeed {100.0f};
    float _maxSpeed {100.0f};
    float _acceleration {0.0f};
    bool _trackPlaying {false};
    bool _trackHeld {false};

    glm::vec3 _offset {0.0f};
    glm::vec3 _origin {0.0f};
    glm::vec3 _tunnelPositive {0.0f};
    glm::vec3 _tunnelNegative {0.0f};
    glm::vec3 _tunnelInfinite {0.0f};
    float _lateralAcceleration {0.0f};
    float _lateralTopSpeed {0.0f};
    glm::vec3 _lateralVelocity {0.0f};
    float _jumpSpeed {0.0f};
};

/**
 * When a minigame's heartbeat scripts run: once a reference frame, whatever
 * the frame rate.
 */
class MinigameHeartbeat {
public:
    /** Seconds from one heartbeat to the next. */
    static constexpr float kPeriod = kReferenceFrameTime;

    /**
     * Most heartbeats a single update runs. A longer update, such as one after
     * a stall, loses the rest of its time rather than running the minigame on
     * unseen.
     */
    static constexpr int kMostPerUpdate = 15;

    void reset() { _remaining = kPeriod; }
    /** \p time, cut to what reaches at most kMostPerUpdate heartbeats. */
    float limit(float time) const { return std::min(time, _remaining + (kMostPerUpdate - 1) * kPeriod); }
    /**
     * Passes the time to the next heartbeat, and takes it off \p time. False if
     * \p time runs out before it.
     */
    bool pass(float &time);

private:
    /** Seconds to the next heartbeat. */
    float _remaining {kPeriod};
};

enum class MinigameActorKind {
    Player,
    Enemy,
    Obstacle
};

/**
 * Rate-of-fire gate for a single gun bank: the bank's time between shots. A
 * shot fired in the update it came due in counts from when it was due, so a
 * gun that keeps firing is as fast at any frame rate.
 */
class MinigameGunTimer {
public:
    explicit MinigameGunTimer(float rateOfFire = 0.0f) :
        _rateOfFire(rateOfFire) {
    }

    void update(float dt);

    bool ready() const { return _cooldown <= 0.0f; }

    /**
     * Consume the gate: returns false (and changes nothing) when still cooling
     * down, otherwise arms the cooldown and returns true.
     */
    bool tryFire();

    /** After a shot, whether the next was due in the same update too, and is taken. */
    bool catchUp();

    /** How long before the end of the last update the shot just taken was due. */
    float overdue() const { return _overdue; }

    /**
     * A new time between shots. A shot counting down within the old time is
     * brought forward, or put back, by the difference.
     */
    void setRateOfFire(float rateOfFire);

    float cooldown() const { return _cooldown; }
    float rateOfFire() const { return _rateOfFire; }

private:
    float _rateOfFire {0.0f};
    float _cooldown {0.0f};
    /** How long ago the cooldown ran out, at the end of the update it did in. */
    float _overdue {0.0f};
};

struct MinigameGunBank {
    /** The bank as authored, changed by scripts. */
    MinigameGunBankSpec spec;
    MinigameGunTimer timer;

    /** An authored value that the routines that set it would refuse is not taken. */
    explicit MinigameGunBank(MinigameGunBankSpec authored);
};

/** Scripts number a follower's gun banks by bank id. The bank with the id, or none. */
template <class Bank>
Bank *findMinigameGunBank(std::vector<Bank> &banks, int bankId) {
    for (auto &bank : banks) {
        if (static_cast<int>(bank.spec.bankId) == bankId) {
            return &bank;
        }
    }
    return nullptr;
}

/** One more than the highest bank id: the ids below it without a bank count too. */
template <class Bank>
int countMinigameGunBanks(const std::vector<Bank> &banks) {
    int count = 0;
    for (const auto &bank : banks) {
        count = glm::max(count, static_cast<int>(bank.spec.bankId) + 1);
    }
    return count;
}

/**
 * What scripts set of a follower's engine (0) or death (1) sound. The engine is
 * silent until a script sets its volume.
 */
struct MinigameSoundSettings {
    int volume {0};
    int frequency {0};
    int frequencyIsRandom {0};
};

/** A triangle. Its corners go counter-clockwise seen from its front. */
using MinigameFace = std::array<glm::vec3, 3>;

/**
 * One minigame object: the player, an enemy (follower) or an obstacle. The
 * state the scripts read and write lives here; objectId is the registered
 * game object the scripts see as OBJECT_SELF.
 */
struct MinigameActor {
    MinigameActorKind kind {MinigameActorKind::Enemy};
    uint32_t objectId {0};
    /** The name of the model of a follower's track, or of an obstacle's own. */
    std::string name;
    std::vector<MinigameModelSpec> models;
    MinigameScripts scripts;
    MinigameSoundSpec sounds;

    int hitPoints {100};
    int maxHitPoints {100};
    float sphereRadius {0.0f};
    float invincePeriod {0.0f};
    float invulnerableTime {0.0f};
    int bumpDamage {0};
    int numLoops {1};
    bool trigger {false};

    // Out of hit points. An OnDeath script may keep a dead one in play.
    bool dead {false};
    // In play: an enemy or an obstacle is in its list.
    bool listed {true};
    /** Seconds its death still plays, out of play. Its models leave the scene after them. */
    float deathTime {0.0f};

    MinigameTrack track;
    float trackTime {0.0f};
    glm::mat4 hook {1.0f};
    glm::vec3 position {0.0f};
    /** Where it was when the collisions were last checked. */
    glm::vec3 previousPosition {0.0f};

    uint32_t lastFollowerHit {0};
    uint32_t lastObstacleHit {0};
    int lastHPChange {0};
    int lastBulletHitDamage {0};
    int lastBulletHitTarget {0};
    uint32_t lastBulletHitShooter {0};
    std::string lastBulletHitPart;
    int lastBulletFiredDamage {0};
    int lastBulletFiredTarget {0};
    std::string lastEvent;
    std::string lastEventModelName;

    std::vector<MinigameGunBank> gunBanks;

    std::array<MinigameSoundSettings, 2> soundSettings;

    /** What a bike hits of an obstacle: its model's "hitbump" mesh. */
    std::vector<MinigameFace> hitbump;

    void setNumLoops(int loops) {
        if (minigameTakesLoops(kind == MinigameActorKind::Player, loops)) {
            numLoops = loops;
        }
    }

    bool follower() const { return kind != MinigameActorKind::Obstacle; }
    /** The bullet target bit a follower answers to: 1 the player, 2 an enemy. */
    int targetType() const { return kind == MinigameActorKind::Player ? 1 : 2; }
    bool invulnerable() const { return invulnerableTime > 0.0f; }
};

/**
 * Presentation of a minigame. The session calls it for the animations and
 * sounds the scripts ask for, the default death and gun fire. Only how long a
 * death plays feeds back into the simulation.
 */
class IMinigameView {
public:
    virtual ~IMinigameView() = default;

    virtual void playMinigameAnimation(const MinigameActor &actor,
                                       const std::string &name,
                                       bool looping,
                                       bool queue,
                                       bool overlay) {}
    virtual void removeMinigameAnimation(const MinigameActor &actor, const std::string &name) {}
    virtual void playMinigameSound(const MinigameActor &actor, const std::string &resRef, float gain) {}
    /** Plays the death of an actor, and returns for how many seconds. */
    virtual float onMinigameActorDied(const MinigameActor &actor) { return 0.0f; }
    virtual void setMinigameCameraClip(float nearClip, float farClip) {}
};

/**
 * What the session needs from the engine: script execution, plus the view.
 * The simulation itself has no engine or scene dependency.
 */
class IMinigameHost : public IMinigameView {
public:
    virtual void runScript(const std::string &resRef, uint32_t callerId) = 0;
};

/**
 * The minigame simulation: actors, player speed and steering, tracks,
 * collisions, hit points and the script slots. update() is one step.
 */
class MinigameSession {
public:
    /** An obstacle of the area's layout. */
    struct ObstaclePlacement {
        std::string name;
        std::string modelResRef;
        glm::vec3 position {0.0f};
        std::vector<MinigameFace> hitbump;
    };

    explicit MinigameSession(IMinigameHost &host) :
        _host(host) {
    }

    /**
     * Build the actors from the area data. The enemy tracks follow the order
     * of spec.enemies. The spec gives the scripts of the first obstacle with
     * each name. Object ids are assigned afterwards with setObjectId,
     * then start() runs the creation scripts.
     */
    void load(const MinigameSpec &spec,
              MinigameTrack playerTrack,
              std::vector<MinigameTrack> enemyTracks,
              std::vector<ObstaclePlacement> obstacles);

    void setObjectId(size_t actorIndex, uint32_t id) { _actors[actorIndex].objectId = id; }

    /**
     * The game's rules where KotOR and TSL differ, as in the bumps. Kept across
     * load().
     */
    void setTSL(bool tsl) { _motion.setTSL(tsl); }
    bool isTSL() const { return _motion.isTSL(); }

    /** Run the followers' OnCreate: the player first, then the enemies, each in play from its own on. */
    void start();

    /**
     * Moves the race on. It does so in steps that end at each heartbeat, when
     * the heartbeat scripts run and the collisions are checked, so a long update
     * runs the same race as many short ones.
     */
    void update(float dt, const MinigameInput &input);

    // Events (also used by the SWMG_ routines)

    /** A hit point change: stored as the last change, then OnDamage or the default. */
    void changeHitPoints(MinigameActor &actor, int delta);

    /** SWMG_OnDamage: apply the stored change. */
    void defaultDamage(MinigameActor &actor);

    /** Kill once: OnDeath or the default. */
    void kill(MinigameActor &actor);

    /** SWMG_OnDeath. */
    void defaultDeath(MinigameActor &actor);

    /** A bullet reached \p target: OnHitBullet or the default. */
    void bulletHit(MinigameActor &target, int damage, int targetType, uint32_t shooter, const std::string &part);

    /** SWMG_OnBulletHit. */
    void defaultBulletHit(MinigameActor &target);

    /** SWMG_OnObstacleHit: the default for the follower that hit an obstacle, which wrecks it in KotOR. */
    void defaultObstacleHit(MinigameActor &follower);

    /** SWMG_DestroyMiniGameObject: takes an obstacle out of play. */
    void removeObstacle(MinigameActor &obstacle);

    /** SWMG_SetFollowerPosition: the player stands still at the start of its track. */
    void returnToStart();

    /**
     * A model of an actor raised an animation event. The actor's OnAnimEvent
     * runs for a custom one, at the next heartbeat.
     */
    void queueAnimationEvent(size_t actorIndex, const std::string &modelName, const std::string &event);

    /** A gun bank of \p actor fired. */
    void gunFired(MinigameActor &actor, size_t bankIndex);

    void playAnimation(MinigameActor &actor, const std::string &name, bool looping, bool queue, bool overlay);
    void removeAnimation(MinigameActor &actor, const std::string &name);

    /** The player's motion, which the scripts read and set. */
    MinigamePlayerMotion &motion() { return _motion; }
    const MinigamePlayerMotion &motion() const { return _motion; }

    // Lookups

    MinigameActor *actorByObjectId(uint32_t id);
    MinigameActor *player();
    const MinigameActor *player() const;
    MinigameActor *enemy(int index);
    MinigameActor *obstacle(int index);
    /** The first with the name: an obstacle, the player or an enemy, in this order. */
    MinigameActor *findByName(const std::string &name);
    int enemyCount() const { return static_cast<int>(_enemyList.size()); }
    int obstacleCount() const { return static_cast<int>(_obstacleList.size()); }
    std::vector<MinigameActor> &actors() { return _actors; }
    const std::vector<MinigameActor> &actors() const { return _actors; }

    MinigameType type() const { return _motion.type(); }
    uint64_t tickCount() const { return _ticks; }
    float elapsed() const { return _elapsed; }

    const glm::vec3 &targetOffset() const { return _targetOffset; }

    /**
     * How far the swoop bike leans into its turn, -1 (full left) .. 1 (full
     * right), 0 when level. A plain value for the view to pose the bike; it
     * does not affect the simulation.
     */
    float lean() const { return _lean; }
    bool speedBlurEnabled() const { return _speedBlur; }
    float speedBlurRatio() const { return _speedBlurRatio; }
    float nearClip() const { return _nearClip; }
    float farClip() const { return _farClip; }

    void setSpeedBlur(bool enabled, float ratio) {
        _speedBlur = enabled;
        _speedBlurRatio = ratio;
    }
    /** The nearer of the two is the near clip. */
    void setCameraClip(float nearClip, float farClip);

    /** Slot scripts run so far (diagnostics and tests). */
    size_t scriptsRun() const { return _scriptsRun; }

private:
    IMinigameHost &_host;

    MinigamePlayerMotion _motion;
    /** The player as the area sets it. */
    MinigamePlayerSpec _playerSpec;
    MinigameHeartbeat _heartbeat;
    std::vector<MinigameActor> _actors;

    // A custom animation event, waiting for the next heartbeat.
    struct PendingAnimationEvent {
        size_t actorIndex {0};
        std::string modelName;
        std::string tag;
    };
    std::vector<PendingAnimationEvent> _pendingAnimationEvents;

    std::vector<size_t> _enemyList;
    std::vector<size_t> _obstacleList;

    MinigameMouseSpec _mouse;
    bool _useInertia {false};
    bool _doBumping {false};
    /** The axis of the bike a KotOR bump does not push along, 1 X, 2 Y and 3 Z; 0 is none. */
    uint32_t _bumpPlane {0};
    bool _speedBlur {false};
    float _speedBlurRatio {0.0f};
    float _nearClip {0.0f};
    float _farClip {0.0f};

    glm::vec3 _targetOffset {0.0f};
    float _lean {0.0f};

    uint64_t _ticks {0};
    float _elapsed {0.0f};
    size_t _scriptsRun {0};
    bool _started {false};

    bool runScriptSlot(MinigameActor &actor, MinigameSlot slot);
    /** Moves the player and the enemies. */
    void move(float dt, const MinigameInput &input);
    void runAnimationEvents();
    /** Queues the events of the actor's track between two times, either way: not at the first, but at the second. */
    void queueTrackEvents(const MinigameActor &actor, float from, float to);
    void updatePlayerMotion(float dt, const MinigameInput &input);
    void steerPlayer(float dt, const MinigameInput &input, float drift);
    void updateLean(float dt, float steer);
    /**
     * Plays "damage" on an actor, and then an enemy's idle loop again. The
     * view holds the player's pose, which follows its lean.
     */
    void playHit(MinigameActor &actor);
    void updateJump(float dt);
    /**
     * Plays \p time seconds of the actor's track, and its loops. A track that
     * goes round plays on from its other end, which is the previous position
     * then: the actor does not move across the course to get there.
     */
    void advanceTrack(MinigameActor &actor, float time);
    void placeActor(MinigameActor &actor);
    /** Where the actor is with its track's hook at \p hook. */
    glm::vec3 positionAt(const MinigameActor &actor, const glm::mat4 &hook) const;
    void runHeartbeats();
    void updatePlayerGuns(float dt, bool press);
    void collide();
    void collideObstacles();
    bool hitsHitbump(const MinigameActor &bike, const MinigameActor &obstacle) const;
    void collideFollowers();
    void unlist(MinigameActor &actor);
};

/**
 * How close two points come that move at once, one from \p p0 to \p p1 and the
 * other from \p q0 to \p q1.
 */
float minigameClosestApproach(const glm::vec3 &p0, const glm::vec3 &p1, const glm::vec3 &q0, const glm::vec3 &q1);

/**
 * How far apart two paths come, one from \p p0 to \p p1 and the other from
 * \p q0 to \p q1: the gap between their closest points along its widest axis.
 * A second path that goes nowhere is measured from the start of the first.
 */
float minigamePathSeparation(const glm::vec3 &p0, const glm::vec3 &p1, const glm::vec3 &q0, const glm::vec3 &q1);

/** How much of a movement is done when it goes through a face from its front, 0 to 1; none if it does not. */
std::optional<float> minigameFaceHit(const glm::vec3 &from, const glm::vec3 &to, const MinigameFace &face);

} // namespace game

} // namespace reone
