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

#include "reone/system/crashreport.h"
#include "reone/system/logger.h"

using namespace reone;

// Whether a logger started from the spec would write a message of this
// channel and severity.
static bool writes(const LogSpec &spec, LogChannel channel, LogSeverity severity) {
    Logger logger;
    logger.init(spec, std::make_unique<std::ostringstream>());
    return logger.isEnabled(channel, severity);
}

TEST(Logger, should_write_a_channel_without_its_own_severity_from_the_default) {
    auto channels = std::map<LogChannel, LogSeverity> {{LogChannel::Global, LogSeverity::Debug}};

    EXPECT_TRUE(writes(LogSpec {LogSeverity::Warn, channels}, LogChannel::Graphics, LogSeverity::Warn));
    EXPECT_FALSE(writes(LogSpec {LogSeverity::Warn, channels}, LogChannel::Graphics, LogSeverity::Info));
    EXPECT_TRUE(writes(LogSpec {LogSeverity::Warn, channels}, LogChannel::Global, LogSeverity::Debug));
}

TEST(Logger, should_write_trace_only_when_its_channel_allows_it) {
    auto debugOnly = std::map<LogChannel, LogSeverity> {{LogChannel::Script, LogSeverity::Debug}};
    auto withTrace = std::map<LogChannel, LogSeverity> {{LogChannel::Script, LogSeverity::Trace}};

    EXPECT_FALSE(writes(LogSpec {LogSeverity::Debug, debugOnly}, LogChannel::Script, LogSeverity::Trace));
    EXPECT_TRUE(writes(LogSpec {LogSeverity::Debug, withTrace}, LogChannel::Script, LogSeverity::Trace));
}

TEST(Logger, should_write_a_channel_set_below_the_default_from_its_own_severity) {
    auto channels = std::map<LogChannel, LogSeverity> {{LogChannel::Script, LogSeverity::Trace}};

    EXPECT_TRUE(writes(LogSpec {LogSeverity::Error, channels}, LogChannel::Script, LogSeverity::Trace));
    EXPECT_TRUE(writes(LogSpec {LogSeverity::Error, channels}, LogChannel::Script, LogSeverity::Warn));
    EXPECT_FALSE(writes(LogSpec {LogSeverity::Error, channels}, LogChannel::Graphics, LogSeverity::Warn));
}

TEST(Logger, should_drop_info_on_a_channel_set_above_the_default) {
    auto channels = std::map<LogChannel, LogSeverity> {{LogChannel::Resources, LogSeverity::Warn}};

    EXPECT_FALSE(writes(LogSpec {LogSeverity::Debug, channels}, LogChannel::Resources, LogSeverity::Info));
    EXPECT_TRUE(writes(LogSpec {LogSeverity::Debug, channels}, LogChannel::Resources, LogSeverity::Warn));
}

TEST(Logger, should_drop_warnings_on_a_channel_set_above_the_default) {
    auto channels = std::map<LogChannel, LogSeverity> {{LogChannel::Resources, LogSeverity::Error}};

    EXPECT_FALSE(writes(LogSpec {LogSeverity::Debug, channels}, LogChannel::Resources, LogSeverity::Warn));
    EXPECT_TRUE(writes(LogSpec {LogSeverity::Debug, channels}, LogChannel::Resources, LogSeverity::Error));
}

TEST(Logger, should_drop_errors_on_a_channel_set_to_off) {
    auto channels = std::map<LogChannel, LogSeverity> {{LogChannel::Resources, LogSeverity::Off}};

    EXPECT_FALSE(writes(LogSpec {LogSeverity::Debug, channels}, LogChannel::Resources, LogSeverity::Error));
}

TEST(Logger, should_drop_anything_below_the_default) {
    auto channels = std::map<LogChannel, LogSeverity> {};

    EXPECT_FALSE(writes(LogSpec {LogSeverity::Error, channels}, LogChannel::Graphics, LogSeverity::Warn));
    EXPECT_TRUE(writes(LogSpec {LogSeverity::Error, channels}, LogChannel::Graphics, LogSeverity::Error));
}

static bool contains(const std::stringbuf &output, const std::string &text) {
    return output.str().find(text) != std::string::npos;
}

TEST(Logger, should_hold_a_line_until_flushed) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    logger.append("held line", LogChannel::Global, LogSeverity::Debug);
    EXPECT_FALSE(contains(output, "held line"));

    logger.flush();
    EXPECT_TRUE(contains(output, "held line"));
}

