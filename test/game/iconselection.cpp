/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/itempresentation.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen/iconselection.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/di/services.h"
#include "reone/resource/parser/gff/gui.h"

using namespace reone;
using namespace reone::game;

TEST(IconSelection, feat_chains_start_on_separate_rows_and_wrap_after_three_icons) {
    const std::vector<FeatDisplayEntry> entries {
        {FeatType::PowerAttack, FeatType::PowerAttack, 0, 0},
        {FeatType::ImprovedPowerAttack, FeatType::PowerAttack, 1, 1},
        {FeatType::MasterPowerAttack, FeatType::PowerAttack, 2, 3},
        {FeatType::Flurry, FeatType::Flurry, 0, 0},
        {FeatType::MasterFlurry, FeatType::Flurry, 1, 1},
    };

    const auto positions = getFeatIconPositions(entries);

    EXPECT_EQ(glm::ivec2(0, 0), positions.at(FeatType::PowerAttack));
    EXPECT_EQ(glm::ivec2(1, 0), positions.at(FeatType::ImprovedPowerAttack));
    EXPECT_EQ(glm::ivec2(0, 1), positions.at(FeatType::MasterPowerAttack));
    EXPECT_EQ(glm::ivec2(0, 2), positions.at(FeatType::Flurry));
    EXPECT_EQ(glm::ivec2(1, 2), positions.at(FeatType::MasterFlurry));
}

TEST(IconSelection, power_chains_ignore_hidden_powers_and_pack_visible_icons) {
    const auto entry = [](SpellType type, SpellType root, bool visible) {
        SpellDisplayEntry result;
        result.type = type;
        result.chainRoot = root;
        result.visible = visible;
        return result;
    };
    const std::vector<SpellDisplayEntry> entries {
        entry(SpellType::ForcePush, SpellType::ForcePush, true),
        entry(SpellType::ForceWhirlwind, SpellType::ForcePush, false),
        entry(SpellType::ForceWave, SpellType::ForcePush, true),
        entry(SpellType::AffectMind, SpellType::ForcePush, true),
        entry(SpellType::DominateMind, SpellType::ForcePush, true),
        entry(SpellType::Cure, SpellType::Cure, true),
    };

    const auto positions = getPowerIconPositions(entries);

    EXPECT_EQ(5u, positions.size());
    EXPECT_EQ(0u, positions.count(SpellType::ForceWhirlwind));
    EXPECT_EQ(glm::ivec2(0, 0), positions.at(SpellType::ForcePush));
    EXPECT_EQ(glm::ivec2(1, 0), positions.at(SpellType::ForceWave));
    EXPECT_EQ(glm::ivec2(2, 0), positions.at(SpellType::AffectMind));
    EXPECT_EQ(glm::ivec2(0, 1), positions.at(SpellType::DominateMind));
    EXPECT_EQ(glm::ivec2(0, 2), positions.at(SpellType::Cure));
}

namespace {

// The feats step's chart, built by the shared helper over a list as KotOR
// lays out LB_FEATS: five rows show, and the chart may hold more.
class IconSelectionChart : public SharedPresentation {
protected:
    std::vector<std::string> focused;
    int focusCleared {0};
    std::vector<std::string> chosen;

