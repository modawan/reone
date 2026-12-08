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

#pragma once

#include "reone/input/event.h"

#include "../../camerastyle.h"
#include "../../runtimeref.h"
#include "../camera.h"

namespace reone {

namespace game {

class Creature;

class FirstPersonCamera : public Camera {
public:
    FirstPersonCamera(
        uint32_t id,
        float fovy,
        std::string sceneName,
        Game &game,
        ServicesView &services) :
        Camera(
            id,
            std::move(sceneName),
            game,
            services),
        _fovy(fovy) {
    }

    void load();

    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void stopMovement() override;

    void setPosition(const glm::vec3 &position);
    void setFacing(float facing) override;
    void setLookAt(const glm::vec3 &target);

    const glm::vec3 &position() const { return _position; }
    float pitch() const { return _pitch; }

    /**
     * Free-look: look from the creature's head, turning the creature itself
     * and pitching within the style's limits; the creature stands still.
     */
    void attach(const std::shared_ptr<Creature> &creature, const CameraStyle &style);
    void detach();
    bool isAttached() const;
    bool isAttachedTo(const Creature &creature) const;

private:
    enum class MovementDirection {
        None,
        Right,
        Left,
        Forward,
        Back,
        Up,
        Down
    };

    float _fovy;

    glm::vec3 _position {0.0f};
    float _pitch {0.0f};
    float _multiplier {1.0f};
    MovementDirection _moveDir {MovementDirection::None};

    RuntimeObjectRef<Creature> _attached;
    CameraStyle _style;
    float _lookPitch {0.0f}; /**< degrees above the horizontal */
    float _mouseX {0.0f};
    float _mouseY {0.0f};
    float _mouseTilt {0.0f};
    bool _turnLeft {false};
    bool _turnRight {false};
    float _turnVelocity {0.0f};
    float _turnInput {0.0f};
    bool _pitchUp {false};
    bool _pitchDown {false};
    float _tiltVelocity {0.0f};
    float _tiltInput {0.0f};

    bool handleAttached(const input::Event &event);
    void updateAttached(Creature &creature, float dt);

    bool handleGamepadButtonDown(const input::GamepadButtonEvent &event);
    bool handleGamepadButtonUp(const input::GamepadButtonEvent &event);
    bool handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event);
    bool handleMouseMotion(const input::MouseMotionEvent &event);
    bool handleKeyDown(const input::KeyEvent &event);
    bool handleKeyUp(const input::KeyEvent &event);

    void updateSceneNode();
    float projectionFovy() const override;
};

} // namespace game

} // namespace reone
