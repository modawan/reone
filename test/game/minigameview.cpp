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
#include <optional>

#include <gtest/gtest.h>

#include "reone/game/minigameview.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/clipplayer.h"
#include "reone/scene/node/model.h"
#include "reone/system/framerate.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::game;
using namespace reone::graphics;
using namespace reone::scene;

namespace {

/** The nodes of a model with a dial and a radar, and of its clips. */
struct HudNodes {
    std::shared_ptr<ModelNode> root {makeNode(0, "root_node", true, nullptr)};
    std::shared_ptr<ModelNode> dial {makeNode(1, "dial", true, root.get())};
    std::shared_ptr<ModelNode> radar {makeNode(2, "radar", true, root.get())};
};

// A clip that holds the dial at a point along x, the radar as it is, or both,
// for its length of a second. It has every node, moved or not.
std::shared_ptr<Animation> makeHudClip(const std::string &name, std::optional<float> dial, bool radar, float transitionTime = 0.0f) {
    const HudNodes nodes;
    if (dial) {
        nodes.dial->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(*dial, 0.0f, 0.0f));
    }
    if (radar) {
        nodes.radar->quaternionTracks()[ControllerTypes::orientation].add(0.0f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    }
    return newClip(name, 1.0f, transitionTime, "", nodes.root, std::vector<Animation::Event>());
}

/** The model, with the clips it is made with. */
struct HudFixture : TestScene {
    std::shared_ptr<ModelSceneNode> node;
    MinigameAnimator animator;

    explicit HudFixture(std::vector<std::shared_ptr<Animation>> clips) {
        node = makeNode<ModelSceneNode>(std::make_shared<Model>("hud", 0, HudNodes().root, std::move(clips), "", 1.0f), ModelUsage::Placeable);
        node->init();
    }

    float dial() const { return NamedNode(*node, "dial").localTransform()[3].x; }
};

} // namespace

// The swoop bike's lean is a pose held under the layers the scripts play: the
// gear clip goes on running while the lean changes clip, and a bike without a
// clip for the level pose just rests.
TEST(MinigameAnimator, a_pose_sits_under_the_script_layers_and_replaces_the_last_clip) {
    HudFixture fixture({makeHudClip("gear1", std::nullopt, true), makeHudClip("bankl_06", 1.0f, false), makeHudClip("bankr_05", 2.0f, false)});
    auto &bike = *fixture.node;
    auto &animator = fixture.animator;
    ASSERT_TRUE(animator.play(bike, "gear1", true, false, true));

    // Scripts name animations in any case; the first clip has nothing to replace.
    EXPECT_TRUE(animator.pose(bike, "BankR_05", ""));
    EXPECT_EQ(bike.animationChannelCount(), 2u);

    // A new clip replaces the last, on either side.
    EXPECT_TRUE(animator.pose(bike, "BankL_06", "BankR_05"));
    EXPECT_EQ(bike.animationChannelCount(), 2u);
    EXPECT_FALSE(bike.isAnimationPlaying("bankr_05"));
    EXPECT_TRUE(bike.isAnimationPlaying("bankl_06"));

    // Level: the bike has no Ready_01, so the clip comes off and nothing replaces it.
    EXPECT_FALSE(animator.pose(bike, "Ready_01", "BankL_06"));
    EXPECT_EQ(bike.animationChannelCount(), 1u);

    // The script's layer ran through all of it.
    EXPECT_TRUE(bike.isAnimationPlaying("gear1"));
}

// A dashboard's readouts: a clip a script plays takes the place of one that
// moves the same nodes, and runs beside one that moves others.
TEST(MinigameAnimator, a_clip_replaces_only_one_that_moves_the_same_nodes) {
    HudFixture fixture({makeHudClip("secone3", 1.0f, false), makeHudClip("secone4", 1.0f, false),
                        makeHudClip("hudrot_010", std::nullopt, true), makeHudClip("both", 1.0f, true)});
    auto &hud = *fixture.node;
    auto &animator = fixture.animator;
    animator.play(hud, "SecOne3", true, false, true);
    animator.play(hud, "HudRot_010", true, false, true);
    EXPECT_TRUE(hud.isAnimationPlaying("secone3"));

    animator.play(hud, "SecOne4", true, false, true);
    EXPECT_FALSE(hud.isAnimationPlaying("secone3"));
    EXPECT_TRUE(hud.isAnimationPlaying("secone4"));
    EXPECT_TRUE(hud.isAnimationPlaying("hudrot_010"));

    // It moves the nodes of both, which neither does alone.
    animator.play(hud, "both", true, false, true);
    EXPECT_EQ(hud.animationChannelCount(), 3u);
}

