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

#include "reone/scene/node/emitter.h"

#include "reone/graphics/di/services.h"
#include "reone/graphics/particles.h"
#include "reone/graphics/texture.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/particleutil.h"
#include "reone/scene/render/pass.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

void EmitterSceneNode::init() {
    // The model's own values are taken as an animation's keys are.
    for (ControllerType type : kAnimatedFloats) {
        float value;
        if (_modelNode.floatValueAtTime(type, 0.0f, value)) {
            setAnimatedFloat(type, value);
        }
    }
    for (ControllerType type : kAnimatedVectors) {
        glm::vec3 value;
        if (_modelNode.vectorValueAtTime(type, 0.0f, value)) {
            setAnimatedValue(type, value);
        }
    }
    _modelNode.floatValueAtTime(ControllerTypes::mass, 0.0f, _mass);
}

float *EmitterSceneNode::animatedFloatMember(ControllerType type) {
    switch (type) {
    case ControllerTypes::birthrate:
        return &_birthrate;
    case ControllerTypes::randomBirthRate:
        return &_randomBirthrate;
    case ControllerTypes::lifeExp:
        return &_lifeExpectancy;
    case ControllerTypes::xSize:
        return &_size.x;
    case ControllerTypes::ySize:
        return &_size.y;
    case ControllerTypes::fps:
        return &_fps;
    case ControllerTypes::spread:
        return &_spread;
    case ControllerTypes::velocity:
        return &_velocity;
    case ControllerTypes::randVel:
        return &_randomVelocity;
    case ControllerTypes::grav:
        return &_grav;
    case ControllerTypes::sizeStart:
        return &_particleSize.start;
    case ControllerTypes::sizeMid:
        return &_particleSize.mid;
    case ControllerTypes::sizeEnd:
        return &_particleSize.end;
    case ControllerTypes::alphaStart:
        return &_alpha.start;
    case ControllerTypes::alphaMid:
        return &_alpha.mid;
    case ControllerTypes::alphaEnd:
        return &_alpha.end;
    case ControllerTypes::percentStart:
        return &_percentStart;
    case ControllerTypes::percentMid:
        return &_percentMid;
    case ControllerTypes::percentEnd:
        return &_percentEnd;
    case ControllerTypes::blurLength:
        return &_blurLength;
    case ControllerTypes::lightingDelay:
        return &_lightningDelay;
    case ControllerTypes::lightingRadius:
        return &_lightningRadius;
    case ControllerTypes::lightingScale:
        return &_lightningScale;
    default:
        return nullptr;
    }
}

const float *EmitterSceneNode::animatedFloatMember(ControllerType type) const {
    return const_cast<EmitterSceneNode *>(this)->animatedFloatMember(type);
}

glm::vec3 *EmitterSceneNode::animatedVectorMember(ControllerType type) {
    switch (type) {
    case ControllerTypes::colorStart:
        return &_color.start;
    case ControllerTypes::colorMid:
        return &_color.mid;
    case ControllerTypes::colorEnd:
        return &_color.end;
    default:
        return nullptr;
    }
}

const glm::vec3 *EmitterSceneNode::animatedVectorMember(ControllerType type) const {
    return const_cast<EmitterSceneNode *>(this)->animatedVectorMember(type);
}

float EmitterSceneNode::animatedFloat(ControllerType type) const {
    switch (type) {
    case ControllerTypes::frameStart:
        return static_cast<float>(_frameStart);
    case ControllerTypes::frameEnd:
        return static_cast<float>(_frameEnd);
    case ControllerTypes::lightingSubDiv:
        return static_cast<float>(_lightningSubDiv);
    default: {
        auto member = animatedFloatMember(type);
        return member ? *member : 0.0f;
    }
    }
}

void EmitterSceneNode::setAnimatedFloat(ControllerType type, float value) {
    switch (type) {
    case ControllerTypes::birthrate:
        setBirthrate(value);
        break;
    case ControllerTypes::frameStart:
        _frameStart = static_cast<int>(value);
        break;
    case ControllerTypes::frameEnd:
        _frameEnd = static_cast<int>(value);
        break;
    case ControllerTypes::lightingSubDiv:
        // A bolt is never cut into fewer than one segment.
        _lightningSubDiv = std::max(0, static_cast<int>(value));
        break;
    default:
        if (auto member = animatedFloatMember(type)) {
            *member = value;
        }
        break;
    }
}

glm::vec3 EmitterSceneNode::animatedValue(ControllerType type) const {
    const auto vector = animatedVectorMember(type);
    return vector ? *vector : glm::vec3(animatedFloat(type), 0.0f, 0.0f);
}

