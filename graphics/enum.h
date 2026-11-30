// Copyright (C) 2020-2021 Sami Väisänen
// Copyright (C) 2020-2021 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include "config.h"

#include <cstdint>

#include "base/assert.h"
#include "device/enum.h"

namespace gfx
{
    using BufferUsage = dev::BufferUsage;
    using Culling = dev::Culling;

    using DrawType = dev::DrawType;
    using IndexType = dev::IndexType;

    using TextureFormat = dev::TextureFormat;

    enum class CurveType {
        PolylineSpline, CatmullRomSpline
    };

    enum class CurveJointStyle {
        Miter, Bevel, Round
    };

    enum class CurveEndCapStyle {
        Square, Round, Butt
    };

    enum class GradientType : int {
        Bilinear, Radial, Conical
    };

    // Action to take on per particle random value. This can
    // be used when applying the material onto particle
    // system and to add some variation to the rendered output
    // in order to make the result visually more appealing.
    enum class ParticleEffect : int {
        None   =  0,
        Rotate =  1
    };

    enum class ParticleRotation : int {
        None,
        BaseRotation,
        RandomRotation,
        ParticleDirection,
        ParticleDirectionAndBase
    };

    enum class MeshEffectType : uint32_t {
        ShardedMeshExplosion = 1
    };

    enum class MaterialFlags : uint32_t {
        EnableBloom = 0x1,
        EnableLight = 0x2,
        EnableFog   = 0x4,
        // This flag indicates that the material should use the built-in
        // SDF shape rendering. The actual shape rendering parameters
        // are in the SDF uniforms, kSdfShape, kSdfFillMode etc.
        EnableSDF   = 0x8
    };

    enum class DrawableFlags : uint32_t {
        // Control whether the shape should flip UV (texture) coordinates
        // vertically in the vertex shader. The flip takes place around the
        // horizonal axis, i.e. top becomes bottom and bottom becomes top.
        Flip_UV_Vertically = 0x1,
        // Control whether the shape should flip UV (texture) coordinates
        // horizontally in the vertex shader. The flip takes place around
        // the vertical axis, i.e. left becomes right and right becomes left.
        Flip_UV_Horizontally = 0x2,
        // use the 3D data as the output from the perceptually 3D (axonometric)
        // vertex shader instead of the 2D data.
        EnablePerceptual3DOverride = 0x4
    };

    // The format of the per tile data. Each format corresponds to one of
    // the renderable tile types in the tilemap and the memory layout of
    // the tile type is the memory layout of the texel in the data texture.
    // The texel is always read as unsigned integer from the texture. The
    // sign extension for the signed data values is done by the shader.
    // Packed values are little endian,  i.e. the palette index
    // is the lowest 4/8 bits of the texel.
    enum class TileBatchTileFormat : uint32_t {
        // Palette index only.
        // 8bit palette index.                                  (R8UI)
        Render,
        // 4bit palette index + 4bit unsigned/signed data.      (R8UI)
        Render_Data_UInt4,
        Render_Data_SInt4,
        // 8bit palette index + 8bit unsigned/signed data.      (RG8UI)
        Render_Data_UInt8,
        Render_Data_SInt8,
        // 8bit palette index + 24bit unsigned/signed data.     (RGBA8UI)
        Render_Data_UInt24,
        Render_Data_SInt24
    };

    constexpr unsigned GetBytesPerTile(TileBatchTileFormat format) noexcept
    {
        switch (format)
        {
            case TileBatchTileFormat::Render:
            case TileBatchTileFormat::Render_Data_UInt4:
            case TileBatchTileFormat::Render_Data_SInt4:
                return 1;
            case TileBatchTileFormat::Render_Data_UInt8:
            case TileBatchTileFormat::Render_Data_SInt8:
                return 2;
            case TileBatchTileFormat::Render_Data_UInt24:
            case TileBatchTileFormat::Render_Data_SInt24:
                return 4;
        }
        return 0;
    }

    // The maximum palette index that can be stored in the tile data. This is
    // also the value that means "no tile" (a hole). The value depends on how
    // many bits the format has for the palette index. The values must match
    // the maximum palette index of the corresponding tilemap layer type.
    constexpr unsigned GetMaxPaletteIndex(TileBatchTileFormat format) noexcept
    {
        switch (format)
        {
            case TileBatchTileFormat::Render_Data_UInt4:
            case TileBatchTileFormat::Render_Data_SInt4:
                return 0xf;
            case TileBatchTileFormat::Render:
            case TileBatchTileFormat::Render_Data_UInt8:
            case TileBatchTileFormat::Render_Data_SInt8:
            case TileBatchTileFormat::Render_Data_UInt24:
            case TileBatchTileFormat::Render_Data_SInt24:
                return 0xff;
        }
        return 0;
    }

    constexpr TextureFormat GetTextureFormat(TileBatchTileFormat format) noexcept
    {
        switch (format)
        {
            case TileBatchTileFormat::Render:
            case TileBatchTileFormat::Render_Data_UInt4:
            case TileBatchTileFormat::Render_Data_SInt4:
                return TextureFormat::R8UI;
            case TileBatchTileFormat::Render_Data_UInt8:
            case TileBatchTileFormat::Render_Data_SInt8:
                return TextureFormat::RG8UI;
            case TileBatchTileFormat::Render_Data_UInt24:
            case TileBatchTileFormat::Render_Data_SInt24:
                return TextureFormat::RGBA8UI;
        }
        BUG("Missing tile batch tile format to  texture format mapping.");
        return TextureFormat::R8UI;
    }


