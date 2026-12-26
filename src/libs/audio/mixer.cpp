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

#include "reone/audio/mixer.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "reone/audio/clip.h"
#include "reone/audio/context.h"
#include "reone/system/randomutil.h"

namespace reone {

namespace audio {

// A fade between silence and full gain takes half a second.
static constexpr std::chrono::milliseconds kMuteFadeTime {500};

float randomPitch(float variance) {
    const float clamped = std::clamp(variance, 0.0f, 1.0f);
    if (clamped <= 0.0f) {
        return 1.0f;
    }
    const bool up = randomInt(0, 1) == 1;
    const float stray = randomFloat(0.0f, clamped);
    return up ? 1.0f + stray : 1.0f - 0.5f * stray;
}

void AudioMixer::render() {
    renderFade();
    const glm::vec3 listener {_context.listenerPosition()};
    for (auto it = _sources.begin(); it != _sources.end();) {
        auto &source = it->source;
        if (_options.stepped) {
            source->service();
        }
        source->render();
        if (!source->isPlaying() || !updateRange(*it, listener)) {
            release(*it);
            it = _sources.erase(it);
        } else {
            ++it;
        }
    }
    applyChanges(_arbiter.update());
    const auto now = _clock();
    const auto last = std::exchange(_lastRendered, now);
    const float seconds = last ? std::chrono::duration<float>(now - *last).count() : 0.0f;
    renderDevice(seconds);
    refreshObstruction(seconds);
    renderObstruction(seconds);
    renderAmbientScale();
    renderFalloff();
}

void AudioMixer::renderFalloff() {
    for (auto &active : _sources) {
        if (!active.ownFalloff) {
            continue;
        }
        const float falloff = streamedFalloff(active);
        if (falloff != active.falloff) {
            active.falloff = falloff;
            active.source->setGain(sourceGain(active));
        }
    }
}

void AudioMixer::setAmbientGroups(std::set<int> groups) {
    _ambientGroups = std::move(groups);
}

void AudioMixer::setAmbientScale(float scale) {
    if (scale == _ambientScaleTo) {
        return;
    }
    _ambientScaleFrom = _ambientScale;
    _ambientScaleTo = scale;
    _ambientScaleStart = _clock();
}

void AudioMixer::jumpAmbientScale(float scale) {
    _ambientScale = scale;
    _ambientScaleFrom = scale;
    _ambientScaleTo = scale;
    _ambientScaleStart.reset();
    applyAmbientScale();
}

// A positional sound that is not streamed plays as a 3D sample, which the
// ambient scale never reaches.
bool AudioMixer::isAmbient(bool positional, std::optional<int> group) const {
    if (!group || _ambientGroups.count(*group) == 0) {
        return false;
    }
    return !positional || _streamedGroups.count(*group) > 0;
}

// The ambient scale eases to a new room's over a second.
static constexpr std::chrono::milliseconds kAmbientScaleEaseTime {1000};

void AudioMixer::renderAmbientScale() {
    if (!_ambientScaleStart) {
        return;
    }
    const auto elapsed = _clock() - *_ambientScaleStart;
    const float fraction = std::clamp(
        std::chrono::duration<float>(elapsed).count() / std::chrono::duration<float>(kAmbientScaleEaseTime).count(),
        0.0f, 1.0f);
    _ambientScale = _ambientScaleFrom + fraction * (_ambientScaleTo - _ambientScaleFrom);
    if (fraction >= 1.0f) {
        _ambientScaleStart.reset();
    }
    applyAmbientScale();
}

void AudioMixer::applyAmbientScale() {
    for (auto &active : _sources) {
        if (isAmbient(active.positional, active.group)) {
            active.source->setGain(sourceGain(active));
        }
    }
}

void AudioMixer::setObstructionTest(ObstructionTest test) {
    _obstructionTest = std::move(test);
}

bool AudioMixer::rendersObstruction() const {
    return _effectsOn && _context.rendersObstruction();
}

void AudioMixer::obstruct(ActiveSource &active, bool jump) {
    const auto &position = active.source->position();
    if (!_obstructionTest || !rendersObstruction() || !position) {
        return;
    }
    active.obstructionTarget = _obstructionTest(*position, _context.listenerPosition());
    active.obstructedAt = *position;
    active.obstructedListener = _context.listenerPosition();
    active.obstructionInvalid = false;
    if (jump) {
        active.obstruction = active.obstructionTarget;
        _context.setObstruction(*active.source, active.obstruction);
    }
}

void AudioMixer::invalidateObstruction() {
    for (auto &active : _sources) {
        active.obstructionInvalid = true;
    }
}

// Arbitrary, but small beside the edge of a wall, so a walk past a corner
// finds the change soon after the line crosses it.
static constexpr float kObstructionMoveDistance = 0.25f;

bool AudioMixer::isObstructionStale(const ActiveSource &active, const glm::vec3 &listener) const {
    static constexpr float kMoveDistance2 = kObstructionMoveDistance * kObstructionMoveDistance;
    return active.obstructionInvalid ||
           glm::distance2(*active.source->position(), active.obstructedAt) > kMoveDistance2 ||
           glm::distance2(listener, active.obstructedListener) > kMoveDistance2;
}

// Arbitrary, but enough that while up to fifteen sources in range are stale
// at once, each waits less than half a second for its turn.
static constexpr float kObstructionTestsPerSecond = 30.0f;
// Arbitrary: the tests a budget saved while nothing changed can spend in one
// render, so a step after standing still costs no more than a few rays.
static constexpr float kObstructionBurst = 4.0f;

// The budget runs on the clock, so the rays cast do not grow with the frame
// rate. Only stale positional sources within range take a turn, in order.
void AudioMixer::refreshObstruction(float seconds) {
    if (!_obstructionTest || !rendersObstruction()) {
        return;
    }
    _obstructionBudget = std::min(_obstructionBudget + kObstructionTestsPerSecond * seconds, kObstructionBurst);
    const glm::vec3 listener {_context.listenerPosition()};
    for (size_t step = 0; step < _sources.size() && _obstructionBudget >= 1.0f; ++step) {
        const size_t index = _nextObstructed % _sources.size();
        _nextObstructed = index + 1;
        auto &active = _sources[index];
        if (active.positional && !active.outOfRange && isObstructionStale(active, listener)) {
            obstruct(active, false);
            _obstructionBudget -= 1.0f;
        }
    }
}

// Arbitrary: obstruction moves from none to full in half a second, so a
// wall's worth comes and goes over a fifth of one. That is short enough to
// follow a walk past a rock and long enough not to be heard as a step.
static constexpr std::chrono::milliseconds kObstructionEaseTime {500};

void AudioMixer::renderObstruction(float seconds) {
    if (seconds <= 0.0f || !_obstructionTest || !rendersObstruction()) {
        return;
    }
    const float step = seconds / std::chrono::duration<float>(kObstructionEaseTime).count();
    for (auto &active : _sources) {
        if (active.obstruction == active.obstructionTarget) {
            continue;
        }
        const float gap = active.obstructionTarget - active.obstruction;
        active.obstruction = std::abs(gap) <= step ? active.obstructionTarget : active.obstruction + std::copysign(step, gap);
        _context.setObstruction(*active.source, active.obstruction);
    }
}

bool AudioMixer::heldBySlot(const ActiveSource &active) const {
    if (!active.slotId) {
        return false;
    }
    const auto slot = _arbiter.slot(*active.slotId);
    return slot && *slot != SourceSlot::Playing;
}

void AudioMixer::release(ActiveSource &active) {
    if (active.slotId) {
        _arbiter.remove(*active.slotId);
        active.slotId.reset();
    }
}

void AudioMixer::syncArbiter() {
    for (auto &active : _sources) {
        if (!active.slotId) {
            continue;
        }
        if (!active.source->isPlaying()) {
            release(active);
            continue;
        }
        _arbiter.setOwned(*active.slotId, active.source->isOwned());
    }
}

void AudioMixer::applyChanges(const std::vector<SlotChange> &changes) {
    for (const auto &change : changes) {
        auto it = std::find_if(_sources.begin(), _sources.end(), [&change](const ActiveSource &active) {
            return active.slotId == change.id;
        });
        if (it == _sources.end()) {
            continue;
        }
        switch (change.kind) {
        case SlotChange::Kind::Stop:
            it->slotId.reset();
            it->source->stop();
            break;
        case SlotChange::Kind::Wait:
            it->source->pause();
            break;
        case SlotChange::Kind::Start:
            resumeIfFree(*it);
            break;
        }
    }
}

// Only a source that is playing is tested: one a mode, the window's focus or
// a movie holds paused is left as it is. Beyond its distance a one-shot ends,
// and a looping source waits paused until the listener comes back within it.
bool AudioMixer::updateRange(ActiveSource &active, const glm::vec3 &listener) {
    if (active.modePaused || active.focusPaused || active.movieHeld) {
        return true;
    }
    if (active.source->isWithinRange(listener)) {
        if (active.outOfRange) {
            active.outOfRange = false;
            // Back within range, a loop in a group needs room and a voice
            // again; the arbiter starts it when it has them.
            if (active.slotId) {
                _arbiter.enterRange(*active.slotId);
            } else {
                resumeIfFree(active);
            }
        }
        return true;
    }
    if (!active.source->isLooping()) {
        active.source->stop();
        return false;
    }
    if (!active.outOfRange) {
        active.source->pause();
        active.outOfRange = true;
        if (active.slotId) {
            _arbiter.leaveRange(*active.slotId);
        }
    }
    return true;
}

void AudioMixer::renderFade() {
    if (!_fadeStart) {
        return;
    }
    const auto elapsed = _clock() - *_fadeStart;
    const float fraction = std::clamp(
        std::chrono::duration<float>(elapsed).count() / std::chrono::duration<float>(kMuteFadeTime).count(),
        0.0f, 1.0f);
    _context.setListenerGain(_muted ? 1.0f - fraction : fraction);
    if (fraction >= 1.0f) {
        _fadeStart.reset();
    }
}

// The render that finds the device gone counts none of its time as unheard:
// the device may have been there for most of it.
void AudioMixer::renderDevice(float seconds) {
    const bool heard = _context.followDevice();
    if (std::exchange(_heard, heard)) {
        return;
    }
    for (auto &active : _sources) {
        active.source->goUnheard(seconds);
        if (heard) {
            active.source->catchUp();
        }
    }
}

void AudioMixer::stop(AudioType type) {
    for (auto it = _sources.begin(); it != _sources.end();) {
        if (it->type != type) {
            ++it;
            continue;
        }

        it->source->stop();
        release(*it);
        it = _sources.erase(it);
    }
}

void AudioMixer::stopAll() {
    for (auto &source : _sources) {
        source.source->stop();
        release(source);
    }
    _sources.clear();
}

void AudioMixer::resumeIfFree(ActiveSource &active) {
    if (!active.modePaused && !active.focusPaused && !active.movieHeld && !active.outOfRange && !heldBySlot(active)) {
        active.source->resume();
    }
}

void AudioMixer::setSoundsHeldForMovie(bool held, const std::shared_ptr<AudioSource> &playingThrough) {
    if (_soundsHeldForMovie == held) {
        return;
    }
    _soundsHeldForMovie = held;
    for (auto &active : _sources) {
        if (held) {
            if (active.type == AudioType::Movie || active.source == playingThrough) {
                continue;
            }
            active.source->pause();
            active.movieHeld = true;
        } else if (active.movieHeld) {
            active.movieHeld = false;
            resumeIfFree(active);
        }
    }
}

void AudioMixer::pauseSources(const std::set<int> &keptGroups) {
    _modeKeptGroups = keptGroups;
    for (auto &active : _sources) {
        if (active.type == AudioType::Movie || active.modePaused) {
            continue;
        }
        if (active.group && keptGroups.count(*active.group) > 0) {
            continue;
        }
        active.source->pause();
        active.modePaused = true;
    }
}

void AudioMixer::resumeSources() {
    _modeKeptGroups.reset();
    for (auto &active : _sources) {
        if (!active.modePaused) {
            continue;
        }
        active.modePaused = false;
        resumeIfFree(active);
    }
}

void AudioMixer::setPriorityGroups(std::vector<PriorityGroup> groups) {
    _arbiter.setPriorityGroups(std::move(groups));
}

void AudioMixer::setStreamedGroups(std::set<int> groups) {
    _streamedGroups = std::move(groups);
}

void AudioMixer::setDryGroups(std::set<int> groups) {
    _dryGroups = std::move(groups);
}

void AudioMixer::setRoomReverb(bool reverb) {
    if (_roomReverb == reverb) {
        return;
    }
    _roomReverb = reverb;
    for (auto &active : _sources) {
        if (active.positional && !isStreamed(active)) {
            _context.setReverbSend(*active.source, reverbSend(active));
        }
    }
}

bool AudioMixer::isStreamed(const ActiveSource &active) const {
    return active.group && _streamedGroups.count(*active.group) > 0;
}

// Positional sounds lose their highs with distance as they would through air.
static constexpr float kAirAbsorptionFactor = 1.0f;

void AudioMixer::setEffectsOn(bool on) {
    if (_effectsOn == on) {
        return;
    }
    _effectsOn = on;
    _context.setReverbOn(on);
    for (auto &active : _sources) {
        if (!active.positional) {
            continue;
        }
        _context.setAirAbsorption(*active.source, on ? kAirAbsorptionFactor : 0.0f);
        if (on) {
            active.obstructionInvalid = true;
        } else {
            active.obstruction = 0.0f;
            active.obstructionTarget = 0.0f;
            _context.setObstruction(*active.source, 0.0f);
        }
    }
}

// A wet sound sends a little under half of itself to the reverb.
static const float kReverbSendFactor = std::pow(0.6f, 5.0f / 3.0f);

// Only positional sounds reach the reverb; 2D sounds stay dry for now.
float AudioMixer::reverbSend(const ActiveSource &active) const {
    if (!active.positional || (active.group && _dryGroups.count(*active.group) > 0)) {
        return 0.0f;
    }
    if (isStreamed(active)) {
        return _options.streamedReverb ? kReverbSendFactor : 0.0f;
    }
    return _options.unstreamedReverb && _roomReverb ? kReverbSendFactor : 0.0f;
}

// A group the table has no row for takes a blank row.
PriorityGroup AudioMixer::priorityGroup(int group) const {
    return _arbiter.priorityGroup(group);
}

// Losing focus pauses every source but an unstreamed one playing in a group
// the sound mode in force keeps; streams and movie audio wait with the rest.
void AudioMixer::setFocusLost(bool lost) {
    if (_focusLost == lost) {
        return;
    }
    _focusLost = lost;
    // Nothing is rendered while focus is lost, and that time is no sound's.
    _lastRendered.reset();
    for (auto &active : _sources) {
        if (lost) {
            const bool kept = _modeKeptGroups && active.group && _modeKeptGroups->count(*active.group) > 0 &&
                              _streamedGroups.count(*active.group) == 0 && !active.modePaused;
            if (kept) {
                continue;
            }
            active.source->pause();
            active.focusPaused = true;
        } else if (active.focusPaused) {
            active.focusPaused = false;
            resumeIfFree(active);
        }
    }
}

void AudioMixer::setMuted(bool muted) {
    if (_muted == muted) {
        return;
    }
    _muted = muted;
    _fadeStart = _clock();
}

void AudioMixer::setVolume(AudioType type, int volume) {
    switch (type) {
    case AudioType::Music:
        _options.musicVolume = volume;
        _musicVolume.reset();
        break;
    case AudioType::Voice:
        _options.voiceVolume = volume;
        break;
    case AudioType::Sound:
        _options.soundVolume = volume;
        break;
    case AudioType::Movie:
        _options.movieVolume = volume;
        break;
    }
    applyVolume(type);
}

void AudioMixer::setMusicVolume(float volume) {
    _musicVolume = volume;
    applyVolume(AudioType::Music);
}

void AudioMixer::setDucked(bool ducked, const std::set<int> &groups) {
    if (_ducked == ducked && _duckedGroups == groups) {
        return;
    }
    _ducked = ducked;
    _duckedGroups = groups;
    applyVolume(AudioType::Music);
    applyVolume(AudioType::Sound);
}

void AudioMixer::applyVolume(AudioType type) {
    for (auto &active : _sources) {
        if (active.type == type) {
            active.source->setGain(sourceGain(active));
        }
    }
}

// A source takes its group's volume, in its gain, and, unless it has its own,
// its group's distances before it starts. Under a sound mode it starts paused
// unless the mode keeps its group; movie audio plays on under a mode. Range is
// tested first: a source that starts out of range is dropped when it is a
// one-shot, held when it loops, whatever else holds it. A source in a group
// then needs room and a voice from the arbiter. A source not played is handed
// back without an OpenAL source.
std::shared_ptr<AudioSource> AudioMixer::play(std::shared_ptr<AudioClip> clip,
                                              AudioType type,
                                              std::optional<int> group,
                                              float gain,
                                              bool loop,
                                              std::optional<glm::vec3> position,
                                              std::optional<SoundDistances> distances,
                                              std::optional<float> pitchVariance) {
    if (!clip || clip->getFrameCount() == 0) {
        return nullptr;
    }
    return start(std::move(clip), nullptr, nullptr, type, group, gain, loop, std::move(position), distances, pitchVariance);
}

AudioMixer::~AudioMixer() {
    _feed->stop();
    // Stepped sounds are not the feed's to end.
    if (_options.stepped) {
        stopAll();
    }
}

std::shared_ptr<AudioSource> AudioMixer::playIncremental(std::shared_ptr<IncrementalClip> clip,
                                                         AudioType type,
                                                         std::optional<int> group,
                                                         float gain,
                                                         bool loop,
                                                         std::optional<glm::vec3> position,
                                                         std::optional<SoundDistances> distances,
                                                         std::optional<float> pitchVariance) {
    if (!clip) {
        return nullptr;
    }
    return start(nullptr, nullptr, std::move(clip), type, group, gain, loop, std::move(position), distances, pitchVariance);
}

std::shared_ptr<AudioSource> AudioMixer::playPending(std::shared_ptr<IPendingClip> pending,
                                                     AudioType type,
                                                     std::optional<int> group,
                                                     float gain,
                                                     bool loop,
                                                     std::optional<glm::vec3> position,
                                                     std::optional<SoundDistances> distances,
                                                     std::optional<float> pitchVariance) {
    if (!pending) {
        return nullptr;
    }
    if (auto clip = pending->poll()) {
        return play(std::move(*clip), type, group, gain, loop, std::move(position), distances, pitchVariance);
    }
    return start(nullptr, std::move(pending), nullptr, type, group, gain, loop, std::move(position), distances, pitchVariance);
}

std::shared_ptr<AudioSource> AudioMixer::start(std::shared_ptr<AudioClip> clip,
                                               std::shared_ptr<IPendingClip> pending,
                                               std::shared_ptr<IncrementalClip> incremental,
                                               AudioType type,
                                               std::optional<int> group,
                                               float gain,
                                               bool loop,
                                               std::optional<glm::vec3> position,
                                               std::optional<SoundDistances> distances,
                                               std::optional<float> pitchVariance) {
    const bool positional = position.has_value();
    float variance = 0.0f;
    if (group) {
        const PriorityGroup row = priorityGroup(*group);
        if (!distances) {
            distances = SoundDistances {row.fullVolumeDistance, row.cutoffDistance};
        }
        variance = row.playbackVariance;
    }
    const bool inRange = !position || !distances ||
                         AudioSource::isWithinRange(*position, distances->cutoffDistance, _context.listenerPosition());
    const float startGain = gainByType(type, gain, positional, group);
    // The feed refills a sound by the system's clock, which stepped sounds
    // outrun. Those are refilled as they are rendered.
    const auto feed = _options.stepped ? nullptr : _feed;
    auto source = clip      ? std::make_shared<AudioSource>(std::move(clip), startGain, loop, std::move(position))
                  : pending ? std::make_shared<AudioSource>(std::move(pending), startGain, loop, std::move(position))
                            : std::make_shared<AudioSource>(std::move(incremental), feed, startGain, loop, std::move(position));

    ActiveSource active {source, type, group};
    active.gain = gain;
    active.positional = positional;
    if (positional) {
        active.distances = distances;
    }
    active.movieHeld = _soundsHeldForMovie && type != AudioType::Movie;
    active.modePaused = _modeKeptGroups && type != AudioType::Movie && !(group && _modeKeptGroups->count(*group) > 0);
    active.focusPaused = _focusLost;
    // The arbiter counts a sound from when it admits it, and only the sources
    // the mixer keeps are let go of later. One that fails to start before it
    // is kept is let go of here.
    struct SlotRelease {
        AudioMixer &mixer;
        ActiveSource &active;
        ~SlotRelease() { mixer.release(active); }
    } slotRelease {*this, active};
    if (group) {
        syncArbiter();
        ArbitedSource arbited;
        arbited.group = *group;
        arbited.looping = loop;
        arbited.streamed = _streamedGroups.count(*group) > 0;
        arbited.positional = positional;
        Admission admission = _arbiter.admit(arbited, inRange);
        active.slotId = admission.id;
        // A sound the admission displaced stops or waits, even when the new
        // sound finds no voice after all.
        applyChanges(admission.changes);
        if (!admission.id) {
            return source;
        }
        active.outOfRange = admission.slot == SourceSlot::Away;
    } else if (!inRange) {
        if (!loop) {
            return source;
        }
        active.outOfRange = true;
    }

    source->init();
    // A streamed positional source falls off by its own rule, so OpenAL's
    // distance attenuation is turned off for it.
    active.ownFalloff = positional && isStreamed(active) && active.distances &&
                        active.distances->cutoffDistance > active.distances->fullVolumeDistance;
    if (active.ownFalloff) {
        _context.stopDistanceAttenuation(*source);
        active.falloff = streamedFalloff(active);
        source->setGain(sourceGain(active));
    }
    _context.setReverbSend(*source, reverbSend(active));
    if (positional && _effectsOn) {
        _context.setAirAbsorption(*source, kAirAbsorptionFactor);
    }
    obstruct(active, true);
    if (distances) {
        source->setDistances(distances->fullVolumeDistance, distances->cutoffDistance);
    }
    if (pitchVariance) {
        variance = *pitchVariance;
    }
    if (variance > 0.0f) {
        source->setPitch(randomPitch(variance));
    }
    if (active.movieHeld || active.modePaused || active.focusPaused || active.outOfRange || heldBySlot(active)) {
        source->startPaused();
    } else {
        source->play();
    }
    _sources.push_back(active);
    active.slotId.reset();
    return source;
}

float AudioMixer::sourceGain(const ActiveSource &active) const {
    return gainByType(active.type, active.gain, active.positional, active.group) * active.falloff;
}

// Right behind the listener a streamed sound plays an eighth quieter.
static constexpr float kBehindListenerQuietening = 0.125f;

float AudioMixer::streamedFalloff(const ActiveSource &active) const {
    const SoundDistances &distances = *active.distances;
    const glm::vec3 toSource {*active.source->position() - _context.listenerPosition()};
    const float distance = glm::length(toSource);
    float level = 1.0f;
    if (distance > distances.fullVolumeDistance) {
        level *= std::max(0.0f, (distances.cutoffDistance - distance) /
                                    (distances.cutoffDistance - distances.fullVolumeDistance));
    }
    if (distance > 0.0f) {
        const float facing = glm::dot(toSource / distance, _context.listenerForward());
        if (facing < 0.0f) {
            level *= 1.0f + kBehindListenerQuietening * facing;
        }
    }
    return std::pow(level, kPositionalGainExponent);
}

float AudioMixer::gainByType(AudioType type, float gain, bool positional, std::optional<int> group) const {
    if (_options.muted) {
        return 0.0f;
    }
    int volume;
    switch (type) {
    case AudioType::Music:
        volume = _options.musicVolume;
        break;
    case AudioType::Voice:
        volume = _options.voiceVolume;
        break;
    case AudioType::Sound:
        volume = _options.soundVolume;
        break;
    case AudioType::Movie:
        volume = _options.movieVolume;
        break;
    default:
        volume = 85.0f;
        break;
    }
    float slider = type == AudioType::Music && _musicVolume ? *_musicVolume : volume / static_cast<float>(AudioOptions::kMaxVolume);
    // A sound in a priority group plays at the group's share of the loudest
    // volume, taken with the slider.
    if (group) {
        slider *= priorityGroup(*group).volume / static_cast<float>(kMaxVolume);
    }
    if (isAmbient(positional, group)) {
        slider *= _ambientScale;
    }
    // Ducked sounds play at a fifth of their volume.
    static constexpr float kDuckingFactor = 0.2f;
    if (_ducked && (type == AudioType::Music || (group && _duckedGroups.count(*group) != 0))) {
        slider *= kDuckingFactor;
    }
    const float bias = _options.bias2D3D;
    if (positional) {
        if (bias < 1.0f) {
            slider *= bias;
        }
        return std::pow(slider * gain, kPositionalGainExponent);
    }
    if (bias > 1.0f) {
        slider *= 2.0f - bias;
    }
    return slider * gain;
}

} // namespace audio

} // namespace reone