void EmitterSceneNode::setAnimatedValue(ControllerType type, const glm::vec3 &value) {
    if (auto vector = animatedVectorMember(type)) {
        *vector = value;
    } else {
        setAnimatedFloat(type, value.x);
    }
}

void EmitterSceneNode::update(float dt) {
    removeExpiredParticles();
    spawnParticles(dt);
    // A bolt stays as it was laid out until the next one.
    const auto &emitter = *_modelNode.emitter();
    if (emitter.updateMode != ModelNode::Emitter::UpdateMode::Lightning) {
        const auto wind = placeInWind();
        for (auto &particle : _particles) {
            updateParticle(particle, dt, wind);
        }
    }
}

void EmitterSceneNode::removeExpiredParticles() {
    if (!livesForever()) {
        std::erase_if(_particles, [this](const Particle &particle) { return isExpired(particle); });
    }
}

void EmitterSceneNode::spawnParticles(float dt) {
    std::shared_ptr<ModelNode::Emitter> emitter(_modelNode.emitter());
    switch (emitter->updateMode) {
    case ModelNode::Emitter::UpdateMode::Fountain:
        if (_birthrate != 0.0f) {
            _particleAccumulator += dt;
            if (_particleAccumulator >= _birthInterval) {
                int count = fountainSpawnCount(_particleAccumulator);
                for (int i = 0; i < count; ++i) {
                    spawnParticle();
                }
                _particleAccumulator = 0.0f;
            }
        }
        break;
    case ModelNode::Emitter::UpdateMode::Single:
        if (!_spawned || (_particles.empty() && emitter->loop)) {
            spawnParticle();
            _spawned = true;
        }
        break;
    case ModelNode::Emitter::UpdateMode::Lightning:
        _birthTimer.update(dt);
        if (_birthTimer.elapsed()) {
            spawnLightningParticles();
            _birthTimer.reset(_lightningDelay);
        }
        break;
    case ModelNode::Emitter::UpdateMode::Explosion:
        for (; _detonations > 0; --_detonations) {
            const int count = static_cast<int>(_birthrate);
            for (int i = 0; i < count; ++i) {
                spawnParticle();
            }
        }
        break;
    default:
        break;
    }
}

void EmitterSceneNode::spawnParticle() {
    auto &particle = _particles.emplace_back();
    updateLook(particle);
    restartParticle(particle);
}

glm::vec3 EmitterSceneNode::randomBirthplace() {
    // The sizes are in centimetres.
    const float halfW = 0.005f * _size.x;
    const float halfH = 0.005f * _size.y;
    // Braces take the random numbers in order, which parentheses leave to the compiler.
    return glm::vec3 {_random.nextFloat(-halfW, halfW), _random.nextFloat(-halfH, halfH), 0.0f};
}

// Puts a particle back at its birth, but for its look, which follows at its
// next update.
void EmitterSceneNode::restartParticle(Particle &particle) {
    particle.lifetime = 0.0f;
    particle.position = randomBirthplace();

    const float halfSpread = 0.5f * _spread;
    const float angle1 = _random.nextFloat(-halfSpread, halfSpread);
    const float angle2 = _random.nextFloat(-halfSpread, halfSpread);
    const glm::vec3 dir(glm::sin(angle1), glm::sin(angle2), glm::cos(angle1) * glm::cos(angle2));
    particle.velocity = (_velocity + _random.nextFloat(0.0f, _randomVelocity)) * dir;

    particle.frame = _frameStart;
    if (_fps > 0.0f) {
        particle.animLength = (_frameEnd - _frameStart + 1) / _fps;
    }
}

int EmitterSceneNode::fountainSpawnCount(float elapsed) {
    float effectiveRate = _birthrate;
    int randomRange = static_cast<int>(glm::round(_randomBirthrate));
    if (randomRange > 0) {
        bool add = _random.nextInt(0, 1) != 0;
        int variation = _random.nextInt(0, randomRange - 1);
        effectiveRate += add ? variation : -variation;
        effectiveRate = glm::max(0.0f, effectiveRate);
    }

    int divisor = static_cast<int>(effectiveRate) + 1;
    return divisor > 0 ? static_cast<int>(elapsed * effectiveRate) % divisor : 0;
}

