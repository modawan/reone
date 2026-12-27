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

#include "reone/game/object/camera/thirdperson.h"

#include <algorithm>
#include <cmath>

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/scene/collision.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/system/framerate.h"

using namespace reone::graphics;
using namespace reone::scene;

namespace reone {

namespace game {

static constexpr float kMinRotationSpeed = 1.0f;
static constexpr float kMaxRotationSpeed = 2.5f;
static constexpr float kRotationAcceleration = 1.0f;
static constexpr float kTargetPadding = 0.05f;

// The world's up axis.
static constexpr glm::vec3 kWorldUp {0.0f, 0.0f, 1.0f};

// Clearance kept around the follow and combat cameras, and the extra lift
// they may take.
static constexpr float kCameraPersonalSpace = 0.35f;
static constexpr float kCameraLiftAllowance = 0.15f;
// Look-at swing: the target is held this far off centre, the swing lets go
// once it lies this close to the view line (metres), and the approach rate
// ramps between these bounds.
static constexpr float kLookAtOffset = 15.0f;
static constexpr float kLookAtRelease = 0.866f;
static constexpr float kSwingRateMin = 2.5f;
static constexpr float kSwingRateMax = 7.5f;
static constexpr float kSwingRateRise = 3.0f;
static constexpr float kSwingRateFall = 5.0f;

// Stiff chase: a camera pushed in by a wall eases back out at this rate, each
// second leaving exp(-rate) of the way, whatever the frame rate; and it
// stands this far short of what it hits.
static constexpr float kStiffChaseReturnRate = 3.5f;
static constexpr float kStiffChaseClearance = 0.001f;

// Wheel zoom: each notch scales the follow camera's distance by two to the
// minus this, within these bounds, and the camera eases to it at this rate.
static constexpr float kZoomStep = 0.25f;
static constexpr float kMinZoom = 0.5f;
static constexpr float kMaxZoom = 2.0f;
static constexpr float kZoomRate = 12.0f;

// Death orbit: heading rate (degrees per second), the distance it closes on,
// the tilt below the level it turns to (degrees), the share of the way that
// heading, tilt, distance and aim height ease in a reference frame, the aim
// height it starts from, and the clearance kept from what the view ray hits.
static constexpr float kDeathOrbitRate = 30.0f;
static constexpr float kDeathOrbitDistance = 3.0f;
static constexpr float kDeathOrbitTilt = 90.0f;
static constexpr float kDeathYawEasing = 0.5f;
static constexpr float kDeathTiltEasing = 0.01f;
static constexpr float kDeathDistanceEasing = 0.5f;
static constexpr float kDeathLiftEasing = 0.01f;
static constexpr float kDeathStartLift = 0.75f;
static constexpr float kDeathClearance = 0.25f;

// The share of the way eased in \p seconds, where \p share is eased in each
// reference frame.
static float deathEasing(float share, float seconds) {
    return 1.0f - std::pow(1.0f - share, seconds / kReferenceFrameTime);
}

// Heading and tilt of a view, in degrees: heading 0 looks along +Y, tilt 0
// straight down, 90 level and 180 straight up. The heading is read from the
// right axis, which stays level whatever the tilt.
static float viewHeading(const glm::quat &orientation) {
    const glm::vec3 right {orientation * glm::vec3(1.0f, 0.0f, 0.0f)};
    return glm::degrees(std::atan2(right.y, right.x));
}

static float viewTilt(const glm::quat &orientation) {
    const glm::vec3 up {orientation * glm::vec3(0.0f, 1.0f, 0.0f)};
    const glm::vec3 back {orientation * glm::vec3(0.0f, 0.0f, 1.0f)};
    return glm::degrees(std::atan2(up.z, back.z));
}

static glm::quat viewOrientation(float heading, float tilt) {
    return glm::angleAxis(glm::radians(heading), glm::vec3(0.0f, 0.0f, 1.0f)) *
           glm::angleAxis(glm::radians(tilt), glm::vec3(1.0f, 0.0f, 0.0f));
}

static float wrapRadians(float angle) {
    angle = std::fmod(angle + glm::pi<float>(), glm::two_pi<float>());
    if (angle < 0.0f) {
        angle += glm::two_pi<float>();
    }
    return angle - glm::pi<float>();
}

void ThirdPersonCamera::load() {
    auto &scene = _services.scene.graphs.get(_sceneName);
    _sceneNode = scene.newCamera();
    _zoom = _game.followCameraZoom();
    resetTilt();
    rebuildProjection();
}

float ThirdPersonCamera::projectionFovy() const {
    return glm::radians(_style.viewAngle);
}

bool ThirdPersonCamera::handle(const input::Event &event) {
    switch (event.type) {
    case input::EventType::KeyDown:
        return handleKeyDown(event.key);
    case input::EventType::KeyUp:
        return handleKeyUp(event.key);
    case input::EventType::MouseButtonDown:
        return handleMouseButtonDown(event.button);
    case input::EventType::MouseButtonUp:
        return handleMouseButtonUp(event.button);
    case input::EventType::MouseMotion:
        return handleMouseMotion(event.motion);
    case input::EventType::MouseWheel:
        return handleMouseWheel(event.wheel);
    default:
        return false;
    }
}

bool ThirdPersonCamera::handleGamepadButtonDown(const input::GamepadButtonEvent &event) {
    return false;
}

bool ThirdPersonCamera::handleGamepadButtonUp(const input::GamepadButtonEvent &event) {
    return false;
}

bool ThirdPersonCamera::handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event) {
    return false;
}

bool ThirdPersonCamera::handleMouseWheel(const input::MouseWheelEvent &event) {
    if (!_game.options().game.wheelZoom || _combat || _deathOrbit) {
        return false;
    }
    const float notches = event.physicalNotchesY();
    if (notches == 0.0f) {
        return false;
    }
    // Rolling the wheel forward brings the camera in.
    const float zoom = glm::clamp(_game.followCameraZoom() * std::exp2(-kZoomStep * notches), kMinZoom, kMaxZoom);
    _game.setFollowCameraZoom(zoom);
    return true;
}

// The scale eases toward the wheel's at a steady rate whatever the frame
// rate, and settles on it once within a thousandth.
bool ThirdPersonCamera::updateZoom(float dt) {
    const float target = _game.followCameraZoom();
    if (_zoom == target) {
        return false;
    }
    _zoom += (target - _zoom) * (1.0f - std::exp(-kZoomRate * dt));
    if (std::abs(target - _zoom) < 0.001f) {
        _zoom = target;
    }
    return true;
}

// The turn keys work whether or not the mouse turns the camera. Either
// look-about key, like the right button, turns the camera with the mouse while
// held, and goes on to the action of play it may be bound to as well; its
// release is taken before any screen (Game::handleInput).
bool ThirdPersonCamera::handleKeyDown(const input::KeyEvent &event) {
    auto &keybinds = _game.options().game.activeKeybinds();

    if (_game.isLookAboutKey(event.code)) {
        _game.setMouseLookHeld(true);
    }
    // TSL's turn keys end the party-target mode.
    if (_game.isTSL() &&
        (keybinds.cameraRotateLeft.check(event.code) || keybinds.cameraRotateRight.check(event.code))) {
        _game.cancelPartyItemTarget();
    }
    if (keybinds.cameraRotateLeft.check(event.code)) {
        if (!event.repeat) {
            _rotateCCW = true;
            _rotateCW = false;
            _rotationSpeed = kMinRotationSpeed;
            return true;
        }
    } else if (keybinds.cameraRotateRight.check(event.code)) {
        if (!event.repeat) {
            _rotateCCW = false;
            _rotateCW = true;
            _rotationSpeed = kMinRotationSpeed;
            return true;
        }
    }

    return false;
}

bool ThirdPersonCamera::handleKeyUp(const input::KeyEvent &event) {
    auto &keybinds = _game.options().game.activeKeybinds();

    if (keybinds.cameraRotateLeft.check(event.code)) {
        _rotateCCW = false;
        return true;
    } else if (keybinds.cameraRotateRight.check(event.code)) {
        _rotateCW = false;
        return true;
    }

    return false;
}

bool ThirdPersonCamera::handleMouseMotion(const input::MouseMotionEvent &event) {
    const bool mouseLook = isMouseLookMode();
    if (mouseLook && event.xrel != 0) {
        releaseLookAt();
    }
    // The camera turns and tilts once a frame by the travel gathered here.
    if (mouseLook) {
        _mouseTurn += static_cast<float>(event.xrel);
    }
    // TSL's reverse option swaps up and down for the tilt.
    const bool reverse {_game.isTSL() && _game.options().game.gameplay.reverseInGameYAxis};
    _mouseRise += static_cast<float>(reverse ? -event.yrel : event.yrel);
    return false;
}

// The right button and the look-about keys share one hold: any press starts it
// and any release ends it. KotOR's right button holds it on every screen, which
// Game::handle sees to.
bool ThirdPersonCamera::handleMouseButtonDown(const input::MouseButtonEvent &event) {
    if (event.button == input::MouseButton::Right) {
        if (_game.isTSL()) {
            _game.setMouseLookHeld(true);
        }
        return true;
    }
    return false;
}

bool ThirdPersonCamera::handleMouseButtonUp(const input::MouseButtonEvent &event) {
    if (event.button == input::MouseButton::Right) {
        if (_game.isTSL()) {
            _game.setMouseLookHeld(false);
        }
        return true;
    }
    return false;
}

void ThirdPersonCamera::update(float dt) {
    Camera::update(dt);

    // Without input the frame's mouse travel goes.
    if (!_takesInput) {
        _mouseTurn = 0.0f;
        _mouseRise = 0.0f;
    }
    if (_deathOrbit) {
        _mouseTurn = 0.0f;
        _mouseRise = 0.0f;
        _placedSinceUpdate = false;
        updateDeathOrbit(dt);
        return;
    }
    if (_combat) {
        _mouseRise = 0.0f;
        updateCombatTurn(dt);
        _placedSinceUpdate = false;
        return;
    }
    const float facingBefore = _facing;
    const float pitchBefore = _viewPitch;
    // The wheel's zoom eases in or out, and the stiff chase camera eases out.
    const bool zoomed = updateZoom(dt);
    if (isStiffChase()) {
        easeStiffChase(dt);
    }
    const bool turnKey {_takesInput && (_rotateCW || _rotateCCW)};
    const float stickTurn = stickTurnInput();
    if (turnKey || stickTurn != 0.0f) {
        releaseLookAt();
    }
    updateMouseTurn(dt);
    updateTilt(dt);
    updateLookAtSwing(dt);
    // Under mouse look a held turn key turns the camera neither way.
    if (turnKey && !isMouseLookMode()) {
        _rotationSpeed += kRotationAcceleration * dt;
        if (_rotationSpeed > kMaxRotationSpeed) {
            _rotationSpeed = kMaxRotationSpeed;
        }
        _facing += (_rotateCCW ? 1.0f : -1.0f) * _rotationSpeed * dt;
        _facing = glm::mod(_facing, glm::two_pi<float>());
    } else if (stickTurn != 0.0f) {
        // The stick turns it as fast as it is tilted, mouse look or not.
        _facing = glm::mod(_facing + stickTurn * kMaxRotationSpeed * dt, glm::two_pi<float>());
    }
    // Placed when the view moved this frame, or when nothing has placed it
    // since the last update, so that it is placed every frame: the dolly
    // distance follows the view angle, and a door that shuts between the
    // camera and the target stops it at once.
    const bool viewMoved = zoomed || isStiffChase() || _dollyZoom || _facing != facingBefore || _viewPitch != pitchBefore;
    if (viewMoved || !_placedSinceUpdate) {
        updateSceneNode();
    }
    _placedSinceUpdate = false;
}

// A held turn key stops the mouse turn. Otherwise a mouse look turns the
// camera by its travel, scaled by the mouse sensitivity, whatever the frame
// rate.
void ThirdPersonCamera::updateMouseTurn(float dt) {
    const float travel = _mouseTurn;
    _mouseTurn = 0.0f;
    if (_rotateCW || _rotateCCW || !isMouseLookMode()) {
        return;
    }
    const float turned = mouseTravelStrength(travel, dt) * mouseSensitivity(_game.options().game.mouse.sensitivity);
    if (turned == 0.0f) {
        return;
    }
    _facing = glm::mod(_facing + glm::radians(turned), glm::two_pi<float>());
}

// Under mouse look the view tilts by the mouse's vertical travel, a sixth of
// the degrees the same travel would turn it.
static constexpr float kTiltPerTurn = 1.0f / 6.0f;
// A level view's pitch.
static constexpr float kLevelPitch = 90.0f;

// The titles' camera styles measure the tilt differently. KotOR's pitch is
// the view's own, from straight down, and its tilt-up limit bounds the
// greater pitches. TSL's view tilts from level, starting at its pitch taken
// as an offset, and its tilt-up limit bounds the smaller pitches.
float ThirdPersonCamera::tiltCentre() const {
    return _game.isTSL() ? kLevelPitch : _style.pitch;
}

float ThirdPersonCamera::tiltSign() const {
    return _game.isTSL() ? 1.0f : -1.0f;
}

// The offset stays between the tilt-up limit, taken upward, and the tilt-down
// limit, on every frame.
void ThirdPersonCamera::clampTilt() {
    _tiltOffset = std::min(_lookDown, std::max(-_lookUp, _tiltOffset));
    _viewPitch = tiltCentre() + tiltSign() * _tiltOffset;
}

void ThirdPersonCamera::resetTilt() {
    _tiltOffset = _game.isTSL() ? _style.pitch : 0.0f;
    _lookUp = _style.tiltUp;
    _lookDown = _style.tiltDown;
    clampTilt();
}

// The free-look limits replace the tilt limits while the mouse looks with
// the left button up and either moves vertically at a speed strength above
// kTiltLimitsMouseStrength or the tilt-up limit is above zero. Otherwise the
// limits come down at kTiltLimitsRate degrees a second. These are TSL's
// figures at kReferenceFrameRate: a frame's travel and three degrees a frame.
static constexpr float kTiltLimitsMouseStrength = 0.05f;
static constexpr float kTiltLimitsRate = 3.0f * kReferenceFrameRate;

void ThirdPersonCamera::updateTiltLimits(bool leftButtonHeld, bool steersBack, float dt) {
    const bool mouseLook = isMouseLookMode();
    const float rise = mouseSpeedStrength(_mouseRise, dt);
    const float step = kTiltLimitsRate * dt;
    if (mouseLook && !leftButtonHeld && (std::abs(rise) > kTiltLimitsMouseStrength || _lookUp > 0.0f)) {
        _lookUp = _style.freeLookUp;
        _lookDown = _style.freeLookDown;
    } else {
        if (_lookUp > _style.tiltUp) {
            _lookUp = std::max(_style.tiltUp, _lookUp - step);
        }
        if (_lookDown > _style.tiltDown) {
            _lookDown = std::max(_style.tiltDown, _lookDown - step);
        }
    }
    // Driving ahead with the mouse centres the view.
    if (mouseLook && leftButtonHeld && !steersBack) {
        if (_lookUp > 0.0f) {
            _lookUp = std::max(0.0f, _lookUp - step);
        }
        if (_lookDown > 0.0f) {
            _lookDown = std::max(0.0f, _lookDown - step);
        }
    }
}

// The view tilts only under mouse look, by the mouse's vertical travel,
// whatever the frame rate: travel toward the bottom of the screen raises the
// pitch.
void ThirdPersonCamera::updateTilt(float dt) {
    const float travel = _mouseRise;
    _mouseRise = 0.0f;
    if (isMouseLookMode()) {
        const float sensitivity = mouseSensitivity(_game.options().game.mouse.sensitivity);
        const float pitchChange = -sensitivity * mouseTravelStrength(travel, dt) * kTiltPerTurn;
        _tiltOffset += tiltSign() * pitchChange;
    }
    clampTilt();
}

// The controller's right stick turns the camera the way it is tilted: a tilt to
// the left is positive, as a turn that way is. In TSL a turn ends the
// party-target mode, as the turn keys do.
float ThirdPersonCamera::stickTurnInput() const {
    const float turn = _takesInput ? -_game.cameraStick().x : 0.0f;
    if (turn != 0.0f && _game.isTSL()) {
        _game.cancelPartyItemTarget();
    }
    return turn;
}

float ThirdPersonCamera::integrateCombatTurn(float input, float dt) {
    return stepKeyboardTurn(_turnVelocity, _turnInput, input, dt);
}

// Held turn keys win, then the stick. Otherwise a mouse look moved this frame
// turns by its travel at once and leaves its speed as a velocity to coast off;
// with neither, the turn brakes. Both follow the mouse whatever the frame rate.
void ThirdPersonCamera::updateCombatTurn(float dt) {
    const float keys {!_takesInput ? 0.0f : (_rotateCCW ? 1.0f : (_rotateCW ? -1.0f : 0.0f))};
    const float input {keys != 0.0f ? keys : stickTurnInput()};
    float turned;
    const float sensitivity = isMouseLookMode() ? mouseSensitivity(_game.options().game.mouse.sensitivity) : 0.0f;
    const float mouse = mouseTravelStrength(_mouseTurn, dt) * sensitivity;
    const float mouseVelocity = mouseSpeedStrength(_mouseTurn, dt) * sensitivity;
    _mouseTurn = 0.0f;
    if (input == 0.0f && mouse != 0.0f) {
        _turnVelocity = mouseVelocity;
        turned = mouse;
    } else {
        turned = integrateCombatTurn(input, dt);
    }
    _facing = glm::mod(_facing + glm::radians(turned), glm::two_pi<float>());
    updateSceneNode();
}

// A camera wanted at a point, seen from another: when the view from there
// toward the camera's clearance round the point, to either side, above or
// below, meets a wall, the camera is pulled in by the deepest the clearance
// reaches past it, never past the point it is seen from, and lifted in
// proportion, short of its clearance under anything above.
glm::vec3 ThirdPersonCamera::clearOfWalls(const glm::vec3 &from, const glm::vec3 &desired) const {
    const float length = glm::distance(desired, from);
    if (length <= 0.0f) {
        return desired;
    }
    glm::vec3 side {glm::cross(from - desired, kWorldUp)};
    side = glm::length(side) > 0.0f ? glm::normalize(side) : glm::vec3(1.0f, 0.0f, 0.0f);
    auto &scene = _services.scene.graphs.get(_sceneName);
    float intrusion = 0.0f;
    bool obstructed = false;
    for (const auto &end : {desired + kCameraPersonalSpace * side, desired - kCameraPersonalSpace * side,
                            desired + kCameraPersonalSpace * kWorldUp, desired - kCameraPersonalSpace * kWorldUp}) {
        Collision collision;
        if (scene.testCameraLine(from, end, collision)) {
            obstructed = true;
            intrusion = std::max(intrusion, glm::distance(collision.intersection, end));
        }
    }
    if (!obstructed) {
        return desired;
    }
    intrusion = std::min(intrusion, length);
    const glm::vec3 pulled {desired - (desired - from) / length * intrusion};
    float lift = (intrusion / length) * (kCameraPersonalSpace + kCameraLiftAllowance);
    Collision above;
    if (lift > 0.0f && scene.testCameraLine(pulled, pulled + kWorldUp * (lift + kCameraPersonalSpace), above)) {
        lift = std::max(0.0f, glm::distance(pulled, above.intersection) - kCameraPersonalSpace);
    }
    return pulled + kWorldUp * lift;
}

// The combat camera sits the style distance behind the target at the style
// height, pitched by the style, kept clear of walls as seen from the eye.
void ThirdPersonCamera::updateCombatSceneNode() {
    const glm::vec3 dir {glm::sin(_facing), -glm::cos(_facing), 0.0f};
    glm::vec3 desired {_targetPosition + _style.distance * dir};
    desired.z += _style.height;
    const glm::vec3 cameraPos {clearOfWalls(_eyePosition, desired)};

    // Pitch 90 looks level; lower values look down.
    const float tilt = glm::radians(90.0f - _style.pitch);
    const glm::vec3 forward {glm::normalize(-dir * glm::cos(tilt) - kWorldUp * glm::sin(tilt))};
    glm::mat4 transform {1.0f};
    transform *= glm::translate(cameraPos);
    transform *= glm::mat4_cast(glm::quatLookAt(forward, kWorldUp));
    _sceneNode->setLocalTransform(std::move(transform));
}

void ThirdPersonCamera::updateSceneNode() {
    // The death orbit alone places the camera.
    if (_deathOrbit) {
        return;
    }
    _placedSinceUpdate = true;
    if (_combat) {
        updateCombatSceneNode();
        return;
    }

    glm::vec3 targetPos;
    glm::vec3 cameraPos;
    followLine(targetPos, cameraPos);

    if (!isStiffChase()) {
        _pushedDistance.reset();
        cameraPos = clearOfWalls(targetPos, cameraPos);
    } else {
        // The stiff chase camera keeps where a wall pushed it, and a wall
        // between it and the target pushes it in at once.
        const float length = glm::distance(targetPos, cameraPos);
        if (length > 0.0f) {
            const glm::vec3 along {(cameraPos - targetPos) / length};
            const float standing = _pushedDistance.value_or(length);
            Collision collision;
            auto &scene = _services.scene.graphs.get(_sceneName);
            if (scene.testCameraLine(targetPos, targetPos + along * standing, collision)) {
                _pushedDistance = std::max(0.0f, glm::distance(targetPos, collision.intersection) - kStiffChaseClearance);
            }
            if (_pushedDistance) {
                cameraPos = targetPos + along * *_pushedDistance;
            }
        }
        // Where it stands, it keeps its clearance as the follow camera does.
        cameraPos = clearOfWalls(targetPos, cameraPos);
    }

    // The view faces the way the camera faces the target, at the view pitch.
    glm::quat orientation(viewOrientation(glm::degrees(_facing), _viewPitch));

    glm::mat4 transform(1.0f);
    transform *= glm::translate(cameraPos);
    transform *= glm::mat4_cast(orientation);
    _sceneNode->setLocalTransform(std::move(transform));
}

void ThirdPersonCamera::followLine(glm::vec3 &from, glm::vec3 &to) const {
    const glm::vec3 dir(
        glm::sin(_facing),
        -glm::cos(_facing),
        0.0f);

    from = _targetPosition + kTargetPadding * dir;

    // The dolly zoom keeps the subject's size: the style distance scaled by
    // the tangent of the style's half angle over the current half angle.
    const float distance = _dollyZoom
                               ? _style.distance * std::tan(glm::radians(_style.viewAngle) * 0.5f) / std::tan(glm::radians(viewAngle()) * 0.5f)
                               : _style.distance;
    // The wheel's zoom scales the camera's offset from the target, so the
    // target stays where it is in the view.
    to = _targetPosition + _zoom * (distance * dir + glm::vec3(0.0f, 0.0f, _style.height));
}

bool ThirdPersonCamera::isStiffChase() const {
    return _game.cameraMode() == Game::kStiffChaseCameraMode;
}

// The camera closes on its own distance at a steady rate, but stops short of
// the first wall between where it stands and there. Once it would come within
// a millimetre of its own distance with nothing in the way, it stands there.
void ThirdPersonCamera::easeStiffChase(float dt) {
    if (!_pushedDistance) {
        return;
    }
    glm::vec3 from;
    glm::vec3 to;
    followLine(from, to);
    const float length = glm::distance(from, to);
    if (length <= 0.0f) {
        _pushedDistance.reset();
        return;
    }
    // A camera whose own distance has come in to where it stands is no
    // longer held in.
    const float standing = *_pushedDistance;
    if (standing >= length) {
        _pushedDistance.reset();
        return;
    }
    const glm::vec3 along {(to - from) / length};
    float eased = standing + (length - standing) * (1.0f - std::exp(-kStiffChaseReturnRate * dt));
    Collision collision;
    auto &scene = _services.scene.graphs.get(_sceneName);
    if (scene.testCameraLine(from + along * standing, to, collision)) {
        eased = std::min(eased, std::max(0.0f, glm::distance(from, collision.intersection) - kStiffChaseClearance));
    } else if (eased >= length - kStiffChaseClearance) {
        _pushedDistance.reset();
        return;
    }
    _pushedDistance = eased;
}

// In TSL stopping the camera also ends the mouse-look hold.
void ThirdPersonCamera::stopMovement() {
    _rotateCCW = false;
    _rotateCW = false;
    if (_game.isTSL()) {
        _game.setMouseLookHeld(false);
    }
}

bool ThirdPersonCamera::isMouseLookMode() const {
    return _game.isMouseLookHeld() != _game.mouseLook();
}

void ThirdPersonCamera::setTargetPosition(glm::vec3 position) {
    _targetPosition = std::move(position);
    updateSceneNode();
}

void ThirdPersonCamera::setFacing(float facing) {
    _facing = facing;
    updateSceneNode();
}

bool ThirdPersonCamera::setDollyZoom(bool enabled) {
    if (enabled && _combat) {
        return false;
    }
    _dollyZoom = enabled;
    updateSceneNode();
    return true;
}

// A new style keeps the tilt and sets the tilt limits, which hold the tilt
// at once.
void ThirdPersonCamera::setStyle(CameraStyle style) {
    _style = std::move(style);
    _lookUp = _style.tiltUp;
    _lookDown = _style.tiltDown;
    clampTilt();
    // A new style sets its own view angle.
    _viewAngleOverride.reset();
    rebuildProjection();
    updateSceneNode();
}

void ThirdPersonCamera::setLookAtTarget(const std::shared_ptr<Object> &target) {
    // The combat camera does not swing.
    if (_combat) {
        return;
    }
    _lookAtTarget = RuntimeObjectRef<Object>(target);
}

// Turning by hand lets go of the target, and the view takes the facing it was swinging to.
void ThirdPersonCamera::releaseLookAt() {
    if (!_lookAtTarget.resolve() && !_swinging) {
        return;
    }
    _lookAtTarget.reset();
    if (_swinging) {
        _facing = _desiredFacing;
        _swinging = false;
        updateSceneNode();
    }
}

// The desired facing aims 15 degrees past the target, on the side it is on,
// and the view closes on it at a rate that rises while the camera is more
// than a metre from its desired spot and falls once it is within one.
void ThirdPersonCamera::updateLookAtSwing(float dt) {
    bool swinging = false;
    if (auto target = _lookAtTarget.resolve()) {
        const glm::vec3 toTarget {target->position() - _targetPosition};
        const glm::vec2 forward {-std::sin(_desiredFacing), std::cos(_desiredFacing)};
        const float lateral = glm::dot(glm::vec2(toTarget), glm::vec2(-forward.y, forward.x));
        const float offset = lateral < 0.0f ? -kLookAtOffset : kLookAtOffset;
        if (std::abs(lateral) < kLookAtRelease) {
            _lookAtTarget.reset();
        }
        _desiredFacing = std::atan2(-toTarget.x, toTarget.y) - glm::radians(offset);
        swinging = true;
    } else {
        _lookAtTarget.reset();
    }
    if (!swinging) {
        // Without a target the view holds its desired facing.
        if (_swinging) {
            _facing = glm::mod(_desiredFacing, glm::two_pi<float>());
        }
        _swinging = false;
        _swingRate = 0.0f;
        _desiredFacing = _facing;
        return;
    }
    _swinging = true;
    const float delta = wrapRadians(_desiredFacing - _facing);
    const float chord = 2.0f * _style.distance * std::sin(std::abs(delta) / 2.0f);
    if (chord * chord > 1.0f) {
        _swingRate += kSwingRateRise * dt;
    }
    if (chord * chord < 1.0f) {
        _swingRate -= kSwingRateFall * dt;
    }
    _swingRate = std::min(std::max(_swingRate, kSwingRateMin), kSwingRateMax);
    _facing = glm::mod(_facing + delta * _swingRate * dt, glm::two_pi<float>());
}

void ThirdPersonCamera::setCombat(bool combat) {
    if (combat) {
        _lookAtTarget.reset();
        _swinging = false;
    }
    _combat = combat;
    _turnVelocity = 0.0f;
    _turnInput = 0.0f;
    _mouseTurn = 0.0f;
    updateSceneNode();
}

void ThirdPersonCamera::resetCombatTurn() {
    _turnVelocity = 0.0f;
    _turnInput = 0.0f;
    _mouseTurn = 0.0f;
}

void ThirdPersonCamera::setCombatAnchor(glm::vec3 base, glm::vec3 eye) {
    _eyePosition = std::move(eye);
    setTargetPosition(std::move(base));
}

void ThirdPersonCamera::faceAlong(const glm::vec3 &from, const glm::vec3 &to) {
    // The camera sits behind "from" and looks toward "to".
    const glm::vec2 behind {glm::vec2(from) - glm::vec2(to)};
    setFacing(glm::mod(std::atan2(behind.x, -behind.y), glm::two_pi<float>()));
}

void ThirdPersonCamera::startDeathOrbit(const std::shared_ptr<Object> &target, const glm::mat4 &view) {
    _rotateCCW = false;
    _rotateCW = false;
    _lookAtTarget.reset();
    _swinging = false;
    _deathOrbit = true;
    _deathTarget = RuntimeObjectRef<Object>(target);
    _deathPosition = glm::vec3(view[3]);
    _deathOrientation = glm::quat_cast(glm::mat3(view));
    // The orbit starts on the heading from the camera to the body.
    glm::vec3 toTarget {target->position() - _deathPosition};
    _deathYaw = toTarget.x == 0.0f && toTarget.y == 0.0f
                    ? 0.0f
                    : glm::degrees(std::atan2(-toTarget.x, toTarget.y));
    _deathLift = kDeathStartLift;
}

// Each reference frame eases the view by a fixed share toward the orbit:
// half-way to its heading and distance, a hundredth of the way to looking
// straight down and to aiming at the body itself. The heading turns with the
// world, which the sequel's gameover panel slows; the easing does not slow.
// The distance is kept from the aim point, and is longer by as much of that
// point's height over the body as lies along the view. The view ray from the
// aim point keeps a quarter metre off whatever it hits.
void ThirdPersonCamera::updateDeathOrbit(float dt) {
    auto target = _deathTarget.resolve();
    if (!target) {
        return;
    }

    const float seconds = dt / _game.deathTimeScale();
    const glm::vec3 body {target->position()};
    const float distance = glm::distance(body + glm::vec3(0.0f, 0.0f, _deathLift), _deathPosition);
    _deathLift += (0.0f - _deathLift) * deathEasing(kDeathLiftEasing, seconds);
    _deathYaw = std::fmod(_deathYaw + dt * kDeathOrbitRate, 360.0f);

    // The view turns the short way to the orbit's heading. Straight down is
    // tilt 0.
    const float heading = viewHeading(_deathOrientation);
    const float turn = std::remainder(_deathYaw - heading, 360.0f);
    const float tilt = viewTilt(_deathOrientation);
    const float tiltGoal = 90.0f - kDeathOrbitTilt;
    _deathOrientation = viewOrientation(heading + turn * deathEasing(kDeathYawEasing, seconds),
                                        tilt + (tiltGoal - tilt) * deathEasing(kDeathTiltEasing, seconds));

    const glm::vec3 anchor {body + glm::vec3(0.0f, 0.0f, _deathLift)};
    const glm::vec3 back {_deathOrientation * glm::vec3(0.0f, 0.0f, 1.0f)};
    const float reachGoal = kDeathOrbitDistance + _deathLift * back.z;
    const float reach = distance + (reachGoal - distance) * deathEasing(kDeathDistanceEasing, seconds);
    glm::vec3 placed {anchor + back * reach};

    Collision collision;
    auto &scene = _services.scene.graphs.get(_sceneName);
    if (scene.testCameraLine(anchor, placed + back * kDeathClearance, collision)) {
        placed = collision.intersection + collision.normal * kDeathClearance;
    }
    _deathPosition = placed;

    glm::mat4 transform {1.0f};
    transform *= glm::translate(placed);
    transform *= glm::mat4_cast(_deathOrientation);
    _sceneNode->setLocalTransform(std::move(transform));
}

} // namespace game

} // namespace reone
