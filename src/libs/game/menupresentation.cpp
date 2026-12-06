/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "reone/game/menupresentation.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "reone/system/logger.h"
#include "reone/system/logutil.h"

namespace reone {

namespace game {

namespace {

// Configuration sections. Keys before the first section header belong to the
// top level, named here by an empty section.
const std::string kTopLevel;
const std::string kGameOptionsSection {"Game Options"};
const std::string kAutoPauseSection {"Autopause Options"};
const std::string kKeybindsSectionTemplate {"Keybinds %d"};
const std::string kMoviesShownSection {"Movies Shown"};

// Top-level keys of the sound and graphics options, as the engine reads them
// at start.
const std::string kMusicVolumeKey {"musicvol"};
const std::string kVoiceVolumeKey {"voicevol"};
const std::string kSoundVolumeKey {"soundvol"};
const std::string kMovieVolumeKey {"movievol"};
const std::string kShadowsKey {"shadows"};
const std::string kSoftShadowsKey {"softshadows"};
const std::string kGrassKey {"grass"};
const std::string kFXAAKey {"fxaa"};
const std::string kVSyncKey {"vsync"};
const std::string kWidthKey {"width"};
const std::string kHeightKey {"height"};
const std::string kRefreshRateKey {"refresh"};
const std::string kTextureQualityKey {"texquality"};
const std::string kAnisotropicFilteringKey {"anisofilter"};
const std::string kGUIScaleKey {"guiscale"};
const std::string kEnvironmentalEffectsKey {"enveffects"};
const std::string kBrightnessKey {"brightness"};
const std::string kForceSpeedKey {"forcespeed"};

// Top-level keys of the main menu's presentation.
const std::string kMenuSelectorKey {"k2-menu-selector"};
const std::string kMenuGenderKey {"k2-menu-gender"};
const std::string kMenuAppearanceKey {"k2-menu-appearance"};
const std::string kMenuBodyKey {"k2-menu-body"};
const std::string kMenuTextureKey {"k2-menu-texture"};

// The Game Options keys of the feedback options.
const std::array<std::pair<std::string_view, bool FeedbackOptions::*>, 9> kFeedbackKeys {{
    {"Hide Unequippable", &FeedbackOptions::hideUnequippable},
    {"Tutorial Popups", &FeedbackOptions::tutorialPopups},
    {"Subtitles", &FeedbackOptions::subtitles},
    {"Mini Map", &FeedbackOptions::miniMap},
    {"Floating Numbers", &FeedbackOptions::floatingNumbers},
    {"Status Summary", &FeedbackOptions::statusSummary},
    {"Use Small Fonts", &FeedbackOptions::smallFonts},
    {"Hide InGame GUI", &FeedbackOptions::hideInGameGui},
    {"Enable Tooltips", &FeedbackOptions::tooltips},
}};

// The Game Options keys of the difficulty level, the unlocked planet songs
// and the mouse options.
const std::string kDifficultyLevelKey {"Difficulty Level"};
const std::string kActiveKeybindsKey {"Active Keybinds"};
const std::string kUnlockedPlanetSongsKey {"UnlockedPlanetSongs"};
const std::string kGameCompletedKey {"GameCompleted"};
const std::string kMouseLookKey {"Mouse Look"};
const std::string kCombatMovementKey {"Combat Movement"};
const std::string kAutoLevelUpNPCsKey {"Auto Level Up NPCs"};
const std::string kAutoSaveKey {"AutoSave"};
const std::string kReverseMinigameYAxisKey {"Reverse Minigame YAxis"};
const std::string kReverseInGameYAxisKey {"Reverse Ingame YAxis"};
const std::string kReverseMouseButtonsKey {"Reverse Mouse Buttons"};
const std::string kMouseSensitivityKey {"Mouse Sensitivity"};

// The Autopause Options keys.
const std::array<std::pair<std::string_view, bool AutoPauseOptions::*>, 6> kAutoPauseKeys {{
    {"End Of Combat Round", &AutoPauseOptions::endOfCombatRound},
    {"Enemy Sighted", &AutoPauseOptions::enemySighted},
    {"Mine Sighted", &AutoPauseOptions::mineSighted},
    {"Party Killed", &AutoPauseOptions::partyKilled},
    {"Action Menu", &AutoPauseOptions::actionMenu},
    {"New Target Selected", &AutoPauseOptions::newTargetSelected},
}};

const std::array<std::pair<std::string_view, Keybind KeybindOptions::*>, 15> kKeybindOptionsKeys {{
    {"moveForward", &KeybindOptions::moveForward},
    {"moveBackward", &KeybindOptions::moveBackward},
    {"moveLeft", &KeybindOptions::moveLeft},
    {"moveRight", &KeybindOptions::moveRight},
    {"flourish", &KeybindOptions::flourish},
    {"walk", &KeybindOptions::walk},
    {"cameraRotateLeft", &KeybindOptions::cameraRotateLeft},
    {"cameraRotateRight", &KeybindOptions::cameraRotateRight},
    {"cycleTargetLeft", &KeybindOptions::cycleTargetLeft},
    {"cycleTargetRight", &KeybindOptions::cycleTargetRight},
    {"toggleStealth", &KeybindOptions::toggleStealth},
    {"clearOneAction", &KeybindOptions::clearOneAction},
    {"cancelCombat", &KeybindOptions::cancelCombat},
    {"defaultAction", &KeybindOptions::defaultAction},
    {"pause", &KeybindOptions::pause},
}};

const std::array<std::pair<std::string_view, Keybind KeybindOptions::*>, 8> kPageKeybindOptionsKeys {{
    {"openEquipment", &KeybindOptions::openEquipment},
    {"openInventory", &KeybindOptions::openInventory},
    {"openCharacter", &KeybindOptions::openCharacter},
    {"openAbilities", &KeybindOptions::openAbilities},
    {"openMessages", &KeybindOptions::openMessages},
    {"openJournal", &KeybindOptions::openJournal},
    {"openMap", &KeybindOptions::openMap},
    {"openOptions", &KeybindOptions::openOptions},
}};

std::string trim(const std::string &s) {
    auto begin = s.find_first_not_of(" \t\r");
    return begin == std::string::npos ? "" : s.substr(begin, s.find_last_not_of(" \t\r") - begin + 1);
}

/** A key and the number to write for it; no number removes the key. */
using ConfigurationValue = std::pair<std::string, std::optional<std::variant<int, float>>>;

/**
 * Whether a problem with the configuration has been warned of since it was
 * last written. A run that cannot read or write it warns once, not at every
 * save. A problem met before the log is open counts for nothing, so it is
 * warned of the next time it is met.
 */
std::atomic<bool> g_configurationProblemWarned {false};

void warnOfConfigurationProblem(const std::string &message) {
    if (Logger::instance.isInited() && !g_configurationProblemWarned.exchange(true)) {
        warn(message);
    }
}

/**
 * The game's configuration file, kept line by line: the game reads and writes
 * its own keys, and every other line, comment and section is written back
 * unchanged.
 */
class ConfigurationFile {
public:
    /**
     * The configuration at path; a host without one (an empty path) or a file
     * not yet written reads as empty. So does a file that cannot be read,
     * which is warned of and never written over: its options stay at their
     * defaults, and those chosen are kept for this run only.
     */
    static ConfigurationFile read(const std::filesystem::path &path) {
        ConfigurationFile result;
        if (path.empty()) {
            return result;
        }
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            std::error_code error;
            if (std::filesystem::exists(path, error) || error) {
                result.markUnreadable(path);
            }
            return result;
        }
        // A read that fails part way, as on a directory, can throw from the
        // stream's buffer.
        std::string content;
        try {
            content.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        } catch (const std::ios_base::failure &) {
            result.markUnreadable(path);
            return result;
        }
        std::istringstream lines(content);
        for (std::string line; std::getline(lines, line);) {
            result._lines.push_back(std::move(line));
        }
        result._endsWithNewline = !content.empty() && content.back() == '\n';
        return result;
    }

