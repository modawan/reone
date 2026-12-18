/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

// The minigame simulation, driven through a scripted host that stands in for
// the module scripts.

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <map>

#include "reone/game/minigame.h"

using namespace reone;
using namespace reone::game;

namespace {

constexpr float kTick = 1.0f / 30.0f;

class ScriptedHost : public IMinigameHost {
public:
    using Script = std::function<void(uint32_t caller)>;

    std::map<std::string, Script> scripts;
    std::vector<std::pair<std::string, uint32_t>> runs;
    std::vector<std::string> animations;
    std::vector<std::string> died;
    float deathTime {0.0f};

    void runScript(const std::string &resRef, uint32_t callerId) override {
        runs.emplace_back(resRef, callerId);
        auto it = scripts.find(resRef);
        if (it != scripts.end()) {
            it->second(callerId);
        }
    }
    void playMinigameAnimation(const MinigameActor &actor, const std::string &name, bool, bool, bool) override {
        animations.push_back(name);
    }
    float onMinigameActorDied(const MinigameActor &actor) override {
        died.push_back(actor.name);
        return deathTime;
    }

    size_t count(const std::string &resRef) const {
        size_t n = 0;
        for (const auto &run : runs) {
            if (run.first == resRef) {
                ++n;
            }
        }
        return n;
    }
};

MinigameFollowerScriptSpec slots(std::initializer_list<std::pair<MinigameSlot, std::string>> entries) {
    MinigameFollowerScriptSpec result;
    for (const auto &[slot, resRef] : entries) {
        switch (slot) {
        case MinigameSlot::OnCreate:
            result.onCreate = resRef;
            break;
        case MinigameSlot::OnHitFollower:
            result.onHitFollower = resRef;
            break;
        case MinigameSlot::OnHeartbeat:
            result.onHeartbeat = resRef;
            break;
        case MinigameSlot::OnDamage:
            result.onDamage = resRef;
            break;
        case MinigameSlot::OnDeath:
            result.onDeath = resRef;
            break;
        case MinigameSlot::OnFire:
            result.onFire = resRef;
            break;
        case MinigameSlot::OnHitObstacle:
            result.onHitObstacle = resRef;
            break;
        case MinigameSlot::OnAccelerate:
            result.onAccelerate = resRef;
            break;
        case MinigameSlot::OnBrake:
            result.onBrake = resRef;
            break;
        default:
            ADD_FAILURE() << "slot not used by these tests: " << minigameSlotName(slot);
            break;
        }
    }
    return result;
}

// A swoop course shaped like Taris: the hook runs 4980 units along +Y in 48 s
// from a track placed at (95, 0, 0) with the hook resting at (5, 0, 2).
MinigameTrack tarisTrack() {
    graphics::KeyframeTrack<glm::vec3> positions;
    positions.add(0.0f, glm::vec3(0.0f));
    positions.add(48.0f, glm::vec3(0.0f, 4980.0f, 0.0f));
    return MinigameTrack(glm::vec3(95.0f, 0.0f, 0.0f),
                         glm::mat4(1.0f),
                         glm::vec3(5.0f, 0.0f, 2.0f),
                         glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                         std::move(positions),
                         {},
                         48.0f);
}

// A track that turns left (counter-clockwise seen from above) on a circle of
// radius 200 at 0.25 radians per second, for 20 s. The hook's X axis points
// out of the circle, its Y axis along the track and its Z axis up.
MinigameTrack leftCurveTrack() {
    graphics::KeyframeTrack<glm::vec3> positions;
    graphics::KeyframeTrack<glm::quat> orientations;
    constexpr float kRadius = 200.0f;
    constexpr float kRate = 0.25f;
    for (int i = 0; i <= 200; ++i) {
        float time = 0.1f * static_cast<float>(i);
        float angle = kRate * time;
        positions.add(time, glm::vec3(kRadius * glm::cos(angle), kRadius * glm::sin(angle), 0.0f));
        orientations.add(time, glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f)));
    }
    return MinigameTrack(glm::vec3(0.0f),
                         glm::mat4(1.0f),
                         glm::vec3(0.0f),
                         glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                         std::move(positions),
                         std::move(orientations),
                         20.0f);
}

MinigameSpec swoopSpec(size_t pads) {
    MinigameSpec spec;
    spec.type = MinigameType::SwoopRace;
    spec.movementPerSec = 100.0f;
    spec.lateralAccel = 300.0f;
    spec.useInertia = true;
    spec.player.models = {{"v_superbike", true}};
    spec.player.hitPoints = 999;
    spec.player.maxHitPoints = 999;
    spec.player.sphereRadius = 3.0f;
    spec.player.invincePeriod = 0.3f;
    spec.player.accelSecs = 25.0f;
    spec.player.numLoops = 1;
    spec.player.scripts = slots({{MinigameSlot::OnCreate, "oncreate"},
                                 {MinigameSlot::OnHeartbeat, "heartbeat"},
                                 {MinigameSlot::OnFire, "onfire"},
                                 {MinigameSlot::OnHitFollower, "accelpad"},
                                 {MinigameSlot::OnHitObstacle, "obstacle"}});
    MinigameGunBankSpec bank;
    bank.bullet.rateOfFire = 0.01f;
    bank.bullet.lifespan = 0.01f;
    bank.bullet.targetType = 3;
    spec.player.gunBanks.push_back(bank);
    for (size_t i = 0; i < pads; ++i) {
        MinigameEnemySpec pad;
        pad.models = {{"mgf_accelpad01", true}};
        pad.hitPoints = 1;
        pad.maxHitPoints = 1;
        pad.sphereRadius = 3.0f;
        pad.numLoops = -1;
        pad.trigger = true;
        spec.enemies.push_back(pad);
    }
    return spec;
}

// The K1 swoop scripts, reduced to what reaches the simulation (from
// tar_m03mg oncreate / heartbeat / onfire / accelpad / obstacle).
struct SwoopScripts {
    MinigameSession *session {nullptr};
    int gear {-6};
    float clock {0.0f}; // the game clock the heartbeat reads
    float countdownStart {0.0f};
    float raceStart {0.0f};
    float raceTime {-1.0f};
    int boosts {0};

    void install(ScriptedHost &host) {
        host.scripts["oncreate"] = [this](uint32_t) {
            gear = -6;
            session->motion().setSpeed(0.0f);
        };
        host.scripts["heartbeat"] = [this](uint32_t) {
            if (gear == -6) {
                countdownStart = clock;
                gear = -5;
            }
            float elapsed = clock - countdownStart;
            if (gear < 0 && elapsed > 5.0f) {
                raceStart = clock;
                gear = 0;
            }
            auto player = session->player();
            if (gear > -1 && gear < 6 && player->position.y > 3800.0f) {
                raceTime = clock - raceStart;
                session->motion().setMinSpeed(0.0f);
                session->motion().setMaxSpeed(0.0f);
                gear = 6;
            }
            float speed = session->motion().speed();
            session->motion().setLateralAcceleration(speed < 300.0f ? speed : 300.0f);
        };
        host.scripts["onfire"] = [this](uint32_t) {
            static const float kMin[] = {35.0f, 60.0f, 100.0f, 150.0f, 210.0f};
            static const float kMax[] = {70.0f, 120.0f, 190.0f, 225.0f, 420.0f};
            static const float kAccel[] = {20.0f, 8.0f, 6.0f, 3.0f, 2.0f};
            float speed = session->motion().speed();
            bool shift = gear == 0 || (gear >= 1 && gear <= 4 && speed > kMin[gear - 1]);
            if (!shift) {
                return;
            }
            session->motion().setMinSpeed(kMin[gear]);
            session->motion().setMaxSpeed(kMax[gear]);
            session->motion().setAcceleration(kAccel[gear]);
            if (gear == 0) {
                session->motion().setTunnelPositive(glm::vec3(20.0f, 0.0f, 0.0f));
                session->motion().setTunnelNegative(glm::vec3(-20.0f, 0.0f, 0.0f));
            }
            ++gear;
        };
        host.scripts["accelpad"] = [this](uint32_t caller) {
            auto player = session->player();
            if (!player->invulnerable() && gear != 5) {
                session->motion().setAcceleration(session->motion().acceleration() * 1.1f);
                session->motion().setSpeed(session->motion().speed() * 1.05f);
                ++boosts;
            }
            player->invulnerableTime = player->invincePeriod;
            if (auto pad = session->actorByObjectId(player->lastFollowerHit)) {
                session->changeHitPoints(*pad, -100);
            }
        };
    }
};

