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

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

static const glm::vec3 kHandPlace(1.0f, 2.0f, 3.0f);

// A node of the model that only the caller holds.
static std::shared_ptr<ModelSceneNode> show(TestScene &test, const std::shared_ptr<Model> &model) {
    auto body = test.makeNode<ModelSceneNode>(model, ModelUsage::Creature);
    body->init();
    return body;
}

TEST(Hook, should_go_and_turn_with_the_node_it_was_found_at) {
    TestScene test;
    auto body = show(test, makeHookedModel("body", {{"head", glm::vec3(0.0f)}, {"hand", kHandPlace}}));

    const auto hook = body->findHook("hand");
    ASSERT_TRUE(hook);
    EXPECT_EQ(kHandPlace, hook.origin());

    const auto moved = glm::translate(glm::vec3(10.0f, 0.0f, 0.0f)) * glm::eulerAngleZ(glm::half_pi<float>());
    body->setLocalTransform(moved);
    EXPECT_EQ(glm::vec3(moved * glm::vec4(kHandPlace, 1.0f)), hook.origin());
    EXPECT_EQ(moved * glm::translate(kHandPlace), hook.transform());

    // Where the node goes on its body, as a clip may pose it, the hook goes.
    body->getNodeByName("hand")->setLocalTransform(glm::mat4(1.0f));
    EXPECT_EQ(glm::vec3(10.0f, 0.0f, 0.0f), hook.origin());
}

TEST(Hook, should_be_gone_when_there_is_no_such_node) {
    TestScene test;
    auto body = show(test, makeHookedModel("body", {{"hand", kHandPlace}}));

    EXPECT_FALSE(body->findHook("tail"));
    EXPECT_FALSE(Hook());
}

TEST(Hook, should_be_gone_with_its_model) {
    TestScene test;
    auto body = show(test, makeHookedModel("body", {{"hand", kHandPlace}}));
    const auto hook = body->findHook("hand");
    ASSERT_TRUE(hook);

    body.reset();

    EXPECT_FALSE(hook);
}

TEST(Hook, should_be_gone_once_its_model_shows_another) {
    TestScene test;
    const auto model = makeHookedModel("body", {{"hand", kHandPlace}});
    auto body = show(test, model);
    const auto hook = body->findHook("hand");

    // The same model built anew has the same nodes.
    body->setModel(model);
    ASSERT_TRUE(hook);
    EXPECT_EQ(kHandPlace, hook.origin());

    body->setModel(makeHookedModel("other", {{"hand", glm::vec3(0.0f)}}));
    EXPECT_FALSE(hook) << "even with a node of the name";
    EXPECT_TRUE(body->findHook("hand"));
}
