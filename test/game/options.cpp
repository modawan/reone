/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <chrono>
#include <fstream>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/audio.h"
#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/game.h"
#include "reone/game/menupresentation.h"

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

TEST(KeybindOptionsConfiguration, the_action_keys_default_to_the_keys_of_the_keymap) {
    const KeybindOptions keybinds;
    EXPECT_EQ(input::KeyCode::Key1, keybinds.targetLeftAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key2, keybinds.targetMiddleAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key3, keybinds.targetRightAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key4, keybinds.personalPowerAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key5, keybinds.personalMedicalAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key6, keybinds.personalOtherAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key7, keybinds.personalMinesAction.keyCode);
}

TEST(KeybindOptionsConfiguration, a_configuration_saved_before_the_action_keys_keeps_their_defaults) {
    TemporaryConfiguration configuration;
    configuration.write("[Keybinds 0]\r\npauseKeyCode=" + std::to_string(static_cast<int>(input::KeyCode::P)) +
                        "\r\npauseKeyCodeAlt=0\r\n");

    const auto keybinds = KeybindOptions::load(configuration.path, 0);

    EXPECT_EQ(input::KeyCode::P, keybinds.pause.keyCode);
    EXPECT_EQ(input::KeyCode::Key4, keybinds.personalPowerAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key7, keybinds.personalMinesAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key1, keybinds.targetLeftAction.keyCode);
}

TEST(KeybindOptionsConfiguration, a_changed_action_key_round_trips) {
    TemporaryConfiguration configuration;
    KeybindOptions keybinds;
    keybinds.personalMinesAction = {input::KeyCode::Key9, input::KeyCode::F1};
    keybinds.targetMiddleAction = {input::KeyCode::H, input::KeyCode::Unknown};
    keybinds.save(configuration.path, 0);

    const auto loaded = KeybindOptions::load(configuration.path, 0);

    EXPECT_EQ(input::KeyCode::Key9, loaded.personalMinesAction.keyCode);
    EXPECT_EQ(input::KeyCode::F1, loaded.personalMinesAction.keyCodeAlt);
    EXPECT_EQ(input::KeyCode::H, loaded.targetMiddleAction.keyCode);
    EXPECT_EQ(input::KeyCode::Key4, loaded.personalPowerAction.keyCode);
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
