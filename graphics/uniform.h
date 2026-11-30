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
#include <memory>
#include <string>

#include "graphics/enum.h"

namespace gfx
{
    // Abstract device uniform buffer interface. A uniform buffer is a GPU
    // side buffer object that holds the data for a shader uniform block.
    // Unlike the (CPU side) UniformBlock that is uploaded to the GPU every
    // time it is used, the uniform buffer lives on the device and the
    // contents are uploaded only when the contents change.
    class UniformBuffer
    {
    public:
        using Usage = BufferUsage;

        struct CreateArgs {
            // Set the expected usage of the buffer.
            Usage usage = Usage::Static;
            // Set the (human-readable) name of the uniform buffer.
            // This has debug significance only.
            std::string content_name;
            // Hash value for the buffer contents. The hash is stored in
            // the uniform buffer so that the user can tell whether the
            // contents need to be uploaded again.
            std::size_t content_hash = 0;
            // The initial buffer contents. Can be null in which case
            // buffer_bytes tells how much space to allocate.
            const void* buffer_data = nullptr;
            // The buffer size in bytes.
            std::size_t buffer_bytes = 0;
        };

        virtual ~UniformBuffer() = default;

        // Upload new contents to the buffer. The buffer is reallocated
        // when the data doesn't fit in the current buffer.
        virtual void Upload(const void* data, std::size_t bytes) = 0;

        // Get the current size of the buffer contents in bytes.
        virtual std::size_t GetByteSize() const = 0;
        // Get the human-readable uniform buffer name.
        virtual std::string GetName() const = 0;
        // Get the current usage set on the uniform buffer.
        virtual Usage GetUsage() const = 0;
        // Get the hash value of the contents set by the user.
        virtual std::size_t GetContentHash() const = 0;
        // Set the hash value of the contents.
        virtual void SetContentHash(std::size_t hash) = 0;
    private:
    };

    using UniformBufferPtr = std::shared_ptr<UniformBuffer>;

} // namespace
