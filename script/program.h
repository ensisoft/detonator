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
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "script/opcode.h"
#include "script/value.h"

namespace script
{
    class Registry;
    class Property;

    // A fixed size (8 bytes) instruction. See opcode.h for the operand
    // meanings.
    struct Instr {
        uint16_t op = 0;
        uint16_t a  = 0;
        uint16_t b  = 0;
        uint16_t c  = 0;

        Op GetOp() const noexcept
        { return static_cast<Op>(op); }

        // Signed immediates and offsets.
        int16_t GetImm16() const noexcept
        { return static_cast<int16_t>(c); }
        int32_t GetImm32() const noexcept
        { return static_cast<int32_t>(static_cast<uint32_t>(b) | (static_cast<uint32_t>(c) << 16)); }

        void SetImm32(int32_t value) noexcept
        {
            const auto bits = static_cast<uint32_t>(value);
            b = static_cast<uint16_t>(bits & 0xffff);
            c = static_cast<uint16_t>(bits >> 16);
        }
    };
    static_assert(sizeof(Instr) == 8);

    // The types of the parameters and of the return value of a function, for the
    // functions that are called between the scripts.
    struct Signature {
        std::vector<Type> params;
        // The class of the parameters that are objects (nullptr for the others).
        std::vector<const void*> param_classes;
        Type ret = Type::Void;
        const void* ret_class = nullptr;

        bool operator==(const Signature& other) const
        {
            return params == other.params && param_classes == other.param_classes &&
                   ret == other.ret && ret_class == other.ret_class;
        }
        bool operator!=(const Signature& other) const
        { return !(*this == other); }
    };

    // A function of another script that this script calls (import). The VM
    // links it to the function of the other script's VM before it runs.
    struct External {
        // the name that the host knows the other script by
        std::string module;
        std::string function;
        // what the script was compiled against
        Signature signature;
    };

    struct Function {
        std::string name;
        // `export function`: the other scripts can call it. The signature is
        // set for these.
        bool exported = false;
        Signature signature;
        // The script that the function was written in, if it is not the main
        // script (the name that was given to include). For the error messages.
        std::string file;
        // The source line of every instruction (0 when not known).
        std::vector<uint32_t> lines;
        std::vector<Instr> code;
        // Number of parameters. The arguments are in registers 0 ... n-1
        // when the function begins.
        uint16_t num_params = 0;
        // Size of the register frame of the function.
        uint16_t num_regs = 0;
        // The number of registers of the result: one, or the columns of a matrix. The
        // result is in registers 0 ... n-1 when the function returns.
        uint16_t num_results = 1;
    };

    // A compiled script. This is what the VM executes.
    // A struct of the script, as the VM and the host see it. A value has two forms: in registers
    // (the register form, a slot for each field) and in memory, in the buffers of the containers
    // (the memory form, the natural layout of the equivalent C++ struct: the fields in the order of the
    // declaration, each at the next multiple of its own alignment, and the size padded to the largest alignment).
    struct StructType {
        struct Field {
            std::string name;
            Type type = Type::Void;
            // The type of the field in Program::structs when the field is a struct.
            uint32_t struct_index = 0;
            // The first register of the field in a value of the struct.
            uint32_t slot = 0;
            // The offset of the field in memory.
            uint32_t offset = 0;
        };
        std::string name;
        std::vector<Field> fields;
        // The number of the registers of a value.
        uint32_t slots = 0;
        // The size and the alignment in memory.
        uint32_t size = 0;
        uint32_t alignment = 1;
    };

    struct Program {
        Program() = default;
        // The string constants point into the program's own string storage, so a
        // program is moved but not copied.
        Program(Program&&) = default;
        Program& operator=(Program&&) = default;
        Program(const Program&) = delete;
        Program& operator=(const Program&) = delete;

        // The name of the script, for the error messages.
        std::string name;
        std::vector<Function> functions;
        std::vector<External> externals;
        // Blocks of bytes that the code copies to memory, for example the starting value of the
        // elements of an array (in the memory form).
        std::vector<std::vector<char>> blobs;
        // The storage of the script variables that are not in the slots: the arrays. They are in one block
        // of this many bytes, and each of them starts with its header, which the VM sets.
        uint32_t global_bytes = 0;
        struct GlobalArray {
            uint32_t offset = 0;
            uint32_t count  = 0;
            uint32_t stride = 0;
            // the strings in the elements (the index in string_layouts + 1), 0 if there are none
            uint32_t layout = 0;
        };
        std::vector<GlobalArray> global_arrays;
        // The vectors that are script variables: only the header is in the block (kVectorHeaderSize bytes).
        struct GlobalVector {
            uint32_t offset = 0;
            uint32_t stride = 0;
            uint32_t layout = 0;
        };
        std::vector<GlobalVector> global_vectors;
        // The dicts that are script variables: the header is in the block (kDictHeaderSize bytes). The size of the
        // entry and the kind of the key are the ones of the instruction that makes a dict.
        struct GlobalDict {
            uint32_t offset = 0;
            uint32_t stride = 0;
            uint32_t value_offset = 0;
            uint32_t key_kind = 0;
            uint32_t layout = 0;
        };
        std::vector<GlobalDict> global_dicts;
        // Where the strings are in an element of a container (the offsets from the start of the element, one for
        // each string, also in the structs). Every container that has strings in its elements has one of them, the
        // operations that don't know the type of the elements go through the strings with it.
        std::vector<std::vector<uint32_t>> string_layouts;
        // The structs that the script declares, and the ones of the scripts that it includes.
        std::vector<StructType> structs;
        std::vector<Slot> constants;
        // The string literals of the program. The string constants refer to
        // them. (A deque doesn't move its elements.)
        std::deque<std::string> strings;
        // The native functions that the program can call. The program only
        // refers to the natives by their index in the registry so the
        // registry must be the same one that was used to produce the program
        // and it must outlive the program.
        const Registry* registry = nullptr;
        // The properties of the object that the script runs for that the code uses (Op::CALL_PROP). The
        // program keeps them alive, they are the host's code and data for the access.
        std::vector<std::shared_ptr<Property>> properties;
        // The number of script variables. They are stored in the VM and
        // they are zero until the initializer has been run.
        uint32_t num_globals = 0;
        // The script variables that hold a reference to an object (FoobarRef), with the class
        // that the reference is for (Foobar). The VM clears the ones that refer to an object that is gone, and
        // keeps the objects that it owns for the references.
        struct RefGlobal {
            uint32_t index = 0;
            const void* cls = nullptr;
        };
        std::vector<RefGlobal> ref_globals;
        // The function that sets the initial values of the script variables.
        bool has_init = false;
        uint32_t init_function = 0;

        // Store a string and return a reference to the bytes.
        StringRef AddString(std::string_view text)
        {
            if (text.empty())
                return StringRef {nullptr, 0};
            strings.emplace_back(text);
            return StringRef {strings.back().data(), static_cast<uint32_t>(strings.back().size())};
        }

        // Find a function by name. Returns false if no such function.
        bool FindFunction(const std::string& name, uint32_t* index) const
        {
            for (size_t i=0; i<functions.size(); ++i)
            {
                if (functions[i].name == name)
                {
                    *index = static_cast<uint32_t>(i);
                    return true;
                }
            }
            return false;
        }
    };

    // Produce a human readable listing of the program.
    std::string Disassemble(const Program& program);

} // namespace
