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

#include <functional>

#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/model.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

namespace {

/** Does with an event what the test says. */
struct Listener : IAnimationEventListener {
    std::function<void(const std::string &)> react;

    void onEventSignalled(const std::string &name) override { react(name); }
};

/** A scene of models that each swing a hand a metre along X in a second. */
struct SwingScene : TestScene {
    std::shared_ptr<CameraSceneNode> camera;
    std::vector<std::string> heard;

    SwingScene() {
        camera = scene->newCamera();
        camera->setPerspectiveProjection(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
        scene->setActiveCamera(camera.get());
    }

    /** A model whose swing, the clip it plays, has the events named, a quarter of a second in. */
    std::shared_ptr<ModelSceneNode> newSwinger(const std::vector<std::string> &names) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        root->addChild(std::make_shared<ModelNode>(1, "hand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get()));
        auto clipRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        auto clipHand = std::make_shared<ModelNode>(1, "hand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, clipRoot.get());
        clipHand->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        clipHand->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 0.0f, 0.0f));
        clipRoot->addChild(clipHand);
        std::vector<Animation::Event> events;
        std::ranges::transform(names, std::back_inserter(events), [](const auto &name) { return Animation::Event {0.25f, name}; });
        auto model = std::make_shared<Model>(
            "swinger", 0, root, std::vector<std::shared_ptr<Animation>> {std::make_shared<Animation>("swing", 1.0f, 0.0f, "root_node", clipRoot, std::move(events))}, "", 1.0f);
        model->init();
        auto node = scene->newModel(model, ModelUsage::Creature);
        // The camera sees none of them, and a model out of view is not posed.
        node->setCullingEnabled(false);
        node->playAnimation("swing");
        return node;
    }

    /** Has \p model's events kept in heard. */
    void hear(ModelSceneNode &model) {
        listenWith(model, [this](const std::string &name) { heard.push_back(name); });
    }

    void listenWith(ModelSceneNode &model, std::function<void(const std::string &)> react) {
        _listeners.push_back(std::make_unique<Listener>());
        _listeners.back()->react = std::move(react);
        model.setAnimationEventListener(*_listeners.back());
    }

private:
    std::vector<std::unique_ptr<Listener>> _listeners;
};

} // namespace

TEST(AnimationEvents, are_heard_in_the_order_of_the_models_and_of_the_clip_with_an_attached_model_before_its_own) {
    SwingScene test;
    auto first = test.newSwinger({"first", "first again"});
    auto held = test.newSwinger({"held"});
    auto second = test.newSwinger({"second"});
    for (auto &model : {first, held, second}) {
        test.hear(*model);
    }
    second->attach("hand", *held);
    test.scene->addRoot(first);
    test.scene->addRoot(second);

    test.scene->update(0.5f);
    test.scene->update(0.25f);

    EXPECT_EQ((std::vector<std::string> {"first", "first again", "held", "second"}), test.heard);
}

TEST(AnimationEvents, are_heard_from_models_out_of_view_and_not_from_ones_switched_off) {
    SwingScene test;
    auto away = test.newSwinger({"away"});
    auto off = test.newSwinger({"off"});
    away->setCullingEnabled(true);
    away->setLocalTransform(glm::translate(glm::vec3(0.0f, 1000.0f, 0.0f)));
    off->setEnabled(false);
    for (auto &model : {away, off}) {
        test.hear(*model);
        test.scene->addRoot(model);
    }

    test.scene->update(0.125f);
    ASSERT_TRUE(away->isCulled());
    test.scene->update(0.25f);

    EXPECT_EQ(std::vector<std::string> {"away"}, test.heard);
}

// As a spark at the moment of a hit.
TEST(AnimationEvents, can_add_a_model_that_is_stepped_and_culled_with_the_rest_in_the_same_update) {
    SwingScene test;
    auto fighter = test.newSwinger({"hit"});
    auto spark = test.newSwinger({});
    spark->setCullingEnabled(true);
    spark->setLocalTransform(glm::translate(glm::vec3(0.0f, 1000.0f, 0.0f)));
    test.scene->addRoot(fighter);
    test.listenWith(*fighter, [&](const std::string &) { test.scene->addRoot(spark); });

    test.scene->update(0.5f);

    EXPECT_EQ(0.5f, spark->animationChannels().front().time);
    EXPECT_TRUE(spark->isCulled());
}

TEST(AnimationEvents, are_heard_once_every_model_has_its_pose_of_the_update) {
    SwingScene test;
    auto fighter = test.newSwinger({"hit"});
    auto target = test.newSwinger({});
    test.scene->addRoot(fighter);
    test.scene->addRoot(target);
    std::vector<float> hands;
    test.listenWith(*fighter, [&](const std::string &) {
        for (auto &model : {fighter, target}) {
            hands.push_back(model->getNodeByName("hand")->origin().x);
        }
    });

    test.scene->update(0.5f);

    EXPECT_EQ((std::vector<float> {0.5f, 0.5f}), hands);
}

// As a hit makes its target flinch.
TEST(AnimationEvents, start_a_clip_the_same_way_whichever_model_comes_first) {
    for (const bool targetFirst : {false, true}) {
        SCOPED_TRACE(targetFirst);
        SwingScene test;
        auto fighter = test.newSwinger({"hit"});
        auto target = test.newSwinger({});
        test.listenWith(*fighter, [&](const std::string &) {
            target->playAnimation("swing", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
        });
        test.scene->addRoot(targetFirst ? target : fighter);
        test.scene->addRoot(targetFirst ? fighter : target);

        test.scene->update(0.5f);

        EXPECT_EQ(0.0f, target->animationChannels().front().time);
    }
}

TEST(AnimationEvents, are_not_heard_by_a_listener_that_an_earlier_event_took_away) {
    SwingScene test;
    auto first = test.newSwinger({"first"});
    auto second = test.newSwinger({"second"});
    test.hear(*second);
    test.listenWith(*first, [&](const std::string &name) {
        test.heard.push_back(name);
        second->clearAnimationEventListener();
    });
    test.scene->addRoot(first);
    test.scene->addRoot(second);

    test.scene->update(0.5f);

    EXPECT_EQ(std::vector<std::string> {"first"}, test.heard);
}

// While time is stopped the game moves the few it leaves out by itself.
TEST(AnimationEvents, of_a_model_moved_by_itself_are_heard_once_in_the_scenes_next_update) {
    SwingScene test;
    auto excluded = test.newSwinger({"hit"});
    test.hear(*excluded);
    test.scene->addRoot(excluded);

    excluded->update(0.5f);
    EXPECT_TRUE(test.heard.empty());
    test.scene->update(0.5f, std::nullopt);
    test.scene->update(0.5f, std::nullopt);

    EXPECT_EQ(std::vector<std::string> {"hit"}, test.heard);
}

TEST(AnimationEvents, of_a_model_moved_by_itself_are_forgotten_when_the_scene_is_cleared) {
    SwingScene test;
    auto excluded = test.newSwinger({"hit"});
    test.hear(*excluded);
    test.scene->addRoot(excluded);
    excluded->update(0.5f);

    test.scene->clear();
    test.scene->update(0.5f);

    EXPECT_TRUE(test.heard.empty());
}

TEST(AnimationEvents, keep_their_model_in_the_scene_until_they_are_heard) {
    SwingScene test;
    auto excluded = test.newSwinger({"hit"});
    test.hear(*excluded);
    excluded->update(0.5f);
    const std::weak_ptr<ModelSceneNode> model = excluded;
    excluded.reset();

    test.scene->releaseUnheldNodes();
    EXPECT_FALSE(model.expired());
    test.scene->update(0.0f);
    EXPECT_EQ(std::vector<std::string> {"hit"}, test.heard);
    test.scene->releaseUnheldNodes();
    EXPECT_TRUE(model.expired());
}
