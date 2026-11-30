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
#include "base/utility.h"
#include "graphics/tilebatch.h"
#include "graphics/device.h"
#include "graphics/vertex.h"
#include "graphics/shader_source.h"
#include "graphics/shader_code.h"

namespace gfx
{

TileBatch::TileBatch(std::shared_ptr<const TileBufferView> tile_data_view,
    std::shared_ptr<const TilePalette> tile_palette, std::string gpu_id)
    : mGpuId(std::move(gpu_id))
    , mTileData(std::move(tile_data_view))
    , mTilePalette(std::move(tile_palette))
{
    ASSERT(mTileData && mTileData->GetTileDataPtr());
    ASSERT(mTilePalette);
}

Drawable::Type TileBatch::GetType() const
{
    return Drawable::Type::TileBatch;
}

bool TileBatch::ApplyDynamicState(const Environment& env, const DrawCall& draw, const DrawGeometryHandle& geometry,
    Device& device, ProgramState& program, RasterState& raster) const
{
    const auto* texture = geometry.GetTexture();
    ASSERT(texture);

    const auto texture_count = program.GetSamplerCount();

    program.SetUniform("kProjectionMatrix", *env.proj_matrix);
    program.SetUniform("kModelViewMatrix", (*env.view_matrix) * (*env.model_matrix));
    program.SetUniform("kTileDataFormat", static_cast<unsigned>(mTileData->GetTileFormat()));
    program.SetTexture("kTileDataTexture", texture_count, *texture);
    program.SetUniformBuffer("TilePalette", mTilePalette->GetBuffer(device, env.editing_mode));
    program.SetTextureCount(texture_count + 1);
    return true;
}

ShaderSource TileBatch::GetShader(const Environment& env, const Device& device) const
{
    ShaderSource source;
    source.SetType(ShaderSource::Type::Vertex);
    source.SetVersion(ShaderSource::Version::GLSL_300);
    source.LoadRawSource(glsl::vertex_2d_tilebatch);
    source.AddShaderSourceUri("shaders/vertex_tilebatch_shader.glsl");
    return source;
}
std::string TileBatch::GetShaderId(const Environment& env) const
{
    return "tile-batch-shader";
}
std::string TileBatch::GetShaderName(const Environment& env) const
{
    return "2D TileBatch Shader";
}

DrawGeometryHandle TileBatch::GetGeometry(const Environment& env, Device& device) const
{
    ASSERT(mTileData);

    // the geometry is always the same unit quad. it never changes so
    // it can be created once and shared by all the tile batches.
    constexpr auto* geometry_id = "tile-batch-quad";

    auto geometry = device.FindGeometry(geometry_id);
    if (!geometry)
    {
        // a unit quad in the model space (x grows right, y grows down
        // as in all the other 2D shapes) with the texture coordinates
        // going over the whole quad. the tile data is in the data texture.
        const Vertex2D vertices[6] = {
            { {0.0f,  0.0f}, {0.0f, 0.0f} },
            { {0.0f, -1.0f}, {0.0f, 1.0f} },
            { {1.0f, -1.0f}, {1.0f, 1.0f} },

            { {0.0f,  0.0f}, {0.0f, 0.0f} },
            { {1.0f, -1.0f}, {1.0f, 1.0f} },
            { {1.0f,  0.0f}, {1.0f, 0.0f} }
        };
        GeometryBuffer geometry_buffer;
        geometry_buffer.SetVertexBuffer(vertices, 6);
        geometry_buffer.SetVertexLayout(GetVertexLayout<Vertex2D>());
        geometry_buffer.AddDrawCmd(GeometryBuffer::DrawType::Triangles);

        Geometry::CreateArgs args;
        args.buffer       = geometry_buffer;
        args.usage        = BufferUsage::Static;
        args.content_name = "TileBatch Quad";
        args.content_hash = 0;
        geometry = device.CreateGeometry(geometry_id, std::move(args));
    }

    const auto tile_format = mTileData->GetTileFormat();
    const auto tile_view_size = mTileData->GetViewSize();

    // we're choosing the texture format such that each pixel
    // can hold a tile based on the tile formats.
    // then we can directly upload the tile data to the texture
    // and use it for rendering, making sure that we unpack
    // the original tile data from the tile data texture.
    // this scheme also means that the texture size will be the
    // same size as the tile view size.
    const auto texture_format = GetTextureFormat(tile_format);
    const auto texture_id = base::FormatString("tile-batch-data-%1", mGpuId);

    auto* texture = device.FindTexture(texture_id);
    if (!texture)
    {
        Texture::CreateArgs texture_args;
        texture_args.buffer         = TextureBuffer(mTileData, texture_format, tile_view_size.cols, tile_view_size.rows);
        texture_args.min_filter     = Texture::MinFilter::Nearest;
        texture_args.mag_filter     = Texture::MagFilter::Nearest;
        texture_args.x_wrap         = Texture::Wrapping::Clamp;
        texture_args.y_wrap         = Texture::Wrapping::Clamp;
        texture_args.texture_hash   = mTileData->GetDataFingerprint();
        texture_args.texture_name   = "TileBatch Data";
        texture_args.generate_mips  = false;
        texture_args.flags.set(Texture::Flags::Transient, true);
        texture = device.MakeTexture(texture_id, std::move(texture_args));
    }
    else
    {
        if (mUploadPolicy == UploadPolicy::Always)
        {
            texture->Upload(mTileData->GetBufferPtr(), tile_view_size.cols, tile_view_size.rows, texture_format);
        }
        else if (mUploadPolicy == UploadPolicy::OnDataFingerprintChange ||
                 (mUploadPolicy == UploadPolicy::Never && env.editing_mode))
        {
            const auto data_hash = mTileData->GetDataFingerprint();
            if (texture->GetContentHash() != data_hash)
            {
                texture->Upload(mTileData->GetBufferPtr(), tile_view_size.cols, tile_view_size.rows, texture_format);
                texture->SetContentHash(data_hash);
            }
        }
    }
    return DrawGeometryHandle(std::move(geometry), texture);
}

DrawGeometryBuffer TileBatch::Construct(const Environment& env) const
{
    // this is not supported.
    return DrawGeometryBuffer::Null;
}

Drawable::DrawPrimitive TileBatch::GetDrawPrimitive() const
{
    return DrawPrimitive::Triangles;
}
SpatialMode TileBatch::GetSpatialMode() const
{
    return SpatialMode::Flat2D;
}

// static


} // namespace
