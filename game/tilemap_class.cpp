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

#include <algorithm>

#include "base/assert.h"
#include "base/logging.h"
#include "base/utility.h"
#include "base/hash.h"
#include "data/writer.h"
#include "data/reader.h"
#include "game/tilemap_class.h"

namespace game
{

TilemapClass::TilemapClass()
  : mId(base::RandomString(10))
{
    mFlags.set(Flags::TickMap,   true);
    mFlags.set(Flags::UpdateMap, true);
}
TilemapClass::TilemapClass(const TilemapClass& other)
{
    mId              = other.mId;
    mName            = other.mName;
    mWidth           = other.mWidth;
    mHeight          = other.mHeight;
    mRenderLayer     = other.mRenderLayer;
    mTileWorldSize   = other.mTileWorldSize;
    mTileRenderScale = other.mTileRenderScale;
    mScriptFile      = other.mScriptFile;
    mPerspective     = other.mPerspective;
    mFlags           = other.mFlags;
    mScriptVars      = other.mScriptVars;
    for (auto& layer : other.mLayers)
    {
        mLayers.push_back(std::make_shared<TilemapLayerClass>(*layer));
    }
}

void TilemapClass::AddLayer(const TilemapLayerClass& layer)
{
    mLayers.push_back(std::make_shared<TilemapLayerClass>(layer));
}
void TilemapClass::AddLayer(TilemapLayerClass&& layer)
{
    mLayers.push_back(std::make_shared<TilemapLayerClass>(std::move(layer)));
}

void TilemapClass::AddLayer(std::shared_ptr<TilemapLayerClass> klass)
{
    mLayers.push_back(klass);
}

void TilemapClass::DeleteLayer(size_t index)
{
    base::SafeErase(mLayers, index);
}

void TilemapClass::SwapLayers(size_t src, size_t dst) noexcept
{
    ASSERT(src < mLayers.size());
    ASSERT(dst < mLayers.size());
    std::swap(mLayers[src], mLayers[dst]);
}

TilemapLayerClass& TilemapClass::GetLayer(size_t index)
{
    return *base::SafeIndex(mLayers, index);
}

TilemapLayerClass* TilemapClass::FindLayerById(const std::string& id)
{
    for (auto& layer : mLayers)
    {
        if (layer->GetId() == id)
            return layer.get();
    }
    return nullptr;
}

TilemapLayerClass* TilemapClass::FindLayerByName(const std::string& name)
{
    for (auto& layer : mLayers)
    {
        if (layer->GetName() == name)
            return layer.get();
    }
    return nullptr;
}

const TilemapLayerClass& TilemapClass::GetLayer(size_t index) const
{
    return *base::SafeIndex(mLayers, index);
}

const TilemapLayerClass* TilemapClass::FindLayerById(const std::string& id) const
{
    for (auto& layer : mLayers)
    {
        if (layer->GetId() == id)
            return layer.get();
    }
    return nullptr;
}

const TilemapLayerClass* TilemapClass::FindLayerByName(const std::string& name) const
{
    for (auto& layer : mLayers)
    {
        if (layer->GetName() == name)
            return layer.get();
    }
    return nullptr;
}

size_t TilemapClass::FindLayerIndex(const TilemapLayerClass* layer) const
{
    for (size_t i=0; i<mLayers.size(); ++i)
    {
        if (mLayers[i]->GetId() == layer->GetId())
            return i;
    }
    return mLayers.size();
}

void TilemapClass::AddScriptVar(const ScriptVar& var)
{
    mScriptVars.push_back(var);
}
void TilemapClass::AddScriptVar(ScriptVar&& var)
{
    mScriptVars.push_back(std::move(var));
}
void TilemapClass::DeleteScriptVar(size_t index)
{
    ASSERT(index < mScriptVars.size());
    mScriptVars.erase(mScriptVars.begin() + index);
}
void TilemapClass::SetScriptVar(size_t index, const ScriptVar& var)
{
    ASSERT(index < mScriptVars.size());
    mScriptVars[index] = var;
}
void TilemapClass::SetScriptVar(size_t index, ScriptVar&& var)
{
    ASSERT(index < mScriptVars.size());
    mScriptVars[index] = std::move(var);
}
ScriptVar& TilemapClass::GetScriptVar(size_t index)
{
    ASSERT(index < mScriptVars.size());
    return mScriptVars[index];
}
ScriptVar* TilemapClass::FindScriptVarByName(const std::string& name)
{
    for (auto& var : mScriptVars)
        if (var.GetName() == name)
            return &var;
    return nullptr;
}
ScriptVar* TilemapClass::FindScriptVarById(const std::string& id)
{
    for (auto& var : mScriptVars)
        if (var.GetId() == id)
            return &var;
    return nullptr;
}
const ScriptVar& TilemapClass::GetScriptVar(size_t index) const
{
    ASSERT(index < mScriptVars.size());
    return mScriptVars[index];
}
const ScriptVar* TilemapClass::FindScriptVarByName(const std::string& name) const
{
    for (const auto& var : mScriptVars)
        if (var.GetName() == name)
            return &var;
    return nullptr;
}
const ScriptVar* TilemapClass::FindScriptVarById(const std::string& id) const
{
    for (const auto& var : mScriptVars)
        if (var.GetId() == id)
            return &var;
    return nullptr;
}

size_t TilemapClass::GetHash() const
{
    size_t hash = 0;
    hash = base::hash_combine(hash, mId);
    hash = base::hash_combine(hash, mName);
    hash = base::hash_combine(hash, mScriptFile);
    hash = base::hash_combine(hash, mWidth);
    hash = base::hash_combine(hash, mHeight);
    hash = base::hash_combine(hash, mRenderLayer);
    hash = base::hash_combine(hash, mTileWorldSize),
    hash = base::hash_combine(hash, mTileRenderScale);
    hash = base::hash_combine(hash, mPerspective);
    hash = base::hash_combine(hash, mFlags);
    for (const auto& layer : mLayers)
    {
        hash = base::hash_combine(hash, layer->GetHash());
    }
    for (const auto& var : mScriptVars)
    {
        hash = base::hash_combine(hash, var.GetHash());
    }
    return hash;
}

std::shared_ptr<TilemapLayerClass> TilemapClass::GetSharedLayerClass(size_t index)
{
    return base::SafeIndex(mLayers, index);
}
std::shared_ptr<const TilemapLayerClass> TilemapClass::GetSharedLayerClass(size_t index) const
{
    return base::SafeIndex(mLayers, index);
}

std::shared_ptr<TilemapLayerClass> TilemapClass::FindSharedLayerClass(const std::string& id)
{
    for (auto& klass : mLayers)
    {
        if (klass->GetId() == id)
            return klass;
    }
    return nullptr;
}

std::shared_ptr<const TilemapLayerClass> TilemapClass::FindSharedLayerClass(const std::string& id) const
{
    for (auto& klass : mLayers)
    {
        if (klass->GetId() == id)
            return klass;
    }
    return nullptr;
}


TilemapClass TilemapClass::Clone() const
{
    TilemapClass ret;
    ret.mWidth           = mWidth;
    ret.mHeight          = mHeight;
    ret.mRenderLayer     = mRenderLayer;
    ret.mName            = mName;
    ret.mTileWorldSize   = mTileWorldSize;
    ret.mTileRenderScale = mTileRenderScale;
    ret.mScriptFile      = mScriptFile;
    ret.mPerspective     = mPerspective;
    ret.mFlags           = mFlags;
    ret.mScriptVars      = mScriptVars;
    for (const auto& layer : mLayers)
    {
        auto clone = std::make_shared<TilemapLayerClass>(*layer);
        clone->SetId(base::RandomString(10));
        ret.mLayers.push_back(clone);
    }
    return ret;
}

TilemapClass& TilemapClass::operator=(const TilemapClass& other)
{
    if (this ==&other)
        return *this;

    TilemapClass tmp(other);
    std::swap(mId,              tmp.mId);
    std::swap(mWidth,           tmp.mWidth);
    std::swap(mHeight,          tmp.mHeight);
    std::swap(mRenderLayer,     tmp.mRenderLayer);
    std::swap(mName,            tmp.mName);
    std::swap(mScriptFile,      tmp.mScriptFile);
    std::swap(mLayers,          tmp.mLayers);
    std::swap(mTileWorldSize,   tmp.mTileWorldSize);
    std::swap(mTileRenderScale, tmp.mTileRenderScale);
    std::swap(mPerspective,     tmp.mPerspective);
    std::swap(mFlags,           tmp.mFlags);
    std::swap(mScriptVars,      tmp.mScriptVars);
    return *this;
}

void TilemapClass::IntoJson(data::Writer& data) const
{
    data.Write("id",                mId);
    data.Write("name",              mName);
    data.Write("script",            mScriptFile);
    data.Write("width",             mWidth);
    data.Write("height",            mHeight);
    data.Write("render_layer",      mRenderLayer);
    data.Write("tile_world_size",   mTileWorldSize);
    data.Write("tile_render_scale", mTileRenderScale);
    data.Write("perspective",       mPerspective);
    data.Write("flags",             mFlags);

    for (const auto& layer : mLayers)
    {
        auto chunk = data.NewWriteChunk();
        layer->IntoJson(*chunk);
        data.AppendChunk("layers", std::move(chunk));
    }
    for (const auto& var : mScriptVars)
    {
        auto chunk = data.NewWriteChunk();
        var.IntoJson(*chunk);
        data.AppendChunk("vars", std::move(chunk));
    }
}

bool TilemapClass::FromJson(const data::Reader& data)
{
    bool ok = true;
    ok &= data.Read("id",                &mId);
    ok &= data.Read("name",              &mName);
    ok &= data.Read("script",            &mScriptFile);
    ok &= data.Read("width",             &mWidth);
    ok &= data.Read("height",            &mHeight);
    ok &= data.Read("render_layer",      &mRenderLayer);
    ok &= data.Read("tile_world_size",   &mTileWorldSize);
    ok &= data.Read("tile_render_scale", &mTileRenderScale);
    ok &= data.Read("perspective",       &mPerspective);
    ok &= data.Read("flags",             &mFlags);

    for (unsigned i=0; i<data.GetNumChunks("layers"); ++i)
    {
        const auto& chunk = data.GetReadChunk("layers", i);
        auto layer = std::make_shared<TilemapLayerClass>();
        if (!layer->FromJson(*chunk))
            WARN("Failed to load tilemap layer. [map='%1', layer='%2']", mName, layer->GetName());

        mLayers.push_back(layer);
    }
    for (unsigned i=0; i<data.GetNumChunks("vars"); ++i)
    {
        const auto& chunk = data.GetReadChunk("vars", i);
        ScriptVar var;
        if (var.FromJson(*chunk))
            mScriptVars.push_back(std::move(var));
        else WARN("Failed to load tilemap script variable. [map='%1', var='%2']", mName, var.GetName());
    }
    return ok;
}

} // namespace
