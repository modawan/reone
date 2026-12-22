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

#include <gmock/gmock.h>

#include "reone/audio/clip.h"
#include "reone/audio/context.h"
#include "reone/audio/di/services.h"
#include "reone/audio/decoder.h"
#include "reone/audio/format/mp3decoder.h"
#include "reone/audio/mixer.h"

namespace reone {

namespace audio {

class MockAudioDecoder : public IAudioDecoder, boost::noncopyable {
public:
    MockAudioDecoder();
    ~MockAudioDecoder() override;

    MOCK_METHOD(std::optional<AudioClip::Frame>, decode, (), (override));
    MOCK_METHOD(void, rewind, (), (override));
};

class MockMp3DecoderFactory : public IMp3DecoderFactory, boost::noncopyable {
public:
    MockMp3DecoderFactory();
    ~MockMp3DecoderFactory() override;

    MOCK_METHOD(std::unique_ptr<IAudioDecoder>, create, (IInputStream & mp3), (override));
};

class MockContext : public IContext, boost::noncopyable {
public:
    MockContext();
    ~MockContext() override;

    MOCK_METHOD(glm::vec3, listenerPosition, (), (const, override));
    MOCK_METHOD(void, setListenerPosition, (glm::vec3), (override));
    MOCK_METHOD(glm::vec3, listenerForward, (), (const, override));
    MOCK_METHOD(void, stopDistanceAttenuation, (AudioSource &), (override));
    MOCK_METHOD(void, setListenerOrientation, (glm::vec3, glm::vec3), (override));
    MOCK_METHOD(void, setListenerGain, (float), (override));
    MOCK_METHOD(void, setEnvironment, (Environment), (override));
    MOCK_METHOD(void, setReverbOn, (bool), (override));
    MOCK_METHOD(void, setReverbSend, (AudioSource &, float), (override));
    MOCK_METHOD(bool, rendersObstruction, (), (const, override));
    MOCK_METHOD(void, setObstruction, (AudioSource &, float), (override));
    MOCK_METHOD(void, setAirAbsorption, (AudioSource &, float), (override));
    MOCK_METHOD(ReverbTier, reverbTier, (), (const, override));
};

/**
 * Opens \p context for a test that needs a real one. OpenAL Soft opens its
 * null backend, which renders nothing, so no sound hardware is needed; any
 * other OpenAL opens its default device. Returns false when no device opens,
 * and the test should then skip.
 */
bool openTestContext(Context &context);

/** A short silent mono clip, for a source a test plays without listening to it. */
std::shared_ptr<AudioClip> silentClip();

/** A clip being decoded, whose decoding the test ends when it likes. */
class TestPendingClip : public IPendingClip {
public:
    std::optional<std::shared_ptr<AudioClip>> poll() override { return result; }

    std::optional<std::shared_ptr<AudioClip>> result;
};

class MockAudioMixer : public IAudioMixer, boost::noncopyable {
public:
    MockAudioMixer();
    ~MockAudioMixer() override;

    MOCK_METHOD(void, render, (), (override));
    MOCK_METHOD(void, stop, (AudioType), (override));
    MOCK_METHOD(void, stopAll, (), (override));
    MOCK_METHOD(void, setSoundsHeldForMovie, (bool, const std::shared_ptr<AudioSource> &), (override));
    MOCK_METHOD(void, pauseSources, (const std::set<int> &), (override));
    MOCK_METHOD(void, resumeSources, (), (override));
    MOCK_METHOD(void, setPriorityGroups, (std::vector<PriorityGroup>), (override));
    MOCK_METHOD(void, setStreamedGroups, (std::set<int>), (override));
    MOCK_METHOD(void, setDryGroups, (std::set<int>), (override));
    MOCK_METHOD(void, setRoomReverb, (bool), (override));
    MOCK_METHOD(void, setEffectsOn, (bool), (override));
    MOCK_METHOD(void, setObstructionTest, (ObstructionTest), (override));
    MOCK_METHOD(void, invalidateObstruction, (), (override));
    MOCK_METHOD(void, setAmbientGroups, (std::set<int>), (override));
    MOCK_METHOD(void, setAmbientScale, (float), (override));
    MOCK_METHOD(void, jumpAmbientScale, (float), (override));
    MOCK_METHOD(PriorityGroup, priorityGroup, (int), (const, override));
    MOCK_METHOD(void, setFocusLost, (bool), (override));
    MOCK_METHOD(void, setMuted, (bool), (override));
    MOCK_METHOD(void, setVolume, (AudioType, int), (override));
    MOCK_METHOD(void, setMusicVolume, (float), (override));
    MOCK_METHOD(void, setDucked, (bool, const std::set<int> &), (override));
    MOCK_METHOD(std::shared_ptr<AudioSource>, play, (std::shared_ptr<AudioClip>, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>), (override));
    MOCK_METHOD(std::shared_ptr<AudioSource>, playPending, (std::shared_ptr<IPendingClip>, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>), (override));
};

class TestAudioModule : boost::noncopyable {
public:
    void init() {
        _context = std::make_unique<MockContext>();
        _mixer = std::make_unique<MockAudioMixer>();

        _services = std::make_unique<AudioServices>(*_context, *_mixer);
    }

    AudioServices &services() {
        return *_services;
    }

    MockAudioMixer &mixer() {
        return *_mixer;
    }

private:
    std::unique_ptr<MockContext> _context;
    std::unique_ptr<MockAudioMixer> _mixer;

    std::unique_ptr<AudioServices> _services;
};

} // namespace audio

} // namespace reone