void EmitterSceneNode::prewarmContinuousParticles() {
    auto emitter = _modelNode.emitter();
    if (!emitter || emitter->updateMode != ModelNode::Emitter::UpdateMode::Fountain) {
        return;
    }
    if (_birthrate <= 0.0f || _lifeExpectancy <= 0.0f) {
        return;
    }

    // Take the phase where a particle is born exactly as the scene opens. The
    // ones still alive behind it are then those emitted one, two, three birth
    // intervals ago, up to the last whose age is still short of the life
    // expectancy: ceil(birthrate * lifeExpectancy) of them.
    int emissionSlots = static_cast<int>(glm::ceil(_birthrate * _lifeExpectancy));
    const auto wind = placeInWind();
    for (int i = 0; i < emissionSlots; ++i) {
        int count = fountainSpawnCount(_birthInterval);
        for (int j = 0; j < count; ++j) {
            spawnParticle();
            // Age by whole birth intervals, not by an even share of the
            // lifetime: the two agree only when birthrate times life
            // expectancy is a whole number, and elsewhere an even share
            // invents ages the authored cadence could never have produced.
            updateParticle(_particles.back(), i * _birthInterval, wind);
        }
    }

    // The next birth is a full interval away, so the field this leaves behind
    // is not immediately followed by an extra particle.
    _particleAccumulator = 0.0f;
}

void EmitterSceneNode::spawnLightningParticles() {
    // Ensure there is a reference node directly under this emitter
    const auto &below = _modelNode.children();
    const auto ref = std::ranges::find_if(below, [](const auto &node) { return node->isDummy(); });
    if (ref == below.end()) {
        return;
    }

    glm::vec3 origin(randomBirthplace());
    glm::vec3 emitterSpaceRefPos(_model.nodeTransformOnParent((*ref)->index())[3]);
    glm::vec3 refToOrigin(emitterSpaceRefPos - origin);
    float distance = glm::abs(refToOrigin.z);
    float segmentLength = distance / static_cast<float>(_lightningSubDiv + 1);
    float halfRadius = 0.5f * _lightningRadius;

    std::vector<std::pair<glm::vec3, glm::vec3>> segments;
    segments.resize(_lightningSubDiv + 1);
    segments[0].first = origin;
    for (int i = 1; i < _lightningSubDiv + 1; ++i) {
        glm::vec3 dir(glm::normalize(emitterSpaceRefPos - segments[i - 1].first));
        glm::vec3 offset {
            _random.nextFloat(-halfRadius, halfRadius),
            _random.nextFloat(-halfRadius, halfRadius),
            0.0f};
        segments[i - 1].second = segments[i - 1].first + segmentLength * dir + offset;
        segments[i].first = segments[i - 1].second;
    }
    segments[_lightningSubDiv].second = emitterSpaceRefPos;

    // A new bolt takes the place of the last.
    _particles.clear();
    const glm::mat4 toWorld {absoluteTransform()};
    for (const auto &[start, end] : segments) {
        const glm::vec3 endToStart(end - start);
        auto &particle = _particles.emplace_back();
        particle.position = 0.5f * (start + end);
        particle.dir = toWorld * glm::vec4(glm::normalize(endToStart), 0.0f);
        particle.size = glm::vec2(_lightningScale, glm::length(endToStart));
    }
}

void EmitterSceneNode::detonate() {
    if (_modelNode.emitter()->updateMode == ModelNode::Emitter::UpdateMode::Explosion) {
        ++_detonations;
    }
}

void EmitterSceneNode::rearmSingle() {
    if (_modelNode.emitter()->updateMode != ModelNode::Emitter::UpdateMode::Single) {
        return;
    }
    if (_particles.empty()) {
        _spawned = false;
    } else {
        restartParticle(_particles.front());
    }
}

// Takes a place on an emitter into the world, by the emitter's transform.
static glm::vec3 placedBy(const glm::mat4 &emitter, const glm::vec3 &at) {
    return glm::vec3(emitter[0] * at.x + emitter[1] * at.y + emitter[2] * at.z + emitter[3]);
}

glm::vec3 EmitterSceneNode::positionInWorld(const Particle &particle) const {
    return placedBy(absoluteTransform(), particle.position);
}

std::optional<EmitterSceneNode::Place> EmitterSceneNode::placeInWind() const {
    if (!_modelNode.emitter()->affectedByWind) {
        return std::nullopt;
    }
    return Place {.toWorld = absoluteTransform(), .toLocal = absoluteTransformInverse()};
}

void EmitterSceneNode::updateParticle(Particle &particle, float dt, const std::optional<Place> &inWind) const {
    if (!livesForever()) {
        particle.lifetime = glm::min(particle.lifetime + dt, _lifeExpectancy);
        // One that dies is drawn once more as it last was.
        if (isExpired(particle)) {
            return;
        }
    } else if (particle.lifetime == particle.animLength) {
        particle.lifetime = 0.0f;
    } else {
        particle.lifetime = glm::min(particle.lifetime + dt, particle.animLength);
    }

    glm::vec3 wind(0.0f);
    if (inWind) {
        wind = inWind->toLocal * glm::vec4(graph().windAt(placedBy(inWind->toWorld, particle.position)), 0.0f);
    }
    particle.position += particle.velocity * dt;
    particle.position += wind * dt;

    updateLook(particle);
}

