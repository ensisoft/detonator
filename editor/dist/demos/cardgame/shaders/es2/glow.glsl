// A soft elliptical glow that fades to nothing towards every edge of the quad.
// kCenterY decides where the strongest part of the glow sits: near 0.0 it is at
// the top (and the glow fades out towards the bottom), near 1.0 it is at the
// bottom (and the glow fades out towards the top).

#version 300 es

// @uniforms

// material time in seconds.
uniform float kTime;

// custom uniforms that need to match the json description
uniform vec4 kGlowColor;
uniform float kCenterY;
// how far from the center the glow stays at full strength before it starts to
// fade, 0.0 fades right from the center and 0.4 leaves a wide even area.
uniform float kPlateau;
// the shape of the glow: 2.0 is an ellipse, higher values like 4.0 make it more
// like a rounded rectangle. (anything below 1.0 means the default of 2.0)
uniform float kShape;

// @varyings
in vec2 vTexCoord;

void FragmentShaderMain() {
    vec2 uv = vTexCoord;
    float cy = clamp(kCenterY, 0.05, 0.95);

    // normalized distance from the center of the glow, 0 at the center and
    // 1 at the edge of the quad in every direction. The vertical extent is
    // different above and below the center so that the glow reaches exactly
    // the edge of the quad on both sides.
    float dx = (uv.x - 0.5) / 0.5;
    float dy = (uv.y < cy) ? (uv.y - cy) / cy : (uv.y - cy) / (1.0 - cy);
    float p = (kShape < 1.0) ? 2.0 : kShape;
    float d = clamp(pow(pow(abs(dx), p) + pow(abs(dy), p), 1.0 / p), 0.0, 1.0);

    float glow = 1.0 - smoothstep(clamp(kPlateau, 0.0, 0.9), 1.0, d);
    glow *= glow;

    fs_out.color = vec4(kGlowColor.rgb, kGlowColor.a * glow);
}
