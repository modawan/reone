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

#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/particle.h"
#include "reone/scene/particleutil.h"
#include "reone/scene/render/pass.h"
#include "reone/system/randomutil.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

void EmitterSceneNode::init() {
    _modelNode.floatValueAtTime(ControllerTypes::birthrate, 0.0f, _birthrate);
    _modelNode.floatValueAtTime(ControllerTypes::randomBirthRate, 0.0f, _randomBirthrate);
    _modelNode.floatValueAtTime(ControllerTypes::lifeExp, 0.0f, _lifeExpectancy);
    _modelNode.floatValueAtTime(ControllerTypes::xSize, 0.0f, _size.x);
    _modelNode.floatValueAtTime(ControllerTypes::ySize, 0.0f, _size.y);

    float frameStart, frameEnd;
    if (_modelNode.floatValueAtTime(ControllerTypes::frameStart, 0.0f, frameStart)) {
        _frameStart = static_cast<int>(frameStart);
    }
    if (_modelNode.floatValueAtTime(ControllerTypes::frameEnd, 0.0f, frameEnd)) {
        _frameEnd = static_cast<int>(frameEnd);
    }

    _modelNode.floatValueAtTime(ControllerTypes::fps, 0.0f, _fps);
    _modelNode.floatValueAtTime(ControllerTypes::spread, 0.0f, _spread);
    _modelNode.floatValueAtTime(ControllerTypes::velocity, 0.0f, _velocity);
    _modelNode.floatValueAtTime(ControllerTypes::randVel, 0.0f, _randomVelocity);
    _modelNode.floatValueAtTime(ControllerTypes::blurLength, 0.0f, _blurLength);
    _modelNode.floatValueAtTime(ControllerTypes::mass, 0.0f, _mass);
    _modelNode.floatValueAtTime(ControllerTypes::grav, 0.0f, _grav);
    _modelNode.floatValueAtTime(ControllerTypes::lightingDelay, 0.0f, _lightningDelay);
    _modelNode.floatValueAtTime(ControllerTypes::lightingRadius, 0.0f, _lightningRadius);
    _modelNode.floatValueAtTime(ControllerTypes::lightingScale, 0.0f, _lightningScale);

    // The model's subdivisions are held as a key's are.
    float lightingSubDiv;
    if (_modelNode.floatValueAtTime(ControllerTypes::lightingSubDiv, 0.0f, lightingSubDiv)) {
        setAnimatedFloat(ControllerTypes::lightingSubDiv, lightingSubDiv);
    }

    _modelNode.floatValueAtTime(ControllerTypes::sizeStart, 0.0f, _particleSize.start);
    _modelNode.floatValueAtTime(ControllerTypes::sizeMid, 0.0f, _particleSize.mid);
    _modelNode.floatValueAtTime(ControllerTypes::sizeEnd, 0.0f, _particleSize.end);
    _modelNode.vectorValueAtTime(ControllerTypes::colorStart, 0.0f, _color.start);
    _modelNode.vectorValueAtTime(ControllerTypes::colorMid, 0.0f, _color.mid);
    _modelNode.vectorValueAtTime(ControllerTypes::colorEnd, 0.0f, _color.end);
    _modelNode.floatValueAtTime(ControllerTypes::alphaStart, 0.0f, _alpha.start);
    _modelNode.floatValueAtTime(ControllerTypes::alphaMid, 0.0f, _alpha.mid);
    _modelNode.floatValueAtTime(ControllerTypes::alphaEnd, 0.0f, _alpha.end);
    _modelNode.floatValueAtTime(ControllerTypes::percentStart, 0.0f, _percentStart);
    _modelNode.floatValueAtTime(ControllerTypes::percentMid, 0.0f, _percentMid);
    _modelNode.floatValueAtTime(ControllerTypes::percentEnd, 0.0f, _percentEnd);

    if (_birthrate != 0.0f) {
        _birthInterval = 1.0f / _birthrate;
    }

    // Pre-allocate particles
    int numParticles;
    if (_modelNode.emitter()->updateMode == ModelNode::Emitter::UpdateMode::Single) {
        numParticles = 1;
    } else {
        numParticles = kMaxParticles;
    }
    for (int i = 0; i < numParticles; ++i) {
        _particlePool.push_back(_sceneGraph.newParticle(*this).get());
    }
}

