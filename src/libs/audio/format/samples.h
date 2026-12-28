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

#pragma once

#include <cmath>

namespace reone {

namespace audio {

// A stored sample is given as the 16-bit sample of the same level: a signed
// number of N bits is 2^(N-16) times that sample, and a floating point
// number, whose full scale is one, is that sample over 32768. What comes of
// it is taken to the nearest whole sample, to the higher of two as near, and
// held to the highest sample, 32767, or the lowest, -32768, where it is
// beyond them.
//
// So a level is given the same sample however it was stored, and a 16-bit
// sample stored in more bits comes back as it was. A whole number is held
// only within half a step of the top. A floating point number is held from
// full scale up, and from past full scale down.

/**
 * A signed sample of \p bits bits, more than 16, as one of 16. It comes as
 * its bits stand, in the low bits of an unsigned number.
 */
inline int16_t toInt16(uint32_t sample, int bits) {
    // Counted up from the lowest sample there is, no sample is negative, and
    // none of the arithmetic here is of signed numbers.
    const uint32_t fromLowest = sample ^ (1u << (bits - 1));
    const int dropped = bits - 16;
    const uint32_t nearest = (fromLowest >> dropped) + ((fromLowest >> (dropped - 1)) & 1);
    return static_cast<int16_t>(static_cast<int32_t>(std::min<uint32_t>(nearest, 0xffff)) - 0x8000);
}

/** A floating point sample as one of 16 bits. One that is not a number is silence. */
inline int16_t toInt16(float sample) {
    if (std::isnan(sample)) {
        return 0;
    }
    // As a double, the level takes the half without being rounded, so one
    // just short of half way between two samples is not taken for half way.
    // An infinite one stays infinite, and is held to the highest or lowest.
    const double nearest = std::floor(static_cast<double>(sample) * 32768.0 + 0.5);
    return static_cast<int16_t>(std::clamp(nearest, -32768.0, 32767.0));
}

} // namespace audio

} // namespace reone
