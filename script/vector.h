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

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "script/allocator.h"
#include "script/arena.h"
#include "script/value.h"

namespace script
{
    // The buffer of a vector or a dict that is in the allocator is given back.
    inline void VectorRelease(VectorHeader* vec) noexcept
    {
        if (vec->flags & kVectorSpilled)
            Allocator::Free(Allocator::Tag::Persistent, vec->data, vec->bytes, Arena::kMaxAlignment);
        vec->flags &= ~kVectorSpilled;
        vec->data     = nullptr;
        vec->capacity = 0;
        vec->count    = 0;
        vec->bytes    = 0;
    }

    // A new buffer for a container that has a header like the one of the vector.
    struct ContainerBuffer {
        char* data = nullptr;
        bool spilled = false;
        bool finalizer = false;
    };

    // The memory for the buffer: in the arena, or in the allocator when it is large or the container is a
    // script variable. The data is nullptr when there is no memory (the arena is full, or the allocator has
    // reached its limit), and the container is as it was.
    inline ContainerBuffer ContainerAllocate(VectorHeader* vec, uint64_t bytes, Arena* arena)
    {
        ContainerBuffer buffer;
        if (bytes > kMaxVectorBytes)
            return buffer;
        const bool persistent = (vec->flags & kVectorPersistent) != 0;
        if (persistent || bytes > kVectorSpillThreshold)
        {
            auto* data = static_cast<char*>(Allocator::Allocate(Allocator::Tag::Persistent, static_cast<size_t>(bytes), Arena::kMaxAlignment));
            if (!data)
                return buffer;
            if (!persistent && !(vec->flags & kVectorFinalizer))
            {
                // the arena gives the buffer back when it is reset
                const auto destroy = [](void* object) { VectorRelease(static_cast<VectorHeader*>(object)); };
                if (!arena->RegisterFinalizer(vec, destroy))
                {
                    Allocator::Free(Allocator::Tag::Persistent, data, static_cast<size_t>(bytes), Arena::kMaxAlignment);
                    return buffer;
                }
                buffer.finalizer = true;
            }
            buffer.data    = data;
            buffer.spilled = true;
            return buffer;
        }
        buffer.data = arena->AllocateAligned(static_cast<size_t>(bytes), Arena::kMaxAlignment);
        return buffer;
    }

    // The container has the buffer, the old one is given back.
    inline void ContainerAdopt(VectorHeader* vec, const ContainerBuffer& buffer, uint64_t bytes)
    {
        if (vec->flags & kVectorSpilled)
            Allocator::Free(Allocator::Tag::Persistent, vec->data, vec->bytes, Arena::kMaxAlignment);
        vec->data  = buffer.data;
        vec->bytes = static_cast<uint32_t>(bytes);
        vec->flags = (vec->flags & ~kVectorSpilled) | (buffer.spilled ? kVectorSpilled : 0) | (buffer.finalizer ? kVectorFinalizer : 0);
    }

    // The capacity that a container grows to when it needs room for the number of elements.
    inline uint64_t GrownCapacity(uint32_t capacity, uint32_t needed)
    {
        return std::max<uint64_t>(std::max<uint64_t>(needed, 4), static_cast<uint64_t>(capacity) * 2);
    }

    // Make room for at least the number of elements. Returns false when there is no memory: the vector is as it was.
    inline bool VectorReserve(VectorHeader* vec, uint32_t needed, Arena* arena)
    {
        if (needed <= vec->capacity)
            return true;
        uint64_t capacity = GrownCapacity(vec->capacity, needed);
        // (the stride is not zero, it is the size of a type)
        if (capacity * vec->stride > kMaxVectorBytes)
            capacity = needed;
        const uint64_t bytes = capacity * vec->stride;
        const auto buffer = ContainerAllocate(vec, bytes, arena);
        if (!buffer.data)
            return false;
        if (vec->count)
            std::memcpy(buffer.data, vec->data, static_cast<size_t>(vec->count) * vec->stride);
        ContainerAdopt(vec, buffer, bytes);
        vec->capacity = static_cast<uint32_t>(capacity);
        return true;
    }

} // namespace
