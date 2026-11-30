// Copyright (C) 2020-2026 Sami Väisänen
// Copyright (C) 2020-2026 Ensisoft http://www.ensisoft.com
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

#include <memory>
#include <string>

#include "graphics/enum.h"
#include "graphics/drawable.h"
#include "graphics/tileview.h"
#include "graphics/tilepalette.h"

namespace gfx
{
    // TileBatch rasterizes a whole grid of tiles with a single quad.
    // The per tile data is packed into an integer data texture (one texel
    // per tile) and the tile shader looks up the tile data for each fragment
    // from that texture.
    class TileBatch final : public Drawable
    {
    public:
        // How the consumer figures out whether the data texture needs to
        // be uploaded again.
        enum class UploadPolicy {
            // Upload every time. Simple but slow.
            Always,
            Never,
            OnDataFingerprintChange
        };

        TileBatch(std::shared_ptr<const TileBufferView> tile_data_view,
            std::shared_ptr<const TilePalette> tile_palette, std::string gpu_id);

        Type GetType() const override;

        bool ApplyDynamicState(const Environment& env, const DrawCall& draw, const DrawGeometryHandle& geometry,
            Device& device, ProgramState& program, RasterState& raster) const override;

        ShaderSource GetShader(const Environment& env, const Device& device) const override;
        std::string GetShaderId(const Environment& env) const override;
        std::string GetShaderName(const Environment& env) const override;

        DrawGeometryHandle GetGeometry(const Environment& env, Device& device) const override;
        DrawGeometryBuffer Construct(const Environment& env) const override;

        DrawPrimitive GetDrawPrimitive() const override;
        SpatialMode GetSpatialMode() const override;

        void SetUploadPolicy(UploadPolicy policy) noexcept
        { mUploadPolicy = policy; }
        auto GetUploadPolicy() const noexcept
        { return mUploadPolicy; }

    private:
        std::string mGpuId;
        std::shared_ptr<const TileBufferView> mTileData;
        std::shared_ptr<const TilePalette> mTilePalette;
        UploadPolicy mUploadPolicy = UploadPolicy::Always;
    };

} // namespace