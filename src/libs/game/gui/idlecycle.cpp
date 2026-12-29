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

#include "reone/game/gui/idlecycle.h"

#include <algorithm>

#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/scene/clipplayer.h"
#include "reone/scene/node/model.h"
#include "reone/system/randomutil.h"

using namespace reone::graphics;
using namespace reone::scene;

namespace reone {

namespace game {

// A random entry of \p names; none when there are none.
static std::string randomName(const std::vector<std::string> &names) {
    return names.empty() ? std::string() : names[randomInt(0, static_cast<int>(names.size()) - 1)];
}

void IdleCycle::start(const std::shared_ptr<ModelSceneNode> &character) {
    _character = character;
    _step = Step::Pausing;
    if (!character) {
        return;
    }
    _pause = randomName(_settings.pauses);
    float startTime = 0.0f;
    if (_settings.randomStart) {
        if (auto animation = character->model().getAnimation(_pause)) {
            startTime = randomInt(0, 99) * 0.01f * animation->length();
        }
    }
    pause(*character, false, startTime);
}

void IdleCycle::stop() {
    _character.reset();
}

void IdleCycle::restartWait(bool now) {
    _timer = now ? 0.0f : randomWait();
}

float IdleCycle::randomWait() const {
    return _settings.minWait + randomInt(0, _settings.waitSteps) * _settings.waitStep;
}

void IdleCycle::pause(ModelSceneNode &character, bool blendIn, float startTime) {
    const int flags = AnimationFlags::loop | AnimationFlags::propagate;
    auto properties = AnimationProperties::fromFlags(blendIn ? flags | AnimationFlags::blend : flags);
    properties.startTime = startTime;
    character.playAnimation(_pause, nullptr, properties);
}

void IdleCycle::gesture(ModelSceneNode &character) {
    // A character still holding one gesture, as one without its pause does,
    // plays another, as the one it holds would not play again.
    std::string animation = randomName(_settings.gestures);
    auto held = character.baseAnimationChannel();
    if (held && held->get().anim->name() == animation && _settings.gestures.size() > 1) {
        auto it = std::find(_settings.gestures.begin(), _settings.gestures.end(), animation);
        animation = (it == _settings.gestures.end() || std::next(it) == _settings.gestures.end())
                        ? _settings.gestures.front()
                        : *std::next(it);
    }
    character.playAnimation(animation, nullptr,
                            AnimationProperties::fromFlags(AnimationFlags::blend | AnimationFlags::hold |
                                                           AnimationFlags::propagate));
}

void IdleCycle::update(float dt) {
    auto character = _character.lock();
    if (!character) {
        return;
    }
    // The gesture waits for the pause to end its loop, and the character
    // pauses again, in a pause picked afresh, once the gesture is over.
    if (_step == Step::EndingPause && character->isAnimationFinished()) {
        gesture(*character);
        _step = Step::Gesturing;
    } else if (_step == Step::Gesturing && character->isAnimationFinished()) {
        _pause = randomName(_settings.pauses);
        pause(*character, true, 0.0f);
        _step = Step::Pausing;
    }
    // A gesture falls due a wait after the last, counted from when it fell
    // due. One that falls due while the character is not pausing changes
    // nothing.
    _timer -= dt;
    if (_timer > 0.0f) {
        return;
    }
    _timer += randomWait();
    if (_step != Step::Pausing) {
        return;
    }
    if (character->isAnimationPlaying(_pause)) {
        character->endAnimationLoop(_pause);
        _step = Step::EndingPause;
    } else {
        gesture(*character);
        _step = Step::Gesturing;
    }
}

IdleCycle::Settings newCharacterIdle() {
    IdleCycle::Settings settings;
    settings.pauses = {"pause1", "pause2"};
    settings.gestures = {"greeting", "hturnl", "hturnr", "pausebrd", "pausesh", "pause3"};
    settings.minWait = 10.0f;
    settings.waitSteps = 200;
    settings.waitStep = 0.1f;
    settings.randomStart = true;
    return settings;
}

} // namespace game

} // namespace reone
