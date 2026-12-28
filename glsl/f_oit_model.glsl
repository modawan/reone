#include "u_globals.glsl"
#include "u_locals.glsl"

#include "i_fog.glsl"
#include "i_forcesight.glsl"
#include "i_hologram.glsl"
#include "i_math.glsl"
#include "i_lighting.glsl"
#include "i_normalmap.glsl"
#include "i_oit.glsl"

#include "i_envmap.glsl"

uniform sampler2D sMainTex;
uniform sampler2DArray sMainTexArray;
uniform sampler2D sLightmap;
uniform sampler2D sEnvMap;
uniform sampler2D sNormalMap;
uniform sampler2DArray sBumpMapArray;
uniform samplerCube sEnvMapCube;

in vec4 fragPosWorld;
in vec3 fragNormalWorld;
in vec2 fragUV1;
in vec2 fragUV2;
in mat3 fragTBN;

layout(location = 0) out vec4 fragColor1;
layout(location = 1) out vec4 fragColor2;
layout(location = 2) out vec4 fragAdditive;

vec3 getNormal(vec2 uv) {
    if (isFeatureEnabled(FEATURE_NORMALMAP)) {
        return normalFromNormalMap(sNormalMap, uv, fragTBN);
    } else if (isFeatureEnabled(FEATURE_BUMPMAP)) {
        return normalFromBumpMap(sBumpMapArray, uv, fragTBN);
    } else {
        return normalize(fragNormalWorld);
    }
}

