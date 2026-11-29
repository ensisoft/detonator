// Copyright (C) 2020-2025 Sami Väisänen
// Copyright (C) 2020-2025 Ensisoft http://www.ensisoft.com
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

#include <limits>
#include <string>
#include <variant>
#include <unordered_map>
#include <cstdint>

#include "base/bitflag.h"
#include "data/fwd.h"
#include "game/types.h"
#include "game/enum.h"
#include "game/tilemap_types.h"

namespace game
{
    class TilemapData;
    class Loader;

    // Description of a tilemap layer.
    // Each layer defines the logical function of the layer
    // i.e. render or data and the data type (if any).
    class TilemapLayerClass
    {
    public:
        using TileOcclusion = game::TileOcclusion;
        using Type = detail::TilemapLayerType;
        using PaletteType = game::TilemapPaletteType;

        static constexpr size_t InvalidPaletteIndex = 0xff;

        enum class PaletteFlags : int8_t {
        };

        enum class Flags {
            VisibleInEditor,
            Visible,
            ReadOnly,
            Enabled
        };

        enum class Storage {
            Sparse,
            Dense
        };
        enum class Cache {
            Automatic,
            Cache8,
            Cache16,
            Cache32,
            Cache64,
            Cache128,
            Cache256,
            Cache512,
            Cache1024
        };
        enum class Resolution {
            Original,
            DownScale8,
            DownScale4,
            DownScale2,
            UpScale2,
            UpScale4,
            UpScale8
        };
        using TileDefaultValue = std::variant<
                detail::Data_Tile_SInt8,
                detail::Data_Tile_UInt8,
                detail::Data_Tile_SInt16,
                detail::Data_Tile_UInt16,
                detail::Render_Tile,
                detail::Render_Data_Tile_SInt4,
                detail::Render_Data_Tile_UInt4,
                detail::Render_Data_Tile_SInt8,
                detail::Render_Data_Tile_UInt8,
                detail::Render_Data_Tile_UInt24,
                detail::Render_Data_Tile_SInt24>;

        TilemapLayerClass();

        std::string GetId() const
        { return mId; }
        std::string GetName() const
        { return mName; }
        std::string GetDataUri() const
        { return mDataUri; }
        std::string GetDataId() const
        { return mDataId; }
        std::string GetTilemapMaterialId() const
        { return mTilemapMaterialId; }
        base::bitflag<Flags> GetFlags() const noexcept
        { return mFlags; }
        bool IsReadOnly() const noexcept
        { return mFlags.test(Flags::ReadOnly); }
        bool IsVisible() const noexcept
        { return mFlags.test(Flags::Visible); }
        bool IsEnabled() const noexcept
        { return mFlags.test(Flags::Enabled); }
        bool TestFlag(Flags flag) const noexcept
        { return mFlags.test(flag); }
        Cache GetCache() const noexcept
        { return mCache; }
        Resolution GetResolution() const noexcept
        { return mResolution; }
        Storage GetStorage() const noexcept
        { return mStorage; }
        int GetDepth() const noexcept
        { return mDepth; }
        unsigned GetLayer() const noexcept
        { return mLayer; }
        void SetId(std::string id) noexcept
        { mId = std::move(id); }
        void SetName(std::string name) noexcept
        { mName = std::move(name); }
        void SetDataUri(std::string uri) noexcept
        { mDataUri = std::move(uri); }
        void SetDataId(std::string id) noexcept
        { mDataId = std::move(id); }
        void SetTilemapMaterialId(std::string id) noexcept
        { mTilemapMaterialId = std::move(id); }
        void ResetDataId() noexcept
        { mDataId.clear(); }
        void ResetDataUri() noexcept
        { mDataUri.clear(); }
        void SetStorage(Storage storage) noexcept
        { mStorage = storage; }
        void SetCache(Cache cache) noexcept
        { mCache = cache; }
        void SetResolution(Resolution res) noexcept
        { mResolution = res; }
        void SetFlag(Flags flag, bool on_off) noexcept
        { mFlags.set(flag, on_off); }
        void SetVisible(bool on_off) noexcept
        { mFlags.set(Flags::Visible, on_off); }
        void SetEnabled(bool on_off) noexcept
        { mFlags.set(Flags::Enabled, on_off); }
        void SetReadOnly(bool on_off) noexcept
        { mFlags.set(Flags::ReadOnly, on_off); }
        void SetFlags(base::bitflag<Flags> flags) noexcept
        { mFlags = flags; }
        void SetDepth(int depth) noexcept
        { mDepth = depth; }
        void SetLayer(unsigned layer) noexcept
        { mLayer = layer; }

        void SetPaletteMaterialId(std::string material, std::size_t palette_index) noexcept;
        void SetPaletteDrawableId(std::string drawable, std::size_t palette_index) noexcept;
        void SetPaletteMaterialTileIndex(std::uint16_t tile_index, std::size_t palette_index);

        void ClearPalette() noexcept
        { mPalette.clear(); }
        bool DeletePaletteIndex(std::size_t index) noexcept
        { return mPalette.erase(index) != 0; }
        auto GetCurrentPaletteSize() const noexcept
        { return mPalette.size(); }

        void SetPaletteType(PaletteType palette_type) noexcept
        { mPaletteType = palette_type; }

