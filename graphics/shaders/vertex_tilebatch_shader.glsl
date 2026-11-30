R"CPP_RAW_STRING(//"
// Copyright (c) 2020-2026 Sami Väisänen

#version 300 es

// @attributes
in vec2 aPosition;
in vec2 aTexCoord;

// @uniforms
uniform mat4 kProjectionMatrix;
uniform mat4 kModelViewMatrix;

// @varyings
out vec2 vTexCoord;

void VertexShaderMain() {

    // the geometry is a unit quad in the model space and the model view
    // matrix scales and places it so that it covers the whole tile grid.
    // (see the simple 2D shader for the Y flip)
    vec4 vertex = vec4(aPosition.x, -aPosition.y, 0.0, 1.0);

    vec4 view_position = kModelViewMatrix * vertex;

    vs_out.view_position = view_position;
    vs_out.clip_position = kProjectionMatrix * view_position;

    if (vs_out.need_tbn) {
        // with tile rendering we can simply hardcode the
        // tangent vectors since the rasterized surface is always
        // parallel to the projection plane and in view coordinates
        // the only thing changes is the translation
        const vec3 normal = vec3(0.0, 0.0, 1.0);
        const vec3 tangent = vec3(1.0, 0.0, 0.0);
        const vec3 bitangent = vec3(0.0, 1.0, 0.0);
        vs_out.view_normal    = normal;
        vs_out.view_tangent   = tangent;
        vs_out.view_bitangent = bitangent;
        vs_out.have_tbn = true;
    }

    vTexCoord = aTexCoord;

}


)CPP_RAW_STRING"