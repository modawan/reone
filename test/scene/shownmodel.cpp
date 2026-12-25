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

#include "reone/scene/hook.h"
#include "reone/scene/node/model.h"
#include "reone/scene/shownmodel.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

static const glm::vec3 kHandPlace(1.0f, 2.0f, 3.0f);

// A body with a hand, and a model to show on it.
struct ShownModelFixture : testing::Test {
    TestScene test;
    std::shared_ptr<ModelSceneNode> body {test.scene->newModel(makeHookedModel("body", {{"hand", kHandPlace}}), ModelUsage::Creature)};
    std::shared_ptr<Model> spark {makeHookedModel("spark", {})};
    glm::mat4 away {glm::translate(glm::vec3(10.0f, 20.0f, 0.0f))};

    // The number of models that stand in the scene on their own.
    size_t standing() const { return standingModels(*test.scene).size(); }
    size_t onHand() const { return countBelow(*body->getNodeByName("hand"), SceneNodeType::Model); }
};

TEST_F(ShownModelFixture, should_hang_from_a_hook_until_it_goes) {
    {
        ShownModel shown(spark, body->findHook("hand"));
        ASSERT_TRUE(shown);
        EXPECT_TRUE(shown.isHanging());
        body->setLocalTransform(away);
        EXPECT_EQ(glm::vec3(away[3]) + kHandPlace, shown->origin());
    }
    EXPECT_EQ(0u, onHand());
}

TEST_F(ShownModelFixture, should_stand_in_the_scene_until_it_goes) {
    {
        ShownModel shown(spark, *test.scene, away);
        ASSERT_TRUE(shown);
        EXPECT_FALSE(shown.isHanging());
        EXPECT_EQ(away, shown->absoluteTransform());
        EXPECT_EQ(1u, standing());
    }
    EXPECT_EQ(0u, standing());
}

TEST_F(ShownModelFixture, should_show_nothing_without_a_model_or_a_hook) {
    EXPECT_FALSE(ShownModel());
    EXPECT_FALSE(ShownModel(nullptr, body->findHook("hand")));
    EXPECT_FALSE(ShownModel(spark, body->findHook("tail")));
    EXPECT_FALSE(ShownModel(nullptr, *test.scene, away));
    EXPECT_EQ(0u, onHand());
    EXPECT_EQ(0u, standing());
}

TEST_F(ShownModelFixture, should_be_in_one_place_at_a_time_as_it_moves) {
    ShownModel shown(spark, body->findHook("hand"));
    body->setLocalTransform(away);

    shown.standAt(shown->absoluteTransform());
    EXPECT_EQ(glm::vec3(away[3]) + kHandPlace, shown->origin()) << "where it hung";
    EXPECT_EQ(0u, onHand());
    EXPECT_EQ(1u, standing());

    shown->setLocalTransform(glm::mat4(1.0f));
    shown.hangOn(body->rootHook());
    EXPECT_EQ(glm::vec3(away[3]), shown->origin());
    EXPECT_EQ(0u, standing());

    shown.takeOff();
    EXPECT_TRUE(shown) << "it is only out of the scene";
    EXPECT_FALSE(shown.isHanging());

    shown.hangOn(body->findHook("hand"));
    shown.hangOn(Hook());
    EXPECT_FALSE(shown.isHanging());
    EXPECT_EQ(0u, onHand());
}

TEST_F(ShownModelFixture, should_come_off_a_body_that_shows_another_model) {
    ShownModel shown(spark, body->findHook("hand"));
    ASSERT_EQ(1u, onHand());

    body->setModel(makeHookedModel("other", {{"hand", kHandPlace}}));

    EXPECT_FALSE(shown.isHanging());
    EXPECT_EQ(0u, onHand());
    shown.hangOn(body->findHook("hand"));
    EXPECT_EQ(1u, onHand());
}

TEST_F(ShownModelFixture, should_leave_the_scene_when_another_takes_its_place) {
    ShownModel shown(spark, *test.scene, away);
    ShownModel other(spark, body->findHook("hand"));

    shown = std::move(other);

    EXPECT_FALSE(other);
    EXPECT_TRUE(shown.isHanging());
    EXPECT_EQ(0u, standing());
    EXPECT_EQ(1u, onHand());
}

TEST_F(ShownModelFixture, should_take_over_a_model_that_stands_in_the_scene) {
    auto standingModel = test.scene->newModel(spark, ModelUsage::Placeable);
    test.scene->addRoot(standingModel);
    ShownModel shown(standingModel);
    EXPECT_EQ(1u, standing());

    shown = ShownModel();

    EXPECT_EQ(0u, standing());
}