        void SetPaletteFlag(PaletteFlags flag, bool on_off, std::size_t palette_index);
        void SetPaletteOcclusion(TileOcclusion occlusion, std::size_t palette_index);

        bool TestPaletteFlag(PaletteFlags flag, size_t palette_index) const;

        bool HasPaletteIndex(size_t palette_index) const;

        void SetType(Type type) noexcept;

        Type GetType() const noexcept;

        std::size_t GetHash() const noexcept;
        std::string GetPaletteMaterialId(std::size_t index) const;
        std::string GetPaletteDrawableId(std::size_t index) const;
        std::uint16_t GetPaletteMaterialTileIndex(std::size_t index) const;
        std::uint8_t GetPaletteFlags(std::size_t index) const;
        std::size_t FindDrawableIndexInPalette(const std::string& drawableId) const;
        std::size_t FindMaterialIndexInPalette(const std::string& materialId) const;
        std::size_t FindMaterialIndexInPalette(const std::string& materialId, std::uint16_t tile_index) const;
        std::size_t FindNextAvailablePaletteIndex() const;
        // see which palette entry (index) has the matching tilemap tile index
        // returns InvalidPaletteIndex if there's no such palette entry.
        std::size_t FindTileIndexInPalette(std::uint16_t tile_index) const;
        std::size_t GetCacheSize() const noexcept
        { return GetCacheSize(mCache); }

        PaletteType GetPaletteType() const noexcept
        { return mPaletteType; }

        TileOcclusion GetPaletteOcclusion(size_t palette_index) const;

        template<typename T>
        const T& GetDefaultTileValue() const
        {
            ASSERT(std::holds_alternative<T>(mDefaultTile));
            return std::get<T>(mDefaultTile);
        }
        template<typename T>
        T& GetDefaultTileValue()
        {
            ASSERT(std::holds_alternative<T>(mDefaultTile));
            return std::get<T>(mDefaultTile);
        }

        template<typename T>
        void SetDefaultTileValue(const T& val)
        {
            ASSERT(std::holds_alternative<T>(mDefaultTile));
            mDefaultTile = val;
        }
        const void* GetDefaultTileValue() const;

        void SetDefaultTilePaletteMaterialIndex(uint8_t index);
        void SetDefaultTileDataValue(int32_t value);
        uint8_t GetDefaultTilePaletteMaterialIndex() const;
        int32_t GetDefaultTileDataValue() const;

        bool HasRenderComponent() const
        { return HasRenderComponent(GetType()); }
        bool HasDataComponent() const
        { return HasDataComponent(GetType()); }
        unsigned MapDimension(unsigned map_width) const
        { return MapDimension(GetResolution(), map_width); }
        size_t GetTileDataSize() const
        { return GetTileDataSize(GetType()); }
        float GetTileSizeScaler() const
        { return GetTileSizeScaler(GetResolution()); }
        unsigned GetMaxPaletteIndex() const
        { return GetMaxPaletteIndex(GetType()); }

        void Initialize(unsigned map_width, unsigned map_height, TilemapData& data) const ;

        void ResizeCopy(const USize& src_map_size,
                        const USize& dst_map_size,
                        const TilemapData& src,
                        TilemapData& dst) const;

        void IntoJson(data::Writer& data) const;
        bool FromJson(const data::Reader& data);

        static bool HasRenderComponent(Type type);
        static bool HasDataComponent(Type type);
        static unsigned GetMaxPaletteIndex(Type type);
        // compute the layer size in bytes.
        static size_t ComputeLayerSize(Type type, unsigned map_width, unsigned map_height);
        // Get the size of the layer's data unit.
        static size_t GetTileDataSize(Type type);
        static size_t GetCacheSize(Cache cache) noexcept;
        static unsigned MapDimension(Resolution res, unsigned dim);
        static float GetTileSizeScaler(Resolution res);

        static void GetSparseBlockSize(unsigned tile_data_size,
                                       unsigned layer_width_tiles,
                                       unsigned layer_height_tiles,
                                       unsigned* block_width_tiles,
                                       unsigned* block_height_tiles);

        std::string GetEffectiveMaterialId(size_t palette_index) const
        {
            const auto type = GetPaletteType();
            if (type == PaletteType::Tilemap)
                return GetTilemapMaterialId();
            else if (type == PaletteType::MultiMaterial)
                return GetPaletteMaterialId(palette_index);
            else BUG("Missing palette type handling.");
            return "";
        }
    private:
        std::string mId;
        std::string mName;
        std::string mDataUri;
        std::string mDataId;
        // When using a Tilemap material palette this is the ID of the
        // tilemap material associated with this layer.
        std::string mTilemapMaterialId;
        base::bitflag<Flags> mFlags;

        struct PaletteEntry {
            std::string materialId;
            std::string drawableId;
            std::uint16_t tile_index = 0;
            std::uint8_t flags = 0;
            TileOcclusion occlusion = TileOcclusion::None;
        };
        std::unordered_map<std::size_t, PaletteEntry> mPalette;
        PaletteType mPaletteType = PaletteType::MultiMaterial;

        Storage mStorage = Storage::Dense;
        Cache mCache = Cache::Cache64;
        Resolution mResolution = Resolution::Original;
        TileDefaultValue  mDefaultTile;
        int mDepth = 0;
        unsigned mLayer = 0;
    };

} // namespace