    bool exists(const std::string &section) const {
        for (const auto &line : _lines) {
            if (auto header = sectionHeader(line)) {
                if (header == section)
                    return true;
            }
        }
        return false;
    }

    /** The whole number of a key in a section, as last set there; none when the key is absent or holds no number. */
    std::optional<int> number(const std::string &section, const std::string &key) const {
        return lastValue<int>(section, key);
    }

    /** The number of a key in a section, fraction kept, as last set there; none when the key is absent or holds no number. */
    std::optional<float> real(const std::string &section, const std::string &key) const {
        return lastValue<float>(section, key);
    }

    /** The keys a section sets, each once, in the order they first appear. */
    std::vector<std::string> keys(const std::string &section) const {
        std::vector<std::string> result;
        std::string current;
        for (const auto &line : _lines) {
            if (auto header = sectionHeader(line)) {
                current = *header;
                continue;
            }
            auto key = keyOf(line);
            if (current == section && !key.empty() && std::find(result.begin(), result.end(), key) == result.end()) {
                result.push_back(std::move(key));
            }
        }
        return result;
    }

    /** Whether a key in a section is on: any number but zero. None when the key is absent. */
    std::optional<bool> flag(const std::string &section, const std::string &key) const {
        auto value = number(section, key);
        return value ? std::optional<bool>(*value != 0) : std::nullopt;
    }

