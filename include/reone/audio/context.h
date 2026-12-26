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

#include <atomic>
#include <chrono>
#include <thread>

#include "types.h"

namespace reone {

namespace audio {

class AudioSource;

/** The direct-path low-pass an obstruction sets: the level of the whole sound, and the share of that its highs keep. */
struct ObstructionLowpass {
    float gain {1.0f};
    float gainHF {1.0f};
};

/** The low-pass for \p obstruction, from 0 for nothing in the way to 1 for fully blocked. */
ObstructionLowpass obstructionLowpass(float obstruction);

/** The fullest reverb the device renders, which decides how much of an environment is heard. */
enum class ReverbTier {
    /** No effects extension or no auxiliary send: every sound is dry. */
    None,
    /** EFX's standard reverb, which carries EAX 2's properties. */
    Reverb,
    /** EFX's EAX reverb, which carries EAX 3's properties. */
    EaxReverb
};

class IContext {
public:
    virtual ~IContext() = default;

    /** Where every positional sound is heard from. */
    virtual glm::vec3 listenerPosition() const = 0;

    virtual void setListenerPosition(glm::vec3 position) = 0;
    /** Where the listener faces; zero until it is turned. */
    virtual glm::vec3 listenerForward() const = 0;
    /** Turns the listener to face \p forward with \p up above it, both unit vectors. */
    virtual void setListenerOrientation(glm::vec3 forward, glm::vec3 up) = 0;
    /** Scales the gain of every sound. */
    virtual void setListenerGain(float gain) = 0;

    /**
     * Renders \p environment from now on. Standard reverb takes only the
     * preset's EAX 2 properties. Does nothing without a reverb.
     */
    virtual void setEnvironment(Environment environment) = 0;
    /**
     * Renders the rooms' environments, or with \p on false none at all: the
     * reverb leaves its slot, which then costs nothing, and every send to it
     * is skipped. An environment set while off is heard once it is on again.
     * Does nothing without a reverb.
     */
    virtual void setReverbOn(bool on) = 0;

    /**
     * Sends \p gain, from 0 to 1, of \p source to the reverb; 0 detaches it.
     * Does nothing without a reverb, or before the source is inited.
     */
    virtual void setReverbSend(AudioSource &source, float gain) = 0;

    /**
     * Stops OpenAL quietening \p source with distance, for a source whose
     * gain carries its own falloff. Its air absorption still follows the
     * distance wherever sources can each have a distance model; elsewhere
     * the source is given no rolloff. Does nothing before it is inited.
     */
    virtual void stopDistanceAttenuation(AudioSource &source) = 0;

    /** Whether setObstruction is heard: the device has the effects extension. */
    virtual bool rendersObstruction() const = 0;
    /**
     * Dulls \p source by \p obstruction, from 0 for nothing in the way to 1
     * for fully blocked, through obstructionLowpass. Its reverb is left alone.
     * Does nothing unless rendersObstruction, or before the source is inited.
     */
    virtual void setObstruction(AudioSource &source, float obstruction) = 0;

    /**
     * Has \p source lose its highs with distance by \p factor of the air
     * absorption EFX models, 0 for none. Does nothing without the effects
     * extension, or before the source is inited.
     */
    virtual void setAirAbsorption(AudioSource &source, float factor) = 0;

    /** The fullest reverb the device renders. */
    virtual ReverbTier reverbTier() const = 0;

    /**
     * Keeps the sound on a device that is there: one that is lost, as when
     * headphones are unplugged, is left for the system's default device, and
     * so is one that is the default no longer. With no device to go to, it
     * tries again every second. Called at every render; it never waits for a
     * device to open.
     *
     * @return whether what plays is heard. While it is not, every source
     *         stays where it is and counts as playing.
     */
    virtual bool followDevice() = 0;
};

class Context : public IContext, boost::noncopyable {
public:
    ~Context() { deinit(); }

    /**
     * Opens the default device and makes its context current, then sets up
     * the obstruction filter and the reverb slot at the fullest tier the
     * device takes.
     *
     * With \p stepped it opens a device that is heard by nobody and plays on
     * only as advance() says. Only OpenAL Soft has one; any other OpenAL opens
     * the default device.
     *
     * Throws std::runtime_error when the device or context cannot be opened.
     * A device without effects is not an error: its tier is ReverbTier::None.
     */
    void init(bool stepped = false);
    void deinit();

    /** Plays every sound on by \p seconds on a stepped device. Does nothing on any other. */
    void advance(float seconds);
    /** The time the device plays by: what a stepped one has been advanced, and the system's clock for any other. */
    std::chrono::steady_clock::time_point now() const;

    glm::vec3 listenerPosition() const override { return _listenerPosition; }

    void setListenerPosition(glm::vec3 position) override;
    glm::vec3 listenerForward() const override { return _listenerForward; }
    void setListenerOrientation(glm::vec3 forward, glm::vec3 up) override;
    void setListenerGain(float gain) override;

    ReverbTier reverbTier() const override { return _reverbTier; }

    void setEnvironment(Environment environment) override;
    void setReverbOn(bool on) override;
    void setReverbSend(AudioSource &source, float gain) override;
    void stopDistanceAttenuation(AudioSource &source) override;
    bool rendersObstruction() const override { return _obstructionFilter != 0; }
    void setObstruction(AudioSource &source, float obstruction) override;
    void setAirAbsorption(AudioSource &source, float factor) override;
    bool followDevice() override;

private:
    /**
     * OpenAL's device and context. They are held opaque so that this header
     * needs no OpenAL, whose implementations name the two types differently.
     */
    void *_device {nullptr};
    void *_context {nullptr};
    /** The device plays on only as advance() says. */
    bool _stepped {false};
    /** The seconds a stepped device has been advanced. */
    double _advanced {0.0};
    /** Takes what a stepped device renders. */
    std::vector<uint8_t> _rendered;

    ReverbTier _reverbTier {ReverbTier::None};
    /** See setReverbOn. */
    bool _reverbOn {true};
    /** The reverb effect and the slot that renders it; 0 at ReverbTier::None. */
    uint32_t _reverbEffect {0};
    uint32_t _reverbSlot {0};
    /** The filter a reverb send carries its gain in. */
    uint32_t _reverbSendFilter {0};
    /** The filter an obstructed source's direct path goes through. */
    uint32_t _obstructionFilter {0};
    /** Opens the device anew on the system's default; none where OpenAL can't. Held opaque, as the device is. */
    void *_reopenDevice {nullptr};
    /** The device was there when last looked at. */
    bool _deviceConnected {true};
    /** The system has named another default device since the last look. Set from a thread of OpenAL's. */
    std::atomic<bool> _defaultDeviceChanged {false};
    /** Opens the device, which can take a second; joinable until followDevice has seen that it is done. */
    std::thread _reopening;
    std::atomic<bool> _reopened {false};
    /** When a lost device is next tried again. */
    std::chrono::steady_clock::time_point _nextReopening;
    /** Each source can be given its own distance model. */
    bool _sourceDistanceModels {false};

    glm::vec3 _listenerPosition {0.0f};
    glm::vec3 _listenerForward {0.0f};
    glm::vec3 _listenerUp {0.0f};

    void initEffects();
    void deinitEffects();
    void initFollowing();
    void deinitFollowing();
};

} // namespace audio

} // namespace reone
