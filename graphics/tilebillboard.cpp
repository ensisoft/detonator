// Copyright (C) 2020-2024 Sami Väisänen
// Copyright (C) 2020-2024 Ensisoft http://www.ensisoft.com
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

#include "config.h"

#include "base/hash.h"
#include "base/format.h"
#include "graphics/device.h"
#include "graphics/tilebillboard.h"
#include "graphics/program.h"
#include "graphics/shader_code.h"
#include "graphics/shader_source.h"
#include "graphics/geometry.h"

namespace gfx
{

bool TileBillboard::ApplyDynamicState(const Environment& env, const DrawCall& draw, const DrawGeometryHandle& geometry,
    Device&, ProgramState& program, RasterState& raster) const
{
    const auto pixel_scale = std::min(env.pixel_ratio.x, env.pixel_ratio.y);

    const auto shape = ResolveTileShape();

    // Choose a point on the tile for projecting the tile onto the
    // rendering surface.

    // if the tile shape is square we're rendering point sprites which
    // are always centered around the vertex when rasterized by OpenGL.
    // This means that the projection plays a role when choosing the vertex
    // around which to rasterize the point when using point sprites.
    //
    //  a) square + dimetric
    //    In this case the tile's top left corner maps directly to the
    //    center of the square tile when rendered.
    //
    //  b) square + axis aligned.
    //    In this case the center of the tile yields the center of the
    //    square when projected.
    //
    glm::vec3 tile_point_offset = {0.0f, 0.0f, 0.0f};
    if (mProjection == Projection::AxisAligned && shape == TileGeometry::Point)
        tile_point_offset = mTileWorldSize * glm::vec3{0.5f, 0.5f, 0.0f};
    else if ((mProjection == Projection::Dimetric || mProjection == Projection::Isometric) && shape == TileGeometry::Quad)
        tile_point_offset = mTileWorldSize * glm::vec3{1.0f, 1.0f, 0.0f};  // bottom right corner is the basis for the billboard
    else if (mProjection == Projection::AxisAligned && shape == TileGeometry::Quad)
        tile_point_offset = mTileWorldSize * glm::vec3{0.5f, 1.0f, 0.0f}; // middle of the bottom edge

    glm::vec2 tile_render_size = mTileRenderSize;
    if (shape == TileGeometry::Point)
        tile_render_size *= pixel_scale;

    program.SetUniform("kTileWorldSize", mTileWorldSize);
    // This is the offset in units to add to the top left tile corner (row, col)
    // for projecting the tile into the render surface coordinates.
    program.SetUniform("kTilePointOffset", tile_point_offset);
    program.SetUniform("kTileRenderSize", tile_render_size);
    program.SetUniform("kTileViewTransform", *env.view_matrix);
    program.SetUniform("kProjectionMatrix", *env.proj_matrix);
    program.SetUniform("kTileCoordinateSpaceTransform", *env.model_matrix);
    return true;
}

ShaderSource TileBillboard::GetShader(const Environment& env, const Device& device) const
{
    // the shader uses dummy varyings vParticleAlpha, vParticleRandomValue
    // and vTexCoord. Even though we're now rendering GL_POINTS this isn't
    // a particle vertex shader. However, if a material shader refers to those
    // varyings we might get GLSL program build errors on some platforms.

    const auto shape = ResolveTileShape();

    ShaderSource source;
    source.SetType(ShaderSource::Type::Vertex);
    source.SetVersion(ShaderSource::Version::GLSL_300);
    source.AddDebugInfo("Tile shape", base::ToString(shape));
    if (shape == TileGeometry::Point)
    {
        source.LoadRawSource(glsl::vertex_2d_point_tile);
        source.AddShaderSourceUri("shaders/vertex_tilebillboard_point_shader.glsl");
    }
    else if (shape == TileGeometry::Quad)
    {
        source.LoadRawSource(glsl::vertex_2d_quad_tile);
        source.AddShaderSourceUri("shaders/vertex_tilebillboard_quad_shader.glsl");
    }
    else BUG("Missing tile batch shader source.");

    return source;
}

std::string TileBillboard::GetShaderId(const Environment& env) const
{
    std::size_t hash = 0;

    const auto shape = ResolveTileShape();
    if (shape == TileGeometry::Point)
        hash = base::hash_combine(hash, "point-tile-shader");
    else if (shape == TileGeometry::Quad)
        hash = base::hash_combine(hash, "quad-tile-shader");
    else BUG("Missing tile batch shader id.");

    return std::to_string(hash);
}

std::string TileBillboard::GetShaderName(const Environment& env) const
{
    const auto shape = ResolveTileShape();

    if (shape == TileGeometry::Point)
        return "2D Point Tile Shader";
    else if (shape == TileGeometry::Quad)
        return "2D Quad Tile Shader";

    BUG("Missing tile batch shader name.");
}

DrawGeometryHandle TileBillboard::GetGeometry(const Environment& env, Device& device) const
{
    auto buffer = Construct(env);

    Geometry::CreateArgs args;
    args.buffer = buffer.TransferGeometryBuffer();
    args.usage  = BufferUsage::Stream;
    args.content_name = "TileBatch";
    args.content_hash = 0;
    return device.CreateGeometry("tile-buffer", std::move(args));
}

DrawGeometryBuffer TileBillboard::Construct(const Environment& env) const
{
    const auto shape = ResolveTileShape();
    if (shape == TileGeometry::Point)
    {
        using TileVertex = Tile;
        using DataType = VertexLayout::Attribute::DataType;
        static const VertexLayout layout(sizeof(TileVertex), {
            {"aTilePosition", 0, 4, 0, offsetof(TileVertex, pos),  DataType::Float},
            {"aTileData",     0, 2, 0, offsetof(TileVertex, data), DataType::Float}
        });
        GeometryBuffer buffer;
        buffer.SetVertexBuffer(mTiles);
        buffer.SetVertexLayout(layout);
        buffer.AddDrawCmd(Geometry::DrawType::Points);
        return std::move(buffer);
    }
    else if (shape == TileGeometry::Quad)
    {
        struct TileVertex {
            Vec3 position;
            Vec2 data;
            Vec2 corner;
        };
        using DataType = VertexLayout::Attribute::DataType;
        static const VertexLayout layout(sizeof(TileVertex), {
            {"aTilePosition", 0, 3, 0, offsetof(TileVertex, position), DataType::Float},
            {"aTileData",     0, 2, 0, offsetof(TileVertex, data),     DataType::Float},
            {"aTileCorner",   0, 2, 0, offsetof(TileVertex, corner),   DataType::Float},
        });
        std::vector<TileVertex> vertices;
        vertices.reserve(6 * mTiles.size());
        for (const auto& tile : mTiles)
        {
            const TileVertex top_left  = {tile.pos, tile.data, {-0.5f, -1.0f}};
            const TileVertex top_right = {tile.pos, tile.data, { 0.5f, -1.0f}};
            const TileVertex bot_left  = {tile.pos, tile.data, {-0.5f,  0.0f}};
            const TileVertex bot_right = {tile.pos, tile.data, { 0.5f,  0.0f}};
            vertices.push_back(top_left);
            vertices.push_back(bot_left);
            vertices.push_back(bot_right);

            vertices.push_back(top_left);
            vertices.push_back(bot_right);
            vertices.push_back(top_right);
        }
        GeometryBuffer buffer;
        buffer.SetVertexBuffer(vertices);
        buffer.SetVertexLayout(layout);
        buffer.AddDrawCmd(Geometry::DrawType::Triangles);
        return std::move(buffer);
    }
    else BUG("Unknown tile shape!");

    return DrawGeometryBuffer::Null;
}

Drawable::DrawPrimitive TileBillboard::GetDrawPrimitive() const
{
    const auto shape = ResolveTileShape();
    if (shape == TileGeometry::Point)
        return DrawPrimitive::Points;
    else if (shape == TileGeometry::Quad)
        return DrawPrimitive::Triangles;

    BUG("Unknown tile batch tile shape");
}

Drawable::Type TileBillboard::GetType() const
{
    return Type::TileBillboard;
}

SpatialMode TileBillboard::GetSpatialMode() const
{
    return SpatialMode::Flat2D;
}

} // namespace