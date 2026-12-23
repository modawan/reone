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

#include "reone/system/threadutil.h"

namespace reone {

namespace audio {

MockAudioDecoder::MockAudioDecoder() = default;
MockAudioDecoder::~MockAudioDecoder() = default;

MockMp3DecoderFactory::MockMp3DecoderFactory() = default;
MockMp3DecoderFactory::~MockMp3DecoderFactory() = default;

MockContext::MockContext() = default;
MockContext::~MockContext() = default;

bool openTestContext(Context &context) {
#ifdef _WIN32
    _putenv_s("ALSOFT_DRIVERS", "null");
#else
    setenv("ALSOFT_DRIVERS", "null", 1);
#endif
    markMainThread();
    try {
        context.init();
    } catch (const std::runtime_error &) {
        return false;
    }
    return true;
}

std::shared_ptr<AudioClip> silentClip() {
    auto clip = std::make_shared<AudioClip>();
    AudioClip::Frame frame;
    frame.format = SampleFormat {1, 22050, SampleType::Uint8};
    frame.samples.assign(64, 0);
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
    return [sound = shared_from_this()]() {
        return std::make_unique<Decoder>(sound);
    };
}

ByteBuffer TestSound::samples() const {
    ByteBuffer samples;
    for (size_t i = 0; i < _script.length; ++i) {
        samples.push_back(testSample(i));
    }
    return samples;
}

MockAudioMixer::MockAudioMixer() = default;
MockAudioMixer::~MockAudioMixer() = default;

} // namespace audio

} // namespace reone
