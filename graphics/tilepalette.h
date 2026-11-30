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

#include <array>
#include <cstdint>
#include <string>

#include "base/assert.h"
#include "graphics/uniform.h"

namespace gfx
{
    class Device;

    // The tile palette maps the palette index stored in the per tile data
    // to the actual tile index in the tile map texture. The palette is given
    // to the tile shader as a uniform buffer (std140 uniform block) that has
    // an array of 32 uvec4 (512 bytes) which holds the 256 palette entries as
    // 16bit tile indices, two entries packed per uint. Palette entry N is in
    // uint N/2, the even entries in the low 16 bits and the odd entries
    // in the high 16 bits.
    //
    // The palette is filled by the owner of the palette (the tilemap layer)
    // one entry at a time since the tilemap layer palette is not a contiguous
    // container. The palette changes independently of the tile data (and the
    // TileBatch) and has its own GPU id which the TileBatches then share.
    // Entries that are not set have the tile index 0.
    class TilePalette
    {
    public:
        static constexpr unsigned PaletteSize = 256;
        static constexpr unsigned MaxIndex = PaletteSize-1u;

        explicit TilePalette(std::string gpu_id) noexcept
          : mGpuId(std::move(gpu_id))
        {
            ASSERT(!mGpuId.empty());
        }
        void SetName(std::string name)
        {
            mName = std::move(name);
        }

        void SetTileIndex(std::size_t palette_index, std::uint16_t tile_index) noexcept
        {
            ASSERT(palette_index <= MaxIndex);
            if (GetTileIndex(palette_index) == tile_index)
                return;
            const auto word  = palette_index / 2;
            const auto shift = (palette_index % 2) * 16;
            mWords[word] &= ~(std::uint32_t(0xffff) << shift);
            mWords[word] |= (std::uint32_t(tile_index) << shift);
        }
        std::uint16_t GetTileIndex(std::size_t palette_index) const noexcept
        {
            ASSERT(palette_index <= MaxIndex);
            const auto word  = palette_index / 2;
            const auto shift = (palette_index % 2) * 16;
            return static_cast<std::uint16_t>((mWords[word] >> shift) & 0xffff);
        }

        void SetContentHash(size_t content_hash) noexcept
        { mContentHash = content_hash; }

        auto GetContentHash() const noexcept
        { return mContentHash; }

        const std::string& GetGpuId() const noexcept
        { return mGpuId; }

        // Get the device uniform buffer that has the palette contents.
        // The buffer is created on the device when it doesn't exist (for example
        // when it's first used or when it has been garbage collected) and the
        // contents are uploaded only when the palette has changed since
        // the last upload.
        UniformBufferPtr GetBuffer(Device& device, bool editing_mode) const;

    private:
        std::string mGpuId;
        std::array<std::uint32_t, PaletteSize / 2> mWords = {};
        std::size_t mContentHash = 0;
        std::string mName;
    };
} // namespace
