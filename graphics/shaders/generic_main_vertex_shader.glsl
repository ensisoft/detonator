R"CPP_RAW_STRING(//"
// Copyright (c) 2020-2024 Sami Väisänen
// generic vertex shader main function that works
// with the actual per drawable vertex shaders.

#version 300 es

struct VS_OUT {
    // vertex position in clip space (after projection transformation)
    vec4 clip_position;
    // vertx position in eye coordinates (after camera/view transformation)
    vec4 view_position;
    // view space surface normal vector
    vec3 view_normal;
    // view space surface tangent vector
    vec3 view_tangent;
    // view space surface bi-tangent vector
    vec3 view_bitangent;
    // point size for GL_POINTS rasterization.
    float point_size;

    bool need_tbn;
    bool have_tbn;
} vs_out;

// @uniforms
uniform vec3 kCameraScale;

// @varyings

#if defined(ENABLE_BASIC_LIGHT) || defined(ENABLE_BASIC_FOG)
  out vec3 vertexViewPosition;
#endif

#if defined(ENABLE_BASIC_LIGHT)
  out vec3 vertexViewNormal;
  // tangent, bitangent, normal matrix for normal mapping
  out mat3 TBN;
#endif

void main() {
    vs_out.have_tbn = false;
    vs_out.need_tbn = false;

#if defined(VERTEX_SHADER_MAIN_RENDER_PASS)
    #if defined(ENABLE_BASIC_LIGHT)
        vs_out.need_tbn = true;
    #endif

    VertexShaderMain();

    #if defined(ENABLE_BASIC_LIGHT) || defined(ENABLE_BASIC_FOG)
        vertexViewPosition = vs_out.view_position.xyz;

        // undo camera scaling for the vertex view position (used for lights).
        //
        // the issue is that if we let scaling to take the place the objects
        // sizes will vary and during light computation the area covered
        // will vary which will result in changes in how much of the surface
        // is being lit by any given light. This will effectively break our
        // zoom in/out where the idea is just to zoom into the scene without
        // actually changing how everything is lit.
        //
        // So the fix is to undo the zoom factor done by the model view matrix.
        // Remember that this depends on the order the model view matrix is built.
        // our camera matrix is built (CreateViewMatrix) M = S * T * R.
        // adding S^-1 gives M = S^-1 * S * T * R = T * R
        vertexViewPosition /= kCameraScale;
    #endif

    #if defined(ENABLE_BASIC_LIGHT)
        if (vs_out.have_tbn) {

            // undo the camera scaling S (see above) for the surface frame.
            //
            // The normal has been transformed with the inverse transpose of the
            // model-view matrix: (S*A)^-T = S^-1 * A^-T, i.e. the normal has been
            // *divided* by the scale. So it needs to be *multiplied* by the scale.
            //
            // The tangent and the bitangent lie on the surface and have been
            // transformed with the model-view matrix itself: S*A, i.e. they have
            // been *multiplied* by the scale. So they need to be *divided* by it.
            //
            // The simple tile/billboard/particle shaders output axis aligned
            // vectors that are not affected by the camera scale and are not
            // changed by this since the vectors get normalized.
            vs_out.view_normal    = normalize(vs_out.view_normal    * kCameraScale);
            vs_out.view_bitangent = normalize(vs_out.view_bitangent / kCameraScale);
            vs_out.view_tangent   = normalize(vs_out.view_tangent   / kCameraScale);

            vertexViewNormal = vs_out.view_normal;

            TBN = mat3(vs_out.view_tangent,
                       vs_out.view_bitangent,
                       vs_out.view_normal);
        }
    #endif
#elif defined(VERTEX_SHADER_STENCIL_MASK_RENDER_PASS)
    // we support stencil masking based on texture alpha masks
    // by doing fragment discard. so in order to support that
    // properly we cannot just do a simple vertex shader but
    // must transform texture coordinates, sample texture etc.
    VertexShaderMain();
#elif defined(VERTEX_SHADER_SHADOW_MAP_RENDER_PASS)
    VertexShaderShadowPass();
#endif

    gl_PointSize = vs_out.point_size;
    gl_Position  = vs_out.clip_position;
}

)CPP_RAW_STRING"
