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

#include "reone/game/minigame.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include <boost/algorithm/string.hpp>

#include "reone/audio/types.h"
#include "reone/game/types.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/types.h"
#include "reone/resource/parser/gff/are.h"

namespace reone {

namespace game {

namespace {

template <class TModels>
std::vector<MinigameModelSpec> parseModels(const TModels &models) {
    std::vector<MinigameModelSpec> result;
    for (const auto &m : models) {
        if (m.Model.empty()) {
            continue;
        }
        MinigameModelSpec spec;
        spec.resRef = m.Model;
        spec.rotating = m.RotatingModel != 0;
        result.push_back(std::move(spec));
    }
    return result;
}

template <class TBullet>
MinigameBulletSpec parseBullet(const TBullet &bullet) {
    MinigameBulletSpec spec;
    spec.modelResRef = bullet.Bullet_Model;
    spec.collisionSound = bullet.Collision_Sound;
    spec.damage = bullet.Damage;
    spec.lifespan = bullet.Lifespan;
    spec.rateOfFire = bullet.Rate_Of_Fire;
    spec.speed = bullet.Speed;
    spec.targetType = bullet.Target_Type;
    return spec;
}

template <class TBank>
MinigameGunBankSpec parseGunBank(const TBank &bank) {
    MinigameGunBankSpec spec;
    spec.bankId = bank.BankID;
    spec.gunModelResRef = bank.Gun_Model;
    spec.fireSound = bank.Fire_Sound;
    spec.bullet = parseBullet(bank.Bullet);
    return spec;
}

// A bank without a gun or a bullet is not there, nor one whose number another
// has already.
void addGunBank(std::vector<MinigameGunBankSpec> &banks, MinigameGunBankSpec bank) {
    const bool taken = std::any_of(banks.begin(), banks.end(), [&bank](const auto &other) {
        return other.bankId == bank.bankId;
    });
    if (taken || static_cast<int>(bank.bankId) < 0 || bank.gunModelResRef.empty() || bank.bullet.modelResRef.empty()) {
        return;
    }
    banks.push_back(std::move(bank));
}

template <class TScripts>
MinigameFollowerScriptSpec parseFollowerScripts(const TScripts &scripts) {
    MinigameFollowerScriptSpec spec;
    spec.onCreate = scripts.OnCreate;
    spec.onHitBullet = scripts.OnHitBullet;
    spec.onHitFollower = scripts.OnHitFollower;
    spec.onAnimEvent = scripts.OnAnimEvent;
    spec.onHeartbeat = scripts.OnHeartbeat;
    spec.onDamage = scripts.OnDamage;
    spec.onDeath = scripts.OnDeath;
    spec.onFire = scripts.OnFire;
    spec.onHitObstacle = scripts.OnHitObstacle;
    spec.onTrackLoop = scripts.OnTrackLoop;
    spec.onAccelerate = scripts.OnAccelerate;
    spec.onBrake = scripts.OnBrake;
    spec.onHitWorld = scripts.OnHitWorld;
    return spec;
}

} // namespace

const char *minigameSlotName(MinigameSlot slot) {
    switch (slot) {
    case MinigameSlot::OnCreate:
        return "OnCreate";
    case MinigameSlot::OnHitBullet:
        return "OnHitBullet";
    case MinigameSlot::OnHitFollower:
        return "OnHitFollower";
    case MinigameSlot::OnAnimEvent:
        return "OnAnimEvent";
    case MinigameSlot::OnHeartbeat:
        return "OnHeartbeat";
    case MinigameSlot::OnDamage:
        return "OnDamage";
    case MinigameSlot::OnDeath:
        return "OnDeath";
    case MinigameSlot::OnFire:
        return "OnFire";
    case MinigameSlot::OnHitObstacle:
        return "OnHitObstacle";
    case MinigameSlot::OnTrackLoop:
        return "OnTrackLoop";
    case MinigameSlot::OnAccelerate:
        return "OnAccelerate";
    case MinigameSlot::OnBrake:
        return "OnBrake";
    case MinigameSlot::OnHitWorld:
        return "OnHitWorld";
    default:
        return "?";
    }
}

MinigameScripts minigameScripts(const MinigameFollowerScriptSpec &spec) {
    MinigameScripts scripts;
    scripts[static_cast<size_t>(MinigameSlot::OnCreate)] = spec.onCreate;
    scripts[static_cast<size_t>(MinigameSlot::OnHitBullet)] = spec.onHitBullet;
    scripts[static_cast<size_t>(MinigameSlot::OnHitFollower)] = spec.onHitFollower;
    scripts[static_cast<size_t>(MinigameSlot::OnAnimEvent)] = spec.onAnimEvent;
    scripts[static_cast<size_t>(MinigameSlot::OnHeartbeat)] = spec.onHeartbeat;
    scripts[static_cast<size_t>(MinigameSlot::OnDamage)] = spec.onDamage;
    scripts[static_cast<size_t>(MinigameSlot::OnDeath)] = spec.onDeath;
    scripts[static_cast<size_t>(MinigameSlot::OnFire)] = spec.onFire;
    scripts[static_cast<size_t>(MinigameSlot::OnHitObstacle)] = spec.onHitObstacle;
    scripts[static_cast<size_t>(MinigameSlot::OnTrackLoop)] = spec.onTrackLoop;
    scripts[static_cast<size_t>(MinigameSlot::OnAccelerate)] = spec.onAccelerate;
    scripts[static_cast<size_t>(MinigameSlot::OnBrake)] = spec.onBrake;
    scripts[static_cast<size_t>(MinigameSlot::OnHitWorld)] = spec.onHitWorld;
    return scripts;
}

MinigameScripts minigameScripts(const MinigameObstacleScriptSpec &spec) {
    MinigameScripts scripts;
    scripts[static_cast<size_t>(MinigameSlot::OnCreate)] = spec.onCreate;
    scripts[static_cast<size_t>(MinigameSlot::OnHitBullet)] = spec.onHitBullet;
    scripts[static_cast<size_t>(MinigameSlot::OnHitFollower)] = spec.onHitFollower;
    scripts[static_cast<size_t>(MinigameSlot::OnAnimEvent)] = spec.onAnimEvent;
    scripts[static_cast<size_t>(MinigameSlot::OnHeartbeat)] = spec.onHeartbeat;
    return scripts;
}

float minigameAccelerationPerSecond(float minimumSpeed, float maximumSpeed, float accelSecs) {
    if (accelSecs == 0.0f) {
        return maximumSpeed - minimumSpeed;
    }
    if (accelSecs < 0.0f) {
        return -1.0f;
    }
    return (maximumSpeed - minimumSpeed) / accelSecs;
}

bool minigameTakesLoops(bool player, int loops) {
    return loops == -1 || loops == 1 || (player && loops > 1);
}

int minigameSoundGroup(bool player) {
    return player ? kDefaultSoundGroup : kMinigameEnemySoundGroup;
}

float minigameDeathSoundGain(const std::string &resRef) {
    return boost::iequals(resRef, "mgs_accelpad") ? 1.0f : 100.0f / audio::kMaxVolume;
}

float minigameEngineGainScale(int volume) {
    const float level = glm::clamp(volume / static_cast<float>(audio::kMaxVolume), 0.0f, 1.0f);
    return std::pow(level, audio::kPositionalGainExponent);
}

std::optional<MinigameSpec> parseMinigameSpec(const resource::generated::ARE &are) {
    if (are.MiniGame.Type == 0) {
        return std::nullopt;
    }
    MinigameSpec spec;
    spec.type = minigameTypeFromUint(are.MiniGame.Type);
    spec.cameraViewAngle = are.MiniGame.CameraViewAngle;
    spec.nearClip = are.MiniGame.Near_Clip;
    spec.farClip = are.MiniGame.Far_Clip;
    spec.lateralAccel = are.MiniGame.LateralAccel;
    spec.movementPerSec = are.MiniGame.MovementPerSec;
    spec.useInertia = are.MiniGame.UseInertia != 0;
    spec.bumpPlane = are.MiniGame.Bump_Plane;
    spec.doBumping = are.MiniGame.DoBumping != 0;
    spec.music = are.MiniGame.Music;
    // A binding beyond the three axes binds none.
    spec.mouse.axisX = are.MiniGame.Mouse.AxisX <= 3 ? are.MiniGame.Mouse.AxisX : 0;
    spec.mouse.axisY = are.MiniGame.Mouse.AxisY <= 3 ? are.MiniGame.Mouse.AxisY : 0;
    spec.mouse.flipAxisX = are.MiniGame.Mouse.FlipAxisX != 0;
    spec.mouse.flipAxisY = are.MiniGame.Mouse.FlipAxisY != 0;

    const auto &src = are.MiniGame.Player;
    spec.player.cameraResRef = src.Camera;
    spec.player.trackResRef = src.Track;
    spec.player.minimumSpeed = src.Minimum_Speed;
    spec.player.maximumSpeed = src.Maximum_Speed;
    spec.player.accelSecs = src.Accel_Secs;
    spec.player.accelPerSecond = minigameAccelerationPerSecond(src.Minimum_Speed, src.Maximum_Speed, src.Accel_Secs);
    spec.player.sphereRadius = src.Sphere_Radius;
    spec.player.hitPoints = src.Hit_Points;
    spec.player.maxHitPoints = src.Max_HPs;
    spec.player.invincePeriod = src.Invince_Period;
    spec.player.bumpDamage = src.Bump_Damage;
    spec.player.numLoops = src.Num_Loops;
    spec.player.cameraRotate = src.CameraRotate != 0;
    spec.player.sounds.death = src.Sounds.Death;
    spec.player.sounds.engine = src.Sounds.Engine;
    spec.player.startOffset = glm::vec3(src.Start_Offset_X, src.Start_Offset_Y, src.Start_Offset_Z);
    spec.player.targetOffset = glm::vec3(src.Target_Offset_X, src.Target_Offset_Y, src.Target_Offset_Z);
    spec.player.tunnelXPos = src.TunnelXPos;
    spec.player.tunnelXNeg = src.TunnelXNeg;
    spec.player.tunnelYPos = src.TunnelYPos;
    spec.player.tunnelYNeg = src.TunnelYNeg;
    spec.player.tunnelZPos = src.TunnelZPos;
    spec.player.tunnelZNeg = src.TunnelZNeg;
    spec.player.tunnelInfinite = src.TunnelInfinite;
    spec.player.scripts = parseFollowerScripts(src.Scripts);
    spec.player.models = parseModels(src.Models);
    for (const auto &b : src.Gun_Banks) {
        addGunBank(spec.player.gunBanks, parseGunBank(b));
    }

    std::set<std::string> seenTracks;
    auto addTrack = [&](const std::string &ref) {
        if (!ref.empty() && seenTracks.insert(ref).second) {
            spec.trackResRefs.push_back(ref);
        }
    };
    addTrack(src.Track);

    for (const auto &e : are.MiniGame.Enemies) {
        MinigameEnemySpec enemy;
        enemy.models = parseModels(e.Models);
        // An enemy without a track is not there. One without models still is,
        // and still counts among those that scripts ask for by number.
        if (e.Track.empty()) {
            continue;
        }
        enemy.trackResRef = e.Track;
        enemy.hitPoints = e.Hit_Points;
        enemy.maxHitPoints = e.Max_HPs;
        enemy.sphereRadius = e.Sphere_Radius;
        enemy.invincePeriod = e.Invince_Period;
        enemy.bumpDamage = e.Bump_Damage;
        enemy.numLoops = e.Num_Loops;
        enemy.trigger = e.Trigger != 0;
        enemy.sounds.death = e.Sounds.Death;
        enemy.sounds.engine = e.Sounds.Engine;
        enemy.scripts = parseFollowerScripts(e.Scripts);
        enemy.onCreate = e.Scripts.OnCreate;
        for (const auto &b : e.Gun_Banks) {
            auto bank = parseGunBank(b);
            bank.horizSpread = b.Horiz_Spread;
            bank.vertSpread = b.Vert_Spread;
            bank.inaccuracy = b.Inaccuracy;
            bank.sensingRadius = b.Sensing_Radius;
            addGunBank(enemy.gunBanks, std::move(bank));
        }
        spec.enemies.push_back(std::move(enemy));
        addTrack(e.Track);
    }

    for (const auto &o : are.MiniGame.Obstacles) {
        MinigameObstacleSpec obs;
        obs.name = o.Name;
        obs.scripts.onCreate = o.Scripts.OnCreate;
        obs.scripts.onHitBullet = o.Scripts.OnHitBullet;
        obs.scripts.onHitFollower = o.Scripts.OnHitFollower;
        obs.scripts.onAnimEvent = o.Scripts.OnAnimEvent;
        obs.scripts.onHeartbeat = o.Scripts.OnHeartbeat;
        spec.obstacles.push_back(std::move(obs));
    }

    return spec;
}

MinigameTrack::MinigameTrack(const glm::vec3 &position,
                             const glm::mat4 &parent,
                             glm::vec3 restPosition,
                             glm::quat restOrientation,
                             graphics::KeyframeTrack<glm::vec3> positions,
                             graphics::KeyframeTrack<glm::quat> orientations,
                             float length,
                             std::vector<graphics::Animation::Event> events,
                             std::string modelName) :
    _base(glm::translate(position) * parent),
    _restPosition(restPosition),
    _restOrientation(restOrientation),
    _positions(std::move(positions)),
    _orientations(std::move(orientations)),
    _length(length),
    _events(std::move(events)),
    _modelName(std::move(modelName)) {
    _positions.update();
    _orientations.update();
}

MinigameTrack MinigameTrack::fixed(const glm::vec3 &position) {
    return MinigameTrack(position, glm::mat4(1.0f), glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), {}, {}, 0.0f);
}

glm::mat4 MinigameTrack::hookAt(float time) const {
    glm::vec3 offset(0.0f);
    _positions.valueAtTime(time, offset);
    glm::quat orientation(_restOrientation);
    _orientations.valueAtTime(time, orientation);
    return _base * glm::translate(_restPosition + offset) * glm::mat4_cast(orientation);
}

std::optional<MinigameTrack> buildMinigameTrack(const graphics::Model &model, const glm::vec3 &placement) {
    auto hook = model.getNodeByNameRecursive("modelhook");
    if (!hook) {
        return std::nullopt;
    }
    glm::mat4 parent(1.0f);
    if (hook->parent()) {
        parent = hook->parent()->absoluteTransform();
    }
    graphics::KeyframeTrack<glm::vec3> positions;
    graphics::KeyframeTrack<glm::quat> orientations;
    float length = 0.0f;
    std::vector<graphics::Animation::Event> events;
    if (auto anim = model.getAnimation("track")) {
        const auto &tree = anim->tree();
        const auto animHook = std::ranges::find(tree.nodes(), hook->number(), &graphics::AnimationTree::Node::number);
        if (animHook != tree.nodes().end()) {
            length = anim->length();
            events = anim->events();
            if (auto *track = tree.findTrack<glm::vec3>(*animHook, graphics::ControllerTypes::position)) {
                positions = graphics::KeyframeTrack(tree.keys<glm::vec3>(*track));
            }
            if (auto *track = tree.findTrack<glm::quat>(*animHook, graphics::ControllerTypes::orientation)) {
                orientations = graphics::KeyframeTrack(tree.keys<glm::quat>(*track));
            }
        }
    }
    return MinigameTrack(placement, parent, hook->restPosition(), hook->restOrientation(),
                         std::move(positions), std::move(orientations), length,
                         std::move(events), model.name());
}

std::optional<std::string> minigameCustomEvent(const std::string &event) {
    static const std::string kPrefix("custom_");
    if (!boost::istarts_with(event, kPrefix)) {
        return std::nullopt;
    }
    return event.substr(kPrefix.size());
}

namespace {

// The top lateral speed where the area gives none: a swoop bike's in units per
// second, a turret's in degrees per second.
constexpr float kDefaultSwoopMovementPerSec = 6.0f;
constexpr float kDefaultTurretMovementPerSec = 90.0f;

constexpr float kTunnelWallTolerance = 0.01f;

// How far beyond touching a bump pushes the bike from the racer it ran into.
constexpr float kBumpClearance = 0.1f;
constexpr float kBumpClearanceTSL = 1.1f;

constexpr float kBumpCentreTolerance = 0.001f;

// How far outside a face a movement still goes through it, of the face's height
// over the edge.
constexpr float kFaceEdgeTolerance = 0.0001f;

// Below this two paths count as parallel, and a closest point as at the start
// of its path.
constexpr float kPathTolerance = 1e-8f;

} // namespace

// Geometry

float minigameClosestApproach(const glm::vec3 &p0, const glm::vec3 &p1, const glm::vec3 &q0, const glm::vec3 &q1) {
    const glm::vec3 from = p0 - q0;
    const glm::vec3 movement = (p1 - q1) - from;
    const float length2 = glm::dot(movement, movement);
    const float time = length2 > 0.0f ? glm::clamp(-glm::dot(from, movement) / length2, 0.0f, 1.0f) : 0.0f;
    return glm::length(from + time * movement);
}

float minigamePathSeparation(const glm::vec3 &p0, const glm::vec3 &p1, const glm::vec3 &q0, const glm::vec3 &q1) {
    const glm::vec3 u = p1 - p0;
    const glm::vec3 v = q1 - q0;
    const glm::vec3 w = p0 - q0;
    const float uu = glm::dot(u, u);
    const float uv = glm::dot(u, v);
    const float vv = glm::dot(v, v);
    const float uw = glm::dot(u, w);
    const float vw = glm::dot(v, w);
    const float det = uu * vv - uv * uv;

    // The closest points are sNum / sDen of the way along the first path and
    // tNum / tDen along the second. Parallel paths start from the first one's
    // start.
    float sNum = 0.0f;
    float sDen = 1.0f;
    float tNum = vw;
    float tDen = vv;
    if (det >= kPathTolerance) {
        sNum = uv * vw - vv * uw;
        sDen = det;
        if (sNum < 0.0f) {
            sNum = 0.0f;
        } else if (sNum > sDen) {
            sNum = sDen;
            tNum = vw + uv;
        } else {
            tNum = uu * vw - uv * uw;
            tDen = det;
        }
    }
    // Past an end of the second path, the first path's point closest to that end.
    auto closestTo = [&](float along) {
        if (along < 0.0f) {
            sNum = 0.0f;
        } else if (along > uu) {
            sNum = sDen;
        } else {
            sNum = along;
            sDen = uu;
        }
    };
    if (tNum < 0.0f) {
        tNum = 0.0f;
        closestTo(-uw);
    } else if (tNum > tDen) {
        tNum = tDen;
        closestTo(uv - uw);
    }
    const float s = glm::abs(sNum) < kPathTolerance ? 0.0f : sNum / sDen;
    const float t = glm::abs(tNum) < kPathTolerance ? 0.0f : tNum / tDen;
    const glm::vec3 gap = glm::abs(w + s * u - t * v);
    return glm::max(gap.x, glm::max(gap.y, gap.z));
}

std::optional<float> minigameFaceHit(const glm::vec3 &from, const glm::vec3 &to, const MinigameFace &face) {
    const glm::vec3 normal = glm::cross(face[1] - face[0], face[2] - face[0]);
    const float start = glm::dot(normal, from - face[0]);
    const float end = glm::dot(normal, to - face[0]);
    // From on the face's plane counts, along it does not.
    if (start < 0.0f || end > 0.0f || start == end) {
        return std::nullopt;
    }
    const float done = start / (start - end);
    const glm::vec3 point = glm::mix(from, to, done);
    // A movement through the edge of two faces goes through one of them.
    const float tolerance = kFaceEdgeTolerance * glm::dot(normal, normal);
    for (size_t i = 0; i < face.size(); ++i) {
        const glm::vec3 &corner = face[i];
        const glm::vec3 edge = face[(i + 1) % face.size()] - corner;
        if (glm::dot(glm::cross(edge, point - corner), normal) < -tolerance) {
            return std::nullopt;
        }
    }
    return done;
}

float minigameCurveDrift(const glm::mat4 &previousHook, const glm::mat4 &hook, float dt) {
    if (dt <= 0.0f) {
        return 0.0f;
    }
    // The hook's X axis is the steering axis and its Z axis is up: the turn
    // is the angle the X axis swept about Z. A left turn is positive, and
    // its outside is +X.
    glm::vec3 x0 = glm::vec3(previousHook[0]);
    glm::vec3 x1 = glm::vec3(hook[0]);
    glm::vec3 up = glm::vec3(hook[2]);
    if (glm::length(x0) < 1e-6f || glm::length(x1) < 1e-6f || glm::length(up) < 1e-6f) {
        return 0.0f;
    }
    x0 = glm::normalize(x0);
    x1 = glm::normalize(x1);
    up = glm::normalize(up);
    float turn = std::atan2(glm::dot(glm::cross(x0, x1), up), glm::dot(x0, x1));
    float forward = glm::length(glm::vec3(hook[3]) - glm::vec3(previousHook[3])) / dt;
    return kMinigameCurveDrift * forward * turn / dt;
}

// Player motion

MinigamePlayerMotion::MinigamePlayerMotion(const MinigameSpec &spec, bool tsl) :
    _type(spec.type),
    _tsl(tsl),
    _lateralTopSpeed(spec.movementPerSec) {
    setLateralAcceleration(spec.lateralAccel);
    if (_lateralTopSpeed <= 0.0f) {
        _lateralTopSpeed = _type == MinigameType::Turret ? kDefaultTurretMovementPerSec : kDefaultSwoopMovementPerSec;
    }
}

void MinigamePlayerMotion::loadPlayer(const MinigamePlayerSpec &player) {
    setMinSpeed(player.minimumSpeed);
    setMaxSpeed(player.maximumSpeed);
    setAcceleration(player.accelPerSecond);
    _tunnelPositive = glm::vec3(player.tunnelXPos, player.tunnelYPos, player.tunnelZPos);
    _tunnelNegative = glm::vec3(player.tunnelXNeg, player.tunnelYNeg, player.tunnelZNeg);
    _tunnelInfinite = player.tunnelInfinite;
    setOrigin(player.startOffset);
}

void MinigamePlayerMotion::setSpeed(float speed) {
    _speed = speed;
    _trackSpeed = speed;
    _trackHeld = false;
}

void MinigamePlayerMotion::setMinSpeed(float speed) {
    if (_tsl || speed >= 0.0f) {
        _minSpeed = speed;
    }
}

void MinigamePlayerMotion::setMaxSpeed(float speed) {
    if (speed >= 0.0f) {
        _maxSpeed = speed;
    }
}

void MinigamePlayerMotion::setAcceleration(float acceleration) {
    if (acceleration >= 0.0f) {
        _acceleration = acceleration;
    }
}

void MinigamePlayerMotion::accelerate(float dt) {
    _trackSpeed = _speed;
    if (_speed != _maxSpeed) {
        const float remaining = _maxSpeed - _speed;
        const float step = _acceleration * dt;
        if (step < glm::abs(remaining)) {
            const float change = glm::sign(remaining) * step;
            setSpeed(_speed + change);
            _trackSpeed = _speed - 0.5f * change;
        } else {
            // It reaches the maximum after this share of the step.
            const float share = glm::abs(remaining) / step;
            setSpeed(_maxSpeed);
            _trackSpeed = _maxSpeed - 0.5f * share * remaining;
        }
    }
}

void MinigamePlayerMotion::setOrigin(const glm::vec3 &origin) {
    _origin = origin;
    if (!_trackPlaying) {
        _offset = origin;
    }
}

void MinigamePlayerMotion::steer(int axis, float input, float push, float dt) {
    const double step = dt;
    const double velocity = _lateralVelocity[axis];
    const double acceleration = _lateralAcceleration * input + push;
    const double rate = _lateralAcceleration / _lateralTopSpeed;
    glm::vec3 moved = _offset;
    if (rate == 0.0) {
        _lateralVelocity[axis] = static_cast<float>(velocity + acceleration * step);
        moved[axis] += static_cast<float>((velocity + 0.5 * acceleration * step) * step);
    } else {
        const double damped = -std::expm1(-rate * step) / rate;
        _lateralVelocity[axis] = static_cast<float>(velocity + (acceleration - rate * velocity) * damped);
        moved[axis] += static_cast<float>(velocity * damped + acceleration * (step - damped) / rate);
    }
    setOffset(moved);
    if (_tunnelInfinite[axis] == 0.0f && _offset[axis] != moved[axis]) {
        _lateralVelocity[axis] = 0.0f;
    }
}

void MinigamePlayerMotion::applyForce(const glm::vec3 &force) {
    _jumpSpeed = force.z;
    _lateralVelocity.x = force.x;
    setLateralAcceleration(glm::abs(force.x));
}

void MinigamePlayerMotion::stopAtStart() {
    _trackHeld = true;
    _lateralVelocity = glm::vec3(0.0f);
    _lateralAcceleration = 0.0f;
    _jumpSpeed = 0.0f;
    setOffset(glm::vec3(0.0f));
}

glm::vec3 MinigamePlayerMotion::keepInTunnel(glm::vec3 offset) const {
    for (int axis = 0; axis < 3; ++axis) {
        if (_tunnelInfinite[axis] == 0.0f) {
            const float high = _origin[axis] + _tunnelPositive[axis];
            const float low = _origin[axis] + _tunnelNegative[axis];
            if (offset[axis] > high) {
                offset[axis] = high;
            } else if (offset[axis] < low) {
                offset[axis] = low;
            }
        } else if (_type == MinigameType::Turret) {
            const float wrapped = std::fmod(offset[axis], 360.0f);
            offset[axis] = wrapped < 0.0f ? wrapped + 360.0f : wrapped;
        }
    }
    return offset;
}

// Heartbeat

bool MinigameHeartbeat::pass(float &time) {
    if (time < _remaining) {
        _remaining -= time;
        time = 0.0f;
        return false;
    }
    time -= _remaining;
    _remaining = kPeriod;
    return true;
}

// Guns

void MinigameGunTimer::update(float dt) {
    if (_cooldown <= 0.0f) {
        _overdue = 0.0f;
        return;
    }
    // A shot since the last update was due that much earlier.
    const float remaining = _cooldown - dt - _overdue;
    _cooldown = glm::max(0.0f, remaining);
    _overdue = glm::max(0.0f, -remaining);
}

bool MinigameGunTimer::tryFire() {
    if (_cooldown > 0.0f) {
        return false;
    }
    _cooldown = _rateOfFire;
    return true;
}

bool MinigameGunTimer::catchUp() {
    if (_rateOfFire <= 0.0f || _overdue < _rateOfFire) {
        return false;
    }
    _overdue -= _rateOfFire;
    return true;
}

void MinigameGunTimer::setRateOfFire(float rateOfFire) {
    if (_cooldown > 0.0f && _cooldown < _rateOfFire) {
        _cooldown -= _rateOfFire - rateOfFire;
    }
    _rateOfFire = rateOfFire;
}

MinigameGunBank::MinigameGunBank(MinigameGunBankSpec authored) :
    spec(std::move(authored)) {
    auto &bullet = spec.bullet;
    bullet.speed = glm::max(0.0f, bullet.speed);
    bullet.rateOfFire = glm::max(0.0f, bullet.rateOfFire);
    bullet.lifespan = glm::max(0.0f, bullet.lifespan);
    if ((bullet.targetType & ~3u) != 0) {
        bullet.targetType = 0;
    }
    for (float *spread : {&spec.horizSpread, &spec.vertSpread}) {
        if (*spread < 0.0f && *spread != -1.0f) {
            *spread = 0.0f;
        }
    }
    spec.sensingRadius = glm::max(0.0f, spec.sensingRadius);
    spec.inaccuracy = glm::max(0.0f, spec.inaccuracy);
    timer = MinigameGunTimer(bullet.rateOfFire);
}

// Session

void MinigameSession::load(const MinigameSpec &spec,
                           MinigameTrack playerTrack,
                           std::vector<MinigameTrack> enemyTracks,
                           std::vector<ObstaclePlacement> obstacles) {
    _actors.clear();
    _enemyList.clear();
    _obstacleList.clear();
    _ticks = 0;
    _elapsed = 0.0f;
    _scriptsRun = 0;
    _started = false;
    _heartbeat.reset();
    _pendingAnimationEvents.clear();
    _lean = 0.0f;

    _motion = MinigamePlayerMotion(spec, isTSL());
    _motion.setOrigin(spec.player.startOffset);
    _playerSpec = spec.player;
    _mouse = spec.mouse;
    _useInertia = spec.useInertia;
    _doBumping = spec.doBumping;
    _bumpPlane = !isTSL() && spec.bumpPlane <= 3 ? spec.bumpPlane : 0;
    _nearClip = spec.nearClip;
    _farClip = spec.farClip;
    _speedBlur = false;
    _speedBlurRatio = 0.0f;

    auto applyFollower = [](MinigameActor &actor,
                            uint32_t hitPoints,
                            uint32_t maxHitPoints,
                            float sphereRadius,
                            float invincePeriod,
                            int bumpDamage,
                            int numLoops) {
        // The follower setters keep their defaults for out-of-range values.
        if (static_cast<int>(hitPoints) > 0) {
            actor.hitPoints = static_cast<int>(hitPoints);
        }
        if (static_cast<int>(maxHitPoints) > 0) {
            actor.maxHitPoints = static_cast<int>(maxHitPoints);
        }
        if (sphereRadius >= 0.0f) {
            actor.sphereRadius = sphereRadius;
        }
        if (invincePeriod >= 0.0f) {
            actor.invincePeriod = invincePeriod;
        }
        actor.bumpDamage = bumpDamage;
        actor.setNumLoops(numLoops);
    };

    // Player
    MinigameActor player;
    player.kind = MinigameActorKind::Player;
    player.models = spec.player.models;
    player.scripts = minigameScripts(spec.player.scripts);
    player.sounds = spec.player.sounds;
    applyFollower(player, spec.player.hitPoints, spec.player.maxHitPoints, spec.player.sphereRadius,
                  spec.player.invincePeriod, spec.player.bumpDamage, spec.player.numLoops);
    for (const auto &bank : spec.player.gunBanks) {
        player.gunBanks.emplace_back(bank);
    }
    player.track = std::move(playerTrack);
    player.name = player.track.modelName();
    _actors.push_back(std::move(player));

    _targetOffset = spec.player.targetOffset;

    // Enemies
    for (size_t i = 0; i < spec.enemies.size(); ++i) {
        const auto &enemySpec = spec.enemies[i];
        MinigameActor enemy;
        enemy.kind = MinigameActorKind::Enemy;
        enemy.models = enemySpec.models;
        enemy.scripts = minigameScripts(enemySpec.scripts);
        enemy.sounds = enemySpec.sounds;
        enemy.trigger = enemySpec.trigger;
        applyFollower(enemy, enemySpec.hitPoints, enemySpec.maxHitPoints, enemySpec.sphereRadius,
                      enemySpec.invincePeriod, enemySpec.bumpDamage, enemySpec.numLoops);
        for (const auto &bank : enemySpec.gunBanks) {
            enemy.gunBanks.emplace_back(bank);
        }
        if (i < enemyTracks.size()) {
            enemy.track = std::move(enemyTracks[i]);
            enemy.name = enemy.track.modelName();
        }
        _enemyList.push_back(_actors.size());
        _actors.push_back(std::move(enemy));
    }

    // Obstacles
    for (const auto &placement : obstacles) {
        MinigameActor obstacle;
        obstacle.kind = MinigameActorKind::Obstacle;
        obstacle.name = placement.name;
        obstacle.models.push_back({placement.modelResRef});
        obstacle.track = MinigameTrack::fixed(placement.position);
        obstacle.hitbump = placement.hitbump;
        _obstacleList.push_back(_actors.size());
        _actors.push_back(std::move(obstacle));
    }
    for (const auto &obstacleSpec : spec.obstacles) {
        auto named = std::find_if(_obstacleList.begin(), _obstacleList.end(), [&](size_t index) {
            return boost::iequals(_actors[index].name, obstacleSpec.name);
        });
        if (named != _obstacleList.end()) {
            _actors[*named].scripts = minigameScripts(obstacleSpec.scripts);
        }
    }

    for (auto &actor : _actors) {
        placeActor(actor);
        actor.previousPosition = actor.position;
    }
}

void MinigameSession::start() {
    if (_started || _actors.empty()) {
        return;
    }
    _started = true;
    // The player is made first, then the enemies in file order. A creation script
    // finds only those made so far. An obstacle's does not run.
    const auto enemies = std::exchange(_enemyList, {});
    for (size_t index : enemies) {
        _actors[index].listed = false;
    }
    runScriptSlot(_actors.front(), MinigameSlot::OnCreate);
    // The area's speeds, origin and tunnel come after the player's creation
    // script, and replace what it set of them.
    _motion.loadPlayer(_playerSpec);
    for (size_t index : enemies) {
        auto &enemy = _actors[index];
        enemy.listed = true;
        _enemyList.push_back(index);
        // Its creation script runs before it is known to be a trigger.
        const bool trigger = std::exchange(enemy.trigger, false);
        runScriptSlot(enemy, MinigameSlot::OnCreate);
        enemy.trigger = trigger;
    }
    _motion.setTrackPlaying(true);
    // The tracks start now, and the events at their start count. A bike that
    // stands still has not set off along its own.
    if (_motion.trackRate() > 0.0f) {
        queueTrackEvents(_actors.front(), -1.0f, 0.0f);
    }
    for (size_t index : _enemyList) {
        queueTrackEvents(_actors[index], -1.0f, 0.0f);
    }
}

bool MinigameSession::runScriptSlot(MinigameActor &actor, MinigameSlot slot) {
    // Every slot runs from here: OnCreate OnHitBullet OnHitFollower
    // OnAnimEvent OnHeartbeat OnDamage OnDeath OnFire OnHitObstacle
    // OnTrackLoop OnAccelerate OnBrake OnHitWorld.
    const std::string &script = actor.scripts[static_cast<size_t>(slot)];
    if (script.empty()) {
        return false;
    }
    ++_scriptsRun;
    _host.runScript(script, actor.objectId);
    // An authored script replaces the engine default; it can still ask for
    // it through the SWMG_On* routines.
    return true;
}

void MinigameSession::update(float dt, const MinigameInput &input) {
    if (_actors.empty() || dt <= 0.0f) {
        return;
    }
    ++_ticks;
    dt = _heartbeat.limit(dt);
    _elapsed += dt;

    auto &playerActor = _actors.front();
    if (playerActor.listed && input.accelerate > 0) {
        runScriptSlot(playerActor, MinigameSlot::OnAccelerate);
    }
    if (playerActor.listed && input.brake > 0) {
        runScriptSlot(playerActor, MinigameSlot::OnBrake);
    }
    updatePlayerGuns(dt, input.fire > 0);

    float time = dt;
    while (time > 0.0f) {
        const float before = time;
        const bool heartbeat = _heartbeat.pass(time);
        move(before - time, input);
        if (heartbeat) {
            runAnimationEvents();
            runHeartbeats();
            collide();
        }
    }
}

void MinigameSession::move(float dt, const MinigameInput &input) {
    auto &playerActor = _actors.front();
    // A bike that its OnDeath script keeps in play rides on, and hits nothing.
    if (playerActor.listed) {
        updatePlayerMotion(dt, input);
    } else if (type() == MinigameType::SwoopRace) {
        // A bike wrecked in the air falls to the floor of its tunnel.
        updateJump(dt);
        placeActor(playerActor);
    }
    if (type() == MinigameType::SwoopRace) {
        // A wrecked bike lets go of the steering, and a TSL race without
        // lateral acceleration has no lean to follow it.
        bool leans = playerActor.listed && !(isTSL() && _motion.lateralAcceleration() == 0.0f);
        updateLean(dt, leans ? input.steer : 0.0f);
    }

    // The enemies move along their tracks, which play as authored, and the
    // player and the enemies count down their invulnerability.
    std::vector<size_t> enemies(_enemyList);
    for (size_t index : enemies) {
        auto &enemy = _actors[index];
        // Another's track loop may have taken it out of play.
        if (!enemy.listed) {
            continue;
        }
        advanceTrack(enemy, dt);
        placeActor(enemy);
        enemy.invulnerableTime = glm::max(0.0f, enemy.invulnerableTime - dt);
    }
    playerActor.invulnerableTime = glm::max(0.0f, playerActor.invulnerableTime - dt);
    for (auto &actor : _actors) {
        actor.deathTime = glm::max(0.0f, actor.deathTime - dt);
    }
}

void MinigameSession::collide() {
    if (!_actors.front().dead) {
        collideObstacles();
    }
    if (!_actors.front().dead) {
        collideFollowers();
    }
    for (auto &actor : _actors) {
        actor.previousPosition = actor.position;
    }
}

void MinigameSession::queueAnimationEvent(size_t actorIndex, const std::string &modelName, const std::string &event) {
    if (auto tag = minigameCustomEvent(event)) {
        _pendingAnimationEvents.push_back({actorIndex, modelName, *tag});
    }
}

void MinigameSession::runAnimationEvents() {
    auto events = std::move(_pendingAnimationEvents);
    _pendingAnimationEvents.clear();
    for (const auto &event : events) {
        auto &actor = _actors[event.actorIndex];
        actor.lastEvent = event.tag;
        actor.lastEventModelName = event.modelName;
        runScriptSlot(actor, MinigameSlot::OnAnimEvent);
    }
}

void MinigameSession::queueTrackEvents(const MinigameActor &actor, float from, float to) {
    const size_t index = static_cast<size_t>(&actor - _actors.data());
    for (const auto &event : actor.track.events()) {
        if (from < to ? (event.time > from && event.time <= to) : (event.time < from && event.time >= to)) {
            queueAnimationEvent(index, actor.track.modelName(), event.name);
        }
    }
}

void MinigameSession::updateLean(float dt, float steer) {
    const float step = dt / kMinigameLeanTime;
    if (steer == 0.0f) {
        _lean = _lean > 0.0f ? glm::max(_lean - step, 0.0f) : glm::min(_lean + step, 0.0f);
        return;
    }
    // Steering the other way starts from level on the new side.
    if (steer * _lean < 0.0f) {
        _lean = 0.0f;
    }
    _lean = glm::clamp(_lean + glm::clamp(steer, -1.0f, 1.0f) * step, -1.0f, 1.0f);
}

void MinigameSession::runHeartbeats() {
    // The player first, then the enemies and the obstacles, each last to first.
    // A script may take an object after it out of play. The player's goes on
    // until its death has played.
    std::vector<size_t> order {0};
    order.insert(order.end(), _enemyList.rbegin(), _enemyList.rend());
    order.insert(order.end(), _obstacleList.rbegin(), _obstacleList.rend());
    for (size_t index : order) {
        if (_actors[index].listed || (index == 0 && _actors[index].deathTime > 0.0f)) {
            runScriptSlot(_actors[index], MinigameSlot::OnHeartbeat);
        }
    }
}

void MinigameSession::updatePlayerMotion(float dt, const MinigameInput &input) {
    auto &p = _actors.front();
    // A script may have moved the bike since the last step. It did not ride
    // there, and hits nothing in between.
    const glm::vec3 ridden = p.position;
    placeActor(p);
    if (p.position != ridden) {
        p.previousPosition = p.position;
    }

    _motion.accelerate(dt);

    // The track moves first: the steering reads how it turned this step.
    glm::mat4 previousHook = p.hook;
    float previousTrackTime = p.trackTime;
    advanceTrack(p, dt * _motion.trackRate());
    if (type() == MinigameType::SwoopRace) {
        float drift = 0.0f;
        // A track that looped this step jumped back to its start: no curve.
        if (!isTSL() && _useInertia && p.trackTime >= previousTrackTime) {
            drift = minigameCurveDrift(previousHook, p.track.hookAt(p.trackTime), dt);
        }
        steerPlayer(dt, input, drift);
        updateJump(dt);
    }
    placeActor(p);
}

void MinigameSession::steerPlayer(float dt, const MinigameInput &input, float drift) {
    // At full steering the lateral speed settles at its top speed
    // (MovementPerSec). The drift is the outward push of a curve in KotOR
    // (UseInertia).
    const float steer = glm::clamp(input.steer, -1.0f, 1.0f);
    _motion.steer(0, steer, drift, dt);
    // In TSL the steering also moves the bike at once, without the lag, along
    // the axis the area binds the mouse to.
    if (isTSL() && _mouse.axisX != 0) {
        const float distance = steer * _motion.lateralTopSpeed() * dt;
        glm::vec3 moved = _motion.offset();
        moved[_mouse.axisX - 1] += _mouse.flipAxisX ? distance : -distance;
        _motion.setOffset(moved);
    }
}

void MinigameSession::updateJump(float dt) {
    // TSL: gravity holds the bike down on the floor of its tunnel. The vertical
    // speed of a jump lifts it off, up to the tunnel's ceiling, where it stops
    // rising.
    if (!isTSL()) {
        return;
    }
    float speed = _motion.jumpSpeed();
    glm::vec3 lifted = _motion.offset();
    lifted.z += (speed - 0.5f * kMinigameGravity * dt) * dt;
    speed -= kMinigameGravity * dt;
    _motion.setOffset(lifted);
    if (_motion.offset().z < lifted.z - kTunnelWallTolerance) {
        speed = glm::min(speed, 0.0f);
    }
    if (_motion.isGrounded()) {
        speed = 0.0f;
    }
    _motion.setJumpSpeed(speed);
}

void MinigameSession::advanceTrack(MinigameActor &actor, float time) {
    float length = actor.track.length();
    if (length <= 0.0f) {
        return;
    }
    // Where the track's events are taken from. Going round, that is past the
    // other end, whose events count.
    float from = actor.trackTime;
    actor.trackTime += time;
    std::optional<float> end;
    while (actor.trackTime >= length) {
        if (actor.numLoops < 0) {
            actor.trackTime -= length;
        } else if (actor.numLoops > 1) {
            --actor.numLoops;
            actor.trackTime -= length;
        } else {
            actor.trackTime = length;
            break;
        }
        queueTrackEvents(actor, from, length);
        from = -1.0f;
        end = 0.0f;
        runScriptSlot(actor, MinigameSlot::OnTrackLoop);
    }
    while (actor.trackTime < 0.0f) {
        queueTrackEvents(actor, from, 0.0f);
        actor.trackTime += length;
        from = length + 1.0f;
        end = length;
    }
    queueTrackEvents(actor, from, actor.trackTime);
    if (end) {
        actor.previousPosition = positionAt(actor, actor.track.hookAt(*end));
    }
}

void MinigameSession::placeActor(MinigameActor &actor) {
    actor.hook = actor.track.hookAt(actor.trackTime);
    actor.position = positionAt(actor, actor.hook);
}

glm::vec3 MinigameSession::positionAt(const MinigameActor &actor, const glm::mat4 &hook) const {
    if (actor.kind == MinigameActorKind::Player && type() == MinigameType::SwoopRace) {
        return glm::vec3(hook * glm::vec4(_motion.offset(), 1.0f));
    }
    return glm::vec3(hook[3]);
}

void MinigameSession::updatePlayerGuns(float dt, bool press) {
    auto &p = _actors.front();
    for (size_t i = 0; i < p.gunBanks.size(); ++i) {
        auto &bank = p.gunBanks[i];
        bank.timer.update(dt);
        if (!press || !p.listed || !bank.timer.tryFire()) {
            continue;
        }
        if (!bank.spec.fireSound.empty()) {
            _host.playMinigameSound(p, bank.spec.fireSound, 1.0f);
        }
        gunFired(p, i);
    }
}

void MinigameSession::gunFired(MinigameActor &actor, size_t bankIndex) {
    if (bankIndex < actor.gunBanks.size()) {
        const auto &bullet = actor.gunBanks[bankIndex].spec.bullet;
        actor.lastBulletFiredDamage = static_cast<int>(bullet.damage);
        actor.lastBulletFiredTarget = static_cast<int>(bullet.targetType);
    }
    runScriptSlot(actor, MinigameSlot::OnFire);
}

// A hit is the bike's movement since the last check going into the hitbump. The
// bike is a point, whatever its sphere: it passes under an arch, and over what
// is below it.
bool MinigameSession::hitsHitbump(const MinigameActor &bike, const MinigameActor &obstacle) const {
    return std::any_of(obstacle.hitbump.begin(), obstacle.hitbump.end(), [&](const MinigameFace &face) {
        return minigameFaceHit(bike.previousPosition, bike.position, face).has_value();
    });
}

void MinigameSession::collideObstacles() {
    auto &p = _actors.front();
    std::vector<size_t> obstacles(_obstacleList.rbegin(), _obstacleList.rend());
    for (size_t index : obstacles) {
        auto &o = _actors[index];
        // The script of one hit before it may have taken it out of play.
        if (!o.listed || !hitsHitbump(p, o)) {
            continue;
        }
        p.lastObstacleHit = o.objectId;
        o.lastFollowerHit = p.objectId;
        if (isTSL()) {
            // TSL: the obstacle's OnHitFollower, else the bike's OnHitObstacle.
            if (!runScriptSlot(o, MinigameSlot::OnHitFollower) && !runScriptSlot(p, MinigameSlot::OnHitObstacle)) {
                defaultObstacleHit(p);
            }
        } else {
            // KotOR: the bike's OnHitObstacle (or the default) and the
            // obstacle's OnHitFollower both run.
            if (!runScriptSlot(p, MinigameSlot::OnHitObstacle)) {
                defaultObstacleHit(p);
            }
            runScriptSlot(o, MinigameSlot::OnHitFollower);
        }
        if (p.dead) {
            return;
        }
    }
}

void MinigameSession::defaultObstacleHit(MinigameActor &follower) {
    // In TSL an obstacle does nothing to a swoop bike by itself.
    if (!isTSL()) {
        kill(follower);
    }
}

void MinigameSession::collideFollowers() {
    auto &p = _actors.front();
    std::vector<size_t> enemies(_enemyList);
    const float clearance = isTSL() ? kBumpClearanceTSL : kBumpClearance;
    glm::vec3 normal(0.0f);
    if (_bumpPlane != 0) {
        normal = glm::normalize(glm::vec3(p.hook[_bumpPlane - 1]));
    }
    glm::vec3 push(0.0f);
    int bumps = 0;
    int bump = 0;
    for (auto it = enemies.rbegin(); it != enemies.rend(); ++it) {
        auto &e = _actors[*it];
        if (!e.listed || !(e.trigger || _doBumping)) {
            continue;
        }
        // KotOR takes how close the two come over the step. TSL takes the gap
        // between their paths along its widest axis.
        float distance = isTSL()
                             ? minigamePathSeparation(p.previousPosition, p.position, e.previousPosition, e.position)
                             : minigameClosestApproach(p.previousPosition, p.position, e.previousPosition, e.position);
        float reach = p.sphereRadius + e.sphereRadius;
        if (distance >= reach) {
            continue;
        }
        // A trigger, as an accelerator pad, only runs the scripts, at each check
        // it is in reach. A pad is crossed once because its script destroys it.
        if (!e.trigger) {
            // Away from the racer, in the bump plane through the bike. From right
            // behind it that is to the side.
            glm::vec3 away = p.position - e.position;
            away -= normal * glm::dot(normal, away);
            float len = glm::length(away);
            glm::vec3 dir = len > kBumpCentreTolerance ? away / len : glm::normalize(glm::vec3(p.hook[0]));
            push += dir * (reach + clearance) - away;
            if (!e.invulnerable()) {
                playHit(e);
                changeHitPoints(e, -p.bumpDamage);
                e.invulnerableTime = e.invincePeriod;
            }
            bump = glm::max(bump, e.bumpDamage);
            ++bumps;
        }
        p.lastFollowerHit = e.objectId;
        runScriptSlot(p, MinigameSlot::OnHitFollower);
        e.lastFollowerHit = p.objectId;
        runScriptSlot(e, MinigameSlot::OnHitFollower);
        if (p.dead) {
            return;
        }
    }
    if (bumps == 0) {
        return;
    }
    if (type() == MinigameType::SwoopRace) {
        // From the offset as it is now: a script that ran may have moved the bike.
        glm::vec3 local(glm::inverse(p.hook) * glm::vec4(push / static_cast<float>(bumps), 0.0f));
        _motion.setOffset(_motion.offset() + local);
        placeActor(p);
    }
    if (!p.invulnerable()) {
        // KotOR drops the bike to its minimum speed, if it is faster. TSL leaves
        // its speed and gives it twice the time before the next bump counts.
        if (isTSL()) {
            p.invulnerableTime = p.invincePeriod + p.invincePeriod;
        } else {
            _motion.setSpeed(glm::min(_motion.speed(), _motion.minSpeed()));
            p.invulnerableTime = p.invincePeriod;
        }
        playHit(p);
        changeHitPoints(p, -bump);
    }
}

void MinigameSession::playHit(MinigameActor &actor) {
    playAnimation(actor, "damage", false, false, false);
    if (actor.kind != MinigameActorKind::Player) {
        playAnimation(actor, "Ready_01", true, true, false);
    }
}

void MinigameSession::changeHitPoints(MinigameActor &actor, int delta) {
    if (!actor.follower()) {
        return;
    }
    actor.lastHPChange = delta;
    if (!runScriptSlot(actor, MinigameSlot::OnDamage)) {
        defaultDamage(actor);
    }
}

void MinigameSession::defaultDamage(MinigameActor &actor) {
    if (!actor.follower()) {
        return;
    }
    actor.hitPoints += actor.lastHPChange;
    if (actor.lastHPChange < 0) {
        if (actor.hitPoints < 1) {
            kill(actor);
        } else {
            playHit(actor);
        }
    } else {
        actor.hitPoints = glm::min(actor.hitPoints, actor.maxHitPoints);
    }
}

void MinigameSession::kill(MinigameActor &actor) {
    if (actor.dead) {
        return;
    }
    actor.dead = true;
    if (!runScriptSlot(actor, MinigameSlot::OnDeath)) {
        defaultDeath(actor);
    }
}

void MinigameSession::defaultDeath(MinigameActor &actor) {
    // It dies once: a script of a wrecked bike may ask for it again.
    if (!actor.listed) {
        return;
    }
    actor.dead = true;
    if (!actor.sounds.death.empty()) {
        _host.playMinigameSound(actor, actor.sounds.death, minigameDeathSoundGain(actor.sounds.death));
    }
    actor.deathTime = _host.onMinigameActorDied(actor);
    actor.gunBanks.clear();
    unlist(actor);
}

void MinigameSession::removeObstacle(MinigameActor &obstacle) {
    if (obstacle.kind == MinigameActorKind::Obstacle) {
        unlist(obstacle);
    }
}

void MinigameSession::returnToStart() {
    _motion.stopAtStart();
    _actors.front().trackTime = 0.0f;
}

void MinigameSession::unlist(MinigameActor &actor) {
    size_t index = static_cast<size_t>(&actor - _actors.data());
    auto drop = [index](std::vector<size_t> &list) {
        list.erase(std::remove(list.begin(), list.end(), index), list.end());
    };
    drop(_enemyList);
    drop(_obstacleList);
    actor.listed = false;
    if (actor.kind == MinigameActorKind::Player) {
        _motion.setTrackPlaying(false);
    }
}

void MinigameSession::bulletHit(MinigameActor &target, int damage, int targetType, uint32_t shooter, const std::string &part) {
    target.lastBulletHitDamage = damage;
    target.lastBulletHitTarget = targetType;
    target.lastBulletHitShooter = shooter;
    target.lastBulletHitPart = part;
    if (!runScriptSlot(target, MinigameSlot::OnHitBullet)) {
        defaultBulletHit(target);
    }
}

void MinigameSession::defaultBulletHit(MinigameActor &target) {
    if (target.follower() && (target.targetType() & target.lastBulletHitTarget) != 0) {
        changeHitPoints(target, -target.lastBulletHitDamage);
    }
}

void MinigameSession::setCameraClip(float nearClip, float farClip) {
    _nearClip = glm::min(nearClip, farClip);
    _farClip = glm::max(nearClip, farClip);
    _host.setMinigameCameraClip(_nearClip, _farClip);
}

void MinigameSession::playAnimation(MinigameActor &actor, const std::string &name, bool looping, bool queue, bool overlay) {
    _host.playMinigameAnimation(actor, name, looping, queue, overlay);
}

void MinigameSession::removeAnimation(MinigameActor &actor, const std::string &name) {
    _host.removeMinigameAnimation(actor, name);
}

MinigameActor *MinigameSession::actorByObjectId(uint32_t id) {
    for (auto &actor : _actors) {
        if (actor.objectId == id) {
            return &actor;
        }
    }
    return nullptr;
}

MinigameActor *MinigameSession::player() {
    return _actors.empty() ? nullptr : &_actors.front();
}

const MinigameActor *MinigameSession::player() const {
    return _actors.empty() ? nullptr : &_actors.front();
}

MinigameActor *MinigameSession::enemy(int index) {
    if (index < 0 || index >= static_cast<int>(_enemyList.size())) {
        return nullptr;
    }
    return &_actors[_enemyList[index]];
}

MinigameActor *MinigameSession::obstacle(int index) {
    if (index < 0 || index >= static_cast<int>(_obstacleList.size())) {
        return nullptr;
    }
    return &_actors[_obstacleList[index]];
}

MinigameActor *MinigameSession::findByName(const std::string &name) {
    for (bool follower : {false, true}) {
        for (auto &actor : _actors) {
            // A follower is not there before it is made, nor once its death has played.
            const bool there = !follower || actor.listed || actor.deathTime > 0.0f;
            if (actor.follower() == follower && there && boost::iequals(actor.name, name)) {
                return &actor;
            }
        }
    }
    return nullptr;
}

} // namespace game

} // namespace reone
