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
#include "reone/game/d20/feat.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/chargen/feats.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/di/services.h"
#include "reone/resource/2da.h"

namespace {

constexpr int kAddStrRef = 38455;
constexpr int kRemoveStrRef = 38456;

std::shared_ptr<TwoDA> makeTable(const std::vector<std::string> &columns, const std::vector<std::vector<std::string>> &rows) {
    TwoDA::Builder builder;
    builder.columns(columns);
    for (const auto &row : rows) {
        builder.row(row);
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

// The feats screen of a new KotOR character with one feat to choose, on
// synthetic controls and two feats the character can choose.
class CharGenFeatsScreen : public SharedPresentation {
protected:
    void SetUp() override {
        SharedPresentation::SetUp();
        engine.init();
        auto &base = engine.services();
        view = std::make_unique<game::ServicesView>(base.game, base.movie, audio.services(), graphics.services(),
                                                    scene.services(), guiServices, base.script, resources.services(), base.system);
        game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path(), optionView, *view, console);
        charGen = std::make_unique<CharacterGeneration>(*game, *view);

        ON_CALL(resources.strings(), getText(kAddStrRef)).WillByDefault(Return("Add"));
        ON_CALL(resources.strings(), getText(kRemoveStrRef)).WillByDefault(Return("Remove"));
        ON_CALL(resources.strings(), getText(Not(AnyOf(kAddStrRef, kRemoveStrRef)))).WillByDefault(Return(""));

        // A class that gains one feat at its first level.
        auto &twoDas = resources.twoDas();
        ON_CALL(twoDas, get("skills")).WillByDefault(Return(makeTable({}, {})));
        ON_CALL(twoDas, get("save")).WillByDefault(Return(makeTable({"level", "fortsave", "refsave", "willsave"}, {{"1", "0", "0", "0"}})));
        ON_CALL(twoDas, get("attack")).WillByDefault(Return(makeTable({"bab"}, {{"0"}})));
        // The class recommends the second feat.
        std::vector<std::vector<std::string>> featRows(static_cast<size_t>(kFirstFeat) + 1, {"0", "", "", ""});
        featRows[static_cast<size_t>(kSecondFeat)][1] = "1";
        ON_CALL(twoDas, get("feat")).WillByDefault(Return(makeTable({"sol_list", "sol_recom", "sol_granted", "sol_pc_granted"}, featRows)));
        ON_CALL(twoDas, get("featgain")).WillByDefault(Return(makeTable({"sol_reg", "sol_bon"}, {{"1", "0"}})));
        classes = std::make_unique<Classes>(resources.strings(), resources.twoDas());
        soldier = std::make_shared<CreatureClass>(ClassType::Soldier, *classes, resources.strings(), resources.twoDas());
        soldier->load(*makeTable({"name", "description", "hitdie", "skillpointbase", "str", "dex", "con", "int", "wis", "cha", "skillstable", "savingthrowtable", "attackbonustable", "featstable", "featgain", "spellgaintable"},
                                 {{"1", "2", "10", "1", "10", "10", "10", "10", "10", "10", "sol", "save", "attack", "sol", "sol", ""}}),
                      0);
        ON_CALL(dynamic_cast<MockClasses &>(view->game.classes), get(_)).WillByDefault(Return(soldier));

        // Two feats, neither with prerequisites, that stay choosable until chosen.
        auto &feats = dynamic_cast<MockFeats &>(view->game.feats);
        ON_CALL(feats, get(_)).WillByDefault([](FeatType) {
            auto feat = std::make_shared<Feat>();
            feat->name = "A feat";
            return feat;
        });
        ON_CALL(feats, getLevelUpDisplayEntries(_, _)).WillByDefault(Return(std::vector<FeatDisplayEntry> {
            {kFirstFeat, kFirstFeat, 0, 0},
            {kSecondFeat, kSecondFeat, 0, 0},
        }));
        ON_CALL(feats, getChoosableFeats(_)).WillByDefault([](const FeatChoice &choice) {
            std::vector<FeatType> result;
            for (auto feat : {kFirstFeat, kSecondFeat}) {
                if (choice.chosen.get().count(feat) == 0) {
                    result.push_back(feat);
                }
            }
            return result;
        });
        ON_CALL(feats, hasPrerequisites(_, _, _, _)).WillByDefault(Return(true));

        charGen->init();
        Character character;
        character.attributes.addClassLevels(soldier.get(), 1);
        charGen->setCharacter(std::move(character));

        screen = std::make_unique<CharGenFeats>(*charGen, *game, *view);
        screen->init();
        screen->reset(false, false, {}, {});
    }

    std::string selectCaption() {
        return guis.screens.at("ftchrgen")->findControl("BTN_SELECT")->text().text;
    }

    // The feat at the list's row comes into view, as when the arrow keys pick
    // it out.
    void focusRow(int row) {
        auto &list = featList();
        list.takeKeyboard();
        for (int i = 0; i < row; ++i) {
            list.stepSelection(true, false);
        }
    }

    // A double click on the feat in view.
    void activateFocusedRow() {
        ASSERT_TRUE(featList().activateSelectedItem());
    }

    gui::ListBox &featList() {
        return dynamic_cast<gui::ListBox &>(*guis.screens.at("ftchrgen")->findControl("LB_FEATS"));
    }

    static constexpr FeatType kFirstFeat = FeatType::PowerAttack;
    static constexpr FeatType kSecondFeat = FeatType::Flurry;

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
    std::unique_ptr<Classes> classes;
    std::shared_ptr<CreatureClass> soldier;
    std::unique_ptr<CharGenFeats> screen;
};

TEST_F(CharGenFeatsScreen, select_reads_add_for_a_feat_in_view_that_is_not_chosen) {
    EXPECT_EQ("Add", selectCaption());

    focusRow(0);
    EXPECT_EQ("Add", selectCaption());
}

TEST_F(CharGenFeatsScreen, select_reads_remove_for_a_feat_chosen_on_the_screen) {
    focusRow(0);
    activateFocusedRow();

    EXPECT_EQ(0, screen->remainingPicks());
    EXPECT_EQ("Remove", selectCaption());
}

TEST_F(CharGenFeatsScreen, select_follows_the_feat_in_view_between_chosen_and_not) {
    focusRow(0);
    activateFocusedRow();
    ASSERT_EQ("Remove", selectCaption());

    focusRow(1);
    EXPECT_EQ("Add", selectCaption());

    // Back to the chosen feat, one row up.
    featList().stepSelection(false, false);
    EXPECT_EQ("Remove", selectCaption());
}

TEST_F(CharGenFeatsScreen, select_reads_add_again_after_the_chosen_feat_is_taken_back) {
    focusRow(0);
    activateFocusedRow();
    ASSERT_EQ("Remove", selectCaption());

    activateFocusedRow();
    EXPECT_EQ(1, screen->remainingPicks());
    EXPECT_EQ("Add", selectCaption());
}

TEST_F(CharGenFeatsScreen, select_follows_the_feat_in_view_when_recommended_chooses_it) {
    focusRow(1);
    ASSERT_EQ("Add", selectCaption());

    screen->recommend();
    EXPECT_EQ(0, screen->remainingPicks());
    EXPECT_EQ("Remove", selectCaption());
}

} // namespace
