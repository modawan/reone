/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include "../fixtures/audio.h"

#include "reone/audio/context.h"
#include "reone/audio/di/module.h"
#include "reone/audio/source.h"
#include "reone/system/threadutil.h"

#include "al.h"
#ifdef R_ENABLE_EFX
#define AL_ALEXT_PROTOTYPES
#include "alext.h"
#include "efx-presets.h"
#include "efx.h"
#endif

using namespace reone;
using namespace reone::audio;

TEST(AudioContext, opens_the_fullest_reverb_the_device_renders_and_frees_it) {
#ifndef R_ENABLE_EFX
    GTEST_SKIP() << "the OpenAL found has no effects extension";
#endif
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    EXPECT_EQ(context.reverbTier(), ReverbTier::EaxReverb);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);

    context.deinit();
    EXPECT_EQ(context.reverbTier(), ReverbTier::None);
}

TEST(AudioContext, turns_the_listener_to_the_orientation_given) {
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }

    context.setListenerOrientation(glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));

    float orientation[6] {};
    alGetListenerfv(AL_ORIENTATION, orientation);
    EXPECT_FLOAT_EQ(orientation[1], 1.0f);
    EXPECT_FLOAT_EQ(orientation[2], 0.0f);
    EXPECT_FLOAT_EQ(orientation[5], 1.0f);
}

// Half a minute of sound, played in frames of a length that is no whole number
// of samples, ends when their time adds up to it.
TEST(AudioContext, plays_a_stepped_sound_on_only_as_it_is_told) {
#ifndef R_ENABLE_EFX
    GTEST_SKIP() << "only OpenAL Soft has a stepped device";
#endif
    Context context;
    if (!openTestContext(context, /*stepped=*/true)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    constexpr int kSeconds = 30;
    AudioSource source(silentClip(kSeconds * kSilentClipRate));
    source.init();
    source.play();

    constexpr int kFramesPerSecond = 144;
    const auto begun = context.now();
    int frames = 0;
    while (source.isPlaying() && frames < 2 * kSeconds * kFramesPerSecond) {
        context.advance(1.0f / kFramesPerSecond);
        source.render();
        ++frames;
    }

    // The device rounds the rate it plays a clip at, which can take the end of
    // it into the next frame.
    EXPECT_GE(frames, kSeconds * kFramesPerSecond);
    EXPECT_LE(frames, kSeconds * kFramesPerSecond + 1);
    const std::chrono::duration<float> played = context.now() - begun;
    EXPECT_NEAR(static_cast<float>(frames) / kFramesPerSecond, played.count(), 1e-3f);
}

TEST(AudioModule, fades_by_the_time_its_stepped_device_is_advanced) {
#ifndef R_ENABLE_EFX
    GTEST_SKIP() << "only OpenAL Soft has a stepped device";
#endif
    useSilentDevices();
    markMainThread();
    AudioOptions options;
    options.stepped = true;
    AudioModule module(options);
    module.init();

    module.mixer().setMuted(true);
    module.context().advance(0.25f);
    module.mixer().render();

    // Halfway through the half second it takes to mute.
    float gain = 0.0f;
    alGetListenerf(AL_GAIN, &gain);
    EXPECT_NEAR(0.5f, gain, 1e-3f);
}

#ifdef R_ENABLE_EFX
static float eaxReverbProperty(ALuint effect, ALenum param) {
    float value = 0.0f;
    alGetEffectf(effect, param, &value);
    return value;
}
#endif

TEST(AudioContext, loads_an_environment_s_preset_into_the_reverb) {
#ifndef R_ENABLE_EFX
    GTEST_SKIP() << "the OpenAL found has no effects extension";
#else
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    ASSERT_EQ(context.reverbTier(), ReverbTier::EaxReverb);
    // OpenAL Soft names effects per device from 1, and this device holds only the reverb.
    const ALuint effect = 1;
    ASSERT_TRUE(alIsEffect(effect));
    const EFXEAXREVERBPROPERTIES generic = EFX_REVERB_PRESET_GENERIC;
    EXPECT_FLOAT_EQ(eaxReverbProperty(effect, AL_EAXREVERB_DECAY_TIME), generic.flDecayTime);

    context.setEnvironment(Environment::Underwater);

    const EFXEAXREVERBPROPERTIES underwater = EFX_REVERB_PRESET_UNDERWATER;
    EXPECT_FLOAT_EQ(eaxReverbProperty(effect, AL_EAXREVERB_GAINHF), underwater.flGainHF);
    EXPECT_FLOAT_EQ(eaxReverbProperty(effect, AL_EAXREVERB_MODULATION_DEPTH), underwater.flModulationDepth);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
#endif
}

// Off takes the reverb out of its slot, so it renders nothing, and an
// environment set meanwhile is in the reverb when it goes back.
TEST(AudioContext, turning_the_reverb_off_empties_its_slot) {
#ifndef R_ENABLE_EFX
    GTEST_SKIP() << "the OpenAL found has no effects extension";
#else
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    ASSERT_EQ(context.reverbTier(), ReverbTier::EaxReverb);
    // OpenAL Soft names effects and slots per device from 1, and this device
    // holds only the reverb's.
    const ALuint slot = 1;
    const ALuint effect = 1;
    ASSERT_TRUE(alIsAuxiliaryEffectSlot(slot));
    auto slotEffect = [slot]() {
        ALint attached = -1;
        alGetAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, &attached);
        return attached;
    };
    EXPECT_EQ(slotEffect(), static_cast<ALint>(effect));

    context.setReverbOn(false);
    EXPECT_EQ(slotEffect(), AL_EFFECT_NULL);

    context.setEnvironment(Environment::Underwater);
    EXPECT_EQ(slotEffect(), AL_EFFECT_NULL);

    context.setReverbOn(true);
    EXPECT_EQ(slotEffect(), static_cast<ALint>(effect));
    const EFXEAXREVERBPROPERTIES underwater = EFX_REVERB_PRESET_UNDERWATER;
    EXPECT_FLOAT_EQ(eaxReverbProperty(effect, AL_EAXREVERB_GAINHF), underwater.flGainHF);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
#endif
}