std::unique_ptr<MinigameSession> makeSwoop(ScriptedHost &host, size_t pads, const std::vector<glm::vec3> &padPositions) {
    auto session = std::make_unique<MinigameSession>(host);
    std::vector<MinigameTrack> padTracks;
    for (const auto &position : padPositions) {
        padTracks.push_back(MinigameTrack::fixed(position));
    }
    session->load(swoopSpec(pads), tarisTrack(), std::move(padTracks), {});
    for (size_t i = 0; i < session->actors().size(); ++i) {
        session->setObjectId(i, static_cast<uint32_t>(100 + i));
    }
    return session;
}

// One full race in 1/30 s steps.
struct RaceResult {
    float raceTime {-1.0f};
    uint64_t ticks {0};
    int boosts {0};
    glm::vec3 finish {0.0f};
};

RaceResult runRace() {
    std::vector<glm::vec3> pads {{111.573f, 190.006f, 0.0f}, {81.483f, 338.016f, 0.0f}, {113.217f, 528.379f, 0.0f},
                                 {102.557f, 582.581f, 0.0f}, {90.152f, 724.358f, 0.0f}, {107.983f, 852.101f, 0.0f}};
    ScriptedHost host;
    auto session = makeSwoop(host, pads.size(), pads);
    SwoopScripts scripts;
    scripts.session = session.get();
    scripts.install(host);
    session->start();

    MinigameInput input;
    input.fire = 1;
    RaceResult result;
    for (int step = 0; step < 200000 && scripts.raceTime < 0.0f; ++step) {
        // Steer for the next pad ahead.
        auto player = session->player();
        float targetX = player->position.x;
        float bestY = 1e9f;
        for (int i = 0; i < session->enemyCount(); ++i) {
            auto pad = session->enemy(i);
            if (pad->position.y > player->position.y + 2.0f && pad->position.y < bestY) {
                bestY = pad->position.y;
                targetX = pad->position.x;
            }
        }
        float error = targetX - player->position.x;
        input.steer = glm::clamp(error / 4.0f - session->motion().lateralVelocity().x / 100.0f, -1.0f, 1.0f);
        scripts.clock += kTick;
        session->update(kTick, input);
        // The shift key is pressed every second update.
        input.fire = 1 - input.fire;
    }
    result.raceTime = scripts.raceTime;
    result.ticks = session->tickCount();
    result.boosts = scripts.boosts;
    result.finish = session->player()->position;
    return result;
}

} // namespace

TEST(MinigameSession, speed_moves_toward_the_maximum_at_the_acceleration) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->motion().setSpeed(0.0f);
    session->motion().setMaxSpeed(70.0f);
    session->motion().setAcceleration(20.0f);
    MinigameInput input;
    for (int i = 0; i < 30; ++i) {
        session->update(kTick, input);
    }
    EXPECT_NEAR(session->motion().speed(), 20.0f, 1e-3f);
    for (int i = 0; i < 300; ++i) {
        session->update(kTick, input);
    }
    EXPECT_FLOAT_EQ(session->motion().speed(), 70.0f);

    // From above it comes down to the maximum, and stops there.
    session->motion().setMaxSpeed(50.0f);
    for (int i = 0; i < 300; ++i) {
        session->update(kTick, input);
    }
    EXPECT_FLOAT_EQ(session->motion().speed(), 50.0f);
}

TEST(MinigameSession, the_minimum_speed_does_not_limit_the_speed) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->motion().setSpeed(10.0f);
    session->motion().setMaxSpeed(10.0f);
    session->motion().setMinSpeed(60.0f);
    session->update(kTick, MinigameInput());
    EXPECT_FLOAT_EQ(session->motion().speed(), 10.0f);
    EXPECT_FLOAT_EQ(session->motion().minSpeed(), 60.0f);
}

TEST(MinigameSession, the_player_starts_with_the_area_speeds_and_acceleration) {
    ScriptedHost host;
    auto spec = swoopSpec(0);
    spec.player.minimumSpeed = 10.0f;
    spec.player.maximumSpeed = 60.0f;
    spec.player.accelPerSecond = minigameAccelerationPerSecond(10.0f, 60.0f, 25.0f);
    MinigameSession session(host);
    session.load(spec, tarisTrack(), {}, {});
    session.start();
    EXPECT_FLOAT_EQ(session.motion().minSpeed(), 10.0f);
    EXPECT_FLOAT_EQ(session.motion().maxSpeed(), 60.0f);
    EXPECT_FLOAT_EQ(session.motion().acceleration(), 2.0f);
}

TEST(MinigameSession, the_track_plays_at_speed_over_one_hundred) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    for (int i = 0; i < 30; ++i) {
        session->update(kTick, MinigameInput());
    }
    // One second at speed 100 is one second of the 48 s, 4980 unit track.
    EXPECT_NEAR(session->player()->position.y, 4980.0f / 48.0f, 0.05f);
    EXPECT_NEAR(session->player()->position.x, 100.0f, 1e-3f);
    EXPECT_NEAR(session->player()->position.z, 2.0f, 1e-3f);
}

TEST(MinigameSession, steering_is_held_inside_the_signed_tunnel) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->motion().setTunnelPositive(glm::vec3(20.0f, 0.0f, 0.0f));
    session->motion().setTunnelNegative(glm::vec3(-20.0f, 0.0f, 0.0f));
    MinigameInput input;
    input.steer = 1.0f;
    for (int i = 0; i < 90; ++i) {
        session->update(kTick, input);
    }
    EXPECT_FLOAT_EQ(session->motion().offset().x, 20.0f);
    // Hitting the wall stops the lateral drift.
    EXPECT_FLOAT_EQ(session->motion().lateralVelocity().x, 0.0f);
    input.steer = -1.0f;
    for (int i = 0; i < 90; ++i) {
        session->update(kTick, input);
    }
    EXPECT_FLOAT_EQ(session->motion().offset().x, -20.0f);
}

TEST(MinigameSession, with_inertia_the_lateral_speed_settles_at_movement_per_second) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->motion().setTunnelPositive(glm::vec3(1e6f, 0.0f, 0.0f));
    session->motion().setTunnelNegative(glm::vec3(-1e6f, 0.0f, 0.0f));
    MinigameInput input;
    input.steer = 0.5f;
    session->update(kTick, input);
    EXPECT_LT(session->motion().lateralVelocity().x, 50.0f); // it has to build up
    for (int i = 0; i < 300; ++i) {
        session->update(kTick, input);
    }
    EXPECT_NEAR(session->motion().lateralVelocity().x, 50.0f, 0.01f);
}

