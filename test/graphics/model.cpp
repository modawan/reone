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

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"

#include "../fixtures/graphics.h"

using namespace reone;
using namespace reone::graphics;

namespace {

std::shared_ptr<Animation> clipNamed(const std::string &name) {
    return newClip(name, 1.0f, 0.0f, "root_node", makeNode(0, "root_node", false, nullptr), std::vector<Animation::Event>());
}

} // namespace

// A node's index follows the depth-first order in which a skin names its
// bones, so a branch comes in full before the next one.
TEST(Model, should_give_its_nodes_in_depth_first_order_by_their_index) {
    auto root = makeNode(0, "root_node", true, nullptr);
    auto arm = makeNode(1, "arm", true, root.get());
    auto hand = makeNode(3, "hand", true, arm.get());
    auto leg = makeNode(2, "leg", true, root.get());

    const Model model("some_model", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);

    ASSERT_EQ((std::vector {root, arm, hand, leg}), model.nodes());
    for (uint32_t i = 0; i < model.nodes().size(); ++i) {
        EXPECT_EQ(i, model.nodes()[i]->index()) << model.nodes()[i]->name();
    }
}

TEST(Model, should_scale_a_clip_by_each_model_before_its_owner) {
    auto own = clipNamed("own");
    auto mid = clipNamed("mid");
    auto far = clipNamed("far");
    auto top = newScaledModel("top", {far}, 5.0f);
    auto super = newScaledModel("super", {mid}, 3.0f, top);
    auto model = newScaledModel("model", {own}, 2.0f, super);

    EXPECT_EQ(1.0f, model->animationScaleFor(*own));
    EXPECT_EQ(2.0f, model->animationScaleFor(*mid));
    EXPECT_EQ(6.0f, model->animationScaleFor(*far));
}

// A clip kept from a model that is gone, asked of the model read again
// under its name: the new chain has a clip of that name, and it is another.
TEST(Model, should_have_no_scale_for_a_clip_none_of_its_chain_owns) {
    auto kept = clipNamed("walk");
    {
        auto super = newScaledModel("super", {kept}, 3.0f);
        auto body = newScaledModel("body", {}, 2.0f, super);
        ASSERT_EQ(2.0f, body->animationScaleFor(*kept));
    }
    auto super = newScaledModel("super", {clipNamed("walk")}, 3.0f);
    auto body = newScaledModel("body", {}, 2.0f, super);

    EXPECT_EQ(std::nullopt, body->animationScaleFor(*kept));
    EXPECT_EQ(2.0f, body->animationScaleFor(*body->getAnimation("walk")));
}
