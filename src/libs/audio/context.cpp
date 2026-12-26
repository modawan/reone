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

#include "reone/audio/context.h"

#include "reone/audio/source.h"
#include "reone/system/framerate.h"
#include "reone/system/logutil.h"
#include "reone/system/threadutil.h"

#include "al.h"
#include "alc.h"

// Only OpenAL Soft has the effects extension, and its library exports the EFX
// functions. FindOpenAL defines R_ENABLE_EFX when it is the OpenAL found.
#ifdef R_ENABLE_EFX
#define AL_ALEXT_PROTOTYPES
#include "alext.h"
#include "efx-presets.h"
#include "efx.h"
#endif

namespace reone {

namespace audio {

static_assert(std::is_same_v<ALuint, uint32_t>, "the context hands its uint32_t names to OpenAL as ALuint");

#ifdef R_ENABLE_EFX
// Nobody hears a stepped device, so it renders one channel of bytes at a low
// rate. The samples in a fixed step are arbitrary, but whole.
static constexpr ALCint kSamplesPerStep = 400;
static constexpr ALCint kSteppedRate = kSamplesPerStep * static_cast<ALCint>(kReferenceFrameRate);
static constexpr ALCint kSteppedAttributes[] {
    ALC_FREQUENCY, kSteppedRate,
    ALC_FORMAT_CHANNELS_SOFT, ALC_MONO_SOFT,
    ALC_FORMAT_TYPE_SOFT, ALC_UNSIGNED_BYTE_SOFT,
    0};
#endif

void Context::init(bool stepped) {
    checkMainThread();
    const ALCint *attributes = nullptr;
#ifdef R_ENABLE_EFX
    if (stepped && alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback") == ALC_TRUE) {
        _device = alcLoopbackOpenDeviceSOFT(nullptr);
        _stepped = _device != nullptr;
        attributes = _stepped ? kSteppedAttributes : nullptr;
    }
#endif
    if (stepped && !_stepped) {
        warn("No stepped sound device: sounds play in real time", LogChannel::Audio);
    }
    if (!_device) {
        _device = alcOpenDevice(nullptr);
    }
    if (!_device) {
        throw std::runtime_error("alcOpenDevice failed");
    }
    _context = alcCreateContext(static_cast<ALCdevice *>(_device), attributes);
    if (!_context) {
        throw std::runtime_error("alcCreateContext failed");
    }
    alcMakeContextCurrent(static_cast<ALCcontext *>(_context));
    initEffects();
    initFollowing();
}

static const char *describeReverbTier(ReverbTier tier) {
    switch (tier) {
    case ReverbTier::None:
        return "none";
    case ReverbTier::Reverb:
        return "standard reverb";
    case ReverbTier::EaxReverb:
        return "EAX reverb";
    }
    return "none";
}

#ifdef R_ENABLE_EFX
// Indexed by Environment.
static const EFXEAXREVERBPROPERTIES kEnvironmentPresets[] {
    EFX_REVERB_PRESET_GENERIC,
    EFX_REVERB_PRESET_PADDEDCELL,
    EFX_REVERB_PRESET_ROOM,
    EFX_REVERB_PRESET_BATHROOM,
    EFX_REVERB_PRESET_LIVINGROOM,
    EFX_REVERB_PRESET_STONEROOM,
    EFX_REVERB_PRESET_AUDITORIUM,
    EFX_REVERB_PRESET_CONCERTHALL,
    EFX_REVERB_PRESET_CAVE,
    EFX_REVERB_PRESET_ARENA,
    EFX_REVERB_PRESET_HANGAR,
    EFX_REVERB_PRESET_CARPETEDHALLWAY,
    EFX_REVERB_PRESET_HALLWAY,
    EFX_REVERB_PRESET_STONECORRIDOR,
    EFX_REVERB_PRESET_ALLEY,
    EFX_REVERB_PRESET_FOREST,
    EFX_REVERB_PRESET_CITY,
    EFX_REVERB_PRESET_MOUNTAINS,
    EFX_REVERB_PRESET_QUARRY,
    EFX_REVERB_PRESET_PLAIN,
    EFX_REVERB_PRESET_PARKINGLOT,
    EFX_REVERB_PRESET_SEWERPIPE,
    EFX_REVERB_PRESET_UNDERWATER};
static_assert(std::size(kEnvironmentPresets) == static_cast<size_t>(Environment::Underwater) + 1);

static void loadEaxReverb(ALuint effect, const EFXEAXREVERBPROPERTIES &preset) {
    alEffectf(effect, AL_EAXREVERB_DENSITY, preset.flDensity);
    alEffectf(effect, AL_EAXREVERB_DIFFUSION, preset.flDiffusion);
    alEffectf(effect, AL_EAXREVERB_GAIN, preset.flGain);
    alEffectf(effect, AL_EAXREVERB_GAINHF, preset.flGainHF);
    alEffectf(effect, AL_EAXREVERB_GAINLF, preset.flGainLF);
    alEffectf(effect, AL_EAXREVERB_DECAY_TIME, preset.flDecayTime);
    alEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, preset.flDecayHFRatio);
    alEffectf(effect, AL_EAXREVERB_DECAY_LFRATIO, preset.flDecayLFRatio);
    alEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, preset.flReflectionsGain);
    alEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, preset.flReflectionsDelay);
    alEffectfv(effect, AL_EAXREVERB_REFLECTIONS_PAN, preset.flReflectionsPan);
    alEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, preset.flLateReverbGain);
    alEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, preset.flLateReverbDelay);
    alEffectfv(effect, AL_EAXREVERB_LATE_REVERB_PAN, preset.flLateReverbPan);
    alEffectf(effect, AL_EAXREVERB_ECHO_TIME, preset.flEchoTime);
    alEffectf(effect, AL_EAXREVERB_ECHO_DEPTH, preset.flEchoDepth);
    alEffectf(effect, AL_EAXREVERB_MODULATION_TIME, preset.flModulationTime);
    alEffectf(effect, AL_EAXREVERB_MODULATION_DEPTH, preset.flModulationDepth);
    alEffectf(effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, preset.flAirAbsorptionGainHF);
    alEffectf(effect, AL_EAXREVERB_HFREFERENCE, preset.flHFReference);
    alEffectf(effect, AL_EAXREVERB_LFREFERENCE, preset.flLFReference);
    alEffectf(effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, preset.flRoomRolloffFactor);
    alEffecti(effect, AL_EAXREVERB_DECAY_HFLIMIT, preset.iDecayHFLimit);
}

