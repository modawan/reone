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
