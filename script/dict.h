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

#include "script/vector.h"

namespace script
{
    // The dict keeps the entries in the order that they were added (the loop goes through them in that
    // order, so it is the same every time) and finds a key with a hash table that has the numbers of the
    // entries: open addressing, linear probing, at least twice as many places as entries so it is never full.
    // Removing an entry moves the entries after it down and makes the table again, it takes time that is
    // proportional to the number of the entries.

    constexpr uint32_t kDictEmpty = 0xffffffffu;

    inline uint32_t DictHash(uint32_t key) noexcept
    {
        uint32_t h = key * 2654435761u;
        return h ^ (h >> 15);
    }

    // FNV-1a
    inline uint32_t DictHashBytes(const char* data, uint32_t size) noexcept
    {
        uint32_t h = 2166136261u;
        for (uint32_t i=0; i<size; ++i)
        {
            h ^= static_cast<unsigned char>(data[i]);
            h *= 16777619u;
        }
        return h;
    }

    inline uint32_t DictHashKey(const DictHeader* dict, const Slot& key) noexcept
    {
        if (dict->key_kind == kDictKeyString)
            return DictHashBytes(key.s.data, key.s.size);
        return DictHash(key.u);
    }

    inline char* DictEntry(const DictHeader* dict, uint32_t index) noexcept
    { return dict->base.data + static_cast<size_t>(index) * dict->base.stride; }

    // The key of the entry as a slot.
    inline Slot DictKeyOf(const DictHeader* dict, uint32_t index) noexcept
    {
        Slot key;
        ZeroSlot(key);
        if (dict->key_kind == kDictKeyString)
            std::memcpy(&key.s, DictEntry(dict, index), sizeof(StringRef));
        else std::memcpy(&key.u, DictEntry(dict, index), sizeof(uint32_t));
        return key;
    }

    inline bool DictKeysEqual(const DictHeader* dict, const Slot& a, const Slot& b) noexcept
    {
        if (dict->key_kind == kDictKeyString)
            return a.s.size == b.s.size && (a.s.size == 0 || std::memcmp(a.s.data, b.s.data, a.s.size) == 0);
        return a.u == b.u;
    }

    // The table is made again from the entries.
    inline void DictRebuild(DictHeader* dict) noexcept
    {
        std::memset(dict->index, 0xff, static_cast<size_t>(dict->index_size) * sizeof(uint32_t));
        const uint32_t mask = dict->index_size - 1;
        for (uint32_t i=0; i<dict->base.count; ++i)
        {
            uint32_t slot = DictHashKey(dict, DictKeyOf(dict, i)) & mask;
            while (dict->index[slot] != kDictEmpty)
                slot = (slot + 1) & mask;
            dict->index[slot] = i;
        }
    }

    // The number of the entry that has the key, or kDictNotFound.
    inline uint32_t DictFind(const DictHeader* dict, const Slot& key) noexcept
    {
        if (dict->base.count == 0)
            return kDictNotFound;
        const uint32_t mask = dict->index_size - 1;
        uint32_t slot = DictHashKey(dict, key) & mask;
        for (;;)
        {
            const uint32_t entry = dict->index[slot];
            if (entry == kDictEmpty)
                return kDictNotFound;
            if (DictKeysEqual(dict, DictKeyOf(dict, entry), key))
                return entry;
            slot = (slot + 1) & mask;
        }
    }

    // Room for at least the number of entries. Returns false when there is no memory: the dict is as it was.
    inline bool DictReserve(DictHeader* dict, uint32_t needed, Arena* arena)
    {
        auto& base = dict->base;
        if (needed <= base.capacity)
            return true;
        const auto bytes_for = [&](uint64_t capacity, uint32_t* index_size) {
            uint64_t size = 8;
            while (size < capacity * 2)
                size *= 2;
            *index_size = static_cast<uint32_t>(size);
            return capacity * base.stride + size * sizeof(uint32_t);
        };
        uint64_t capacity = GrownCapacity(base.capacity, needed);
        uint32_t index_size = 0;
        uint64_t bytes = bytes_for(capacity, &index_size);
        if (bytes > kMaxVectorBytes)
        {
            capacity = needed;
            bytes = bytes_for(capacity, &index_size);
        }
        if (bytes > kMaxVectorBytes)
            return false;
        const auto buffer = ContainerAllocate(&base, bytes, arena);
        if (!buffer.data)
            return false;
        if (base.count)
            std::memcpy(buffer.data, base.data, static_cast<size_t>(base.count) * base.stride);
        ContainerAdopt(&base, buffer, bytes);
        base.capacity    = static_cast<uint32_t>(capacity);
        dict->index_size = index_size;
        dict->index      = reinterpret_cast<uint32_t*>(buffer.data + capacity * base.stride);
        DictRebuild(dict);
        return true;
    }

    // Add an entry that has the key and a value that is zero. Returns its number, or kDictNotFound when there is
    // no memory. The key must not be in the dict.
    inline uint32_t DictAdd(DictHeader* dict, const Slot& key, Arena* arena)
    {
        auto& base = dict->base;
        if (base.count == 0xfffffffeu || !DictReserve(dict, base.count + 1, arena))
            return kDictNotFound;
        const uint32_t number = base.count;
        char* entry = DictEntry(dict, number);
        std::memset(entry, 0, base.stride);
        if (dict->key_kind == kDictKeyString)
            std::memcpy(entry, &key.s, sizeof(StringRef));
        else std::memcpy(entry, &key.u, sizeof(uint32_t));
        const uint32_t mask = dict->index_size - 1;
        uint32_t slot = DictHashKey(dict, key) & mask;
        while (dict->index[slot] != kDictEmpty)
            slot = (slot + 1) & mask;
        dict->index[slot] = number;
        base.count++;
        base.version++;
        return number;
    }

    // Remove the entry, the ones after it come one place down.
    inline void DictRemoveAt(DictHeader* dict, uint32_t number) noexcept
    {
        auto& base = dict->base;
        char* entry = DictEntry(dict, number);
        std::memmove(entry, entry + base.stride, static_cast<size_t>(base.count - number - 1) * base.stride);
        base.count--;
        base.version++;
        DictRebuild(dict);
    }

} // namespace
