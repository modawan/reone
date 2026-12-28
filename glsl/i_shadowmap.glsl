const int NUM_SHADOW_CASCADES = 4;
const int NUM_PCF_SAMPLES = 20;

const float PCF_SAMPLE_RADIUS = 0.1;

const vec3 PCF_SAMPLE_OFFSETS[20] = vec3[](
    vec3(1, 1, 1), vec3(1, -1, 1), vec3(-1, -1, 1), vec3(-1, 1, 1),
    vec3(1, 1, -1), vec3(1, -1, -1), vec3(-1, -1, -1), vec3(-1, 1, -1),
    vec3(1, 1, 0), vec3(1, -1, 0), vec3(-1, -1, 0), vec3(-1, 1, 0),
    vec3(1, 0, 1), vec3(-1, 0, 1), vec3(1, 0, -1), vec3(-1, 0, -1),
    vec3(0, 1, 1), vec3(0, -1, 1), vec3(0, -1, -1), vec3(0, 1, -1));

// How many of four texels of a shadow map are nearer to the light than a depth.
float countShadowed(float depth, vec4 texels) {
    return dot(vec4(greaterThan(vec4(depth), texels)), vec4(1.0));
}

float getDirectionalLightShadow(vec3 worldPos, bool soft, sampler2DArray tex) {
    float viewDepth = -(uView * vec4(worldPos, 1.0)).z;
    int cascade = NUM_SHADOW_CASCADES - 1;
    for (int i = 0; i < NUM_SHADOW_CASCADES; ++i) {
        if (viewDepth < uShadowCascadeFarPlanes[i]) {
            cascade = i;
            break;
        }
    }

    vec4 lightSpacePos = uShadowLightSpace[cascade] * vec4(worldPos, 1.0);
    vec3 projCoords = lightSpacePos.xyz / lightSpacePos.w;
    projCoords = 0.5 * projCoords + 0.5;

    float currentDepth = projCoords.z;
    if (currentDepth > 1.0)
        return 0.0;

    // A hard shadow takes its edge from the one sample under the fragment.
    if (!soft) {
        float depth = texture(tex, vec3(projCoords.xy, cascade)).r;
        return currentDepth > depth ? 1.0 : 0.0;
    }

    // A soft one is the share of the nine texels around the fragment that are
    // in shadow. A gather gives the four that meet at a corner of the
    // fragment's own texel, x to w being the upper left, upper right, lower
    // right and lower left of those. It is taken at the corner itself, half a
    // texel away from where it would change to another four.
    vec2 mapSize = vec2(textureSize(tex, 0));
    vec2 texel = floor(projCoords.xy * mapSize);
    vec4 lowerLeft = textureGather(tex, vec3(texel / mapSize, cascade));
    vec4 lowerRight = textureGather(tex, vec3((texel + vec2(1.0, 0.0)) / mapSize, cascade));
    vec4 upperLeft = textureGather(tex, vec3((texel + vec2(0.0, 1.0)) / mapSize, cascade));
    vec4 upperRight = textureGather(tex, vec3((texel + vec2(1.0, 1.0)) / mapSize, cascade));
    // Each corner after the first adds only the texels not counted yet.
    float numShadowed = countShadowed(currentDepth, lowerLeft) +
                        countShadowed(currentDepth, vec4(lowerRight.yz, upperLeft.xy)) +
                        float(currentDepth > upperRight.y);
    return numShadowed / 9.0;
}

float getPointLightShadow(vec3 worldPos, bool soft, samplerCube tex) {
    vec3 fragToLight = worldPos - uShadowLightPosition.xyz;
    float currentDepth = length(fragToLight);

    float shadow = 0.0;
    if (!soft) {
        float closestDepth = 2500.0 * texture(tex, fragToLight).r;
        shadow = currentDepth > closestDepth ? 1.0 : 0.0;
    } else {
        for (int i = 0; i < NUM_PCF_SAMPLES; ++i) {
            float closestDepth = 2500.0 * texture(tex, fragToLight + PCF_SAMPLE_RADIUS * PCF_SAMPLE_OFFSETS[i]).r;
            shadow += currentDepth > closestDepth ? 1.0 : 0.0;
        }
        shadow /= NUM_PCF_SAMPLES;
    }
    shadow *= 1.0 - smoothstep(uShadowRadius, 2.0 * uShadowRadius, currentDepth);

    return shadow;
}

float getShadow(vec3 worldPos, bool soft, sampler2DArray tex, samplerCube cubeTex) {
    float shadow = (uShadowLightPosition.w == 0.0)
                       ? getDirectionalLightShadow(worldPos, soft, tex)
                       : getPointLightShadow(worldPos, soft, cubeTex);
    shadow *= uShadowStrength;
    return shadow;
}
