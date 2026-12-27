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

#include "reone/game/resourceretirement.h"
#include "reone/resource/decodedcache.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

namespace {

using Micros = std::chrono::microseconds;

// What was asked of a provider, in the order it was asked, by a clock that
// only the test moves: no time passes but what an answer is said to take
// and what the test lets pass between turns.
struct Asked {
    struct Answer {
        Retired retired;
        /** How long the provider is at it before it answers. */
        Micros takes {0};

        Answer(Retired retired = Retired(), Micros takes = Micros(0)) :
            retired(retired), takes(takes) {}
    };

    std::vector<std::string> calls;
    /** What each call to retire answers, in turn; nothing let go of, no more and no time once they run out. */
    std::deque<Answer> modelAnswers;
    std::deque<Answer> textureAnswers;
    std::chrono::steady_clock::time_point now {std::chrono::steady_clock::time_point() + std::chrono::hours(1)};
    /** What each call to retire was left of its turn: its deadline less the time it was called at. */
    std::vector<Micros> left;
    /** The deadline each call to retire was given. */
    std::vector<std::chrono::steady_clock::time_point> deadlines;

    Retired retire(std::deque<Answer> &answers, std::chrono::steady_clock::time_point deadline) {
        left.push_back(std::chrono::duration_cast<Micros>(deadline - now));
        deadlines.push_back(deadline);
        if (answers.empty()) {
            return Retired();
        }
        auto answer = answers.front();
        answers.pop_front();
        now += answer.takes;
        return answer.retired;
    }
};

class FakeModels : public IModels {
public:
    explicit FakeModels(Asked &asked) :
        _asked(asked) {}

    std::shared_ptr<graphics::Model> get(const std::string &) override { return nullptr; }
    std::optional<std::shared_ptr<graphics::Model>> poll(const std::string &) override { return std::shared_ptr<graphics::Model>(); }
    void setDemandTime(DemandTime now) override { _asked.calls.push_back("models at " + std::to_string(now)); }
    Retired retire(DemandTime before, std::chrono::steady_clock::time_point deadline) override {
        _asked.calls.push_back("models before " + std::to_string(before));
        return _asked.retire(_asked.modelAnswers, deadline);
    }

private:
    Asked &_asked;
};

class FakeTextures : public ITextures {
public:
    explicit FakeTextures(Asked &asked) :
        _asked(asked) {}

    void clear() override {}
    std::shared_ptr<graphics::Texture> get(const std::string &, graphics::TextureUsage) override { return nullptr; }
    void setDemandTime(DemandTime now) override { _asked.calls.push_back("textures at " + std::to_string(now)); }
    Retired retire(DemandTime before, std::chrono::steady_clock::time_point deadline) override {
        _asked.calls.push_back("textures before " + std::to_string(before));
        return _asked.retire(_asked.textureAnswers, deadline);
    }

private:
    Asked &_asked;
};

Retired more(std::uint64_t entries = 1) {
    Retired retired;
    retired.released.entries = entries;
    retired.more = true;
    return retired;
}

Retired through(std::uint64_t entries = 0) {
    Retired retired;
    retired.released.entries = entries;
    return retired;
}

Asked::Answer taking(Micros time, Retired retired) {
    return Asked::Answer(retired, time);
}

class ResourceRetirementTest : public testing::Test {
protected:
    using Calls = std::vector<std::string>;

    static constexpr Micros kTurn {2000};

    /// A retirement that reads the time the test keeps.
    ResourceRetirement make(int window, Micros turn = kTurn) {
        return ResourceRetirement(_models, _textures, window, turn, [this]() { return _asked.now; });
    }

    /// What was asked of the providers since this was last called.
    Calls calls() {
        return std::exchange(_asked.calls, {});
    }

    /// What each call to retire since this was last called was left of its turn.
    std::vector<Micros> left() {
        return std::exchange(_asked.left, {});
    }

    /// A frame goes by before the next turn.
    void frame() {
        _asked.now += std::chrono::milliseconds(16);
    }