void EmitterSceneNode::updateLook(Particle &particle) const {
    const float duration = livesForever() ? particle.animLength : _lifeExpectancy;
    const float factor = duration > 0.0f ? particle.lifetime / duration : 0.0f;

    // A zero authored frame rate is a static atlas selection in Odyssey. It
    // does not mean that the frame range should be spread over particle life.
    particle.frame = _frameStart;
    if (particle.animLength > 0.0f) {
        particle.frame = static_cast<int>(glm::ceil(_frameStart + factor * (_frameEnd - _frameStart)));
    }
    particle.size = glm::vec2(valueAt(factor, _particleSize));
    particle.color = valueAt(factor, _color);
    particle.alpha = valueAt(factor, _alpha);
}

void EmitterSceneNode::render(IRenderPass &pass) const {
    if (_particles.empty()) {
        return;
    }
    const auto &cameraNode = graph().camera()->get();
    const auto camera = cameraNode.camera();
    const auto &view = camera->view();
    const Eye eye {.origin = cameraNode.origin(),
                   .right = {view[0][0], view[1][0], view[2][0]},
                   .up = {view[0][1], view[1][1], view[2][1]}};
    const auto &emitter = *_modelNode.emitter();
    static thread_local std::vector<ParticleInstance> instances;
    instances.clear();
    const glm::mat4 toWorld {absoluteTransform()};
    for (const auto &particle : _particles) {
        if (camera->isInFrustum(placedBy(toWorld, particle.position))) {
            instances.push_back(instanceOf(particle, emitter.renderMode, toWorld, eye));
        }
    }
    if (instances.empty()) {
        return;
    }
    const auto texture = resourceServices().textures.get(emitter.textureName, TextureUsage::Sprite);
    if (!texture) {
        return;
    }
    const bool twosided = emitter.twosided || emitter.renderMode == ModelNode::Emitter::RenderMode::MotionBlur;
    // Any blend but normal and punch-through adds light.
    const bool additive = emitter.blendMode != ModelNode::Emitter::BlendMode::Normal &&
                          emitter.blendMode != ModelNode::Emitter::BlendMode::PunchThrough;
    pass.drawParticles({.texture = *texture,
                        .gridSize = emitter.gridSize,
                        .faceCulling = twosided ? FaceCullMode::None : FaceCullMode::Back,
                        .additive = additive},
                       instances);
}

ParticleInstance EmitterSceneNode::instanceOf(const Particle &particle, ModelNode::Emitter::RenderMode mode, const glm::mat4 &toWorld, const Eye &eye) const {
    ParticleInstance instance {
        .position = placedBy(toWorld, particle.position),
        .frame = particle.frame,
        .size = particle.size,
        // Colour and alpha are held to 0..1, so that a key outside it, like
        // the Star Map's flares' alpha of -34, neither takes light away nor
        // adds more than full.
        .color = glm::clamp(glm::vec4(particle.color, particle.alpha), 0.0f, 1.0f)};
    switch (mode) {
    case ModelNode::Emitter::RenderMode::BillboardToLocalZ:
        // Flat across the emitter's Z axis, its front the way the axis points.
        instance.right = toWorld[0];
        instance.up = toWorld[1];
        break;
    case ModelNode::Emitter::RenderMode::MotionBlur: {
        const auto basis = particleutil::buildMotionBlurBasis(
            toWorld,
            particle.velocity,
            eye.origin - instance.position,
            eye.right,
            eye.up,
            instance.size.y,
            _blurLength);
        instance.size.y *= basis.lengthScale;
        instance.right = basis.right;
        instance.up = basis.up;
        break;
    }
    case ModelNode::Emitter::RenderMode::BillboardToWorldZ:
        // Flat on the ground, its front up.
        instance.right = glm::vec3(1.0f, 0.0f, 0.0f);
        instance.up = glm::vec3(0.0f, 1.0f, 0.0f);
        break;
    case ModelNode::Emitter::RenderMode::AlignedToParticleDir:
        instance.right = toWorld[0];
        instance.up = toWorld[2];
        break;
    case ModelNode::Emitter::RenderMode::Linked:
        instance.right = glm::cross(glm::cross(particle.dir, eye.right), particle.dir);
        instance.up = particle.dir;
        break;
    case ModelNode::Emitter::RenderMode::Normal:
    default:
        instance.right = eye.right;
        instance.up = eye.up;
        break;
    }
    return instance;
}

} // namespace scene

} // namespace reone