    /** Whether a switch in a section is on: its number's lowest bit. None when the key is absent. */
    std::optional<bool> bit(const std::string &section, const std::string &key) const {
        auto value = number(section, key);
        return value ? std::optional<bool>((*value & 1) != 0) : std::nullopt;
    }

    std::optional<Keybind> keybind(const std::string &section, const std::string &keyPrefix) const {
        // A bind the section does not name keeps its default.
        auto keyCode = number(section, str(boost::format("%sKeyCode") % keyPrefix));
        if (!keyCode) {
            return std::nullopt;
        }
        auto value = Keybind();
        value.keyCode = static_cast<input::KeyCode>(*keyCode);
        value.keyCodeAlt = static_cast<input::KeyCode>(number(section, str(boost::format("%sKeyCodeAlt") % keyPrefix)).value_or(0));
        return value;
    }

    /**
     * Replace these keys of a section. The section's keys are written together
     * at its start, the top level's at the start of the file; a section the
     * file lacks is added at its end.
     */
    void set(const std::string &section, const std::vector<ConfigurationValue> &values) {
        std::vector<std::string> kept;
        std::string current;
        for (auto &line : _lines) {
            if (auto header = sectionHeader(line)) {
                current = *header;
            } else if (current == section && isOneOf(keyOf(line), values)) {
                continue;
            }
            kept.push_back(std::move(line));
        }
        _lines = std::move(kept);

        std::vector<std::string> written;
        for (const auto &[key, value] : values) {
            if (value) {
                std::ostringstream text;
                std::visit([&text](auto number) { text << number; }, *value);
                written.push_back(key + "=" + text.str());
            }
        }
        auto position = _lines.begin();
        if (!section.empty()) {
            position = std::find_if(_lines.begin(), _lines.end(), [&section](const std::string &line) {
                return sectionHeader(line) == section;
            });
            if (position == _lines.end()) {
                _lines.push_back("[" + section + "]");
                _lines.insert(_lines.end(), written.begin(), written.end());
                _endsWithNewline = true;
                return;
            }
            ++position;
        }
        if (_lines.empty()) {
            _endsWithNewline = true;
        }
        _lines.insert(position, written.begin(), written.end());
    }

