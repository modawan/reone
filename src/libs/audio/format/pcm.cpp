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

#include "reone/audio/format/pcm.h"

#include <cmath>

#include "reone/system/exception/validation.h"

namespace reone {

namespace audio {

namespace {

struct Gains {
    float left {0.0f};
    float right {0.0f};
};

constexpr float kMinus3dB = 0.70710678f;
constexpr float kMinus6dB = 0.5f;

Gains gainsOf(Speaker speaker) {
    switch (speaker) {
    case Speaker::FrontLeft:
    case Speaker::FrontLeftOfCentre:
        return {1.0f, 0.0f};
    case Speaker::FrontRight:
    case Speaker::FrontRightOfCentre:
        return {0.0f, 1.0f};
    case Speaker::FrontCentre:
        return {kMinus3dB, kMinus3dB};
    case Speaker::Lfe:
        return {0.0f, 0.0f};
    case Speaker::BackLeft:
    case Speaker::SideLeft:
        return {kMinus3dB, 0.0f};
    case Speaker::BackRight:
    case Speaker::SideRight:
        return {0.0f, kMinus3dB};
    case Speaker::BackCentre:
    case Speaker::Other:
    default:
        return {kMinus6dB, kMinus6dB};
    }
}

void putInt16(ByteBuffer &out, int sample) {
    out.push_back(static_cast<char>(sample & 0xff));
    out.push_back(static_cast<char>((sample >> 8) & 0xff));
}

ChannelLayout padded(ChannelLayout layout, int channels) {
    layout.resize(std::max<size_t>(channels, 0), Speaker::Other);
    return layout;
}

} // namespace

ChannelLayout waveChannelLayout(int channels, uint32_t channelMask) {
    using S = Speaker;
    // SPEAKER_ALL (bit 31) places nothing, nor does a mask of reserved bits
    // alone (bits 18 to 30); both take the default layout.
    constexpr uint32_t kSpeakerAll = 0x80000000;
    constexpr uint32_t kDefinedSpeakers = 0x3ffff;
    if ((channelMask & kSpeakerAll) == 0 && (channelMask & kDefinedSpeakers) != 0) {
        static const S kBits[] {
            S::FrontLeft, S::FrontRight, S::FrontCentre, S::Lfe, S::BackLeft, S::BackRight,
            S::FrontLeftOfCentre, S::FrontRightOfCentre, S::BackCentre, S::SideLeft, S::SideRight};
        ChannelLayout layout;
        for (int bit = 0; bit < 18 && static_cast<int>(layout.size()) < channels; ++bit) {
            if (channelMask & (1u << bit)) {
                layout.push_back(bit < static_cast<int>(std::size(kBits)) ? kBits[bit] : S::Other);
            }
        }
        return padded(std::move(layout), channels);
    }
    switch (channels) {
    case 1:
        return {S::FrontCentre};
    case 2:
        return {S::FrontLeft, S::FrontRight};
    case 3:
        return {S::FrontLeft, S::FrontRight, S::FrontCentre};
    case 4:
        return {S::FrontLeft, S::FrontRight, S::BackLeft, S::BackRight};
    case 5:
        return {S::FrontLeft, S::FrontRight, S::FrontCentre, S::BackLeft, S::BackRight};
    case 6:
        return {S::FrontLeft, S::FrontRight, S::FrontCentre, S::Lfe, S::BackLeft, S::BackRight};
    case 7:
        return {S::FrontLeft, S::FrontRight, S::FrontCentre, S::Lfe, S::BackCentre, S::SideLeft, S::SideRight};
    default:
        return padded({S::FrontLeft, S::FrontRight, S::FrontCentre, S::Lfe, S::BackLeft, S::BackRight, S::SideLeft, S::SideRight}, channels);
    }
}

ChannelLayout vorbisChannelLayout(int channels) {
    using S = Speaker;
    switch (channels) {
    case 1:
        return {S::FrontCentre};
    case 2:
        return {S::FrontLeft, S::FrontRight};
    case 3:
        return {S::FrontLeft, S::FrontCentre, S::FrontRight};
    case 4:
        return {S::FrontLeft, S::FrontRight, S::BackLeft, S::BackRight};
    case 5:
        return {S::FrontLeft, S::FrontCentre, S::FrontRight, S::BackLeft, S::BackRight};
    case 6:
        return {S::FrontLeft, S::FrontCentre, S::FrontRight, S::BackLeft, S::BackRight, S::Lfe};
    case 7:
        return {S::FrontLeft, S::FrontCentre, S::FrontRight, S::SideLeft, S::SideRight, S::BackCentre, S::Lfe};
    case 8:
        return {S::FrontLeft, S::FrontCentre, S::FrontRight, S::SideLeft, S::SideRight, S::BackLeft, S::BackRight, S::Lfe};
    default:
        // The specification leaves more than eight channels to the application.
        return padded({}, channels);
    }
}

AudioClip::Frame makeInt16Run(const int16_t *samples, size_t frameCount, int channels, int sampleRate) {
    return makeInt16Run(samples, frameCount, channels, sampleRate, waveChannelLayout(channels));
}

AudioClip::Frame makeInt16Run(const int16_t *samples, size_t frameCount, int channels, int sampleRate, const ChannelLayout &layout) {
    if (channels < 1) {
        throw ValidationException("Audio: invalid number of channels: " + std::to_string(channels));
    }
    AudioClip::Frame run;
    run.format = SampleFormat {std::min(channels, kMaxRunChannels), sampleRate, SampleType::Int16};
    run.samples.reserve(frameCount * run.format.frameSize());

    if (channels <= kMaxRunChannels) {
        for (size_t i = 0; i < frameCount * channels; ++i) {
            putInt16(run.samples, samples[i]);
        }
        return run;
    }

    std::vector<Gains> gains;
    gains.reserve(channels);
    float leftTotal = 0.0f;
    float rightTotal = 0.0f;
    for (int ch = 0; ch < channels; ++ch) {
        auto gain = gainsOf(ch < static_cast<int>(layout.size()) ? layout[ch] : Speaker::Other);
        leftTotal += gain.left;
        rightTotal += gain.right;
        gains.push_back(gain);
    }
    // A layout of LFE alone mixes to silence; there is nothing to scale.
    float total = std::max({leftTotal, rightTotal, 1.0f});
    for (size_t frame = 0; frame < frameCount; ++frame) {
        const int16_t *in = samples + frame * channels;
        float left = 0.0f;
        float right = 0.0f;
        for (int ch = 0; ch < channels; ++ch) {
            left += in[ch] * gains[ch].left;
            right += in[ch] * gains[ch].right;
        }
        putInt16(run.samples, std::clamp(static_cast<int>(std::lround(left / total)), -32768, 32767));
        putInt16(run.samples, std::clamp(static_cast<int>(std::lround(right / total)), -32768, 32767));
    }
    return run;
}

} // namespace audio

} // namespace reone
