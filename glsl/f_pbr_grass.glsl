#include "u_globals.glsl"
#include "u_grass.glsl"
#include "u_locals.glsl"

#include "i_gbuf.glsl"
#include "i_hash.glsl"
#include "i_hashedalpha.glsl"

uniform sampler2D sMainTex;

in vec4 fragPos;
in vec4 fragPosWorld;
in vec3 fragNormalWorld;
in vec2 fragUV1;
flat in int fragVariant;
flat in vec3 fragLightmap;

layout(location = 0) out vec4 fragDiffuseColor;
layout(location = 1) out vec4 fragEyeNormal;
layout(location = 2) out vec4 fragLightmapColor;
layout(location = 3) out vec4 fragSelfIllumColor;

void main() {
    vec2 uv = vec2(0.5) * fragUV1;
    uv.y += 0.5 * (fragVariant / 2);
    uv.x += 0.5 * (fragVariant % 2);

    vec4 mainTexSample = texture(sMainTex, uv);
    hashedAlphaTest(mainTexSample.a, fragPos.xyz);

    vec3 eyeNormal = transpose(mat3(uViewInv)) * normalize(fragNormalWorld);
    eyeNormal = 0.5 * eyeNormal + 0.5;

    float features = packGeometryFeatures(false, false, isFeatureEnabled(FEATURE_FOG), false, true);

    fragDiffuseColor = mainTexSample;
    fragLightmapColor = vec4(fragLightmap, features);

    fragSelfIllumColor = vec4(uGrassSelfIllumColor.rgb, 0.0);
    fragEyeNormal = vec4(eyeNormal, 0.0);
}