TEST(MinigameSession, steering_moves_the_bike_as_far_at_any_frame_rate) {
    auto offsetAfterOneSecond = [](int framesPerSecond) {
        ScriptedHost host;
        auto session = makeSwoop(host, 0, {});
        session->motion().setTunnelPositive(glm::vec3(1e6f, 0.0f, 0.0f));
        session->motion().setTunnelNegative(glm::vec3(-1e6f, 0.0f, 0.0f));
        MinigameInput input;
        input.steer = 1.0f;
        for (int i = 0; i < framesPerSecond; ++i) {
            session->update(1.0f / framesPerSecond, input);
        }
        return session->motion().offset().x;
    };
    EXPECT_NEAR(offsetAfterOneSecond(10), offsetAfterOneSecond(144), 0.01f);
}

TEST(MinigamePlayerMotion, a_turret_held_against_its_limit_turns_back_at_once) {
    MinigameSpec spec;
    spec.type = MinigameType::Turret;
    spec.lateralAccel = 60.0f;
    spec.movementPerSec = 90.0f;
    MinigamePlayerMotion motion(spec, false);
    motion.setTunnelPositive(glm::vec3(10.0f, 0.0f, 0.0f));
    motion.setTunnelNegative(glm::vec3(-10.0f, 0.0f, 0.0f));
    for (int i = 0; i < 90; ++i) {
        motion.steer(0, 1.0f, 0.0f, kTick);
    }
    ASSERT_FLOAT_EQ(motion.offset().x, 10.0f);
    motion.steer(0, -1.0f, 0.0f, kTick);
    EXPECT_LT(motion.offset().x, 10.0f);
}

// The steering lag does not depend on UseInertia.
TEST(MinigameSession, without_inertia_the_steering_is_still_smoothed) {
    ScriptedHost host;
    auto spec = swoopSpec(0);
    spec.useInertia = false;
    MinigameSession session(host);
    session.load(spec, tarisTrack(), {}, {});
    session.motion().setTunnelPositive(glm::vec3(1e6f, 0.0f, 0.0f));
    session.motion().setTunnelNegative(glm::vec3(-1e6f, 0.0f, 0.0f));
    MinigameInput input;
    input.steer = 0.5f;
    session.update(kTick, input);
    EXPECT_GT(session.motion().lateralVelocity().x, 0.0f);
    EXPECT_LT(session.motion().lateralVelocity().x, 50.0f);
    for (int i = 0; i < 300; ++i) {
        session.update(kTick, input);
    }
    EXPECT_NEAR(session.motion().lateralVelocity().x, 50.0f, 0.01f);
}

TEST(MinigameSession, the_curve_drift_is_the_centripetal_acceleration_toward_the_outside) {
    // 10 units forward while turning 0.01 radians left, in 0.1 s: 100 units
    // per second at 0.1 radians per second.
    glm::mat4 before(1.0f);
    glm::mat4 after = glm::translate(glm::vec3(0.0f, 10.0f, 0.0f)) *
                      glm::mat4_cast(glm::angleAxis(0.01f, glm::vec3(0.0f, 0.0f, 1.0f)));
    EXPECT_NEAR(minigameCurveDrift(before, after, 0.1f), kMinigameCurveDrift * 100.0f * 0.1f, 1e-3f);
    // A right turn pushes the other way, and a straight track not at all.
    glm::mat4 right = glm::translate(glm::vec3(0.0f, 10.0f, 0.0f)) *
                      glm::mat4_cast(glm::angleAxis(-0.01f, glm::vec3(0.0f, 0.0f, 1.0f)));
    EXPECT_NEAR(minigameCurveDrift(before, right, 0.1f), -kMinigameCurveDrift * 100.0f * 0.1f, 1e-3f);
    EXPECT_FLOAT_EQ(minigameCurveDrift(before, glm::translate(glm::vec3(0.0f, 10.0f, 0.0f)), 0.1f), 0.0f);
}

// UseInertia: on a curve the bike drifts to the outside unless it is steered
// against it.
TEST(MinigameSession, with_inertia_a_curve_pushes_the_bike_outward) {
    auto drift = [](bool inertia) {
        ScriptedHost host;
        auto spec = swoopSpec(0);
        spec.useInertia = inertia;
        MinigameSession session(host);
        session.load(spec, leftCurveTrack(), {}, {});
        session.motion().setTunnelPositive(glm::vec3(20.0f, 0.0f, 0.0f));
        session.motion().setTunnelNegative(glm::vec3(-20.0f, 0.0f, 0.0f));
        session.motion().setSpeed(100.0f);
        session.motion().setMaxSpeed(100.0f);
        for (int i = 0; i < 60; ++i) {
            session.update(kTick, MinigameInput());
        }
        return session.motion().offset().x;
    };
    // 200 * 0.25 = 50 units per second at 0.25 radians per second: 12.5 units
    // per second squared outward, against a damping of 300 / 100 per second.
    EXPECT_GT(drift(true), 1.0f);
    EXPECT_FLOAT_EQ(drift(false), 0.0f);
}

// A bike that is not steered damps its lateral speed at L / M = 3 per second,
// in both games, and stays where it ends up, with no pull back to the centre.
TEST(MinigameSession, an_unsteered_bike_damps_its_lateral_speed_and_stays_put) {
    for (bool tsl : {false, true}) {
        ScriptedHost host;
        auto session = makeSwoop(host, 0, {});
        session->setTSL(tsl);
        session->motion().setTunnelPositive(glm::vec3(1e6f, 0.0f, 0.0f));
        session->motion().setTunnelNegative(glm::vec3(-1e6f, 0.0f, 0.0f));
        session->motion().setOffset(glm::vec3(10.0f, 0.0f, 0.0f));
        MinigameInput input;
        input.steer = 1.0f;
        for (int i = 0; i < 30; ++i) {
            session->update(kTick, input);
        }
        float released = session->motion().lateralVelocity().x;
        for (int i = 0; i < 30; ++i) {
            session->update(kTick, MinigameInput());
        }
        EXPECT_NEAR(session->motion().lateralVelocity().x / released, std::exp(-3.0f), 0.005f) << tsl;
        for (int i = 0; i < 60; ++i) {
            session->update(kTick, MinigameInput());
        }
        float stopped = session->motion().offset().x;
        EXPECT_GT(stopped, 20.0f) << tsl;
        for (int i = 0; i < 60; ++i) {
            session->update(kTick, MinigameInput());
        }
        EXPECT_NEAR(session->motion().offset().x, stopped, 0.5f) << tsl;
    }
}

// The lean follows the steering at 1 / kMinigameLeanTime per second, in and out.
TEST(MinigameSession, the_lean_ramps_in_over_a_quarter_second_and_returns_as_fast_on_release) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    EXPECT_FLOAT_EQ(session->lean(), 0.0f);

    // Right is positive, and the lean stops at full.
    MinigameInput input;
    input.steer = 1.0f;
    session->update(0.05f, input);
    session->update(0.05f, input);
    EXPECT_NEAR(session->lean(), 0.4f, 1e-4f);
    for (int i = 0; i < 4; ++i) {
        session->update(0.05f, input);
    }
    EXPECT_FLOAT_EQ(session->lean(), 1.0f);

    // Let go: level again in the same time.
    input.steer = 0.0f;
    for (int i = 0; i < 4; ++i) {
        session->update(0.05f, input);
    }
    EXPECT_NEAR(session->lean(), 0.2f, 1e-4f);
    session->update(0.05f, input);
    EXPECT_NEAR(session->lean(), 0.0f, 1e-4f);

    // Left is negative.
    input.steer = -1.0f;
    session->update(0.05f, input);
    EXPECT_NEAR(session->lean(), -0.2f, 1e-4f);
}

