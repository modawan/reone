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

#include <cstdint>

namespace reone {

namespace graphics {

/**
 * Random numbers for something that is only seen, which leaves the game's dice
 * alone. They follow from the seed, the same on every machine.
 */
class VisualRandom {
public:
    explicit VisualRandom(uint32_t seed) :
        _state(seed) {
    }

    /** From 0 to 32767. */
    uint32_t next() {
        // The generator of Microsoft's C library, which gives bits 16 to 30.
        _state = 214013u * _state + 2531011u;
        return (_state >> 16) & 0x7fff;
    }

private:
    uint32_t _state;
};

} // namespace graphics

} // namespace reone
