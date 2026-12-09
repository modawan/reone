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

#include <array>

namespace reone {

namespace graphics {

class Font;

std::vector<std::string> breakText(const std::string &text, Font &font, int maxWidth, float scale = 1.0f);

/**
 * The diagonals an outline's black copies of a text sit on, in the order
 * they are drawn, each a text outline offset from the text.
 */
constexpr std::array<glm::ivec2, 4> kTextOutlineCorners {{{-1, 1}, {1, 1}, {1, -1}, {-1, -1}}};

/**
 * How far an outline's copies sit from text drawn at \p scale: a pixel
 * scaled with the text, in whole pixels and never under one.
 */
int textOutlineOffset(float scale);

} // namespace graphics

} // namespace reone