float EmitterSceneNode::animatedFloat(ControllerType type) const {
    switch (type) {
    case ControllerTypes::birthrate:
        return _birthrate;
    case ControllerTypes::randomBirthRate:
        return _randomBirthrate;
    case ControllerTypes::lifeExp:
        return _lifeExpectancy;
    case ControllerTypes::xSize:
        return _size.x;
    case ControllerTypes::ySize:
        return _size.y;
    case ControllerTypes::fps:
        return _fps;
    case ControllerTypes::frameStart:
        return static_cast<float>(_frameStart);
    case ControllerTypes::frameEnd:
        return static_cast<float>(_frameEnd);
    case ControllerTypes::spread:
        return _spread;
    case ControllerTypes::velocity:
        return _velocity;
    case ControllerTypes::randVel:
        return _randomVelocity;
    case ControllerTypes::grav:
        return _grav;
    case ControllerTypes::sizeStart:
        return _particleSize.start;
    case ControllerTypes::sizeMid:
        return _particleSize.mid;
    case ControllerTypes::sizeEnd:
        return _particleSize.end;
    case ControllerTypes::alphaStart:
        return _alpha.start;
    case ControllerTypes::alphaMid:
        return _alpha.mid;
    case ControllerTypes::alphaEnd:
        return _alpha.end;
    case ControllerTypes::percentStart:
        return _percentStart;
    case ControllerTypes::percentMid:
        return _percentMid;
    case ControllerTypes::percentEnd:
        return _percentEnd;
    case ControllerTypes::blurLength:
        return _blurLength;
    case ControllerTypes::lightingDelay:
        return _lightningDelay;
    case ControllerTypes::lightingRadius:
        return _lightningRadius;
    case ControllerTypes::lightingScale:
        return _lightningScale;
    case ControllerTypes::lightingSubDiv:
        return static_cast<float>(_lightningSubDiv);
    default:
        return 0.0f;
    }
}

void EmitterSceneNode::setAnimatedFloat(ControllerType type, float value) {
    switch (type) {
    case ControllerTypes::birthrate:
        setBirthrate(value);
        break;
    case ControllerTypes::randomBirthRate:
        _randomBirthrate = value;
        break;
    case ControllerTypes::lifeExp:
        _lifeExpectancy = value;
        break;
    case ControllerTypes::xSize:
        _size.x = value;
        break;
    case ControllerTypes::ySize:
        _size.y = value;
        break;
    case ControllerTypes::fps:
        _fps = value;
        break;
    case ControllerTypes::frameStart:
        _frameStart = static_cast<int>(value);
        break;
    case ControllerTypes::frameEnd:
        _frameEnd = static_cast<int>(value);
        break;
    case ControllerTypes::spread:
        _spread = value;
        break;
    case ControllerTypes::velocity:
        _velocity = value;
        break;
    case ControllerTypes::randVel:
        _randomVelocity = value;
        break;
    case ControllerTypes::grav:
        _grav = value;
        break;
    case ControllerTypes::sizeStart:
        _particleSize.start = value;
        break;
    case ControllerTypes::sizeMid:
        _particleSize.mid = value;
        break;
    case ControllerTypes::sizeEnd:
        _particleSize.end = value;
        break;
    case ControllerTypes::alphaStart:
        _alpha.start = value;
        break;
    case ControllerTypes::alphaMid:
        _alpha.mid = value;
        break;
    case ControllerTypes::alphaEnd:
        _alpha.end = value;
        break;
    case ControllerTypes::percentStart:
        _percentStart = value;
        break;
    case ControllerTypes::percentMid:
        _percentMid = value;
        break;
    case ControllerTypes::percentEnd:
        _percentEnd = value;
        break;
    case ControllerTypes::blurLength:
        _blurLength = value;
        break;
    case ControllerTypes::lightingDelay:
        _lightningDelay = value;
        break;
    case ControllerTypes::lightingRadius:
        _lightningRadius = value;
        break;
    case ControllerTypes::lightingScale:
        _lightningScale = value;
        break;
    case ControllerTypes::lightingSubDiv:
        // A bolt is never cut into fewer than one segment.
        _lightningSubDiv = std::max(0, static_cast<int>(value));
        break;
    default:
        break;
    }
}

