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
#include "reone/system/logspec.h"

using namespace reone;

using Severities = std::map<LogChannel, LogSeverity>;

TEST(LogSpec, should_read_a_bare_level_as_the_default) {
    auto parsed = parseLogSpec("debug");

    EXPECT_EQ(LogSeverity::Debug, parsed.spec.defaultSeverity);
    EXPECT_TRUE(parsed.spec.channelSeverities.empty());
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_give_a_channel_its_own_level) {
    auto parsed = parseLogSpec("warn,script=trace");

    EXPECT_EQ(LogSeverity::Warn, parsed.spec.defaultSeverity);
    EXPECT_EQ((Severities {{LogChannel::Script, LogSeverity::Trace}}), parsed.spec.channelSeverities);
}

TEST(LogSpec, should_keep_info_as_the_default_without_a_bare_level) {
    auto parsed = parseLogSpec("script=debug");

    EXPECT_EQ(LogSeverity::Info, parsed.spec.defaultSeverity);
}

TEST(LogSpec, should_read_an_empty_spec_as_info_everywhere) {
    auto parsed = parseLogSpec("");

    EXPECT_EQ(LogSeverity::Info, parsed.spec.defaultSeverity);
    EXPECT_TRUE(parsed.spec.channelSeverities.empty());
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_ignore_spaces_and_empty_entries) {
    auto parsed = parseLogSpec(" error , ,script = debug,, resources= trace ");

    EXPECT_EQ(LogSeverity::Error, parsed.spec.defaultSeverity);
    EXPECT_EQ((Severities {{LogChannel::Resources, LogSeverity::Trace}, {LogChannel::Script, LogSeverity::Debug}}),
              parsed.spec.channelSeverities);
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_read_names_whatever_their_case) {
    auto parsed = parseLogSpec("DEBUG,Script=Trace");

    EXPECT_EQ(LogSeverity::Debug, parsed.spec.defaultSeverity);
    EXPECT_EQ((Severities {{LogChannel::Script, LogSeverity::Trace}}), parsed.spec.channelSeverities);
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_ignore_tabs_and_a_windows_line_ending) {
    auto parsed = parseLogSpec("\tdebug\t,\tscript\t=\ttrace\r");

    EXPECT_EQ(LogSeverity::Debug, parsed.spec.defaultSeverity);
    EXPECT_EQ((Severities {{LogChannel::Script, LogSeverity::Trace}}), parsed.spec.channelSeverities);
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_log_a_bare_channel_from_trace) {
    auto parsed = parseLogSpec("script,resources=");

    EXPECT_EQ((Severities {{LogChannel::Resources, LogSeverity::Trace}, {LogChannel::Script, LogSeverity::Trace}}),
              parsed.spec.channelSeverities);
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_read_an_entry_with_no_channel_as_the_default) {
    auto parsed = parseLogSpec("=warn");

    EXPECT_EQ(LogSeverity::Warn, parsed.spec.defaultSeverity);
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_let_a_later_entry_win) {
    auto parsed = parseLogSpec("info,script=trace,warn,script=error");

    EXPECT_EQ(LogSeverity::Warn, parsed.spec.defaultSeverity);
    EXPECT_EQ((Severities {{LogChannel::Script, LogSeverity::Error}}), parsed.spec.channelSeverities);
}

TEST(LogSpec, should_read_off) {
    auto parsed = parseLogSpec("off,script=off");

    EXPECT_EQ(LogSeverity::Off, parsed.spec.defaultSeverity);
    EXPECT_EQ((Severities {{LogChannel::Script, LogSeverity::Off}}), parsed.spec.channelSeverities);
}

TEST(LogSpec, should_skip_a_number_and_name_the_levels) {
    auto parsed = parseLogSpec("0,script=debug");

    EXPECT_EQ(LogSeverity::Info, parsed.spec.defaultSeverity);
    EXPECT_EQ((Severities {{LogChannel::Script, LogSeverity::Debug}}), parsed.spec.channelSeverities);
    ASSERT_EQ(1ll, parsed.warnings.size());
    EXPECT_EQ("'0' is not a log level or channel; levels are trace, debug, info, warn, error, off", parsed.warnings[0]);
}

TEST(LogSpec, should_skip_an_unknown_level) {
    auto parsed = parseLogSpec("script=loud");

    EXPECT_TRUE(parsed.spec.channelSeverities.empty());
    ASSERT_EQ(1ll, parsed.warnings.size());
    EXPECT_EQ("'loud' in 'script=loud' is not a log level; levels are trace, debug, info, warn, error, off", parsed.warnings[0]);
}

TEST(LogSpec, should_skip_an_unknown_channel) {
    auto parsed = parseLogSpec("scripts=trace");

    EXPECT_TRUE(parsed.spec.channelSeverities.empty());
    ASSERT_EQ(1ll, parsed.warnings.size());
    EXPECT_EQ("'scripts' in 'scripts=trace' is not a log channel", parsed.warnings[0]);
}

