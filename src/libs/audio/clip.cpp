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

#include "reone/audio/clip.h"

#include <atomic>

#include "reone/audio/decoder.h"
#include "reone/system/clock.h"
#include "reone/system/exception/validation.h"
#include "reone/system/jobs.h"
#include "reone/system/logutil.h"

namespace reone {

namespace audio {

std::shared_ptr<AudioClip> AudioClip::decodeWhole(IAudioDecoder &decoder, const std::function<bool()> &stop, size_t most) {
    auto clip = std::make_shared<AudioClip>();
    size_t size = 0;
    while (!(stop && stop())) {
        auto run = decoder.decode();
        if (!run) {
            break;
        }
        if (run->samples.size() > most - size) {
            throw ValidationException("more than " + std::to_string(most) + " bytes of samples to hold at once");
        }
        size += run->samples.size();
        clip->add(std::move(*run));
    }
    return clip;
}

void AudioClip::add(Frame &&frame) {
    if (frame.samples.empty()) {
        return;
    }
    _duration += frame.samples.size() / frame.format.frameSize() / static_cast<float>(frame.format.sampleRate);
    _frames.push_back(std::move(frame));
}

int AudioClip::getFrameCount() const {
    return static_cast<int>(_frames.size());
}

const AudioClip::Frame &AudioClip::getFrame(int index) const {
    return _frames[index];
}

static float secondsOf(const AudioClip::Frame &frame) {
    return frame.samples.size() / frame.format.frameSize() / static_cast<float>(frame.format.sampleRate);
}

struct IncrementalClip::Decoding {
    std::vector<Source> sources;
    size_t nextSource {0};
    std::unique_ptr<IAudioDecoder> decoder;
    /** The decoder has given sound: the sound is in this format. */
    bool sound {false};
    /** Which time through the sound the decoder is on, and whether it has given sound this time. */
    int pass {0};
    bool soundThisPass {false};

    // What a job holds, for the clip to read while the job runs.
    std::atomic<size_t> inputBytes {0};
    std::atomic<size_t> decodingBytes {0};
};

struct IncrementalClip::Decoded {
    enum class End {
        No,
        /** The sound was decoded to its end, and can be started over. */
        Sound,
        /** The sound gives no more: it could not be decoded, or gave nothing. */
        Dead
    };

    std::vector<Chunk> chunks;
    End end {End::No};
};

namespace {

/** Gathers a decoder's runs into chunks, each of one format and one time through the sound. */
class Chunks {
public:
    Chunks(std::vector<IncrementalClip::Chunk> &chunks, std::atomic<size_t> &bytes) :
        _chunks(chunks),
        _bytes(bytes) {
    }

    void add(AudioClip::Frame run, int pass) {
        _seconds += secondsOf(run);
        _bytes += run.samples.size();
        if (_chunk && (_chunk->format != run.format || _chunk->pass != pass)) {
            finishChunk();
        }
        if (!_chunk) {
            _chunk.emplace();
            _chunk->format = run.format;
            _chunk->samples = std::move(run.samples);
            _chunk->pass = pass;
        } else {
            _chunk->samples.insert(_chunk->samples.end(), run.samples.begin(), run.samples.end());
        }
        if (secondsOf(*_chunk) >= IncrementalClip::kChunkSeconds) {
            finishChunk();
        }
    }

    void finishChunk() {
        if (_chunk) {
            _chunks.push_back(std::move(*_chunk));
            _chunk.reset();
        }
    }

