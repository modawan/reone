#include "u_globals.glsl"

layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUV1;
layout(location = 10) in vec3 aParticlePosition;
layout(location = 11) in int aParticleFrame;
layout(location = 12) in vec3 aParticleRight;
layout(location = 13) in vec3 aParticleUp;
layout(location = 14) in vec2 aParticleSize;
layout(location = 15) in vec4 aParticleColor;

out vec2 fragUV1;
flat out int fragFrame;
flat out vec4 fragParticleColor;

void main() {
    vec4 positionWorld = vec4(aParticlePosition +
                                  aParticleRight * aPosition.x * aParticleSize.x +
                                  aParticleUp * aPosition.y * aParticleSize.y,
                              1.0);
    gl_Position = uProjection * uView * positionWorld;

    fragUV1 = aUV1;
    fragFrame = aParticleFrame;
    fragParticleColor = aParticleColor;
}
