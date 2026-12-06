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

#include "../fixtures/engine.h"
#include "../fixtures/itempresentation.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/skill.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/chargen/abilities.h"
#include "reone/game/gui/chargen/skills.h"
#include "reone/gui/di/services.h"

namespace {

// The ability and skill points screens of a new KotOR character, on
// synthetic controls.
class CharGenPointsScreens : public SharedPresentation {
protected:
    void SetUp() override {
        SharedPresentation::SetUp();
        engine.init();
        auto &base = engine.services();
        view = std::make_unique<game::ServicesView>(base.game, base.movie, audio.services(), graphics.services(),
                                                    scene.services(), guiServices, base.script, resources.services(), base.system);
        game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path(), optionView, *view, console);
        charGen = std::make_unique<CharacterGeneration>(*game, *view);
    }

    Control &control(const std::string &screen, const std::string &tag) {
        return *guis.screens.at(screen)->findControl(tag);
    }

    std::string text(const std::string &screen, const std::string &tag) {
        return control(screen, tag).text().text;
    }

    // The pointer comes onto the control, as the GUI hilights it.
    void pointAt(const std::string &screen, const std::string &tag) {
        auto &target = control(screen, tag);
        target.setSelected(false);
        target.setSelected(true);
    }

    std::string keyboardHolder(const std::string &screen) {
        auto active = guis.screens.at(screen)->activeControl();
        return active ? active->get().tag() : std::string();
    }

    TestEngine engine;
    ScreenResources guis {options, scene, graphics, resources};
    gui::GUIServices guiServices {guis};
    GameOptions gameOptions;
    audio::AudioOptions audioOptions;
    OptionsView optionView {gameOptions, options, audioOptions};
    StubConsole console;
    std::unique_ptr<game::ServicesView> view;
    std::unique_ptr<Game> game;
    std::unique_ptr<CharacterGeneration> charGen;
};

TEST_F(CharGenPointsScreens, pointing_at_a_rows_plus_or_minus_selects_the_row_they_change) {
    CharGenAbilities abilities(*charGen, *game, *view);
    abilities.init();
    abilities.reset(true);
    ASSERT_EQ("STR_POINTS_BTN", keyboardHolder("abchrgen"));

    // With Strength selected, Dexterity's plus raises Dexterity.
    pointAt("abchrgen", "DEX_PLUS_BTN");
    EXPECT_EQ("DEX_POINTS_BTN", keyboardHolder("abchrgen"));
    EXPECT_FALSE(control("abchrgen", "STR_POINTS_BTN").isSelected());
    abilities.clickControl("DEX_PLUS_BTN");
    EXPECT_EQ("9", text("abchrgen", "DEX_POINTS_BTN"));
    EXPECT_EQ("8", text("abchrgen", "STR_POINTS_BTN"));
    EXPECT_EQ("29", text("abchrgen", "REMAINING_SELECTIONS_LBL"));

    // So does pointing at Dexterity's minus once Strength is selected again.
    pointAt("abchrgen", "STR_PLUS_BTN");
    ASSERT_EQ("STR_POINTS_BTN", keyboardHolder("abchrgen"));
    pointAt("abchrgen", "DEX_MINUS_BTN");
    EXPECT_EQ("DEX_POINTS_BTN", keyboardHolder("abchrgen"));
    abilities.clickControl("DEX_MINUS_BTN");
    EXPECT_EQ("8", text("abchrgen", "DEX_POINTS_BTN"));
    EXPECT_EQ("30", text("abchrgen", "REMAINING_SELECTIONS_LBL"));
}

