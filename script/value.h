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

#include <cstdint>

namespace script
{
    // The static types of the language. The VM itself never looks at these
    // at run time, registers are untagged. The types exist for the compiler
    // and for describing the native (C++) function signatures.
    enum class Type : uint8_t {
        Void,
        Bool,
        Int,
        Unsigned,
        Float,
        Double,
        Vec2,
        Vec3,
        Vec4,
        Mat2,
        Mat3,
        Mat4,
        String,
        // an object of the host: a value of a class (Foo) or a reference to an object (FooRef), see Usage in
        // native.h. TypeRef::cls tells which. A value lives only for the call, a reference can be in a script variable.
        Object,
        // a type that the script defines (struct). A value of it is a number of consecutive
        // registers, one for each of the slots of its fields. Which struct it is, is known to the compiler only.
        Struct,
        // array<Element, Count>. A value of it is a register with the address of the array in memory (the header
        // and then the elements, see ArrayHeader). The element type and the count are known to the compiler only.
        Array,
        // vector<Element>: a register with the address of the header of a growable array (VectorHeader). The type of
        // the elements is known to the compiler only.
        Vector,
        // dict<Key, Value>: a register with the address of the header (DictHeader). The types are known to the
        // compiler only.
        Dict,
        // An enum that the host bound (Registry::BindEnum). A value is one slot, the number of the C++ enum
        // value, TypeRef::cls tells which enum.
        Enum
    };

    // The name of the type in the language.
    inline const char* TypeName(Type type) noexcept
    {
        switch (type)
        {
            case Type::Void:     return "void";
            case Type::Bool:     return "bool";
            case Type::Int:      return "int";
            case Type::Unsigned: return "unsigned";
            case Type::Float:    return "float";
            case Type::Double:   return "double";
            case Type::Vec2:     return "vec2";
            case Type::Vec3:     return "vec3";
            case Type::Vec4:     return "vec4";
            case Type::Mat2:     return "mat2";
            case Type::Mat3:     return "mat3";
            case Type::Mat4:     return "mat4";
            case Type::String:   return "string";
            case Type::Object:   return "object";
            case Type::Struct:   return "struct";
            case Type::Array:    return "array";
            case Type::Vector:   return "vector";
            case Type::Dict:     return "dict";
            case Type::Enum:     return "enum";
        }
        return "?";
    }

    // The number of registers (slots) that a value of the type occupies. Everything
    // takes one except the matrices: a matrix is N consecutive registers, one for every
    // column, and every column is a vector of N floats (the layout of glm::matN).
    constexpr unsigned SlotCount(Type type) noexcept
    {
        switch (type)
        {
            case Type::Mat2: return 2;
            case Type::Mat3: return 3;
            case Type::Mat4: return 4;
            default: break;
        }
        return 1;
    }

    // The size and the alignment of a value in memory (not in a register): the buffers of the containers and the
    // structs that are in them have the natural layout of the equivalent C++ types, see "The memory form" in DESIGN.md.
    // A struct is worked out by the compiler from its fields.
    struct MemoryLayout {
        uint32_t size = 0;
        uint32_t alignment = 1;
    };

    constexpr bool IsMatrixType(Type type) noexcept
    { return type == Type::Mat2 || type == Type::Mat3 || type == Type::Mat4; }

    // A string: a view of some bytes that someone else owns. A string that
    // is empty has no bytes and a null pointer (the all zero slot is the empty
    // string).
    struct StringRef {
        const char* data;
        uint32_t size;
    };

    // The start of an array in memory: this header, then the elements, one after the other. A register that holds an array holds
    // the address of the header. The size of the header keeps the elements aligned for any type.
    struct ArrayHeader {
        uint32_t count;
        // the size of an element in bytes
        uint32_t stride;
        // kVectorPersistent: the array owns its strings. The number of the layout of the strings is in
        // the high bits, see ContainerLayout.
        uint32_t flags;
        uint32_t reserved;
    };
    constexpr uint32_t kArrayHeaderSize = 16;
    static_assert(sizeof(ArrayHeader) == kArrayHeaderSize);

    // A vector is a header and a buffer of elements in the memory form that is somewhere else, because the buffer
    // grows. A register that holds a vector holds the address of the header, which never moves. The buffer is in
    // the arena until it passes kVectorSpillThreshold, then it is in the shared allocator (Persistent) and the
    // arena has a finalizer that gives it back. The buffer of a script variable is always in the allocator.
    struct VectorHeader {
        uint32_t count;
        // the size of an element in bytes
        uint32_t stride;
        // the number of elements that the buffer has room for
        uint32_t capacity;
        // changed every time the number of elements changes, so that a loop notices
        uint32_t version;
        char* data;
        uint32_t flags;
        // the size of the buffer in bytes, to give it back
        uint32_t bytes;
    };
    constexpr uint32_t kVectorHeaderSize = 32;
    static_assert(sizeof(VectorHeader) == kVectorHeaderSize);
    // The container is a script variable: it keeps its elements from a call to the next. The buffer of a vector
    // is always in the allocator. The container owns the strings that are in its elements (it has copies of them,
    // see intrinsic.h), a container of a call only refers to strings that live as long as the call.
    constexpr uint32_t kVectorPersistent = 1;
    // the buffer is in the allocator, and has to be given back
    constexpr uint32_t kVectorSpilled    = 2;
    // the arena has the finalizer of the vector
    constexpr uint32_t kVectorFinalizer  = 4;
    // A dictionary: the header of a vector (the entries, a key and a value each, in the order that they were
    // added) and a hash table of the numbers of the entries in the same buffer, after the entries. The keys are numbers
    // of 4 bytes. The key is at the start of the entry and the value is at value_offset.
    struct DictHeader {
        VectorHeader base;
        // in the buffer, after the room for the entries
        uint32_t* index;
        // a power of two, at least twice the capacity
        uint32_t index_size;
        uint32_t value_offset;
        uint32_t key_kind;
        uint32_t reserved[3];
    };
    constexpr uint32_t kDictHeaderSize = 64;
    static_assert(sizeof(DictHeader) == kDictHeaderSize);
    constexpr uint32_t kDictKeyInt      = 0;
    constexpr uint32_t kDictKeyUnsigned = 1;
    // The key is a string (a StringRef, 16 bytes, at the start of the entry).
    constexpr uint32_t kDictKeyString   = 2;
    // The instruction that makes a dict has the size of the entry and the kind of the key in one field.
    constexpr uint32_t kDictStrideBits = 14;
    constexpr uint32_t kDictMaxStride  = (1u << kDictStrideBits) - 1;
    constexpr uint32_t kDictNotFound   = 0xffffffffu;