    /**
     * Write the configuration through a sibling file, so that a failed write
     * never truncates the live configuration. A host without a configuration
     * (an empty path) keeps its options in memory only, and so does one whose
     * configuration cannot be read or written: that is warned of, and play
     * goes on.
     */
    void write(const std::filesystem::path &path) const {
        if (path.empty() || _unreadable) {
            return;
        }
        std::string content;
        for (size_t i = 0; i < _lines.size(); ++i) {
            content += _lines[i];
            if (i + 1 < _lines.size() || _endsWithNewline) {
                content += '\n';
            }
        }
        auto temporary = path;
        temporary += ".tmp";
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file << content;
        file.close();
        std::error_code error;
        if (file) {
            std::filesystem::rename(temporary, path, error);
        }
        if (!file || error) {
            warnOfConfigurationProblem("Unable to write the configuration to " + path.string() + "; the options are kept for this run only");
            std::filesystem::remove(temporary, error);
            return;
        }
        g_configurationProblemWarned = false;
    }

private:
    std::vector<std::string> _lines;
    bool _endsWithNewline {false};
    /** Whether the file is there but could not be read, so must not be written over. */
    bool _unreadable {false};

    void markUnreadable(const std::filesystem::path &path) {
        _lines.clear();
        _unreadable = true;
        warnOfConfigurationProblem("Unable to read the configuration at " + path.string() + "; it is left unchanged and the options are kept for this run only");
    }

    template <class T>
    std::optional<T> lastValue(const std::string &section, const std::string &key) const {
        std::optional<T> result;
        std::string current;
        for (const auto &line : _lines) {
            if (auto header = sectionHeader(line)) {
                current = *header;
                continue;
            }
            if (current != section || keyOf(line) != key) {
                continue;
            }
            std::istringstream value(line.substr(line.find('=') + 1));
            T number;
            if (value >> number) {
                result = number;
            }
        }
        return result;
    }

    /** The section a header line opens; none for any other line. */
    static std::optional<std::string> sectionHeader(const std::string &line) {
        const auto trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() != '[') {
            return std::nullopt;
        }
        const auto end = trimmed.back() == ']' ? trimmed.size() - 1 : trimmed.size();
        return trimmed.substr(1, end - 1);
    }

    /** The key a line sets; empty for a line that sets none. */
    static std::string keyOf(const std::string &line) {
        const auto separator = line.find('=');
        return separator == std::string::npos ? std::string() : trim(line.substr(0, separator));
    }

    static bool isOneOf(const std::string &key, const std::vector<ConfigurationValue> &values) {
        return !key.empty() && std::any_of(values.begin(), values.end(), [&key](const ConfigurationValue &value) {
            return value.first == key;
        });
    }
};

} // namespace

std::string MenuPresentation::modelResRef(bool tsl) const {
    if (!tsl) return "mainmenu";
    return "mainmenu0" + std::to_string(validateSelector(selector) + 1);
}

MenuPresentation MenuPresentation::load(const std::filesystem::path &path) {
    const auto configuration = ConfigurationFile::read(path);
    MenuPresentation result;
    result.selector = validateSelector(configuration.number(kTopLevel, kMenuSelectorKey).value_or(0));
    const auto gender = configuration.number(kTopLevel, kMenuGenderKey);
    const auto appearance = configuration.number(kTopLevel, kMenuAppearanceKey);
    const auto body = configuration.number(kTopLevel, kMenuBodyKey);
    const auto texture = configuration.number(kTopLevel, kMenuTextureKey);
    if (gender && appearance && body && texture &&
        *gender >= 0 && *gender <= 4 && *appearance >= 0 && *appearance <= 65535 &&
        *body >= 0 && *body < 26 && *texture >= 0 && *texture <= 255) {
        result.leader = CreaturePresentation {*gender, *appearance, *body, *texture};
    }
    return result;
}

void MenuPresentation::save(const std::filesystem::path &path) const {
    auto configuration = ConfigurationFile::read(path);
    auto leaderValue = [this](int CreaturePresentation::*value) {
        return leader ? std::optional<int>((*leader).*value) : std::nullopt;
    };
    configuration.set(kTopLevel, {
                                     {kMenuSelectorKey, validateSelector(selector)},
                                     {kMenuGenderKey, leaderValue(&CreaturePresentation::gender)},
                                     {kMenuAppearanceKey, leaderValue(&CreaturePresentation::appearance)},
                                     {kMenuBodyKey, leaderValue(&CreaturePresentation::bodyVariation)},
                                     {kMenuTextureKey, leaderValue(&CreaturePresentation::textureVariation)},
                                 });
    configuration.write(path);
}

