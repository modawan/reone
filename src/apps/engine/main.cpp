/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#ifdef _WIN32
#include <windows.h>
#undef max
#undef min
#endif

#include "reone/system/appdirs.h"
#include "reone/system/buildinfo.h"
#include "reone/system/crashreport.h"
#include "reone/system/logger.h"
#include "reone/system/lognames.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/threadutil.h"

#include "engine.h"
#include "optionsparser.h"

using namespace reone;
using namespace reone::graphics;

static constexpr char kLogFilename[] = "engine.log";
static constexpr char kEngineStartupMessage[] = "reone smoke signal: engine startup";

#ifdef TRACY_ENABLE

static tracy::MessageSeverity tracySeverity(LogSeverity severity) {
    switch (severity) {
    case LogSeverity::Trace:
        return tracy::MessageSeverity::Trace;
    case LogSeverity::Debug:
        return tracy::MessageSeverity::Debug;
    case LogSeverity::Warn:
        return tracy::MessageSeverity::Warning;
    case LogSeverity::Error:
        return tracy::MessageSeverity::Error;
    case LogSeverity::Info:
    case LogSeverity::Off: // no line is logged at this level
        break;
    }
    return tracy::MessageSeverity::Info;
}

// Puts a log line on Tracy's timeline.
static void sendLineToTracy(LogChannel channel, LogSeverity severity, const std::string &message) {
    if (!TracyIsConnected) {
        return;
    }
    const std::string line = "[" + std::string(logChannelName(channel)) + "] " + message;
    // Tracy takes messages shorter than the most 16 bits can count.
    const size_t length = std::min<size_t>(line.size(), std::numeric_limits<uint16_t>::max() - 1);
    constexpr uint32_t kNoColour = 0;
    constexpr int kNoCallStack = 0;
    TracyLogString(tracySeverity(severity), kNoColour, kNoCallStack, length, line.data());
}

#endif

int main(int argc, char **argv) {
#ifdef _WIN32
    SetProcessDPIAware();
#endif
    markMainThread();

    std::unique_ptr<Options> options;
    OptionsParser optionsParser {argc, argv};
    try {
        options = optionsParser.parse();
    } catch (const std::exception &ex) {
        std::cerr << "Error parsing options: " << ex.what() << std::endl;
        return 1;
    }
    if (options->showVersion) {
        std::cout << "reone " << versionString() << std::endl;
        return 0;
    }
    try {
        Logger::instance.init(options->logging.spec, (stateDirectory() / kLogFilename).string());
        Logger::instance.setBacktraceSeverity(options->logging.backtraceSeverity);
#ifdef TRACY_ENABLE
        Logger::instance.setListener(sendLineToTracy);
#endif
        installCrashReport(Logger::instance);
        info(kEngineStartupMessage);
        info(LogChannel::Global, "reone %1%", versionString());
        // A spec quieter than warn on the global channel would hide these, so
        // they go to the error stream as well.
        for (const auto &line : options->logging.warnings) {
            std::cerr << line << std::endl;
            warn(line);
        }
        Logger::instance.flush();
    } catch (const std::exception &ex) {
        std::cerr << "Error initializing logging: " << ex.what() << std::endl;
        return 2;
    }
    Engine engine {*options};
    try {
        engine.init();
        int exitCode = engine.run();
        return exitCode;
    } catch (const std::exception &ex) {
        auto message = str(boost::format("Engine failure: %1%") % ex.what());
        try {
            error(message);
        } catch (...) {
            std::cerr << message << std::endl;
        }
        return 3;
    }
}
