/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <array>
#include <chrono>
#include <fstream>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/audio.h"
#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/game.h"
#include "reone/game/menupresentation.h"
#include "reone/game/options.h"

using namespace reone;
using namespace reone::game;

using testing::_;

namespace {

class TemporaryConfiguration {
public:
    TemporaryConfiguration() :
        path(std::filesystem::temp_directory_path() /
             ("reone-options-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".cfg")) {
    }

    ~TemporaryConfiguration() {
        std::error_code error;
        std::filesystem::remove(path, error);
        auto temporary = path;
        temporary += ".tmp";
        std::filesystem::remove(temporary, error);
    }

    void write(const std::string &content) const {
        std::ofstream output(path, std::ios::binary);
        output << content;
    }

    std::string read() const {
        std::ifstream input(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), {});
    }

    std::filesystem::path path;
};

} // namespace

TEST(OptionsConfiguration, every_options_page_round_trips_without_losing_another_pages_keys) {
    TemporaryConfiguration configuration;
    configuration.write("# kept exactly\r\nfuture-option = untouched\r\n[Unrelated]\r\nvalue=42");

    audio::AudioOptions sound;
    sound.musicVolume = 11;
    sound.voiceVolume = 22;
    sound.soundVolume = 33;
    sound.movieVolume = 44;
    sound.environmentalEffects = false;
    saveSoundOptions(configuration.path, sound);

    graphics::GraphicsOptions graphics;
    graphics.shadows = false;
    graphics.softShadows = false;
    graphics.grass = false;
    graphics.fxaa = false;
    graphics.vsync = false;
    saveGraphicsOptions(configuration.path, graphics);

    StartGraphicsOptions nextStart;
    nextStart.displayMode = {1920, 1080, 75};
    nextStart.textureQuality = graphics::TextureQuality::Low;
    nextStart.anisotropicFiltering = 4;
    nextStart.guiScale = 0.75f;
    nextStart.save(configuration.path);

    MouseOptions mouse;
    mouse.mouseLook = true;
    mouse.sensitivity = 137;
    mouse.save(configuration.path);

    GameplayOptions gameplay;
    gameplay.combatMovement = false;
    gameplay.save(configuration.path);

    const auto loadedStart = StartGraphicsOptions::load(configuration.path, graphics);
    EXPECT_EQ(nextStart.displayMode, loadedStart.displayMode);
    EXPECT_EQ(nextStart.textureQuality, loadedStart.textureQuality);
    EXPECT_EQ(nextStart.anisotropicFiltering, loadedStart.anisotropicFiltering);
    EXPECT_FLOAT_EQ(nextStart.guiScale, loadedStart.guiScale);
    const auto loadedMouse = MouseOptions::load(configuration.path);
    EXPECT_EQ(mouse.mouseLook, loadedMouse.mouseLook);
    EXPECT_EQ(mouse.sensitivity, loadedMouse.sensitivity);
    EXPECT_EQ(gameplay.combatMovement, GameplayOptions::load(configuration.path).combatMovement);

    const auto content = configuration.read();
    EXPECT_NE(std::string::npos, content.find("# kept exactly"));
    EXPECT_NE(std::string::npos, content.find("future-option = untouched"));
    EXPECT_NE(std::string::npos, content.find("[Unrelated]"));
    EXPECT_NE(std::string::npos, content.find("value=42"));
    for (const auto &line : {
             "musicvol=11", "voicevol=22", "soundvol=33", "movievol=44", "enveffects=0",
             "shadows=0", "softshadows=0", "grass=0", "fxaa=0", "vsync=0",
             "width=1920", "height=1080", "refresh=75", "texquality=2", "anisofilter=4", "guiscale=0.75"}) {
        EXPECT_NE(std::string::npos, content.find(line)) << line;
    }
}

TEST(OptionsConfiguration, the_game_completed_record_round_trips_without_losing_another_key) {
    TemporaryConfiguration configuration;
    configuration.write("[Game Options]\r\nDifficulty Level=2\r\n");
    // Without a record the caller's value stands.
    EXPECT_EQ(1, loadGameCompleted(configuration.path, 1));

    saveGameCompleted(configuration.path, 3);

    EXPECT_EQ(3, loadGameCompleted(configuration.path, 1));
    EXPECT_NE(std::string::npos, configuration.read().find("Difficulty Level=2"));
}

