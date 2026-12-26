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

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "reone/scene/animeventlistener.h"

namespace reone {

namespace graphics {

class Animation;

}

namespace scene {

class ModelSceneNode;

}

namespace game {

/** Passes one model's animation events to the minigame it is in. */
class MinigameModelEvents : public scene::IAnimationEventListener {
public:
    explicit MinigameModelEvents(std::function<void(const std::string &event)> queue) :
        _queue(std::move(queue)) {
    }

    void onEventSignalled(const std::string &name) override { _queue(name); }

private:
    std::function<void(const std::string &event)> _queue;
};

/** Stops everything the model plays; it stays as it is. */
void stopMinigameAnimations(scene::ModelSceneNode &model);

/** The number of clips of the bike's lean on each side, BankL_01..10 and BankR_01..10. */
constexpr int kMinigameBankFrames = 10;

/** The clip of a level bike. */
constexpr const char *kMinigameLevelAnimation = "Ready_01";

/**
 * The bike's animation for \p lean (-1 = full left .. 1 = full right): the last
 * clip the lean has reached, BankL_01..10 or BankR_01..10, or "Ready_01" before
 * the first. Only a full lean reaches clip 10.
 */
std::string minigameBankAnimation(float lean);

/**
 * Plays the animations minigame scripts ask for (SWMG_PlayAnimation) on the
 * models of a minigame actor.
 *
 * A request becomes a layer, and a new animation replaces any running one that
 * drives the same set of nodes: the K1 dashboard swaps "SecOne3" for "SecOne4"
 * and the radar "HudRot_010" for "HudRot_011" every update, while the six radar
 * contact loops, which drive different nodes, run side by side. A model plays
 * one animation without overlay at a time. Two kinds of request start nothing:
 * one without overlay where an overlay drives the same nodes, and one played
 * once where a script's loop does. So a race's camera, which hangs from one
 * node, keeps its distance through the shakes and boosts asked for on the way.
 * An animation asked for again while it runs goes on from where it is, as a loop
 * if that is asked for, and a loop takes the overlay of the new request. Queued
 * requests wait for the model's one-shot animation to end, and then play in
 * turn. One asked for again waits last, and once.
 */
class MinigameAnimator {
public:
    /** No name stops everything the model plays. Returns false when the model has no such animation. */
    bool play(scene::ModelSceneNode &model, const std::string &name, bool looping, bool queue, bool overlay);

    void remove(scene::ModelSceneNode &model, const std::string &name);

    /**
     * Holds the model in the pose of the looping animation \p name, in place
     * of \p previous (which may be empty or the same). Unlike play(), the
     * animation is not a layer: it is a base animation, which shows in full
     * from the first frame and sits under every layer, so a script's
     * animation of the same nodes still plays over it and a new frame does
     * not restart the blend that a layer makes over the animation's
     * transition time. This is how the bike's lean follows the steering.
     * Returns false when the model has no such animation; \p previous is
     * taken off all the same.
     */
    bool pose(scene::ModelSceneNode &model, const std::string &name, const std::string &previous);

    void update(float dt);

    /** Forget a model (it is being removed from the scene). */
    void forget(const scene::ModelSceneNode &model);

    void clear();

private:
    struct Pending {
        scene::ModelSceneNode *model {nullptr};
        std::string name;
        bool looping {false};
        bool overlay {false};
    };

    struct OneShot {
        std::string name;
        float remaining {0.0f};
    };

    std::vector<Pending> _pending;
    std::map<const scene::ModelSceneNode *, OneShot> _oneShots; // the last each model started
    std::map<const graphics::Animation *, std::set<uint16_t>> _nodeSets; // the numbers of the nodes each animation keys

    /** The one-shot animation the model plays, if it has not ended. */
    const OneShot *oneShot(const scene::ModelSceneNode &model) const;
    void removePending(const scene::ModelSceneNode &model, const std::string &name);
    const std::set<uint16_t> &nodeSet(const graphics::Animation &anim);
    void start(scene::ModelSceneNode &model, const std::shared_ptr<graphics::Animation> &anim, bool looping, bool overlay);
};

} // namespace game

} // namespace reone
