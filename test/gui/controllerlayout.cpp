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

#include <algorithm>
#include <string>

#include "reone/gui/controllerlayout.h"
#include "reone/gui/types.h"
#include "reone/resource/parser/gff/gui.h"

using namespace reone;
using namespace reone::gui;

using resource::generated::GUI_CONTROLS;
using resource::generated::GUI_EXTENT;
using resource::generated::GUI_TEXT;
using Layout = resource::generated::GUI;

namespace {

GUI_CONTROLS control(const std::string &tag, ControlType type, int id, glm::ivec4 rect, const std::string &text = "") {
    GUI_CONTROLS made;
    made.TAG = tag;
    made.CONTROLTYPE = static_cast<int>(type);
    made.ID = id;
    made.EXTENT = GUI_EXTENT {rect.w, rect.x, rect.y, rect.z};
    made.Obj_Parent = "PANEL";
    if (!text.empty()) {
        made.TEXT = GUI_TEXT();
        made.TEXT->TEXT = text;
    }
    return made;
}

Layout layout(std::vector<GUI_CONTROLS> controls) {
    Layout made;
    made.TAG = "PANEL";
    made.CONTROLS = std::move(controls);
    return made;
}

const GUI_CONTROLS *find(const Layout &layout, const std::string &tag) {
    const auto found = std::find_if(layout.CONTROLS.begin(), layout.CONTROLS.end(), [&tag](const auto &each) { return each.TAG == tag; });
    return found != layout.CONTROLS.end() ? &*found : nullptr;
}

glm::ivec4 rectOf(const GUI_CONTROLS &control) {
    return {control.EXTENT.LEFT, control.EXTENT.TOP, control.EXTENT.WIDTH, control.EXTENT.HEIGHT};
}

} // namespace

TEST(ControllerLayout, a_button_takes_the_place_and_text_of_the_label_of_its_name) {
    const auto controller = layout({control("LBL_BACK", ControlType::Label, 3, {10, 20, 30, 40}, "Back")});
    const auto keyboard = layout({control("BTN_BACK", ControlType::Button, 1, {1, 2, 3, 4}, "Close")});

    const auto adapted = adaptControllerLayout(controller, keyboard, ControllerLayout());

    const auto *back = find(adapted, "BTN_BACK");
    ASSERT_TRUE(back);
    EXPECT_EQ(static_cast<int>(ControlType::Button), back->CONTROLTYPE);
    EXPECT_EQ(3, back->ID);
    EXPECT_EQ(glm::ivec4(10, 20, 30, 40), rectOf(*back));
    ASSERT_TRUE(back->TEXT);
    EXPECT_EQ("Back", back->TEXT->TEXT);
    EXPECT_FALSE(find(adapted, "LBL_BACK"));
}

TEST(ControllerLayout, a_control_of_both_layouts_keeps_the_kind_the_screen_expects) {
    const auto controller = layout({control("TB_PAUSE", ControlType::Label, 0, {10, 20, 30, 40})});
    const auto keyboard = layout({control("TB_PAUSE", ControlType::ToggleButton, 0, {1, 2, 3, 4})});

    const auto adapted = adaptControllerLayout(controller, keyboard, ControllerLayout());

    const auto *pause = find(adapted, "TB_PAUSE");
    ASSERT_TRUE(pause);
    EXPECT_EQ(static_cast<int>(ControlType::ToggleButton), pause->CONTROLTYPE);
    EXPECT_EQ(glm::ivec4(10, 20, 30, 40), rectOf(*pause));
}

TEST(ControllerLayout, a_control_it_has_no_place_for_is_there_but_off_the_screen) {
    const auto controller = layout({control("LBL_TITLE", ControlType::Label, 0, {0, 0, 100, 20})});
    auto sort = control("BTN_SORT", ControlType::Button, 0, {1, 2, 3, 4});
    sort.MOVETO.DOWN = 0;
    const auto keyboard = layout({sort});

    const auto adapted = adaptControllerLayout(controller, keyboard, ControllerLayout());

    const auto *away = find(adapted, "BTN_SORT");
    ASSERT_TRUE(away);
    EXPECT_LT(away->EXTENT.LEFT + away->EXTENT.WIDTH, 0);
    EXPECT_EQ(-1, away->MOVETO.DOWN);
    EXPECT_NE(0, away->ID) << "the title has it";
}

TEST(ControllerLayout, a_list_takes_the_place_of_its_rows_and_of_what_leads_to_them) {
    auto first = control("BTN_ROW0", ControlType::Button, 1, {10, 100, 200, 30});
    first.MOVETO.DOWN = 2;
    auto last = control("BTN_ROW1", ControlType::Button, 2, {10, 130, 200, 30});
    last.MOVETO.UP = 1;
    last.MOVETO.DOWN = 3;
    auto accept = control("BTN_ACCEPT", ControlType::Button, 3, {10, 200, 200, 30});
    accept.MOVETO.UP = 2;
    const auto controller = layout({first, last, accept});
    const auto keyboard = layout({control("LB_ITEMS", ControlType::ListBox, 7, {1, 2, 3, 4}), control("BTN_ACCEPT", ControlType::Button, 8, {5, 6, 7, 8})});
    ControllerLayout rules;
    rules.rows.push_back({"LB_ITEMS", "BTN_ROW0", "BTN_ROW1"});

    const auto adapted = adaptControllerLayout(controller, keyboard, rules);

    const auto *list = find(adapted, "LB_ITEMS");
    ASSERT_TRUE(list);
    EXPECT_EQ(glm::ivec4(10, 100, 200, 60), rectOf(*list));
    EXPECT_EQ(3, list->MOVETO.DOWN);
    EXPECT_FALSE(find(adapted, "BTN_ROW0"));
    EXPECT_FALSE(find(adapted, "BTN_ROW1"));
    const auto *below = find(adapted, "BTN_ACCEPT");
    ASSERT_TRUE(below);
    EXPECT_EQ(list->ID, below->MOVETO.UP);
}

TEST(ControllerLayout, the_rules_can_have_two_controls_trade_places) {
    const auto left = control("BTN_LEFT", ControlType::Button, 0, {0, 0, 10, 10});
    const auto right = control("BTN_RIGHT", ControlType::Button, 1, {90, 0, 10, 10});
    ControllerLayout rules;
    rules.stands.push_back({"BTN_LEFT", "BTN_RIGHT"});
    rules.stands.push_back({"BTN_RIGHT", "BTN_LEFT"});

    const auto adapted = adaptControllerLayout(layout({left, right}), layout({left, right}), rules);

    ASSERT_EQ(2u, adapted.CONTROLS.size());
    ASSERT_TRUE(find(adapted, "BTN_LEFT"));
    ASSERT_TRUE(find(adapted, "BTN_RIGHT"));
    EXPECT_EQ(90, find(adapted, "BTN_LEFT")->EXTENT.LEFT);
    EXPECT_EQ(0, find(adapted, "BTN_RIGHT")->EXTENT.LEFT);
}
