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

#include <gtest/gtest.h>

#include "reone/game/minigameview.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/node/model.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::game;
using namespace reone::graphics;
using namespace reone::scene;

// The swoop bike's lean is a pose held under the layers the scripts play: the
// gear clip goes on running while the lean changes clip, and a bike without a
// clip for the level pose just rests.
TEST(MinigameAnimator, a_pose_sits_under_the_script_layers_and_replaces_the_last_clip) {
    TestScene test;

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    std::vector<std::shared_ptr<Animation>> animations;
    for (const char *name : {"gear1", "bankl_06", "bankr_05"}) {
        auto animRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        animations.push_back(std::make_shared<Animation>(name, 0.0f, 0.0f, "", animRoot, std::vector<Animation::Event>()));
    }
    auto model = std::make_shared<Model>("bike", 0, rootNode, animations, "", 1.0f);
    const auto bikeNode = test.makeNode<ModelSceneNode>(model, ModelUsage::Placeable);
    auto &bike = *bikeNode;
    bike.init();

    MinigameAnimator animator;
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
// moves the same nodes, and runs beside one that moves others. Each has every
// node, moved or not.
TEST(MinigameAnimator, a_clip_replaces_only_one_that_moves_the_same_nodes) {
    TestScene test;

    const auto makeClip = [](const std::string &name, bool dial, bool radar) {
        auto root = makeNode(0, "root_node", true, nullptr);
        auto dialNode = makeNode(1, "dial", true, root.get());
        auto radarNode = makeNode(2, "radar", true, root.get());
        if (dial) {
            dialNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(1.0f));
        }
        if (radar) {
            radarNode->quaternionTracks()[ControllerTypes::orientation].add(0.0f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        }
        return std::make_shared<Animation>(name, 1.0f, 0.0f, "", root, std::vector<Animation::Event>());
    };
    auto root = makeNode(0, "root_node", true, nullptr);
    makeNode(1, "dial", true, root.get());
    makeNode(2, "radar", true, root.get());
    std::vector<std::shared_ptr<Animation>> clips {makeClip("secone3", true, false), makeClip("secone4", true, false),
                                                   makeClip("hudrot_010", false, true), makeClip("both", true, true)};
    const auto hudNode = test.makeNode<ModelSceneNode>(std::make_shared<Model>("hud", 0, root, clips, "", 1.0f), ModelUsage::Placeable);
    auto &hud = *hudNode;
    hud.init();

    MinigameAnimator animator;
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