    enum class BasicLightType : int32_t {
        Ambient,
        Directional,
        Spot,
        Point
    };

    enum class BasicFogMode : uint32_t {
        Linear, Exponential1, Exponential2
    };

    enum class RenderPass {
        ColorPass,
        StencilPass,
        ShadowMapPass
    };

    // Text alignment inside a rect
    enum TextAlign {
        // Vertical text alignment
        AlignTop     = 0x1,
        AlignVCenter = 0x2,
        AlignBottom  = 0x4,
        // Horizontal text alignment
        AlignLeft    = 0x10,
        AlignHCenter = 0x20,
        AlignRight   = 0x40
    };

    enum TextProp {
        None      = 0x0,
        Underline = 0x1,
        Blinking  = 0x2
    };

    // Style of the drawable's geometry determines how the geometry
    // is to be rasterized.
    enum class DrawPrimitive {
        // Rasterize points
        Points,
        // Rasterize lines.
        Lines,
        // Rasterize triangles, including triangles
        // triangle fans and triangle strips.
        Triangles
    };

    // broad category of drawables for describing the semantic
    // meaning of the drawable. Each drawable in this category
    // has specific constraint and specific requirements in order
    // for the drawable and material to work together.
    //
    // Category    Particle Data  Tile Data  Tris Points  Lines
    //----------------------------------------------------------
    // Basic                                  *     *       *
    // Particles        *                           *       *
    // TileBillboard                 *        *     *
    // TileBatch                     *        *
    //
    // In other words if we're for example rendering particles
    // then the material can expect there to be per particle data
    // and the rasterizer draw primitive is either POINTS or LINES.
    //
    // If any material's shader source is written to support
    // multiple different drawable types then care must be taken
    // to ensure that the right set of varyings are exposed  in
    // the vertex-fragment shader interface. In other words if we
    // have a fragment shader that can module it's output with per
    // particle alpha but the shader is used with a non-particle
    // drawable then there's not going to be incoming per particle
    // alpha value which means that if the fragment shader has
    // 'in float vParticleAlpha' it will cause a program link error.
    enum class DrawCategory {
        // Lines, line batches, polygons, simple shapes such as rect
        // round rect, circle, 2D and 3D
        Basic,
        // Particles with per particle data.
        Particles,
        // Tiles with per tile data in the vertex data.
        TileBillboard,
        // Tiles with per tile data in a data texture. The geometry is
        // a single quad that covers all the tiles.
        TileBatch
    };

    enum class UniformType {
        Int, Float, Vec2, Vec3, Vec4, Color, String
    };

    // Determines the drawable's spatial dimensionality
    enum class SpatialMode {
        // The drawable is a proper 3D shape with dimensionality
        // across three axes (X, Y, Z). These are cubes, spheres,
        // and other true 3D models.
        True3D,

        // The drawable is a hybrid 2D/3D shape. It is typically
        // associated with a pre-rendered texture that visually
        // represents a 3D object, while also carrying some 3D
        // spatial data to support features such as dynamic
        // lighting. These are typically isometric or dimetric
        // tiles with perceptual depth.
        Perceptual3D,

        // The drawable is a purely 2D shape with dimensionality
        // only across the X and Y axes. These include rectangles,
        // circles, and other flat primitives.
        Flat2D
    };

    enum class TessellationAlgo {
        // Cut the triangle into half by extending from the apex (v0) to the
        // center of the opposite side thus producing 2 triangles
        ApexCut,

        // Finds the midpoint of each triangle edge and connects the midpoints
        // thus producing 4 new triangles.
        MidpointSubdivision,

        CentroidSplit,

        RandomizedSplit,

        LongestEdgeBisection
    };

    // Texture minifying filter is used whenever the
    // pixel being textured maps to an area greater than
    // one texture element.
    enum class TextureMinFilter {
        // Use the texture element nearest to the
        // center of the pixel (Manhattan distance)
        Nearest,
        // Use the weighted average of the four texture
        // elements that are closest to the pixel.
        Linear,
        // Use mips (precomputed) minified textures.
        // Use the nearest texture element from the nearest
        // mipmap level
        Mipmap,
        // Use mips (precomputed) minified textures.
        // Use the weighted average of the four texture
        // elements that are sampled from the closest mipmap level.
        Bilinear,
        // Use mips (precomputed) minified textures.
        // Use the weighted average of the four texture
        // elements that are sampled from the two nearest mipmap levels.
        Trilinear
    };

    // Texture magnifying filter is used whenever the
    // pixel being textured maps to an area less than
    // one texture element.
    enum class TextureMagFilter {
        // Use the texture element nearest to the center
        // of the pixel. (Manhattan distance).
        Nearest,
        // Use the weighted average of the four texture
        // elements that are closest to the pixel.
        Linear
    };



} // namespace
