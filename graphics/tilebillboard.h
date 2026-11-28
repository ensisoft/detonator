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

#pragma once

#include "config.h"

#include "warnpush.h"
#  include <glm/vec2.hpp>
#  include <glm/vec3.hpp>
#include "warnpop.h"

#include <vector>
#include <string>

#include "graphics/drawable.h"
#include "graphics/vertex.h"

namespace gfx
{
   class TileBillboard : public Drawable
    {
    public:
        enum class TileGeometry {
            Automatic, Point, Quad
        };
        enum class Projection {
            Isometric, Dimetric, AxisAligned
        };

        struct Tile {
            Vec3 pos;
            // x = material palette index (for using tile material)
            // y = arbitrary data from the tile map
            Vec2 data;
        };
        TileBillboard() = default;
        explicit TileBillboard(const std::vector<Tile>& tiles)
          : mTiles(tiles)
        {}
        explicit TileBillboard(std::vector<Tile>&& tiles) noexcept
          : mTiles(std::move(tiles))
        {}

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

        void AddTile(const Tile& tile)
        { mTiles.push_back(tile); }
        void ClearTiles() noexcept
        { mTiles.clear(); }
        size_t GetNumTiles() const noexcept
        { return mTiles.size(); }
        const Tile& GetTile(size_t index) const noexcept
        { return mTiles[index]; }
        Tile& GetTile(size_t index) noexcept
        { return mTiles[index]; }
        glm::vec3 GetTileWorldSize() const noexcept
        { return mTileWorldSize; }
        glm::vec2 GetTileRenderSize() const noexcept
        { return mTileRenderSize; }
        auto GetTileGeometry() const noexcept
        { return mGeometry; }

        // Set the tile width in tile world units.
        void SetTileWorldWidth(float width) noexcept
        { mTileWorldSize.x = width; }
        void SetTileWorldHeight(float height) noexcept
        { mTileWorldSize.y = height; }
        void SetTileWorldDepth(float depth) noexcept
        { mTileWorldSize.z = depth; }
        void SetTileWorldSize(const glm::vec3& size) noexcept
        { mTileWorldSize = size; }
        void SetTileRenderWidth(float width) noexcept
        { mTileRenderSize.x = width; }
        void SetTileRenderHeight(float height) noexcept
        { mTileRenderSize.y = height; }
        void SetTileRenderSize(const glm::vec2& size) noexcept
        { mTileRenderSize = size; }
        void SetProjection(Projection projection) noexcept
        { mProjection = projection; }
        void SetTileShape(TileGeometry shape) noexcept
        { mGeometry = shape; }

        TileGeometry ResolveTileShape() const noexcept
        {
            if (mGeometry == TileGeometry::Automatic) {
                if (math::equals(mTileRenderSize.x, mTileRenderSize.y))
                    return TileGeometry::Point;
                else return TileGeometry::Quad;
            }
            return mGeometry;
        }

    private:
        Projection mProjection = Projection::AxisAligned;
        TileGeometry mGeometry = TileGeometry::Automatic;
        std::vector<Tile> mTiles;
        glm::vec3 mTileWorldSize = {0.0f, 0.0f, 0.0f};
        glm::vec2 mTileRenderSize = {0.0f, 0.0f};
    };
} // namespace