void main() {
    vec2 uv = vec2(uUV * vec3(fragUV1, 1.0));

    vec4 mainTexSample = isFeatureEnabled(FEATURE_MAINTEXARRAY)
                             ? texture(sMainTexArray, vec3(uv, uMainTexFrame))
                             : texture(sMainTex, uv);
    vec3 diffuseColor = mainTexSample.rgb;
    float diffuseAlpha = mainTexSample.a;

    if (isFeatureEnabled(FEATURE_HOLOGRAM)) {
        // A hologram is not lit.
        vec4 hologram = sampleHologram(fragPosWorld.xyz);
        if (hologram.a == 0.0 || uColor.a == 0.0) {
            discard;
        }
        vec4 color = hologramColor(diffuseColor, hologram, uForceSight != 0, uColor.a);
        // What shows through it is in the fog already.
        if (isFeatureEnabled(FEATURE_FOG)) {
            color.rgb = mix(color.rgb, uFogColor.rgb * color.a, getFog(fragPosWorld.xyz));
        }
        float hologramWeight = OIT_weight(gl_FragCoord.z, color.a);
        fragColor1 = vec4(color.rgb / color.a * hologramWeight, color.a);
        fragColor2 = vec4(hologramWeight);
        fragAdditive = vec4(0.0);
        return;
    }

    vec3 normal = getNormal(uv);

    // Where its alpha is zero, a surface blends to nothing, and this pass writes
    // no depth, so there is nothing to discard. With a discard here, Apple's
    // driver loses solid surfaces too.
    float objectAlpha = uColor.a;
    if (!isFeatureEnabled(FEATURE_ENVMAP)) {
        objectAlpha *= diffuseAlpha;
    }

    vec3 ambient = vec3(0.0);
    vec3 diffuse = uSelfIllumColor.rgb;
    if (isFeatureEnabled(FEATURE_LIGHTMAP)) {
        vec4 lightmapSample = texture(sLightmap, fragUV2);
        diffuse += lightmapSample.rgb;
        if (isFeatureEnabled(FEATURE_WATER)) {
            diffuse = mix(vec3(1.0), diffuse, 0.2);
        }
    } else if (!isFeatureEnabled(FEATURE_STATIC)) {
        ambient += uAmbientColor.rgb * uWorldAmbientColor.rgb;
    }
    for (int i = 0; i < uNumLights; ++i) {
        if (isFeatureEnabled(FEATURE_STATIC) && uLights[i].dynamicType != LIGHT_DYNAMIC_TYPE_ALL) {
            continue;
        }
        vec3 lightPos = uLights[i].position.xyz - fragPosWorld.xyz;
        float lightDist = length(lightPos);
        if (lightDist > uLights[i].radius * uLights[i].radius) {
            continue;
        }
        vec3 lightDir = lightPos / max(1e-4, lightDist);
        float diff = max(0.0, dot(normal, lightDir));
        float attenuation = lightAttenuationQuadratic(uLights[i], lightDist);
        vec3 lightColor = lightScale(uLights[i], isFeatureEnabled(FEATURE_UNSCALEDLIGHTS)) * uLights[i].color.rgb;
        if (uLights[i].ambientOnly) {
            ambient += attenuation * uAmbientColor.rgb * lightColor;
        } else {
            diffuse += diff * attenuation * uDiffuseColor.rgb * lightColor;
        }
    }
    vec3 lighting = min(vec3(1.0), ambient + max(vec3(0.0), diffuse));
    if (uIllumination.a > 0.0) {
        lighting = max(vec3(0.0), lighting + 2.0 * uIllumination.rgb - 1.0);
    }

    vec3 objectColor = lighting * uColor.rgb * diffuseColor;
    if (uForceSight != 0 && isFeatureEnabled(FEATURE_FORCEGLOW)) {
        // The glow is added over the scene: its own colour weighted by the
        // texture's coverage.
        objectAlpha = diffuseAlpha * FORCE_SIGHT_GLOW_ALPHA;
        if (objectAlpha == 0.0) {
            discard;
        }
        objectColor = forceSightGlow(diffuseColor, uForceSightColor) / objectAlpha;
        float glowWeight = OIT_weight(gl_FragCoord.z, objectAlpha);
        fragColor1 = vec4(objectColor * glowWeight, objectAlpha);
        fragColor2 = vec4(glowWeight);
        fragAdditive = vec4(0.0);
        return;
    }
    if (uForceSight != 0) {
        objectColor = forceSightGrey(objectColor);
        objectAlpha *= uForceSightColor.a;
    } else {
        if (isFeatureEnabled(FEATURE_ENVMAP)) {
            vec3 I = normalize(fragPosWorld.xyz - uCameraPosition.xyz);
            vec3 R = reflect(I, normal);
            vec4 envmapSample = sampleEnvMap(sEnvMap, sEnvMapCube, R);
            objectColor += envmapSample.rgb * (1.0 - diffuseAlpha);
        }
        if (isFeatureEnabled(FEATURE_WATER)) {
            objectColor *= uWaterAlpha;
        }
    }

    float fog = isFeatureEnabled(FEATURE_FOG) ? getFog(fragPosWorld.xyz) : 0.0;

    if (isFeatureEnabled(FEATURE_ADDITIVE)) {
        // An additive surface adds its lit colour, weighted by its alpha, and
        // covers nothing. In fog it adds less, and nothing past the fog's far
        // distance.
        vec3 added = objectColor * objectAlpha * (1.0 - fog);
        fragColor1 = vec4(0.0);
        fragColor2 = vec4(0.0);
        fragAdditive = vec4(added, 0.0);
        return;
    }

    // A see-through surface takes on the fog's colour with distance, as an
    // opaque one does.
    objectColor = mix(objectColor, uFogColor.rgb, fog);

    // Drawn over the picture where it lies, the surface covers by its alpha
    // what is behind it, hilights included.
    if (isFeatureEnabled(FEATURE_COMPOSITE)) {
        fragColor1 = vec4(objectColor * objectAlpha, objectAlpha);
        fragColor2 = vec4(0.0, 0.0, 0.0, objectAlpha);
        fragAdditive = vec4(0.0);
        return;
    }

    float w = OIT_weight(gl_FragCoord.z, objectAlpha);
    fragColor1 = vec4(objectColor * w, objectAlpha);
    fragColor2 = vec4(w);
    fragAdditive = vec4(0.0);
}