TEST_F(CharGenPointsScreens, pointing_at_a_rows_name_selects_its_value_without_lighting_the_name) {
    CharGenAbilities abilities(*charGen, *game, *view);
    abilities.init();
    abilities.reset(true);

    pointAt("abchrgen", "CON_LBL");
    EXPECT_EQ("CON_POINTS_BTN", keyboardHolder("abchrgen"));
    EXPECT_TRUE(control("abchrgen", "CON_POINTS_BTN").isSelected());
    EXPECT_FALSE(control("abchrgen", "CON_LBL").isSelected());

    // Right raises the selected row once.
    abilities.handle(input::Event::newKeyDown({true, input::KeyCode::Right, 0, false}));
    abilities.handle(input::Event::newKeyDown({true, input::KeyCode::Right, 0, true}));
    EXPECT_EQ("9", text("abchrgen", "CON_POINTS_BTN"));
    EXPECT_EQ("29", text("abchrgen", "REMAINING_SELECTIONS_LBL"));
}

TEST_F(CharGenPointsScreens, a_new_characters_score_costs_its_modifier_and_lowering_it_refunds_that) {
    CharGenAbilities abilities(*charGen, *game, *view);
    abilities.init();
    abilities.reset(true);

    pointAt("abchrgen", "WIS_PLUS_BTN");
    // 8 to 14 at 1 a point, then 2, 2, 3 and 3.
    for (int click = 0; click < 10; ++click) {
        abilities.clickControl("WIS_PLUS_BTN");
    }
    EXPECT_EQ("18", text("abchrgen", "WIS_POINTS_BTN"));
    EXPECT_EQ("14", text("abchrgen", "REMAINING_SELECTIONS_LBL"));
    EXPECT_FALSE(control("abchrgen", "WIS_PLUS_BTN").isVisible());

    abilities.clickControl("WIS_MINUS_BTN");
    EXPECT_EQ("17", text("abchrgen", "WIS_POINTS_BTN"));
    EXPECT_EQ("17", text("abchrgen", "REMAINING_SELECTIONS_LBL"));
    EXPECT_EQ("3", text("abchrgen", "COST_POINTS_LBL"));
}

// The Steam release's abchrgen_p.gui has no LBL_PORTRAIT.
TEST_F(CharGenPointsScreens, the_abilities_screen_opens_in_tsl_without_a_portrait_label) {
    guis.absent = {"LBL_PORTRAIT"};
    Game tsl(GameID::TSL, std::filesystem::path(), optionView, *view, console);
    CharacterGeneration tslCharGen(tsl, *view);

    CharGenAbilities abilities(tslCharGen, tsl, *view);
    abilities.init();
    ASSERT_EQ(nullptr, guis.screens.at("abchrgen_p")->findControl("LBL_PORTRAIT"));
    abilities.reset(true);

    EXPECT_EQ("30", text("abchrgen_p", "REMAINING_SELECTIONS_LBL"));
    EXPECT_EQ("STR_POINTS_BTN", keyboardHolder("abchrgen_p"));
}

TEST_F(CharGenPointsScreens, pointing_at_a_skills_name_or_plus_selects_its_rank) {
    // A class and skills that refuse nothing.
    Classes classes(resources.strings(), resources.twoDas());
    auto soldier = std::make_shared<CreatureClass>(ClassType::Soldier, classes, resources.strings(), resources.twoDas());
    ON_CALL(dynamic_cast<MockClasses &>(view->game.classes), get(_)).WillByDefault(Return(soldier));
    ON_CALL(dynamic_cast<MockSkills &>(view->game.skills), get(_)).WillByDefault(Return(std::make_shared<Skill>()));

    CharGenSkills skills(*charGen, *game, *view);
    skills.init();
    skills.reset(true);
    ASSERT_EQ("COMPUTER_USE_POINTS_BTN", keyboardHolder("skchrgen"));

    pointAt("skchrgen", "STEALTH_LBL");
    EXPECT_EQ("STEALTH_POINTS_BTN", keyboardHolder("skchrgen"));
    EXPECT_FALSE(control("skchrgen", "STEALTH_LBL").isSelected());
    EXPECT_FALSE(control("skchrgen", "COMPUTER_USE_POINTS_BTN").isSelected());

    pointAt("skchrgen", "REP_PLUS_BTN");
    EXPECT_EQ("REPAIR_POINTS_BTN", keyboardHolder("skchrgen"));
    EXPECT_FALSE(control("skchrgen", "STEALTH_POINTS_BTN").isSelected());
}

} // namespace
