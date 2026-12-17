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

#include "reone/game/di/module.h"

#include "reone/system/profilezone.h"

namespace reone {

namespace game {

void GameModule::init() {
    R_PROFILE_ZONE("GameModule::init");
    _races = std::make_unique<Races>();
    _cameraStyles = std::make_unique<CameraStyles>(_resource.twoDas());
    _classes = std::make_unique<Classes>(_resource.strings(), _resource.twoDas());
    _creatureSpeeds = std::make_unique<CreatureSpeeds>(_resource.twoDas());
    _difficultyOptions = std::make_unique<DifficultyOptions>(_resource.twoDas());
    _skills = std::make_unique<Skills>(_resource.textures(), _resource.strings(), _resource.twoDas());
    _feats = std::make_unique<Feats>(_resource.textures(), _resource.strings(), _resource.twoDas(), *_races, *_skills);
    _footstepSounds = std::make_unique<FootstepSounds>(_resource.twoDas());
    _guiSounds = std::make_unique<GUISounds>(_resource.audioClips(), _resource.twoDas(), _audio.mixer());
    _portraits = std::make_unique<Portraits>(_resource.twoDas());
    _reputes = std::make_unique<Reputes>(_resource.twoDas());
    _spells = std::make_unique<Spells>(_resource.textures(), _resource.audioClips(), _resource.models(), _resource.strings(), _resource.twoDas());
    _surfaces = std::make_unique<Surfaces>(_resource.twoDas());
    _projectiles = std::make_unique<Projectiles>(_resource.twoDas());
    _animations = std::make_unique<Animations>(_resource.twoDas());
    _visualEffects = std::make_unique<VisualEffects>(_resource.twoDas(), _resource.audioClips(), _resource.models());
    _combatTables = std::make_unique<CombatTables>();

    _services = std::make_unique<GameServices>(
        *_cameraStyles,
        *_classes,
        *_creatureSpeeds,
        *_difficultyOptions,
        *_feats,
        *_footstepSounds,
        *_guiSounds,
        *_portraits,
        *_reputes,
        *_skills,
        *_spells,
        *_surfaces,
        *_projectiles,
        *_animations,
        *_visualEffects,
        *_combatTables,
        *_races);

    _races->init(_resource.twoDas());
    _cameraStyles->init();
    _creatureSpeeds->init();
    _difficultyOptions->init();
    _guiSounds->init();
    _portraits->init();
    _reputes->init();
    _feats->init(_gameId);
    _skills->init();
    _spells->init(_gameId);
    _surfaces->init();
    _animations->init();
    _visualEffects->init();
    _projectiles->init();
    _combatTables->init(_resource.twoDas(), _gameId);
}

void GameModule::deinit() {
    _services.reset();

    _combatTables.reset();
    _surfaces.reset();
    _spells.reset();
    _reputes.reset();
    _portraits.reset();
    _guiSounds.reset();
    _footstepSounds.reset();
    _feats.reset();
    _skills.reset();
    _difficultyOptions.reset();
    _creatureSpeeds.reset();
    _classes.reset();
    _cameraStyles.reset();
    _races.reset();
}

} // namespace game

} // namespace reone
