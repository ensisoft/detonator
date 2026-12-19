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
#include <vector>

#include "script/allocator.h"
#include "script/value.h"

namespace script
{
    class Arena;
    struct Program;

    // The operations of the containers that don't work on a typed value in a register: they get the address of
    // the header of an array, a vector or a dict and work with what is in the header (the size of an element, the
    // flags, what the elements have in them). They are called with the instruction CALL_INTRINSIC, and
    // the functions are in the VM. Adding one doesn't change the instruction set.
    //
    // The arguments are in the registers from the argument base, in the order that is written here, the
    // result is in the register of the instruction. An intrinsic reads all of its arguments before it writes the result.
    enum class Intrinsic : uint16_t {
        // (array, blob) every element of the array is the bytes of the block of the program
        ArrayFill,
        // (dst, src) the elements of the array
        ArrayCopy,
        // (vector) -> the address of a new zero element at the end
        VectorAdd,
        // (vector, blob) -> the address of a new element that has the bytes of the block
        VectorAddDefault,
        // (vector, index) -> the address of a new zero element at the index (the count is allowed)
        VectorInsert,
        // (vector, index)
        VectorRemove,
        // (vector) -> the address of the element that was the last one
        VectorPop,
        // (vector)
        VectorClear,
        // (dst, src)
        VectorCopy,
        // (dict, key) -> bool
        DictHas,
        // (dict, key) -> bool, was it there
        DictRemove,
        // (dict)
        DictClear,
        // (dst, src)
        DictCopy,
        // (array, layout) the elements of the array have strings: the number is the one of Program::string_layouts + 1
        ArraySetStrings,
        // (vector or dict, layout)
        VectorSetStrings,
        // (address, array, offset, string) The string is stored at the address + the offset, which is in an element of the array. An
        // array that owns its strings keeps a copy of it, and the string that was there is retired.
        ArrayStoreString,
        // (address, vector or dict, offset, string)
        VectorStoreString,
        // (dict, key) -> the address of the value of the string key, the entry is made if there is none. A dict
        // that owns its strings keeps a copy of the key.
        DictSetString,
        // (value, enum) -> the name of the value of the enum (the number of the enum in the registry), or "Name(7)"
        // for a number that is not one of its values.
        EnumToString,
        // (vector, lanes) -> "vec3(1.0, 2.0, 3.5)"
        VectorToString,
        // (object, name of the class) -> "Entity 0x55d0c0a0", or "nil"
        ObjectToString,
        // (container, the type as text) -> "vector<int>: 0x55d0c0a0 (3 elements)"
        ContainerToString,
        Count
    };

    struct IntrinsicInfo {
        const char* name;
        // the number of the registers of the arguments
        uint8_t args;
    };

    inline constexpr IntrinsicInfo kIntrinsics[] = {
        {"ArrayFill",        2},
        {"ArrayCopy",        2},
        {"VectorAdd",        1},
        {"VectorAddDefault", 2},
        {"VectorInsert",     2},
        {"VectorRemove",     2},
        {"VectorPop",        1},
        {"VectorClear",      1},
        {"VectorCopy",       2},
        {"DictHas",          2},
        {"DictRemove",       2},
        {"DictClear",        1},
        {"DictCopy",         2},
        {"ArraySetStrings",  2},
        {"VectorSetStrings", 2},
        {"ArrayStoreString", 4},
        {"VectorStoreString", 4},
        {"DictSetString",    2},
        {"EnumToString",     2},
        {"VectorToString",   2},
        {"ObjectToString",   2},
        {"ContainerToString", 2},
    };
    static_assert(sizeof(kIntrinsics) / sizeof(kIntrinsics[0]) == static_cast<size_t>(Intrinsic::Count));

    constexpr unsigned kMaxIntrinsicArgs = 4;

    // What an intrinsic can reach.
    struct IntrinsicContext {
        Arena* arena = nullptr;
        const Program* program = nullptr;
        // The memory of the strings that a container let go. A register of the call can still have the string, so it is
        // given back when the next call begins.
        std::vector<MemoryBlock>* graveyard = nullptr;
    };

    // Run the intrinsic. A mistake of the script is a RuntimeError (see native.h), the VM makes a script error of it.
    void CallIntrinsic(Intrinsic id, IntrinsicContext& context, Slot* args, Slot* result);

} // namespace
