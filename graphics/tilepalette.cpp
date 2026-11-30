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

#include "config.h"

#include "graphics/tilepalette.h"
#include "graphics/device.h"

namespace gfx
{

UniformBufferPtr TilePalette::GetBuffer(Device& device, bool editing_mode) const
{
    // the words are in the std140 layout of the uvec4[32] array in the shader.
    static_assert(sizeof(mWords) == 512);

    auto buffer = device.FindUniformBuffer(mGpuId);
    if (!buffer)
    {
        UniformBuffer::CreateArgs args;
        args.usage        = BufferUsage::Dynamic;
        args.content_name = mName.empty() ? "TilePalette" : mName;
        args.content_hash = mContentHash;
        args.buffer_data  = mWords.data();
        args.buffer_bytes = sizeof(mWords);
        return device.CreateUniformBuffer(mGpuId, std::move(args));
    }
    if (!editing_mode)
        return buffer;

    if (buffer->GetContentHash() != mContentHash)
    {
        buffer->Upload(mWords.data(), sizeof(mWords));
        buffer->SetContentHash(mContentHash);
    }
    return buffer;
}

} // namespace