KeybindOptions KeybindOptions::defaults(bool tsl) {
    KeybindOptions result;
    if (tsl) {
        std::swap(result.openMessages, result.openJournal);
    }
    return result;
}

KeybindOptions KeybindOptions::load(const std::filesystem::path &path, const int index, bool tsl) {
    const auto configuration = ConfigurationFile::read(path);
    const std::string kKeybindsSection = str(boost::format(kKeybindsSectionTemplate) % index);
    KeybindOptions result = defaults(tsl);
    auto read = [&](const auto &keys) {
        for (const auto &[key, option] : keys) {
            auto keybind = configuration.keybind(kKeybindsSection, std::string(key));
            if (keybind.has_value())
                result.*option = keybind.value();
        }
    };
    read(kKeybindOptionsKeys);
    read(kPageKeybindOptionsKeys);
    return result;
}

void KeybindOptions::save(const std::filesystem::path &path, const int index, bool tsl) const {
    auto configuration = ConfigurationFile::read(path);
    const std::string kKeybindsSection = str(boost::format(kKeybindsSectionTemplate) % index);
    std::vector<ConfigurationValue> values;
    auto add = [&](std::string_view key, const Keybind &keybind) {
        values.emplace_back(str(boost::format("%sKeyCode") % key), static_cast<int>(keybind.keyCode));
        values.emplace_back(str(boost::format("%sKeyCodeAlt") % key), static_cast<int>(keybind.keyCodeAlt));
    };
    for (const auto &[key, option] : kKeybindOptionsKeys) {
        add(key, this->*option);
    }
    const KeybindOptions kDefaults = defaults(tsl);
    for (const auto &[key, option] : kPageKeybindOptionsKeys) {
        const Keybind &keybind = this->*option;
        const Keybind &standard = kDefaults.*option;
        if (keybind.keyCode != standard.keyCode || keybind.keyCodeAlt != standard.keyCodeAlt) {
            add(key, keybind);
        } else {
            // No number removes a line left by an earlier, different choice.
            values.emplace_back(str(boost::format("%sKeyCode") % key), std::nullopt);
            values.emplace_back(str(boost::format("%sKeyCodeAlt") % key), std::nullopt);
        }
    }
    configuration.set(kKeybindsSection, values);
    configuration.write(path);
}

FeedbackOptions FeedbackOptions::load(const std::filesystem::path &path) {
    const auto configuration = ConfigurationFile::read(path);
    FeedbackOptions result;
    for (const auto &[key, option] : kFeedbackKeys) {
        if (auto on = configuration.flag(kGameOptionsSection, std::string(key))) {
            result.*option = *on;
        }
    }
    return result;
}

void FeedbackOptions::save(const std::filesystem::path &path) const {
    auto configuration = ConfigurationFile::read(path);
    std::vector<ConfigurationValue> values;
    for (const auto &[key, option] : kFeedbackKeys) {
        values.emplace_back(std::string(key), this->*option ? 1 : 0);
    }
    configuration.set(kGameOptionsSection, values);
    configuration.write(path);
}

int loadActiveKeybinds(const std::filesystem::path &path, int activeKeybinds) {
    return ConfigurationFile::read(path).number(kGameOptionsSection, kActiveKeybindsKey).value_or(activeKeybinds);
}

void saveActiveKeybinds(const std::filesystem::path &path, int activeKeybinds) {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kGameOptionsSection, {{kActiveKeybindsKey, activeKeybinds}});
    configuration.write(path);
}

int loadDifficultyLevel(const std::filesystem::path &path, int level) {
    return ConfigurationFile::read(path).number(kGameOptionsSection, kDifficultyLevelKey).value_or(level);
}

void saveDifficultyLevel(const std::filesystem::path &path, int level) {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kGameOptionsSection, {{kDifficultyLevelKey, level}});
    configuration.write(path);
}

int loadUnlockedPlanetSongs(const std::filesystem::path &path) {
    return ConfigurationFile::read(path).number(kGameOptionsSection, kUnlockedPlanetSongsKey).value_or(0);
}

