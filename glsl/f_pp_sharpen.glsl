#include "u_screeneffect.glsl"

uniform sampler2D sMainTex;

noperspective in vec2 fragUV1;

out vec4 fragColor;

void main() {
    float neighbor = uSharpenAmount * -1.0;
    float center = uSharpenAmount * 4.0 + 1.0;

    // The colour and its alpha are sharpened alike, so a picture of colours
    // multiplied by their alpha stays so along its edges.
    vec4 color =
        center * texture(sMainTex, fragUV1) +
        neighbor * textureOffset(sMainTex, fragUV1, ivec2(0, 1)) +
        neighbor * textureOffset(sMainTex, fragUV1, ivec2(-1, 0)) +
        neighbor * textureOffset(sMainTex, fragUV1, ivec2(1, 0)) +
        neighbor * textureOffset(sMainTex, fragUV1, ivec2(0, -1));

    fragColor = clamp(color, 0.0, 1.0);
}
