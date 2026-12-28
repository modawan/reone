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

#include "u_locals.glsl"
#include "i_alphaedge.glsl"
#include "i_punchthrough.glsl"

uniform sampler2D sMainTex;

in vec2 fragUV1;

out vec4 fragColor;

void main() {
    vec2 uv = vec2(uUV * vec3(fragUV1, 1.0));
    vec4 mainTexSample = texture(sMainTex, uv);
    // An image that punches through is cut at its own alpha, unsharpened.
    float alpha = isFeatureEnabled(FEATURE_PUNCHTHROUGH)
                      ? mainTexSample.a
                      : sharpenMagnifiedAlpha(sMainTex, uv, mainTexSample.a);
    fragColor = punchThrough(vec4(uColor.rgb * mainTexSample.rgb, uColor.a * alpha));
}