TEST(MinigameSession, a_wrecked_bike_levels_out) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->start();
    MinigameInput input;
    input.steer = 1.0f;
    for (int i = 0; i < 10; ++i) {
        session->update(0.05f, input);
    }
    ASSERT_FLOAT_EQ(session->lean(), 1.0f);
    session->kill(*session->player());
    for (int i = 0; i < 10; ++i) {
        session->update(0.05f, input);
    }
    EXPECT_FLOAT_EQ(session->lean(), 0.0f);
}

TEST(MinigameSession, a_wrecked_bikes_heartbeat_runs_until_its_death_has_played) {
    ScriptedHost host;
    host.deathTime = 0.51f;
    auto session = makeSwoop(host, 0, {});
    // It dies once, even if the script asks for it again.
    host.scripts["heartbeat"] = [&session](uint32_t) { session->defaultDeath(*session->player()); };
    session->kill(*session->player());
    for (int i = 0; i < 30; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("heartbeat"), 30u);
    EXPECT_EQ(host.died.size(), 1u);
}

TEST(MinigameSession, creation_scripts_run_player_first_then_enemies) {
    ScriptedHost host;
    auto spec = swoopSpec(2);
    spec.enemies[0].scripts = slots({{MinigameSlot::OnCreate, "padcreate"}});
    spec.enemies[1].scripts = slots({{MinigameSlot::OnCreate, "padcreate"}});
    MinigameSession session(host);
    session.load(spec, tarisTrack(), {MinigameTrack::fixed(glm::vec3(0.0f)), MinigameTrack::fixed(glm::vec3(0.0f))}, {});
    for (size_t i = 0; i < session.actors().size(); ++i) {
        session.setObjectId(i, static_cast<uint32_t>(10 + i));
    }
    // Each finds only the enemies made so far, and a pad is no trigger yet.
    std::vector<int> counts;
    host.scripts["oncreate"] = [&](uint32_t) { counts.push_back(session.enemyCount()); };
    host.scripts["padcreate"] = [&](uint32_t caller) {
        counts.push_back(session.enemyCount());
        EXPECT_FALSE(session.actorByObjectId(caller)->trigger);
    };
    session.start();
    EXPECT_EQ(counts, std::vector<int>({0, 1, 2}));
    EXPECT_TRUE(session.enemy(0)->trigger);
    ASSERT_EQ(host.runs.size(), 3u);
    EXPECT_EQ(host.runs[0], std::make_pair(std::string("oncreate"), 10u));
    EXPECT_EQ(host.runs[1], std::make_pair(std::string("padcreate"), 11u));
    EXPECT_EQ(host.runs[2], std::make_pair(std::string("padcreate"), 12u));
    session.start(); // once only
    EXPECT_EQ(host.runs.size(), 3u);
}

TEST(MinigameSession, the_heartbeat_runs_sixty_times_a_second_at_any_frame_rate) {
    for (int framesPerSecond : {5, 30, 60, 144}) {
        ScriptedHost host;
        auto session = makeSwoop(host, 0, {});
        for (int i = 0; i < framesPerSecond; ++i) {
            session->update(1.0f / framesPerSecond, MinigameInput());
        }
        EXPECT_NEAR(static_cast<double>(host.count("heartbeat")), 60.0, 1.0) << framesPerSecond;
    }
}

// A stall loses its time past the heartbeats an update may run.
TEST(MinigameSession, a_stall_runs_no_more_heartbeats_than_an_update_may) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->update(2.0f, MinigameInput());
    EXPECT_NEAR(static_cast<double>(host.count("heartbeat")), MinigameHeartbeat::kMostPerUpdate, 1.0);
}

// Each press runs OnFire once, however many gun cooldowns pass after it.
TEST(MinigameSession, fire_runs_the_owners_on_fire_once_per_press) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    MinigameInput input;
    input.fire = 1;
    session->update(kTick, input);
    for (int i = 0; i < 30; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("onfire"), 1u);
    session->update(kTick, input);
    EXPECT_EQ(host.count("onfire"), 2u);
}

// The TSL races shift gear on accelerate and jump on brake: each press runs
// the player's slot once.
TEST(MinigameSession, accelerate_and_brake_run_the_players_slots_once_per_press) {
    ScriptedHost host;
    auto session = std::make_unique<MinigameSession>(host);
    auto spec = swoopSpec(0);
    spec.player.scripts = slots({{MinigameSlot::OnAccelerate, "onaccelerate"},
                                 {MinigameSlot::OnBrake, "onjump"}});
    session->load(spec, tarisTrack(), {}, {});
    session->setObjectId(0, 100);

    MinigameInput input;
    input.accelerate = 1;
    session->update(kTick, input);
    session->update(kTick, MinigameInput());
    EXPECT_EQ(host.count("onaccelerate"), 1u);
    EXPECT_EQ(host.count("onjump"), 0u);

    input.accelerate = 0;
    input.brake = 1;
    session->update(kTick, input);
    session->update(kTick, MinigameInput());
    EXPECT_EQ(host.count("onjump"), 1u);
    EXPECT_EQ(host.count("onaccelerate"), 1u);
}

// An accelerator pad is crossed once: its script destroys it at the first check
// that finds the bike in reach.
TEST(MinigameSession, a_pad_its_script_destroys_is_crossed_once_at_any_frame_rate) {
    for (int framesPerSecond : {20, 30, 60, 120, 144}) {
        ScriptedHost host;
        auto session = makeSwoop(host, 1, {{100.0f, 30.0f, 2.0f}});
        SwoopScripts scripts;
        scripts.session = session.get();
        scripts.gear = 1;
        scripts.install(host);
        session->motion().setSpeed(100.0f);
        session->motion().setMaxSpeed(100.0f);
        for (int i = 0; i < framesPerSecond; ++i) {
            session->update(1.0f / framesPerSecond, MinigameInput());
        }
        EXPECT_EQ(host.count("accelpad"), 1u) << framesPerSecond;
        EXPECT_EQ(scripts.boosts, 1) << framesPerSecond;
    }
}

// A trigger that stays in play runs the scripts at each check that finds the
// bike in reach: here 12 units at 100 units per second, seven checks.
TEST(MinigameSession, a_trigger_left_in_play_runs_its_script_at_each_check_in_reach) {
    auto runs = [](int framesPerSecond) {
        ScriptedHost host;
        auto session = makeSwoop(host, 1, {{100.0f, 30.0f, 2.0f}});
        session->motion().setSpeed(100.0f);
        session->motion().setMaxSpeed(100.0f);
        for (int i = 0; i < framesPerSecond; ++i) {
            session->update(1.0f / framesPerSecond, MinigameInput());
        }
        return static_cast<int>(host.count("accelpad"));
    };
    EXPECT_NEAR(runs(60), 7, 1);
    for (int framesPerSecond : {20, 30, 120, 144}) {
        EXPECT_NEAR(runs(framesPerSecond), runs(60), 1) << framesPerSecond;
    }
}

