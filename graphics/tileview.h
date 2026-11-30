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

#include <cstddef>

#include "graphics/enum.h"
#include "graphics/buffer_view.h"

namespace gfx
{
    // A view to the tile data of a tile map layer (or some part of it).
    // The view area (ViewSize) and the tile format are fixed for the lifetime
    // of the view. Only the tile data contents are allowed to change. Whatever
    // sets up the view (the renderer) must create a new view if the size or
    // format needs to change since the data texture is not re-created
    // based on the upload policy.
    class TileBufferView : public BufferView
    {
    public:
        struct ViewSize {
            // width and height of the tile view in tile columns and rows
            unsigned cols = 0;
            unsigned rows = 0;
        };

        using TileFormat = TileBatchTileFormat;

        virtual ViewSize GetViewSize() const noexcept = 0;
        virtual TileFormat GetTileFormat() const noexcept = 0;
        virtual const void* GetTileDataPtr() const noexcept = 0;
        virtual size_t GetDataFingerprint() const noexcept = 0;
    private:
    };
} // namespace