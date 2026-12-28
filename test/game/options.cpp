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

TEST(OptionsConfiguration, a_keybind_the_saved_keys_do_not_name_keeps_its_default) {
    TemporaryConfiguration configuration;
    // Keys saved before a bind existed name the others only.
    configuration.write("[Keybinds 0]\r\npauseKeyCode=112\r\npauseKeyCodeAlt=0\r\n");

    const KeybindOptions defaults {};
    const auto loaded = KeybindOptions::load(configuration.path, 0);

    EXPECT_EQ(static_cast<input::KeyCode>(112), loaded.pause.keyCode);
    EXPECT_EQ(static_cast<input::KeyCode>(0), loaded.pause.keyCodeAlt);
    EXPECT_EQ(defaults.defaultAction.keyCode, loaded.defaultAction.keyCode);
    EXPECT_EQ(defaults.defaultAction.keyCodeAlt, loaded.defaultAction.keyCodeAlt);
    EXPECT_EQ(defaults.cancelCombat.keyCode, loaded.cancelCombat.keyCode);
}

TEST(OptionsConfiguration, saved_keybinds_load_as_they_were_saved) {
    TemporaryConfiguration configuration;
    KeybindOptions keybinds;
    keybinds.defaultAction = Keybind {static_cast<input::KeyCode>(101), static_cast<input::KeyCode>(102)};
    keybinds.pause = Keybind {static_cast<input::KeyCode>(0), static_cast<input::KeyCode>(0)};
    keybinds.save(configuration.path, 1);

    const auto loaded = KeybindOptions::load(configuration.path, 1);

    EXPECT_EQ(static_cast<input::KeyCode>(101), loaded.defaultAction.keyCode);
    EXPECT_EQ(static_cast<input::KeyCode>(102), loaded.defaultAction.keyCodeAlt);
    // A bind saved as no key stays unbound.
    EXPECT_EQ(static_cast<input::KeyCode>(0), loaded.pause.keyCode);
    EXPECT_EQ(static_cast<input::KeyCode>(0), loaded.pause.keyCodeAlt);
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