// A Telos pad lies 3.8 under the bike's line, and the two radii add up to 4. A
// bike 2 to its side is in reach along every axis, though 4.3 away.
TEST(MinigameSession, a_tsl_follower_is_in_reach_along_each_axis) {
    auto runs = [](bool tsl) {
        ScriptedHost host;
        auto spec = swoopSpec(1);
        spec.player.sphereRadius = 2.0f;
        spec.enemies.front().sphereRadius = 2.0f;
        MinigameSession session(host);
        session.setTSL(tsl);
        session.load(spec, tarisTrack(), {MinigameTrack::fixed(glm::vec3(102.0f, 30.0f, -1.8f))}, {});
        session.motion().setSpeed(100.0f);
        session.motion().setMaxSpeed(100.0f);
        for (int i = 0; i < 60; ++i) {
            session.update(1.0f / 60.0f, MinigameInput());
        }
        return host.count("accelpad");
    };
    EXPECT_GT(runs(true), 0u);
    EXPECT_EQ(runs(false), 0u);
}

// The bike rides through a racer it cannot be pushed clear of: the scripts of
// the bump run at each check, as long as the two touch.
TEST(MinigameSession, a_bump_runs_its_scripts_as_often_at_any_frame_rate) {
    auto bumps = [](int framesPerSecond) {
        ScriptedHost host;
        auto spec = swoopSpec(1);
        spec.doBumping = true;
        spec.enemies.front().trigger = false;
        MinigameSession session(host);
        session.setTSL(true);
        session.load(spec, tarisTrack(), {MinigameTrack::fixed(glm::vec3(100.0f, 30.0f, 2.0f))}, {});
        session.motion().setSpeed(100.0f);
        session.motion().setMaxSpeed(100.0f);
        for (int i = 0; i < framesPerSecond; ++i) {
            session.update(1.0f / framesPerSecond, MinigameInput());
        }
        return static_cast<int>(host.count("accelpad"));
    };
    EXPECT_GT(bumps(60), 4);
    EXPECT_NEAR(bumps(5), bumps(60), 1);
    EXPECT_NEAR(bumps(144), bumps(60), 1);
}

TEST(MinigameSession, a_custom_event_runs_on_anim_event) {
    ScriptedHost host;
    MinigameSession session(host);
    auto spec = swoopSpec(1);
    spec.enemies.front().scripts.onAnimEvent = "onevent";
    // One event at the start of the track, which counts each time round, one
    // halfway along it, and one that is not custom.
    MinigameTrack track(glm::vec3(1000.0f), glm::mat4(1.0f), glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), {}, {}, 4.0f,
                        {{0.0f, "custom_start"}, {1.5f, "snd_turn"}, {2.0f, "custom_half"}}, "trk_test");
    session.load(spec, tarisTrack(), {track}, {});
    session.start();
    auto run = [&session](int frames) {
        for (int i = 0; i < frames; ++i) {
            session.update(0.1f, MinigameInput());
        }
    };
    run(10);
    const auto &racer = session.actors()[1];
    EXPECT_EQ(host.count("onevent"), 1u);
    EXPECT_EQ(racer.lastEvent, "start");
    EXPECT_EQ(racer.lastEventModelName, "trk_test");
    run(20);
    EXPECT_EQ(host.count("onevent"), 2u);
    EXPECT_EQ(racer.lastEvent, "half");
    run(15);
    EXPECT_EQ(host.count("onevent"), 3u);
    EXPECT_EQ(racer.lastEvent, "start");
}

