/*
 * Copyright (c) 2020-2026 The reone project contributors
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

#include <memory>
#include <string>
#include <vector>

#include "reone/input/event.h"

#include "minigame.h"
#include "minigameview.h"

namespace reone {

namespace audio {

class AudioSource;

}

namespace scene {

class ModelSceneNode;
class SceneNode;

}

namespace game {

class Game;
class FirstPersonCamera;
struct ServicesView;

/**
 * Presentation of the swoop race. The race itself (speed, steering, pads,
 * obstacles, the countdown, the timer and the result) is the MinigameSession
 * running the module's scripts. This view loads the models, places them from
 * the session state after each step, plays the animations and sounds the
 * scripts ask for, and turns the keys into the minigame input.
 */
class SwoopRace : public IMinigameView {
public:
    SwoopRace(Game &game, ServicesView &services) :
        _game(game),
        _services(services) {
    }

    /**
     * @param obstaclePositions world placement of each session obstacle, in
     *        session obstacle order
     */
    bool start(MinigameSession &session,
               const MinigameSpec &spec,
               const std::vector<glm::vec3> &obstaclePositions,
               FirstPersonCamera *camera);
    void stop();

    /** Before each session step: the steering the keys and, in TSL, the mouse ask for. */
    void publishSteering(float dt);

    /** After each session step: place the models, run queued animations, move the camera. */
    void update(float dt);

    bool handle(const input::Event &event);

    bool isActive() const { return _active; }

    // IMinigameView

    void playMinigameAnimation(const MinigameActor &actor,
                               const std::string &name,
                               bool looping,
                               bool queue,
                               bool overlay) override;
    void removeMinigameAnimation(const MinigameActor &actor, const std::string &name) override;
    void playMinigameSound(const MinigameActor &actor, const std::string &resRef, float gain) override;
    void onMinigameActorDied(const MinigameActor &actor) override;
    void setMinigameCameraClip(float nearClip, float farClip) override;

    // END IMinigameView

    // Diagnostics

    size_t modelCount() const;
    bool haveCameraHook() const { return _cameraHook != nullptr; }

    // END Diagnostics

private:
    struct ActorModels {
        std::vector<std::shared_ptr<scene::ModelSceneNode>> nodes;
        // The model that carries those that move with the actor, and the one
        // that carries the player's that ride the track without its steering.
        scene::ModelSceneNode *root {nullptr};
        scene::ModelSceneNode *trackRoot {nullptr};
        std::vector<std::unique_ptr<MinigameModelEvents>> events;
        std::shared_ptr<audio::AudioSource> engine; // its engine loop (Sounds.Engine)
        float removeAfter {-1.0f}; // seconds until a dying actor leaves the scene
        bool removed {false};
    };

    Game &_game;
    ServicesView &_services;

    bool _active {false};
    MinigameSession *_session {nullptr};
    FirstPersonCamera *_camera {nullptr};
    float _cameraViewAngle {0.0f}; // degrees
    std::vector<ActorModels> _actors;
    scene::SceneNode *_cameraHook {nullptr};
    MinigameAnimator _animator;
    std::string _bankAnimation; // the lean frame playing on the player's models, "" when level

    MinigameKeys _keys;
    /** How far the mouse has moved to the right since its speed was last taken, in pixels, and the seconds since. */
    float _mouseMotion {0.0f};
    float _mouseTime {0.0f};
    /** The steering its speed then gave. */
    float _mouseSteering {0.0f};

    std::shared_ptr<scene::ModelSceneNode> loadModel(const std::string &resRef);
    void releaseActor(ActorModels &models);
    void placeActors();
    void startEngines();
    void updateEngines();
    void updateCamera();
    void setCameraProjection(float fovDegrees, float nearClip, float farClip);
    void press(int &presses);
    void updateBank();
};

} // namespace game

} // namespace reone
