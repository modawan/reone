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

#include "audio.h"

#include <chrono>
#include <thread>

#ifndef _WIN32
#include <dlfcn.h>
#endif

#include "al.h"
#include "alc.h"
#include "alext.h"

#include "reone/system/threadutil.h"

namespace reone {

namespace audio {

MockAudioDecoder::MockAudioDecoder() = default;
MockAudioDecoder::~MockAudioDecoder() = default;

MockMp3DecoderFactory::MockMp3DecoderFactory() = default;
MockMp3DecoderFactory::~MockMp3DecoderFactory() = default;

MockContext::MockContext() {
    ON_CALL(*this, followDevice()).WillByDefault(testing::Return(true));
}
MockContext::~MockContext() = default;

// OpenAL Soft reads which devices it may open once, at the first call any
// test makes of it. Each way a test comes to OpenAL says so first, so that
// whatever order the tests run in, a device a test opens is the silent one
// that plays by the clock and not whatever the machine has.
void useSilentDevices() {
#ifdef _WIN32
    _putenv_s("ALSOFT_DRIVERS", "null");
#else
    setenv("ALSOFT_DRIVERS", "null", 1);
#endif
}

void letWorkersFinish(const JobService &jobs) {
    for (int i = 0; i < 5000; ++i) {
        const auto stats = jobs.stats();
        if (stats.running == 0 && stats.pending[static_cast<int>(JobPriority::Demand)] == 0) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    FAIL() << "the workers did not finish";
}

bool openTestContext(Context &context, bool stepped) {
    useSilentDevices();
    markMainThread();
    try {
        context.init(stepped);
    } catch (const std::runtime_error &) {
        return false;
    }
    return true;
}

std::shared_ptr<AudioClip> silentClip(size_t samples) {
    auto clip = std::make_shared<AudioClip>();
    AudioClip::Frame frame;
    frame.format = SampleFormat {1, kSilentClipRate, SampleType::Uint8};
    frame.samples.assign(samples, 0);
    clip->add(std::move(frame));
    return clip;
}

static char testSample(size_t index) {
    return static_cast<char>(index % 251);
}

class TestSound::Decoder : public IAudioDecoder {
public:
    explicit Decoder(std::shared_ptr<TestSound> sound) :
        _sound(std::move(sound)),
        _emptyRuns(_sound->_script.emptyRunsFirst) {
    }

    std::optional<AudioClip::Frame> decode() override {
        const auto &script = _sound->_script;
        while (_sound->_hold && _position >= _sound->_holdAt) {
            _sound->_held = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        _sound->_held = false;
        if (_position >= _sound->_nothingAt) {
            _sound->_nothingAt = std::numeric_limits<size_t>::max();
            _emptyRuns = 8;
        }
        AudioClip::Frame run;
        run.format = _sound->format();
        // A run is of one format: it ends where the next begins.
        size_t end = script.length;
        bool wide = false;
        for (auto change : script.widthChangesAt) {
            if (_position < change) {
                end = std::min(end, change);
                break;
            }
            wide = !wide;
        }
        if (wide) {
            run.format.type = SampleType::Int16;
        }
        if (script.timesWithSound && _time >= *script.timesWithSound) {
            return std::nullopt;
        }
        if (_emptyRuns > 0) {
            --_emptyRuns;
            return run;
        }
        if (script.failsAt) {
            if (_position >= *script.failsAt) {
                throw std::runtime_error("the sound is damaged here");
            }
            end = std::min(end, *script.failsAt);
        }
        if (_position == end) {
            return std::nullopt;
        }
        for (size_t n = std::min(script.runLength, end - _position); n > 0; --n) {
            char sample = testSample(_position++);
            if (wide) {
                // The same level in 16 bits, low byte first.
                run.samples.push_back('\0');
                run.samples.push_back(static_cast<char>(static_cast<unsigned char>(sample) - 128));
            } else {
                run.samples.push_back(sample);
            }
        }
        if (_position > _sound->_decoded) {
            _sound->_decoded = _position;
        }
        return run;
    }

    void rewind() override {
        _position = 0;
        ++_time;
    }

    size_t inputBytes() const override {
        return _sound->_script.inputBytes;
    }

private:
    std::shared_ptr<TestSound> _sound;
    size_t _position {0};
    /** How many times the sound has been started over. */
    int _time {0};
    int _emptyRuns;
};

IncrementalClip::Source TestSound::source() {
    return {[sound = shared_from_this()]() {
        return std::make_unique<Decoder>(sound);
    }};
}

ByteBuffer TestSound::samples() const {
    ByteBuffer samples;
    for (size_t i = 0; i < _script.length; ++i) {
        samples.push_back(testSample(i));
    }
    return samples;
}

std::function<void(TestDevice::Call)> TestDevice::beforeCall;
std::atomic_bool TestDevice::startsNothing {false};
TestDevice::Names *TestDevice::made {nullptr};

bool TestDevice::stepsIn() {
#ifdef _WIN32
    return false;
#else
    return true;
#endif
}

bool TestDevice::open() {
    useSilentDevices();
    if (!alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback")) {
        return false;
    }
    auto openDevice = reinterpret_cast<LPALCLOOPBACKOPENDEVICESOFT>(alcGetProcAddress(nullptr, "alcLoopbackOpenDeviceSOFT"));
    auto device = openDevice(nullptr);
    if (!device) {
        return false;
    }
    _device = device;
    const ALCint attributes[] {
        ALC_FORMAT_CHANNELS_SOFT, ALC_MONO_SOFT,
        ALC_FORMAT_TYPE_SOFT, ALC_FLOAT_SOFT,
        ALC_FREQUENCY, kRate,
        0};
    auto context = alcCreateContext(device, attributes);
    if (!context) {
        return false;
    }
    _context = context;
    alcMakeContextCurrent(context);
    markMainThread();
    return true;
}

TestDevice::~TestDevice() {
    beforeCall = nullptr;
    startsNothing = false;
    made = nullptr;
    if (_context) {
        alcMakeContextCurrent(nullptr);
        alcDestroyContext(static_cast<ALCcontext *>(_context));
    }
    if (_device) {
        alcCloseDevice(static_cast<ALCdevice *>(_device));
    }
}

std::vector<float> TestDevice::play(int samples) {
    auto render = reinterpret_cast<LPALCRENDERSAMPLESSOFT>(alcGetProcAddress(nullptr, "alcRenderSamplesSOFT"));
    std::vector<float> played(samples);
    render(static_cast<ALCdevice *>(_device), played.data(), samples);
    return played;
}

MockAudioMixer::MockAudioMixer() = default;
MockAudioMixer::~MockAudioMixer() = default;

} // namespace audio

} // namespace reone

#ifndef _WIN32

// The test program's own definitions of the calls a source makes of the
// device that a test may step in before, or have the names from. The engine's code in this program
// calls these, and each goes on to OpenAL's.

#ifndef AL_API_NOEXCEPT
#define AL_API_NOEXCEPT
#endif

namespace {

using reone::audio::TestDevice;

template <class Function>
Function openAl(const char *name) {
    return reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
}

void before(TestDevice::Call call) {
    if (TestDevice::beforeCall) {
        TestDevice::beforeCall(call);
    }
}

} // namespace

extern "C" {

AL_API void AL_APIENTRY alGenSources(ALsizei count, ALuint *sources) AL_API_NOEXCEPT {
    static const auto next = openAl<void (*)(ALsizei, ALuint *)>("alGenSources");
    next(count, sources);
    if (TestDevice::made) {
        TestDevice::made->sources.insert(sources, sources + count);
    }
}

AL_API void AL_APIENTRY alGenBuffers(ALsizei count, ALuint *buffers) AL_API_NOEXCEPT {
    static const auto next = openAl<void (*)(ALsizei, ALuint *)>("alGenBuffers");
    next(count, buffers);
    if (TestDevice::made) {
        TestDevice::made->buffers.insert(buffers, buffers + count);
    }
}

AL_API void AL_APIENTRY alGetSourcei(ALuint source, ALenum param, ALint *value) AL_API_NOEXCEPT {
    static const auto next = openAl<void (*)(ALuint, ALenum, ALint *)>("alGetSourcei");
    if (param == AL_SOURCE_STATE) {
        before(TestDevice::Call::State);
    } else if (param == AL_BUFFERS_PROCESSED) {
        before(TestDevice::Call::Processed);
    } else if (param == AL_SAMPLE_OFFSET) {
        before(TestDevice::Call::Offset);
    }
    next(source, param, value);
}

AL_API void AL_APIENTRY alSourceUnqueueBuffers(ALuint source, ALsizei count, ALuint *buffers) AL_API_NOEXCEPT {
    static const auto next = openAl<void (*)(ALuint, ALsizei, ALuint *)>("alSourceUnqueueBuffers");
    before(TestDevice::Call::Unqueue);
    next(source, count, buffers);
}

AL_API void AL_APIENTRY alSourcePlay(ALuint source) AL_API_NOEXCEPT {
    static const auto next = openAl<void (*)(ALuint)>("alSourcePlay");
    if (!TestDevice::startsNothing) {
        next(source);
    }
}

AL_API void AL_APIENTRY alSourceQueueBuffers(ALuint source, ALsizei count, const ALuint *buffers) AL_API_NOEXCEPT {
    static const auto next = openAl<void (*)(ALuint, ALsizei, const ALuint *)>("alSourceQueueBuffers");
    before(TestDevice::Call::Queue);
    next(source, count, buffers);
}

} // extern "C"

#endif
