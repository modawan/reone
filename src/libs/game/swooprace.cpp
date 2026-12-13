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

#include "reone/game/swooprace.h"

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/camera.h"
#include "reone/game/object/camera/firstperson.h"
#include "reone/game/types.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/types.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/models.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/modelnode.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::scene;

namespace reone {

namespace game {

namespace {

constexpr float kDefaultCameraFovDegrees = 75.0f;

// Chase placement used only when no player model carries a "camerahook".
constexpr float kFallbackChaseDistance = 6.5f;
constexpr float kFallbackChaseHeight = 2.8f;

// The mouse's strength times its sensitivity, in degrees, that steers fully:
// about 1200 pixels a second at the default sensitivity.
constexpr float kMouseFullSteering = 6.0f;

// The least time the mouse's speed is taken over, in seconds. The mouse moves in
// jumps, and a shorter frame has a whole one or none.
constexpr float kMouseSampleTime = 0.01f;

} // namespace

std::shared_ptr<ModelSceneNode> SwoopRace::loadModel(const std::string &resRef) {
    if (resRef.empty()) {
        return nullptr;
    }
    auto model = _services.resource.models.get(resRef);
    if (!model) {
        return nullptr;
    }
    auto &sceneGraph = _services.scene.graphs.get(kSceneMain);
    auto node = sceneGraph.newModel(model, ModelUsage::Placeable);
    // Minigame actors are placed by transform far from any room; the culling
    // that assumes objects stay near their rooms does not apply to them.
    node->setCullingEnabled(false);
    node->setDrawDistance(std::numeric_limits<float>::max());
    return node;
}

bool SwoopRace::start(MinigameSession &session,
                      const MinigameSpec &spec,
                      const std::vector<glm::vec3> &obstaclePositions,
                      FirstPersonCamera *camera) {
    stop();
    _session = &session;
    _camera = camera;
    _actors.clear();
    _actors.resize(session.actors().size());
    auto &sceneGraph = _services.scene.graphs.get(kSceneMain);

    size_t obstacleIndex = 0;
    for (size_t i = 0; i < session.actors().size(); ++i) {
        const auto &actor = session.actors()[i];
        auto &slot = _actors[i];
        std::vector<MinigameModelSpec> models(actor.models);
        if (actor.kind == MinigameActorKind::Obstacle) {
            models.push_back({actor.name});
        }
        for (const auto &model : models) {
            auto node = loadModel(model.resRef);
            if (!node) {
                continue;
            }
            auto &root = actor.kind == MinigameActorKind::Player && !model.rotating ? slot.trackRoot : slot.root;
            if (!root) {
                sceneGraph.addRoot(node);
                root = node.get();
            } else {
                root->addChild(*node);
            }
            if (actor.kind == MinigameActorKind::Player && !_cameraHook) {
                if (auto hook = node->getNodeByName("camerahook")) {
                    _cameraHook = hook;
                }
            }
            if (actor.follower()) {
                slot.events.push_back(std::make_unique<MinigameModelEvents>(
                    [this, i, modelName = node->model().name()](const std::string &event) {
                        _session->queueAnimationEvent(i, modelName, event);
                    }));
                node->setAnimationEventListener(*slot.events.back());
            }
            if (actor.kind == MinigameActorKind::Enemy) {
                // Idles, under what the scripts play. The bike's pose follows its lean.
                _animator.pose(*node, kMinigameLevelAnimation, "");
            }
            slot.nodes.push_back(std::move(node));
        }
        if (actor.kind == MinigameActorKind::Obstacle && slot.root) {
            glm::vec3 position = obstacleIndex < obstaclePositions.size() ? obstaclePositions[obstacleIndex] : actor.position;
            slot.root->setLocalTransform(glm::translate(position));
            slot.root->playAnimation("ready", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
        }
        if (actor.kind == MinigameActorKind::Obstacle) {
            ++obstacleIndex;
        }
    }

    _keys.clear();
    _mouseMotion = _mouseTime = _mouseSteering = 0.0f;
    _active = true;
    startEngines();
    _cameraViewAngle = spec.cameraViewAngle;
    setMinigameCameraClip(session.nearClip(), session.farClip());
    placeActors();
    updateCamera();
    return true;
}

void SwoopRace::releaseActor(ActorModels &models) {
    if (models.removed) {
        return;
    }
    models.removed = true;
    auto &sceneGraph = _services.scene.graphs.get(kSceneMain);
    // Each model is removed, and not only the one that carries the others: its
    // lights go with it.
    for (auto &node : models.nodes) {
        _animator.forget(*node);
        node->clearAnimationEventListener();
        sceneGraph.removeRoot(*node);
        node->removeAllChildren();
    }
    models.root = nullptr;
    models.trackRoot = nullptr;
    models.nodes.clear();
    models.events.clear();
    if (&models == &_actors.front()) {
        _cameraHook = nullptr;
    }
}

void SwoopRace::stop() {
    if (_camera) {
        setCameraProjection(kDefaultCameraFovDegrees, kDefaultClipPlaneNear, kDefaultClipPlaneFar);
    }
    for (auto &actor : _actors) {
        releaseActor(actor);
        if (actor.engine) {
            actor.engine->stop();
        }
    }
    _actors.clear();
    _animator.clear();
    _bankAnimation.clear();
    _cameraHook = nullptr;
    _camera = nullptr;
    _session = nullptr;
    _active = false;
}

size_t SwoopRace::modelCount() const {
    size_t count = 0;
    for (const auto &actor : _actors) {
        count += actor.nodes.size();
    }
    return count;
}

void SwoopRace::placeActors() {
    if (!_session) {
        return;
    }
    const auto &actors = _session->actors();
    for (size_t i = 0; i < actors.size() && i < _actors.size(); ++i) {
        const auto &actor = actors[i];
        auto &slot = _actors[i];
        if (actor.kind == MinigameActorKind::Obstacle) {
            continue;
        }
        if (slot.root) {
            glm::mat4 transform = actor.hook;
            if (actor.kind == MinigameActorKind::Player) {
                transform *= glm::translate(_session->motion().offset());
            }
            slot.root->setLocalTransform(transform);
        }
        if (slot.trackRoot) {
            slot.trackRoot->setLocalTransform(actor.hook);
        }
    }
}

void SwoopRace::update(float dt) {
    if (!_active || !_session) {
        return;
    }
    for (auto &actor : _actors) {
        if (actor.removed || actor.removeAfter < 0.0f) {
            continue;
        }
        actor.removeAfter -= dt;
        if (actor.removeAfter <= 0.0f) {
            releaseActor(actor);
        }
    }
    // An obstacle a script took out of play leaves the scene.
    const auto &actors = _session->actors();
    for (size_t i = 0; i < actors.size() && i < _actors.size(); ++i) {
        if (actors[i].kind == MinigameActorKind::Obstacle && !actors[i].listed) {
            releaseActor(_actors[i]);
        }
    }
    updateBank();
    _animator.update(dt);
    placeActors();
    updateCamera();
    updateEngines();
}

// The player's, a racer's or a pad's engine is heard from where it is.
void SwoopRace::startEngines() {
    const auto &actors = _session->actors();
    for (size_t i = 0; i < actors.size(); ++i) {
        const auto &actor = actors[i];
        if (actor.sounds.engine.empty()) {
            continue;
        }
        auto clip = _services.resource.audioClips.get(actor.sounds.engine);
        if (!clip) {
            continue;
        }
        const bool player = actor.kind == MinigameActorKind::Player;
        auto &engine = _actors[i].engine;
        engine = _services.audio.mixer.play(std::move(clip), AudioType::Sound, minigameSoundGroup(player), 1.0f, true, actor.position);
        // A clip the mixer cannot play gives no source.
        if (engine) {
            // Silent until the first update sets the scripts' volume.
            engine->setGainScale(0.0f);
        }
    }
}

void SwoopRace::updateEngines() {
    const auto &actors = _session->actors();
    for (size_t i = 0; i < actors.size(); ++i) {
        const auto &actor = actors[i];
        auto &engine = _actors[i].engine;
        if (!engine) {
            continue;
        }
        // An engine stops when its actor goes out of play, as a wrecked bike does.
        if (!actor.listed) {
            engine->stop();
            engine.reset();
            continue;
        }
        // At the volume the scripts set for the engine (SWMG_SetSoundVolume, sound 0).
        engine->setGainScale(minigameEngineGainScale(actor.soundSettings[0].volume));
        engine->setPosition(actor.position);
        if (actor.kind == MinigameActorKind::Player) {
            // Idle to full throttle: a low hum rising with the bike's speed.
            // While the top speed is 0, the K1 top gear's 420.
            const auto &motion = _session->motion();
            float top = motion.maxSpeed() > 0.0f ? motion.maxSpeed() : 420.0f;
            float ratio = glm::clamp(motion.speed() / top, 0.0f, 1.0f);
            engine->setPitch(0.7f + 0.8f * ratio);
        }
    }
}

// Leans the player's bike into the turn: the clip of BankL_01..10 or
// BankR_01..10 the session's lean asks for, or Ready_01 when it is level. The
// clip is a pose of the bike's own model, held under the animations the scripts
// play (MinigameAnimator::pose), so the lean does not cut those off. Only a
// model that has the clip plays it, and a bike without Ready_01 rests level. An
// animation of the same nodes takes the pose off, and it goes back under it.
void SwoopRace::updateBank() {
    // A wreck plays its death alone.
    if (_actors.empty() || _actors.front().removed || _actors.front().removeAfter >= 0.0f) {
        return;
    }
    std::string frame = minigameBankAnimation(_session->lean(), _game.isTSL());
    for (auto &node : _actors.front().nodes) {
        if (frame != _bankAnimation || !node->isAnimationPlaying(frame)) {
            _animator.pose(*node, frame, _bankAnimation);
        }
    }
    _bankAnimation = frame;
}

void SwoopRace::updateCamera() {
    // Once the bike has left the scene, the camera stays where it was.
    if (!_camera || !_session || _actors.empty() || _actors.front().nodes.empty()) {
        return;
    }
    glm::mat4 eye;
    if (_cameraHook) {
        eye = _cameraHook->absoluteTransform();
    } else {
        // Behind and above the bike, looking down the course.
        const auto &models = _actors.front();
        const auto &root = (models.root ? models.root : models.trackRoot)->absoluteTransform();
        glm::vec3 bike(root[3]);
        glm::vec3 forward(glm::normalize(glm::vec3(root[1])));
        glm::vec3 position = bike - forward * kFallbackChaseDistance + glm::vec3(0.0f, 0.0f, kFallbackChaseHeight);
        glm::quat orientation(glm::quatLookAt(glm::normalize(bike + forward * 10.0f - position), glm::vec3(0.0f, 0.0f, 1.0f)));
        eye = glm::translate(position) * glm::mat4_cast(orientation);
    }
    _camera->cameraSceneNode()->setLocalTransform(eye);
}

void SwoopRace::setCameraProjection(float fovDegrees, float nearClip, float farClip) {
    if (!_camera) {
        return;
    }
    const auto &graphicsOpts = _game.options().graphics;
    float aspect = graphicsOpts.height > 0 ? graphicsOpts.width / static_cast<float>(graphicsOpts.height) : 1.0f;
    _camera->cameraSceneNode()->setPerspectiveProjection(glm::radians(fovDegrees), aspect, nearClip, farClip);
}

void SwoopRace::playMinigameAnimation(const MinigameActor &actor,
                                      const std::string &name,
                                      bool looping,
                                      bool queue,
                                      bool overlay) {
    if (!_session) {
        return;
    }
    size_t index = static_cast<size_t>(&actor - _session->actors().data());
    if (index >= _actors.size()) {
        return;
    }
    for (auto &node : _actors[index].nodes) {
        _animator.play(*node, name, looping, queue, overlay);
    }
}

void SwoopRace::removeMinigameAnimation(const MinigameActor &actor, const std::string &name) {
    if (!_session) {
        return;
    }
    size_t index = static_cast<size_t>(&actor - _session->actors().data());
    if (index >= _actors.size()) {
        return;
    }
    for (auto &node : _actors[index].nodes) {
        _animator.remove(*node, name);
    }
}

void SwoopRace::playMinigameSound(const MinigameActor &actor, const std::string &resRef, float gain) {
    auto clip = _services.resource.audioClips.get(resRef);
    if (!clip) {
        return;
    }
    _services.audio.mixer.play(std::move(clip), AudioType::Sound, minigameSoundGroup(actor.kind == MinigameActorKind::Player), gain);
}

void SwoopRace::onMinigameActorDied(const MinigameActor &actor) {
    if (!_session) {
        return;
    }
    size_t index = static_cast<size_t>(&actor - _session->actors().data());
    if (index >= _actors.size()) {
        return;
    }
    auto &slot = _actors[index];
    // Each model plays its "die" in place of everything else, and the actor
    // leaves the scene when the longest ends, or now if it has none. No
    // animation still queued cuts in.
    float longest = 0.0f;
    for (auto &node : slot.nodes) {
        _animator.forget(*node);
        if (auto die = node->model().getAnimation("die")) {
            node->removeLayers();
            node->playAnimation("die");
            longest = glm::max(longest, die->length());
        }
    }
    slot.removeAfter = longest;
    if (longest <= 0.0f) {
        releaseActor(slot);
    }
}

void SwoopRace::setMinigameCameraClip(float nearClip, float farClip) {
    setCameraProjection(_cameraViewAngle, nearClip, farClip);
}

void SwoopRace::publishSteering(float dt) {
    if (dt <= 0.0f) {
        return;
    }
    _mouseTime += dt;
    if (_mouseTime >= kMouseSampleTime) {
        // Rightward travel reads negative, and steers right.
        const float sensitivity = mouseSensitivity(_game.options().game.mouse.sensitivity);
        _mouseSteering = glm::clamp(-mouseSpeedStrength(_mouseMotion, _mouseTime) * sensitivity / kMouseFullSteering, -1.0f, 1.0f);
        _mouseMotion = 0.0f;
        _mouseTime = 0.0f;
    }
    // The keys steer while the mouse does not move.
    _game.minigameInput().steer = _mouseSteering != 0.0f ? _mouseSteering : static_cast<float>(_keys.horizontal());
}

void SwoopRace::press(int &presses) {
    // The bike does not take a press made while paused.
    if (!_game.isPaused()) {
        ++presses;
    }
}

bool SwoopRace::handle(const input::Event &event) {
    auto &in = _game.minigameInput();
    switch (event.type) {
    case input::EventType::KeyDown:
    case input::EventType::KeyUp: {
        bool down = event.type == input::EventType::KeyDown;
        if (down) {
            _keys.press(event.key.code);
        } else {
            _keys.release(event.key.code);
        }
        switch (event.key.code) {
        case input::KeyCode::Left:
        case input::KeyCode::A:
        case input::KeyCode::Right:
        case input::KeyCode::D:
            return true;
        case input::KeyCode::Space:
            // The gear shift. A held key does not shift again.
            if (down && !event.key.repeat) {
                press(_game.isTSL() ? in.accelerate : in.fire);
            }
            return true;
        case input::KeyCode::Down:
        case input::KeyCode::S:
            // Brake: the jump of the TSL swoop races.
            if (down && !event.key.repeat) {
                press(in.brake);
            }
            return true;
        case input::KeyCode::Escape:
        case input::KeyCode::Pause:
            // Escape pauses the race; it does not leave it.
            if (down && !event.key.repeat) {
                _game.pressPauseKey();
            }
            return true;
        default:
            return false;
        }
    }
    case input::EventType::MouseMotion:
        // The mouse steers in TSL only, and not while paused.
        if (!_game.isTSL()) {
            return false;
        }
        if (!_game.isPaused()) {
            _mouseMotion += event.motion.xrel;
        }
        return true;
    case input::EventType::MouseButtonDown:
    case input::EventType::MouseButtonUp:
        if (event.button.button == input::MouseButton::Right) {
            if (event.button.pressed) {
                press(in.brake);
            }
            return true;
        }
        if (event.button.button != input::MouseButton::Left) {
            return false;
        }
        if (event.button.pressed) {
            press(_game.isTSL() ? in.accelerate : in.fire);
        }
        return true;
    default:
        return false;
    }
}

} // namespace game

} // namespace reone
