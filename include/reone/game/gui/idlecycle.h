/*
 * Copyright (c) 2026 The reone project contributors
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

namespace reone {

namespace scene {

class ModelSceneNode;

}

namespace game {

/**
 * A 3D view's character idling. It loops a pause, and now and then a gesture
 * falls due: one that falls due while the character pauses lets the pause
 * play to the end of its loop, and the character then plays the gesture
 * once and pauses again, each blending in from the pose before it, which
 * holds meanwhile. A character without its pause gestures at once. The
 * animations take the head with them.
 */
class IdleCycle {
public:
    struct Settings {
        /** The pauses, one picked at random each time the character pauses. */
        std::vector<std::string> pauses;
        /** The gestures, one picked at random each time one falls due. */
        std::vector<std::string> gestures;
        /**
         * A gesture falls due this many seconds after the last fell due, and
         * a random whole number of steps up to waitSteps more.
         */
        float minWait {0.0f};
        int waitSteps {0};
        float waitStep {0.0f};
        /** Whether the first pause starts at a random hundredth of its length. */
        bool randomStart {false};
    };

    explicit IdleCycle(Settings settings) :
        _settings(std::move(settings)) {
    }

    /**
     * Starts \p character pausing, the pause cutting in. The next gesture
     * falls due when it would have for the character before.
     */
    void start(const std::shared_ptr<scene::ModelSceneNode> &character);

    /**
     * The next gesture falls due as the cycle is next updated when \p now
     * is set, and after a wait otherwise.
     */
    void restartWait(bool now);

    /** Lets the character go; the cycle idles nothing until started again. */
    void stop();

    void update(float dt);

private:
    /** Where the character is in its round of pausing and gesturing. */
    enum class Step {
        Pausing,
        EndingPause,
        Gesturing
    };

    Settings _settings;
    std::weak_ptr<scene::ModelSceneNode> _character;
    Step _step {Step::Pausing};
    /** The pause the character loops, or last looped. */
    std::string _pause;
    /** Seconds until the next gesture falls due. */
    float _timer {0.0f};

    float randomWait() const;
    /**
     * The character pauses: the pause cuts in, from \p startTime seconds
     * into it, or blends in over its transition time when \p blendIn is set.
     */
    void pause(scene::ModelSceneNode &character, bool blendIn, float startTime);
    /** The character plays a gesture once, and holds its last pose. */
    void gesture(scene::ModelSceneNode &character);
};

/**
 * How a new character idles in character creation's views: it pauses in
 * pause1 or pause2, picked at random and started at a random hundredth of
 * its length, and every ten to thirty seconds, in tenths, gestures:
 * greeting, hturnl, hturnr, pausebrd, pausesh or pause3.
 */
IdleCycle::Settings newCharacterIdle();

} // namespace game

} // namespace reone
