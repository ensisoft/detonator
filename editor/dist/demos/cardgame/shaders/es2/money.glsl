// Falling money particles.
//
// Every particle is a point sprite showing either a banknote or a coin from
// the money atlas (banknote in the left half, coin in the right half).
// The shader makes each one tumble and flip as it falls: it rotates the
// sprite, squashes it horizontally to fake turning around its vertical axis
// and darkens it as it turns edge on so it reads as a 3D flutter.

#version 300 es

// @uniforms

// material time in seconds.
uniform float kTime;
// the money atlas
uniform sampler2D kTexture;

// @varyings

#ifdef DRAW_POINTS
  // when drawing points gl_PointCoord must be used for the texture
  // coordinates, there are no per vertex texture coordinates.
  #define vTexCoord gl_PointCoord
#else
  in vec2 vTexCoord;
#endif

#ifdef GEOMETRY_IS_PARTICLES
  in float vParticleAlpha;
  in float vParticleRandomValue;
  in float vParticleTime;
  in float vParticleAngle;
#else
  // dummies for the material editor
  #define vParticleAlpha 1.0
  #define vParticleRandomValue 0.0
  #define vParticleTime kTime
  #define vParticleAngle 0.0
#endif

void FragmentShaderMain() {
    float r = vParticleRandomValue;

    // roughly one in five particles is a coin.
    bool coin = fract(r * 13.7) > 0.8;

    // slow wobble around the sprite's center plus a per particle tilt.
    float tilt = (fract(r * 3.1) - 0.5) * 1.4;
    float angle = tilt + sin(kTime * (0.7 + fract(r * 5.3)) + r * 40.0) * 0.45;

    // turning around the vertical axis, each particle at its own pace.
    float phase = kTime * (1.6 + 2.4 * fract(r * 7.13)) + r * 50.0;
    float turn  = cos(phase);
    float side  = max(abs(turn), 0.10);

    vec2 p = vTexCoord - vec2(0.5, 0.5);
    float c = cos(angle);
    float s = sin(angle);
    // undo the rotation and the squash to find the texture position
    p = vec2(c * p.x + s * p.y, -s * p.x + c * p.y);
    p.x /= side;

    vec2 uv = p + vec2(0.5, 0.5);
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
        discard;

    // pick the half of the atlas
    uv.x = uv.x * 0.5 + (coin ? 0.5 : 0.0);
    vec4 tex = texture(kTexture, uv);

    // shading: dark when edge on, a sheen when facing the light.
    float shade = 0.55 + 0.45 * side;
    if (turn < 0.0)
        shade *= 0.92;   // the back side is a touch darker
    vec3 color = tex.rgb * shade;
    if (coin)
        color += vec3(0.35, 0.30, 0.10) * pow(side, 12.0) * tex.a;

    float alpha = tex.a * vParticleAlpha;
    if (alpha < 0.02)
        discard;

    fs_out.color = vec4(color, alpha);
}