    float seconds() const { return _seconds; }

private:
    std::vector<IncrementalClip::Chunk> &_chunks;
    std::atomic<size_t> &_bytes;
    std::optional<IncrementalClip::Chunk> _chunk;
    float _seconds {0.0f};
};

} // namespace

IncrementalClip::IncrementalClip(std::string name, std::vector<Source> sources, IJobService &jobs, IClock &clock) :
    _name(std::move(name)),
    _jobs(jobs),
    _clock(clock),
    _decoding(std::make_shared<Decoding>()) {
    _decoding->sources = std::move(sources);
}

IncrementalClip::~IncrementalClip() {
    close();
}

void IncrementalClip::close() {
    if (_job && !_job->finished()) {
        _jobs.cancel(_job);
    }
    _job.reset();
    _decoding.reset();
    _pending.clear();
    _pendingSeconds = 0.0f;
    _stats.pendingBytes = 0;
    _ended = true;
}

void IncrementalClip::end() {
    _job.reset();
    _decoding.reset();
    _ended = true;
}

IncrementalClip::Stats IncrementalClip::stats() const {
    Stats stats = _stats;
    if (_decoding) {
        stats.inputBytes = _decoding->inputBytes;
        stats.decodingBytes = _decoding->decodingBytes;
    }
    stats.deviceBytes = _deviceBytes;
    return stats;
}

void IncrementalClip::setLooping(bool loop, int heard) {
    _loop = loop;
    if (loop) {
        if (!_atEnd) {
            // Nothing was dropped: the decoder goes on into the next time
            // through, and that is given out.
            _lastPass.reset();
        }
        startOverIfLooping();
        return;
    }
    _lastPass = heard;
    // What was decoded of a later time through is not played. The time
    // through that is heard has then been decoded to its end.
    bool past = _takenPass > heard;
    while (!_pending.empty() && _pending.back().pass > heard) {
        _stats.pendingBytes -= _pending.back().samples.size();
        _pendingSeconds -= secondsOf(_pending.back());
        _pending.pop_back();
        past = true;
    }
    if (_pending.empty()) {
        _pendingSeconds = 0.0f;
    }
    if (past) {
        _atEnd = true;
    }
}

// The decoder is a job's while one runs, so the sound starts over only
// between jobs.
void IncrementalClip::startOverIfLooping() {
    if (_atEnd && _loop && !_job && !_ended) {
        _atEnd = false;
        _lastPass.reset();
        _startOver = true;
    }
}

void IncrementalClip::poll() {
    if (!_job || !_job->finished()) {
        return;
    }
    switch (_job->state()) {
    case JobState::Refused: {
        // Whether there is room now is only when to ask again: the job says
        // whether it was taken.
        const auto stats = _jobs.stats();
        if (!stats.accepting) {
            warn("Sound " + _name + " ended: the workers have shut down", LogChannel::Audio);
            end();
        } else if (!_paused && stats.room[static_cast<int>(JobPriority::Demand)]) {
            submit();
        }
        return;
    }
    case JobState::Done: {
        auto &decoded = static_cast<JobOf<Decoded> &>(*_job).value();
        for (auto &chunk : decoded.chunks) {
            if (_lastPass && chunk.pass > *_lastPass) {
                _atEnd = true;
                continue;
            }
            _pendingSeconds += secondsOf(chunk);
            _stats.pendingBytes += chunk.samples.size();
            _pending.push_back(std::move(chunk));
        }
        _decoding->decodingBytes = 0;
        if (decoded.end == Decoded::End::Dead) {
            end();
            return;
        }
        if (decoded.end == Decoded::End::Sound) {
            _atEnd = true;
        }
        _job.reset();
        startOverIfLooping();
        return;
    }
    case JobState::Failed:
        error("Sound " + _name + " ended: " + _job->failureMessage(), LogChannel::Audio);
        end();
        return;
    default:
        end();
        return;
    }
}

std::optional<IncrementalClip::Chunk> IncrementalClip::take() {
    if (_pending.empty()) {
        return std::nullopt;
    }
    auto chunk = std::move(_pending.front());
    _pending.pop_front();
    _takenPass = chunk.pass;
    _stats.pendingBytes -= chunk.samples.size();
    _stats.takenBytes += chunk.samples.size();
    // No sum of what is left drifts from what is there.
    _pendingSeconds = _pending.empty() ? 0.0f : _pendingSeconds - secondsOf(chunk);
    return chunk;
}

void IncrementalClip::setPaused(bool paused) {
    if (_paused && !paused) {
        // The wait for the workers begins again.
        _starvedAt.reset();
    }
    if (paused) {
        // A paused device is not running down what it holds.
        _dueOutAt.reset();
    }
    _paused = paused;
}

bool IncrementalClip::turnedAway() const {
    return !_ended && !_paused && _job && _job->state() == JobState::Refused;
}

std::optional<float> IncrementalClip::refill(float deviceSeconds, float pitch, bool playing) {
    if (_ended || _atEnd || _paused) {
        return std::nullopt;
    }
    if (_job) {
        if (_job->state() != JobState::Refused) {
            return std::nullopt;
        }
        // Turned away. While the sound is heard, waiting costs nothing.
        if (playing) {
            _starvedAt.reset();
        } else if (!_starvedAt) {
            _starvedAt = _clock.micros();
        } else if (_clock.micros() - *_starvedAt >= kMostMicrosWithoutRoom) {
            warn("Sound " + _name + " ended: the workers have had no room for it", LogChannel::Audio);
            end();
        }
        return std::nullopt;
    }
    const float pendingPlay = _pendingSeconds / pitch;
    const float held = deviceSeconds / pitch + pendingPlay;
    if (pendingPlay >= kJobSeconds) {
        return std::nullopt;
    }
    if (held >= kRefillBelowSeconds) {
        return held - kRefillBelowSeconds;
    }
    _jobSeconds = kJobSeconds * pitch;
    submit();
    if (_job->state() == JobState::Refused && !playing) {
        _starvedAt = _clock.micros();
    }
    return std::nullopt;
}

void IncrementalClip::submit() {
    JobRequest request;
    request.name = "Decode sound " + _name;
    request.priority = JobPriority::Demand;
    request.finished = _jobFinished;
    ++_stats.jobs;
    _job = submitJob(_jobs, std::move(request), [decoding = _decoding, name = _name, seconds = _jobSeconds, loop = _loop, startOver = _startOver](const JobContext &context) {
        // How many runs with no samples a job takes from a decoder before
        // it gives the worker back: it has read through this many stretches
        // of bytes that are no sound.
        static constexpr int kMostEmptyRuns = 8;

        Decoded decoded;
        Chunks chunks(decoded.chunks, decoding->decodingBytes);
        auto startPass = [&]() {
            decoding->decoder->rewind();
            ++decoding->pass;
            decoding->soundThisPass = false;
        };
        if (startOver) {
            startPass();
        }
        int emptyRuns = 0;
        while (chunks.seconds() < seconds && emptyRuns < kMostEmptyRuns && !context.cancelled()) {
            std::optional<AudioClip::Frame> run;
            try {
                if (!decoding->decoder) {
                    if (decoding->nextSource == decoding->sources.size()) {
                        decoded.end = Decoded::End::Dead;
                        break;
                    }
                    decoding->decoder = decoding->sources[decoding->nextSource++].open();
                    decoding->inputBytes = decoding->decoder ? decoding->decoder->inputBytes() : 0;
                    continue;
                }
                run = decoding->decoder->decode();
            } catch (const std::exception &e) {
                error("Sound " + name + " not decoded: " + e.what(), LogChannel::Audio);
                if (decoding->sound) {
                    // What has played so far stands; the sound ends here.
                    decoded.end = Decoded::End::Dead;
                    break;
                }
                decoding->decoder.reset();
                decoding->inputBytes = 0;
                continue;
            }
            if (!run) {
                if (!decoding->sound) {
                    if (decoding->sources[decoding->nextSource - 1].silentWhenEmpty) {
                        decoded.end = Decoded::End::Dead;
                        break;
                    }
                    // Nothing in this format: the next is tried.
                    decoding->decoder.reset();
                    decoding->inputBytes = 0;
                } else if (!decoding->soundThisPass) {
                    // Started over, it gave nothing: it is not started over again.
                    decoded.end = Decoded::End::Dead;
                    break;
                } else if (loop) {
                    startPass();
                } else {
                    decoded.end = Decoded::End::Sound;
                    break;
                }
                continue;
            }
            if (run->samples.empty()) {
                ++emptyRuns;
                continue;
            }
            decoding->sound = true;
            decoding->soundThisPass = true;
            chunks.add(std::move(*run), decoding->pass);
        }
        chunks.finishChunk();
        return decoded;
    });
    if (_job->state() != JobState::Refused) {
        _starvedAt.reset();
        _startOver = false;
    }
}

void IncrementalClip::devicePlaysFor(float seconds) {
    _dueOutAt = _clock.micros() + static_cast<uint64_t>(seconds * 1e6f);
}

// Running out is seen at the first look after it happened, which may be well
// after, when the looks are late. The silence is counted from when the device
// was due to run out, as last seen playing, so that it is not the time from
// the look to the restart alone.
void IncrementalClip::underran() {
    ++_stats.underruns;
    const uint64_t now = _clock.micros();
    _underranAt = _dueOutAt ? std::min(*_dueOutAt, now) : now;
    _dueOutAt.reset();
    warn("Sound " + _name + " ran out on the device", LogChannel::Audio);
}

void IncrementalClip::recovered() {
    if (!_underranAt) {
        return;
    }
    const float silent = (_clock.micros() - *_underranAt) / 1e6f;
    _stats.silentSeconds += silent;
    warn(str(boost::format("Sound %s plays again after %.3f s of nothing") % _name % silent), LogChannel::Audio);
    _underranAt.reset();
}

} // namespace audio

} // namespace reone
