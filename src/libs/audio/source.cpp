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
#include "reone/audio/feed.h"
#include "reone/system/logutil.h"
#include "reone/system/threadutil.h"

namespace reone {

namespace audio {

static constexpr int kMaxBufferCount = 8;

// How soon a sound decoded as it plays is looked at again when the workers
// had no room for its job, and the soonest it is looked at again for
// anything. The numbers are a choice. The first is how late a job can be
// handed over once there is room, which is little beside what the device
// holds. The second is what a device may lag behind the place it reports:
// it tells of a buffer played out a little after the sound's own time for it.
static constexpr float kAskWorkersAgainSeconds = 0.05f;
static constexpr float kSoonestLookSeconds = 0.005f;

// How many times running a device may be started on a sound decoded as it
// plays and not play, before the sound is ended. The number is a choice. A
// device that is gone answers so every time; one that works can answer so
// when it has played out a few samples before it is asked.
static constexpr int kMostStartsNotTaken = 3;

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
    if (frame.samples.size() > kMostBufferSize) {
        throw std::invalid_argument("Too many samples for one buffer: " + std::to_string(frame.samples.size()) + " bytes");
    }
    alBufferData(
        buffer,
        getALFormat(frame.format),
        &frame.samples[0],
        static_cast<int>(frame.samples.size()),
        frame.format.sampleRate);
}

std::optional<size_t> sizeInOneBuffer(const AudioClip &clip, size_t most) {
    size_t size = 0;
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        const auto &frame = clip.getFrame(i);
        if (frame.format != clip.getFrame(0).format || frame.samples.size() > most - size) {
            return std::nullopt;
        }
        size += frame.samples.size();
    }
    return size;
}