TEST(Logger, should_write_lines_once_its_buffer_fills) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    // Longer than the logger's buffer on its own.
    logger.append(std::string(600, 'x'), LogChannel::Global, LogSeverity::Debug);

    EXPECT_TRUE(contains(output, std::string(600, 'x')));
}

TEST(Logger, should_write_held_lines_when_destroyed) {
    std::stringbuf output;
    {
        Logger logger;
        logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));
        logger.append("held line", LogChannel::Global, LogSeverity::Debug);
    }

    EXPECT_TRUE(contains(output, "held line"));
}

TEST(Logger, should_keep_two_loggers_lines_apart_on_one_thread) {
    std::stringbuf firstOutput;
    std::stringbuf secondOutput;
    Logger first;
    Logger second;
    first.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&firstOutput));
    second.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&secondOutput));

    first.append("from first", LogChannel::Global, LogSeverity::Debug);
    second.append("from second", LogChannel::Global, LogSeverity::Debug);
    first.flush();
    second.flush();

    EXPECT_TRUE(contains(firstOutput, "from first"));
    EXPECT_FALSE(contains(firstOutput, "from second"));
    EXPECT_TRUE(contains(secondOutput, "from second"));
    EXPECT_FALSE(contains(secondOutput, "from first"));
}

TEST(Logger, should_write_a_warning_and_the_lines_before_it_at_once) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    logger.append("earlier line", LogChannel::Global, LogSeverity::Debug);
    logger.append("the warning", LogChannel::Global, LogSeverity::Warn);

    EXPECT_TRUE(contains(output, "earlier line"));
    EXPECT_TRUE(contains(output, "the warning"));
}

TEST(Logger, should_write_an_info_line_at_once) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    logger.append("the info line", LogChannel::Global, LogSeverity::Info);

    EXPECT_TRUE(contains(output, "the info line"));
}

TEST(Logger, should_write_an_error_at_once) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    logger.append("the error", LogChannel::Global, LogSeverity::Error);

    EXPECT_TRUE(contains(output, "the error"));
}

TEST(Logger, should_put_a_backtrace_after_an_error) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    logger.append("the error", LogChannel::Global, LogSeverity::Error);

    EXPECT_TRUE(contains(output, "the error\nBacktrace:\n"));
#ifndef _MSC_VER
    // MSVC's Release builds have no PDB to name frames from.
    EXPECT_TRUE(contains(output, "should_put_a_backtrace_after_an_error"));
#endif
}

TEST(Logger, should_put_no_backtrace_after_a_warning_by_default) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    logger.append("the warning", LogChannel::Global, LogSeverity::Warn);

    EXPECT_TRUE(contains(output, "the warning"));
    EXPECT_FALSE(contains(output, "Backtrace:"));
}

TEST(Logger, should_put_a_backtrace_after_each_line_from_the_level_it_is_given) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));
    logger.setBacktraceSeverity(LogSeverity::Warn);

    logger.append("the info", LogChannel::Global, LogSeverity::Info);
    logger.append("the warning", LogChannel::Global, LogSeverity::Warn);

    EXPECT_TRUE(contains(output, "the info\n"));
    EXPECT_FALSE(contains(output, "the info\nBacktrace:"));
    EXPECT_TRUE(contains(output, "the warning\nBacktrace:\n"));
}

TEST(Logger, should_put_no_backtrace_after_an_error_when_backtraces_are_off) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));
    logger.setBacktraceSeverity(LogSeverity::Off);

    logger.append("the error", LogChannel::Global, LogSeverity::Error);

    EXPECT_TRUE(contains(output, "the error"));
    EXPECT_FALSE(contains(output, "Backtrace:"));
}

TEST(Logger, should_put_where_a_caught_exception_was_thrown_after_an_error) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));
    bool recorded = false;

    try {
        throw std::runtime_error("thrown for the test");
    } catch (const std::exception &) {
        recorded = !thrownFromBacktrace().empty();
        logger.append("the error", LogChannel::Global, LogSeverity::Error);
    }

    // A build that can't record where exceptions are thrown gives the stack
    // the line was logged from.
    EXPECT_TRUE(contains(output, recorded ? "the error\nThrown from:\n" : "the error\nBacktrace:\n"));
}

// Counts how often it's formatted, to tell whether a message was built.
struct CountedArgument {
    mutable int formatted {0};
};

static std::ostream &operator<<(std::ostream &out, const CountedArgument &argument) {
    ++argument.formatted;
    return out << "counted";
}

