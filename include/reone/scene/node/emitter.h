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

#include <optional>

#include "reone/graphics/visualrandom.h"
#include "reone/system/timer.h"

#include "modelnode.h"

namespace reone {

namespace graphics {

struct ParticleInstance;

}

namespace scene {

class IRenderPass;

/** A particle, in the space of the emitter that keeps it. */
struct Particle {
    glm::vec3 position {0.0f};
    glm::vec3 velocity {0.0f};
    glm::vec3 dir {0.0f}; /**< up its picture and in the world, for Linked */
    glm::vec3 color {1.0f};
    glm::vec2 size {1.0f};
    float alpha {1.0f};
    float lifetime {0.0f};   /**< seconds since it was born, or into its frames if it lives forever */
    float animLength {0.0f}; /**< seconds its frames take */
    int frame {0};
};

class EmitterSceneNode : public ModelNodeSceneNode {
public:
    EmitterSceneNode(
        ModelSceneNode &model,
        graphics::ModelNode &modelNode,
        graphics::VisualRandom random,
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        ModelNodeSceneNode(
            model,
            modelNode,
            SceneNodeType::Emitter,
            sceneGraph,
            graphicsSvc,
            audioSvc,
            resourceSvc),
        _random(random) {
    }

    void init();

    void update(float dt) override;

    /** Draws the particles that the camera sees. */
    void render(IRenderPass &pass) const;

    /** Oldest first, but for a bolt's, which run along it. */
    const std::vector<Particle> &particles() const { return _particles; }
    glm::vec3 positionInWorld(const Particle &particle) const;

    /** An animation keys the birth rate of an emitter. */
    void setBirthrate(float birthrate) {
        _birthrate = birthrate;
        _birthInterval = birthrate != 0.0f ? 1.0f / birthrate : 0.0f;
    }

    /** The values an animation can key on an emitter. */
    static constexpr graphics::ControllerType kAnimatedFloats[] {
        graphics::ControllerTypes::birthrate, graphics::ControllerTypes::randomBirthRate, graphics::ControllerTypes::lifeExp,
        graphics::ControllerTypes::xSize, graphics::ControllerTypes::ySize, graphics::ControllerTypes::fps,
        graphics::ControllerTypes::frameStart, graphics::ControllerTypes::frameEnd, graphics::ControllerTypes::spread,
        graphics::ControllerTypes::velocity, graphics::ControllerTypes::randVel, graphics::ControllerTypes::grav,
        graphics::ControllerTypes::sizeStart, graphics::ControllerTypes::sizeMid, graphics::ControllerTypes::sizeEnd,
        graphics::ControllerTypes::alphaStart, graphics::ControllerTypes::alphaMid, graphics::ControllerTypes::alphaEnd,
        graphics::ControllerTypes::percentStart, graphics::ControllerTypes::percentMid, graphics::ControllerTypes::percentEnd,
        graphics::ControllerTypes::blurLength, graphics::ControllerTypes::lightingDelay, graphics::ControllerTypes::lightingRadius,
        graphics::ControllerTypes::lightingScale, graphics::ControllerTypes::lightingSubDiv};
    static constexpr graphics::ControllerType kAnimatedVectors[] {
        graphics::ControllerTypes::colorStart, graphics::ControllerTypes::colorMid, graphics::ControllerTypes::colorEnd};

    /** A value of kAnimatedFloats or kAnimatedVectors; another controller reads 0 and sets nothing. */
    float animatedFloat(graphics::ControllerType type) const;
    void setAnimatedFloat(graphics::ControllerType type, float value);
    glm::vec3 animatedVector(graphics::ControllerType type) const;
    void setAnimatedVector(graphics::ControllerType type, glm::vec3 value);

    /**
     * An Explosion emitter lets out its whole birth rate of particles at once
     * at its next update, once for each detonation since its last; another is
     * unaffected.
     */
    void detonate();
    void rearmSingle();

    /**
     * Fill a continuous emitter with the particle field it would be carrying
     * had it already been running, so its first rendered frame shows an
     * established effect rather than one starting from nothing.
     *
     * Only Fountain emitters are populated. Single, Lightning, Explosion and
     * unsupported modes keep their ordinary lifecycle untouched.
     */
    void prewarmContinuousParticles();

private:
    // A value the model does not key starts at zero.
    template <class T>
    struct StartMidEnd {
        T start {};
        T mid {};
        T end {};

        T get(float factor, float percentStart, float percentMid, float percentEnd) const {
            percentStart = glm::clamp(percentStart, 0.0f, 1.0f);
            percentMid = glm::clamp(percentMid, 0.0f, 1.0f);
            percentEnd = glm::clamp(percentEnd, 0.0f, 1.0f);
            if (factor <= percentStart) {
                return start;
            }
            if (percentMid > percentStart && factor < percentMid) {
                return glm::mix(start, mid, (factor - percentStart) / (percentMid - percentStart));
            }
            if (factor < percentEnd && percentEnd > percentMid) {
                return glm::mix(mid, end, (factor - percentMid) / (percentEnd - percentMid));
            }
            return end;
        }
    };

    bool livesForever() const { return _lifeExpectancy == -1.0f; }
    /** What a particle shows of a value so far into its life, from 0 to 1. One that lives forever shows the start value. */
    template <class T>
    T valueAt(float factor, const StartMidEnd<T> &value) const {
        return livesForever() ? value.start : value.get(factor, _percentStart, _percentMid, _percentEnd);
    }

    StartMidEnd<float> _particleSize;
    StartMidEnd<glm::vec3> _color;
    StartMidEnd<float> _alpha;

    float _percentStart {0.0f};
    float _percentMid {0.5f};
    float _percentEnd {1.0f};

    float _birthrate {0.0f};      /**< rate of particle birth per second */
    float _randomBirthrate {0.0f}; /**< integral random variation applied by Fountain emitters */
    float _lifeExpectancy {0.0f}; /**< life of each particle in seconds */
    glm::vec2 _size {0.0f};
    int _frameStart {0};
    int _frameEnd {0};
    float _fps {0.0f};
    float _spread {0.0f};
    float _velocity {0.0f};
    float _randomVelocity {0.0f};
    float _blurLength {0.0f};
    float _mass {0.0f};
    float _grav {0.0f};
    float _lightningDelay {0.0f};
    float _lightningRadius {0.0f};
    float _lightningScale {0.0f};
    int _lightningSubDiv {0};

    float _birthInterval {0.0f};
    float _particleAccumulator {0.0f};
    Timer _birthTimer;
    bool _spawned {false};
    int _detonations {0}; /**< bursts waiting for the next update */

    std::vector<Particle> _particles;
    graphics::VisualRandom _random; /**< its own, so that the order emitters are updated in does not matter */

    /** The plain member behind a key of kAnimatedFloats or kAnimatedVectors, or null. */
    float *animatedFloatMember(graphics::ControllerType type);
    const float *animatedFloatMember(graphics::ControllerType type) const;
    glm::vec3 *animatedVectorMember(graphics::ControllerType type);
    const glm::vec3 *animatedVectorMember(graphics::ControllerType type) const;

    bool isExpired(const Particle &particle) const { return particle.lifetime >= _lifeExpectancy; }

    /** Where the emitter is, both ways. */
    struct Place {
        glm::mat4 toWorld;
        glm::mat4 toLocal;
    };

    /** Where particles are seen from, and which way is right and up there. */
    struct Eye {
        glm::vec3 origin;
        glm::vec3 right;
        glm::vec3 up;
    };

    void removeExpiredParticles();
    void spawnParticles(float dt);
    void spawnParticle();
    glm::vec3 randomBirthplace();
    void restartParticle(Particle &particle);
    int fountainSpawnCount(float elapsed);
    void spawnLightningParticles();
    /** Where the emitter is, if the wind takes its particles. */
    std::optional<Place> placeInWind() const;
    /** Has a particle live on for \p dt seconds, in the wind when \p inWind says where the emitter is. */
    void updateParticle(Particle &particle, float dt, const std::optional<Place> &inWind) const;
    void updateLook(Particle &particle) const;
    graphics::ParticleInstance instanceOf(const Particle &particle, graphics::ModelNode::Emitter::RenderMode mode, const glm::mat4 &toWorld, const Eye &eye) const;
};

} // namespace scene

} // namespace reone
