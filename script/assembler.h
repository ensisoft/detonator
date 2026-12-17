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
#include <string>
#include <vector>

#include "script/program.h"

namespace script
{
    // Build programs by hand. This is what the compiler's code generator
    // will use and it is also used by the tests and benchmarks before the
    // compiler exists.
    //
    // Assembler as(program);
    // const auto main = as.BeginFunction("main", 1, 4);
    // const auto loop = as.NewLabel();
    // as.Bind(loop);
    // as.Emit(Op::ADD_F, 0, 0, 1);
    // as.Branch(Op::JLT_F, 0, 2, loop);
    // as.Emit(Op::RET, 0);
    // as.EndFunction();
    class Assembler
    {
    public:
        struct Label {
            uint32_t id = 0;
        };

        explicit Assembler(Program& program) noexcept
          : mProgram(program)
        {}

        // Constants. Returns the index of the constant.
        uint32_t AddConstant(const Slot& slot);
        uint32_t AddConstant(float value)     { return AddConstant(MakeSlot(value)); }
        uint32_t AddConstant(int32_t value)   { return AddConstant(MakeSlot(value)); }
        uint32_t AddConstant(uint32_t value)  { return AddConstant(MakeSlot(value)); }
        uint32_t AddConstant(double value)    { return AddConstant(MakeSlot(value)); }
        // A string constant. The bytes are stored in the program, see Program::AddString.
        uint32_t AddConstant(StringRef text)  { return AddConstant(MakeSlot(text)); }
        uint32_t AddConstant(float x, float y, float z = 0.0f, float w = 0.0f)
        { return AddConstant(MakeSlot(x, y, z, w)); }

        // The source line that the next instructions come from. It is stored with
        // the instructions for the call stack of a runtime error.
        void SetLine(unsigned line)
        { mLine = line; }

        // Begin a new function and return its index in the program. The
        // function index can be used as the target of a CALL instruction,
        // also from within the function itself.
        uint32_t BeginFunction(std::string name, uint16_t num_params, uint16_t num_regs);
        // Set the size of the register frame of the current function. The
        // compiler only knows it when it has seen the whole function.
        void SetNumRegs(unsigned num_regs);
        // Finish the current function. All labels must have been bound
        // and the jumps must reach their targets.
        void EndFunction();
        // The same but a jump that doesn't reach is returned as an error.
        // The function that was being built is discarded on failure.
        bool TryEndFunction(std::string* error);

        Label NewLabel();
        // Bind the label to the next instruction that will be emitted.
        void Bind(Label label);

        void Emit(Op op, unsigned a = 0, unsigned b = 0, unsigned c = 0);
        // Emit an instruction with a 32 bit immediate, e.g. LOADI.
        void EmitImm(Op op, unsigned a, int32_t imm);
        // Emit a branch instruction to a label. The operands a and b are
        // the register operands of the instruction, if any.
        void Branch(Op op, unsigned a, unsigned b, Label label);
        void Branch(Op op, unsigned a, Label label)
        { Branch(op, a, 0, label); }
        void Jump(Label label)
        { Branch(Op::JMP, 0, 0, label); }
    private:
        struct Fixup {
            size_t instruction;
            uint32_t label;
        };
        Program& mProgram;
        std::vector<int64_t> mLabels;
        std::vector<Fixup> mFixups;
        bool mInFunction = false;
        uint32_t mLine = 0;
        void Append(const Instr& instr);
    };

} // namespace