    /// Loads complete, and the frame the last of them completed in is
    /// presented: a sweep begins with the frame after it.
    void completeLoads(ResourceRetirement &retirement, int loads) {
        for (int i = 0; i < loads; ++i) {
            retirement.loadBegun();
            retirement.loadCompleted();
        }
        retirement.turn();
    }

    Asked _asked;
    FakeModels _models {_asked};
    FakeTextures _textures {_asked};
};

} // namespace

TEST_F(ResourceRetirementTest, a_load_asks_at_the_time_it_will_complete_at_and_play_at_the_time_of_the_load_before_it) {
    auto retirement = make(4);

    retirement.loadBegun();
    EXPECT_EQ((Calls {"models at 1", "textures at 1"}), calls());
    retirement.loadCompleted();
    EXPECT_EQ((Calls {"models at 1", "textures at 1"}), calls());
    EXPECT_EQ(1u, retirement.time());

    retirement.loadBegun();
    EXPECT_EQ((Calls {"models at 2", "textures at 2"}), calls());
}

TEST_F(ResourceRetirementTest, the_frame_a_load_completed_in_is_left_alone_and_the_sweep_begins_after_the_next) {
    auto retirement = make(1);
    retirement.loadBegun();
    retirement.loadCompleted();
    calls();

    retirement.turn();
    EXPECT_TRUE(calls().empty()) << "no turn stands before the first frame the place is played in";
    EXPECT_TRUE(retirement.isSweepDue());

    retirement.turn();
    EXPECT_EQ((Calls {"models before 1", "textures before 1"}), calls());
    EXPECT_FALSE(retirement.isSweepDue());

    // Each load that completes, again.
    retirement.loadBegun();
    retirement.loadCompleted();
    calls();
    retirement.turn();
    EXPECT_TRUE(calls().empty());
    retirement.turn();
    EXPECT_EQ((Calls {"models before 2", "textures before 2"}), calls());
}

TEST_F(ResourceRetirementTest, nothing_is_looked_at_before_as_many_loads_have_completed_as_the_window_is_long) {
    auto retirement = make(4);

    completeLoads(retirement, 3);
    calls();
    EXPECT_TRUE(retirement.isSweepDue());
    retirement.turn();

    EXPECT_TRUE(calls().empty()) << "nothing can have gone unasked for through four loads yet";
    EXPECT_FALSE(retirement.isSweepDue());
}

TEST_F(ResourceRetirementTest, a_completed_load_lets_go_of_what_was_last_asked_for_a_window_of_loads_ago) {
    auto retirement = make(4);

    completeLoads(retirement, 4);
    calls();
    retirement.turn();
    // What load 1 asked for is kept: it is one of the last four.
    EXPECT_EQ((Calls {"models before 1", "textures before 1"}), calls());

    completeLoads(retirement, 1);
    calls();
    retirement.turn();
    EXPECT_EQ((Calls {"models before 2", "textures before 2"}), calls()) << "the models first, then the textures";
    EXPECT_FALSE(retirement.isSweepDue());

    retirement.turn();
    retirement.turn();
    EXPECT_TRUE(calls().empty()) << "a sweep that is over looks at nothing until the next load completes";
}

TEST_F(ResourceRetirementTest, a_sweep_goes_on_a_turn_at_a_time_from_where_it_was) {
    auto retirement = make(1, Micros(1500));
    completeLoads(retirement, 2);
    calls();
    _asked.modelAnswers = {more(), more()};
    _asked.textureAnswers = {more()};

    retirement.turn();
    EXPECT_EQ((Calls {"models before 2"}), calls()) << "the textures wait until the models are through";
    retirement.turn();
    EXPECT_EQ((Calls {"models before 2"}), calls());
    retirement.turn();
    EXPECT_EQ((Calls {"models before 2", "textures before 2"}), calls());
    EXPECT_TRUE(retirement.isSweepDue());
    retirement.turn();
    EXPECT_EQ((Calls {"textures before 2"}), calls()) << "the models were through and are not gone through again";
    EXPECT_FALSE(retirement.isSweepDue());
    retirement.turn();
    EXPECT_TRUE(calls().empty());

    EXPECT_EQ(std::vector<Micros>(5, Micros(1500)), left()) << "each is given the time the retirement was made with, where none of it has gone";
}

