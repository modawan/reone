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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/game/gui/ingame/journal.h"
#include "reone/game/journal.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"

#include "../fixtures/resource.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

using testing::_;
using testing::NiceMock;
using testing::Return;

namespace reone::game {

class JournalMenuTestAccess {
public:
    struct Row {
        Journal::Quest quest;
        resource::JRL::Category category;
        std::string name;
    };

    static std::vector<std::string> sort(std::vector<Row> input, int sort) {
        std::vector<JournalMenu::Row> rows;
        rows.reserve(input.size());
        for (auto &row : input) {
            rows.push_back({&row.quest, &row.category, row.name});
        }
        JournalMenu::sortRows(rows, static_cast<JournalMenu::Sort>(sort));

        std::vector<std::string> result;
        result.reserve(rows.size());
        for (const auto &row : rows) {
            result.push_back(row.quest->plotId);
        }
        return result;
    }
};

} // namespace reone::game

class JournalTest : public ::testing::Test {
protected:
    void SetUp() override {
        auto entry1 = std::make_shared<Gff>(
            0,
            std::vector<Gff::Field> {
                Gff::Field::newDword("ID", 10),
                Gff::Field::newWord("End", 0),
                Gff::Field::newCExoLocString("Text", -1, "first step"),
                Gff::Field::newFloat("XP_Percentage", 0.5f)});

        auto entry2 = std::make_shared<Gff>(
            0,
            std::vector<Gff::Field> {
                Gff::Field::newDword("ID", 20),
                Gff::Field::newWord("End", 1),
                Gff::Field::newCExoLocString("Text", 123, ""),
                Gff::Field::newFloat("XP_Percentage", 1.0f)});

        auto category = std::make_shared<Gff>(
            0,
            std::vector<Gff::Field> {
                Gff::Field::newCExoString("Tag", "test_plot"),
                Gff::Field::newCExoLocString("Name", 42, ""),
                Gff::Field::newInt("PlotIndex", 4),
                Gff::Field::newList("EntryList", {entry1, entry2})});

        _jrlGff = std::make_shared<Gff>(
            0xffffffff,
            std::vector<Gff::Field> {
                Gff::Field::newList("Categories", {category})});

        ON_CALL(_gffs, get(_, _)).WillByDefault(Return(_jrlGff));

        _journal = std::make_unique<Journal>(_gffs, _strings, _twoDas);
    }

    NiceMock<MockGffs> _gffs;
    NiceMock<MockStrings> _strings;
    NiceMock<MockTwoDAs> _twoDas;
    std::shared_ptr<Gff> _jrlGff;
    std::unique_ptr<Journal> _journal;
};

TEST_F(JournalTest, should_add_entry_and_advance_to_higher_state) {
    EXPECT_TRUE(_journal->addEntry("test_plot", 10));
    EXPECT_EQ(10, _journal->getEntryState("test_plot"));

    EXPECT_TRUE(_journal->addEntry("test_plot", 20));
    EXPECT_EQ(20, _journal->getEntryState("test_plot"));

    EXPECT_EQ(1ll, _journal->quests().size());
}

TEST_F(JournalTest, should_stamp_only_accepted_entry_changes_with_the_world_clock) {
    std::pair<uint32_t, uint32_t> now {2, 30};
    _journal->setClock([&now]() { return now; });

    EXPECT_TRUE(_journal->addEntry("test_plot", 10));
    ASSERT_EQ(1u, _journal->quests().size());
    EXPECT_EQ(2u, _journal->quests()[0].date);
    EXPECT_EQ(30u, _journal->quests()[0].time);

    now = {3, 40};
    EXPECT_FALSE(_journal->addEntry("test_plot", 10));
    EXPECT_FALSE(_journal->addEntry("test_plot", 5));
    EXPECT_EQ(2u, _journal->quests()[0].date);
    EXPECT_EQ(30u, _journal->quests()[0].time);

    EXPECT_TRUE(_journal->addEntry("test_plot", 20));
    EXPECT_EQ(3u, _journal->quests()[0].date);
    EXPECT_EQ(40u, _journal->quests()[0].time);
}

