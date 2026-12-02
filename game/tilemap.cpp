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

#include "config.h"

#include "warnpush.h"
#include "warnpop.h"

#include <cstdint>
#include <algorithm>
#include <vector>
#include <set>
#include <limits>

#include "base/assert.h"
#include "base/logging.h"
#include "base/utility.h"
#include "base/hash.h"
#include "game/tilemap.h"
#include "game/loader.h"

namespace game
{

Tilemap::Tilemap(const std::shared_ptr<const TilemapClass>& klass)
  : mClass(klass)
{
    for (size_t i=0; i<klass->GetNumLayers(); ++i)
    {
        const auto& layer_klass = klass->GetSharedLayerClass(i);
        const auto map_width    = klass->GetMapWidth();
        const auto map_height   = klass->GetMapHeight();
        mLayers.push_back(CreateTilemapLayer(layer_klass, map_width, map_height));
    }
    // make copies of mutable script variables.
    for (size_t i=0; i<klass->GetNumScriptVars(); ++i)
    {
        auto var = klass->GetScriptVar(i);
        if (!var.IsReadOnly())
            mScriptVars.push_back(std::move(var));
    }
}

Tilemap::Tilemap(const TilemapClass& klass)
  : Tilemap(std::make_shared<const TilemapClass>(klass))
{}

bool Tilemap::Load(const Loader& loader)
{
    bool success = true;
    for (auto& layer : mLayers)
    {
        const auto& klass = layer->GetClass();
        Loader::TilemapDataDesc desc;
        desc.layer     = klass.GetId();
        desc.data      = klass.GetDataId();
        desc.uri       = klass.GetDataUri();
        desc.read_only = klass.IsReadOnly();
        auto data = loader.LoadTilemapData(desc);
        if (data)
        {
            layer->Load(data);
            DEBUG("Loaded tilemap layer. [layer='%1']", klass.GetName());
        }
        else
        {
            WARN("Failed to load tilemap layer data. [layer='%1']", klass.GetName());
            success = false;
        }
    }
    DEBUG("Loaded tilemap. [map='%1', layers=%2]", mClass->GetName(), mClass->GetNumLayers());
    return success;
}

void Tilemap::AddLayer(std::unique_ptr<TilemapLayer> layer)
{
    mLayers.push_back(std::move(layer));
}

void Tilemap::DeleteLayer(std::size_t index)
{
    base::SafeErase(mLayers, index);
}

const TilemapLayer& Tilemap::GetLayer(size_t index) const
{
    return *base::SafeIndex(mLayers, index);
}
const TilemapLayer* Tilemap::FindLayerByClassName(const std::string& name) const
{
    for (auto& layer : mLayers)
    {
        if (layer->GetClassName() == name)
            return layer.get();
    }
    return nullptr;
}
const TilemapLayer* Tilemap::FindLayerByClassId(const std::string& id) const
{
    for (auto& layer : mLayers)
    {
        if (layer->GetClassId() == id)
            return layer.get();
    }
    return nullptr;
}




TilemapLayer& Tilemap::GetLayer(size_t index)
{
    return *base::SafeIndex(mLayers, index);
}
TilemapLayer* Tilemap::FindLayerByClassName(const std::string& name)
{
    for (auto& layer : mLayers)
    {
        if (layer->GetClassName() == name)
            return layer.get();
    }
    return nullptr;
}
TilemapLayer* Tilemap::FindLayerByClassId(const std::string& id)
{
    for (auto& layer : mLayers)
    {
        if (layer->GetClassId() == id)
            return layer.get();
    }
    return nullptr;
}

std::size_t Tilemap::FindLayerIndex(const TilemapLayer* layer) const noexcept
{
    for (size_t i=0; i<mLayers.size(); ++i)
    {
        if (mLayers[i]->GetClassId() == layer->GetClassId())
            return i;
    }
    return mLayers.size();
}

const ScriptVar* Tilemap::FindScriptVarByName(const std::string& name) const
{
    // first check the mutable variables per this instance then check the class.
    for (const auto& var : mScriptVars)
    {
        if (var.GetName() == name)
            return &var;
    }
    return mClass->FindScriptVarByName(name);
}
const ScriptVar* Tilemap::FindScriptVarById(const std::string& id) const
{
    // first check the mutable variables per this instance then check the class.
    for (const auto& var : mScriptVars)
    {
        if (var.GetId() == id)
            return &var;
    }
    return mClass->FindScriptVarById(id);
}

void Tilemap::SwapLayers(size_t src, size_t dst) noexcept
{
    ASSERT(src < mLayers.size());
    ASSERT(dst < mLayers.size());
    std::swap(mLayers[src], mLayers[dst]);
}

TileRowCol Tilemap::MapFromPlane(const glm::vec2& xy, const TilemapLayer& layer) const noexcept
{
    const auto layer_tile_scaler = layer.GetTileSizeScaler();
    const auto layer_width_tiles = layer.GetWidth();
    const auto layer_height_tiles = layer.GetHeight();

    const auto layer_tile_width = GetTileWidth() * layer_tile_scaler;
    const auto layer_tile_height = GetTileHeight() * layer_tile_scaler;

    const auto layer_width_units = layer_tile_width * layer_width_tiles;
    const auto layer_height_units = layer_tile_height * layer_height_tiles;

    const auto pos = glm::vec2{math::clamp(0.0f, layer_width_units, xy.x),
                               math::clamp(0.0f, layer_height_units, xy.y)};

    TileRowCol ret;
    ret.col = math::clamp(0u, layer_width_tiles-1, unsigned(pos.x / layer_tile_width));
    ret.row = math::clamp(0u, layer_height_tiles-1, unsigned(pos.y / layer_tile_height));
    return ret;
}

TileRowCol Tilemap::MapFromPlane(const glm::vec2& xy, size_t layer_index) const noexcept
{
    ASSERT(layer_index < mLayers.size());
    return MapFromPlane(xy, *mLayers[layer_index]);
}

bool Tilemap::TestPlaneCoordinate(const glm::vec2& xy, const TilemapLayer& layer) const noexcept
{
    if (xy.x < 0.0f || xy.y < 0.0f)
        return false;

    const auto layer_tile_scaler = layer.GetTileSizeScaler();
    const auto layer_width_tiles = layer.GetWidth();
    const auto layer_height_tiles = layer.GetHeight();

    const auto layer_tile_width = GetTileWidth() * layer_tile_scaler;
    const auto layer_tile_height = GetTileHeight() * layer_tile_scaler;

    const auto layer_width_units = layer_tile_width * layer_width_tiles;
    const auto layer_height_units = layer_tile_height * layer_height_tiles;

    if (xy.x > layer_width_units || xy.y > layer_height_units)
        return false;

    return true;
}

bool Tilemap::TestPlaneCoordinate(const glm::vec2& xy, size_t layer_index) const noexcept
{
    ASSERT(layer_index < mLayers.size());
    return TestPlaneCoordinate(xy, *mLayers[layer_index]);
}


std::unique_ptr<Tilemap> CreateTilemap(const std::shared_ptr<const TilemapClass>& klass)
{
    return std::make_unique<Tilemap>(klass);
}
std::unique_ptr<Tilemap> CreateTilemap(const TilemapClass& klass)
{
    return std::make_unique<Tilemap>(klass);
}

} // namespace
