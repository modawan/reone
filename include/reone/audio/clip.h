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

#include "reone/system/types.h"

#include "types.h"

namespace reone {

namespace audio {

class IAudioDecoder;

class AudioClip : boost::noncopyable {
public:
    struct Frame {
        SampleFormat format;
        ByteBuffer samples;
    };

    /** A clip of every run \p decoder gives, or of those it gave before \p stop said to stop. */
    static std::shared_ptr<AudioClip> decodeWhole(IAudioDecoder &decoder, const std::function<bool()> &stop = nullptr);

    /** Adds \p frame to the end. A frame with no samples is left out: it has nothing to play. */
    void add(Frame &&frame);

    int getFrameCount() const;
    const Frame &getFrame(int index) const;
    float duration() const { return _duration; }

private:
    float _duration {0};
    std::vector<Frame> _frames;
};

/**
 * A clip still being decoded elsewhere. The thread that plays it asks for it
 * now and then and never waits for it. Letting go of one that has not ended
 * stops its decoding.
 */
class IPendingClip {
public:
    virtual ~IPendingClip() = default;

    /**
     * The clip once decoding has ended: the clip, or null when there is none
     * to play. Nothing while it is still being decoded.
     */
    virtual std::optional<std::shared_ptr<AudioClip>> poll() = 0;
};

} // namespace audio

} // namespace reone