TEST(MinigameSession, a_trigger_pad_raises_on_hit_follower_on_both_and_dies_to_the_script) {
    ScriptedHost host;
    std::vector<glm::vec3> pads {{100.0f, 30.0f, 2.0f}};
    auto session = makeSwoop(host, 1, pads);
    SwoopScripts scripts;
    scripts.session = session.get();
    scripts.gear = 1;
    scripts.install(host);
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    session->motion().setAcceleration(10.0f);
    int before = session->enemyCount();
    for (int i = 0; i < 30; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(scripts.boosts, 1);
    EXPECT_NEAR(session->motion().acceleration(), 11.0f, 1e-4f);
    EXPECT_EQ(session->player()->lastFollowerHit, 101u);
    EXPECT_EQ(session->actors()[1].lastFollowerHit, 100u);
    // -100 HP on a 1 HP pad kills it and takes it out of the enemy list.
    EXPECT_TRUE(session->actors()[1].dead);
    EXPECT_EQ(session->enemyCount(), before - 1);
    ASSERT_EQ(host.died.size(), 1u);
}

TEST(MinigameSession, a_bump_drops_a_kotor_bike_to_its_minimum_speed) {
    auto speedAfterBump = [](bool tsl, bool trigger, float minSpeed) {
        ScriptedHost host;
        auto spec = swoopSpec(1);
        spec.doBumping = true;
        spec.enemies.front().trigger = trigger;
        MinigameSession session(host);
        session.setTSL(tsl);
        session.load(spec, tarisTrack(), {MinigameTrack::fixed(glm::vec3(100.0f, 30.0f, 2.0f))}, {});
        session.setObjectId(0, 100);
        session.setObjectId(1, 101);
        session.motion().setSpeed(100.0f);
        session.motion().setMaxSpeed(100.0f);
        session.motion().setMinSpeed(minSpeed);
        for (int i = 0; i < 30 && session.player()->lastFollowerHit == 0; ++i) {
            session.update(kTick, MinigameInput());
        }
        EXPECT_EQ(session.player()->lastFollowerHit, 101u);
        return session.motion().speed();
    };
    EXPECT_FLOAT_EQ(speedAfterBump(false, false, 35.0f), 35.0f);
    // A bump does not speed up a bike slower than that.
    EXPECT_FLOAT_EQ(speedAfterBump(false, false, 150.0f), 100.0f);
    EXPECT_FLOAT_EQ(speedAfterBump(true, false, 35.0f), 100.0f);
    // A trigger is crossed, not bumped.
    EXPECT_FLOAT_EQ(speedAfterBump(false, true, 35.0f), 100.0f);
}

// The bike catches up with a racer 2 to its right. Pushed in the plane across
// the track, it ends up clear of it to the side.
TEST(MinigameSession, a_kotor_bump_pushes_the_bike_in_the_bump_plane) {
    ScriptedHost host;
    auto spec = swoopSpec(1);
    spec.doBumping = true;
    spec.bumpPlane = 2;
    spec.enemies.front().trigger = false;
    MinigameSession session(host);
    session.load(spec, tarisTrack(), {MinigameTrack::fixed(glm::vec3(102.0f, 30.0f, 2.0f))}, {});
    session.setObjectId(0, 100);
    session.setObjectId(1, 101);
    session.motion().setTunnelPositive(glm::vec3(20.0f, 0.0f, 0.0f));
    session.motion().setTunnelNegative(glm::vec3(-20.0f, 0.0f, 0.0f));
    for (int i = 0; i < 30 && session.player()->lastFollowerHit == 0; ++i) {
        session.update(kTick, MinigameInput());
    }
    ASSERT_EQ(session.player()->lastFollowerHit, 101u);
    EXPECT_NEAR(session.motion().offset().x, 2.0f - 6.1f, 1e-3f);
}

TEST(MinigameSession, the_invulnerability_window_counts_down_by_frame_time) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    auto player = session->player();
    player->invulnerableTime = player->invincePeriod;
    EXPECT_TRUE(player->invulnerable());
    for (int i = 0; i < 8; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_TRUE(player->invulnerable()); // 0.3 s is 9 updates
    session->update(kTick, MinigameInput());
    session->update(kTick, MinigameInput());
    EXPECT_FALSE(player->invulnerable());
    EXPECT_FLOAT_EQ(player->invulnerableTime, 0.0f);
}

TEST(MinigameSession, damage_defaults_and_scripted_overrides) {
    ScriptedHost host;
    auto spec = swoopSpec(1);
    spec.enemies[0].hitPoints = 100;
    spec.enemies[0].maxHitPoints = 100;
    spec.enemies[0].scripts = slots({{MinigameSlot::OnDeath, "sthdeath"}});
    spec.player.scripts = slots({{MinigameSlot::OnDamage, "hawkhit"}});
    MinigameSession session(host);
    session.load(spec, tarisTrack(), {MinigameTrack::fixed(glm::vec3(0.0f))}, {});
    session.setObjectId(0, 1);
    session.setObjectId(1, 2);
    auto &player = session.actors()[0];
    auto &enemy = session.actors()[1];

    // Without a script the change applies: a loss plays "damage".
    session.changeHitPoints(enemy, -30);
    EXPECT_EQ(enemy.hitPoints, 70);
    EXPECT_EQ(enemy.lastHPChange, -30);
    EXPECT_EQ(host.animations.front(), "damage");
    // A gain is capped at the maximum.
    session.changeHitPoints(enemy, 500);
    EXPECT_EQ(enemy.hitPoints, 100);

    // With an OnDamage script only the script runs; it asks for the default.
    int hawkhits = 0;
    host.scripts["hawkhit"] = [&](uint32_t) {
        ++hawkhits;
        session.defaultDamage(player);
    };
    session.changeHitPoints(player, -10);
    EXPECT_EQ(hawkhits, 1);
    EXPECT_EQ(player.hitPoints, 989);

    // Death runs OnDeath once; the script asks for the default death.
    int deaths = 0;
    host.scripts["sthdeath"] = [&](uint32_t) {
        ++deaths;
        session.defaultDeath(enemy);
    };
    session.changeHitPoints(enemy, -100);
    session.changeHitPoints(enemy, -100);
    EXPECT_EQ(deaths, 1);
    EXPECT_TRUE(enemy.dead);
    EXPECT_EQ(session.enemyCount(), 0);
    EXPECT_EQ(session.enemy(0), nullptr);
}

TEST(MinigameSession, the_enemy_list_shifts_when_an_enemy_dies) {
    ScriptedHost host;
    std::vector<glm::vec3> pads {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    auto session = makeSwoop(host, 3, pads);
    ASSERT_EQ(session->enemyCount(), 3);
    session->kill(*session->enemy(0));
    ASSERT_EQ(session->enemyCount(), 2);
    EXPECT_EQ(session->enemy(0)->objectId, 102u);
    EXPECT_EQ(session->enemy(1)->objectId, 103u);
}

TEST(MinigameSession, bullets_hit_through_on_hit_bullet_or_the_default) {
    ScriptedHost host;
    std::vector<glm::vec3> pads {{0.0f, 0.0f, 0.0f}};
    auto session = makeSwoop(host, 1, pads);
    auto &enemy = session->actors()[1];
    enemy.hitPoints = 100;
    session->bulletHit(enemy, 30, 2, 100, "hull");
    EXPECT_EQ(enemy.hitPoints, 70);
    EXPECT_EQ(enemy.lastBulletHitDamage, 30);
    EXPECT_EQ(enemy.lastBulletHitShooter, 100u);
    EXPECT_EQ(enemy.lastBulletHitPart, "hull");
}

TEST(MinigameSession, a_swoop_obstacle_runs_on_hit_obstacle_once_per_crossing) {
    ScriptedHost host;
    auto session = std::make_unique<MinigameSession>(host);
    MinigameSession::ObstaclePlacement buoy;
    buoy.name = "m03mg_mgo22";
    buoy.position = glm::vec3(100.0f, 60.0f, 0.0f);
    // Its near and its far side.
    buoy.hitbump = {MinigameFace {glm::vec3(97.0f, 58.0f, -1.0f), glm::vec3(103.0f, 58.0f, -1.0f), glm::vec3(100.0f, 58.0f, 5.0f)},
                    MinigameFace {glm::vec3(103.0f, 62.0f, -1.0f), glm::vec3(97.0f, 62.0f, -1.0f), glm::vec3(100.0f, 62.0f, 5.0f)}};
    session->load(swoopSpec(0), tarisTrack(), {}, {buoy});
    session->setObjectId(0, 1);
    session->setObjectId(1, 2);
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    for (int i = 0; i < 60; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("obstacle"), 1u);
    EXPECT_EQ(session->player()->lastObstacleHit, 2u);
}

namespace {

// A swoop session with one obstacle on the line of the Taris-shaped track,
// 60 units ahead; the bike rides at speed 100.
std::unique_ptr<MinigameSession> swoopWithObstacle(ScriptedHost &host,
                                                   bool tsl,
                                                   bool bikeScript,
                                                   const std::string &obstacleScript) {
    auto spec = swoopSpec(0);
    if (!bikeScript) {
        spec.player.scripts.onHitObstacle.clear();
    }
    MinigameObstacleSpec obstacleSpec;
    obstacleSpec.name = "mgo01";
    obstacleSpec.scripts.onHitFollower = obstacleScript;
    spec.obstacles.push_back(obstacleSpec);
    MinigameSession::ObstaclePlacement placement;
    placement.name = "mgo01";
    placement.position = glm::vec3(100.0f, 60.0f, 0.0f);
    placement.hitbump = {MinigameFace {glm::vec3(97.0f, 58.0f, -1.0f), glm::vec3(103.0f, 58.0f, -1.0f), glm::vec3(100.0f, 58.0f, 5.0f)}};
    auto session = std::make_unique<MinigameSession>(host);
    session->setTSL(tsl);
    session->load(spec, tarisTrack(), {}, {placement});
    session->setObjectId(0, 1);
    session->setObjectId(1, 2);
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    return session;
}

} // namespace

// The track goes round from its end, 4980 units on, to its start. The obstacle
// between them is not in the way.
TEST(MinigameSession, a_bike_whose_track_goes_round_hits_nothing_on_the_way_back) {
    ScriptedHost host;
    auto session = swoopWithObstacle(host, false, true, "");
    session->player()->setNumLoops(2);
    session->player()->trackTime = 47.99f;
    session->update(kTick, MinigameInput());
    ASSERT_LT(session->player()->trackTime, 1.0f);
    EXPECT_EQ(host.count("obstacle"), 0u);
}

// KotOR: a hit runs the bike's OnHitObstacle and the obstacle's OnHitFollower.
TEST(MinigameSession, a_kotor_obstacle_hit_runs_the_bikes_and_the_obstacles_scripts) {
    ScriptedHost host;
    auto session = swoopWithObstacle(host, false, true, "mine");
    for (int i = 0; i < 60; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("obstacle"), 1u);
    EXPECT_EQ(host.count("mine"), 1u);
    EXPECT_FALSE(session->player()->dead);
}

// TSL: the obstacle's script, and the bike's only when the obstacle has none.
TEST(MinigameSession, a_tsl_obstacle_hit_runs_the_obstacles_script_first) {
    {
        ScriptedHost host;
        auto session = swoopWithObstacle(host, true, true, "mine");
        for (int i = 0; i < 60; ++i) {
            session->update(kTick, MinigameInput());
        }
        EXPECT_EQ(host.count("mine"), 1u);
        EXPECT_EQ(host.count("obstacle"), 0u);
    }
    {
        ScriptedHost host;
        auto session = swoopWithObstacle(host, true, true, "");
        for (int i = 0; i < 60; ++i) {
            session->update(kTick, MinigameInput());
        }
        EXPECT_EQ(host.count("obstacle"), 1u);
    }
}

// With no script on either side, the default wrecks a KotOR bike. A TSL bike
// rides on.
TEST(MinigameSession, the_default_obstacle_hit_wrecks_a_kotor_bike) {
    for (bool tsl : {false, true}) {
        ScriptedHost host;
        auto session = swoopWithObstacle(host, tsl, false, "");
        for (int i = 0; i < 60; ++i) {
            session->update(kTick, MinigameInput());
        }
        EXPECT_NE(session->player()->lastObstacleHit, 0u);
        EXPECT_EQ(session->player()->dead, !tsl);
        EXPECT_EQ(host.died.size(), tsl ? 0u : 1u);
    }
}

// A barrier that runs across the course at a slant, from 60 units on at x 96 to
// 200 at x 120, is hit where it is: 83 units on for a bike at x 100.
TEST(MinigameSession, a_slanted_obstacle_is_hit_where_it_is) {
    ScriptedHost host;
    auto session = std::make_unique<MinigameSession>(host);
    MinigameSession::ObstaclePlacement barrier;
    barrier.name = "mgo01";
    barrier.hitbump = {MinigameFace {glm::vec3(96.0f, 60.0f, -1.0f), glm::vec3(120.0f, 200.0f, -1.0f), glm::vec3(108.0f, 130.0f, 20.0f)}};
    session->load(swoopSpec(0), tarisTrack(), {}, {barrier});
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    while (session->player()->position.y < 78.0f) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("obstacle"), 0u);
    while (session->player()->position.y < 88.0f) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("obstacle"), 1u);
}

