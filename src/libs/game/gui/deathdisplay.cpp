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

#include "reone/game/gui/deathdisplay.h"

#include "reone/game/game.h"
#include "reone/resource/strings.h"

namespace reone {

namespace game {

/** Buttons ignore presses for this long after the panel goes up. */
static constexpr float kDeathDisplayReadiness = 0.5f;
/**
 * Unready buttons have a dull border and dark green text; ready ones a dark
 * green border and bright green text.
 */
static constexpr glm::vec3 kUnreadyBorderColor {0.4f, 0.4f, 0.3f};
static constexpr glm::vec3 kReadyBorderColor = kTSLColorNewGreen;
static constexpr glm::vec3 kUnreadyTextColor = kTSLColorNewGreen;
static constexpr glm::vec3 kReadyTextColor {0.1f, 0.7f, 0.55f};
/** Shown when no save of the current character can be launched. */
static constexpr int kStrRefLastSaveUnavailable = 42491;

void DeathDisplay::onGUILoaded() {
    // Every button takes the keyboard as the pointer comes onto it.
    followKeyboard(*_gui, {});
    _controls.BTN_LASTSAVE = findControl<gui::Button>("BTN_LASTSAVE");
    _controls.BTN_LOADGAME = findControl<gui::Button>("BTN_LOADGAME");
    _controls.BTN_QUIT = findControl<gui::Button>("BTN_QUIT");

    _controls.BTN_LASTSAVE->setOnClick([this]() {
        if (_readiness > 0.0f) {
            return;
        }
        _game.leaveGameOver(false);
        switch (_game.launchMostRecentSave()) {
        case Game::LastSaveLaunch::Launched:
            dismiss();
            break;
        case Game::LastSaveLaunch::Unavailable:
            _game.showMessagePopup(_services.resource.strings.getText(kStrRefLastSaveUnavailable));
            break;
        case Game::LastSaveLaunch::NoSaves:
            break;
        }
    });
    _controls.BTN_LOADGAME->setOnClick([this]() {
        if (_readiness > 0.0f) {
            return;
        }
        _game.leaveGameOver(false);
        if (_game.savedGames().empty()) {
            return;
        }
        dismiss();
        _game.openSaveLoad(SaveLoadMode::LoadAfterDeath);
    });
    _controls.BTN_QUIT->setOnClick([this]() {
        if (_readiness > 0.0f) {
            return;
        }
        _game.leaveGameOver(true);
        dismiss();
    });
    showButtonsReady(true);
}

void DeathDisplay::present() {
    if (_presented) {
        return;
    }
    _presented = true;
    _readiness = kDeathDisplayReadiness;
    showButtonsReady(false);
}

// The panel takes every key and acts on none: Return does not press the
// button under the pointer, nor do the arrows move between them.
bool DeathDisplay::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown || event.type == input::EventType::KeyUp) {
        return true;
    }
    return GameGUI::handle(event);
}

void DeathDisplay::update(float dt) {
    if (_readiness > 0.0f) {
        _readiness -= dt;
        if (_readiness <= 0.0f) {
            showButtonsReady(true);
        }
    }
    GameGUI::update(dt);
}

void DeathDisplay::showButtonsReady(bool ready) {
    for (const auto &button : {_controls.BTN_LASTSAVE, _controls.BTN_LOADGAME, _controls.BTN_QUIT}) {
        button->setBorderColor(ready ? kReadyBorderColor : kUnreadyBorderColor);
        button->setTextColor(ready ? kReadyTextColor : kUnreadyTextColor);
    }
}

} // namespace game

} // namespace reone
