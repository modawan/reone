#include "u_locals.glsl"

#include "i_forcesight.glsl"
#include "i_hologram.glsl"

uniform sampler2D sMainTex;
uniform sampler2DArray sMainTexArray;

in vec4 fragPosWorld;
in vec2 fragUV1;

void main() {
    if (isFeatureEnabled(FEATURE_HOLOGRAM)) {
        if (sampleHologram(fragPosWorld.xyz).a == 0.0 || uColor.a == 0.0) {
            discard;
        }
        return;
    }
    vec2 uv = vec2(uUV * vec3(fragUV1, 1.0));
    float alpha = isFeatureEnabled(FEATURE_MAINTEXARRAY)
                      ? texture(sMainTexArray, vec3(uv, uMainTexFrame)).a
                      : texture(sMainTex, uv).a;
    if (alpha * uColor.a == 0.0) {
        discard;
    }
}