// A hitbump the bike rides over, however near, is not hit.
TEST(MinigameSession, a_hitbump_below_the_bike_is_passed_over) {
    ScriptedHost host;
    auto session = std::make_unique<MinigameSession>(host);
    MinigameSession::ObstaclePlacement ramp;
    ramp.name = "mgo01";
    ramp.position = glm::vec3(100.0f, 60.0f, 0.0f);
    // Its top is a unit under the bike, a third of the bike's radius.
    ramp.hitbump = {MinigameFace {glm::vec3(90.0f, 58.0f, -1.0f), glm::vec3(110.0f, 58.0f, -1.0f), glm::vec3(100.0f, 58.0f, 1.0f)}};
    session->load(swoopSpec(0), tarisTrack(), {}, {ramp});
    session->setObjectId(0, 1);
    session->setObjectId(1, 2);
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    for (int i = 0; i < 60; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("obstacle"), 0u);
}

TEST(MinigameSession, a_movement_from_a_faces_plane_through_it_hits_it) {
    MinigameFace face {glm::vec3(-1.0f, 0.0f, -1.0f), glm::vec3(1.0f, 0.0f, -1.0f), glm::vec3(0.0f, 0.0f, 1.0f)};
    // The face's front is toward -Y.
    EXPECT_TRUE(minigameFaceHit(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), face).has_value());
    EXPECT_TRUE(minigameFaceHit(glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f), face).has_value());
    EXPECT_FALSE(minigameFaceHit(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 0.5f), face).has_value());
    EXPECT_FALSE(minigameFaceHit(glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), face).has_value());
}

// The TSL courses put arches over the track. Their hitbump starts above the
// bike, which passes under it.
TEST(MinigameSession, a_hitbump_above_the_bike_is_passed_under) {
    ScriptedHost host;
    auto session = std::make_unique<MinigameSession>(host);
    MinigameSession::ObstaclePlacement arch;
    arch.name = "510ond_mgc12";
    arch.position = glm::vec3(100.0f, 60.0f, 0.0f);
    arch.hitbump = {MinigameFace {glm::vec3(90.0f, 58.0f, 7.5f), glm::vec3(110.0f, 58.0f, 7.5f), glm::vec3(100.0f, 58.0f, 10.0f)}};
    session->load(swoopSpec(0), tarisTrack(), {}, {arch});
    session->setObjectId(0, 1);
    session->setObjectId(1, 2);
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    for (int i = 0; i < 60; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_EQ(host.count("obstacle"), 0u);
    EXPECT_EQ(session->player()->lastObstacleHit, 0u);
}

// The TSL jump: SWMG_SetJumpSpeed lifts the bike, the tunnel's Z limits are the
// ceiling and the floor, and gravity brings it down to the floor, below where it
// started.
TEST(MinigameSession, a_jump_rises_to_the_tunnel_ceiling_and_lands_on_its_floor) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->setTSL(true);
    session->motion().setTunnelPositive(glm::vec3(13.0f, 3.0f, 6.0f));
    session->motion().setTunnelNegative(glm::vec3(-13.0f, -3.0f, -1.0f));
    float ground = session->motion().offset().z;

    session->motion().setJumpSpeed(30.0f);
    session->update(kTick, MinigameInput());
    EXPECT_NEAR(session->motion().offset().z, ground + 30.0f * kTick - 0.5f * kMinigameGravity * kTick * kTick, 1e-4f);
    for (int i = 0; i < 9; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_GT(session->motion().offset().z, ground + 5.0f);
    EXPECT_LE(session->motion().offset().z, ground + 6.0f);
    EXPECT_LE(session->motion().jumpSpeed(), 0.0f);

    for (int i = 0; i < 60; ++i) {
        session->update(kTick, MinigameInput());
    }
    EXPECT_FLOAT_EQ(session->motion().offset().z, ground - 1.0f);
    EXPECT_FLOAT_EQ(session->motion().jumpSpeed(), 0.0f);
}

// Without a ceiling, a jump at 30 units per second (the speed the TSL jump
// script gives) stays in the air 2 * 30 / 45.8 = 1.31 s.
TEST(MinigameSession, a_jump_stays_in_the_air_for_the_time_gravity_gives) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->setTSL(true);
    session->motion().setTunnelPositive(glm::vec3(13.0f, 3.0f, 100.0f));
    session->motion().setTunnelNegative(glm::vec3(-13.0f, -3.0f, 0.0f));
    float ground = session->motion().offset().z;

    session->motion().setJumpSpeed(30.0f);
    int airborne = 0;
    float peak = ground;
    for (int i = 0; i < 300; ++i) {
        session->update(kTick, MinigameInput());
        if (session->motion().offset().z <= ground) {
            break;
        }
        peak = glm::max(peak, session->motion().offset().z);
        ++airborne;
    }
    float expected = 2.0f * 30.0f / kMinigameGravity;
    EXPECT_NEAR(airborne * kTick, expected, 2.0f * kTick);
    // Stepped at 1/30 s, the peak is within one update's rise of v^2 / 2g.
    EXPECT_NEAR(peak - ground, 30.0f * 30.0f / (2.0f * kMinigameGravity), 30.0f * kTick);
}

TEST(MinigameSession, a_force_throws_the_bike_sideways_and_up) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->setTSL(true);
    session->motion().setTunnelPositive(glm::vec3(13.0f, 3.0f, 6.0f));
    session->motion().setTunnelNegative(glm::vec3(-13.0f, -3.0f, 0.0f));
    float ground = session->motion().offset().z;

    session->motion().applyForce(glm::vec3(-40.0f, 0.0f, 30.0f));
    EXPECT_FLOAT_EQ(session->motion().lateralAcceleration(), 40.0f);
    session->update(kTick, MinigameInput());
    EXPECT_LT(session->motion().offset().x, -1.0f);
    EXPECT_NEAR(session->motion().offset().z, ground + 30.0f * kTick - 0.5f * kMinigameGravity * kTick * kTick, 1e-4f);
}