// Standard reverb has no LF, echo, modulation or pan controls, and no
// reference frequencies. The rest it shares with EAX reverb.
static void loadStandardReverb(ALuint effect, const EFXEAXREVERBPROPERTIES &preset) {
    alEffectf(effect, AL_REVERB_DENSITY, preset.flDensity);
    alEffectf(effect, AL_REVERB_DIFFUSION, preset.flDiffusion);
    alEffectf(effect, AL_REVERB_GAIN, preset.flGain);
    alEffectf(effect, AL_REVERB_GAINHF, preset.flGainHF);
    alEffectf(effect, AL_REVERB_DECAY_TIME, preset.flDecayTime);
    alEffectf(effect, AL_REVERB_DECAY_HFRATIO, preset.flDecayHFRatio);
    alEffectf(effect, AL_REVERB_REFLECTIONS_GAIN, preset.flReflectionsGain);
    alEffectf(effect, AL_REVERB_REFLECTIONS_DELAY, preset.flReflectionsDelay);
    alEffectf(effect, AL_REVERB_LATE_REVERB_GAIN, preset.flLateReverbGain);
    alEffectf(effect, AL_REVERB_LATE_REVERB_DELAY, preset.flLateReverbDelay);
    alEffectf(effect, AL_REVERB_AIR_ABSORPTION_GAINHF, preset.flAirAbsorptionGainHF);
    alEffectf(effect, AL_REVERB_ROOM_ROLLOFF_FACTOR, preset.flRoomRolloffFactor);
    alEffecti(effect, AL_REVERB_DECAY_HFLIMIT, preset.iDecayHFLimit);
}
#endif

void Context::setEnvironment(Environment environment) {
#ifdef R_ENABLE_EFX
    const auto &preset = kEnvironmentPresets[static_cast<size_t>(environment)];
    switch (_reverbTier) {
    case ReverbTier::None:
        return;
    case ReverbTier::Reverb:
        loadStandardReverb(_reverbEffect, preset);
        break;
    case ReverbTier::EaxReverb:
        loadEaxReverb(_reverbEffect, preset);
        break;
    }
    // A slot renders its own copy of the effect, so changed properties reach
    // it only when the effect is loaded into it again. While the reverb is
    // off the effect keeps them until it goes back in.
    if (_reverbOn) {
        alAuxiliaryEffectSloti(_reverbSlot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(_reverbEffect));
    }
#else
    // Without the effects extension there is no environment to render.
    static_cast<void>(environment);
#endif
}