// A movie seen is a key of the section set to 1.
MoviesShown loadMoviesShown(const std::filesystem::path &path) {
    const auto configuration = ConfigurationFile::read(path);
    MoviesShown result;
    for (const auto &key : configuration.keys(kMoviesShownSection)) {
        if (configuration.flag(kMoviesShownSection, key).value_or(false)) {
            result.insert(key);
        }
    }
    return result;
}

void saveMoviesShown(const std::filesystem::path &path, const MoviesShown &shown) {
    auto configuration = ConfigurationFile::read(path);
    std::vector<ConfigurationValue> values;
    for (const auto &name : shown) {
        values.emplace_back(name, 1);
    }
    configuration.set(kMoviesShownSection, values);
    configuration.write(path);
}

void saveUnlockedPlanetSongs(const std::filesystem::path &path, int songs) {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kGameOptionsSection, {{kUnlockedPlanetSongsKey, songs}});
    configuration.write(path);
}

int loadGameCompleted(const std::filesystem::path &path, int completed) {
    return ConfigurationFile::read(path).number(kGameOptionsSection, kGameCompletedKey).value_or(completed);
}

void saveGameCompleted(const std::filesystem::path &path, int completed) {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kGameOptionsSection, {{kGameCompletedKey, completed}});
    configuration.write(path);
}

GameplayOptions GameplayOptions::load(const std::filesystem::path &path) {
    const auto configuration = ConfigurationFile::read(path);
    GameplayOptions result;
    result.combatMovement = configuration.bit(kGameOptionsSection, kCombatMovementKey).value_or(result.combatMovement);
    result.autoLevelUpNPCs = configuration.bit(kGameOptionsSection, kAutoLevelUpNPCsKey).value_or(result.autoLevelUpNPCs);
    result.autoSave = configuration.bit(kGameOptionsSection, kAutoSaveKey).value_or(result.autoSave);
    result.reverseMinigameYAxis = configuration.bit(kGameOptionsSection, kReverseMinigameYAxisKey).value_or(result.reverseMinigameYAxis);
    result.reverseInGameYAxis = configuration.bit(kGameOptionsSection, kReverseInGameYAxisKey).value_or(result.reverseInGameYAxis);
    return result;
}

void GameplayOptions::save(const std::filesystem::path &path) const {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kGameOptionsSection, {
                                               {kCombatMovementKey, combatMovement ? 1 : 0},
                                               {kAutoLevelUpNPCsKey, autoLevelUpNPCs ? 1 : 0},
                                               {kAutoSaveKey, autoSave ? 1 : 0},
                                               {kReverseMinigameYAxisKey, reverseMinigameYAxis ? 1 : 0},
                                               {kReverseInGameYAxisKey, reverseInGameYAxis ? 1 : 0},
                                           });
    configuration.write(path);
}

void saveSoundOptions(const std::filesystem::path &path, const audio::AudioOptions &options) {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kTopLevel, {
                                     {kMusicVolumeKey, options.musicVolume},
                                     {kVoiceVolumeKey, options.voiceVolume},
                                     {kSoundVolumeKey, options.soundVolume},
                                     {kMovieVolumeKey, options.movieVolume},
                                     {kEnvironmentalEffectsKey, options.environmentalEffects ? 1 : 0},
                                 });
    configuration.write(path);
}

void saveGraphicsOptions(const std::filesystem::path &path, const graphics::GraphicsOptions &options) {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kTopLevel, {
                                     {kShadowsKey, options.shadows ? 1 : 0},
                                     {kSoftShadowsKey, options.softShadows ? 1 : 0},
                                     {kGrassKey, options.grass ? 1 : 0},
                                     {kFXAAKey, options.fxaa ? 1 : 0},
                                     {kVSyncKey, options.vsync ? 1 : 0},
                                 });
    configuration.write(path);
}