TEST(MinigameSession, a_bike_returned_to_the_start_waits_there_until_its_speed_is_set) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    auto player = session->player();
    glm::vec3 start = player->position;
    session->motion().setTunnelPositive(glm::vec3(13.0f, 0.0f, 0.0f));
    session->motion().setTunnelNegative(glm::vec3(-13.0f, 0.0f, 0.0f));
    session->motion().setSpeed(100.0f);
    session->motion().setMaxSpeed(100.0f);
    session->motion().setOffset(glm::vec3(5.0f, 0.0f, 0.0f));
    for (int i = 0; i < 30; ++i) {
        session->update(kTick, MinigameInput());
    }
    ASSERT_GT(player->position.y, start.y + 50.0f);

    session->returnToStart();
    session->update(kTick, MinigameInput());
    EXPECT_EQ(player->position, start);
    EXPECT_FLOAT_EQ(session->motion().speed(), 100.0f);

    session->motion().setSpeed(100.0f);
    session->update(kTick, MinigameInput());
    EXPECT_GT(player->position.y, start.y);
}

// A barrier across the track (the TSL courses have them) stops a bike on the
// ground. A bike that jumps before it passes over.
TEST(MinigameSession, a_jumping_bike_passes_over_a_hitbump) {
    auto run = [](bool jump) {
        ScriptedHost host;
        auto session = std::make_unique<MinigameSession>(host);
        session->setTSL(true);
        MinigameSession::ObstaclePlacement barrier;
        barrier.name = "510ond_mgc13";
        barrier.position = glm::vec3(100.0f, 60.0f, 0.0f);
        barrier.hitbump = {MinigameFace {glm::vec3(80.0f, 58.0f, -1.0f), glm::vec3(120.0f, 58.0f, -1.0f), glm::vec3(100.0f, 58.0f, 4.0f)}};
        session->load(swoopSpec(0), tarisTrack(), {}, {barrier});
        session->setObjectId(0, 1);
        session->setObjectId(1, 2);
        session->motion().setTunnelPositive(glm::vec3(13.0f, 3.0f, 6.0f));
        session->motion().setTunnelNegative(glm::vec3(-13.0f, -3.0f, 0.0f));
        session->motion().setSpeed(100.0f);
        session->motion().setMaxSpeed(100.0f);
        if (jump) {
            session->motion().setJumpSpeed(30.0f);
        }
        for (int i = 0; i < 60; ++i) {
            session->update(kTick, MinigameInput());
        }
        return host.count("obstacle");
    };
    EXPECT_EQ(run(false), 1u);
    EXPECT_EQ(run(true), 0u);
}

TEST(MinigameSession, a_segment_that_passes_a_follower_still_touches_it) {
    // At speed the bike covers more than a pad's diameter in one update; the
    // test is over the movement, not between end points.
    EXPECT_NEAR(minigameClosestApproach(glm::vec3(0.0f, -10.0f, 0.0f), glm::vec3(0.0f, 10.0f, 0.0f),
                                        glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f)),
                1.0f, 1e-5f);
    // A racer 8 ahead at the same speed stays 8 ahead, however far both move.
    EXPECT_NEAR(minigameClosestApproach(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 10.0f, 0.0f),
                                        glm::vec3(0.0f, 8.0f, 0.0f), glm::vec3(0.0f, 18.0f, 0.0f)),
                8.0f, 1e-5f);
}

TEST(MinigameSession, the_separation_of_two_paths_is_the_gap_along_its_widest_axis) {
    // Two paths that cross one above the other.
    EXPECT_NEAR(minigamePathSeparation(glm::vec3(0.0f, -10.0f, 0.0f), glm::vec3(0.0f, 10.0f, 0.0f),
                                       glm::vec3(-10.0f, 0.0f, 1.0f), glm::vec3(10.0f, 0.0f, 1.0f)),
                1.0f, 1e-5f);
    // Side by side, 3 across and 2 up: 3, not the 3.6 between them.
    EXPECT_NEAR(minigamePathSeparation(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 10.0f, 0.0f),
                                       glm::vec3(3.0f, 0.0f, 2.0f), glm::vec3(3.0f, 10.0f, 2.0f)),
                3.0f, 1e-5f);
    // What stands still is measured from where the other set out, not from
    // where it passes.
    EXPECT_NEAR(minigamePathSeparation(glm::vec3(0.0f, -10.0f, 0.0f), glm::vec3(0.0f, 10.0f, 0.0f),
                                       glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f)),
                10.0f, 1e-5f);
}

TEST(MinigameSession, an_infinite_tunnel_axis_is_not_held) {
    ScriptedHost host;
    auto session = makeSwoop(host, 0, {});
    session->motion().setTunnelPositive(glm::vec3(20.0f, 0.0f, 0.0f));
    session->motion().setTunnelNegative(glm::vec3(-20.0f, 0.0f, 0.0f));
    session->motion().setOffset(glm::vec3(30.0f, 0.0f, 0.0f));
    EXPECT_FLOAT_EQ(session->motion().offset().x, 20.0f);
    session->motion().setTunnelInfinite(glm::vec3(1.0f, 0.0f, 0.0f));
    session->motion().setOffset(glm::vec3(30.0f, 0.0f, 0.0f));
    EXPECT_FLOAT_EQ(session->motion().offset().x, 30.0f);
}

// The layout places the obstacles. The area names the scripts of some, and the
// first with the name has them.
TEST(MinigameSession, an_obstacle_has_the_scripts_under_its_name) {
    ScriptedHost host;
    MinigameSession session(host);
    auto spec = swoopSpec(0);
    MinigameObstacleSpec mine;
    mine.name = "MGO02";
    mine.scripts.onHitFollower = "mine";
    spec.obstacles.push_back(mine);
    std::vector<MinigameSession::ObstaclePlacement> obstacles(3);
    obstacles[0].name = "mgo01";
    obstacles[1].name = "mgo02";
    obstacles[2].name = "mgo02";
    session.load(spec, tarisTrack(), {}, obstacles);
    ASSERT_EQ(session.obstacleCount(), 3);
    const auto slot = static_cast<size_t>(MinigameSlot::OnHitFollower);
    EXPECT_EQ(session.obstacle(0)->scripts[slot], "");
    EXPECT_EQ(session.obstacle(1)->scripts[slot], "mine");
    EXPECT_EQ(session.obstacle(2)->scripts[slot], "");
}

TEST(MinigameSession, only_an_obstacle_is_removed_by_a_script) {
    ScriptedHost host;
    MinigameSession session(host);
    std::vector<MinigameSession::ObstaclePlacement> obstacles(2);
    session.load(swoopSpec(1), tarisTrack(), {MinigameTrack::fixed(glm::vec3(0.0f))}, obstacles);
    session.setObjectId(3, 103);
    session.removeObstacle(*session.obstacle(0));
    ASSERT_EQ(session.obstacleCount(), 1);
    EXPECT_EQ(session.obstacle(0)->objectId, 103u);
    session.removeObstacle(*session.enemy(0));
    session.removeObstacle(*session.player());
    EXPECT_EQ(session.enemyCount(), 1);
    EXPECT_TRUE(session.player()->listed);
}

TEST(MinigameSession, a_scripted_race_runs_from_the_countdown_to_the_finish) {
    RaceResult race = runRace();
    ASSERT_GT(race.raceTime, 0.0f);
    EXPECT_GT(race.boosts, 0);
    EXPECT_GT(race.finish.y, 3800.0f);
    // Five gears and a few pads: in the range of the Taris beat time (38.43 s).
    EXPECT_GT(race.raceTime, 25.0f);
    EXPECT_LT(race.raceTime, 50.0f);
    // Running it again gives the same race.
    RaceResult again = runRace();
    EXPECT_EQ(race.raceTime, again.raceTime);
    EXPECT_EQ(race.ticks, again.ticks);
    EXPECT_EQ(race.finish, again.finish);
}
