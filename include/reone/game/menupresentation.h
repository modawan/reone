/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "reone/audio/options.h"
#include "reone/graphics/options.h"
#include "reone/graphics/types.h"
#include "reone/input/event.h"

namespace reone {

namespace game {

// Visual values only: never an object ID, Party binding, or live creature.
struct CreaturePresentation {
    int gender {0};
    int appearance {0};
    int bodyVariation {0}; // appearance.2da model/tex column: a = 0
    int textureVariation {1};
};

struct MenuPresentation {
    /** The selector whose menu stands the remembered Sith Lord in its view. */
    static constexpr int kSithLordSelector = 4;

    int selector {0};
    std::optional<CreaturePresentation> leader;

    static int validateSelector(int value) { return value >= 0 && value <= kSithLordSelector ? value : 0; }
    std::string modelResRef(bool tsl) const;
    static MenuPresentation load(const std::filesystem::path &path);
    void save(const std::filesystem::path &path) const;
};

struct Keybind {
    input::KeyCode keyCode;
    input::KeyCode keyCodeAlt;
    /** The controller's button that does the same. */
    input::KeyCode gamepadKey;

    bool check(input::KeyCode keyCode) {
        return this->keyCode == keyCode || keyCodeAlt == keyCode || gamepadKey == keyCode;
    }
};
/**
 * The keys play takes for its actions, each filled from the keymap row of its
 * input event once the keys are read (Game::bindPlayerKeys); an action without
 * a row keeps the key here.
 */
struct KeybindOptions {
    Keybind moveForward {input::KeyCode::W};
    Keybind moveBackward {input::KeyCode::S};
    Keybind moveLeft {input::KeyCode::Z};
    Keybind moveRight {input::KeyCode::C};
    Keybind flourish {input::KeyCode::X};
    Keybind walk {input::KeyCode::B};
    Keybind cameraRotateLeft {input::KeyCode::A};
    Keybind cameraRotateRight {input::KeyCode::D};
    Keybind cycleTargetLeft {input::KeyCode::Q};
    Keybind cycleTargetRight {input::KeyCode::E};
    Keybind toggleStealth {input::KeyCode::G};
    Keybind clearOneAction {input::KeyCode::Y};
    Keybind cancelCombat {input::KeyCode::F};
    Keybind defaultAction {input::KeyCode::R};
    Keybind pause {input::KeyCode::Space, input::KeyCode::Pause};
    /** The target columns' keys, from the left, and the personal bars': powers, healing, other items, mines. */
    Keybind targetLeftAction {input::KeyCode::Key1};
    Keybind targetMiddleAction {input::KeyCode::Key2};
    Keybind targetRightAction {input::KeyCode::Key3};
    Keybind personalPowerAction {input::KeyCode::Key4};
    Keybind personalMedicalAction {input::KeyCode::Key5};
    Keybind personalOtherAction {input::KeyCode::Key6};
    Keybind personalMinesAction {input::KeyCode::Key7};
};

/**
 * The keys bound on the keyboard configuration page, kept in the
 * configuration's Keymapping section, or for TSL its Keymapping TSL section,
 * as the games keep theirs: each under its keymap.2da row ("Action209",
 * "Action280A") as a key number. A row the section does not name keeps the
 * keymap's key.
 */
struct KeymappingOptions {
    /** What the keys are of. A controller's buttons have sections of their own, as Controller Mapping. */
    enum class Device {
        Keyboard,
        Controller
    };

    /** The keys by row label, lower case ("action209", "action280a"). */
    std::map<std::string, int> keys;

    static KeymappingOptions load(const std::filesystem::path &path, bool tsl, Device device = Device::Keyboard);
    /** Write the keys into the configuration, keeping every other line. */
    void save(const std::filesystem::path &path, bool tsl, Device device = Device::Keyboard) const;
};

/**
 * What the game tells and shows the player, chosen in the feedback options and
 * kept in the configuration's Game Options section.
 */
struct FeedbackOptions {
    /** Equipment lists leave out items the character cannot use. */
    bool hideUnequippable {false};
    /** Tutorial windows open when their situations first arise. */
    bool tutorialPopups {true};
    bool subtitles {true};
    bool miniMap {true};
    /** Damage and other numbers float over the creatures they concern. */
    bool floatingNumbers {true};
    /** Changes to the party's status are summarized in a window. */
    bool statusSummary {true};
    /** The interface uses its small fonts (KotOR only). */
    bool smallFonts {false};
    bool hideInGameGui {false};
    bool tooltips {true};

