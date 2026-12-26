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

#include "system.h"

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
    MOCK_METHOD(bool, followDevice, (), (override));
};

/** Keeps every device the tests open from being heard. A test that opens one by itself calls it first. */
void useSilentDevices();

/** Waits until the workers have done all they were given. */
void letWorkersFinish(const JobService &jobs);

/**
 * Opens \p context for a test that needs a real one. OpenAL Soft opens its
 * null backend, which renders nothing, so no sound hardware is needed; any
 * other OpenAL opens its default device. Returns false when no device opens,
 * and the test should then skip. With \p stepped its device plays on only as
 * the context is told to, where OpenAL Soft is the OpenAL found.
 */
bool openTestContext(Context &context, bool stepped = false);

/** The samples in a second of a silent clip, a rate common in the games' sounds. */
constexpr int kSilentClipRate = 22050;

/** A silent mono clip, for a source a test plays without listening to it. Short unless \p samples says how long. */
std::shared_ptr<AudioClip> silentClip(size_t samples = 64);

/** A clip being decoded, whose decoding the test ends when it likes. */
class TestPendingClip : public IPendingClip {
public:
    std::optional<std::shared_ptr<AudioClip>> poll() override { return result; }

    std::optional<std::shared_ptr<AudioClip>> result;
};

/**
 * A sound for a test to decode: mono, 8 bits. At its default thousand
 * samples a second a byte of it is a millisecond. Its samples count up, so
 * that one lost, repeated or out of place shows.
 */
class TestSound : public std::enable_shared_from_this<TestSound>, boost::noncopyable {
public:
    struct Script {
        /** How many samples the sound has. */
        size_t length {0};
        int sampleRate {1000};
        /** How many samples a run holds. */
        size_t runLength {25};
        /** Decoding throws when it comes to this sample. */
        std::optional<size_t> failsAt;
        /** Runs with no samples given before the sound's first sample. */
        int emptyRunsFirst {0};
        /** How many times through the sound gives its samples; started over after that, it gives none. */
        std::optional<int> timesWithSound;
        /**
         * At each of these samples, in order, the sound changes between 8
         * and 16 bits a sample: another format to the device, and the same
         * sound to the ear.
         */
        std::vector<size_t> widthChangesAt;
        /** What a decoder of the sound says it holds of the sound as stored. */
        size_t inputBytes {0};
    };

    explicit TestSound(Script script) :
        _script(std::move(script)) {
    }

    /** Opens a decoder of the sound, which keeps the sound. */
    IncrementalClip::Source source();

    /** The whole sound. */
    ByteBuffer samples() const;

    /** How far into the sound any decoder of it has come, in samples. */
    size_t decoded() const { return _decoded; }

    /** While held, a decoder of the sound waits where it is before its next run. */
    void hold(bool hold) {
        if (!hold) {
            _holdAt = 0;
        }
        _hold = hold;
    }
    /** A decoder of the sound is waiting to be let go. */
    bool held() const { return _held; }
    /** At this sample, once, a decoder gives as many runs with no samples as end a job. */
    void giveNothingAt(size_t sample) { _nothingAt = sample; }
    /** A decoder that has come to this sample waits there until the sound is no longer held. */
    void holdAt(size_t sample) {
        _holdAt = sample;
        _hold = true;
    }

    SampleFormat format() const { return SampleFormat {1, _script.sampleRate, SampleType::Uint8}; }

private:
    class Decoder;

    Script _script;
    std::atomic<size_t> _decoded {0};
    std::atomic_bool _hold {false};
    std::atomic<size_t> _holdAt {0};
    std::atomic_bool _held {false};
    std::atomic<size_t> _nothingAt {std::numeric_limits<size_t>::max()};
};

/**
 * An OpenAL Soft device that plays only as far as a test tells it to, and
 * gives the test what it played: mono, kRate samples a second. It needs no
 * sound hardware. While one is open, OpenAL calls go to it.
 */
class TestDevice : boost::noncopyable {
public:
    static constexpr int kRate = 8000;

    /** A call a source makes of the device. */
    enum class Call {
        State,
        Processed,
        Offset,
        Unqueue,
        Queue
    };

    /**
     * Whether a test can step in between a source's calls of the device, to
     * have the device play on between two of them. It cannot on Windows,
     * where those calls do not pass through the test program.
     */
    static bool stepsIn();
    /** Called before each such call a source makes, while it is set. */
    static std::function<void(Call)> beforeCall;
    /**
     * While set, a source started on the device is not started: what a
     * device that is no longer there does. Only where a test can step in.
     */
    static std::atomic_bool startsNothing;

    /** The names OpenAL gave to sources and buffers it made. */
    struct Names {
        std::set<uint32_t> sources;
        std::set<uint32_t> buffers;
    };
    /**
     * Where the names of what OpenAL makes are put, while it is set. Only
     * where a test can step in.
     */
    static Names *made;

    ~TestDevice();

    /** False when this OpenAL has no such device, and the test should then skip. */
    bool open();

    /** Plays on for \p samples samples, and gives them. */
    std::vector<float> play(int samples);

    /** What the device plays for a sample of a test sound. */
    static float played(char sample) { return (static_cast<unsigned char>(sample) - 128) / 128.0f; }

private:
    void *_device {nullptr};
    void *_context {nullptr};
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
    MOCK_METHOD(std::shared_ptr<AudioSource>, playIncremental, (std::shared_ptr<IncrementalClip>, AudioType, std::optional<int>, float, bool, std::optional<glm::vec3>, std::optional<SoundDistances>, std::optional<float>), (override));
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
