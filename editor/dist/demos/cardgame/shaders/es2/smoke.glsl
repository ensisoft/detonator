// Soft cigar smoke puffs.
//
// Every particle is a point sprite drawn as a lumpy soft disc. A puff starts
// off whitish and dense, fades in quickly, drifts, turns greyer and thinner
// as it ages and dissolves at the end of its life.

#version 300 es

// @uniforms

// material time in seconds.
uniform float kTime;

// @varyings

#ifdef DRAW_POINTS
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
  #define vParticleTime fract(kTime * 0.3)
  #define vParticleAngle 0.0
#endif

void FragmentShaderMain() {
    float r = vParticleRandomValue;
    float life = vParticleTime;

    vec2 p = (vTexCoord - vec2(0.5, 0.5)) * 2.0;     // -1 .. 1
    float dist = length(p);
    float angle = atan(p.y, p.x);

    // a lumpy outline that is different for every puff and slowly wobbles
    float lumps = 0.10 * sin(angle * 3.0 + r * 40.0 + kTime * 0.8)
                + 0.07 * sin(angle * 5.0 - r * 17.0 - kTime * 0.5);
    float edge = dist * (1.0 + lumps);

    float body = 1.0 - smoothstep(0.15, 1.0, edge);
    body *= body;

    float fade_in  = smoothstep(0.0, 0.12, life);
    float fade_out = 1.0 - smoothstep(0.45, 1.0, life);
    float alpha = body * fade_in * fade_out * 0.34 * vParticleAlpha;
    if (alpha < 0.01)
        discard;

    vec3 young = vec3(0.96, 0.94, 0.90);
    vec3 old   = vec3(0.62, 0.62, 0.68);
    fs_out.color = vec4(mix(young, old, life), alpha);
}