TEST(JournalMenu, should_sort_quests_and_keep_newest_first_among_equal_rows) {
    using Row = JournalMenuTestAccess::Row;
    const std::vector<Row> rows {
        {{"beta", 10, 1, 10}, {"beta", {-1, {{0, "Beta"}}}, 2, 1}, "Beta"},
        {{"alpha_old", 10, 1, 20}, {"alpha_old", {-1, {{0, "Alpha"}}}, 1, 2}, "Alpha"},
        {{"alpha_new", 10, 2, 5}, {"alpha_new", {-1, {{0, "Alpha"}}}, 1, 2}, "Alpha"},
        {{"gamma", 10, 3, 0}, {"gamma", {-1, {{0, "Gamma"}}}, 3, 0}, "Gamma"},
    };

    EXPECT_EQ((std::vector<std::string> {"gamma", "alpha_new", "alpha_old", "beta"}),
              JournalMenuTestAccess::sort(rows, 0));
    EXPECT_EQ((std::vector<std::string> {"alpha_new", "alpha_old", "beta", "gamma"}),
              JournalMenuTestAccess::sort(rows, 1));
    EXPECT_EQ((std::vector<std::string> {"alpha_new", "alpha_old", "beta", "gamma"}),
              JournalMenuTestAccess::sort(rows, 2));
    EXPECT_EQ((std::vector<std::string> {"alpha_new", "alpha_old", "beta", "gamma"}),
              JournalMenuTestAccess::sort(rows, 3));
}

TEST_F(JournalTest, should_not_regress_to_lower_state_without_override) {
    _journal->addEntry("test_plot", 20);

    EXPECT_FALSE(_journal->addEntry("test_plot", 10));
    EXPECT_EQ(20, _journal->getEntryState("test_plot"));
}

TEST_F(JournalTest, should_regress_to_lower_state_with_override) {
    _journal->addEntry("test_plot", 20);

    EXPECT_TRUE(_journal->addEntry("test_plot", 10, true));
    EXPECT_EQ(10, _journal->getEntryState("test_plot"));
}

TEST_F(JournalTest, should_apply_equal_state_only_with_override) {
    _journal->addEntry("test_plot", 10);

    EXPECT_FALSE(_journal->addEntry("test_plot", 10));
    EXPECT_TRUE(_journal->addEntry("test_plot", 10, true));
    EXPECT_EQ(10, _journal->getEntryState("test_plot"));
}

TEST_F(JournalTest, should_match_plot_ids_case_insensitively) {
    _journal->addEntry("Test_Plot", 10);

    EXPECT_EQ(10, _journal->getEntryState("TEST_PLOT"));

    _journal->addEntry("test_plot", 20);
    EXPECT_EQ(1ll, _journal->quests().size());
}

TEST_F(JournalTest, should_remove_entry) {
    _journal->addEntry("test_plot", 10);

    EXPECT_TRUE(_journal->removeEntry("test_plot"));
    EXPECT_EQ(0, _journal->getEntryState("test_plot"));
    EXPECT_TRUE(_journal->quests().empty());

    EXPECT_FALSE(_journal->removeEntry("test_plot"));
}

TEST_F(JournalTest, should_return_zero_state_for_unknown_plot) {
    EXPECT_EQ(0, _journal->getEntryState("unknown_plot"));
}

TEST_F(JournalTest, should_look_up_current_entry_by_id_not_index) {
    const JRL::Entry *entry = _journal->findEntry("test_plot", 20);

    ASSERT_TRUE(entry);
    EXPECT_EQ(20u, entry->id);

    EXPECT_FALSE(_journal->findEntry("test_plot", 1));
}

TEST_F(JournalTest, should_derive_completion_from_current_entry_end_flag) {
    _journal->addEntry("test_plot", 10);
    EXPECT_FALSE(_journal->isCompleted("test_plot"));

    _journal->addEntry("test_plot", 20);
    EXPECT_TRUE(_journal->isCompleted("test_plot"));
}

TEST_F(JournalTest, should_keep_showing_last_entry_at_state_without_one) {
    EXPECT_FALSE(_journal->addEntry("test_plot", 0));
    EXPECT_TRUE(_journal->quests().empty());

    EXPECT_CALL(_strings, getText(123)).WillRepeatedly(Return("all done"));
    // The notice of a change names the quest.
    EXPECT_CALL(_strings, getText(42)).WillRepeatedly(Return("Test Quest"));
    _journal->addEntry("test_plot", 20);
    bool noticeEnds = false;
    _journal->setOnQuestChanged([&noticeEnds](const Journal::EntryChange &change) { noticeEnds = change.end; });
    EXPECT_TRUE(_journal->addEntry("test_plot", 33, true));

    EXPECT_EQ(33, _journal->getEntryState("test_plot"));
    EXPECT_EQ("all done", _journal->getShownText("test_plot"));
    EXPECT_TRUE(_journal->isCompleted("test_plot"));
    EXPECT_TRUE(noticeEnds);
}