TEST_F(ResourceRetirementTest, a_load_that_does_not_complete_counts_for_nothing) {
    auto retirement = make(1);
    completeLoads(retirement, 2);
    retirement.turn();
    calls();

    // A load begins and is given up: the game is back where it was.
    retirement.loadBegun();
    EXPECT_EQ((Calls {"models at 3", "textures at 3"}), calls());
    retirement.turn();

    EXPECT_EQ((Calls {"models at 2", "textures at 2"}), calls()) << "play asks at the time of the last load to complete, and no sweep is due";
    EXPECT_EQ(2u, retirement.time());

    // The next load to complete is the third.
    completeLoads(retirement, 1);
    calls();
    retirement.turn();
    EXPECT_EQ((Calls {"models before 3", "textures before 3"}), calls());
}

TEST_F(ResourceRetirementTest, a_window_of_none_keeps_everything) {
    auto retirement = make(0);

    completeLoads(retirement, 6);
    EXPECT_FALSE(retirement.isSweepDue());
    calls();
    retirement.turn();

    EXPECT_TRUE(calls().empty());
    EXPECT_EQ(6u, retirement.time());
}

TEST_F(ResourceRetirementTest, a_provider_that_is_not_ready_is_come_back_to_and_the_other_left_until_then) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    Retired notNow;
    notNow.more = true;
    _asked.modelAnswers = {notNow, notNow};

    retirement.turn();
    retirement.turn();
    EXPECT_EQ((Calls {"models before 1", "models before 1"}), calls());
    retirement.turn();
    EXPECT_EQ((Calls {"models before 1", "textures before 1"}), calls());
    EXPECT_FALSE(retirement.isSweepDue());
}

// A turn has one time for the models and the textures both. The models are
// given all of it; the textures what the models left; and with none left
// they wait for the next frame, where the turn is theirs from its start.

TEST_F(ResourceRetirementTest, the_textures_are_given_what_the_models_left_of_the_turn) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    _asked.modelAnswers = {taking(Micros(700), through(3))};

    retirement.turn();

    EXPECT_EQ((Calls {"models before 1", "textures before 1"}), calls());
    EXPECT_EQ((std::vector<Micros> {Micros(2000), Micros(1300)}), left());
    EXPECT_EQ(_asked.deadlines.at(0), _asked.deadlines.at(1)) << "one deadline for both";
    EXPECT_FALSE(retirement.isSweepDue());
}

TEST_F(ResourceRetirementTest, the_textures_wait_for_the_next_frame_when_the_models_are_through_as_the_turn_ends) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    _asked.modelAnswers = {taking(Micros(2000), through(3))};

    retirement.turn();
    EXPECT_EQ((Calls {"models before 1"}), calls()) << "none of the turn is left";
    EXPECT_TRUE(retirement.isSweepDue());

    frame();
    retirement.turn();
    EXPECT_EQ((Calls {"textures before 1"}), calls()) << "the models were through and are not gone through again";
    EXPECT_EQ((std::vector<Micros> {Micros(2000), Micros(2000)}), left()) << "the textures have a turn of their own";
    EXPECT_FALSE(retirement.isSweepDue());
}

TEST_F(ResourceRetirementTest, with_no_model_to_let_go_of_the_textures_have_the_turn) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    // Looking through the models took a little, and let go of none.
    _asked.modelAnswers = {taking(Micros(90), through(0))};
    _asked.textureAnswers = {taking(Micros(2400), more(5)), taking(Micros(300), through(2))};

    retirement.turn();
    EXPECT_EQ((Calls {"models before 1", "textures before 1"}), calls());
    EXPECT_EQ((std::vector<Micros> {Micros(2000), Micros(1910)}), left());
    frame();
    retirement.turn();

    EXPECT_EQ((Calls {"textures before 1"}), calls());
    EXPECT_FALSE(retirement.isSweepDue());
}

