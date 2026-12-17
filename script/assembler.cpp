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

#include <limits>

#include "base/assert.h"
#include "script/assembler.h"

namespace script
{

uint32_t Assembler::AddConstant(const Slot& slot)
{
    mProgram.constants.push_back(slot);
    return static_cast<uint32_t>(mProgram.constants.size() - 1);
}

uint32_t Assembler::BeginFunction(std::string name, uint16_t num_params, uint16_t num_regs)
{
    ASSERT(!mInFunction);
    Function fn;
    fn.name       = std::move(name);
    fn.num_params = num_params;
    fn.num_regs   = num_regs;
    mProgram.functions.push_back(std::move(fn));
    mLabels.clear();
    mFixups.clear();
    mInFunction = true;
    return static_cast<uint32_t>(mProgram.functions.size() - 1);
}

void Assembler::SetNumRegs(unsigned num_regs)
{
    ASSERT(mInFunction);
    ASSERT(num_regs <= 0xffff);
    mProgram.functions.back().num_regs = static_cast<uint16_t>(num_regs);
}

void Assembler::EndFunction()
{
    std::string error;
    const bool ok = TryEndFunction(&error);
    ASSERT(ok);
}

bool Assembler::TryEndFunction(std::string* error)
{
    ASSERT(mInFunction);
    auto& fn = mProgram.functions.back();

    for (const auto& fixup : mFixups)
    {
        const auto target = mLabels[fixup.label];
        // the label must have been bound
        ASSERT(target >= 0);
        const auto offset = target - static_cast<int64_t>(fixup.instruction) - 1;
        auto& instr = fn.code[fixup.instruction];
        const auto& info = GetOpInfo(instr.GetOp());
        if (info.c == Operand::Jump16)
        {
            if (offset < std::numeric_limits<int16_t>::min() || offset > std::numeric_limits<int16_t>::max())
            {
                if (error)
                    *error = "a conditional jump is too long, the function is too large";
                mProgram.functions.pop_back();
                mLabels.clear();
                mFixups.clear();
                mInFunction = false;
                return false;
            }
            instr.c = static_cast<uint16_t>(static_cast<int16_t>(offset));
        }
        else
        {
            ASSERT(info.b == Operand::Jump32);
            instr.SetImm32(static_cast<int32_t>(offset));
        }
    }
    mLabels.clear();
    mFixups.clear();
    mInFunction = false;
    return true;
}

Assembler::Label Assembler::NewLabel()
{
    ASSERT(mInFunction);
    mLabels.push_back(-1);
    return Label { static_cast<uint32_t>(mLabels.size() - 1) };
}

void Assembler::Bind(Label label)
{
    ASSERT(mInFunction);
    ASSERT(label.id < mLabels.size());
    ASSERT(mLabels[label.id] < 0);
    mLabels[label.id] = static_cast<int64_t>(mProgram.functions.back().code.size());
}

void Assembler::Emit(Op op, unsigned a, unsigned b, unsigned c)
{
    ASSERT(mInFunction);
    ASSERT(a <= 0xffff && b <= 0xffff && c <= 0xffff);
    Instr instr;
    instr.op = static_cast<uint16_t>(op);
    instr.a  = static_cast<uint16_t>(a);
    instr.b  = static_cast<uint16_t>(b);
    instr.c  = static_cast<uint16_t>(c);
    Append(instr);
}

void Assembler::Append(const Instr& instr)
{
    auto& fn = mProgram.functions.back();
    fn.code.push_back(instr);
    fn.lines.push_back(mLine);
}

void Assembler::EmitImm(Op op, unsigned a, int32_t imm)
{
    ASSERT(mInFunction);
    ASSERT(a <= 0xffff);
    Instr instr;
    instr.op = static_cast<uint16_t>(op);
    instr.a  = static_cast<uint16_t>(a);
    instr.SetImm32(imm);
    Append(instr);
}

void Assembler::Branch(Op op, unsigned a, unsigned b, Label label)
{
    ASSERT(mInFunction);
    ASSERT(label.id < mLabels.size());
    const auto& info = GetOpInfo(op);
    // the instruction must be a branch
    ASSERT(info.c == Operand::Jump16 || info.b == Operand::Jump32);

    Fixup fixup;
    fixup.instruction = mProgram.functions.back().code.size();
    fixup.label       = label.id;
    mFixups.push_back(fixup);

    if (info.b == Operand::Jump32)
        Emit(op, a);
    else Emit(op, a, b);
}

} // namespace