// The highs end up at the filter's overall gain times its high-frequency one.
TEST(AudioContext, obstruction_takes_the_highs_down_twenty_decibels_and_the_lows_five) {
    auto decibels = [](float gain) { return 20.0f * std::log10(gain); };
    const ObstructionLowpass clear = obstructionLowpass(0.0f);
    EXPECT_FLOAT_EQ(clear.gain, 1.0f);
    EXPECT_FLOAT_EQ(clear.gainHF, 1.0f);

    const ObstructionLowpass wall = obstructionLowpass(0.4f);
    EXPECT_NEAR(decibels(wall.gain), -2.0f, 1e-4f);
    EXPECT_NEAR(decibels(wall.gain * wall.gainHF), -8.0f, 1e-4f);

    const ObstructionLowpass blocked = obstructionLowpass(1.0f);
    EXPECT_NEAR(decibels(blocked.gain), -5.0f, 1e-4f);
    EXPECT_NEAR(decibels(blocked.gain * blocked.gainHF), -20.0f, 1e-4f);

    const ObstructionLowpass beyond = obstructionLowpass(2.0f);
    EXPECT_FLOAT_EQ(beyond.gain, blocked.gain);
    EXPECT_FLOAT_EQ(beyond.gainHF, blocked.gainHF);
}

TEST(AudioContext, attaches_and_detaches_a_source_s_reverb_send_and_obstruction) {
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioSource source(silentClip(), 1.0f, false, glm::vec3(0.0f));
    source.init();
    ASSERT_NE(source.alSource(), 0u);

    context.setReverbSend(source, 0.5f);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
    context.setReverbSend(source, 0.0f);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
#ifdef R_ENABLE_EFX
    EXPECT_TRUE(context.rendersObstruction());
#else
    EXPECT_FALSE(context.rendersObstruction());
#endif
    context.setObstruction(source, 0.4f);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
    context.setObstruction(source, 0.0f);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
}

TEST(AudioContext, gives_a_source_air_absorption) {
#ifndef R_ENABLE_EFX
    GTEST_SKIP() << "the OpenAL found has no effects extension";
#else
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioSource source(silentClip(), 1.0f, false, glm::vec3(0.0f));
    source.init();
    ASSERT_NE(source.alSource(), 0u);

    context.setAirAbsorption(source, 1.0f);

    float factor = 0.0f;
    alGetSourcef(source.alSource(), AL_AIR_ABSORPTION_FACTOR, &factor);
    EXPECT_FLOAT_EQ(factor, 1.0f);
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
#endif
}

TEST(AudioContext, stays_on_a_device_that_is_there) {
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }

    EXPECT_TRUE(context.followDevice());
    EXPECT_TRUE(context.followDevice());
}

// OpenAL Soft lets each source have a distance model, which keeps its rolloff
// for air absorption; elsewhere the rolloff goes instead.
TEST(AudioContext, stops_a_source_attenuating_with_distance) {
    Context context;
    if (!openTestContext(context)) {
        GTEST_SKIP() << "no OpenAL device opens";
    }
    AudioSource source(silentClip(), 1.0f, false, glm::vec3(5.0f, 0.0f, 0.0f));
    source.init();
    ASSERT_NE(source.alSource(), 0u);

    context.stopDistanceAttenuation(source);

    float rolloff = -1.0f;
    alGetSourcef(source.alSource(), AL_ROLLOFF_FACTOR, &rolloff);
#ifdef R_ENABLE_EFX
    ALint model = 0;
    alGetSourcei(source.alSource(), AL_DISTANCE_MODEL, &model);
    EXPECT_EQ(model, AL_NONE);
    EXPECT_FLOAT_EQ(rolloff, 1.0f);
#else
    EXPECT_FLOAT_EQ(rolloff, 0.0f);
#endif
    EXPECT_EQ(alGetError(), AL_NO_ERROR);
}
