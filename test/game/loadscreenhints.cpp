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

#include "reone/game/loadscreenhints.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/resource/parser/gff/nfo.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

namespace {

// loadscreenhints.2da: each row a gameplay hint and KotOR's story hint; an
// empty cell is an empty row.
std::unique_ptr<TwoDA> screenHints(const std::vector<std::pair<std::string, std::string>> &rows) {
    TwoDA::Builder builder;
    builder.columns({"gameplayhint", "storyhint"});
    for (const auto &[gameplay, story] : rows) {
        builder.row({gameplay, story});
    }
    return builder.build();
}

// TSL's loadstoryhints.2da: each row a story hint and the area it belongs to.
std::unique_ptr<TwoDA> storyHints(const std::vector<std::pair<std::string, std::string>> &rows) {
    TwoDA::Builder builder;
    builder.columns({"storyhint", "areanumber"});
    for (const auto &[hint, area] : rows) {
        builder.row({hint, area});
    }
    return builder.build();
}

} // namespace

TEST(LoadScreenHints, a_turn_starts_over_at_an_empty_row) {
    auto screen = screenHints({{"10", "20"}, {"11", "21"}, {"", ""}, {"13", "23"}});
    LoadScreenHints hints;
    hints.load(*screen, std::nullopt);

    EXPECT_EQ(10, hints.nextGameplayHint());
    EXPECT_EQ(11, hints.nextGameplayHint());
    EXPECT_EQ(10, hints.nextGameplayHint()) << "the empty row sends the turn back to the first";
    EXPECT_EQ(1, hints.gameplayTurn());

    EXPECT_EQ(20, hints.nextStoryHint("101per"));
    EXPECT_EQ(21, hints.nextStoryHint("101per"));
    EXPECT_EQ(20, hints.nextStoryHint("101per"));
}

TEST(LoadScreenHints, a_turn_starts_over_past_the_last_row) {
    auto screen = screenHints({{"10", "20"}, {"11", "21"}});
    LoadScreenHints hints;
    hints.load(*screen, std::nullopt);

    EXPECT_EQ(10, hints.nextGameplayHint());
    EXPECT_EQ(11, hints.nextGameplayHint());
    EXPECT_EQ(10, hints.nextGameplayHint());

    EXPECT_EQ(20, hints.nextStoryHint("end_m01aa"));
    EXPECT_EQ(21, hints.nextStoryHint("end_m01aa"));
    EXPECT_EQ(20, hints.nextStoryHint("end_m01aa"));
}

TEST(LoadScreenHints, kotor_takes_its_story_hints_in_one_turn_whatever_the_module) {
    auto screen = screenHints({{"10", "20"}, {"11", "21"}, {"12", "22"}});
    LoadScreenHints hints;
    hints.load(*screen, std::nullopt);

    EXPECT_EQ(20, hints.nextStoryHint("tar_m02aa"));
    EXPECT_EQ(21, hints.nextStoryHint("danm13"));
    EXPECT_EQ(22, hints.nextStoryHint(""));
    EXPECT_EQ(0, hints.gameplayTurn()) << "story hints leave the gameplay turn";
}

TEST(LoadScreenHints, tsl_looks_through_the_rows_for_the_modules_area) {
    auto screen = screenHints({{"10", ""}});
    auto story = storyHints({{"100", "1"}, {"200", "2"}, {"101", "1"}, {"201", "2"}, {"102", "1"}});
    LoadScreenHints hints;
    hints.load(*screen, std::cref(*story));

    EXPECT_EQ(100, hints.nextStoryHint("101per"));
    EXPECT_EQ(101, hints.nextStoryHint("102per"));
    EXPECT_EQ(102, hints.nextStoryHint("101per"));
    EXPECT_EQ(100, hints.nextStoryHint("101per")) << "past the last row the area's turn starts again";

    EXPECT_EQ(200, hints.nextStoryHint("201tel"));
    EXPECT_EQ(201, hints.nextStoryHint("203tel"));
    EXPECT_EQ(200, hints.nextStoryHint("201tel"));

    EXPECT_EQ(1, hints.storyTurn(1)) << "each area keeps its own turn";
    EXPECT_EQ(2, hints.storyTurn(2));
    EXPECT_EQ(0, hints.storyTurn(3));
}

TEST(LoadScreenHints, tsl_has_no_story_hint_for_a_module_name_without_an_area_digit) {
    auto screen = screenHints({{"10", ""}});
    auto story = storyHints({{"100", "1"}, {"200", "2"}});
    LoadScreenHints hints;
    hints.load(*screen, std::cref(*story));

    EXPECT_EQ(0, hints.nextStoryHint("end_m01aa"));
    EXPECT_EQ(0, hints.nextStoryHint(""));
    EXPECT_EQ(0, hints.nextStoryHint("301nar")) << "an area with no rows has none either";
    EXPECT_EQ(0, hints.storyTurn(1));
    EXPECT_EQ(0, hints.storyTurn(2));
    EXPECT_EQ(100, hints.nextStoryHint("101per"));
}

namespace {

// A save's NFO record holding the turns as the game writes them, read back
// as a load reads it.
NFO savedAndRead(const LoadScreenHints &hints) {
    uint8_t gameplay = 0;
    uint8_t story = 0;
    std::array<uint8_t, LoadScreenHints::kAreas> stories {};
    hints.saveTurns(gameplay, story, stories);
    Gff::Builder record;
    record.field(Gff::Field::newByte("GAMEPLAYHINT", gameplay));
    record.field(Gff::Field::newByte("STORYHINT", story));
    for (int area = 0; area < LoadScreenHints::kAreas; ++area) {
        record.field(Gff::Field::newByte("STORYHINT" + std::to_string(area), stories[area]));
    }
    return parseNFO(*record.build());
}

} // namespace

TEST(LoadScreenHints, a_kotor_save_keeps_the_turns_and_gives_them_back) {
    auto screen = screenHints({{"10", "20"}, {"11", "21"}, {"12", "22"}});
    LoadScreenHints played;
    played.load(*screen, std::nullopt);
    played.nextGameplayHint();
    played.nextStoryHint("tar_m02aa");
    played.nextStoryHint("tar_m02aa");

    LoadScreenHints loaded;
    loaded.load(*screen, std::nullopt);
    loaded.restoreTurns(savedAndRead(played));

    EXPECT_EQ(11, loaded.nextGameplayHint());
    EXPECT_EQ(22, loaded.nextStoryHint("tar_m02aa"));
}

TEST(LoadScreenHints, a_tsl_save_keeps_each_areas_turn_and_gives_them_back) {
    auto screen = screenHints({{"10", ""}, {"11", ""}});
    auto story = storyHints({{"100", "1"}, {"200", "2"}, {"101", "1"}, {"201", "2"}});
    LoadScreenHints played;
    played.load(*screen, std::cref(*story));
    played.nextGameplayHint();
    played.nextStoryHint("101per");
    played.nextStoryHint("201tel");
    played.nextStoryHint("201tel");

    LoadScreenHints loaded;
    loaded.load(*screen, std::cref(*story));
    loaded.restoreTurns(savedAndRead(played));

    EXPECT_EQ(11, loaded.nextGameplayHint());
    EXPECT_EQ(101, loaded.nextStoryHint("101per"));
    EXPECT_EQ(200, loaded.nextStoryHint("201tel"));
}