// Looking through many models can itself use the turn up, with nothing to
// let go of among them.
TEST_F(ResourceRetirementTest, models_looked_through_for_the_whole_turn_with_none_to_let_go_of_leave_the_textures_to_the_next) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    _asked.modelAnswers = {taking(Micros(2000), through(0))};

    retirement.turn();
    EXPECT_EQ((Calls {"models before 1"}), calls());
    frame();
    retirement.turn();

    EXPECT_EQ((Calls {"textures before 1"}), calls());
    EXPECT_FALSE(retirement.isSweepDue());
}

// One thing let go of can take longer than a turn. A turn is over by one
// such at most: the models' last and the textures' first are not both in it.
TEST_F(ResourceRetirementTest, a_turn_runs_over_by_what_one_provider_let_go_of_and_not_by_both) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    _asked.modelAnswers = {taking(Micros(5000), through(1))};
    _asked.textureAnswers = {taking(Micros(4000), more(1)), taking(Micros(100), through(1))};
    std::vector<Micros> turns;
    const auto turn = [&]() {
        const auto begun = _asked.now;
        retirement.turn();
        turns.push_back(std::chrono::duration_cast<Micros>(_asked.now - begun));
        frame();
    };

    turn();
    turn();
    turn();

    EXPECT_EQ((std::vector<Micros> {Micros(5000), Micros(4000), Micros(100)}), turns);
    EXPECT_EQ((Calls {"models before 1", "textures before 1", "textures before 1"}), calls());
    EXPECT_FALSE(retirement.isSweepDue());
}

TEST_F(ResourceRetirementTest, a_load_that_completes_while_the_textures_wait_makes_its_own_sweep_due_from_the_models) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    _asked.modelAnswers = {taking(Micros(2500), through(1))};
    retirement.turn();
    ASSERT_EQ((Calls {"models before 1"}), calls());

    completeLoads(retirement, 1);
    calls();
    frame();
    retirement.turn();

    EXPECT_EQ((Calls {"models before 2", "textures before 2"}), calls());
    EXPECT_FALSE(retirement.isSweepDue());
}

TEST_F(ResourceRetirementTest, a_load_that_does_not_complete_while_the_textures_wait_leaves_them_to_the_next_turn) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    _asked.modelAnswers = {taking(Micros(2500), through(1))};
    retirement.turn();
    ASSERT_EQ((Calls {"models before 1"}), calls());

    retirement.loadBegun();
    calls();
    frame();
    retirement.turn();

    EXPECT_EQ((Calls {"models at 1", "textures at 1", "textures before 1"}), calls()) << "the models were through, and are not gone through again";
    EXPECT_EQ(Micros(2000), left().back());
    EXPECT_FALSE(retirement.isSweepDue());
}

// A provider that is reading ahead says there is more and takes no time.
// It is asked again a frame, once, and the other waits its turn.
TEST_F(ResourceRetirementTest, a_provider_that_is_not_ready_is_asked_once_a_frame) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    Retired notNow;
    notNow.more = true;
    _asked.textureAnswers = {notNow, notNow, notNow};

    for (int i = 0; i < 3; ++i) {
        retirement.turn();
        EXPECT_TRUE(retirement.isSweepDue());
        frame();
    }
    EXPECT_EQ((Calls {"models before 1", "textures before 1", "textures before 1", "textures before 1"}), calls());
    retirement.turn();

    EXPECT_EQ((Calls {"textures before 1"}), calls());
    EXPECT_FALSE(retirement.isSweepDue());
}