TEST_F(JournalTest, should_tell_when_a_state_only_loses_experience) {
    // The quest's plot, 4, gives nothing until the plots are read.
    EXPECT_FALSE(_journal->losesExperience("test_plot", 30));

    TwoDA::Builder plots;
    plots.columns({"label", "xp"});
    for (int plot = 0; plot < 5; ++plot) {
        plots.row({"plot", "1000"});
    }
    EXPECT_CALL(_twoDas, get("plot")).WillOnce(Return(std::shared_ptr<TwoDA>(plots.build())));
    _journal->init();

    // State 30 gives nothing and passes over 10 and 20. State 20 passes over
    // 10, but gives experience itself.
    EXPECT_TRUE(_journal->losesExperience("test_plot", 30));
    EXPECT_FALSE(_journal->losesExperience("test_plot", 20));
    EXPECT_FALSE(_journal->losesExperience("unknown_plot", 30));

    _journal->addEntry("test_plot", 20);
    EXPECT_FALSE(_journal->losesExperience("test_plot", 30));
}

TEST_F(JournalTest, should_resolve_quest_name_and_entry_text) {
    EXPECT_CALL(_strings, getText(42)).WillOnce(Return("Test Quest"));
    EXPECT_EQ("Test Quest", _journal->getQuestName("test_plot"));

    EXPECT_EQ("first step", _journal->getEntryText("test_plot", 10));

    EXPECT_CALL(_strings, getText(123)).WillOnce(Return("all done"));
    EXPECT_EQ("all done", _journal->getEntryText("test_plot", 20));
}

TEST_F(JournalTest, should_restore_entry_verbatim) {
    _journal->addEntry("test_plot", 20);

    _journal->restoreEntry("test_plot", 10, 1, 2);

    EXPECT_EQ(10, _journal->getEntryState("test_plot"));
    ASSERT_EQ(1ll, _journal->quests().size());
    EXPECT_EQ(1u, _journal->quests()[0].date);
    EXPECT_EQ(2u, _journal->quests()[0].time);
}

TEST_F(JournalTest, should_track_state_for_plot_missing_from_global_journal) {
    EXPECT_TRUE(_journal->addEntry("unlisted_plot", 5));
    EXPECT_EQ(5, _journal->getEntryState("unlisted_plot"));
    EXPECT_FALSE(_journal->isCompleted("unlisted_plot"));
    EXPECT_EQ("", _journal->getQuestName("unlisted_plot"));
}

TEST_F(JournalTest, should_notify_listener_only_when_state_changes) {
    int notified = 0;
    _journal->setOnQuestChanged([&notified](const Journal::EntryChange &) { ++notified; });

    _journal->addEntry("test_plot", 10);
    EXPECT_EQ(1, notified) << "new quest should notify";

    _journal->addEntry("test_plot", 10);
    EXPECT_EQ(1, notified) << "same state should not notify";

    _journal->addEntry("test_plot", 5);
    EXPECT_EQ(1, notified) << "lower state without override should not notify";

    _journal->addEntry("test_plot", 20);
    EXPECT_EQ(2, notified) << "higher state should notify";

    _journal->addEntry("test_plot", 10, true);
    EXPECT_EQ(3, notified) << "lower state with override should notify";
}

TEST_F(JournalTest, should_report_authored_plot_xp_only_for_accepted_entry_changes) {
    std::vector<Journal::EntryChange> changes;
    _journal->setOnQuestChanged([&changes](const Journal::EntryChange &change) {
        changes.push_back(change);
    });

    EXPECT_TRUE(_journal->addEntry("test_plot", 10));
    EXPECT_FALSE(_journal->addEntry("test_plot", 10));
    EXPECT_FALSE(_journal->addEntry("test_plot", 5));
    EXPECT_TRUE(_journal->addEntry("test_plot", 20));

    ASSERT_EQ(2u, changes.size());
    EXPECT_EQ(4, changes[0].plotIndex);
    EXPECT_FLOAT_EQ(0.5f, changes[0].xpPercentage);
    EXPECT_EQ(4, changes[1].plotIndex);
    EXPECT_FLOAT_EQ(1.0f, changes[1].xpPercentage);
}

TEST_F(JournalTest, should_notify_listener_on_remove_but_not_restore) {
    int notified = 0;
    _journal->setOnQuestChanged([&notified](const Journal::EntryChange &) { ++notified; });

    _journal->restoreEntry("test_plot", 10, 0, 0);
    EXPECT_EQ(0, notified);

    _journal->removeEntry("test_plot");
    EXPECT_EQ(1, notified);
}

TEST_F(JournalTest, should_clear_state_on_reset) {
    _journal->addEntry("test_plot", 10);

    _journal->reset();

    EXPECT_EQ(0, _journal->getEntryState("test_plot"));
    EXPECT_TRUE(_journal->quests().empty());
}
