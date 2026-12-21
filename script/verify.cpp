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

#include <cstdarg>
#include <cstdio>

#include "script/intrinsic.h"
#include "script/native.h"
#include "script/opcode.h"
#include "script/property.h"
#include "script/verify.h"

namespace script
{
namespace {

class Verifier
{
public:
    explicit Verifier(const Program& program, std::string* error)
      : mProgram(program)
      , mError(error)
    {}

    bool Run()
    {
        if (mProgram.has_init)
        {
            if (mProgram.init_function >= mProgram.functions.size())
                return Fail("the initializer function does not exist");
            if (mProgram.functions[mProgram.init_function].num_params != 0)
                return Fail("the initializer function must not have parameters");
        }
        for (const auto& layout : mProgram.string_layouts)
        {
            for (const auto offset : layout)
            {
                if (offset % alignof(StringRef) != 0)
                    return Fail("a string in the elements of a container is not aligned");
            }
        }
        for (const auto& array : mProgram.global_arrays)
        {
            if (!VerifyLayout(array.layout, array.stride))
                return false;
            const uint64_t end = static_cast<uint64_t>(array.offset) + kArrayHeaderSize + static_cast<uint64_t>(array.count) * array.stride;
            if (array.offset % 16 != 0 || end > mProgram.global_bytes)
                return Fail("an array of the script variables is outside of their storage");
        }
        for (const auto& vec : mProgram.global_vectors)
        {
            if (!VerifyLayout(vec.layout, vec.stride))
                return false;
            const uint64_t end = static_cast<uint64_t>(vec.offset) + kVectorHeaderSize;
            if (vec.offset % 16 != 0 || end > mProgram.global_bytes)
                return Fail("a vector of the script variables is outside of their storage");
        }
        for (const auto& dict : mProgram.global_dicts)
        {
            if (!VerifyLayout(dict.layout, dict.stride))
                return false;
            const uint64_t end = static_cast<uint64_t>(dict.offset) + kDictHeaderSize;
            if (dict.offset % 16 != 0 || end > mProgram.global_bytes)
                return Fail("a dict of the script variables is outside of their storage");
            if (dict.stride == 0 || dict.stride > kDictMaxStride || dict.value_offset >= dict.stride || dict.key_kind > kDictKeyString ||
                dict.value_offset < (dict.key_kind == kDictKeyString ? sizeof(StringRef) : sizeof(uint32_t)))
                return Fail("a dict of the script variables has an entry that is not valid");
        }
        for (mFunc=0; mFunc<mProgram.functions.size(); ++mFunc)
        {
            if (!VerifyFunction(mProgram.functions[mFunc]))
                return false;
        }
        return true;
    }
private:
    bool VerifyFunction(const Function& fn)
    {
        mIndex = 0;
        if (fn.code.empty())
            return Fail("function has no code");
        if (fn.num_params > fn.num_regs)
            return Fail("function has more parameters than registers");

        for (mIndex=0; mIndex<fn.code.size(); ++mIndex)
        {
            const auto& instr = fn.code[mIndex];
            if (!IsValidOp(instr.op))
                return Fail("invalid opcode");

            const auto& info = GetOpInfo(instr.GetOp());
            if (!VerifyOperand(fn, instr, info.a, instr.a, "a"))
                return false;
            if (!VerifyOperand(fn, instr, info.b, instr.b, "b"))
                return false;
            // Imm32 and Jump32 use both fields b and c
            if (info.b == Operand::Imm32 || info.b == Operand::Jump32)
            {
                if (info.c != Operand::None)
                    return Fail("bad instruction table, operand c must be None for a 32 bit operand");
            }
            else if (!VerifyOperand(fn, instr, info.c, instr.c, "c"))
                return false;

            if (!VerifyCall(fn, instr))
                return false;
            if (instr.GetOp() == Op::ARR_GADDR && !VerifyGlobalArray(instr.GetImm32()))
                return false;
            if (instr.GetOp() == Op::DICT_NEW)
            {
                const uint32_t stride = instr.b & kDictMaxStride;
                const uint32_t kind   = instr.b >> kDictStrideBits;
                const uint32_t key_size = kind == kDictKeyString ? sizeof(StringRef) : sizeof(uint32_t);
                if (stride == 0 || instr.c < key_size || instr.c >= stride || kind > kDictKeyString)
                    return Fail("the entry of the dict is not valid");
            }
        }
        if (!IsTerminator(fn.code.back().GetOp()))
            return Fail("function can run off its end (last instruction must be RET, RET0 or JMP)");
        return true;
    }