// Each thing let go of takes five times the turn. Every turn lets go of
// one, of whichever is in hand, and the sweep comes to its end.
TEST_F(ResourceRetirementTest, a_sweep_of_things_that_each_outlast_the_turn_comes_to_its_end_a_thing_a_turn) {
    auto retirement = make(1);
    completeLoads(retirement, 1);
    calls();
    const Micros kLong {10000};
    _asked.modelAnswers = {taking(kLong, more()), taking(kLong, more()), taking(kLong, through(1))};
    _asked.textureAnswers = {taking(kLong, more()), taking(kLong, through(1))};
    int turns = 0;

    while (retirement.isSweepDue() && turns < 100) {
        retirement.turn();
        ++turns;
        frame();
    }

    EXPECT_EQ(5, turns) << "one provider's one thing a turn, and no turn with nothing done";
    EXPECT_EQ((Calls {"models before 1", "models before 1", "models before 1", "textures before 1", "textures before 1"}), calls());
    EXPECT_EQ(std::vector<Micros>(5, Micros(2000)), left()) << "every one begun with the whole turn before it";
}

// Each turn's deadline is the time the turn began at and the time a turn is
// given, whatever went before.
TEST_F(ResourceRetirementTest, each_turn_has_its_deadline_from_when_it_began) {
    auto retirement = make(1, Micros(1500));
    completeLoads(retirement, 1);
    _asked.modelAnswers = {taking(Micros(9000), more()), taking(Micros(10), more())};
    std::vector<std::chrono::steady_clock::time_point> expected;

    for (int i = 0; i < 3; ++i) {
        expected.push_back(_asked.now + Micros(1500));
        retirement.turn();
        frame();
    }
    // The third turn went on to the textures, by the deadline the models had.
    expected.push_back(expected.back());

    EXPECT_EQ(expected, _asked.deadlines);
}

namespace {

// Textures kept as the engine keeps them, each by a name, and let go of as
// the engine lets go of them: the stand-in for the models still answers as
// it is told to.
class KeptTextures : public ITextures {
public:
    void clear() override {}
    std::shared_ptr<graphics::Texture> get(const std::string &, graphics::TextureUsage) override { return nullptr; }
    void setDemandTime(DemandTime now) override { _cache.setDemandTime(now); }
    Retired retire(DemandTime before, std::chrono::steady_clock::time_point) override {
        return _cache.retire(before, std::chrono::steady_clock::time_point::max());
    }

    std::shared_ptr<int> ask(const std::string &name) {
        return _cache.get(name, [](ResourceReads &) { return std::make_shared<int>(0); }).value;
    }

    /// Takes what is kept into use, and asks for nothing.
    std::shared_ptr<int> hold(const std::string &name) {
        return _cache.find(name)->value;
    }

    bool keeps(const std::string &name) { return _cache.find(name) != nullptr; }

private:
    DecodedCache<std::string, int> _cache;
};

} // namespace

// The textures wait a frame for their turn, and the game plays on in it.
// What comes into use in that frame, though nothing asks for it, is in use
// when their turn comes.
TEST_F(ResourceRetirementTest, a_texture_taken_into_use_while_the_textures_wait_is_kept_when_their_turn_comes) {
    KeptTextures textures;
    ResourceRetirement retirement(_models, textures, 1, kTurn, [this]() { return _asked.now; });
    retirement.loadBegun();
    textures.ask("door");
    textures.ask("wall");
    retirement.loadCompleted();
    retirement.loadBegun();
    retirement.loadCompleted();
    retirement.turn();
    _asked.modelAnswers = {taking(Micros(2500), through(1))};

    retirement.turn();
    ASSERT_TRUE(retirement.isSweepDue()) << "the textures wait";
    ASSERT_TRUE(textures.keeps("door"));
    auto door = textures.hold("door");
    frame();
    retirement.turn();

    EXPECT_FALSE(retirement.isSweepDue());
    EXPECT_TRUE(textures.keeps("door")) << "in use since, and unasked for as long as the other";
    EXPECT_FALSE(textures.keeps("wall")) << "unasked for through the window";
}
