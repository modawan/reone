#include "u_globals.glsl"
#include "u_grass.glsl"
#include "u_locals.glsl"

#include "i_fog.glsl"
#include "i_forcesight.glsl"
#include "i_hash.glsl"
#include "i_hashedalpha.glsl"

uniform sampler2D sMainTex;

in vec4 fragPos;
in vec4 fragPosWorld;
in vec3 fragNormalWorld;
in vec2 fragUV1;
flat in vec3 fragLightmap;
flat in float fragFade;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 fragHilights;

void main() {
    vec4 mainTexSample = texture(sMainTex, fragUV1);
    hashedAlphaTest(mainTexSample.a * fragFade, fragPos.xyz);

    vec3 color = mainTexSample.rgb;
    if (isFeatureEnabled(FEATURE_LIGHTMAP)) {
        color *= fragLightmap;
    } else if (uGrassSelfIllumColor.rgb != vec3(0.0)) {
        // An area that gives no colour leaves the grass as bright as its texture.
        color *= uGrassSelfIllumColor.rgb;
    }
    if (uForceSight != 0) {
        color = forceSightGrey(color);
    }
    if (isFeatureEnabled(FEATURE_FOG)) {
        color = mix(color, uFogColor.rgb, getFog(fragPosWorld.xyz));
    }
    fragColor = vec4(color, 1.0);
    fragHilights = vec4(0.0);
}