void saveDisplayOptions(const std::filesystem::path &path, int brightness, std::optional<bool> forceSpeed) {
    auto configuration = ConfigurationFile::read(path);
    std::vector<ConfigurationValue> values {{kBrightnessKey, brightness}};
    if (forceSpeed) {
        values.emplace_back(kForceSpeedKey, *forceSpeed ? 1 : 0);
    }
    configuration.set(kTopLevel, values);
    configuration.write(path);
}

float gammaForBrightness(int brightness, bool tsl) {
    const int level = tsl ? std::min(brightness + 15, kMaxBrightness) : brightness;
    return 2.0f - 1.77f * level / static_cast<float>(kMaxBrightness);
}

StartGraphicsOptions StartGraphicsOptions::load(const std::filesystem::path &path, const graphics::GraphicsOptions &running) {
    const auto configuration = ConfigurationFile::read(path);
    StartGraphicsOptions result;
    result.displayMode.width = configuration.number(kTopLevel, kWidthKey).value_or(running.width);
    result.displayMode.height = configuration.number(kTopLevel, kHeightKey).value_or(running.height);
    result.displayMode.refreshRate = configuration.number(kTopLevel, kRefreshRateKey).value_or(running.refreshRate);
    result.textureQuality = static_cast<graphics::TextureQuality>(
        configuration.number(kTopLevel, kTextureQualityKey).value_or(static_cast<int>(running.textureQuality)));
    result.anisotropicFiltering = configuration.number(kTopLevel, kAnisotropicFilteringKey).value_or(running.anisotropicFiltering);
    result.guiScale = configuration.real(kTopLevel, kGUIScaleKey).value_or(running.guiScale);
    return result;
}

void StartGraphicsOptions::save(const std::filesystem::path &path) const {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kTopLevel, {
                                     {kWidthKey, displayMode.width},
                                     {kHeightKey, displayMode.height},
                                     {kRefreshRateKey, displayMode.refreshRate},
                                     {kTextureQualityKey, static_cast<int>(textureQuality)},
                                     {kAnisotropicFilteringKey, anisotropicFiltering},
                                     {kGUIScaleKey, guiScale},
                                 });
    configuration.write(path);
}

MouseOptions MouseOptions::load(const std::filesystem::path &path) {
    const auto configuration = ConfigurationFile::read(path);
    MouseOptions result;
    result.mouseLook = configuration.bit(kGameOptionsSection, kMouseLookKey).value_or(result.mouseLook);
    result.sensitivity = configuration.number(kGameOptionsSection, kMouseSensitivityKey).value_or(result.sensitivity);
    // Unlike the one-bit switches, Reverse Mouse Buttons is on for any number but zero.
    result.reverseButtons = configuration.flag(kGameOptionsSection, kReverseMouseButtonsKey).value_or(result.reverseButtons);
    return result;
}

void MouseOptions::save(const std::filesystem::path &path) const {
    auto configuration = ConfigurationFile::read(path);
    configuration.set(kGameOptionsSection, {
                                               {kMouseLookKey, mouseLook ? 1 : 0},
                                               {kMouseSensitivityKey, sensitivity},
                                               {kReverseMouseButtonsKey, reverseButtons ? 1 : 0},
                                           });
    configuration.write(path);
}

AutoPauseOptions AutoPauseOptions::defaults(bool tsl) {
    AutoPauseOptions result;
    result.mineSighted = !tsl;
    return result;
}

AutoPauseOptions AutoPauseOptions::load(const std::filesystem::path &path, bool tsl) {
    const auto configuration = ConfigurationFile::read(path);
    auto result = defaults(tsl);
    for (const auto &[key, option] : kAutoPauseKeys) {
        if (auto on = configuration.flag(kAutoPauseSection, std::string(key))) {
            result.*option = *on;
        }
    }
    return result;
}

void AutoPauseOptions::save(const std::filesystem::path &path) const {
    auto configuration = ConfigurationFile::read(path);
    std::vector<ConfigurationValue> values;
    for (const auto &[key, option] : kAutoPauseKeys) {
        values.emplace_back(std::string(key), this->*option ? 1 : 0);
    }
    configuration.set(kAutoPauseSection, values);
    configuration.write(path);
}

} // namespace game

} // namespace reone
