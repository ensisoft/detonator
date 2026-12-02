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

#include "warnpush.h"

#include "warnpop.h"

#include <vector>
#include <string>
#include <memory>
#include <cstdint>

#include "game/enum.h"
#include "game/types.h"
#include "game/tilemap_types.h"
#include "game/tilemap_layer.h"
#include "game/tilemap_class.h"
#include "game/scriptvar.h"

namespace game
{
    class Tilemap
    {
    public:
        using Class = TilemapClass;
        using Flags = TilemapClass::Flags;
        using Perspective = TilemapClass::Perspective;

        Tilemap(const std::shared_ptr<const TilemapClass>& klass);
        Tilemap(const TilemapClass& klass);

        // Load the contents of the tilemap instance layers.
        // Returns true if all layers loaded successfully or
        // false if a layer failed to load.
        bool Load(const Loader& loader);

        void AddLayer(std::unique_ptr<TilemapLayer> layer);
        void DeleteLayer(std::size_t index);

        const TilemapLayer& GetLayer(size_t index) const;
        const TilemapLayer* FindLayerByClassName(const std::string& name) const;
        const TilemapLayer* FindLayerByClassId(const std::string& id) const;

        TilemapLayer& GetLayer(size_t index);
        TilemapLayer* FindLayerByClassName(const std::string& name);
        TilemapLayer* FindLayerByClassId(const std::string& id);

        void SwapLayers(size_t src, size_t dst) noexcept;

        std::size_t FindLayerIndex(const TilemapLayer* layer) const noexcept;

        // Find a scripting variable.
        // Returns nullptr if there was no variable by this name.
        // Note that the const here only implies that the object
        // may not change in terms of c++ semantics. The actual *value*
        // can still be changed as long as the variable is not read only.
        const ScriptVar* FindScriptVarByName(const std::string& name) const;
        const ScriptVar* FindScriptVarById(const std::string& id) const;

        // Map a coordinate on the tile plane to rows and columns.
        // The result will be clamped to the map bounds.
        TileRowCol MapFromPlane(const glm::vec2& xy, const TilemapLayer& layer) const noexcept;
        TileRowCol MapFromPlane(const glm::vec2& xy, size_t layer_index) const noexcept;

        // Test whether a plane xy coordinate is within the tile coordinates
        // or not. Returns true if the coordinate can be converted into
        // a tile (row, col) coordinates without clamping .
        bool TestPlaneCoordinate(const glm::vec2& xy, const TilemapLayer& layer) const noexcept;
        bool TestPlaneCoordinate(const glm::vec2& xy, size_t layer_index) const noexcept;

        inline bool TestFlag(Flags flag) const noexcept
        { return mClass->TestFlag(flag); }
        inline std::size_t GetNumLayers() const noexcept
        { return mLayers.size(); }
        inline std::string GetClassName() const noexcept
        { return mClass->GetName(); }
        inline std::string GetClassId() const noexcept
        { return mClass->GetId(); }
        inline int GetRenderLayer() const noexcept
        { return mClass->GetRenderLayer(); }
        inline unsigned GetMapWidth() const noexcept
        { return mClass->GetMapWidth(); }
        inline unsigned GetMapHeight() const noexcept
        { return mClass->GetMapHeight(); }
        inline float GetTileWidth() const noexcept
        { return mClass->GetTileWidth(); }
        inline float GetTileHeight() const noexcept
        { return mClass->GetTileHeight(); }
        inline float GetTileDepth() const noexcept
        { return mClass->GetTileDepth(); }
        inline Perspective GetPerspective() const noexcept
        { return mClass->GetPerspective(); }
        inline float GetTileRenderWidthScale() const noexcept
        { return mClass->GetTileRenderWidthScale(); }
        inline float GetTileRenderHeightScale() const noexcept
        { return mClass->GetTileRenderHeightScale(); }
        inline const Class& GetClass() const noexcept
        { return *mClass; }
        inline const Class* operator->() const noexcept
        { return mClass.get(); }
    private:
        std::shared_ptr<const TilemapClass> mClass;
        std::vector<std::unique_ptr<TilemapLayer>> mLayers;
        std::vector<ScriptVar> mScriptVars;
    };

    std::unique_ptr<Tilemap> CreateTilemap(const std::shared_ptr<const TilemapClass>& klass);
    std::unique_ptr<Tilemap> CreateTilemap(const TilemapClass& klass);

} // namespace