    /** The options in the configuration; an option it does not set keeps its default. */
    static FeedbackOptions load(const std::filesystem::path &path);
    /** Write the options into the configuration, keeping every other line. */
    void save(const std::filesystem::path &path) const;
};

/** The difficulty level in the configuration's Game Options section, or level when the configuration does not set it. */
int loadDifficultyLevel(const std::filesystem::path &path, int level);
/** Write the difficulty level into the configuration, keeping every other line. */
void saveDifficultyLevel(const std::filesystem::path &path, int level);

/** Each bit of the unlocked planet songs opens one group of the main menu's music list; there are eleven. */
constexpr int kAllPlanetSongs = 0x7ff;
/** The unlocked planet songs in the configuration's Game Options section; none when it does not set them. */
int loadUnlockedPlanetSongs(const std::filesystem::path &path);
/** Write the unlocked planet songs into the configuration, keeping every other line. */
void saveUnlockedPlanetSongs(const std::filesystem::path &path, int songs);

/** The completion record, from the configuration's Game Options; \p completed when it does not say. */
int loadGameCompleted(const std::filesystem::path &path, int completed);
/** Write the completion record into the configuration, keeping every other line. */
void saveGameCompleted(const std::filesystem::path &path, int completed);

/** The movies the player has seen, by their names in lower case. */
using MoviesShown = std::set<std::string>;
/** The movies the configuration's Movies Shown section names. */
MoviesShown loadMoviesShown(const std::filesystem::path &path);
/** Write the movies shown into the configuration, keeping every other line. */
void saveMoviesShown(const std::filesystem::path &path, const MoviesShown &shown);

/** Write the sound options' volumes and environmental effects into the configuration, keeping every other line. */
void saveSoundOptions(const std::filesystem::path &path, const audio::AudioOptions &options);
/**
 * Write the graphics options the running game applies at once (Shadows, Soft
 * Shadows, Grass, anti-aliasing and V-Sync) into the configuration, keeping
 * every other line.
 */
void saveGraphicsOptions(const std::filesystem::path &path, const graphics::GraphicsOptions &options);
/** Write the brightness and, when given, TSL's Force Speed into the configuration, keeping every other line. */
void saveDisplayOptions(const std::filesystem::path &path, int brightness, std::optional<bool> forceSpeed);

/** The brightness is kept from 0 to this, the length of the graphics page's slider. */
constexpr int kMaxBrightness = 100;
/** The brightness a new configuration starts with. */
constexpr int kDefaultBrightness = 57;
/**
 * The exponent the finished frame takes for a brightness out of
 * kMaxBrightness. A greater brightness lowers it; TSL raises the brightness by
 * 15 first, up to the maximum.
 */
float gammaForBrightness(int brightness, bool tsl);

/**
 * The graphics options the game takes only as it starts: the display mode, the
 * texture pack, the textures' anisotropic filtering and the interface size.
 * The options pages keep them in the configuration for the next start, while
 * the running game goes on with the ones it started with.
 */
struct StartGraphicsOptions {
    graphics::DisplayMode displayMode;
    graphics::TextureQuality textureQuality {graphics::TextureQuality::High};
    /** The filtering's samples as a power of two: 0 is none, 4 is 16. */
    int anisotropicFiltering {0};
    /** The interface's share of the largest size that fits the screen. */
    float guiScale {1.0f};

    /** The options the next start takes; a key the configuration lacks starts as \p running did. */
    static StartGraphicsOptions load(const std::filesystem::path &path, const graphics::GraphicsOptions &running);
    /** Write the options into the configuration, keeping every other line. */
    void save(const std::filesystem::path &path) const;
};

/** How the mouse turns the camera, kept in the configuration's Game Options section. */
struct MouseOptions {
    /** The mouse turns the camera unless the right button or a look-about key is held. */
    bool mouseLook {false};
    /** How strongly the mouse's travel turns the camera, from 0 to 255 (see mouseSensitivity). */
    int sensitivity {44};
    /** The left and right mouse buttons trade places. */
    bool reverseButtons {false};

    /** The options in the configuration; an option it does not set keeps its default. */
    static MouseOptions load(const std::filesystem::path &path);
    /** Write the options into the configuration, keeping every other line. */
    void save(const std::filesystem::path &path) const;
};

/** Gameplay switches, stored in the configuration's Game Options section. */
struct GameplayOptions {
    /**
     * The leader in combat mode may be steered with the movement keys and the
     * mouse while it is busy. Off, a busy leader in combat mode is not
     * steered.
     */
    bool combatMovement {true};
    /** Party companions level up by themselves whenever they can (Party::levelUpByItself). */
    bool autoLevelUpNPCs {false};
    /** Entering a module may save the game automatically. */
    bool autoSave {true};
    /** Up and down are swapped for aiming in the minigames. */
    bool reverseMinigameYAxis {false};
    /** Up and down are swapped for tilting the camera. TSL only. */
    bool reverseInGameYAxis {false};

    /** The options in the configuration; an option it does not set keeps its default. */
    static GameplayOptions load(const std::filesystem::path &path);
    void save(const std::filesystem::path &path) const;
};

/** Situations that pause play on their own, stored in the configuration's Autopause Options section. */
struct AutoPauseOptions {
    /** A combat round ends. */
    bool endOfCombatRound {false};
    /** An enemy comes into view. */
    bool enemySighted {true};
    /** A mine comes into view; on by default in KotOR only. */
    bool mineSighted {false};
    /** A party member falls. */
    bool partyKilled {true};
    /** The action menu opens. */
    bool actionMenu {false};
    /** A new target is selected. */
    bool newTargetSelected {true};

    /** The options a new configuration starts with. */
    static AutoPauseOptions defaults(bool tsl);
    /** The options in the configuration; an option it does not set keeps its default. */
    static AutoPauseOptions load(const std::filesystem::path &path, bool tsl);
    /** Write the options into the configuration, keeping every other line. */
    void save(const std::filesystem::path &path) const;
};

} // namespace game

} // namespace reone
