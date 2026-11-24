// Animated casino felt.
//
// A soft lamp drifts slowly over the cloth, a dimmer second light moves
// the opposite way, a faint woven diamond lattice catches the light, slow
// mottled shimmer drifts through the cloth and fine fibre grain keeps the
// surface from looking flat.

#version 300 es

// @uniforms

// material time in seconds.
uniform float kTime;

// custom uniforms that need to match the json description
// cloth color under the lamp
uniform vec4 kFeltColor;
// cloth color in the shadow, away from the lights
uniform vec4 kEdgeColor;
// how fast the lights move (1.0 = normal)
uniform float kLightSpeed;
// lettering mask: white where the title is stitched into the cloth
uniform sampler2D kMask;
// 0 = title fully visible, 1 = title gone. The title dissolves and lifts off
// the cloth as this goes from 0 to 1.
uniform float kTitleFade;

// @varyings
in vec2 vTexCoord;

float Hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

// smooth value noise
float Noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = Hash(i);
    float b = Hash(i + vec2(1.0, 0.0));
    float c = Hash(i + vec2(0.0, 1.0));
    float d = Hash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void FragmentShaderMain() {
    // centered coordinates with the aspect ratio of the table corrected
    // so that circles stay circles.
    vec2 p = (vTexCoord - 0.5) * vec2(1.35, 1.0);
    float t = kTime * kLightSpeed;

    // main lamp wandering around and a dimmer one going the other way.
    vec2 lamp1 = vec2(sin(t * 0.37) * 0.36, cos(t * 0.29) * 0.22);
    vec2 lamp2 = vec2(cos(t * 0.23 + 2.0) * -0.40, sin(t * 0.31 + 1.0) * -0.24);
    float d1 = length(p - lamp1);
    float d2 = length(p - lamp2);
    float light = exp(-d1 * d1 * 2.6) + 0.55 * exp(-d2 * d2 * 3.6);
    // lamps flicker very slightly
    light *= 0.95 + 0.05 * sin(t * 1.7);
    light = clamp(light, 0.0, 1.0) * 0.85;

    light = smoothstep(0.0, 1.0, light);
    vec3 cloth = mix(kEdgeColor.rgb, kFeltColor.rgb, light);

    // woven diamond lattice, rotated 45 degrees.
    vec2 q = vec2(p.x + p.y, p.x - p.y) * 26.0;
    vec2 cell = abs(fract(q) - 0.5);
    float lattice = smoothstep(0.44, 0.50, max(cell.x, cell.y));
    cloth += lattice * 0.022 * (0.35 + light);

    // lettering embedded in the cloth: gold thread that the lamps light up,
    // with a little relief at the letter edges that catches the light.
    // the lettering rises a little and dissolves into the cloth when fading out.
    vec2 mask_uv = vTexCoord + vec2(0.0, kTitleFade * kTitleFade * 0.07);
    float dissolve_t = kTitleFade * 1.5 - 0.25;
    float dissolve = smoothstep(dissolve_t, dissolve_t + 0.25, Noise(vTexCoord * vec2(90.0, 66.0)));
    float h = texture(kMask, mask_uv).r * dissolve;
    vec2 px = 1.6 / vec2(textureSize(kMask, 0));
    float hx = texture(kMask, mask_uv + vec2(px.x, 0.0)).r - texture(kMask, mask_uv - vec2(px.x, 0.0)).r;
    float hy = texture(kMask, mask_uv + vec2(0.0, px.y)).r - texture(kMask, mask_uv - vec2(0.0, px.y)).r;
    vec3 n = normalize(vec3(-hx * 1.4, -hy * 1.4, 1.0));
    vec3 ldir = normalize(vec3(lamp1 - p, 0.55));
    float relief = (dot(n, ldir) - ldir.z) * dissolve;
    // rich gold thread
    vec3 thread = vec3(0.95, 0.74, 0.27) * (0.48 + 0.62 * light);
    cloth = mix(cloth, thread, h * 0.70);
    cloth += relief * 0.30 * (0.3 + light);

    // slow mottled shimmer moving through the cloth.
    float shimmer = Noise(p * 5.0 + vec2(t * 0.20, -t * 0.13));
    cloth *= 0.93 + 0.14 * shimmer;

    // fine fibre grain.
    float grain = Hash(floor(vTexCoord * vec2(520.0, 384.0)));
    cloth *= 0.96 + 0.08 * grain;

    fs_out.color = vec4(cloth, 1.0);
}
