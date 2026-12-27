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

namespace reone {

namespace game {

/** Buttons ignore presses for this long after the panel goes up. */
static constexpr float kDeathDisplayReadiness = 0.5f;
/**
 * Unready buttons have a dull border and dark green text; ready ones a dark
 * green border and bright green text.
 */
static constexpr glm::vec3 kUnreadyBorderColor = kTSLColorDisabledText;
static constexpr glm::vec3 kReadyBorderColor = kTSLColorNewGreen;
static constexpr glm::vec3 kUnreadyTextColor = kTSLColorNewGreen;
static constexpr glm::vec3 kReadyTextColor = kTSLColorNewText;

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
            _game.showNoSavedGamesMessage();
            break;
        case Game::LastSaveLaunch::NoSaves:
        case Game::LastSaveLaunch::Failed:
            break;
        }
    });
    _controls.BTN_LOADGAME->setOnClick([this]() {
        if (_readiness > 0.0f) {
            return;
        }
        _game.leaveGameOver(false);
        // With no save to load the panel stays and says so.
        if (_game.openSaveLoad(SaveLoadMode::LoadAfterDeath)) {
            dismiss();
        }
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

// The panel takes every key and acts on none of the keyboard's: Return does
// not press the button under the pointer, nor do the arrows move between them.
// A controller's buttons press what the layout shows them beside.
bool DeathDisplay::handle(const input::Event &event) {
    const bool key = event.type == input::EventType::KeyDown || event.type == input::EventType::KeyUp;
    if (key && event.key.gamepadKey == input::KeyCode::Unknown) {
        return true;
    }
    return GameGUI::handle(event) || key;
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
