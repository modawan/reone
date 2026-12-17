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

#include "reone/audio/source.h"

#include "../node.h"

namespace reone {

namespace scene {

class SoundSceneNode : public SceneNode {
public:
    SoundSceneNode(
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        SceneNode(
            SceneNodeType::Sound,
            sceneGraph,
            graphicsSvc,
            audioSvc,
            resourceSvc) {
    }

    void update(float dt) override;

    /**
     * @param pitch the sound's pitch, in place of its group's playback
     *        variance; none takes the group's
     */
    void playSound(const std::string &resRef, float gain, bool positional, bool loop, std::optional<float> pitch = std::nullopt);

    bool isSoundPlaying() const;
    /** Stops and releases the sound, if one is playing. */
    void stopSound();
    /** Scales the playing sound's gain from the gain it started with. */
    void setGainScale(float scale);
    /** Plays the playing sound on at \p pitch. */
    void setPitch(float pitch);

    float maxDistance() const { return _maxDistance; }
    /** A positional sound is heard only within its maximum distance; any other is heard everywhere. */
    bool isPositional() const { return _positional; }
    bool auidible() const { return _audible.value_or(false); }
    /** The scene has told whether the sound is audible at least once. */
    bool isAudibilityKnown() const { return _audible.has_value(); }

    /** The priority group the node's sounds play in. */
    void setPriorityGroup(int group) { _priorityGroup = group; }
    /** Within this distance of the listener the node's positional sounds play at full volume. */
    void setMinDistance(float distance) { _minDistance = distance; }
    void setMaxDistance(float distance) { _maxDistance = distance; }
    /**
     * @param positional whether the sound is heard only within its maximum
     *        distance, rather than everywhere
     */
    void setPositional(bool positional) { _positional = positional; }
    void setAudible(bool audible);
    /** Forgets whether the sound is audible, until the scene next tells. */
    void forgetAudibility() { _audible.reset(); }

private:
    /** The priority group its owner gives the node before any of its sounds plays. */
    int _priorityGroup {0};
    /** Within this distance of the listener a positional sound plays at full volume. */
    float _minDistance {0.0f};
    float _maxDistance {0.0f};
    bool _positional {true};
    std::optional<bool> _audible;

    std::shared_ptr<audio::AudioSource> _source;
};

} // namespace scene

} // namespace reone
