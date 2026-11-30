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

// An image whose TXI blends it by punching through is drawn opaque where its
// alpha is above this, and not drawn elsewhere.
const float PUNCHTHROUGH_ALPHA = 0.35;

vec4 punchThrough(vec4 color) {
    if (!isFeatureEnabled(FEATURE_PUNCHTHROUGH)) {
        return color;
    }
    if (color.a <= PUNCHTHROUGH_ALPHA) {
        discard;
    }
    return vec4(color.rgb, 1.0);
}
