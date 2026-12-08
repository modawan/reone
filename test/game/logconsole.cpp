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

#include "reone/game/game.h"
#include "reone/system/logger.h"
#include "reone/system/logspec.h"

#include "../fixtures/engine.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

namespace {

// Runs the console's logsev command on the logger every test shares, and
// puts that logger's spec back afterwards.
struct LogConsoleFixture : Test {
    void SetUp() override {
        ON_CALL(engine.sceneModule().graphs(), get(_))
            .WillByDefault(ReturnRef(sceneGraph));
        game = std::make_unique<Game>(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
        TestGameModule::initConsole(*game);
        before = Logger::instance.spec();
    }

    void TearDown() override {
        Logger::instance.setSpec(before);
    }

    TestEngine &engine = testEngine();
    NiceMock<scene::MockSceneGraph> sceneGraph;
    StubConsole console;
    std::unique_ptr<Game> game;
    LogSpec before;
};

} // namespace

TEST_F(LogConsoleFixture, logsev_prints_the_levels_in_use) {
    Logger::instance.setSpec(LogSpec {LogSeverity::Warn, {{LogChannel::Script, LogSeverity::Debug}}});

    console.execute("logsev");

    EXPECT_EQ(std::vector<std::string> {"warn,script=debug"}, console.lines);
}

TEST_F(LogConsoleFixture, logsev_replaces_every_level_with_a_spec) {
    Logger::instance.setSpec(LogSpec {LogSeverity::Error, {{LogChannel::Graphics, LogSeverity::Debug}}});

    console.execute("logsev", {"warn,script=debug"});

    auto spec = Logger::instance.spec();
    EXPECT_EQ(LogSeverity::Warn, spec.defaultSeverity);
    EXPECT_EQ((std::map<LogChannel, LogSeverity> {{LogChannel::Script, LogSeverity::Debug}}), spec.channelSeverities);
    EXPECT_TRUE(Logger::instance.isEnabled(LogChannel::ScriptActions, LogSeverity::Debug));
    EXPECT_FALSE(Logger::instance.isEnabled(LogChannel::Graphics, LogSeverity::Debug));
    EXPECT_EQ(std::vector<std::string> {"Log levels changed to warn,script=debug"}, console.lines);
}

TEST_F(LogConsoleFixture, logsev_reads_a_spec_typed_with_spaces_as_the_option_does) {
    console.execute("logsev", {"warn,", "script", "=", "debug"});

    EXPECT_EQ("warn,script=debug", formatLogSpec(Logger::instance.spec()));
}

TEST_F(LogConsoleFixture, logsev_changes_nothing_when_an_entry_cannot_be_read) {
    Logger::instance.setSpec(LogSpec {LogSeverity::Warn, {{LogChannel::Script, LogSeverity::Debug}}});

    console.execute("logsev", {"error,scirpt=trace"});

    EXPECT_EQ("warn,script=debug", formatLogSpec(Logger::instance.spec()));
    EXPECT_EQ((std::vector<std::string> {"logsev: 'scirpt' in 'scirpt=trace' is not a log channel", "logsev: levels unchanged"}),
              console.lines);
}
