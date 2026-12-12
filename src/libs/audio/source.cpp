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

#include "reone/audio/source.h"

#include "al.h"

#include "reone/audio/clip.h"
#include "reone/system/threadutil.h"

namespace reone {

namespace audio {

static constexpr int kMaxBufferCount = 8;

static int getALFormat(const SampleFormat &format) {
    bool int16 = format.type == SampleType::Int16;
    switch (format.channels) {
    case 1:
        return int16 ? AL_FORMAT_MONO16 : AL_FORMAT_MONO8;
    case 2:
        return int16 ? AL_FORMAT_STEREO16 : AL_FORMAT_STEREO8;
    default:
        throw std::invalid_argument("Unsupported number of channels: " + std::to_string(format.channels));
    }
}

static void fillBuffer(const AudioClip::Frame &frame, uint32_t buffer) {
    alBufferData(
        buffer,
        getALFormat(frame.format),
        &frame.samples[0],
        static_cast<int>(frame.samples.size()),
        frame.format.sampleRate);
}

// A clip whose frames share one format and rate goes into one buffer whole, so
// its playback runs on the device's clock whatever the frame rate or however
// long a load holds the main loop; only a clip that changes format part-way is
// streamed a few frames at a time.
static bool fillWholeClip(const AudioClip &clip, uint32_t buffer) {
    int frameCount = clip.getFrameCount();
    if (frameCount < 2) {
        return false;
    }
    const auto &first = clip.getFrame(0);
    size_t size = 0;
    for (int i = 0; i < frameCount; ++i) {
        const auto &frame = clip.getFrame(i);
        if (frame.format != first.format) {
            return false;
        }
        size += frame.samples.size();
    }
    if (size == 0) {
        return false;
    }
    ByteBuffer samples;
    samples.reserve(size);
    for (int i = 0; i < frameCount; ++i) {
        const auto &frame = clip.getFrame(i);
        samples.insert(samples.end(), frame.samples.begin(), frame.samples.end());
    }
    alBufferData(
        buffer,
        getALFormat(first.format),
        samples.data(),
        static_cast<int>(samples.size()),
        first.format.sampleRate);
    return true;
}

void AudioSource::init() {
    if (_inited) {
        return;
    }
    checkMainThread();
    // A clip with no frames has nothing to play: the source makes no OpenAL
    // source, so it never plays and its owner lets it go as one that ended.
    if (_stream && _stream->getFrameCount() == 0) {
        return;
    }

    alGenSources(1, &_source);
    alSourcef(_source, AL_GAIN, _gain);
    if (_position) {
        alSource3f(_source, AL_POSITION, _position->x, _position->y, _position->z);
    } else {
        alSourcei(_source, AL_SOURCE_RELATIVE, AL_TRUE);
    }
    if (_stream) {
        attachClip();
    }
    _inited = true;
}

void AudioSource::attachClip() {
    int frameCount = _stream->getFrameCount();
    if (frameCount > 1) {
        uint32_t whole = 0;
        alGenBuffers(1, &whole);
        if (fillWholeClip(*_stream, whole)) {
            _buffers.assign(1, whole);
            _streaming = false;
            alSourcei(_source, AL_BUFFER, whole);
            alSourcei(_source, AL_LOOPING, _loop);
            return;
        }
        alDeleteBuffers(1, &whole);
    }
    int bufferCount = std::min(std::max(frameCount, 1), kMaxBufferCount);

    _buffers.resize(bufferCount);
    _streaming = bufferCount > 1;

    alGenBuffers(bufferCount, &_buffers[0]);
    if (_streaming) {
        for (int i = 0; i < bufferCount; ++i) {
            auto &frame = _stream->getFrame(_nextFrame++);
            fillBuffer(frame, _buffers[i]);
        }
        alSourceQueueBuffers(_source, bufferCount, &_buffers[0]);
    } else {
        auto &frame = _stream->getFrame(0);
        fillBuffer(frame, _buffers[0]);
        alSourcei(_source, AL_BUFFER, _buffers[0]);
        alSourcei(_source, AL_LOOPING, _loop);
    }
}

bool AudioSource::takePendingClip() {
    auto clip = _pending->poll();
    if (!clip) {
        return false;
    }
    _pending.reset();
    if (!*clip || (*clip)->getFrameCount() == 0) {
        _playing = false;
        return false;
    }
    _stream = std::move(*clip);
    attachClip();
    if (_playing && !_paused) {
        alSourcePlay(_source);
    }
    return true;
}

void AudioSource::deinit() {
    _pending.reset();
    if (!_inited) {
        return;
    }
    checkMainThread();
    if (_source) {
        alSourceStop(_source);
        alDeleteSources(1, &_source);
        _source = 0;
    }
    if (!_buffers.empty()) {
        alDeleteBuffers(static_cast<int>(_buffers.size()), &_buffers[0]);
        _buffers.clear();
    }
    _inited = false;
}

void AudioSource::render() {
    if (!_source) {
        return;
    }
    if (_pending && !takePendingClip()) {
        return;
    }
    if (!_streaming) {
        ALint state = 0;
        alGetSourcei(_source, AL_SOURCE_STATE, &state);
        if (state == AL_STOPPED) {
            _playing = false;
        }
        return;
    }
    ALint processed = 0;
    alGetSourcei(_source, AL_BUFFERS_PROCESSED, &processed);
    while (processed-- > 0) {
        alSourceUnqueueBuffers(_source, 1, &_buffers[_nextBuffer]);
        if (_loop && _nextFrame == _stream->getFrameCount()) {
            _nextFrame = 0;
        }
        if (_nextFrame < _stream->getFrameCount()) {
            auto &frame = _stream->getFrame(_nextFrame++);
            fillBuffer(frame, _buffers[_nextBuffer]);
            alSourceQueueBuffers(_source, 1, &_buffers[_nextBuffer]);
        }
        _nextBuffer = (_nextBuffer + 1) % static_cast<int>(_buffers.size());
    }
    ALint queued = 0;
    alGetSourcei(_source, AL_BUFFERS_QUEUED, &queued);
    if (queued == 0) {
        _playing = false;
        return;
    }
    // A stream plays on whatever the frame rate: one that ran out of queued
    // sound before this refill carries on from where it ran out, unless it
    // was stopped or is paused.
    if (!_playing || _paused) {
        return;
    }
    ALint state = 0;
    alGetSourcei(_source, AL_SOURCE_STATE, &state);
    if (state == AL_STOPPED) {
        alSourcePlay(_source);
    }
}

// A source whose clip is still being decoded starts when the clip comes.
void AudioSource::play() {
    if (!_source) {
        return;
    }
    if (!_pending) {
        alSourcePlay(_source);
    }
    _playing = true;
    _paused = false;
}

// A source the mixer did not play has no OpenAL source; what is asked of it
// is kept, or ignored. So is it while the clip is still being decoded.
void AudioSource::pause() {
    _paused = true;
    if (_source && !_pending) {
        alSourcePause(_source);
    }
}

// Only a source that is still playing, and paused or created paused, resumes:
// one that was stopped, cancelled or ended stays so until the mixer drops it.
// A source cancelled before it ever started still reads as not started, so its
// own state decides.
void AudioSource::resume() {
    if (!_playing) {
        return;
    }
    _paused = false;
    if (_pending) {
        return;
    }
    ALint state = 0;
    alGetSourcei(_source, AL_SOURCE_STATE, &state);
    if (state == AL_PAUSED || state == AL_INITIAL) {
        alSourcePlay(_source);
    }
}

void AudioSource::startPaused() {
    _playing = true;
    _paused = true;
}

// A clip still being decoded is let go, which stops its decoding.
void AudioSource::stop() {
    _playing = false;
    _pending.reset();
    if (!_source) {
        return;
    }
    alSourceStop(_source);
}

float AudioSource::duration() const {
    return _stream ? _stream->duration() : 0.0f;
}

void AudioSource::setPosition(glm::vec3 position) {
    if (_position == position) {
        return;
    }
    if (_source) {
        alSource3f(_source, AL_POSITION, position.x, position.y, position.z);
    }
    _position = std::move(position);
}

// A streamed source reads its looping as it queues each frame.
void AudioSource::setLooping(bool loop) {
    _loop = loop;
    if (_source && !_streaming) {
        alSourcei(_source, AL_LOOPING, _loop);
    }
}

void AudioSource::setGainScale(float scale) {
    _gainScale = scale;
    applyGain();
}

void AudioSource::setGain(float gain) {
    _gain = gain;
    applyGain();
}

void AudioSource::applyGain() {
    if (_source) {
        alSourcef(_source, AL_GAIN, _gain * _gainScale);
    }
}

// The source falls off with the inverse of its distance from the listener
// beyond the full-volume distance, the default distance model with a rolloff
// of one.
void AudioSource::setDistances(float fullVolumeDistance, float cutoffDistance) {
    _cutoffDistance = cutoffDistance;
    if (_source) {
        alSourcef(_source, AL_REFERENCE_DISTANCE, fullVolumeDistance);
        alSourcef(_source, AL_MAX_DISTANCE, cutoffDistance);
    }
}

bool AudioSource::isWithinRange(const glm::vec3 &listener) const {
    return !_position || !_cutoffDistance || isWithinRange(*_position, *_cutoffDistance, listener);
}

bool AudioSource::isWithinRange(const glm::vec3 &position, float cutoffDistance, const glm::vec3 &listener) {
    return glm::length(listener - position) <= cutoffDistance;
}

void AudioSource::setPitch(float pitch) {
    if (_source) {
        alSourcef(_source, AL_PITCH, pitch);
    }
}

} // namespace audio

} // namespace reone