void Context::setReverbOn(bool on) {
    _reverbOn = on;
#ifdef R_ENABLE_EFX
    if (_reverbTier == ReverbTier::None) {
        return;
    }
    // The slot takes the effect's name as an ALint, the API's signature.
    alAuxiliaryEffectSloti(_reverbSlot, AL_EFFECTSLOT_EFFECT, on ? static_cast<ALint>(_reverbEffect) : AL_EFFECT_NULL);
#endif
}

void Context::setReverbSend(AudioSource &source, float gain) {
#ifdef R_ENABLE_EFX
    const ALuint name = source.alSource();
    if (_reverbTier == ReverbTier::None || name == 0) {
        return;
    }
    if (gain <= 0.0f) {
        alSource3i(name, AL_AUXILIARY_SEND_FILTER, AL_EFFECTSLOT_NULL, 0, AL_FILTER_NULL);
        return;
    }
    // A source keeps a copy of the filter it is given, so one filter serves
    // every send.
    alFilterf(_reverbSendFilter, AL_LOWPASS_GAIN, std::min(gain, 1.0f));
    alSource3i(name, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(_reverbSlot), 0, static_cast<ALint>(_reverbSendFilter));
#else
    static_cast<void>(source);
    static_cast<void>(gain);
#endif
}

// Full obstruction takes the highs down 20 dB and the lows 5 dB, and both
// fall linearly in decibels on the way.
static constexpr float kFullObstructionHighsDb = -20.0f;
static constexpr float kFullObstructionLowsDb = -5.0f;

ObstructionLowpass obstructionLowpass(float obstruction) {
    const float amount = std::clamp(obstruction, 0.0f, 1.0f);
    const float lowsDb = amount * kFullObstructionLowsDb;
    const float highsDb = amount * kFullObstructionHighsDb;
    // The filter's high-frequency gain applies on top of its overall gain.
    return {std::pow(10.0f, lowsDb / 20.0f), std::pow(10.0f, (highsDb - lowsDb) / 20.0f)};
}

// OpenAL measures air absorption by distance times rolloff, so a source
// kept from attenuating by its distance model still absorbs.
void Context::stopDistanceAttenuation(AudioSource &source) {
    const ALuint name = source.alSource();
    if (name == 0) {
        return;
    }
#ifdef R_ENABLE_EFX
    if (_sourceDistanceModels) {
        alSourcei(name, AL_DISTANCE_MODEL, AL_NONE);
        return;
    }
#endif
    alSourcef(name, AL_ROLLOFF_FACTOR, 0.0f);
}

void Context::setObstruction(AudioSource &source, float obstruction) {
#ifdef R_ENABLE_EFX
    const ALuint name = source.alSource();
    if (_obstructionFilter == 0 || name == 0) {
        return;
    }
    if (obstruction <= 0.0f) {
        alSourcei(name, AL_DIRECT_FILTER, AL_FILTER_NULL);
        return;
    }
    const ObstructionLowpass lowpass = obstructionLowpass(obstruction);
    alFilterf(_obstructionFilter, AL_LOWPASS_GAIN, lowpass.gain);
    alFilterf(_obstructionFilter, AL_LOWPASS_GAINHF, lowpass.gainHF);
    alSourcei(name, AL_DIRECT_FILTER, static_cast<ALint>(_obstructionFilter));
#else
    static_cast<void>(source);
    static_cast<void>(obstruction);
#endif
}

void Context::setAirAbsorption(AudioSource &source, float factor) {
#ifdef R_ENABLE_EFX
    // The obstruction filter is made exactly when the device has the
    // effects extension.
    const ALuint name = source.alSource();
    if (_obstructionFilter == 0 || name == 0) {
        return;
    }
    alSourcef(name, AL_AIR_ABSORPTION_FACTOR, std::clamp(factor, AL_MIN_AIR_ABSORPTION_FACTOR, AL_MAX_AIR_ABSORPTION_FACTOR));
#else
    static_cast<void>(source);
    static_cast<void>(factor);
#endif
}

