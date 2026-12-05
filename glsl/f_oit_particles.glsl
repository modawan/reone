#include "u_globals.glsl"
#include "u_locals.glsl"
#include "u_particles.glsl"

#include "i_forcesight.glsl"
#include "i_oit.glsl"

uniform sampler2D sMainTex;

in vec2 fragUV1;
flat in int fragInstanceID;

layout(location = 0) out vec4 fragColor1;
layout(location = 1) out vec4 fragColor2;
layout(location = 2) out vec4 fragAdditive;

void main() {
    float oneOverGridX = 1.0 / uGridSize.x;
    float oneOverGridY = 1.0 / uGridSize.y;

    vec2 uv = fragUV1;
    uv.x *= oneOverGridX;
    uv.y *= oneOverGridY;

    int frame = int(uParticles[fragInstanceID].positionFrame.w);
    if (frame > 0) {
        uv.y += oneOverGridY * (frame / uGridSize.x);
        uv.x += oneOverGridX * (frame % uGridSize.x);
    }

    vec4 mainTexSample = texture(sMainTex, uv);
    vec3 objectColor = uParticles[fragInstanceID].color.rgb * mainTexSample.rgb;
    if (uForceSight != 0) {
        objectColor = forceSightGrey(objectColor);
    }
    float objectAlpha = uParticles[fragInstanceID].color.a * mainTexSample.a;
    if (objectAlpha == 0.0) {
        discard;
    }

    if (isFeatureEnabled(FEATURE_ADDITIVE)) {
        // A lightening particle adds its colour, weighted by its alpha, and
        // covers nothing.
        fragColor1 = vec4(0.0);
        fragColor2 = vec4(0.0);
        fragAdditive = vec4(objectColor * objectAlpha, 0.0);
        return;
    }

    float w = OIT_weight(gl_FragCoord.z, objectAlpha);
    fragColor1 = vec4(objectColor * w, objectAlpha);
    fragColor2 = vec4(w);
    fragAdditive = vec4(0.0);
}
