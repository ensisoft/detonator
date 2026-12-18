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
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <cstdint>
#include <string_view>
#include <vector>

#include "script/allocator.h"
#include "script/value.h"

#if defined(__SANITIZE_ADDRESS__)
#  define SCRIPT_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define SCRIPT_ASAN 1
#  endif
#endif
#if defined(SCRIPT_ASAN)
#  include <sanitizer/asan_interface.h>
#endif

namespace script
{
    // The memory for the values that live only as long as the call that made
    // them, the strings that are made when a script runs: the results of the
    // concatenation, the text of a number, the strings that the natives return.
    //
    // It's a bump allocator. Allocating is just a pointer increment and
    // nothing is freed one by one: the VM resets the arena when the next call
    // from the host begins, which frees everything at once. There is no
    // garbage collector and no reference counting. A value that must live
    // longer (a string that is stored in a script variable) is copied to
    // somewhere that lives longer, see the instruction STOREG_S.
    class Arena
    {
    public:
        // The most that a call can allocate. A script that makes more is in an
        // error, for example a loop that grows a string without a limit.
        explicit Arena(size_t limit = 4 * 1024 * 1024)
          : mLimit(limit)
        {}
        ~Arena()
        {
            RunFinalizers();
            Unpoison();
        }
        Arena(const Arena&) = delete;
        Arena& operator=(const Arena&) = delete;

        // Allocate bytes. Returns nullptr when the limit has been reached.
        char* Allocate(size_t size)
        {
            if (size == 0)
                return nullptr;
            if (mUsed + size > mLimit)
                return nullptr;
            if (mChunks.empty() || mChunks.back().size - mChunks.back().used < size)
            {
                // The chunks grow so that there are only a few of them.
                size_t chunk_size = mChunks.empty() ? 4096 : std::min<size_t>(mChunks.back().size * 2, 1024 * 1024);
                chunk_size = std::max(chunk_size, size);
                // the memory comes from the shared allocator, with the tag of the arenas. It can be
                // refused when the limit of the tag has been reached.
                Chunk chunk;
                chunk.data = MemoryBlock(Allocator::Tag::Arena, chunk_size, kMaxAlignment);
                if (!chunk.data)
                    return nullptr;
                chunk.size = chunk_size;
                chunk.used = 0;
                mChunks.push_back(std::move(chunk));
            }
            auto& chunk = mChunks.back();
            char* ptr = chunk.data.Data() + chunk.used;
            chunk.used += size;
            mUsed += size;
            #if defined(SCRIPT_ASAN)
            ASAN_UNPOISON_MEMORY_REGION(ptr, size);
            #endif
            return ptr;
        }

        // Make an object of a C++ class in the arena. This is how the objects that
        // the script makes ("Owned" classes of the binder, Allocation::Arena)
        // are allocated. The object lives until the arena is reset, the
        // script can't keep it. Reset destroys the objects (in the reverse order of
        // making them) so the classes can have members that own memory,
        // for example a std::string. Nothing is registered for a class that
        // has a trivial destructor. Returns nullptr when the arena is full
        // or when there are too many objects with destructors.
        template<typename T, typename... Args>
        T* Create(Args&&... args)
        {
            static_assert(alignof(T) <= kMaxAlignment, "the class needs a larger alignment than the arena has");
            if constexpr (!std::is_trivially_destructible_v<T>)
            {
                if (mFinalizers.size() >= kMaxFinalizers)
                    return nullptr;
            }
            char* ptr = AllocateAligned(sizeof(T), alignof(T));
            if (!ptr)
                return nullptr;
            T* object = new (ptr) T(std::forward<Args>(args)...);
            if constexpr (!std::is_trivially_destructible_v<T>)
                mFinalizers.push_back(Finalizer {object, [](void* p) { static_cast<T*>(p)->~T(); }});
            return object;
        }

        // Run the function with the object when the arena is reset (in the reverse order of making them). Used
        // by the things that own memory that is not in the arena. Returns false when there are too many.
        bool RegisterFinalizer(void* object, void (*destroy)(void*))
        {
            if (mFinalizers.size() >= kMaxFinalizers)
                return false;
            mFinalizers.push_back(Finalizer {object, destroy});
            return true;
        }

        // Like Allocate but the address has the alignment (a power of two,
        // at most kMaxAlignment).
        char* AllocateAligned(size_t size, size_t alignment)
        {
            if (size == 0)
                return nullptr;
            if (!mChunks.empty())
            {
                auto& chunk = mChunks.back();
                const auto address = reinterpret_cast<uintptr_t>(chunk.data.Data() + chunk.used);
                const size_t padding = (alignment - (address & (alignment - 1))) & (alignment - 1);
                if (chunk.size - chunk.used >= size + padding)
                {
                    if (mUsed + size + padding > mLimit)
                        return nullptr;
                    chunk.used += padding;
                    mUsed += padding;
                    return Allocate(size);
                }
            }
            // a new chunk is aligned (by new[]) to at least kMaxAlignment
            if (mUsed + size + alignment > mLimit)
                return nullptr;
            auto* ptr = Allocate(size + alignment);
            if (!ptr)
                return nullptr;
            const auto address = reinterpret_cast<uintptr_t>(ptr);
            const size_t padding = (alignment - (address & (alignment - 1))) & (alignment - 1);
            return ptr + padding;
        }

        // Copy the bytes into the arena. Returns the copy or an empty
        // string if there was no room. (The empty string has no bytes.)
        StringRef Copy(std::string_view text)
        {
            if (text.empty())
                return StringRef {nullptr, 0};
            char* ptr = Allocate(text.size());
            if (!ptr)
                return StringRef {nullptr, 0};
            std::memcpy(ptr, text.data(), text.size());
            return StringRef {ptr, static_cast<uint32_t>(text.size())};
        }

        // Free everything. The first chunk is kept for the next time.
        // When the program runs under the address sanitizer the memory is
        // poisoned so that a value that outlives its call is found.
        void Reset()
        {
            RunFinalizers();
            if (mChunks.size() > 1)
                mChunks.erase(mChunks.begin() + 1, mChunks.end());
            if (!mChunks.empty())
                mChunks.front().used = 0;
            mUsed = 0;
            Poison();
        }

        size_t GetUsed() const noexcept
        { return mUsed; }
        size_t GetLimit() const noexcept
        { return mLimit; }
        // The most objects with a destructor that a call can make.
        static constexpr size_t kMaxFinalizers = 65536;
        static constexpr size_t kMaxAlignment = 16;
    private:
        void RunFinalizers()
        {
            // the last one made is the first one destroyed
            while (!mFinalizers.empty())
            {
                const auto finalizer = mFinalizers.back();
                mFinalizers.pop_back();
                finalizer.destroy(finalizer.object);
            }
        }
        void Poison()
        {
            #if defined(SCRIPT_ASAN)
            if (!mChunks.empty())
                ASAN_POISON_MEMORY_REGION(mChunks.front().data.Data(), mChunks.front().size);
            #endif
        }
        void Unpoison()
        {
            #if defined(SCRIPT_ASAN)
            for (auto& chunk : mChunks)
                ASAN_UNPOISON_MEMORY_REGION(chunk.data.Data(), chunk.size);
            #endif
        }
    private:
        struct Chunk {
            MemoryBlock data;
            size_t size = 0;
            size_t used = 0;
        };
        struct Finalizer {
            void* object;
            void (*destroy)(void*);
        };
        std::vector<Finalizer> mFinalizers;
        std::vector<Chunk> mChunks;
        size_t mUsed  = 0;
        size_t mLimit = 0;
    };

} // namespace
