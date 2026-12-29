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

#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/cliphost.h"
#include "reone/scene/clipplayer.h"
#include "reone/system/framerate.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

namespace {

/** Has no parts, and hears nothing. */
struct NullHost : IClipHost {
    void onClipEvent(const std::string &) override {}
    void onClipLooped(const std::string &) override {}
    AnimatedKeys animatedKeys(uint32_t) const override { return {}; }
    glm::vec3 animatedValue(uint32_t, ControllerType) const override { return glm::vec3(0.0f); }
    void setAnimatedValue(uint32_t, ControllerType, const glm::vec3 &) override {}
};

// An arm with a hand and a leg beside it, with a clip that swings the arm for a
// second and one that holds the leg.
struct LimbFixture {
    std::shared_ptr<ModelNode> root {graphics::makeNode(0, "root", true, nullptr)};
    std::shared_ptr<ModelNode> arm {graphics::makeNode(1, "arm", true, root.get())};
    std::shared_ptr<ModelNode> hand {graphics::makeNode(2, "hand", true, arm.get())};
    std::shared_ptr<ModelNode> leg {graphics::makeNode(3, "leg", true, root.get())};
    std::shared_ptr<Animation> swing;
    std::shared_ptr<Animation> stand {makeStanceClip("stand", {{leg.get(), {.place = {0.0f, 0.0f, -1.0f}}}})};
    std::unique_ptr<Model> model;
    NullHost host;
    std::unique_ptr<ClipPlayer> player;

    LimbFixture() {
        auto clipRoot = graphics::makeNode(0, "root", false, nullptr);
        auto clipArm = graphics::makeNode(1, "arm", false, clipRoot.get());
        clipArm->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        clipArm->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 0.0f, 0.0f));
        swing = newClip("swing", 1.0f, 0.0f, "root", clipRoot, std::vector<Animation::Event>());
        model = std::make_unique<Model>("limbs", 0, root, std::vector<std::shared_ptr<Animation>> {swing, stand}, "", 1.0f);
        player = std::make_unique<ClipPlayer>(*model, host);
    }

    void play(const std::shared_ptr<Animation> &clip, int flags = 0) {
        auto properties = AnimationProperties::fromFlags(flags);
        properties.scale = 1.0f;
        player->play(clip, nullptr, properties);
    }

    std::vector<bool> moved() const {
        std::vector<bool> moved;
        for (const auto &node : {root, arm, hand, leg}) {
            moved.push_back(player->hasMoved(node->index()));
        }
        return moved;
    }
};

} // namespace

TEST(ClipPlayer, tells_the_nodes_its_clips_have_moved_and_those_below_them_from_the_rest) {
    LimbFixture fixture;
    fixture.play(fixture.swing);
    EXPECT_EQ((std::vector<bool> {false, false, false, false}), fixture.moved());

    fixture.player->advance(kReferenceFrameTime);
    EXPECT_EQ((std::vector<bool> {false, true, true, false}), fixture.moved());

    // The arm stays where the clip before left it.
    fixture.play(fixture.stand);
    fixture.player->advance(kReferenceFrameTime);
    EXPECT_EQ((std::vector<bool> {false, true, true, true}), fixture.moved());
}

TEST(ClipPlayer, has_a_new_revision_only_while_a_clip_moves_a_node) {
    LimbFixture fixture;
    fixture.play(fixture.swing, AnimationFlags::hold);
    const auto isNewAfter = [&fixture](float dt) {
        const uint32_t before = fixture.player->revision();
        fixture.player->advance(dt);
        return fixture.player->revision() != before;
    };

    EXPECT_TRUE(isNewAfter(0.75f));
    EXPECT_TRUE(isNewAfter(0.75f)) << "as it comes to its end";
    EXPECT_FALSE(isNewAfter(0.75f)) << "held at its end";

    fixture.play(fixture.swing, AnimationFlags::loop);
    EXPECT_TRUE(isNewAfter(0.25f)) << "as it starts again";
    fixture.player->pause();
    EXPECT_FALSE(isNewAfter(0.25f)) << "paused";
}

TEST(ClipPlayer, has_a_new_revision_as_soon_as_a_clip_is_taken_off_or_put_at_another_time) {
    LimbFixture fixture;
    const auto armAt = [&fixture]() {
        std::vector<glm::mat4x3> posed;
        fixture.player->pose(posed);
        return posed[fixture.arm->index()][3];
    };
    fixture.play(fixture.swing, AnimationFlags::hold);
    fixture.play(makeStanceClip("raise", {{fixture.arm.get(), {.place = {0.0f, 0.0f, 2.0f}}}}), AnimationFlags::layer | AnimationFlags::loop);
    fixture.player->advance(2.0f);
    ASSERT_EQ(glm::vec3(0.0f, 0.0f, 2.0f), armAt());

    uint32_t before = fixture.player->revision();
    fixture.player->removeLayers();
    EXPECT_EQ(glm::vec3(1.0f, 0.0f, 0.0f), armAt());
    EXPECT_NE(before, fixture.player->revision());

    before = fixture.player->revision();
    fixture.player->pause();
    fixture.player->setTime(0.25f);
    EXPECT_EQ(glm::vec3(0.25f, 0.0f, 0.0f), armAt());
    EXPECT_NE(before, fixture.player->revision());
}
