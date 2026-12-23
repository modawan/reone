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

out vec4 fragPos;
out vec4 fragPosWorld;
out vec3 fragNormalWorld;
out vec2 fragUV1;
flat out int fragVariant;
flat out vec3 fragLightmap;

void main() {
    vec3 clusterToCamera = aClusterPosition - uCameraPosition.xyz;
    float A = asin(smoothstep(0.5 * uGrassRadius, uGrassRadius, length(clusterToCamera)));
    mat4 pitch = mat4(
        1.0, 0.0, 0.0, 0.0,
        0.0, cos(A), sin(A), 0.0,
        0.0, -sin(A), cos(A), 0.0,
        0.0, 0.0, 0.0, 1.0);

    mat4 M = pitch * uView;
    vec3 right = vec3(M[0][0], M[1][0], M[2][0]);
    vec3 up = vec3(M[0][1], M[1][1], M[2][1]);

    fragPos = vec4(aPosition, 1.0);
    fragPosWorld = vec4(aClusterPosition +
                            right * aPosition.x * uGrassQuadSize.x +
                            up * aPosition.y * uGrassQuadSize.y +
                            vec3(aClusterSway, 0.0) * aPosition.y,
                        1.0);

    gl_Position = uProjection * uView * fragPosWorld;

    fragNormalWorld = cross(right, up);
    fragUV1 = aUV1;
    fragVariant = aClusterVariant;
    // The whole cluster is lit as the ground it stands on.
    fragLightmap = isFeatureEnabled(FEATURE_LIGHTMAP) ? textureLod(sLightmap, aClusterLightmapUV, 0.0).rgb : vec3(1.0);
}