    bool VerifyOperand(const Function& fn, const Instr& instr, Operand kind, uint16_t value, const char* name)
    {
        switch (kind)
        {
            case Operand::None:
                if (value != 0)
                    return Fail("unused operand %s is not zero", name);
                break;
            case Operand::Reg:
                if (value >= fn.num_regs)
                    return Fail("operand %s register r%u is out of range", name, value);
                break;
            case Operand::Reg2:
                if (value + 2u > fn.num_regs)
                    return Fail("operand %s registers r%u..r%u are out of range", name, value, value+1u);
                break;
            case Operand::Reg3:
                if (value + 3u > fn.num_regs)
                    return Fail("operand %s registers r%u..r%u are out of range", name, value, value+2u);
                break;
            case Operand::Reg4:
                if (value + 4u > fn.num_regs)
                    return Fail("operand %s registers r%u..r%u are out of range", name, value, value+3u);
                break;
            case Operand::Const:
                if (value >= mProgram.constants.size())
                    return Fail("operand %s constant k%u does not exist", name, value);
                break;
            case Operand::Imm16:
            case Operand::Imm32:
                break;
            case Operand::Lane:
                if (value >= 4)
                    return Fail("operand %s lane %u is out of range", name, value);
                break;
            case Operand::Func:
                if (value >= mProgram.functions.size())
                    return Fail("operand %s function %u does not exist", name, value);
                break;
            case Operand::Global:
                if (value >= mProgram.num_globals)
                    return Fail("operand %s script variable %u does not exist", name, value);
                break;
            case Operand::Blob:
                if (value >= mProgram.blobs.size())
                    return Fail("operand %s block of bytes %u does not exist", name, value);
                break;
            case Operand::External:
                if (value >= mProgram.externals.size())
                    return Fail("operand %s imported function %u does not exist", name, value);
                break;
            case Operand::HostGlobal:
                if (!mProgram.registry || value >= mProgram.registry->GlobalCount())
                    return Fail("operand %s host global %u does not exist", name, value);
                break;
            case Operand::Native:
                if (!mProgram.registry || value >= mProgram.registry->Count())
                    return Fail("operand %s native function %u does not exist", name, value);
                break;
            case Operand::Property:
                if ((value >> 1) >= mProgram.properties.size())
                    return Fail("operand %s property %u does not exist", name, value >> 1);
                break;
            case Operand::ArgBase:
                // the more detailed window checks are done in VerifyCall.
                if (value > fn.num_regs)
                    return Fail("operand %s argument window r%u is out of range", name, value);
                break;
            case Operand::Jump16:
                if (!VerifyJump(fn, static_cast<int16_t>(value)))
                    return false;
                break;
            case Operand::Jump32:
                if (!VerifyJump(fn, instr.GetImm32()))
                    return false;
                break;
        }
        return true;
    }

    // The strings that a container has must be inside its elements.
    bool VerifyLayout(uint32_t layout, uint32_t stride)
    {
        if (layout == 0)
            return true;
        if (layout > mProgram.string_layouts.size())
            return Fail("a container of the script variables has a layout of strings that does not exist");
        for (const auto offset : mProgram.string_layouts[layout - 1])
        {
            if (static_cast<uint64_t>(offset) + sizeof(StringRef) > stride)
                return Fail("a string of the elements of a container is outside of the element");
        }
        return true;
    }

    // The address of an array in the storage of the script variables must be the one of an array that the program has.
    bool VerifyGlobalArray(int32_t offset)
    {
        for (const auto& array : mProgram.global_arrays)
        {
            if (static_cast<int64_t>(array.offset) == offset)
                return true;
        }
        for (const auto& vec : mProgram.global_vectors)
        {
            if (static_cast<int64_t>(vec.offset) == offset)
                return true;
        }
        for (const auto& dict : mProgram.global_dicts)
        {
            if (static_cast<int64_t>(dict.offset) == offset)
                return true;
        }
        return Fail("the offset %d is not the place of an array, a vector or a dict of the script variables", offset);
    }

