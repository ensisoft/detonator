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

#include <cstdio>
#include <cstring>
#include <vector>

#include "base/assert.h"
#include "script/dict.h"
#include "script/intrinsic.h"
#include "script/native.h"
#include "script/program.h"
#include "script/text.h"

namespace script
{
namespace
{

[[noreturn]]
void IndexError(const char* what, uint32_t index, uint32_t count)
{
    char message[96];
    std::snprintf(message, sizeof(message), "the index %u is out of range, the %s has %u elements",
                  static_cast<unsigned>(index), what, static_cast<unsigned>(count));
    RaiseError(message);
}

const std::vector<char>& BlobOf(const IntrinsicContext& context, uint32_t index)
{
    if (index >= context.program->blobs.size())
        RaiseError("the starting value does not exist");
    return context.program->blobs[index];
}

VectorHeader* AsVector(const Slot& slot) { return static_cast<VectorHeader*>(slot.p); }
DictHeader* AsDict(const Slot& slot)     { return static_cast<DictHeader*>(slot.p); }
ArrayHeader* AsArray(const Slot& slot)   { return static_cast<ArrayHeader*>(slot.p); }

// --- the strings that are in the elements ---
// A container that owns its strings (a script variable) has a copy of each of them in the allocator, the size
// of the string is the size of the memory. The other containers only refer to strings that live as long as
// the call: the constants, the strings of the call and the strings that the variables have (the ones that
// are replaced wait in the graveyard until the call is over).

StringRef ReadString(const char* at)
{
    StringRef string;
    std::memcpy(&string, at, sizeof(string));
    return string;
}

void WriteString(char* at, StringRef string)
{ std::memcpy(at, &string, sizeof(string)); }

const std::vector<uint32_t>* LayoutOf(const IntrinsicContext& context, uint32_t flags)
{
    const auto number = ContainerLayout(flags);
    if (number == 0)
        return nullptr;
    if (number > context.program->string_layouts.size())
        RaiseError("the strings of the elements are not known");
    return &context.program->string_layouts[number - 1];
}

// The layout of a container that owns its strings, or nothing.
const std::vector<uint32_t>* OwnedLayout(const IntrinsicContext& context, uint32_t flags)
{
    if (!(flags & kVectorPersistent))
        return nullptr;
    return LayoutOf(context, flags);
}

// A copy of the text that stays. An empty string has no bytes.
bool CopyOf(StringRef text, StringRef* copy)
{
    *copy = StringRef {nullptr, 0};
    if (text.size == 0)
        return true;
    auto* data = static_cast<char*>(Allocator::Allocate(Allocator::Tag::Persistent, text.size, 1));
    if (!data)
        return false;
    std::memcpy(data, text.data, text.size);
    *copy = StringRef {data, text.size};
    return true;
}

void GiveBack(StringRef string)
{
    if (string.size)
        Allocator::Free(Allocator::Tag::Persistent, const_cast<char*>(string.data), string.size, 1);
}

// The string is not needed by the container but the call can have it in a register.
void Retire(IntrinsicContext& context, StringRef string)
{
    if (string.size)
        context.graveyard->push_back(MemoryBlock::Adopt(Allocator::Tag::Persistent, const_cast<char*>(string.data), string.size, 1));
}

void RetireElements(IntrinsicContext& context, const std::vector<uint32_t>& layout, char* elements, uint32_t count, uint32_t stride)
{
    for (uint32_t i=0; i<count; ++i)
    {
        for (const auto offset : layout)
            Retire(context, ReadString(elements + static_cast<size_t>(i) * stride + offset));
    }
}

// The elements 0 ... count-1 of dst (it has old_count elements, they are replaced) are the bytes of the elements that
// the source gives. When the container owns its strings the strings are copied first, so that when
// there is no memory nothing has changed.
template<typename Source>
void AssignElements(IntrinsicContext& context, const std::vector<uint32_t>* owned, char* dst, uint32_t old_count,
                    uint32_t count, uint32_t stride, Source source)
{
    std::vector<StringRef> copies;
    if (owned)
    {
        copies.reserve(static_cast<size_t>(count) * owned->size());
        for (uint32_t i=0; i<count; ++i)
        {
            const char* from = source(i);
            for (const auto offset : *owned)
            {
                StringRef copy;
                if (!CopyOf(ReadString(from + offset), &copy))
                {
                    for (const auto& made : copies)
                        GiveBack(made);
                    RaiseError("the script used too much memory for the strings of its variables");
                }
                copies.push_back(copy);
            }
        }
        RetireElements(context, *owned, dst, old_count, stride);
    }
    for (uint32_t i=0; i<count; ++i)
        std::memmove(dst + static_cast<size_t>(i) * stride, source(i), stride);
    if (owned)
    {
        size_t n = 0;
        for (uint32_t i=0; i<count; ++i)
        {
            for (const auto offset : *owned)
                WriteString(dst + static_cast<size_t>(i) * stride + offset, copies[n++]);
        }
    }
}

// The string at the place: a container that owns its strings keeps a copy of it.
void StoreString(IntrinsicContext& context, bool owning, char* at, StringRef text)
{
    if (owning)
    {
        StringRef copy;
        if (!CopyOf(text, &copy))
            RaiseError("the script used too much memory for the strings of its variables");
        Retire(context, ReadString(at));
        text = copy;
    }
    WriteString(at, text);
}

void SetStrings(const IntrinsicContext& context, uint32_t* flags, uint32_t layout, uint32_t stride)
{
    if (layout == 0 || layout > context.program->string_layouts.size())
        RaiseError("the strings of the elements are not known");
    for (const auto offset : context.program->string_layouts[layout - 1])
    {
        if (static_cast<uint64_t>(offset) + sizeof(StringRef) > stride)
            RaiseError("a string is outside of the element");
    }
    *flags = (*flags & ((1u << kContainerLayoutShift) - 1)) | (layout << kContainerLayoutShift);
}

void ArrayFill(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* array = AsArray(args[0]);
    const auto& blob = BlobOf(context, args[1].u);
    if (blob.size() != array->stride)
        RaiseError("the starting value does not fit the elements of the array");
    char* elements = reinterpret_cast<char*>(array) + kArrayHeaderSize;
    AssignElements(context, OwnedLayout(context, array->flags), elements, array->count, array->count, array->stride,
                   [&](uint32_t) { return blob.data(); });
}

void ArrayCopy(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* dst = AsArray(args[0]);
    const auto* src = AsArray(args[1]);
    if (dst->count != src->count || dst->stride != src->stride)
        RaiseError("the arrays are not of the same type");
    const char* from = reinterpret_cast<const char*>(src) + kArrayHeaderSize;
    AssignElements(context, OwnedLayout(context, dst->flags), reinterpret_cast<char*>(dst) + kArrayHeaderSize, dst->count, dst->count,
                   dst->stride, [&](uint32_t i) { return from + static_cast<size_t>(i) * src->stride; });
}

// room for one more element, the address of it. The element is zero.
char* AddElement(IntrinsicContext& context, VectorHeader* vec, uint32_t index)
{
    if (vec->count == 0xffffffffu || !VectorReserve(vec, vec->count + 1, context.arena))
        RaiseError("the script used too much memory for the vectors");
    char* element = vec->data + static_cast<size_t>(index) * vec->stride;
    std::memmove(element + vec->stride, element, static_cast<size_t>(vec->count - index) * vec->stride);
    std::memset(element, 0, vec->stride);
    vec->count++;
    vec->version++;
    return element;
}

void VectorAdd(IntrinsicContext& context, Slot* args, Slot* result)
{
    auto* vec = AsVector(args[0]);
    *result = MakeSlot(static_cast<void*>(AddElement(context, vec, vec->count)));
}

void VectorAddDefault(IntrinsicContext& context, Slot* args, Slot* result)
{
    auto* vec = AsVector(args[0]);
    const auto& blob = BlobOf(context, args[1].u);
    if (blob.size() != vec->stride)
        RaiseError("the starting value does not fit the elements of the vector");
    // (the new element has the strings that the blob has, a container that owns its strings has copies of them,
    // made first so that there is nothing to undo)
    const auto* owned = OwnedLayout(context, vec->flags);
    std::vector<StringRef> copies;
    if (owned)
    {
        for (const auto offset : *owned)
        {
            StringRef copy;
            if (!CopyOf(ReadString(blob.data() + offset), &copy))
            {
                for (const auto& made : copies)
                    GiveBack(made);
                RaiseError("the script used too much memory for the strings of its variables");
            }
            copies.push_back(copy);
        }
    }
    char* element = nullptr;
    try
    {
        element = AddElement(context, vec, vec->count);
    }
    catch (...)
    {
        for (const auto& made : copies)
            GiveBack(made);
        throw;
    }
    std::memcpy(element, blob.data(), vec->stride);
    if (owned)
    {
        size_t n = 0;
        for (const auto offset : *owned)
            WriteString(element + offset, copies[n++]);
    }
    *result = MakeSlot(static_cast<void*>(element));
}

void VectorInsert(IntrinsicContext& context, Slot* args, Slot* result)
{
    auto* vec = AsVector(args[0]);
    const uint32_t index = args[1].u;
    if (index > vec->count)
        IndexError("vector", index, vec->count);
    *result = MakeSlot(static_cast<void*>(AddElement(context, vec, index)));
}

void VectorRemove(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* vec = AsVector(args[0]);
    const uint32_t index = args[1].u;
    if (index >= vec->count)
        IndexError("vector", index, vec->count);
    char* element = vec->data + static_cast<size_t>(index) * vec->stride;
    if (const auto* owned = OwnedLayout(context, vec->flags))
        RetireElements(context, *owned, element, 1, vec->stride);
    std::memmove(element, element + vec->stride, static_cast<size_t>(vec->count - index - 1) * vec->stride);
    vec->count--;
    vec->version++;
}

void VectorPop(IntrinsicContext& context, Slot* args, Slot* result)
{
    auto* vec = AsVector(args[0]);
    if (vec->count == 0)
        RaiseError("the vector is empty, there is nothing to take");
    vec->count--;
    vec->version++;
    char* element = vec->data + static_cast<size_t>(vec->count) * vec->stride;
    // the element is still in the buffer until the next one is added (its strings wait in the graveyard)
    if (const auto* owned = OwnedLayout(context, vec->flags))
        RetireElements(context, *owned, element, 1, vec->stride);
    *result = MakeSlot(static_cast<void*>(element));
}

void VectorClear(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* vec = AsVector(args[0]);
    if (const auto* owned = OwnedLayout(context, vec->flags))
    {
        RetireElements(context, *owned, vec->data, vec->count, vec->stride);
        // (the elements keep the bytes, they are not looked at any more)
        if (vec->count)
            std::memset(vec->data, 0, static_cast<size_t>(vec->count) * vec->stride);
    }
    vec->count = 0;
    vec->version++;
}

void VectorCopy(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* dst = AsVector(args[0]);
    const auto* src = AsVector(args[1]);
    if (dst->stride != src->stride)
        RaiseError("the vectors are not of the same type");
    if (dst != src)
    {
        if (!VectorReserve(dst, src->count, context.arena))
            RaiseError("the script used too much memory for the vectors");
        AssignElements(context, OwnedLayout(context, dst->flags), dst->data, dst->count, src->count, src->stride,
                       [&](uint32_t i) { return src->data + static_cast<size_t>(i) * src->stride; });
        dst->count = src->count;
    }
    dst->version++;
}

void DictHas(IntrinsicContext&, Slot* args, Slot* result)
{
    *result = MakeSlot(DictFind(AsDict(args[0]), args[1]) != kDictNotFound);
}

void DictRemove(IntrinsicContext& context, Slot* args, Slot* result)
{
    auto* dict = AsDict(args[0]);
    const uint32_t entry = DictFind(dict, args[1]);
    if (entry != kDictNotFound)
    {
        if (const auto* owned = OwnedLayout(context, dict->base.flags))
            RetireElements(context, *owned, DictEntry(dict, entry), 1, dict->base.stride);
        DictRemoveAt(dict, entry);
    }
    *result = MakeSlot(entry != kDictNotFound);
}

void DictClear(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* dict = AsDict(args[0]);
    if (const auto* owned = OwnedLayout(context, dict->base.flags))
    {
        RetireElements(context, *owned, dict->base.data, dict->base.count, dict->base.stride);
        if (dict->base.count)
            std::memset(dict->base.data, 0, static_cast<size_t>(dict->base.count) * dict->base.stride);
    }
    dict->base.count = 0;
    dict->base.version++;
    if (dict->base.capacity)
        DictRebuild(dict);
}

void DictCopy(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* dst = AsDict(args[0]);
    const auto* src = AsDict(args[1]);
    if (dst->base.stride != src->base.stride || dst->value_offset != src->value_offset || dst->key_kind != src->key_kind)
        RaiseError("the dicts are not of the same type");
    if (dst != src)
    {
        if (!DictReserve(dst, src->base.count, context.arena))
            RaiseError("the script used too much memory for the dicts");
        AssignElements(context, OwnedLayout(context, dst->base.flags), dst->base.data, dst->base.count, src->base.count, src->base.stride,
                       [&](uint32_t i) { return src->base.data + static_cast<size_t>(i) * src->base.stride; });
        dst->base.count = src->base.count;
        if (dst->base.capacity)
            DictRebuild(dst);
    }
    dst->base.version++;
}

void DictSetString(IntrinsicContext& context, Slot* args, Slot* result)
{
    auto* dict = AsDict(args[0]);
    const Slot key = args[1];
    uint32_t entry = DictFind(dict, key);
    if (entry == kDictNotFound)
    {
        // the key is part of the entry, a dict that owns its strings has a copy of it
        Slot stored = key;
        const bool owning = OwnedLayout(context, dict->base.flags) != nullptr;
        if (owning)
        {
            StringRef copy;
            if (!CopyOf(key.s, &copy))
                RaiseError("the script used too much memory for the strings of its variables");
            stored = MakeSlot(copy);
        }
        entry = DictAdd(dict, stored, context.arena);
        if (entry == kDictNotFound)
        {
            if (owning)
                GiveBack(stored.s);
            RaiseError("the script used too much memory for the dicts");
        }
    }
    *result = MakeSlot(static_cast<void*>(DictEntry(dict, entry) + dict->value_offset));
}

void EnumToString(IntrinsicContext& context, Slot* args, Slot* result)
{
    const auto* desc = context.program->registry ? context.program->registry->EnumAt(args[1].u) : nullptr;
    if (!desc)
        RaiseError("the enum is not known");
    const uint32_t bits = args[0].u;
    for (const auto& value : desc->values)
    {
        if (static_cast<uint32_t>(value.value) == bits)
        {
            // (the name is in the registry, it lives as long as the program)
            *result = MakeSlot(StringRef {value.name.data(), static_cast<uint32_t>(value.name.size())});
            return;
        }
    }
    const auto text = desc->name + "(" + std::to_string(args[0].i) + ")";
    const auto copy = context.arena->Copy(text);
    if (copy.size != text.size())
        RaiseError("the script used too much memory for strings");
    *result = MakeSlot(copy);
}

// A text that is made in the arena, from pieces.
class TextBuilder
{
public:
    void Add(const char* text, size_t size)
    { mText.append(text, size); }
    void Add(const StringRef& text)
    { mText.append(text.data ? text.data : "", text.size); }
    void Add(const char* text)
    { mText.append(text); }
    Slot Finish(IntrinsicContext& context)
    {
        const auto copy = context.arena->Copy(mText);
        if (copy.size != mText.size())
            RaiseError("the script used too much memory for strings");
        return MakeSlot(copy);
    }
private:
    std::string mText;
};

void VectorToString(IntrinsicContext& context, Slot* args, Slot* result)
{
    const uint32_t lanes = args[1].u;
    if (lanes < 2 || lanes > 4)
        RaiseError("a vector has 2, 3 or 4 components");
    TextBuilder text;
    text.Add(lanes == 2 ? "vec2(" : lanes == 3 ? "vec3(" : "vec4(");
    for (uint32_t i=0; i<lanes; ++i)
    {
        char buffer[64];
        if (i)
            text.Add(", ");
        text.Add(buffer, FormatReal(buffer, args[0].v[i]));
    }
    text.Add(")");
    *result = text.Finish(context);
}

void ObjectToString(IntrinsicContext& context, Slot* args, Slot* result)
{
    TextBuilder text;
    if (!args[0].p)
        text.Add("nil");
    else
    {
        char buffer[64];
        text.Add(args[1].s);
        text.Add(" ");
        text.Add(buffer, FormatAddress(buffer, args[0].p));
    }
    *result = text.Finish(context);
}

void ContainerToString(IntrinsicContext& context, Slot* args, Slot* result)
{
    // (the count is the first member of the header of an array, a vector and a dict)
    uint32_t count = 0;
    std::memcpy(&count, args[0].p, sizeof(count));
    char buffer[64];
    TextBuilder text;
    text.Add(args[1].s);
    text.Add(": ");
    text.Add(buffer, FormatAddress(buffer, args[0].p));
    text.Add(" (");
    text.Add(buffer, FormatUnsigned(buffer, count));
    text.Add(count == 1 ? " element)" : " elements)");
    *result = text.Finish(context);
}

void ArraySetStrings(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* array = AsArray(args[0]);
    SetStrings(context, &array->flags, args[1].u, array->stride);
}

void VectorSetStrings(IntrinsicContext& context, Slot* args, Slot*)
{
    auto* vec = AsVector(args[0]);
    SetStrings(context, &vec->flags, args[1].u, vec->stride);
}

void ArrayStoreString(IntrinsicContext& context, Slot* args, Slot*)
{
    const auto* array = AsArray(args[1]);
    StoreString(context, (array->flags & kVectorPersistent) != 0, static_cast<char*>(args[0].p) + args[2].u, args[3].s);
}

void VectorStoreString(IntrinsicContext& context, Slot* args, Slot*)
{
    const auto* vec = AsVector(args[1]);
    StoreString(context, (vec->flags & kVectorPersistent) != 0, static_cast<char*>(args[0].p) + args[2].u, args[3].s);
}

} // namespace

void CallIntrinsic(Intrinsic id, IntrinsicContext& context, Slot* args, Slot* result)
{
    switch (id)
    {
        case Intrinsic::ArrayFill:        return ArrayFill(context, args, result);
        case Intrinsic::ArrayCopy:        return ArrayCopy(context, args, result);
        case Intrinsic::VectorAdd:        return VectorAdd(context, args, result);
        case Intrinsic::VectorAddDefault: return VectorAddDefault(context, args, result);
        case Intrinsic::VectorInsert:     return VectorInsert(context, args, result);
        case Intrinsic::VectorRemove:     return VectorRemove(context, args, result);
        case Intrinsic::VectorPop:        return VectorPop(context, args, result);
        case Intrinsic::VectorClear:      return VectorClear(context, args, result);
        case Intrinsic::VectorCopy:       return VectorCopy(context, args, result);
        case Intrinsic::DictHas:          return DictHas(context, args, result);
        case Intrinsic::DictRemove:       return DictRemove(context, args, result);
        case Intrinsic::DictClear:        return DictClear(context, args, result);
        case Intrinsic::DictCopy:         return DictCopy(context, args, result);
        case Intrinsic::ArraySetStrings:  return ArraySetStrings(context, args, result);
        case Intrinsic::VectorSetStrings: return VectorSetStrings(context, args, result);
        case Intrinsic::ArrayStoreString: return ArrayStoreString(context, args, result);
        case Intrinsic::VectorStoreString: return VectorStoreString(context, args, result);
        case Intrinsic::DictSetString:    return DictSetString(context, args, result);
        case Intrinsic::EnumToString:     return EnumToString(context, args, result);
        case Intrinsic::VectorToString:   return VectorToString(context, args, result);
        case Intrinsic::ObjectToString:   return ObjectToString(context, args, result);
        case Intrinsic::ContainerToString: return ContainerToString(context, args, result);
        case Intrinsic::Count:            break;
    }
    BUG("An intrinsic that doesn't exist.");
}

} // namespace