TEST(EnvironmentalEffectsOption, the_choice_is_kept_and_reaches_the_mixer) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto &mixer = static_cast<audio::MockAudioMixer &>(engine.services().audio.mixer);
    // The engine's mock outlives the test, so it keeps the calls through a
    // shared list and takes any later ones too.
    auto calls = std::make_shared<std::vector<bool>>();
    EXPECT_CALL(mixer, setEffectsOn(_)).WillRepeatedly([calls](bool on) { calls->push_back(on); });

    game.setEnvironmentalEffects(false);
    EXPECT_FALSE(game.options().audio.environmentalEffects);
    game.setEnvironmentalEffects(true);
    EXPECT_TRUE(game.options().audio.environmentalEffects);
    EXPECT_EQ(*calls, (std::vector<bool> {false, true}));
}

namespace {

using input::KeyCode;

// The engine's options outlive a test: put the binds back as they were.
class KeybindsRestorer {
public:
    explicit KeybindsRestorer(GameOptions &options) :
        _options(options), _saved(options.keybinds) {
    }

    ~KeybindsRestorer() {
        _options.keybinds = _saved;
    }

private:
    GameOptions &_options;
    std::array<KeybindOptions, 1> _saved;
};

} // namespace

// The keys that open the menu's pages are the games' own: KotOR has Messages
// on J and the journal on L, TSL the other way round.
TEST(KeybindOptionsPageKeys, each_game_starts_with_its_own_keys) {
    const auto kotor = KeybindOptions::defaults(false);
    EXPECT_EQ(KeyCode::U, kotor.openEquipment.keyCode);
    EXPECT_EQ(KeyCode::I, kotor.openInventory.keyCode);
    EXPECT_EQ(KeyCode::P, kotor.openCharacter.keyCode);
    EXPECT_EQ(KeyCode::K, kotor.openAbilities.keyCode);
    EXPECT_EQ(KeyCode::J, kotor.openMessages.keyCode);
    EXPECT_EQ(KeyCode::L, kotor.openJournal.keyCode);
    EXPECT_EQ(KeyCode::M, kotor.openMap.keyCode);
    EXPECT_EQ(KeyCode::O, kotor.openOptions.keyCode);

    const auto tsl = KeybindOptions::defaults(true);
    EXPECT_EQ(KeyCode::U, tsl.openEquipment.keyCode);
    EXPECT_EQ(KeyCode::I, tsl.openInventory.keyCode);
    EXPECT_EQ(KeyCode::P, tsl.openCharacter.keyCode);
    EXPECT_EQ(KeyCode::K, tsl.openAbilities.keyCode);
    EXPECT_EQ(KeyCode::L, tsl.openMessages.keyCode);
    EXPECT_EQ(KeyCode::J, tsl.openJournal.keyCode);
    EXPECT_EQ(KeyCode::M, tsl.openMap.keyCode);
    EXPECT_EQ(KeyCode::O, tsl.openOptions.keyCode);
}

TEST(KeybindOptionsPageKeys, a_configuration_without_page_keys_gives_the_games_defaults) {
    TemporaryConfiguration configuration;
    configuration.write("[Keybinds 0]\r\nmoveForwardKeyCode=119\r\nmoveForwardKeyCodeAlt=0\r\n");

    EXPECT_EQ(KeyCode::J, KeybindOptions::load(configuration.path, 0, false).openMessages.keyCode);
    EXPECT_EQ(KeyCode::L, KeybindOptions::load(configuration.path, 0, true).openMessages.keyCode);
}

TEST(KeybindOptionsPageKeys, a_chosen_page_key_is_kept_and_a_default_one_is_not_written) {
    TemporaryConfiguration configuration;
    auto binds = KeybindOptions::defaults(false);
    binds.openMap = Keybind {KeyCode::N, KeyCode::M};

    binds.save(configuration.path, 0, false);

    const auto content = configuration.read();
    EXPECT_NE(std::string::npos, content.find("openMapKeyCode=" + std::to_string(static_cast<int>(KeyCode::N))));
    EXPECT_EQ(std::string::npos, content.find("openMessages"));
    EXPECT_EQ(std::string::npos, content.find("openJournal"));
    const auto loaded = KeybindOptions::load(configuration.path, 0, false);
    EXPECT_EQ(KeyCode::N, loaded.openMap.keyCode);
    EXPECT_EQ(KeyCode::M, loaded.openMap.keyCodeAlt);
    // Saved by KotOR, the file leaves TSL its own Messages and journal keys.
    const auto tsl = KeybindOptions::load(configuration.path, 0, true);
    EXPECT_EQ(KeyCode::L, tsl.openMessages.keyCode);
    EXPECT_EQ(KeyCode::J, tsl.openJournal.keyCode);
}

