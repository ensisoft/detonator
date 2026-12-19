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
#include <initializer_list>
#include <string>

#include "script/assembler.h"
#include "script/intrinsic.h"
#include "script/lexer.h"
#include "script/value.h"

// What the compiler and the code that generates the methods of the types share. Not for the users of the
// compiler. The compiler (compiler.cpp) checks the arguments of a method and evaluates them, the function
// of the method (a table for each type of container, compiler_array.cpp, compiler_vector.cpp and
// compiler_dict.cpp) turns the registers into instructions. It only gets the EmitContext, the part of the
// compiler that is for that.
namespace script::detail
{
    // The static type of a value. Objects also have the class they are
    // an instance of. A struct, an array, a vector and a dict have the description that the compiler made.
    struct TypeRef {
        Type type = Type::Void;
        const void* cls = nullptr;

        bool operator==(const TypeRef& other) const
        { return type == other.type && cls == other.cls; }
        bool operator!=(const TypeRef& other) const
        { return !(*this == other); }
    };

    // The result of compiling an expression. It's either a constant that is not
    // in any register yet, or it's in a register. The register can be the
    // register of a local variable, such values must not be modified.
    struct Value {
        TypeRef type;
        bool is_const = false;
        Slot constant{};
        uint16_t reg = 0;

        // A number that is written in the script has no type of its own until the
        // context wants one: an integer is an int or an unsigned, a float is a
        // float or a double. The arithmetic of such constants is exact. The type
        // is what the constant is when the context doesn't ask for anything and the
        // constant slot is the value as that type. An integer that is too large for
        // an int is an unsigned.
        bool untyped = false;
        bool untyped_float = false;
        int64_t ival = 0;
        double dval = 0.0;
    };

    inline Value ValueInRegister(TypeRef type, uint16_t reg)
    {
        Value value;
        value.type = type;
        value.reg  = reg;
        return value;
    }

    inline Value ConstantValue(Type type, const Slot& slot)
    {
        Value value;
        value.type.type = type;
        value.is_const  = true;
        value.constant  = slot;
        return value;
    }

    // array<Element, Count>. The arrays with the same element and the same number are the same type, one ArrayInfo for both.
    struct ArrayInfo {
        TypeRef element;
        unsigned count  = 0;
        // the size of an element in memory
        unsigned stride = 0;
    };

    // vector<Element>: the same element is the same type, one VectorInfo for all the uses.
    struct VectorInfo {
        TypeRef element;
        // the size of an element in memory
        unsigned stride = 0;
    };

    // dict<Key, Value>
    struct DictInfo {
        TypeRef key;
        TypeRef value;
        // an entry is the key and then the value, as they are in memory
        unsigned stride = 0;
        unsigned value_offset = 0;
        unsigned key_kind = 0;
    };

    // An argument of an intrinsic: a register or a number.
    struct IArg {
        bool imm = false;
        int32_t value = 0;
        static IArg R(uint16_t reg) { return IArg{false, reg}; }
        static IArg I(int32_t number) { return IArg{true, number}; }
    };

    // The container that an element is in. A string that is stored in the element belongs to the container: it
    // keeps a copy of it when it is a script variable.
    struct Owner {
        int reg = -1;
        bool array = false;
    };

    // A place in the memory of an array: the register that has the address, and the distance from it.
    struct MemPath {
        uint16_t reg = 0;
        unsigned offset = 0;
        TypeRef type;
        // The address of an element of a vector is worked out as late as possible, after the value
        // that is stored is computed (it can change the vector and move its buffer).
        bool pending = false;
        // a dict: the key is in the register, not the index
        bool dict = false;
        // the keys of the dict are strings
        bool string_key = false;
        // the whole value of an element, not a field of it
        bool whole = true;
        uint16_t vec = 0;
        uint16_t index = 0;
        // the container
        Owner owner;
    };

