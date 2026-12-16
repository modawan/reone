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

uniform sampler2D sHologram;
uniform sampler2DArray sHologramArray;

// A hologram shows only the luminance of its texture, weighted as Force Sight
// weighs it (i_forcesight.glsl, which comes first). Under Force Sight it is
// added over the scene in grey.
const float HOLOGRAM_FORCE_SIGHT_ALPHA = 0.75;
// The least of the scene a hologram covers, as light it only adds is still
// blended by how much it covers.
const float HOLOGRAM_MIN_COVERAGE = 1.0 / 64.0;

// The hologram texture lies over the world, its lines level with the ground.
// Its alpha is how much of the scene shows through; nothing is drawn where it
// is zero.
vec4 sampleHologram(vec3 posWorld) {
    vec2 uv = vec2(length(posWorld.xz), posWorld.z);
    return isFeatureEnabled(FEATURE_HOLOGRAMARRAY)
               ? texture(sHologramArray, vec3(uv, uHologramFrame))
               : texture(sHologram, uv);
}

// A hologram's colour, the brightness of its texture in the colours of the
// hologram texture, and how much of the scene it covers. A hologram that is
// fading, by fade from 1 to 0, gives less light and covers less alike.
vec4 hologramColor(vec3 texColor, vec4 hologram, bool forceSight, float fade) {
    vec3 color = dot(texColor, FORCE_SIGHT_LUMINANCE) * hologram.rgb;
    float coverage = 1.0 - hologram.a;
    if (forceSight) {
        color = vec3(dot(color, FORCE_SIGHT_LUMINANCE) * hologram.a * HOLOGRAM_FORCE_SIGHT_ALPHA);
        coverage = 0.0;
    }
    return vec4(fade * color, max(fade * coverage, HOLOGRAM_MIN_COVERAGE));
}