// A clip whose frames share one format and rate goes into one buffer whole, so
// its playback runs on the device's clock whatever the frame rate or however
// long a load holds the main loop; only a clip that changes format part-way,
// or that a buffer cannot be told the size of, is streamed a few frames at a
// time.
static bool fillWholeClip(const AudioClip &clip, uint32_t buffer) {
    int frameCount = clip.getFrameCount();
    if (frameCount < 2) {
        return false;
    }
    const auto size = sizeInOneBuffer(clip);
    if (!size || *size == 0) {
        return false;
    }
    const auto &first = clip.getFrame(0);
    ByteBuffer samples;
    samples.reserve(*size);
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

AudioSource::AudioSource(std::shared_ptr<IncrementalClip> clip, std::shared_ptr<IncrementalFeed> feed, float gain, bool loop, std::optional<glm::vec3> position) :
    _gain(gain),
    _loop(loop),
    _position(std::move(position)),
    _incremental(std::move(clip)),
    _feed(std::move(feed)) {
    _incremental->setLooping(loop, 0);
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
    if (_incremental && _feed) {
        _incremental->tellWhenJobFinished(_feed->waker());
        _fed = _feed->add(*this);
        if (!_fed) {
            // Its owner has gone: nothing would move it on.
            _incremental->close();
            _over = true;
        }
    }
}

void AudioSource::attachClip() {
    int frameCount = _stream->getFrameCount();
    if (frameCount > 1) {
        // Kept before it is filled: should that fail, deinit lets go of it.
        _buffers.resize(1);
        alGenBuffers(1, &_buffers[0]);
        if (fillWholeClip(*_stream, _buffers[0])) {
            _streaming = false;
            alSourcei(_source, AL_BUFFER, _buffers[0]);
            alSourcei(_source, AL_LOOPING, _loop);
            return;
        }
        alDeleteBuffers(1, &_buffers[0]);
        _buffers.clear();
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

std::unique_lock<std::mutex> AudioSource::lockIncremental() const {
    return _incremental ? std::unique_lock<std::mutex>(_incrementalMutex) : std::unique_lock<std::mutex>();
}

void AudioSource::wakeFeed() {
    if (_fed) {
        _feed->wake();
    }
}

void AudioSource::leaveFeed() {
    if (_fed) {
        _feed->remove(*this);
        _fed = false;
    }
}

// The feed's thread has ended, so nothing but this is in the source. Its
// sound is decoded by workers that may be gone by the time its owner lets go
// of it: the sound is closed now, while they are there, and the device
// stopped, while it is there.
void AudioSource::feedStopped() {
    std::lock_guard<std::mutex> lock(_incrementalMutex);
    _fed = false;
    if (_incremental) {
        _incremental->close();
    }
    _over = true;
    if (_source) {
        alSourceStop(_source);
    }
}

void AudioSource::deinit() {
    // The feed is out of the source for good before any of it is let go.
    // Its mutex is not held for that: the feed may be waiting for it.
    leaveFeed();
    auto lock = lockIncremental();
    _pending.reset();
    if (_incremental) {
        _incremental->close();
    }
    // Not by whether it is inited: an init that failed may have made these.
    if (!_source && _buffers.empty()) {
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
    if (_incremental) {
        _nextFormat.reset();
        _incremental->deviceHolds(0);
    }
    _inited = false;
}

void AudioSource::render() {
    if (!_source) {
        return;
    }
    if (_incremental) {
        bool over = false;
        {
            std::lock_guard<std::mutex> lock(_incrementalMutex);
            over = _over;
            if (over) {
                _playing = false;
            }
        }
        // One that has ended is looked at no more, however long it is kept.
        if (over) {
            leaveFeed();
        }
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

void AudioSource::freeBuffer(const QueuedChunk &chunk) {
    _queuedSeconds -= chunk.seconds;
    _queuedBytes -= chunk.bytes;
    _freeBytes += chunk.bytes;
    _freeBuffers.push_back(chunk);
}

// A device that has stopped is taken to have played all it held. It stops
// only at the end of its queue, and a render that gives it more looks
// afterwards whether it is still playing (service says what that look
// cannot tell). Stopped, it counts whatever it is given as played, so
// it is put back to its start, where it counts what it is given from then
// on as still to play.
int AudioSource::takeBackPlayed() {
    ALint state = 0;
    alGetSourcei(_source, AL_SOURCE_STATE, &state);
    if (state == AL_STOPPED) {
        for (const auto &chunk : _queued) {
            freeBuffer(chunk);
        }
        _queued.clear();
        _queuedSeconds = 0.0f;
        giveQueueAgain();
        _playedOut = true;
        return state;
    }
    ALint processed = 0;
    alGetSourcei(_source, AL_BUFFERS_PROCESSED, &processed);
    while (processed-- > 0) {
        ALuint buffer = 0;
        alSourceUnqueueBuffers(_source, 1, &buffer);
        freeBuffer(_queued.front());
        _queued.pop_front();
    }
    if (_queued.empty()) {
        // No sum of what is left drifts from what is there.
        _queuedSeconds = 0.0f;
    }
    return state;
}

// The device gives back only what it has played. To take anything else from
// it, everything is taken and what stays is given to it again.
void AudioSource::giveQueueAgain() {
    alSourceRewind(_source);
    alSourcei(_source, AL_BUFFER, 0);
    for (const auto &chunk : _queued) {
        alSourceQueueBuffers(_source, 1, &chunk.buffer);
    }
}

void AudioSource::takeBackAfter(int pass) {
    if (_nextFormat && _nextFormat->pass > pass) {
        _nextFormat.reset();
    }
    auto later = std::find_if(_queued.begin(), _queued.end(), [pass](const QueuedChunk &chunk) { return chunk.pass > pass; });
    if (later != _queued.end()) {
        // Its place is asked before its state: the place of a device that
        // is playing afterwards is one it was at.
        ALint at = 0;
        alGetSourcei(_source, AL_SAMPLE_OFFSET, &at);
        ALint state = 0;
        alGetSourcei(_source, AL_SOURCE_STATE, &state);
        if (state == AL_STOPPED) {
            takeBackPlayed();
        } else {
            size_t kept = 0;
            for (auto chunk = _queued.begin(); chunk != later; ++chunk) {
                kept += chunk->bytes / _queuedFormat.frameSize();
            }
            if (static_cast<size_t>(at) >= kept) {
                // It has come to the later time through: nothing stays.
                later = _queued.begin();
            }
            for (auto chunk = later; chunk != _queued.end(); ++chunk) {
                freeBuffer(*chunk);
            }
            _queued.erase(later, _queued.end());
            giveQueueAgain();
            if (_queued.empty()) {
                _queuedSeconds = 0.0f;
            } else {
                alSourcei(_source, AL_SAMPLE_OFFSET, at);
                // One that was not playing is started from there when it is next moved on.
                if (state == AL_PLAYING) {
                    alSourcePlay(_source);
                }
            }
        }
    }
    _incremental->deviceHolds(_queuedBytes + _freeBytes + (_nextFormat ? _nextFormat->samples.size() : 0));
}

// Only sound on the device plays on while nothing looks at the sound: what
// has been decoded and not yet queued waits for this. So every level here is
// of sound on the device. The device is filled by what it holds, and more is
// asked for by what it has yet to play: it holds the buffer it is on until
// it has played it out, and a buffer can be long.
std::optional<float> AudioSource::service() {
    std::lock_guard<std::mutex> lock(_incrementalMutex);
    // A source that has not been played is not moved on: nothing is decoded
    // for it and nothing asked of the device until its owner has set it up
    // and said whether it plays or waits. One stopped is not either.
    if (!_incremental || !_source || _over || !_playing) {
        return std::nullopt;
    }
    // Sound in a format the device does not take cannot be given to it, and
    // is told of by an exception. Here there may be nobody to catch one but
    // the feed's thread, so the sound ends as one that could not be decoded.
    try {
        return moveOn();
    } catch (const std::exception &e) {
        warn("Sound " + _incremental->name() + " ended: " + e.what(), LogChannel::Audio);
        _incremental->close();
        _over = true;
        return std::nullopt;
    }
}

// Gives the device sound until it has its level of it yet to play, \p played
// being how far it is into the buffer it plays.
void AudioSource::giveSound(float played) {
    while ((_queuedSeconds - played) / _pitch < IncrementalClip::kDeviceSeconds) {
        auto chunk = _nextFormat ? std::exchange(_nextFormat, std::nullopt) : _incremental->take();
        if (!chunk) {
            break;
        }
        if (_queued.empty()) {
            _queuedFormat = chunk->format;
        } else if (chunk->format != _queuedFormat) {
            // The device takes one format at a time: what comes in another
            // waits until it has played out what it holds.
            _nextFormat = std::move(chunk);
            break;
        }
        QueuedChunk queued;
        if (_freeBuffers.empty()) {
            // Its place first: should making that fail, no buffer is lost.
            _buffers.push_back(0);
            alGenBuffers(1, &_buffers.back());
            queued.buffer = _buffers.back();
        } else {
            queued.buffer = _freeBuffers.back().buffer;
            _freeBytes -= _freeBuffers.back().bytes;
            _freeBuffers.pop_back();
        }
        fillBuffer(*chunk, queued.buffer);
        alSourceQueueBuffers(_source, 1, &queued.buffer);
        queued.seconds = chunk->samples.size() / chunk->format.frameSize() / static_cast<float>(chunk->format.sampleRate);
        queued.bytes = chunk->samples.size();
        queued.pass = chunk->pass;
        _queuedSeconds += queued.seconds;
        _queuedBytes += queued.bytes;
        _queued.push_back(queued);
    }
}

std::optional<float> AudioSource::moveOn() {
    ALint state = takeBackPlayed();
    if (state == AL_PLAYING) {
        _startsNotTaken = 0;
    }

    _incremental->poll();
    const size_t held = _queued.size();
    // How far the device is into the buffer it plays. Its place is asked
    // before its state is, further on: the place of a device that is
    // playing afterwards is one it was at, and it has played no less than
    // that.
    float played = 0.0f;
    if (state == AL_PLAYING) {
        ALint at = 0;
        alGetSourcei(_source, AL_SAMPLE_OFFSET, &at);
        played = at / static_cast<float>(_queuedFormat.sampleRate);
    }
    // The device is given sound until it has its level of it yet to play.
    // What it has played of the buffer it is on is not counted: a buffer
    // that lasts as long as the level would otherwise leave no room for the
    // next until it had played out, which is too late.
    giveSound(played);
    // The device plays on while this runs. One that was playing and is
    // still playing now has taken what it was just given. One that has
    // stopped is taken to have played out before it was given any of it:
    // what it held before is taken back as played, and what it was just
    // given is given to it again. That is not always so. A device that
    // took some of the new sound and came to its end, between two of the
    // calls that gave it or before this look, has played that much, and
    // plays it once more. How much that can be is how long the new sound
    // lasts at the pitch it plays at: a last short chunk, the end of a
    // stretch in one format, or a high pitch makes it brief.
    //
    // A device that was given nothing and has stopped has played out all
    // it held.
    if (state == AL_PLAYING) {
        alGetSourcei(_source, AL_SOURCE_STATE, &state);
        if (state == AL_STOPPED) {
            played = 0.0f;
            for (size_t i = 0; i < held; ++i) {
                freeBuffer(_queued.front());
                _queued.pop_front();
            }
            if (_queued.empty()) {
                _queuedSeconds = 0.0f;
            }
            giveQueueAgain();
            _playedOut = true;
            // Sound that waited for the device to play out what it held in
            // another format has what it waited for. It is given now: the
            // device has stopped, and nothing else may come to say so.
            if (_queued.empty() && _nextFormat) {
                giveSound(0.0f);
            }
        }
    }
    const float toPlay = std::max(_queuedSeconds - played, 0.0f);
    _incremental->deviceHolds(_queuedBytes + _freeBytes + (_nextFormat ? _nextFormat->samples.size() : 0));
    const auto untilMoreIsAskedFor = _incremental->refill(toPlay, _pitch, state == AL_PLAYING);

    const bool ended = _incremental->ended();
    // If the sound has more to come, the device has run out of it.
    if (std::exchange(_playedOut, false) && _playing && !_paused && !(_queued.empty() && ended)) {
        _ranOut = true;
        _incremental->underran();
    }
    if (_queued.empty()) {
        // The last of the sound has played, or there was none.
        if (ended) {
            _over = true;
        }
    } else if (_playing && !_paused && state != AL_PLAYING && state != AL_PAUSED &&
               // A sound does not start, or start again, on a chunk or two:
               // it would run out at once. It waits for the floor, unless no
               // more can come to what the device holds: the sound has
               // ended, or goes on in a format the device takes only once
               // this has played out.
               (_queuedSeconds / _pitch >= IncrementalClip::kFloorSeconds || ended || _nextFormat)) {
        alSourcePlay(_source);
        alGetSourcei(_source, AL_SOURCE_STATE, &state);
        if (state == AL_PLAYING) {
            _sounded = true;
            if (_ranOut) {
                _ranOut = false;
                _incremental->recovered();
            }
        } else if (++_startsNotTaken == kMostStartsNotTaken) {
            // The device does not play: one that is no longer connected
            // stops whatever it is started on. Decoding more for it would
            // go on for as long as the sound is wanted, so the sound ends,
            // as a whole clip's does at its next render.
            warn("Sound " + _incremental->name() + " ended: the device does not play it", LogChannel::Audio);
            _incremental->close();
            _over = true;
            return std::nullopt;
        } else {
            // What it was started on is taken back as played at the next
            // look, which then goes on from there.
            return kSoonestLookSeconds;
        }
    }

    // When the sound next needs this. A device that is not playing uses
    // nothing up, so there is nothing to be in time for: a sound waiting
    // to start is moved on when its job has finished.
    std::optional<float> next;
    auto by = [&next](float seconds) { next = next ? std::min(*next, seconds) : seconds; };
    if (state == AL_PLAYING) {
        // The device comes to the end of what it holds. By then the sound
        // has ended, goes on in another format, or has run out.
        _incremental->devicePlaysFor(toPlay / _pitch);
        by(toPlay / _pitch);
        if (untilMoreIsAskedFor) {
            by(*untilMoreIsAskedFor);
        }
        if (!_nextFormat && _incremental->pendingSeconds() > 0.0f) {
            // Sound waits for the device to have room, which it has once
            // it has less than its level yet to play.
            by(std::max(toPlay / _pitch - IncrementalClip::kDeviceSeconds, 0.0f));
        }
    }
    if (_incremental->turnedAway()) {
        by(kAskWorkersAgainSeconds);
    }
    if (next) {
        next = std::max(*next, kSoonestLookSeconds);
    }
    return next;
}

// A source whose clip is still being decoded starts when the clip comes, and
// one of a sound decoded as it plays when the device holds enough of it. One
// of those paused part way through goes on from there, as any source does:
// moving it on starts only a device that is not paused.
void AudioSource::play() {
    if (!_source) {
        return;
    }
    {
        auto lock = lockIncremental();
        if (_incremental) {
            ALint state = 0;
            alGetSourcei(_source, AL_SOURCE_STATE, &state);
            if (state == AL_PAUSED) {
                alSourcePlay(_source);
            }
        } else if (!_pending) {
            alSourcePlay(_source);
        }
        _playing = true;
        setPaused(false);
    }
    wakeFeed();
}

// A source the mixer did not play has no OpenAL source; what is asked of it
// is kept, or ignored. So is it while the clip is still being decoded.
void AudioSource::pause() {
    {
        auto lock = lockIncremental();
        setPaused(true);
        if (_source && !_pending) {
            alSourcePause(_source);
        }
    }
    // The feed has no more to be in time for, and is not to come for what it was.
    wakeFeed();
}

// Only a source that is still playing, and paused or created paused, resumes:
// one that was stopped, cancelled or ended stays so until the mixer drops it.
// A source cancelled before it ever started still reads as not started, so its
// own state decides.
void AudioSource::resume() {
    {
        auto lock = lockIncremental();
        if (!_playing) {
            return;
        }
        setPaused(false);
        if (_pending) {
            return;
        }
        ALint state = 0;
        alGetSourcei(_source, AL_SOURCE_STATE, &state);
        // A sound decoded as it plays that has not started is started when
        // it is next moved on, once the device holds enough of it.
        if (state == AL_PAUSED || (state == AL_INITIAL && !_incremental)) {
            alSourcePlay(_source);
        }
    }
    wakeFeed();
}

void AudioSource::startPaused() {
    auto lock = lockIncremental();
    _playing = true;
    setPaused(true);
}

// A sound decoded as it plays is told as the source is paused and gone on
// with, not at its next render: the time it has waited for the workers is
// counted from when it is gone on with, whether or not a render came between.
void AudioSource::setPaused(bool paused) {
    _paused = paused;
    if (_incremental) {
        _incremental->setPaused(paused);
    }
}

// A clip still being decoded is let go, which stops its decoding. A sound
// decoded as it plays is closed.
void AudioSource::stop() {
    // Stopped, it has no more use of the feed, however long it is kept.
    leaveFeed();
    auto lock = lockIncremental();
    _playing = false;
    _pending.reset();
    if (_incremental) {
        _incremental->close();
        _over = true;
    }
    if (_source) {
        alSourceStop(_source);
    }
}

// What goes on without end goes on from where it was held.
void AudioSource::goUnheard(float seconds) {
    if (!_source || !_playing || _paused || _loop || duration() <= 0.0f) {
        return;
    }
    _unheardSeconds += seconds * _pitch;
    float heard = 0.0f;
    if (!_streaming) {
        alGetSourcef(_source, AL_SEC_OFFSET, &heard);
    }
    if (heard + _unheardSeconds >= duration()) {
        stop();
    }
}

// A streamed clip goes on from where it was held: its queue holds only the
// next few frames.
void AudioSource::catchUp() {
    const float unheard = std::exchange(_unheardSeconds, 0.0f);
    if (!_source || !_playing || _streaming || unheard <= 0.0f) {
        return;
    }
    float heard = 0.0f;
    alGetSourcef(_source, AL_SEC_OFFSET, &heard);
    alSourcef(_source, AL_SEC_OFFSET, std::min(heard + unheard, duration()));
}

float AudioSource::duration() const {
    return _stream ? _stream->duration() : 0.0f;
}

bool AudioSource::hasStartedSounding() const {
    auto lock = lockIncremental();
    return _incremental ? _sounded : duration() > 0.0f;
}

size_t AudioSource::deviceBytes() const {
    auto lock = lockIncremental();
    return _queuedBytes;
}

IncrementalClip::Stats AudioSource::incrementalStats() const {
    auto lock = lockIncremental();
    return _incremental ? _incremental->stats() : IncrementalClip::Stats();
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

// A streamed source reads its looping as it queues each frame. A sound
// decoded as it plays is decoded ahead of where it is heard, so what the
// device and the clip hold of a time through that is not to play is taken
// back.
void AudioSource::setLooping(bool loop) {
    _loop = loop;
    if (_incremental) {
        {
            std::lock_guard<std::mutex> lock(_incrementalMutex);
            if (_source) {
                takeBackPlayed();
            }
            // The time through that is heard is that of what plays next.
            int heard = !_queued.empty() ? _queued.front().pass : (_nextFormat ? _nextFormat->pass : _incremental->nextPass());
            _incremental->setLooping(loop, heard);
            if (!loop && _source) {
                takeBackAfter(heard);
            }
        }
        wakeFeed();
        return;
    }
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
    {
        auto lock = lockIncremental();
        _pitch = pitch;
        if (_source) {
            alSourcef(_source, AL_PITCH, pitch);
        }
    }
    wakeFeed();
}

} // namespace audio

} // namespace reone
