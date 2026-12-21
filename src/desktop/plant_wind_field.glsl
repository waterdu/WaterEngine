// W4 field-specific deformation. The same vertex function is evaluated by
// the underlying Filament material for color, shadows and depth capture.

float footstepPress(vec2 pos, vec4 mark) {
    if (mark.z <= 0.0) return 0.0;
    vec2 forward = vec2(sin(mark.w), cos(mark.w));
    vec2 offset = pos - mark.xy;
    vec2 axis = forward * clamp(dot(forward, offset), -0.17, 0.30);
    float d = length(offset - axis);
    return mark.z * (1.0 - smoothstep(0.09, 0.43, d));
}
vec3 plantStepWorld(vec3 wp, float floorY, vec4 a, vec4 b, vec4 c) {
    float h = max(0.0, wp.y - floorY);
    float weight = smoothstep(0.015, 0.45, h);
    float p = footstepPress(wp.xz, a);
    float q = footstepPress(wp.xz, b);
    float r = footstepPress(wp.xz, c);
    float force = clamp(p + q + r, 0.0, 1.0);
    vec2 direction = p*vec2(sin(a.w),cos(a.w)) +
                     q*vec2(sin(b.w),cos(b.w)) +
                     r*vec2(sin(c.w),cos(c.w));
    wp.xz += direction * (weight * min(0.48, h));
    wp.y -= h * weight * force * 0.66;
    return wp;
}
vec3 plantWindWorld(vec3 wp, vec4 dirAmp, vec4 shape, vec4 clock, float rootWeight) {
    vec2 d = dirAmp.xz;
    vec2 crosswind = vec2(-d.y, d.x);
    float along = dot(wp.xz, d);
    float across = dot(wp.xz, crosswind);
    float f = fract(clock.x * 0.22 - along * 0.092);
    float edge = smoothstep(0.0, 0.12, f) * (1.0 - smoothstep(0.19, 0.47, f));
    bool crop = clock.y > 1.5;
    float phase = clock.x * (crop ? 2.10 : 3.35) - along * (crop ? 1.18 : 1.85)
                + (crop ? 0.27 : 0.62) * sin(across * (crop ? 0.46 : 1.17));
    float strength = dirAmp.w * rootWeight;
    float forward = strength * (0.36 + shape.w * edge * 0.74
                                  + (crop ? 0.54 : 0.44) * sin(phase));
    float lateral = strength * (crop ? 0.14 : 0.31) * sin(phase * 1.74 + across * 0.61);
    float local = max(wp.y - shape.y, 0.0);
    float sag = min(local * 0.28, (forward * forward + lateral * lateral)
                                    * (crop ? 0.47 : 0.31) / max(0.10, shape.x));
    wp.xz += d * forward + crosswind * lateral;
    wp.y -= sag;
    return wp;
}