// Every line the listener below was given since the list was last cleared.
static std::vector<std::tuple<LogChannel, LogSeverity, std::string>> g_heard;

static void hear(LogChannel channel, LogSeverity severity, const std::string &message) {
    g_heard.emplace_back(channel, severity, message);
}

TEST(Logger, should_pass_a_written_line_to_its_listener_without_time_or_backtrace) {
    g_heard.clear();
    Logger logger;
    logger.init(LogSpec {}, std::make_unique<std::ostringstream>());
    logger.setListener(hear);

    logger.append("broken", LogChannel::Graphics, LogSeverity::Error);

    ASSERT_EQ(1u, g_heard.size());
    EXPECT_EQ(std::make_tuple(LogChannel::Graphics, LogSeverity::Error, std::string("broken")), g_heard.front());
}

TEST(Logger, should_not_pass_a_dropped_line_to_its_listener) {
    g_heard.clear();
    Logger logger;
    logger.init(LogSpec {LogSeverity::Warn, {}}, std::make_unique<std::ostringstream>());
    logger.setListener(hear);

    logger.append("quiet", LogChannel::Global, LogSeverity::Info);

    EXPECT_TRUE(g_heard.empty());
}

TEST(Logger, should_format_a_line_that_is_written) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    logger.appendFormatted(LogChannel::Global, LogSeverity::Debug, "%s has %d", "area", 3);
    logger.flush();

    EXPECT_TRUE(contains(output, "area has 3"));
}

TEST(Logger, should_not_format_a_line_that_is_off) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Info, {{LogChannel::Graphics, LogSeverity::Warn}}},
                std::make_unique<std::ostream>(&output));
    CountedArgument argument;

    logger.appendFormatted(LogChannel::Global, LogSeverity::Debug, "%s", argument);
    logger.appendFormatted(LogChannel::Graphics, LogSeverity::Info, "%s", argument);
    EXPECT_EQ(0, argument.formatted);

    logger.appendFormatted(LogChannel::Global, LogSeverity::Info, "%s", argument);
    EXPECT_EQ(1, argument.formatted);
}

TEST(Logger, should_write_lines_from_the_severity_set_for_a_channel) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Trace}}},
                std::make_unique<std::ostream>(&output));

    logger.append("script trace", LogChannel::Script, LogSeverity::Trace);
    logger.append("global debug", LogChannel::Global, LogSeverity::Debug);
    logger.flush();

    EXPECT_TRUE(contains(output, "script trace"));
    EXPECT_FALSE(contains(output, "global debug"));
}

TEST(Logger, should_write_each_channel_from_the_specs_default_or_its_own_severity) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug, {{LogChannel::Script, LogSeverity::Warn}}},
                std::make_unique<std::ostream>(&output));

    logger.append("graphics debug", LogChannel::Graphics, LogSeverity::Debug);
    logger.append("script info", LogChannel::Script, LogSeverity::Info);
    logger.flush();

    EXPECT_TRUE(contains(output, "graphics debug"));
    EXPECT_FALSE(contains(output, "script info"));
}

TEST(Logger, should_write_a_child_channels_lines_from_its_parents_level) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}}},
                std::make_unique<std::ostream>(&output));

    logger.append("action debug", LogChannel::ScriptActions, LogSeverity::Debug);
    logger.flush();

    EXPECT_TRUE(contains(output, "action debug"));
}

TEST(Logger, should_write_a_child_channels_lines_from_its_own_level) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}, {LogChannel::ScriptActions, LogSeverity::Info}}},
                std::make_unique<std::ostream>(&output));

    logger.append("run debug", LogChannel::Script, LogSeverity::Debug);
    logger.append("action debug", LogChannel::ScriptActions, LogSeverity::Debug);
    logger.flush();

    EXPECT_TRUE(contains(output, "run debug"));
    EXPECT_FALSE(contains(output, "action debug"));
}

TEST(Logger, should_leave_a_parent_channel_alone_when_only_its_child_has_a_level) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Info, {{LogChannel::ScriptActions, LogSeverity::Debug}}},
                std::make_unique<std::ostream>(&output));

    logger.append("run debug", LogChannel::Script, LogSeverity::Debug);
    logger.append("action debug", LogChannel::ScriptActions, LogSeverity::Debug);
    logger.flush();

    EXPECT_FALSE(contains(output, "run debug"));
    EXPECT_TRUE(contains(output, "action debug"));
}

