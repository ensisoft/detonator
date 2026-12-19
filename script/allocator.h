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

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace script
{
    // The one place where the scripts get memory from the system: the chunks of the arenas, the copies
    // of the strings that the script variables hold, and later the buffers of the containers.
    //
    // All the VMs share it. Every kind of memory has a tag, and every tag has its own counter and its
    // own limit, so the memory can be tuned by what it is used for: for example 4 MiB for the arena of
    // each VM, and X MiB for everything that the scripts keep. (The arena also has a limit of its own
    // per VM, see Arena. The limit of the tag is for all the VMs together.) The most that the scripts
    // can take from the system is the sum of the limits that are set.
    //
    // It's a thin layer over malloc (or any allocator, see SetBackend) so that one can be swapped for
    // another in one place. The memory is returned with its size, so no allocator needs to keep a header and the
    // counters are exact. The counters are atomic since the scripts can run on a thread of the engine.
    //
    // An allocation that fails (the limit of the tag is reached, or the system has no memory) returns
    // nullptr. It doesn't throw. The caller makes it a script error, a script that uses too much
    // memory is the content's mistake and not the engine's.
    class Allocator
    {
    public:
        // What the memory is for. To add a kind, add it here and to kNumTags and TagName.
        enum class Tag : uint8_t {
            // the chunks that the arenas get their memory from
            Arena,
            // what the script variables keep from one call to the next
            Persistent
        };
        static constexpr size_t kNumTags = 2;

        struct Stats {
            // the bytes that are allocated now
            size_t in_use = 0;
            // the most that has been allocated at once
            size_t high_water = 0;
            // the number of the blocks that are allocated now
            size_t count = 0;
            // the limit of the tag, 0 is none
            size_t limit = 0;
        };

        // Where the memory comes from. The default is malloc and free (and the aligned
        // operator new for an alignment that malloc doesn't give).
        struct Backend {
            void* (*allocate)(size_t size, size_t alignment) = nullptr;
            void  (*release)(void* ptr, size_t size, size_t alignment) = nullptr;
        };

        // Allocate bytes. Returns nullptr when the limit of the tag would be exceeded or
        // when the system has no memory. A size of 0 gives nullptr. The alignment is a power of two.
        [[nodiscard]]
        static void* Allocate(Tag tag, size_t size, size_t alignment = 16);

        // Give the memory back. The tag, the size and the alignment must be the ones that
        // it was allocated with. nullptr is fine.
        static void Free(Tag tag, void* ptr, size_t size, size_t alignment = 16);

        static Stats GetStats(Tag tag);
        static size_t GetTotalInUse();

        // The most that can be allocated with the tag, in bytes. 0 is no limit, and it is
        // the default. A limit that is lower than what is in use doesn't free anything, it
        // makes the next allocations fail. Meant to be set by the host at the start.
        static void SetLimit(Tag tag, size_t bytes);

        // The high water mark starts again from what is in use now. For the tests and for a host that
        // measures one phase of the program.
        static void ResetHighWater(Tag tag);

        // Use another allocator. Only when nothing is allocated, for example at the start of the
        // program, before any VM exists.
        static void SetBackend(const Backend& backend);
        static void ResetBackend();

        static const char* TagName(Tag tag);

        // The counters of all the tags as text, for the log.
        static std::string Report();
    };

    // A block of memory from the Allocator that is given back when the object goes away.
    class MemoryBlock
    {
    public:
        MemoryBlock() = default;
        MemoryBlock(Allocator::Tag tag, size_t size, size_t alignment = 16)
          : mTag(tag)
          , mAlignment(alignment)
        {
            mData = static_cast<char*>(Allocator::Allocate(tag, size, alignment));
            mSize = mData ? size : 0;
        }
        // A block that was allocated with Allocator::Allocate with these arguments, and that this object gives back.
        static MemoryBlock Adopt(Allocator::Tag tag, char* data, size_t size, size_t alignment = 16) noexcept
        {
            MemoryBlock block;
            block.mData = data;
            block.mSize = size;
            block.mTag = tag;
            block.mAlignment = alignment;
            return block;
        }
        MemoryBlock(const MemoryBlock&) = delete;
        MemoryBlock& operator=(const MemoryBlock&) = delete;
        MemoryBlock(MemoryBlock&& other) noexcept
          : mData(std::exchange(other.mData, nullptr))
          , mSize(std::exchange(other.mSize, 0))
          , mTag(other.mTag)
          , mAlignment(other.mAlignment)
        {}
        MemoryBlock& operator=(MemoryBlock&& other) noexcept
        {
            if (this != &other)
            {
                Reset();
                mData      = std::exchange(other.mData, nullptr);
                mSize      = std::exchange(other.mSize, 0);
                mTag       = other.mTag;
                mAlignment = other.mAlignment;
            }
            return *this;
        }
       ~MemoryBlock()
        { Reset(); }

        void Reset() noexcept
        {
            if (mData)
                Allocator::Free(mTag, mData, mSize, mAlignment);
            mData = nullptr;
            mSize = 0;
        }
        char* Data() const noexcept
        { return mData; }
        size_t Size() const noexcept
        { return mSize; }
        explicit operator bool() const noexcept
        { return mData != nullptr; }
    private:
        char* mData = nullptr;
        size_t mSize = 0;
        Allocator::Tag mTag = Allocator::Tag::Persistent;
        size_t mAlignment = 16;
    };

} // namespace