    bool VerifyJump(const Function& fn, int64_t offset)
    {
        const int64_t target = static_cast<int64_t>(mIndex) + 1 + offset;
        if (target < 0 || target >= static_cast<int64_t>(fn.code.size()))
            return Fail("jump target %lld is outside of the function", static_cast<long long>(target));
        return true;
    }

    bool VerifyCall(const Function& fn, const Instr& instr)
    {
        if (instr.GetOp() == Op::CALL)
        {
            const auto& callee = mProgram.functions[instr.b];
            // the result is returned in the first register of the window
            if (instr.a >= fn.num_regs)
                return Fail("call argument window r%u is out of range", instr.a);
            if (instr.a + callee.num_params > fn.num_regs)
                return Fail("call arguments r%u..r%u are out of range", instr.a, instr.a + callee.num_params - 1u);
        }
        else if (instr.GetOp() == Op::CALL_EXT)
        {
            const auto& external = mProgram.externals[instr.b];
            if (instr.a >= fn.num_regs)
                return Fail("imported call argument window r%u is out of range", instr.a);
            if (instr.a + external.signature.params.size() > fn.num_regs)
                return Fail("imported call arguments starting at r%u are out of range", instr.a);
        }
        else if (instr.GetOp() == Op::CALL_INTRINSIC)
        {
            if (instr.b >= static_cast<unsigned>(Intrinsic::Count))
                return Fail("the intrinsic %u does not exist", static_cast<unsigned>(instr.b));
            if (instr.a >= fn.num_regs)
                return Fail("intrinsic result r%u is out of range", instr.a);
            if (instr.c + kIntrinsics[instr.b].args > fn.num_regs)
                return Fail("intrinsic arguments starting at r%u are out of range", instr.c);
        }
        else if (instr.GetOp() == Op::CALL_PROP)
        {
            const auto& property = *mProgram.properties[instr.b >> 1];
            const bool write = (instr.b & 1u) != 0;
            const size_t value_slots = SlotCount(property.GetType());
            // the object, the index of the element, the new value
            const size_t slots = 1 + (property.IsArray() ? 1 : 0) + (write ? value_slots : 0);
            if (write && property.IsReadOnly())
                return Fail("the property '%s' is read-only", property.GetName().c_str());
            if (!write && instr.a + value_slots > fn.num_regs)
                return Fail("property result r%u.. is out of range", instr.a);
            if (instr.c + slots > fn.num_regs)
                return Fail("property arguments starting at r%u are out of range", instr.c);
        }
        else if (instr.GetOp() == Op::CALL_NATIVE)
        {
            const auto& native = mProgram.registry->Get(instr.b);
            size_t slots = 0;
            for (const auto param : native.params)
                slots += SlotCount(param);
            size_t result_slots = SlotCount(native.ret);
            if (!native.results.empty())
            {
                result_slots = 0;
                for (const auto type : native.results)
                    result_slots += SlotCount(type);
            }
            if (instr.a + result_slots > fn.num_regs)
                return Fail("native call result r%u.. is out of range", instr.a);
            if (instr.c + slots > fn.num_regs)
                return Fail("native call arguments starting at r%u are out of range", instr.c);
        }
        return true;
    }

    #if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    bool Fail(const char* fmt, ...)
    {
        char message[256];
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(message, sizeof(message), fmt, args);
        va_end(args);

        char where[256];
        std::snprintf(where, sizeof(where), "function '%s' instruction %zu: ",
                      mFunc < mProgram.functions.size() ? mProgram.functions[mFunc].name.c_str() : "?", mIndex);
        if (mError)
            *mError = std::string(where) + message;
        return false;
    }
private:
    const Program& mProgram;
    std::string* mError = nullptr;
    size_t mFunc  = 0;
    size_t mIndex = 0;
};

} // namespace

bool Verify(const Program& program, std::string* error)
{
    Verifier verifier(program, error);
    return verifier.Run();
}

} // namespace
