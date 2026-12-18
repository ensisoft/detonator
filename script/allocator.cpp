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

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>

#include "base/assert.h"
#include "script/allocator.h"

namespace script
{
namespace {

void* DefaultAllocate(size_t size, size_t alignment)
{
    if (alignment <= alignof(std::max_align_t))
        return std::malloc(size);
    return ::operator new(size, std::align_val_t(alignment), std::nothrow);
}

void DefaultRelease(void* ptr, size_t, size_t alignment)
{
    if (alignment <= alignof(std::max_align_t))
        std::free(ptr);
    else ::operator delete(ptr, std::align_val_t(alignment));
}

struct TagState {
    std::atomic<size_t> in_use {0};
    std::atomic<size_t> high_water {0};
    std::atomic<size_t> count {0};
    std::atomic<size_t> limit {0};
};

TagState g_tags[Allocator::kNumTags];
Allocator::Backend g_backend {&DefaultAllocate, &DefaultRelease};

TagState& StateOf(Allocator::Tag tag)
{
    const auto index = static_cast<size_t>(tag);
    ASSERT(index < Allocator::kNumTags);
    return g_tags[index];
}

} // namespace

void* Allocator::Allocate(Tag tag, size_t size, size_t alignment)
{
    if (size == 0)
        return nullptr;

    auto& state = StateOf(tag);
    // Count the bytes first, and take them back if the allocation is not
    // possible. That way two threads can't both slip under the limit.
    const auto before = state.in_use.fetch_add(size, std::memory_order_relaxed);
    const auto limit  = state.limit.load(std::memory_order_relaxed);
    if (limit && before + size > limit)
    {
        state.in_use.fetch_sub(size, std::memory_order_relaxed);
        return nullptr;
    }
    void* ptr = g_backend.allocate(size, alignment);
    if (!ptr)
    {
        state.in_use.fetch_sub(size, std::memory_order_relaxed);
        return nullptr;
    }
    state.count.fetch_add(1, std::memory_order_relaxed);

    const auto now = before + size;
    auto high = state.high_water.load(std::memory_order_relaxed);
    while (now > high && !state.high_water.compare_exchange_weak(high, now, std::memory_order_relaxed))
    {}
    return ptr;
}

void Allocator::Free(Tag tag, void* ptr, size_t size, size_t alignment)
{
    if (!ptr)
        return;
    auto& state = StateOf(tag);
    g_backend.release(ptr, size, alignment);
    ASSERT(state.in_use.load(std::memory_order_relaxed) >= size);
    state.in_use.fetch_sub(size, std::memory_order_relaxed);
    state.count.fetch_sub(1, std::memory_order_relaxed);
}

Allocator::Stats Allocator::GetStats(Tag tag)
{
    const auto& state = StateOf(tag);
    Stats stats;
    stats.in_use     = state.in_use.load(std::memory_order_relaxed);
    stats.high_water = state.high_water.load(std::memory_order_relaxed);
    stats.count      = state.count.load(std::memory_order_relaxed);
    stats.limit      = state.limit.load(std::memory_order_relaxed);
    return stats;
}

void Allocator::ResetHighWater(Tag tag)
{
    auto& state = StateOf(tag);
    state.high_water.store(state.in_use.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

size_t Allocator::GetTotalInUse()
{
    size_t total = 0;
    for (const auto& state : g_tags)
        total += state.in_use.load(std::memory_order_relaxed);
    return total;
}

void Allocator::SetLimit(Tag tag, size_t bytes)
{
    StateOf(tag).limit.store(bytes, std::memory_order_relaxed);
}

void Allocator::SetBackend(const Backend& backend)
{
    ASSERT(backend.allocate && backend.release);
    // the memory must be given back to the allocator that it came from
    ASSERT(GetTotalInUse() == 0);
    g_backend = backend;
}

void Allocator::ResetBackend()
{
    ASSERT(GetTotalInUse() == 0);
    g_backend = Backend {&DefaultAllocate, &DefaultRelease};
}

const char* Allocator::TagName(Tag tag)
{
    switch (tag)
    {
        case Tag::Arena:      return "arena";
        case Tag::Persistent: return "persistent";
    }
    return "?";
}

std::string Allocator::Report()
{
    std::string out;
    for (size_t i=0; i<kNumTags; ++i)
    {
        const auto tag   = static_cast<Tag>(i);
        const auto stats = GetStats(tag);
        char line[160];
        std::snprintf(line, sizeof(line), "%s: %zu bytes in %zu blocks, at most %zu, limit %zu\n",
                      TagName(tag), stats.in_use, stats.count, stats.high_water, stats.limit);
        out += line;
    }
    return out;
}

} // namespace