TEST(LogSpec, should_skip_an_entry_with_two_equals_signs) {
    auto parsed = parseLogSpec("script=trace=debug");

    EXPECT_TRUE(parsed.spec.channelSeverities.empty());
    ASSERT_EQ(1ll, parsed.warnings.size());
    EXPECT_EQ("'script=trace=debug' has more than one '='", parsed.warnings[0]);
}

TEST(LogSpec, should_skip_an_equals_sign_on_its_own) {
    auto parsed = parseLogSpec("warn, = ");

    EXPECT_EQ(LogSeverity::Warn, parsed.spec.defaultSeverity);
    EXPECT_TRUE(parsed.spec.channelSeverities.empty());
    ASSERT_EQ(1ll, parsed.warnings.size());
    EXPECT_EQ("'=' names no log level or channel", parsed.warnings[0]);
}

TEST(LogSpec, should_skip_a_level_used_as_a_channel_and_a_channel_used_as_a_level) {
    auto parsed = parseLogSpec("debug=trace,script=global");

    EXPECT_TRUE(parsed.spec.channelSeverities.empty());
    ASSERT_EQ(2ll, parsed.warnings.size());
    EXPECT_EQ("'debug' in 'debug=trace' is not a log channel", parsed.warnings[0]);
    EXPECT_EQ("'global' in 'script=global' is not a log level; levels are trace, debug, info, warn, error, off", parsed.warnings[1]);
}

TEST(LogSpec, should_format_the_default_alone) {
    EXPECT_EQ("info", formatLogSpec(LogSpec {}));
}

TEST(LogSpec, should_format_the_default_and_each_channels_level) {
    auto spec = LogSpec {LogSeverity::Warn, {{LogChannel::Script, LogSeverity::Trace}, {LogChannel::Resources, LogSeverity::Off}}};

    EXPECT_EQ("warn,resources=off,script=trace", formatLogSpec(spec));
}

TEST(LogSpec, should_format_channels_in_the_order_they_are_listed) {
    auto spec = LogSpec {LogSeverity::Info};
    std::string expected = "info";
    for (auto channel : logChannels()) {
        spec.channelSeverities.emplace(channel, LogSeverity::Debug);
        expected += std::string(",") + logChannelName(channel) + "=debug";
    }

    EXPECT_EQ(expected, formatLogSpec(spec));
}

TEST(LogSpec, should_read_back_what_it_formats) {
    auto spec = LogSpec {LogSeverity::Debug, {{LogChannel::Graphics, LogSeverity::Error}, {LogChannel::Script, LogSeverity::Trace}}};

    auto parsed = parseLogSpec(formatLogSpec(spec));

    EXPECT_EQ(spec.defaultSeverity, parsed.spec.defaultSeverity);
    EXPECT_EQ(spec.channelSeverities, parsed.spec.channelSeverities);
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_read_a_child_channel) {
    auto parsed = parseLogSpec("script.actions=info");

    EXPECT_EQ((Severities {{LogChannel::ScriptActions, LogSeverity::Info}}), parsed.spec.channelSeverities);
    EXPECT_TRUE(parsed.warnings.empty());
}

TEST(LogSpec, should_give_a_child_its_parents_level) {
    auto spec = LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}}};

    EXPECT_EQ(LogSeverity::Debug, spec.severityOf(LogChannel::ScriptActions));
}

TEST(LogSpec, should_give_a_child_its_own_level_over_its_parents) {
    auto spec = LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}, {LogChannel::ScriptActions, LogSeverity::Warn}}};

    EXPECT_EQ(LogSeverity::Warn, spec.severityOf(LogChannel::ScriptActions));
    EXPECT_EQ(LogSeverity::Debug, spec.severityOf(LogChannel::Script));
}

TEST(LogSpec, should_give_a_channel_without_a_level_the_default) {
    auto spec = LogSpec {LogSeverity::Error};

    EXPECT_EQ(LogSeverity::Error, spec.severityOf(LogChannel::Global));
    EXPECT_EQ(LogSeverity::Error, spec.severityOf(LogChannel::ScriptActions));
}

TEST(LogSpec, should_carry_a_bare_channel_to_its_children) {
    auto parsed = parseLogSpec("warn,script");

    EXPECT_EQ(LogSeverity::Trace, parsed.spec.severityOf(LogChannel::ScriptActions));
}

TEST(LogSpec, should_leave_a_parent_alone_when_only_its_child_has_a_level) {
    auto spec = LogSpec {LogSeverity::Info, {{LogChannel::ScriptActions, LogSeverity::Debug}}};

    EXPECT_EQ(LogSeverity::Info, spec.severityOf(LogChannel::Script));
    EXPECT_EQ(LogSeverity::Debug, spec.severityOf(LogChannel::ScriptActions));
}

TEST(LogSpec, should_write_and_read_back_a_child_channel) {
    auto spec = LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}, {LogChannel::ScriptActions, LogSeverity::Info}}};

    auto text = formatLogSpec(spec);
    auto parsed = parseLogSpec(text);

    EXPECT_EQ("info,script=debug,script.actions=info", text);
    EXPECT_EQ(spec.channelSeverities, parsed.spec.channelSeverities);
    EXPECT_TRUE(parsed.warnings.empty());
}