// What a race's scripts ask of the camera every heartbeat: a shake without
// overlay, and over it a distance by speed. The distance alone shows, and it
// goes on from one heartbeat to the next.
TEST(MinigameAnimator, an_overlay_covers_a_clip_without_overlay_that_moves_the_same_nodes) {
    // Arbitrary, but the transition is many heartbeats long.
    const int transitionBeats = 20;
    const float transitionTime = transitionBeats * kReferenceFrameTime;
    HudFixture fixture({makeHudClip("near", 1.0f, false, transitionTime), makeHudClip("far", 3.0f, false, transitionTime),
                        makeHudClip("shake", 0.0f, false), makeHudClip("boost", 0.0f, false)});
    auto &hud = *fixture.node;
    auto &animator = fixture.animator;
    const auto heartbeats = [&](const std::string &distance, int count) {
        for (int beat = 0; beat < count; ++beat) {
            animator.play(hud, "shake", true, false, false);
            animator.play(hud, distance, true, false, true);
            hud.update(kReferenceFrameTime);
        }
    };
    animator.play(hud, "shake", true, false, true);
    heartbeats("near", transitionBeats);
    EXPECT_NEAR(1.0f, fixture.dial(), 1e-5);
    EXPECT_FALSE(hud.isAnimationPlaying("shake"));

    // The next distance takes over from there, a tenth of the way at most in
    // its first heartbeat, and arrives.
    heartbeats("far", 1);
    EXPECT_GT(fixture.dial(), 1.0f);
    EXPECT_LT(fixture.dial(), 1.2f);
    heartbeats("far", transitionBeats - 1);
    EXPECT_NEAR(3.0f, fixture.dial(), 1e-5);

    // A boost, which some scripts ask for as an overlay, leaves it there.
    for (bool overlay : {false, true}) {
        EXPECT_TRUE(animator.play(hud, "boost", false, false, overlay));
        hud.update(kReferenceFrameTime);
        EXPECT_NEAR(3.0f, fixture.dial(), 1e-5) << "overlay " << overlay;
    }

    // With the distance off, the next request without overlay shows.
    animator.remove(hud, "far");
    EXPECT_TRUE(animator.play(hud, "shake", true, false, false));
    hud.update(kReferenceFrameTime);
    EXPECT_NEAR(0.0f, fixture.dial(), 1e-5);
}

// A model plays one clip without overlay at a time, whatever each moves, and
// whether or not the new one shows. An overlay runs through that.
TEST(MinigameAnimator, a_clip_without_overlay_stops_the_one_before) {
    for (bool covered : {false, true}) {
        SCOPED_TRACE(covered);
        HudFixture fixture({makeHudClip("gear0", std::nullopt, true), makeHudClip("shake", 1.0f, false),
                            makeHudClip("distance", 2.0f, false), makeHudClip("both", 1.0f, true)});
        auto &hud = *fixture.node;
        auto &animator = fixture.animator;
        const std::string overlay {covered ? "distance" : "both"};
        animator.play(hud, overlay, true, false, true);
        animator.play(hud, "gear0", true, false, false);
        ASSERT_TRUE(hud.isAnimationPlaying("gear0"));

        animator.play(hud, "shake", true, false, false);

        EXPECT_FALSE(hud.isAnimationPlaying("gear0"));
        EXPECT_EQ(!covered, hud.isAnimationPlaying("shake"));
        EXPECT_TRUE(hud.isAnimationPlaying(overlay));
    }
}

// A loop asked for again as an overlay is one from then on, and a clip without
// overlay leaves it running.
TEST(MinigameAnimator, a_loop_asked_for_again_takes_the_overlay_of_the_new_request) {
    HudFixture fixture({makeHudClip("gear0", std::nullopt, true), makeHudClip("boost", 1.0f, false)});
    auto &bike = *fixture.node;
    fixture.animator.play(bike, "gear0", true, false, false);
    bike.update(0.25f);
    fixture.animator.play(bike, "gear0", true, false, true);

    fixture.animator.play(bike, "boost", false, false, false);

    ASSERT_TRUE(bike.isAnimationPlaying("gear0"));
    EXPECT_TRUE(bike.isAnimationPlaying("boost"));
    // It has gone on from where it was.
    EXPECT_FLOAT_EQ(0.25f, bike.animationChannels().back().time);
}

// An obstacle loops a clip of its own, which no script asked for. The hit a
// script plays on it takes that clip's place.
TEST(MinigameAnimator, a_clip_played_once_replaces_a_loop_no_script_asked_for) {
    HudFixture fixture({makeHudClip("ready", 1.0f, false), makeHudClip("hit", 2.0f, false)});
    auto &obstacle = *fixture.node;
    obstacle.playAnimation("ready", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));

    fixture.animator.play(obstacle, "hit", false, false, true);
    obstacle.update(kReferenceFrameTime);

    EXPECT_NEAR(2.0f, fixture.dial(), 1e-5);
}

// A clip that waited its turn starts as the overlay it was asked for, or not.
// One that would be hidden does not hold up those after it.
TEST(MinigameAnimator, a_queued_clip_keeps_its_overlay) {
    for (bool overlay : {false, true}) {
        SCOPED_TRACE(overlay);
        HudFixture fixture({makeHudClip("distance", 1.0f, false), makeHudClip("boost", 2.0f, false),
                            makeHudClip("radar", std::nullopt, true), makeHudClip("next", 3.0f, true)});
        auto &hud = *fixture.node;
        auto &animator = fixture.animator;
        animator.play(hud, "distance", true, false, true);
        animator.play(hud, "boost", false, false, true);
        animator.play(hud, "radar", false, true, overlay);
        ASSERT_TRUE(hud.isAnimationPlaying("radar"));
        animator.play(hud, "next", true, true, overlay);
        ASSERT_FALSE(hud.isAnimationPlaying("next"));

        // The radar's clip is a second long.
        animator.update(1.0f);
        ASSERT_TRUE(hud.isAnimationPlaying("next"));
        const auto &next = hud.animationChannels().front();
        EXPECT_EQ(overlay, (next.properties.flags & AnimationFlags::overlay) != 0);
    }
}
