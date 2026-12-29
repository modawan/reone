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

#include "reone/scene/lookat.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "glm/gtx/quaternion.hpp"

#include "reone/scene/clipplayer.h"

namespace reone {

namespace scene {

// How long a bone let go takes to turn to rest, and to ease into its animated
// pose.
static constexpr float kLookAtBlendTime = 0.25f;
static constexpr float kMaxLookAtArc = 89.0f;
// Shorter than this, a direction to look along has no length.
static constexpr float kMinLookLength = 1e-4f;

LookAt::LookAt(float arcH, float arcV, bool returnViaRest, float seconds, const glm::quat &rotation, const glm::vec3 &point) :
    _arcH(std::min(kMaxLookAtArc, std::abs(arcH))),
    _arcV(std::min(kMaxLookAtArc, std::abs(arcV))),
    _returnViaRest(returnViaRest),
    _seconds(seconds),
    _rotation(rotation),
    _point(point) {
}

void LookAt::aim(const glm::vec3 &point) {
    if (!_returning) {
        _point = point;
    }
}

void LookAt::release() {
    if (_returning) {
        return;
    }
    _returning = true;
    _returnTime = 0.0f;
    _returnFrom = _rotation;
}

// The look turns the bone; it keeps the bone's place and size.
NodePose LookAt::held(const NodePose &shown) const {
    return {.translation = shown.translation, .rotation = _rotation, .scale = shown.scale};
}

// The bone's rotation becomes a yaw toward the point, then a pitch toward it,
// each held within its arc. The yaw is the level turn from where the bone, as
// the look last held it, faces to where the point lies, and the pitch the
// point's height. A point on the bone itself gives no direction. A bone facing
// straight up or down, or a point straight above or below, gives no level turn.
std::optional<LookAt::Aim> LookAt::aimFrom(const glm::mat4 &parent, const NodePose &shown) const {
    const glm::mat4 world {parent * held(shown).transform()};
    const glm::vec3 toPoint {_point - glm::vec3 {world[3]}};
    if (glm::length(toPoint) <= kMinLookLength) {
        return std::nullopt;
    }
    const glm::vec3 forward {world * glm::vec4 {0.0f, 1.0f, 0.0f, 0.0f}};
    const glm::vec3 direction {glm::normalize(toPoint)};
    const glm::vec3 levelForward {forward.x, forward.y, 0.0f};
    const glm::vec3 levelDirection {direction.x, direction.y, 0.0f};
    const glm::quat arc = glm::length(levelForward) > kMinLookLength && glm::length(levelDirection) > kMinLookLength
                              ? glm::rotation(glm::normalize(levelForward), glm::normalize(levelDirection))
                              : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 facing {(arc * _rotation) * glm::vec3 {0.0f, 1.0f, 0.0f}};
    const float yaw = glm::degrees(std::atan2(-facing.x, facing.y));
    const float pitch = glm::degrees(std::asin(glm::clamp(direction.z, -1.0f, 1.0f)));
    const float clampedYaw = glm::clamp(yaw, -_arcH, _arcH);
    const float clampedPitch = glm::clamp(pitch, -_arcV, _arcV);
    return Aim {.rotation = glm::angleAxis(glm::radians(clampedYaw), glm::vec3(0.0f, 0.0f, 1.0f)) *
                            glm::angleAxis(glm::radians(clampedPitch), glm::vec3(1.0f, 0.0f, 0.0f)),
                .beyond = std::abs(yaw - clampedYaw)};
}

// The bone closes the gap to the point over the look's time constant, so it
// turns at the same pace at any frame rate.
NodePose LookAt::turn(float dt, const NodePose &shown, const glm::mat4 &parent) {
    if (_returning) {
        // A look that returns via rest first turns the bone back to rest. The
        // bone then eases from where the look left it into its animated pose,
        // and is let go.
        _returnTime += dt;
        const glm::quat rest {1.0f, 0.0f, 0.0f, 0.0f};
        const float turnTime = _returnViaRest ? kLookAtBlendTime : 0.0f;
        float letGo = 0.0f;
        if (_returnTime < turnTime) {
            _rotation = glm::slerp(_returnFrom, rest, _returnTime / turnTime);
        } else {
            letGo = std::min(1.0f, (_returnTime - turnTime) / kLookAtBlendTime);
            _rotation = glm::slerp(_returnViaRest ? rest : _returnFrom, shown.rotation, letGo);
        }
        _over = letGo >= 1.0f;
        return held(shown);
    }
    const auto aim = aimFrom(parent, shown);
    const auto hungAt = std::exchange(_hungAt, parent);
    if (!aim) {
        return held(shown);
    }
    // As the body turns or walks on, the head goes on facing the way it did,
    // rather than along with the body. One behind the body can be on its other
    // side at once, and the head then turns round to that.
    if (const auto before = hungAt ? aimFrom(*hungAt, shown) : std::nullopt; before && (before->beyond == 0.0f || aim->beyond == 0.0f)) {
        _rotation = glm::normalize(aim->rotation * glm::inverse(before->rotation) * _rotation);
    }
    _rotation = glm::slerp(_rotation, aim->rotation, 1.0f - std::exp(-dt / _seconds));
    return held(shown);
}

} // namespace scene

} // namespace reone
