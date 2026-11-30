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

#include "base/assert.h"
#include "base/logging.h"
#include "graphics/device_uniform_buffer.h"

namespace gfx
{

DeviceUniformBuffer::~DeviceUniformBuffer()
{
    if (mBuffer.IsValid())
    {
        mDevice->FreeBuffer(mBuffer);
        DEBUG("Deleted uniform buffer object. [name='%1']", mName);
    }
}

void DeviceUniformBuffer::Upload(const void* data, std::size_t bytes)
{
    ASSERT(bytes > 0);

    // grow the buffer when the data doesn't fit. The buffer is never
    // shrunk since the contents are expected to be of constant size.
    if (!mBuffer.IsValid() || mBuffer.buffer_bytes < bytes)
    {
        if (mBuffer.IsValid())
            mDevice->FreeBuffer(mBuffer);

        mBuffer = mDevice->AllocateBuffer(bytes, mUsage, dev::BufferType::UniformBuffer);
        DEBUG("Allocated new uniform buffer object. [name='%1', size=%2 bytes]", mName, bytes);
    }
    if (data)
        mDevice->UploadBuffer(mBuffer, data, bytes);

    mByteSize = bytes;
}

} // namespace
