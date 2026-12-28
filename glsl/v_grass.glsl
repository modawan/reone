#include "u_globals.glsl"
#include "u_grass.glsl"
#include "u_locals.glsl"

uniform sampler2D sLightmap;

layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUV1;
layout(location = 10) in vec3 aClusterPosition;
layout(location = 11) in int aClusterVariant;
layout(location = 12) in vec2 aClusterLightmapUV;
layout(location = 13) in vec2 aClusterSway;
layout(location = 14) in float aClusterTurn;
layout(location = 15) in float aClusterHeight;

out vec4 fragPos;
out vec4 fragPosWorld;
out vec3 fragNormalWorld;
out vec2 fragUV1;
flat out vec3 fragLightmap;
flat out float fragFade;

void main() {
    // An upright quad on its bottom edge, whose top edge is as wide as it is
    // high. It ends where its quarter of the texture has no more grass.
    float top = uGrassTops[aClusterVariant];
    vec3 position = vec3(aPosition.x, aPosition.y * top, aPosition.z);
    vec2 size = uGrassQuadSize * vec2(mix(1.0, aClusterHeight, position.y), aClusterHeight);
    vec3 right = vec3(cos(aClusterTurn), sin(aClusterTurn), 0.0);

    fragPos = vec4(position, 1.0);
    fragPosWorld = vec4(aClusterPosition +
                            right * position.x * size.x +
                            vec3(aClusterSway, size.y) * position.y,
                        1.0);

    gl_Position = uProjection * uView * fragPosWorld;

    // Lit as the ground is, whichever side is seen.
    fragNormalWorld = vec3(0.0, 0.0, 1.0);
    // A quarter of the texture: lower left and right, then upper left and right.
    fragUV1 = 0.5 * (vec2(aUV1.x, aUV1.y * top) + vec2(aClusterVariant % 2, aClusterVariant / 2));
    // The whole cluster is lit as the ground it stands on.
    fragLightmap = isFeatureEnabled(FEATURE_LIGHTMAP) ? textureLod(sLightmap, aClusterLightmapUV, 0.0).rgb : vec3(1.0);

    vec3 toCamera = uCameraPosition.xyz - aClusterPosition;
    float fullRadius2 = uGrassFullRadius * uGrassFullRadius;
    fragFade = 1.0 - clamp((dot(toCamera, toCamera) - fullRadius2) / (uGrassRadius * uGrassRadius - fullRadius2), 0.0, 1.0);
}