void Context::initEffects() {
#ifdef R_ENABLE_EFX
    if (alIsExtensionPresent("AL_EXT_source_distance_model") == AL_TRUE) {
        alEnable(AL_SOURCE_DISTANCE_MODEL);
        _sourceDistanceModels = true;
    }
    ALCint sends = 0;
    if (alcIsExtensionPresent(static_cast<ALCdevice *>(_device), ALC_EXT_EFX_NAME) == ALC_TRUE) {
        alcGetIntegerv(static_cast<ALCdevice *>(_device), ALC_MAX_AUXILIARY_SENDS, 1, &sends);
        alGenFilters(1, &_obstructionFilter);
        alFilteri(_obstructionFilter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
    }
    if (sends > 0) {
        alGenEffects(1, &_reverbEffect);
        // An effect type the device does not render is refused with an
        // error, so the fullest is tried first.
        alGetError();
        alEffecti(_reverbEffect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
        if (alGetError() == AL_NO_ERROR) {
            _reverbTier = ReverbTier::EaxReverb;
        } else {
            alEffecti(_reverbEffect, AL_EFFECT_TYPE, AL_EFFECT_REVERB);
            if (alGetError() == AL_NO_ERROR) {
                _reverbTier = ReverbTier::Reverb;
            }
        }
        // A device can be out of slots, and then there is no reverb either.
        if (_reverbTier != ReverbTier::None) {
            alGenAuxiliaryEffectSlots(1, &_reverbSlot);
            if (alGetError() != AL_NO_ERROR) {
                _reverbSlot = 0;
                _reverbTier = ReverbTier::None;
            }
        }
        if (_reverbTier == ReverbTier::None) {
            alDeleteEffects(1, &_reverbEffect);
            _reverbEffect = 0;
        } else {
            setEnvironment(Environment::Generic);
            alGenFilters(1, &_reverbSendFilter);
            alFilteri(_reverbSendFilter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
        }
    }
#endif
    info(std::string("Audio reverb: ") + describeReverbTier(_reverbTier), LogChannel::Audio);
}

void Context::deinitEffects() {
#ifdef R_ENABLE_EFX
    if (_reverbSendFilter) {
        alDeleteFilters(1, &_reverbSendFilter);
        _reverbSendFilter = 0;
    }
    if (_obstructionFilter) {
        alDeleteFilters(1, &_obstructionFilter);
        _obstructionFilter = 0;
    }
    if (_reverbSlot) {
        alDeleteAuxiliaryEffectSlots(1, &_reverbSlot);
        _reverbSlot = 0;
    }
    if (_reverbEffect) {
        alDeleteEffects(1, &_reverbEffect);
        _reverbEffect = 0;
    }
#endif
    _reverbTier = ReverbTier::None;
}

void Context::deinit() {
    checkMainThread();
    deinitFollowing();
    if (_context) {
        deinitEffects();
        alcMakeContextCurrent(nullptr);
        alcDestroyContext(static_cast<ALCcontext *>(_context));
        _context = nullptr;
    }
    if (_device) {
        alcCloseDevice(static_cast<ALCdevice *>(_device));
        _device = nullptr;
    }
    _stepped = false;
    _advanced = 0.0;
}

void Context::advance(float seconds) {
#ifdef R_ENABLE_EFX
    if (!_stepped) {
        return;
    }
    // Counted from the start each time, so that what a frame rounds away the
    // next one plays.
    const auto samplesPlayed = [this]() { return static_cast<int64_t>(_advanced * kSteppedRate); };
    const int64_t before = samplesPlayed();
    _advanced += seconds;
    const auto samples = static_cast<ALCsizei>(samplesPlayed() - before);
    _rendered.resize(static_cast<size_t>(samples));
    alcRenderSamplesSOFT(static_cast<ALCdevice *>(_device), _rendered.data(), samples);
#else
    static_cast<void>(seconds);
#endif
}

std::chrono::steady_clock::time_point Context::now() const {
    using namespace std::chrono;
    if (!_stepped) {
        return steady_clock::now();
    }
    return steady_clock::time_point(duration_cast<steady_clock::duration>(duration<double>(_advanced)));
}

// PulseAudio, PipeWire and Core Audio move what plays on the default device
// along as another becomes it. Windows leaves it where it is.
#if defined(R_ENABLE_EFX) && defined(_WIN32) && defined(ALC_SOFT_system_events)
#define R_FOLLOW_DEFAULT_DEVICE
#endif

#ifdef R_FOLLOW_DEFAULT_DEVICE
static constexpr ALCenum kDefaultDeviceEvent = ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT;

// Comes on a thread that may call nothing of OpenAL. \p userParam is the
// context's _defaultDeviceChanged.
static void ALC_APIENTRY onDeviceEvent(ALCenum eventType, ALCenum deviceType, ALCdevice *, ALCsizei, const ALCchar *, void *userParam) noexcept {
    if (eventType == kDefaultDeviceEvent && deviceType == ALC_PLAYBACK_DEVICE_SOFT) {
        static_cast<std::atomic<bool> *>(userParam)->store(true);
    }
}

static void listenToDeviceEvents(ALCEVENTPROCTYPESOFT callback, void *userParam) {
    if (alcIsExtensionPresent(nullptr, "ALC_SOFT_system_events") != ALC_TRUE) {
        return;
    }
    const auto setCallback = reinterpret_cast<LPALCEVENTCALLBACKSOFT>(alcGetProcAddress(nullptr, "alcEventCallbackSOFT"));
    const auto control = reinterpret_cast<LPALCEVENTCONTROLSOFT>(alcGetProcAddress(nullptr, "alcEventControlSOFT"));
    if (setCallback && control) {
        setCallback(callback, userParam);
        control(1, &kDefaultDeviceEvent, callback ? ALC_TRUE : ALC_FALSE);
    }
}
#endif

// OpenAL Soft hands out the functions of these extensions only by name: its
// library does not export them.
void Context::initFollowing() {
    _deviceConnected = true;
    _defaultDeviceChanged = false;
    _nextReopening = {};
#if defined(R_ENABLE_EFX) && defined(ALC_SOFT_reopen_device)
    // A stepped device is no one's to lose or to move away from.
    if (_stepped) {
        return;
    }
    auto device = static_cast<ALCdevice *>(_device);
    if (alcIsExtensionPresent(device, "ALC_SOFT_reopen_device") != ALC_TRUE) {
        return;
    }
    _reopenDevice = alcGetProcAddress(device, "alcReopenDeviceSOFT");
    if (!_reopenDevice) {
        return;
    }
    // A lost device stops every source, unless told to hold them for the
    // device that comes next.
    if (alIsExtensionPresent("AL_SOFTX_hold_on_disconnect") == AL_TRUE ||
        alIsExtensionPresent("AL_SOFT_hold_on_disconnect") == AL_TRUE) {
        alDisable(alGetEnumValue("AL_STOP_SOURCES_ON_DISCONNECT_SOFT"));
    }
#ifdef R_FOLLOW_DEFAULT_DEVICE
    listenToDeviceEvents(&onDeviceEvent, &_defaultDeviceChanged);
#endif
#endif
}

void Context::deinitFollowing() {
#ifdef R_FOLLOW_DEFAULT_DEVICE
    if (_reopenDevice) {
        listenToDeviceEvents(nullptr, nullptr);
    }
#endif
    if (_reopening.joinable()) {
        _reopening.join();
    }
    _reopenDevice = nullptr;
}

// While the device opens, asking it anything through ALC would wait for that.
bool Context::followDevice() {
#if defined(R_ENABLE_EFX) && defined(ALC_SOFT_reopen_device)
    static constexpr std::chrono::seconds kReopenInterval {1};
    if (!_reopenDevice) {
        return true;
    }
    if (_reopening.joinable()) {
        if (!_reopened) {
            return false;
        }
        _reopening.join();
        _nextReopening = std::chrono::steady_clock::now() + kReopenInterval;
    }
    auto device = static_cast<ALCdevice *>(_device);
    ALCint state = ALC_TRUE;
    alcGetIntegerv(device, ALC_CONNECTED, 1, &state);
    const bool connected = state != ALC_FALSE;
    if (connected != std::exchange(_deviceConnected, connected)) {
        if (connected) {
            info("Audio device found", LogChannel::Audio);
        } else {
            warn("Audio device lost", LogChannel::Audio);
        }
    }
    const bool defaultChanged = _defaultDeviceChanged.exchange(false);
    if (connected && !defaultChanged) {
        return true;
    }
    if (!defaultChanged && std::chrono::steady_clock::now() < _nextReopening) {
        return false;
    }
    // A device that can't be left for another plays on as it was.
    _reopened = false;
    _reopening = startThread("audio device", [this, device]() {
        reinterpret_cast<LPALCREOPENDEVICESOFT>(_reopenDevice)(device, nullptr, nullptr);
        _reopened = true;
    });
    return false;
#else
    return true;
#endif
}

void Context::setListenerPosition(glm::vec3 position) {
    if (_listenerPosition == position) {
        return;
    }
    alListener3f(AL_POSITION, position.x, position.y, position.z);
    _listenerPosition = std::move(position);
}

void Context::setListenerOrientation(glm::vec3 forward, glm::vec3 up) {
    if (_listenerForward == forward && _listenerUp == up) {
        return;
    }
    const float orientation[] {forward.x, forward.y, forward.z, up.x, up.y, up.z};
    alListenerfv(AL_ORIENTATION, orientation);
    _listenerForward = forward;
    _listenerUp = up;
}

void Context::setListenerGain(float gain) {
    alListenerf(AL_GAIN, gain);
}

} // namespace audio

} // namespace reone