    template <class Check>
    void withChart(int rows, Check check) {
        TestEngine engine;
        engine.init();
        ScreenResources guis(options, scene, graphics, resources);
        gui::GUIServices guiServices(guis);
        auto &base = engine.services();
        ServicesView view(base.game, base.movie, audio.services(), graphics.services(),
                          scene.services(), guiServices, base.script, resources.services(), base.system);
        GameOptions gameOptions;
        audio::AudioOptions audioOptions;
        OptionsView optionView(gameOptions, options, audioOptions);
        StubConsole console;
        Game game(GameID::KotOR, {}, optionView, view, console);
        auto panel = guis.get("ftchrgen", nullptr);

        generated::GUI_CONTROLS definition;
        definition.CONTROLTYPE = static_cast<int>(ControlType::ListBox);
        definition.EXTENT.WIDTH = 400;
        definition.EXTENT.HEIGHT = 300;
        generated::GUI_CONTROLS_PROTOITEM proto;
        proto.CONTROLTYPE = static_cast<int>(ControlType::Button);
        proto.EXTENT.WIDTH = 400;
        proto.EXTENT.HEIGHT = 20;
        definition.PROTOITEM = std::move(proto);
        ListBox list(*panel, scene.graphs(), graphics.services(), resources.services());
        list.load(definition, false);

        IconSelectionCallbacks callbacks;
        callbacks.onItemFocus = [this](const std::string &tag) { focused.push_back(tag); };
        callbacks.onItemFocusCleared = [this]() { ++focusCleared; };
        callbacks.onItemDoubleClick = [this](const std::string &tag) { chosen.push_back(tag); };
        auto chain = addIconSelectionChain(*panel, game, view, "ICONCHAIN_FEATS", list, glm::vec3(1.0f), std::move(callbacks));
        chain->setColumnCount(kIconSelectionColumnCount);
        for (int row = 0; row < rows; ++row) {
            IconChain::Item item;
            item.tag = std::to_string(row);
            item.row = row;
            item.column = 0;
            item.state = IconChain::State::Selectable;
            chain->addItem(std::move(item));
        }
        check(*chain);
    }
};

// Clicks down the left of the chart until a cell takes it: the first
// visible row's first cell, which the click picks out.
glm::ivec2 clickFirstRow(IconChain &chain) {
    const auto &extent = chain.extent();
    for (int y = extent.top; y < extent.top + extent.height; ++y) {
        for (int x = extent.left; x < extent.left + extent.width / 4; ++x) {
            if (chain.handleClick(x, y, 1)) {
                return {x, y};
            }
        }
    }
    return {-1, -1};
}

} // namespace

TEST(IconSelection, every_second_click_of_a_quick_run_is_a_double_click) {
    EXPECT_FALSE(IconChain::isDoubleClick(0));
    EXPECT_FALSE(IconChain::isDoubleClick(1));
    EXPECT_TRUE(IconChain::isDoubleClick(2));
    EXPECT_FALSE(IconChain::isDoubleClick(3)) << "a third quick click takes back nothing";
    EXPECT_TRUE(IconChain::isDoubleClick(4));
}

TEST_F(IconSelectionChart, a_third_quick_click_does_not_take_back_the_feat_a_double_click_chose) {
    withChart(3, [this](IconChain &chain) {
        const auto point = clickFirstRow(chain);
        ASSERT_NE(-1, point.x) << "a cell of the first row takes a click";
        ASSERT_EQ(1u, focused.size());
        EXPECT_TRUE(chosen.empty()) << "one click picks the feat out";

        chain.handleClick(point.x, point.y, 2);
        ASSERT_EQ(1u, chosen.size());
        EXPECT_EQ("0", chosen[0]);

        chain.handleClick(point.x, point.y, 3);
        EXPECT_EQ(1u, chosen.size()) << "a third click leaves the feat chosen";

        chain.handleClick(point.x, point.y, 4);
        EXPECT_EQ(2u, chosen.size()) << "a second double click takes it back";
    });
}

TEST_F(IconSelectionChart, a_feat_picked_out_stays_picked_out_while_the_chart_scrolls) {
    // More rows than show, so the wheel scrolls the chart.
    withChart(12, [this](IconChain &chain) {
        const auto point = clickFirstRow(chain);
        ASSERT_NE(-1, point.x);
        ASSERT_NE(nullptr, chain.focusedItem());

        ASSERT_TRUE(chain.handleMouseWheel(0, -1));

        // Select chooses the focused feat: it is still the one clicked.
        const IconChain::Item *item = chain.focusedItem();
        ASSERT_NE(nullptr, item);
        EXPECT_EQ("0", item->tag);
        EXPECT_EQ(0, focusCleared);

        // The chart scrolled a row: the same place now shows the second feat.
        chain.handleClick(point.x, point.y, 1);
        ASSERT_NE(nullptr, chain.focusedItem());
        EXPECT_EQ("1", chain.focusedItem()->tag);
    });
}
