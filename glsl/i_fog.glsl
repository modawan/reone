float getFog(vec3 worldPos) {
    float c = length(worldPos - uCameraPosition.xyz);
    // Fog with no depth between its near and far distances starts all at
    // once at the far one.
    float range = uFogFar - uFogNear;
    if (range <= 0.0) {
        return step(uFogFar, c);
    }
    float f = (uFogFar - c) / range;
    return 1.0 - clamp(f, 0.0, 1.0);
}