glm::vec3 EmitterSceneNode::animatedVector(ControllerType type) const {
    switch (type) {
    case ControllerTypes::colorStart:
        return _color.start;
    case ControllerTypes::colorMid:
        return _color.mid;
    case ControllerTypes::colorEnd:
        return _color.end;
    default:
        return glm::vec3(0.0f);
    }
}

void EmitterSceneNode::setAnimatedVector(ControllerType type, glm::vec3 value) {
    switch (type) {
    case ControllerTypes::colorStart:
        _color.start = std::move(value);
        break;
    case ControllerTypes::colorMid:
        _color.mid = std::move(value);
        break;
    case ControllerTypes::colorEnd:
        _color.end = std::move(value);
        break;
    default:
        break;
    }
}

void EmitterSceneNode::update(float dt) {
    removeExpiredParticles(dt);
    spawnParticles(dt);

    for (auto &child : _children) {
        auto particle = static_cast<ParticleSceneNode *>(child);
        particle->update(dt);
    }
}

void EmitterSceneNode::removeExpiredParticles(float dt) {
    if (_lifeExpectancy == -1.0f) {
        return;
    }
    std::vector<ParticleSceneNode *> expiredParticles;
    for (auto &child : _children) {
        if (child->type() != SceneNodeType::Particle) {
            continue;
        }
        auto particle = static_cast<ParticleSceneNode *>(child);
        if (particle->isExpired()) {
            expiredParticles.push_back(particle);
        }
    }
    for (auto &particle : expiredParticles) {
        removeChild(*particle);
        _particlePool.push_back(particle);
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
                    doSpawnParticle();
                }
                _particleAccumulator = 0.0f;
            }
        }
        break;
    case ModelNode::Emitter::UpdateMode::Single:
        if (!_spawned || (_children.empty() && emitter->loop)) {
            doSpawnParticle();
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
    default:
        break;
    }
}

ParticleSceneNode *EmitterSceneNode::doSpawnParticle() {
    // kMaxParticles is the size of one GPU uniform batch, not an emitter
    // population limit. Retail allocates another particle when its dead list is
    // empty; SceneGraph likewise owns every particle allocated here and later
    // splits a large emitter into kMaxParticles-sized draw batches.
    if (_particlePool.empty()) {
        _particlePool.push_back(_sceneGraph.newParticle(*this).get());
    }
    auto particle = static_cast<ParticleSceneNode *>(_particlePool.front());
    particle->setLifetime(0.0f);

    float halfW = 0.005f * _size.x;
    float halfH = 0.005f * _size.y;
    glm::vec3 position(randomFloat(-halfW, halfW), randomFloat(-halfH, halfH), 0.0f);
    particle->setLocalTransform(glm::translate(position));

    float halfSpread = 0.5f * _spread;
    float angle1 = randomFloat(-halfSpread, halfSpread);
    float angle2 = randomFloat(-halfSpread, halfSpread);
    glm::vec3 dir(glm::sin(angle1), glm::sin(angle2), glm::cos(angle1) * glm::cos(angle2));
    glm::vec3 velocity((_velocity + randomFloat(0.0f, _randomVelocity)) * dir);
    particle->setVelocity(std::move(velocity));

    particle->setFrame(_frameStart);
    if (_fps > 0.0f) {
        particle->setAnimLength((_frameEnd - _frameStart + 1) / _fps);
    }

    // Remove particle from pool and append it to emitter
    _particlePool.pop_front();
    addChild(*particle);

    return particle;
}

