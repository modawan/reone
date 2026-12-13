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

#include "reone/audio/clip.h"
#include "reone/system/types.h"

namespace reone {

namespace audio {

/** The 16-bit samples of \p run, interleaved as stored. */
inline std::vector<int16_t> int16Samples(const AudioClip::Frame &run) {
    std::vector<int16_t> samples(run.samples.size() / 2);
    for (size_t i = 0; i < samples.size(); ++i) {
        auto lo = static_cast<uint8_t>(run.samples[2 * i]);
        auto hi = static_cast<uint8_t>(run.samples[2 * i + 1]);
        samples[i] = static_cast<int16_t>(lo | (hi << 8));
    }
    return samples;
}

/** The 16-bit samples of every run of \p clip, one after another. */
inline std::vector<int16_t> int16Samples(const AudioClip &clip) {
    std::vector<int16_t> samples;
    for (int i = 0; i < clip.getFrameCount(); ++i) {
        auto run = int16Samples(clip.getFrame(i));
        samples.insert(samples.end(), run.begin(), run.end());
    }
    return samples;
}

/*
 * Sounds encoded by the reference encoders, for the decoder tests. They were
 * made with sox 14.4.2, vorbis-tools 1.4.3, flac 1.5.0 and ffmpeg 9.0.2:
 *
 *   sox -n -r 44100 -c 1 -b 16 sine_mono.wav synth 0.1 sine 441 vol 0.5
 *   oggenc -Q -q 0 --serial 1 -o sine_mono.ogg sine_mono.wav
 *   ffmpeg -i sine_mono.wav -c:a libmp3lame -b:a 32k sine_mono.mp3
 *   ffmpeg -i sine_mono.wav -c:a libopus -b:a 16k sine_mono.opus
 *   sox -n -r 22050 -c 1 -b 16 sine_mono_22k.wav synth 0.1 sine 441 vol 0.5
 *   ffmpeg -i sine_mono_22k.wav -c:a libmp3lame -b:a 48k -id3v2_version 0 -write_xing 0 sine_mono_22k.mp3
 *   sox sine_mono.wav fr_only_51.wav remix 0 1 0 0 0 0
 *   sox sine_mono.wav fr_only_71.wav remix 0 1 0 0 0 0 0 0
 *   oggenc -Q -q 0 --serial 1 -o fr_only_51.ogg fr_only_51.wav   (and fr_only_71)
 *   flac -8 --no-seektable --no-padding -o triangle_stereo.flac triangle_stereo.wav
 *   flac --ogg --no-seektable --no-padding --serial-number=1 -o triangle_stereo.oga triangle_stereo.wav
 *
 * where triangle_stereo.wav is triangleStereoPcm() as a 22050 Hz 16-bit WAV.
 */

/** 4410 frames of a 441 Hz sine at 44.1 kHz, mono, LAME 32 kbps with a LAME tag. */
ByteBuffer sineMonoMp3();

/** The same sine as Ogg Vorbis. */
ByteBuffer sineMonoVorbis();

/** triangleStereoPcm() as native FLAC. */
ByteBuffer triangleStereoFlac();

/** triangleStereoPcm() as FLAC in Ogg. */
ByteBuffer triangleStereoOggFlac();

/**
 * 0.1 s of the sine at 22050 Hz, mono, 48 kbps with no tag or Info frame:
 * every frame header is FF F3 60 C4, as the games' wrapper opens.
 */
ByteBuffer sineMono22kMp3();

/**
 * The 44.1 kHz sine in the front right channel only, as Ogg Vorbis in 5.1
 * and 7.1. ffmpeg's own decoder puts all of it in front right.
 */
ByteBuffer frontRightOnly51Vorbis();
ByteBuffer frontRightOnly71Vorbis();

/** The first Ogg page of the sine as Ogg Opus. */
ByteBuffer sineMonoOpusFirstPage();

constexpr int kTriangleFrames = 1000;
constexpr int kTriangleSampleRate = 22050;

/** One sample of a triangle wave of integers with a period of 100 and a peak of 10000. */
inline int16_t triangle(int n) {
    constexpr int kPeriod = 100;
    constexpr int kQuarter = kPeriod / 4;
    constexpr int kPeak = 10000;
    int p = n % kPeriod;
    // Python's floor division, which made the fixture, for the negative quarter.
    auto floorDiv = [](int a, int b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); };
    if (p < kQuarter) {
        return static_cast<int16_t>(floorDiv(kPeak * p, kQuarter));
    }
    if (p < 3 * kQuarter) {
        return static_cast<int16_t>(kPeak - floorDiv(kPeak * (p - kQuarter), kQuarter));
    }
    return static_cast<int16_t>(-kPeak + floorDiv(kPeak * (p - 3 * kQuarter), kQuarter));
}

/** The triangle's interleaved stereo samples: the wave left, minus half of it right. */
inline std::vector<int16_t> triangleStereoPcm() {
    std::vector<int16_t> samples;
    for (int n = 0; n < kTriangleFrames; ++n) {
        int16_t left = triangle(n);
        // Python's -x // 2 rounds towards minus infinity.
        int right = -left;
        right = right / 2 - ((right % 2 != 0) && (right < 0));
        samples.push_back(left);
        samples.push_back(static_cast<int16_t>(right));
    }
    return samples;
}

} // namespace audio

} // namespace reone
