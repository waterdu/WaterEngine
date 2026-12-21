// Common W3 look constants. Keep the original artistic .035 refractive term.
float weWaterFresnel(float ndv) {
    return 0.035 + 0.965 * pow(1.0 - clamp(ndv, 0.0, 1.0), 5.0);
}
vec3 weWaterTransmission(float span, float absorption) {
    return exp(-span*max(absorption,.02)*vec3(1.05,.54,.32));
}
float weWaterRingProfile(float x, float radius, float decay) {
    return exp(-0.9*x*x)*sin(x*3.15)*decay*(0.68+0.32/(1.0+radius));
}