    // The services of the compiler that the code of the methods uses. The registers: the compiler gives out the
    // registers of the frame from the first free one (NextReg) upwards, a value that has to stay lives
    // below it.
    class EmitContext
    {
    public:
        virtual ~EmitContext() = default;

        virtual Assembler& Asm() = 0;
        virtual uint16_t Alloc() = 0;
        virtual void NoteReg(unsigned count) = 0;
        virtual uint16_t NextReg() const = 0;
        virtual void SetNextReg(uint16_t reg) = 0;
        // The register for the result of an operation that has used the registers from the mark upwards: the one that the
        // caller wants (the hint, when it is not -1) or the mark.
        virtual uint16_t FinishDest(int hint, uint16_t mark) = 0;
        virtual uint16_t FinishDestN(int hint, uint16_t mark, unsigned width) = 0;
        // The number of the registers that a value of the type takes.
        virtual unsigned Slots(const TypeRef& type) const = 0;
        // Does a new value of the type start with something else than zero?
        virtual bool HasDefaults(const TypeRef& type) const = 0;
        // The number of the block of bytes that has the starting value of an element (a struct that has defaults).
        virtual uint32_t DefaultBlobOf(const TypeRef& element) = 0;
        // Call an intrinsic. The result is in the register dest (-1: there is none).
        virtual void EmitIntrinsic(Intrinsic id, int dest, std::initializer_list<IArg> args) = 0;
        // A value of the type from memory and to memory, the address is in a register.
        virtual void EmitLoadMem(const TypeRef& type, uint16_t dest, uint16_t addr, unsigned offset) = 0;
        virtual void EmitStoreMem(const TypeRef& type, uint16_t addr, unsigned offset, uint16_t src, const Owner& owner) = 0;
        virtual void EmitMoveN(uint16_t dest, uint16_t src, unsigned count) = 0;
        // The value at the place, in registers.
        virtual Value LoadElement(const MemPath& path, int hint, uint16_t mark) = 0;
        // The line of the script that the instructions that come next belong to.
        virtual void SetLocation(SourceLoc loc) = 0;
        [[noreturn]]
        virtual void Fail(SourceLoc loc, const std::string& message) = 0;
    };

    // What an argument of a method is. The compiler checks that it has the right type and gives its register.
    enum class ParamKind {
        // an unsigned
        Index,
        // the type of the keys of a dict
        Key,
        // the type of the elements of an array or a vector, the values of a dict
        Element
    };

    struct ParamDesc {
        ParamKind kind;
        // what the argument is, for the error when it has the wrong type: "the index of the element"
        const char* what;
    };

    inline constexpr unsigned kMaxMethodArgs = 3;

    // A method that is called. The arguments are checked and evaluated, they are in registers.
    struct MethodCall {
        TypeRef self_type;
        // the register of the container
        uint16_t self = 0;
        unsigned num_args = 0;
        uint16_t args[kMaxMethodArgs] = {};
        // where the caller wants the result (-1: anywhere), and the first free register when the call began
        int hint = -1;
        uint16_t mark = 0;
        SourceLoc loc;
    };

    struct MethodDesc {
        const char* name;
        // how it is called, for the errors: "Insert(index, value)"
        const char* usage;
        // the number of the arguments, the least and the most
        unsigned min_args;
        unsigned max_args;
        ParamDesc params[kMaxMethodArgs];
        // The code of the method. The result is the value of the call, a Value that has no type if there is none.
        Value (*emit)(EmitContext& context, const MethodCall& call);
    };

    // The methods of a type of container.
    struct MethodTable {
        // for the errors: "a vector"
        const char* noun;
        const MethodDesc* methods;
        size_t count;
        // A message for a name that is wrong in a way that is known (a method that the type doesn't have but another one does), or nullptr.
        const char* (*hint)(const std::string& name);
    };

    const MethodTable& ArrayMethods();
    const MethodTable& VectorMethods();
    const MethodTable& DictMethods();

} // namespace
