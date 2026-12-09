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
    for (auto channel : logChannels()) {
        EXPECT_EQ(channel, logChannelFromName(logChannelName(channel)));
    }
}

TEST(LogNames, should_find_each_severity_by_its_own_name) {
    for (auto severity : {LogSeverity::Trace, LogSeverity::Debug, LogSeverity::Info, LogSeverity::Warn,
                          LogSeverity::Error, LogSeverity::Off}) {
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
    auto expected = std::vector<LogChannel> {LogChannel::Global, LogChannel::Resources, LogChannel::ResourcesLookups,
                                             LogChannel::Loading, LogChannel::Graphics, LogChannel::Audio,
                                             LogChannel::GUI, LogChannel::Scene, LogChannel::Game,
                                             LogChannel::GamePerception, LogChannel::GameConversation, LogChannel::GameCombat,
                                             LogChannel::Script, LogChannel::ScriptActions, LogChannel::Tools};

    EXPECT_EQ(expected, logChannels());
}

TEST(LogNames, should_list_severities_lowest_first) {
    auto expected = std::vector<LogSeverity> {LogSeverity::Trace, LogSeverity::Debug, LogSeverity::Info,
                                              LogSeverity::Warn, LogSeverity::Error, LogSeverity::Off};

    EXPECT_EQ(expected, logSeverities());
}

TEST(LogNames, should_name_every_severity_lowest_first) {
    EXPECT_EQ("trace, debug, info, warn, error, off", logSeverityNames());
}

TEST(LogNames, should_spell_each_channels_name_in_its_identifier) {
    auto spelling = [](std::string text) {
        text.erase(std::remove(text.begin(), text.end(), '.'), text.end());
        return boost::to_lower_copy(text);
    };
#define REONE_LOG_CHANNEL_SPELLING(identifier, name, parent) EXPECT_EQ(spelling(#identifier), spelling(name));
    REONE_LOG_CHANNELS(REONE_LOG_CHANNEL_SPELLING)
#undef REONE_LOG_CHANNEL_SPELLING
}

TEST(LogNames, should_give_a_child_channel_its_parent) {
    EXPECT_EQ(LogChannel::Script, logChannelParent(LogChannel::ScriptActions));
    EXPECT_EQ(std::nullopt, logChannelParent(LogChannel::Script));
}

TEST(LogNames, should_give_a_parent_to_each_dotted_name) {
    for (auto channel : logChannels()) {
        auto name = std::string(logChannelName(channel));
        EXPECT_EQ(name.find('.') != std::string::npos, logChannelParent(channel).has_value()) << name;
    }
}

TEST(LogNames, should_list_each_child_channel_under_its_parent) {
    auto channels = logChannels();

    for (size_t i = 0; i < channels.size(); ++i) {
        auto parent = logChannelParent(channels[i]);
        if (!parent) {
            continue;
        }
        ASSERT_GT(i, 0u);
        auto previous = channels[i - 1];
        EXPECT_TRUE(previous == *parent || logChannelParent(previous) == parent) << logChannelName(channels[i]);
    }
}

TEST(LogNames, should_name_a_child_channel_after_its_parent) {
    for (auto channel : logChannels()) {
        auto parent = logChannelParent(channel);
        if (!parent) {
            continue;
        }
        auto name = std::string(logChannelName(channel));
        auto prefix = std::string(logChannelName(*parent)) + ".";
        EXPECT_EQ(0u, name.rfind(prefix, 0)) << name;
        EXPECT_EQ(std::string::npos, name.find('.', prefix.size())) << name;
    }
}

TEST(LogNames, should_nest_channels_one_level_deep) {
    for (auto channel : logChannels()) {
        if (auto parent = logChannelParent(channel)) {
            EXPECT_EQ(std::nullopt, logChannelParent(*parent)) << logChannelName(channel);
        }
    }
}