TEST(Logger, should_write_from_the_levels_a_later_spec_sets) {
    Logger logger;
    logger.init(LogSpec {LogSeverity::Info}, std::make_unique<std::ostringstream>());

    logger.setSpec(LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}}});
    EXPECT_TRUE(logger.isEnabled(LogChannel::Script, LogSeverity::Debug));

    logger.setSpec(LogSpec {LogSeverity::Warn});
    EXPECT_FALSE(logger.isEnabled(LogChannel::Script, LogSeverity::Debug));
    EXPECT_FALSE(logger.isEnabled(LogChannel::Global, LogSeverity::Info));
}

TEST(Logger, should_keep_a_child_channel_following_its_parent_after_a_later_spec) {
    Logger logger;
    logger.init(LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}}},
                std::make_unique<std::ostringstream>());

    logger.setSpec(LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Warn}}});

    EXPECT_FALSE(logger.isEnabled(LogChannel::ScriptActions, LogSeverity::Info));
    EXPECT_TRUE(logger.isEnabled(LogChannel::ScriptActions, LogSeverity::Warn));
}

TEST(Logger, should_give_back_the_spec_it_was_last_set_from) {
    auto first = LogSpec {LogSeverity::Debug, {{LogChannel::Graphics, LogSeverity::Error}}};
    auto second = LogSpec {LogSeverity::Warn, {{LogChannel::ScriptActions, LogSeverity::Trace}}};
    Logger logger;
    logger.init(first, std::make_unique<std::ostringstream>());

    logger.setSpec(second);

    EXPECT_EQ(second.defaultSeverity, logger.spec().defaultSeverity);
    EXPECT_EQ(second.channelSeverities, logger.spec().channelSeverities);
}

TEST(Logger, should_take_a_new_spec_while_another_thread_logs) {
    auto quiet = LogSpec {LogSeverity::Info};
    auto loud = LogSpec {LogSeverity::Info, {{LogChannel::Script, LogSeverity::Debug}}};
    std::stringbuf output;
    Logger logger;
    logger.init(quiet, std::make_unique<std::ostream>(&output));

    // Arbitrary counts, enough that the two threads usually overlap.
    std::thread writer([&logger] {
        for (int i = 0; i < 2000; ++i) {
            logger.append("while changing", LogChannel::Script, LogSeverity::Debug);
        }
    });
    for (int i = 0; i < 200; ++i) {
        logger.setSpec(i % 2 == 0 ? loud : quiet);
    }
    writer.join();
    logger.setSpec(loud);
    logger.append("after changing", LogChannel::Script, LogSeverity::Debug);
    logger.flush();

    EXPECT_TRUE(contains(output, "after changing"));
}

static void appendFromAnotherThread(Logger &logger, const std::string &message) {
    std::thread([&logger, &message] { logger.append(message, LogChannel::Global, LogSeverity::Debug); }).join();
}

TEST(Logger, should_write_lines_from_two_threads_in_the_order_they_were_logged) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    appendFromAnotherThread(logger, "first, from a worker");
    logger.append("second, from the main thread", LogChannel::Global, LogSeverity::Debug);
    appendFromAnotherThread(logger, "third, from a worker");
    logger.append("fourth, from the main thread", LogChannel::Global, LogSeverity::Debug);
    logger.flush();

    auto text = output.str();
    auto first = text.find("first, from a worker");
    auto second = text.find("second, from the main thread");
    auto third = text.find("third, from a worker");
    auto fourth = text.find("fourth, from the main thread");
    ASSERT_NE(std::string::npos, first);
    ASSERT_NE(std::string::npos, second);
    ASSERT_NE(std::string::npos, third);
    ASSERT_NE(std::string::npos, fourth);
    EXPECT_LT(first, second);
    EXPECT_LT(second, third);
    EXPECT_LT(third, fourth);
}

TEST(Logger, should_write_another_threads_earlier_lines_with_a_warning) {
    std::stringbuf output;
    Logger logger;
    logger.init(LogSpec {LogSeverity::Debug}, std::make_unique<std::ostream>(&output));

    appendFromAnotherThread(logger, "from a worker");
    logger.append("the warning", LogChannel::Global, LogSeverity::Warn);

    auto text = output.str();
    auto worker = text.find("from a worker");
    auto warning = text.find("the warning");
    ASSERT_NE(std::string::npos, worker);
    ASSERT_NE(std::string::npos, warning);
    EXPECT_LT(worker, warning);
}
