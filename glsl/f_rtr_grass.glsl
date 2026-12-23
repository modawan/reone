#include "u_globals.glsl"
#include "u_grass.glsl"
#include "u_locals.glsl"

#include "i_fog.glsl"
#include "i_forcesight.glsl"
#include "i_shadowmap.glsl"

uniform sampler2D sMainTex;
uniform sampler2DArray sShadowMap;
uniform samplerCube sShadowMapCube;

in vec4 fragPosWorld;
in vec3 fragNormalWorld;
in vec2 fragUV1;
flat in vec3 fragLightmap;
flat in float fragFade;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 fragHilights;

// Below this, a texel is left out and what is behind it is not hidden.
const float ALPHA_THRESHOLD = 0.4;

void main() {
    vec4 mainTexSample = texture(sMainTex, fragUV1);
    float alpha = mainTexSample.a * fragFade;
    if (alpha <= ALPHA_THRESHOLD) {
        discard;
    }

    vec3 color = mainTexSample.rgb;
    if (isFeatureEnabled(FEATURE_LIGHTMAP)) {
        color *= fragLightmap;
    } else if (uGrassSelfIllumColor.rgb != vec3(0.0)) {
        // An area that gives no colour leaves the grass as bright as its texture.
        color *= uGrassSelfIllumColor.rgb;
    }
    // A shadow takes away the ground's light, and the light of what grows on
    // it. The blades break up its edge, so grass takes the hard one.
    if (isFeatureEnabled(FEATURE_SHADOWS)) {
        color *= 1.0 - getShadow(uCameraPosition.xyz - fragPosWorld.xyz, fragPosWorld.xyz, fragNormalWorld, false, sShadowMap, sShadowMapCube);
    }
    if (uForceSight != 0) {
        color = forceSightGrey(color);
    }
    if (isFeatureEnabled(FEATURE_FOG)) {
        color = mix(color, uFogColor.rgb, getFog(fragPosWorld.xyz));
    }
    fragColor = vec4(color, alpha);
    fragHilights = vec4(vec3(0.0), alpha);
}
