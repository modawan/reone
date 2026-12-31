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

#pragma once

namespace reone {

/**
 * Where the applications find the files that ship with them and the files
 * they keep per user.
 *
 * Files that ship with reone (shaderpack.erf, cmudict.dict) used to be read
 * from the current directory only, so the applications worked only when
 * started from the build or release directory. They are now looked up next
 * to the executable first, then in the installed data directory, then in the
 * current directory as before.
 *
 * A local reone.cfg keeps all per-user files in the current directory, as
 * do Windows and macOS. Otherwise Unix uses separate XDG directories for
 * configuration, state and user data, falling back to cwd without a home.
 */

/** The configuration file every application shares. */
constexpr char kConfigFilename[] = "reone.cfg";

/** Directory of the running executable, or an empty path when unknown. */
std::filesystem::path executableDirectory();

/**
 * Directories searched, in order, for files that ship with reone: exeDir,
 * then exeDir joined with relativeDataDir when that is not empty, then cwd.
 * An empty exeDir is skipped.
 */
std::vector<std::filesystem::path> dataDirectories(const std::filesystem::path &exeDir,
                                                   const std::filesystem::path &relativeDataDir,
                                                   const std::filesystem::path &cwd);

/** dataDirectories for this process. */
std::vector<std::filesystem::path> dataDirectories();

/** The first of dirs holding filename (ignoring case), if any. Directories that do not exist are skipped. */
std::optional<std::filesystem::path> findDataFile(std::string_view filename,
                                                  const std::vector<std::filesystem::path> &dirs);

/** findDataFile in dataDirectories(). */
std::optional<std::filesystem::path> findDataFile(std::string_view filename);

/**
 * findDataFile in dataDirectories(), throwing FileNotFoundException naming
 * every directory searched when the file is in none of them.
 */
std::filesystem::path getDataFile(std::string_view filename);

/** getDataFile in dirs. */
std::filesystem::path getDataFile(std::string_view filename, const std::vector<std::filesystem::path> &dirs);

/** Shared configuration: $XDG_CONFIG_HOME/reone/reone.cfg (~/.config by default). */
std::filesystem::path configFilePath();

/** Directory for engine.log and imgui.ini: $XDG_STATE_HOME/reone (~/.local/state by default). */
std::filesystem::path stateDirectory();

/** Existing local file, otherwise $XDG_DATA_HOME/reone/filename (~/.local/share by default). */
std::filesystem::path userDataFilePath(std::string_view filename);

/** Resolve the same paths with explicit inputs, without creating directories. */
std::filesystem::path configFilePath(const std::filesystem::path &cwd, const char *xdgConfigHome, const char *home);
std::filesystem::path stateDirectory(const std::filesystem::path &cwd, const char *xdgStateHome, const char *home);
std::filesystem::path userDataFilePath(std::string_view filename, const std::filesystem::path &cwd, const char *xdgDataHome, const char *home);

} // namespace reone