TEST(KeybindOptionsPageKeys, a_page_key_put_back_to_its_default_leaves_no_stale_line) {
    TemporaryConfiguration configuration;
    auto binds = KeybindOptions::defaults(false);
    binds.openMap = Keybind {KeyCode::N, KeyCode::Unknown};
    binds.save(configuration.path, 0, false);
    ASSERT_NE(std::string::npos, configuration.read().find("openMapKeyCode="));

    binds.openMap = KeybindOptions::defaults(false).openMap;
    binds.save(configuration.path, 0, false);

    EXPECT_EQ(std::string::npos, configuration.read().find("openMap"));
    EXPECT_EQ(KeyCode::M, KeybindOptions::load(configuration.path, 0, false).openMap.keyCode);
}

class MenuPageKeysTest : public testing::Test {
protected:
    MenuPageKeysTest() :
        _restorer(testEngine().options().game) {
    }

    std::unique_ptr<Game> newGame(resource::GameID id) {
        TestEngine &engine = testEngine();
        engine.options().game.keybinds[0] = KeybindOptions::defaults(id == resource::GameID::TSL);
        auto game = std::make_unique<Game>(id, "", engine.options(), engine.services(), _console);
        TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGame));
        return game;
    }

    KeybindsRestorer _restorer;
    StubConsole _console;
};

TEST_F(MenuPageKeysTest, a_page_key_opens_its_page_in_play) {
    auto game = newGame(resource::GameID::KotOR);

    EXPECT_EQ(InGameMenuTab::Equipment, game->menuPageToOpen(KeyCode::U));
    EXPECT_EQ(InGameMenuTab::Inventory, game->menuPageToOpen(KeyCode::I));
    EXPECT_EQ(InGameMenuTab::Character, game->menuPageToOpen(KeyCode::P));
    EXPECT_EQ(InGameMenuTab::Abilities, game->menuPageToOpen(KeyCode::K));
    EXPECT_EQ(InGameMenuTab::Messages, game->menuPageToOpen(KeyCode::J));
    EXPECT_EQ(InGameMenuTab::Journal, game->menuPageToOpen(KeyCode::L));
    EXPECT_EQ(InGameMenuTab::Map, game->menuPageToOpen(KeyCode::M));
    EXPECT_EQ(InGameMenuTab::Options, game->menuPageToOpen(KeyCode::O));
}

TEST_F(MenuPageKeysTest, other_keys_open_no_page) {
    auto game = newGame(resource::GameID::KotOR);

    for (auto code : {KeyCode::R, KeyCode::W, KeyCode::Q, KeyCode::Escape, KeyCode::Tab, KeyCode::Unknown}) {
        EXPECT_FALSE(game->menuPageToOpen(code).has_value());
    }
}

TEST_F(MenuPageKeysTest, tsl_has_the_messages_and_journal_keys_the_other_way_round) {
    auto game = newGame(resource::GameID::TSL);

    // The fifth button of TSL's menu strip leads to the party selection.
    EXPECT_EQ(InGameMenuTab::Party, game->menuPageToOpen(KeyCode::L));
    EXPECT_EQ(InGameMenuTab::Journal, game->menuPageToOpen(KeyCode::J));
    EXPECT_EQ(InGameMenuTab::Inventory, game->menuPageToOpen(KeyCode::I));
}

TEST_F(MenuPageKeysTest, a_rebound_page_key_replaces_the_default_one) {
    auto game = newGame(resource::GameID::KotOR);
    testEngine().options().game.keybinds[0].openMap = Keybind {KeyCode::N};

    EXPECT_EQ(InGameMenuTab::Map, game->menuPageToOpen(KeyCode::N));
    EXPECT_FALSE(game->menuPageToOpen(KeyCode::M).has_value());
}

TEST_F(MenuPageKeysTest, no_page_opens_while_play_does_not_take_keys) {
    auto game = newGame(resource::GameID::KotOR);

    game->setPlayerInputBlocked(true);
    EXPECT_FALSE(game->menuPageToOpen(KeyCode::I).has_value());
    game->setPlayerInputBlocked(false);

    game->setDialogUnderWay(true);
    EXPECT_FALSE(game->menuPageToOpen(KeyCode::I).has_value());
    game->setDialogUnderWay(false);

    EXPECT_TRUE(game->menuPageToOpen(KeyCode::I).has_value());
    for (auto screen : {Game::Screen::MainMenu, Game::Screen::InGameMenu, Game::Screen::SwoopRace, Game::Screen::Turret, Game::Screen::Conversation}) {
        TestGameModule::setCurrentScreen(*game, static_cast<int>(screen));
        EXPECT_FALSE(game->menuPageToOpen(KeyCode::I).has_value());
    }
}

TEST_F(MenuPageKeysTest, inside_the_menu_the_binds_name_the_page_to_switch_to) {
    auto game = newGame(resource::GameID::KotOR);
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGameMenu));

    EXPECT_EQ(InGameMenuTab::Inventory, game->menuPageForKey(KeyCode::I));
    EXPECT_FALSE(game->menuPageForKey(KeyCode::R).has_value());
}
