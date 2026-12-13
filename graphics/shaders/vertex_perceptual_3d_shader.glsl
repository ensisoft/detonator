R"CPP_RAW_STRING(//"
// Copyright (c) 2020-2024 Sami Väisänen
// Perceptual 3D shader that is used to render 2D content
// that is perceptually 3D, such as isometric tiles.

#version 300 es

// @attributes
in vec2 aPosition;
in vec2 aTexCoord;
in vec3 aLocalOffset;
in vec3 aWorldNormal;

#ifdef INSTANCED_DRAW
  // the per instance model-to-world mat4 is broken
  // down into 4 vectors.
  in vec4 iaModelVectorX;
  in vec4 iaModelVectorY;
  in vec4 iaModelVectorZ;
  in vec4 iaModelVectorW;
#endif

// @uniforms
uniform mat4 kProjectionMatrix;
uniform mat4 kModelViewMatrix;
uniform mat4 kAxonometricModelViewMatrix;
uniform uint kDrawableFlags;

#ifdef CUSTOM_VERTEX_TRANSFORM
  uniform float kTime;
  uniform float kRandom;
#endif

// @varyings
out vec2 vTexCoord;

// @code
struct VertexData {
  vec4 render_vertex;
  vec3 render_normal;
  vec3 local_offset;
  vec3 world_normal;
  vec2 texcoord;
};

#ifdef CUSTOM_VERTEX_TRANSFORM
// $CUSTOM_VERTEX_TRANSFORM
#endif

// Build a tangent and a bitangent that are valid (unit length, perpendicular
// to the normal and to each other) for the given unit length normal.
// Note that these are *not* related to the texture coordinates in any way so
// they're good enough for lighting but NOT good enough for normal/bump mapping.
void MakeTangentFrame(vec3 normal, out vec3 tangent, out vec3 bitangent) {
    // pick the axis that is the least aligned with the normal to avoid
    // a degenerate cross product.
    vec3 axis = abs(normal.x) < 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
    tangent   = normalize(cross(axis, normal));
    bitangent = cross(normal, tangent);
}

void VertexShaderMain() {

    // see the 2D simple vertex shader about the reasons
    // why the Y axis is flipped.

    VertexData vs;
    vs.render_vertex = vec4(aPosition.x, -aPosition.y, 0.0, 1.0);
    vs.render_normal = vec3(0.0, 0.0, -1.0);
    vs.local_offset = aLocalOffset;
    vs.world_normal = aWorldNormal;
    vs.texcoord = aTexCoord;

    // doesn't make much sense but lets implement this for the
    // sake of consistency.
    if ((kDrawableFlags & DRAWABLE_FLAGS_FLIP_UV_HORIZONTALLY) == DRAWABLE_FLAGS_FLIP_UV_HORIZONTALLY) {
      vs.texcoord.x = 1.0 - vs.texcoord.x;
    }
    if ((kDrawableFlags & DRAWABLE_FLAGS_FLIP_UV_VERTICALLY) == DRAWABLE_FLAGS_FLIP_UV_VERTICALLY) {
      vs.texcoord.y = 1.0 - vs.texcoord.y;
    }

    #ifdef CUSTOM_VERTEX_TRANSFORM
        CustomVertexTransform(vs);
    #endif

    vTexCoord = vs.texcoord;

    // when the override flag is set the vertex shader will output 
    // data that is coming from the 3D part of the perceptual 3D vertex
    // and the 2D part is ignored. This mode is useful for visualizing 
    // the actual perceptual 3D part in the editor.
    // In the normal (non design) rendering we'd normally render the 
    // perceptual vertex as a 2D billboard and use the 3D data only 
    // for the light computation.
    if ((kDrawableFlags & DRAWABLE_FLAGS_ENABLE_PERCEPTUAL_3D_OVERRIDE) == DRAWABLE_FLAGS_ENABLE_PERCEPTUAL_3D_OVERRIDE) {
      mat3 normal_matrix = mat3(transpose(inverse(kModelViewMatrix)));
      vec4 view_position = kModelViewMatrix * vec4(aLocalOffset, 1.0);
      vec3 view_normal   = normal_matrix * aWorldNormal;

      vs_out.view_normal   = normalize(view_normal);
      vs_out.view_position = view_position;
      vs_out.clip_position = kProjectionMatrix * view_position;
    } else {
      mat3 normal_matrix = mat3(transpose(inverse(kAxonometricModelViewMatrix)));
      vec4 view_position = kAxonometricModelViewMatrix * vec4(aLocalOffset, 1.0);
      vec3 view_normal   = normal_matrix * aWorldNormal;

      vs_out.clip_position = kProjectionMatrix * kModelViewMatrix * vs.render_vertex;
      vs_out.view_position = view_position;
      vs_out.view_normal   = normalize(view_normal);
    }

    // The Perceptual3DVertex doesn't have the aTangent and aBitangent vertex
    // attributes since they're only needed when a material uses normal/bump
    // mapping. So for now we generate *valid* vectors from the normal; they're
    // perpendicular to the normal and to each other but they don't follow the
    // texture coordinates (u,v) so they must not be used for normal mapping.
    //
    // To get the correct values:
    //   1. add the aTangent and aBitangent (Vec3) attributes to Perceptual3DVertex
    //      (and the vertex layout) like Vertex3D has them.
    //   2. fill them in on the CPU side with the ComputeTangents function (see
    //      graphics/geometry_algo.h) using the 3D positions (aLocalOffset) and the
    //      texture coordinates (aTexCoord) of the triangles.
    //   3. here transform them like the normal is transformed above, i.e.
    //      view_tangent = normalize(normal_matrix * aTangent) and same for
    //      the bitangent, and drop MakeTangentFrame.
    MakeTangentFrame(vs_out.view_normal, vs_out.view_tangent, vs_out.view_bitangent);
    vs_out.have_tbn = true;
}

)CPP_RAW_STRING"