    // The elements of a container that has strings in them: the number of the layout (Program::string_layouts, one
    // more than the index) is in the high bits of the flags. It is 0 when the elements have no strings.
    constexpr uint32_t kContainerLayoutShift = 16;
    inline uint32_t ContainerLayout(uint32_t flags) noexcept
    { return flags >> kContainerLayoutShift; }

    // the buffers that are bigger than this are not in the arena (a call that grows a vector would
    // keep the old buffers until it ends, and the arena keeps only its first chunk when it is reset)
    constexpr size_t kVectorSpillThreshold = 4096;
    // the largest buffer
    constexpr uint64_t kMaxVectorBytes = 0x40000000;

    // The layout in memory of a type that is not a struct.
    inline MemoryLayout MemoryLayoutOf(Type type) noexcept
    {
        switch (type)
        {
            case Type::Bool:     return {1, 1};
            case Type::Int:      return {4, 4};
            case Type::Unsigned: return {4, 4};
            case Type::Enum:     return {4, 4};
            case Type::Float:    return {4, 4};
            case Type::Double:   return {8, 8};
            case Type::Vec2:     return {8, 4};
            case Type::Vec3:     return {12, 4};
            case Type::Vec4:     return {16, 4};
            case Type::Mat2:     return {16, 4};
            case Type::Mat3:     return {36, 4};
            case Type::Mat4:     return {64, 4};
            case Type::String:   return {static_cast<uint32_t>(sizeof(StringRef)), static_cast<uint32_t>(alignof(StringRef))};
            case Type::Object:   return {static_cast<uint32_t>(sizeof(void*)), static_cast<uint32_t>(alignof(void*))};
            case Type::Void:
            case Type::Struct:
            case Type::Array:
            case Type::Vector:
            case Type::Dict:
                break;
        }
        return {0, 1};
    }

    // A reference to an object of the host (a FoobarRef in the scripts) is two pointers, one in the first
    // 8 bytes of the register: the object, and what keeps it valid (see RefControl in ref.h). The object is
    // nil when the pointer is null. The control is null for the objects that outlive the scripts and for nil.
    struct ObjectWords {
        void* p;
        const void* control;
    };

    // A VM register. All registers have the same size so that vectors can
    // be moved and operated on as a unit. The slot is untagged, the static
    // types decide which member is in use.
    //
    // Bool is stored as an int (0 or 1). Vectors store their components in
    // the first N lanes. The unused lanes of a vector are kept at zero by
    // everything that produces a vector so that the lane-wise arithmetic
    // never works on garbage (denormals/NaNs would slow things down).
    //
    // A string is a pointer to the bytes and the length. The bytes are not
    // owned by the value and they are not necessarily terminated. They are in
    // the program (the literals), in the memory of the VM for the temporaries
    // or in the memory of the host. See StringRef.
    union alignas(16) Slot
    {
        int32_t   i;
        uint32_t  u;
        float     f;
        float     v[4];
        double    d;
        void*     p;
        StringRef s;
        ObjectWords r;
    };
    static_assert(sizeof(Slot) == 16);
    static_assert(alignof(Slot) == 16);

    inline void ZeroSlot(Slot& slot) noexcept
    {
        slot.v[0] = 0.0f;
        slot.v[1] = 0.0f;
        slot.v[2] = 0.0f;
        slot.v[3] = 0.0f;
    }

    inline Slot MakeSlot(bool value) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.i = value ? 1 : 0;
        return slot;
    }
    inline Slot MakeSlot(int32_t value) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.i = value;
        return slot;
    }
    inline Slot MakeSlot(uint32_t value) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.u = value;
        return slot;
    }
    inline Slot MakeSlot(double value) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.d = value;
        return slot;
    }
    inline Slot MakeSlot(StringRef value) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.s = value;
        return slot;
    }
    inline Slot MakeSlot(float value) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.f = value;
        return slot;
    }
    inline Slot MakeSlot(float x, float y, float z = 0.0f, float w = 0.0f) noexcept
    {
        Slot slot;
        slot.v[0] = x;
        slot.v[1] = y;
        slot.v[2] = z;
        slot.v[3] = w;
        return slot;
    }
    inline Slot MakeSlot(void* ptr) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.p = ptr;
        return slot;
    }
    // A reference to an object that something keeps valid, see RefControl.
    inline Slot MakeRefSlot(void* ptr, const void* control) noexcept
    {
        Slot slot;
        ZeroSlot(slot);
        slot.r.p       = ptr;
        slot.r.control = control;
        return slot;
    }

} // namespace
