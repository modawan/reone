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

#include "reone/system/lognames.h"

using namespace reone;

TEST(LogNames, should_find_each_channel_by_its_own_name) {
    for (auto channel : {LogChannel::Global, LogChannel::Resources, LogChannel::Graphics, LogChannel::Audio,
                         LogChannel::GUI, LogChannel::Perception, LogChannel::Conversation, LogChannel::Combat,
                         LogChannel::Script}) {
        EXPECT_EQ(channel, logChannelFromName(logChannelName(channel)));
    }
}

TEST(LogNames, should_name_each_tier_after_its_base_channel) {
    EXPECT_STREQ("resources", logChannelName(LogChannel::Resources2));
    EXPECT_STREQ("script", logChannelName(LogChannel::Script2));
    EXPECT_STREQ("script", logChannelName(LogChannel::Script3));
    EXPECT_EQ(LogChannel::Resources, logChannelFromName("resources"));
    EXPECT_EQ(LogChannel::Script, logChannelFromName("script"));
}

TEST(LogNames, should_find_each_severity_by_its_own_name) {
    for (auto severity : {LogSeverity::Trace, LogSeverity::Debug, LogSeverity::Info, LogSeverity::Warn,
                          LogSeverity::Error, LogSeverity::None}) {
        EXPECT_EQ(severity, logSeverityFromName(logSeverityName(severity)));
    }
}

TEST(LogNames, should_label_severities_for_log_lines) {
    EXPECT_STREQ("TRACE", logSeverityLabel(LogSeverity::Trace));
    EXPECT_STREQ("WARN", logSeverityLabel(LogSeverity::Warn));
}

TEST(LogNames, should_find_names_whatever_their_case) {
    EXPECT_EQ(LogChannel::Global, logChannelFromName("GLOBAL"));
    EXPECT_EQ(LogSeverity::Debug, logSeverityFromName("Debug"));
}

TEST(LogNames, should_not_find_an_unknown_name) {
    EXPECT_EQ(std::nullopt, logChannelFromName("nothing-by-this-name"));
    EXPECT_EQ(std::nullopt, logSeverityFromName("nothing-by-this-name"));
}

TEST(LogNames, should_list_every_channel) {
    auto channels = logChannels();

    for (auto channel : {LogChannel::Global, LogChannel::Resources, LogChannel::Graphics, LogChannel::Audio,
                         LogChannel::GUI, LogChannel::Perception, LogChannel::Conversation, LogChannel::Combat,
                         LogChannel::Script}) {
        EXPECT_NE(channels.end(), std::find(channels.begin(), channels.end(), channel));
    }
}

TEST(LogNames, should_list_severities_lowest_first) {
    auto expected = std::vector<LogSeverity> {LogSeverity::Trace, LogSeverity::Debug, LogSeverity::Info,
                                              LogSeverity::Warn, LogSeverity::Error, LogSeverity::None};

    EXPECT_EQ(expected, logSeverities());
}