int EmitterSceneNode::fountainSpawnCount(float elapsed) {
    float effectiveRate = _birthrate;
    int randomRange = static_cast<int>(glm::round(_randomBirthrate));
    if (randomRange > 0) {
        bool add = randomInt(0, 1) != 0;
        int variation = randomInt(0, randomRange - 1);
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
    for (int i = 0; i < emissionSlots; ++i) {
        int count = fountainSpawnCount(_birthInterval);
        for (int j = 0; j < count; ++j) {
            auto particle = doSpawnParticle();
            if (!particle) {
                break;
            }
            // Age by whole birth intervals, not by an even share of the
            // lifetime: the two agree only when birthrate times life
            // expectancy is a whole number, and elsewhere an even share
            // invents ages the authored cadence could never have produced.
            particle->update(i * _birthInterval);
        }
    }

    // The next birth is a full interval away, so the field this leaves behind
    // is not immediately followed by an extra particle.
    _particleAccumulator = 0.0f;
}

void EmitterSceneNode::spawnLightningParticles() {
    // Ensure there is a reference node directly under this emitter
    auto ref = std::find_if(_children.begin(), _children.end(), [](auto &child) { return child->type() == SceneNodeType::Dummy; });
    if (ref == _children.end()) {
        return;
    }

    float halfW = 0.005f * _size.x;
    float halfH = 0.005f * _size.y;
    glm::vec3 origin(randomFloat(-halfW, halfW), randomFloat(-halfH, halfH), 0.0f);
    glm::vec3 emitterSpaceRefPos(_absTransformInv * glm::vec4((*ref)->origin(), 1.0f));
    glm::vec3 refToOrigin(emitterSpaceRefPos - origin);
    float distance = glm::abs(refToOrigin.z);
    float segmentLength = distance / static_cast<float>(_lightningSubDiv + 1);
    float halfRadius = 0.5f * _lightningRadius;

    std::vector<std::pair<glm::vec3, glm::vec3>> segments;
    segments.resize(_lightningSubDiv + 1);
    segments[0].first = origin;
    for (int i = 1; i < _lightningSubDiv + 1; ++i) {
        glm::vec3 dir(glm::normalize(emitterSpaceRefPos - segments[i - 1].first));
        glm::vec3 offset(
            randomFloat(-halfRadius, halfRadius),
            randomFloat(-halfRadius, halfRadius),
            0.0f);
        segments[i - 1].second = segments[i - 1].first + segmentLength * dir + offset;
        segments[i].first = segments[i - 1].second;
    }
    segments[_lightningSubDiv].second = emitterSpaceRefPos;

    // Return all particles to pool
    for (auto it = _children.begin(); it != _children.end();) {
        auto child = *it;
        if ((*it)->type() == SceneNodeType::Particle) {
            _particlePool.push_back(static_cast<ParticleSceneNode *>(child));
            it = _children.erase(it);
        } else {
            ++it;
        }
    }

    for (auto &segment : segments) {
        // Take particle from the pool, if available
        if (_particlePool.empty()) {
            return;
        }
        auto particle = _particlePool.front();
        _particlePool.pop_front();
        particle->setLifetime(0.0f);

        glm::vec3 endToStart(segment.second - segment.first);
        glm::vec3 center(0.5f * (segment.first + segment.second));
        particle->setLocalTransform(glm::translate(center));
        particle->setDir(_absTransform * glm::vec4(glm::normalize(endToStart), 0.0f));
        particle->setSize(glm::vec2(_lightningScale, glm::length(endToStart)));

        addChild(*particle);
    }
}

void EmitterSceneNode::detonate() {
    doSpawnParticle();
}

void EmitterSceneNode::rearmSingle() {
    auto emitter = _modelNode.emitter();
    if (emitter && emitter->updateMode == ModelNode::Emitter::UpdateMode::Single) {
        for (SceneNode *child : _children) {
            auto *particle = static_cast<ParticleSceneNode *>(child);
            _particlePool.push_back(particle);
        }
        _children.clear();
        doSpawnParticle();
    }
}

void EmitterSceneNode::renderLeafs(IRenderPass &pass, const std::vector<SceneNode *> &leafs) {
    if (leafs.empty()) {
        return;
    }
    auto emitter = _modelNode.emitter();
    auto texture = _resourceSvc.textures.get(emitter->textureName, TextureUsage::Sprite);
    if (!texture) {
        return;
    }
    auto emitterRight = glm::vec3(_absTransform[0]);
    auto emitterUp = glm::vec3(_absTransform[1]);
    auto emitterForward = glm::vec3(_absTransform[2]);

    auto &cameraNode = _sceneGraph.camera()->get();
    auto view = cameraNode.camera()->view();
    auto cameraRight = glm::vec3(view[0][0], view[1][0], view[2][0]);
    auto cameraUp = glm::vec3(view[0][1], view[1][1], view[2][1]);
    auto cameraForward = glm::vec3(view[0][2], view[1][2], view[2][2]);

    auto particles = std::vector<ParticleInstance>(leafs.size());
    for (size_t i = 0; i < leafs.size(); ++i) {
        const auto particle = static_cast<ParticleSceneNode *>(leafs[i]);
        particles[i].frame = particle->frame();
        particles[i].position = particle->origin();
        particles[i].size = glm::vec2(particle->size());
        particles[i].color = glm::vec4(particle->color(), particle->alpha());
        switch (emitter->renderMode) {
        case ModelNode::Emitter::RenderMode::BillboardToLocalZ:
            particles[i].right = glm::vec4(emitterUp, 0.0f);
            particles[i].up = glm::vec4(emitterRight, 0.0f);
            break;
        case ModelNode::Emitter::RenderMode::MotionBlur: {
            auto basis = particleutil::buildMotionBlurBasis(
                _absTransform,
                particle->velocity(),
                cameraNode.origin() - particle->origin(),
                cameraRight,
                cameraUp,
                particles[i].size.y,
                _blurLength);
            particles[i].size.y *= basis.lengthScale;
            particles[i].right = glm::vec4(basis.right, 0.0f);
            particles[i].up = glm::vec4(basis.up, 0.0f);
            break;
        }
        case ModelNode::Emitter::RenderMode::BillboardToWorldZ:
            particles[i].right = glm::vec4(0.0f, 1.0f, 0.0, 0.0f);
            particles[i].up = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
            break;
        case ModelNode::Emitter::RenderMode::AlignedToParticleDir:
            particles[i].right = glm::vec4(emitterRight, 0.0f);
            particles[i].up = glm::vec4(emitterForward, 0.0f);
            break;
        case ModelNode::Emitter::RenderMode::Linked: {
            auto particleUp = particle->dir();
            auto particleForward = glm::cross(particleUp, cameraRight);
            auto particleRight = glm::cross(particleForward, particleUp);
            particles[i].right = glm::vec4(particleRight, 0.0f);
            particles[i].up = glm::vec4(particleUp, 0.0f);
            break;
        }
        case ModelNode::Emitter::RenderMode::Normal:
        default:
            particles[i].right = glm::vec4(cameraRight, 0.0f);
            particles[i].up = glm::vec4(cameraUp, 0.0f);
            break;
        }
    }
    bool twosided = _modelNode.emitter()->twosided || _modelNode.emitter()->renderMode == ModelNode::Emitter::RenderMode::MotionBlur;
    auto faceCulling = twosided ? FaceCullMode::None : FaceCullMode::Back;
    bool premultipliedAlpha = emitter->blendMode == ModelNode::Emitter::BlendMode::Lighten;
    pass.drawParticles(*texture, faceCulling, premultipliedAlpha, emitter->gridSize, particles);
}

} // namespace scene

} // namespace reone
