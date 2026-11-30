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

#include <vector>
#include <cstring>

#include "base/assert.h"
#include "base/hash.h"
#include "graphics/tileview.h"

namespace gfx
{
    class TileBuffer final : public TileBufferView
    {
    public:
        // BufferView
        size_t GetByteCount() const noexcept override
        {
            return mTileBuffer.size();
        }
        const void* GetBufferPtr() const noexcept override
        {
            return mTileBuffer.empty() ? nullptr : &mTileBuffer[0];
        }

        // Get the tile data dimensions in tiles.
        ViewSize GetViewSize() const noexcept override
        {
            return { mWidth, mHeight };
        }
        TileFormat GetTileFormat() const noexcept override
        {
            return mTileFormat;
        }
        const void* GetTileDataPtr() const noexcept override
        {
            return mTileBuffer.empty() ? nullptr : &mTileBuffer[0];
        }

        size_t GetDataFingerprint() const noexcept override
        {
            size_t hash = 0;
            hash = base::hash_combine(hash, mTileBuffer);
            hash = base::hash_combine(hash, mHeight);
            hash = base::hash_combine(hash, mWidth);
            return hash;
        }

        void SetTileData(TileFormat format, unsigned width, unsigned height, std::vector<uint8_t>&& data)
        {
            ASSERT(data.size() == static_cast<size_t>(width) * height * GetBytesPerTile(format));
            mTileFormat = format;
            mWidth      = width;
            mHeight     = height;
            mTileBuffer = std::move(data);
        }

        void SetTileData(TileFormat format, unsigned width, unsigned height, const void* data)
        {
            const auto bytes = static_cast<size_t>(width) * height * GetBytesPerTile(format);
            std::vector<uint8_t> buffer(bytes);
            if (bytes)
                std::memcpy(buffer.data(), data, bytes);
            SetTileData(format, width, height, std::move(buffer));
        }

        void ClearTileData() noexcept
        {
            mTileBuffer.clear();
            mWidth  = 0;
            mHeight = 0;
        }

    private:
        unsigned mHeight = 0;
        unsigned mWidth = 0;
        TileFormat mTileFormat = TileFormat::Render;
        std::vector<uint8_t> mTileBuffer;
    };
} // namespace