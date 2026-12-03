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

#include <gtest/gtest.h>

#include "reone/game/gui/idlecycle.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/options.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/model.h"

#include "../fixtures/audio.h"
#include "../fixtures/graphics.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::game;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace {

// A character with a one-second pause and two half-second gestures, idling
// with a gesture due every 1.5 seconds.
struct IdleFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelSceneNode> character;
    float time {0.0f};

    IdleFixture() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

        auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto animation = [](const std::string &name, float length) {
            auto animRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
            animRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
            animRoot->vectorTracks()[ControllerTypes::position].add(length, glm::vec3(1.0f, 0.0f, 0.0f));
            return std::make_shared<Animation>(name, length, 0.1f, "root_node", animRoot, std::vector<Animation::Event>());
        };
        auto animations = std::vector<std::shared_ptr<Animation>> {
            animation("pause", 1.0f), animation("gesture_a", 0.5f), animation("gesture_b", 0.5f)};
        auto model = std::make_shared<Model>("character", 0, rootNode, animations, "", 1.0f);
        character = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        character->init();
    }

    static IdleCycle::Settings settings(std::string pause = "pause") {
        IdleCycle::Settings settings;
        settings.pauses = {std::move(pause)};
        settings.gestures = {"gesture_a", "gesture_b"};
        settings.minWait = 1.5f;
        return settings;
    }

    // Runs the character and the cycle on to \p until seconds, a twentieth of
    // a second at a time.
    void runTo(IdleCycle &idle, float until) {
        static constexpr float kStep = 0.05f;
        while (time + 0.5f * kStep < until) {
            character->update(kStep);
            idle.update(kStep);
            time += kStep;
        }
    }

    // The base channel's animation, whether it loops, and whether it is over;
    // none, no and no without a base channel.
    std::string baseName() const {
        auto channel = character->baseAnimationChannel();
        return channel && channel->get().anim ? channel->get().anim->name() : std::string();
    }

    bool baseLoops() const {
        auto channel = character->baseAnimationChannel();
        return channel && (channel->get().properties.flags & AnimationFlags::loop);
    }

    bool baseFinished() const {
        auto channel = character->baseAnimationChannel();
        return channel && channel->get().finished;
    }
};

bool isGesture(const std::string &name) {
    return name == "gesture_a" || name == "gesture_b";
}

} // namespace

TEST(IdleCycle, a_due_gesture_waits_for_the_pause_to_end_its_loop_and_the_pause_comes_back_after) {
    IdleFixture fixture;
    IdleCycle idle(IdleFixture::settings());
    idle.restartWait(false);
    idle.start(fixture.character);

    // Before the gesture falls due the character loops its pause.
    fixture.runTo(idle, 1.25f);
    EXPECT_EQ("pause", fixture.baseName());
    EXPECT_TRUE(fixture.baseLoops());

    // Due at 1.5 seconds, half way round its pause, it plays the pause on to
    // its end at 2 seconds and no further.
    fixture.runTo(idle, 1.75f);
    EXPECT_EQ("pause", fixture.baseName());
    EXPECT_FALSE(fixture.baseLoops());
    EXPECT_FALSE(fixture.baseFinished());

    // Then it gestures, for half a second, and pauses again.
    fixture.runTo(idle, 2.25f);
    EXPECT_TRUE(isGesture(fixture.baseName()));
    fixture.runTo(idle, 2.75f);
    EXPECT_EQ("pause", fixture.baseName());
    EXPECT_TRUE(fixture.baseLoops());
}

TEST(IdleCycle, a_wait_restarted_now_falls_due_at_the_next_update) {
    IdleFixture fixture;
    IdleCycle idle(IdleFixture::settings());
    idle.start(fixture.character);
    idle.restartWait(true);

    fixture.runTo(idle, 0.25f);
    EXPECT_EQ("pause", fixture.baseName());
    EXPECT_FALSE(fixture.baseLoops());
}

TEST(IdleCycle, a_gesture_that_falls_due_while_the_character_is_not_pausing_changes_nothing) {
    IdleFixture fixture;
    auto settings = IdleFixture::settings();
    // A gesture falls due every 0.4 seconds, so several fall due while the
    // pause ends its loop and the gesture plays.
    settings.minWait = 0.4f;
    IdleCycle idle(settings);
    idle.restartWait(false);
    idle.start(fixture.character);

    // Due at 0.4 seconds, the pause ends its loop at 1 second, the gesture
    // plays until 1.5 seconds, and the character then pauses again.
    fixture.runTo(idle, 0.9f);
    EXPECT_EQ("pause", fixture.baseName());
    EXPECT_FALSE(fixture.baseLoops());
    fixture.runTo(idle, 1.25f);
    EXPECT_TRUE(isGesture(fixture.baseName()));
    fixture.runTo(idle, 1.55f);
    EXPECT_EQ("pause", fixture.baseName());
}

TEST(IdleCycle, a_character_without_its_pause_gestures_at_once_and_never_twice_alike_in_a_row) {
    IdleFixture fixture;
    IdleCycle idle(IdleFixture::settings("missing"));
    idle.restartWait(false);
    idle.start(fixture.character);

    // Due at 1.5 seconds, it gestures at once, and holds the gesture's end.
    fixture.runTo(idle, 1.6f);
    ASSERT_TRUE(isGesture(fixture.baseName()));
    const std::string first = fixture.baseName();
    fixture.runTo(idle, 2.9f);
    EXPECT_EQ(first, fixture.baseName());

    // The next, due at 3 seconds, is the other gesture.
    fixture.runTo(idle, 3.1f);
    ASSERT_TRUE(isGesture(fixture.baseName()));
    EXPECT_NE(first, fixture.baseName());
}

TEST(IdleCycle, a_stopped_cycle_leaves_the_character_alone) {
    IdleFixture fixture;
    IdleCycle idle(IdleFixture::settings());
    idle.restartWait(false);
    idle.start(fixture.character);
    idle.stop();

    fixture.runTo(idle, 2.5f);
    EXPECT_EQ("pause", fixture.baseName());
    EXPECT_TRUE(fixture.baseLoops());
}
