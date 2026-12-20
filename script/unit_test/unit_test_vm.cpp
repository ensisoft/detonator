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

#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <string_view>

#include "base/test_minimal.h"
#include "script/arena.h"
#include "script/assembler.h"
#include "script/allocator.h"
#include "script/intrinsic.h"
#include "script/native.h"
#include "script/verify.h"
#include "script/vm.h"
#include "script/unit_test/vm_call.h"

using namespace script;

namespace {

bool Near(float a, float b, float eps = 1e-5f)
{
    const auto scale = std::fmax(1.0f, std::fmax(std::fabs(a), std::fabs(b)));
    return std::fabs(a - b) <= eps * scale;
}

Slot I(int32_t value)  { return MakeSlot(value); }
Slot U(uint32_t value) { return MakeSlot(value); }
Slot F(float value)    { return MakeSlot(value); }

// Run a single instruction with 2 operands: dst = op(a, b).
Slot RunBinary(Op op, Slot a, Slot b)
{
    Program program;
    Assembler as(program);
    as.BeginFunction("f", 2, 3);
    as.Emit(op, 2, 0, 1);
    as.Emit(Op::RET, 2);
    as.EndFunction();

    VM vm(256, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));
    return script::CallOrFail(vm, 0, {a, b});
}

// Run a single instruction with 1 operand: dst = op(a).
Slot RunUnary(Op op, Slot a)
{
    Program program;
    Assembler as(program);
    as.BeginFunction("f", 1, 2);
    as.Emit(op, 1, 0);
    as.Emit(Op::RET, 1);
    as.EndFunction();

    VM vm(256, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));
    return script::CallOrFail(vm, 0, {a});
}

// Expect that the verifier rejects the program and that the error
// message mentions the given text.
void ExpectRejected(const Program& program, const char* text)
{
    std::string error;
    const bool ok = Verify(program, &error);
    if (ok || error.find(text) == std::string::npos)
        std::fprintf(stderr, "verifier: expected '%s' got ok=%d error='%s'\n", text, ok, error.c_str());
    TEST_REQUIRE(!ok);
    TEST_REQUIRE(error.find(text) != std::string::npos);
}

bool Contains(const std::string& text, const std::string& part)
{ return text.find(part) != std::string::npos; }

// An intrinsic: the arguments (registers, or numbers) are copied to the registers from the window, the result
// is in the register ret.
struct IntrArg { bool imm; int value; };
IntrArg R(int reg)    { return IntrArg{false, reg}; }
IntrArg N(int number) { return IntrArg{true, number}; }
void Intr(Assembler& as, Intrinsic id, unsigned ret, unsigned window, std::initializer_list<IntrArg> args)
{
    unsigned i = 0;
    for (const auto& arg : args)
    {
        if (arg.imm)
            as.EmitImm(Op::LOADI, window + i, arg.value);
        else as.Emit(Op::MOV, window + i, arg.value);
        ++i;
    }
    as.Emit(Op::CALL_INTRINSIC, ret, static_cast<unsigned>(id), window);
}

} // namespace

void unit_test_integer_ops()
{
    TEST_CASE(test::Type::Feature)

    const auto max = std::numeric_limits<int32_t>::max();
    const auto min = std::numeric_limits<int32_t>::min();

    TEST_REQUIRE(RunBinary(Op::ADD_I, I(2), I(3)).i == 5);
    TEST_REQUIRE(RunBinary(Op::SUB_I, I(2), I(3)).i == -1);
    TEST_REQUIRE(RunBinary(Op::MUL_I, I(-4), I(3)).i == -12);
    TEST_REQUIRE(RunBinary(Op::DIV_I, I(7), I(2)).i == 3);
    TEST_REQUIRE(RunBinary(Op::DIV_I, I(-7), I(2)).i == -3);
    TEST_REQUIRE(RunBinary(Op::MOD_I, I(7), I(3)).i == 1);
    TEST_REQUIRE(RunBinary(Op::MOD_I, I(-7), I(3)).i == -1);
    TEST_REQUIRE(RunBinary(Op::MIN_I, I(-7), I(3)).i == -7);
    TEST_REQUIRE(RunBinary(Op::MAX_I, I(-7), I(3)).i == 3);
    // the order of the unsigned values is not the order of the ints with the same bits
    TEST_REQUIRE(RunBinary(Op::MIN_U, U(0xfffffff0u), U(3)).u == 3u);
    TEST_REQUIRE(RunBinary(Op::MIN_U, U(3), U(0xfffffff0u)).u == 3u);
    TEST_REQUIRE(RunBinary(Op::MAX_U, U(0xfffffff0u), U(3)).u == 0xfffffff0u);
    TEST_REQUIRE(RunBinary(Op::MAX_U, U(3), U(0xfffffff0u)).u == 0xfffffff0u);
    TEST_REQUIRE(RunBinary(Op::MIN_U, U(7), U(7)).u == 7u);
    TEST_REQUIRE(RunUnary(Op::NEG_I, I(5)).i == -5);
    TEST_REQUIRE(RunUnary(Op::ABS_I, I(-5)).i == 5);
    TEST_REQUIRE(RunUnary(Op::ABS_I, I(5)).i == 5);

    // integer arithmetic wraps around instead of being undefined.
    TEST_REQUIRE(RunBinary(Op::ADD_I, I(max), I(1)).i == min);
    TEST_REQUIRE(RunBinary(Op::SUB_I, I(min), I(1)).i == max);
    TEST_REQUIRE(RunBinary(Op::MUL_I, I(max), I(2)).i == -2);
    TEST_REQUIRE(RunBinary(Op::DIV_I, I(min), I(-1)).i == min);
    TEST_REQUIRE(RunBinary(Op::MOD_I, I(min), I(-1)).i == 0);
    TEST_REQUIRE(RunUnary(Op::NEG_I, I(min)).i == min);
    TEST_REQUIRE(RunUnary(Op::ABS_I, I(min)).i == min);

    // unsigned
    TEST_REQUIRE(RunBinary(Op::ADD_U, U(2), U(3)).u == 5u);
    TEST_REQUIRE(RunBinary(Op::SUB_U, U(2), U(3)).u == 0xffffffffu);
    TEST_REQUIRE(RunBinary(Op::MUL_U, U(0x10000u), U(0x10000u)).u == 0u);
    TEST_REQUIRE(RunBinary(Op::DIV_U, U(0xfffffffeu), U(2)).u == 0x7fffffffu);
    TEST_REQUIRE(RunBinary(Op::MOD_U, U(0xffffffffu), U(10)).u == 5u);

    // comparisons
    TEST_REQUIRE(RunBinary(Op::EQ_I, I(1), I(1)).i == 1);
    TEST_REQUIRE(RunBinary(Op::EQ_I, I(1), I(2)).i == 0);
    TEST_REQUIRE(RunBinary(Op::NE_I, I(1), I(2)).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_I, I(-1), I(0)).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_I, I(0), I(0)).i == 0);
    TEST_REQUIRE(RunBinary(Op::LE_I, I(0), I(0)).i == 1);
    // the same bit patterns compare differently as unsigned.
    TEST_REQUIRE(RunBinary(Op::LT_U, U(0xffffffffu), U(0)).i == 0);
    TEST_REQUIRE(RunBinary(Op::LT_U, U(0), U(0xffffffffu)).i == 1);
    TEST_REQUIRE(RunBinary(Op::LE_U, U(7), U(7)).i == 1);

    TEST_REQUIRE(RunUnary(Op::NOT, I(0)).i == 1);
    TEST_REQUIRE(RunUnary(Op::NOT, I(1)).i == 0);
    TEST_REQUIRE(RunUnary(Op::NOT, I(42)).i == 0);

    // conversions
    TEST_REQUIRE(RunUnary(Op::I2F, I(-3)).f == -3.0f);
    TEST_REQUIRE(RunUnary(Op::U2F, U(0xffffffffu)).f == 4294967296.0f);
    TEST_REQUIRE(RunUnary(Op::F2I, F(3.9f)).i == 3);
    TEST_REQUIRE(RunUnary(Op::F2I, F(-3.9f)).i == -3);
    TEST_REQUIRE(RunUnary(Op::F2I, F(-2147483648.0f)).i == min);
}

void unit_test_bitwise_ops()
{
    TEST_CASE(test::Type::Feature)

    // the same instructions for the int and the unsigned, the bits are the same
    TEST_REQUIRE(RunBinary(Op::BAND, U(0xf0f0f0f0u), U(0x0ff00ff0u)).u == 0x00f000f0u);
    TEST_REQUIRE(RunBinary(Op::BOR,  U(0xf0f0f0f0u), U(0x0ff00ff0u)).u == 0xfff0fff0u);
    TEST_REQUIRE(RunBinary(Op::BXOR, U(0xf0f0f0f0u), U(0x0ff00ff0u)).u == 0xff00ff00u);
    TEST_REQUIRE(RunUnary(Op::BNOT, U(0xf0f0f0f0u)).u == 0x0f0f0f0fu);
    TEST_REQUIRE(RunUnary(Op::BNOT, U(0u)).u == 0xffffffffu);
    TEST_REQUIRE(RunBinary(Op::BAND, I(-1), I(0x1234)).i == 0x1234);
    TEST_REQUIRE(RunBinary(Op::BOR,  I(-256), I(0xff)).i == -1);
    TEST_REQUIRE(RunBinary(Op::BXOR, I(-1), I(0x0f)).i == ~0x0f);
    TEST_REQUIRE(RunUnary(Op::BNOT, I(0)).i == -1);
    TEST_REQUIRE(RunUnary(Op::BNOT, I(-1)).i == 0);

    // a shift is logical. A count of 32 or more is not undefined, the bits all go away
    TEST_REQUIRE(RunBinary(Op::SHL_U, U(1), U(0)).u == 1u);
    TEST_REQUIRE(RunBinary(Op::SHL_U, U(1), U(31)).u == 0x80000000u);
    TEST_REQUIRE(RunBinary(Op::SHL_U, U(3), U(31)).u == 0x80000000u);
    TEST_REQUIRE(RunBinary(Op::SHL_U, U(1), U(32)).u == 0u);
    TEST_REQUIRE(RunBinary(Op::SHL_U, U(1), U(33)).u == 0u);
    TEST_REQUIRE(RunBinary(Op::SHL_U, U(0xffffffffu), U(0xffffffffu)).u == 0u);
    TEST_REQUIRE(RunBinary(Op::SHR_U, U(0x80000000u), U(31)).u == 1u);
    TEST_REQUIRE(RunBinary(Op::SHR_U, U(0x80000000u), U(0)).u == 0x80000000u);
    TEST_REQUIRE(RunBinary(Op::SHR_U, U(0xffffffffu), U(4)).u == 0x0fffffffu);
    TEST_REQUIRE(RunBinary(Op::SHR_U, U(0xffffffffu), U(32)).u == 0u);
    TEST_REQUIRE(RunBinary(Op::SHR_U, U(0xffffffffu), U(100)).u == 0u);
}

void unit_test_arrays_in_memory()
{
    TEST_CASE(test::Type::Feature)

    // An array is a header and then its elements in the memory form. A register holds the address of the header.
    {
        Program program;
        Assembler as(program);
        // f(index) : read the element after writing 77 to element 2 of an array of 4 ints
        as.BeginFunction("f", 1, 8);
        as.Emit(Op::ARR_NEW, 1, 4, 4);
        as.EmitImm(Op::LOADI, 2, 2);
        as.Emit(Op::ARR_IDX, 3, 1, 2);
        as.EmitImm(Op::LOADI, 4, 77);
        as.Emit(Op::ST32, 3, 4, 0);
        as.Emit(Op::ARR_IDX, 5, 1, 0);
        as.Emit(Op::LD32, 6, 5, 0);
        as.Emit(Op::RET, 6);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0, {U(2)}).i == 77);
        // the others are zero
        TEST_REQUIRE(script::CallOrFail(vm, 0, {U(0)}).i == 0);
        TEST_REQUIRE(script::CallOrFail(vm, 0, {U(3)}).i == 0);
        // out of range is a script error with the index and the count
        Slot result {};
        const Slot arg = U(4);
        TEST_REQUIRE(!vm.Call(0, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the index 4 is out of range, the array has 4 elements"));
    }

    // every kind of element: written and read back at an offset, the neighbours are not touched
    {
        Program program;
        Assembler as(program);
        // element 1 of an array of 3 elements of 80 bytes: a bool at 1, a double at 8, a vec2 at 16, a vec3 at 24,
        // a vec4 at 36, a mat2 at 52, a mat3 at 68 (and a float at 4)
        as.BeginFunction("f", 0, 24);
        as.Emit(Op::ARR_NEW, 0, 3, 112);
        as.EmitImm(Op::LOADI, 1, 1);
        as.Emit(Op::ARR_IDX, 2, 0, 1);
        as.EmitImm(Op::LOADI, 3, 1);
        as.Emit(Op::ST8, 2, 3, 1);
        as.Emit(Op::LOADK, 4, as.AddConstant(2.5f));
        as.Emit(Op::ST32, 2, 4, 4);
        as.Emit(Op::LOADK, 5, as.AddConstant(0.125));
        as.Emit(Op::ST64, 2, 5, 8);
        as.Emit(Op::LOADK, 6, as.AddConstant(1.0f, 2.0f));
        as.Emit(Op::STV2, 2, 6, 16);
        as.Emit(Op::LOADK, 7, as.AddConstant(3.0f, 4.0f, 5.0f));
        as.Emit(Op::STV3, 2, 7, 24);
        as.Emit(Op::LOADK, 8, as.AddConstant(6.0f, 7.0f, 8.0f, 9.0f));
        as.Emit(Op::STV4, 2, 8, 36);
        // a mat2 in r9, r10 and a mat3 in r11, r12, r13
        as.Emit(Op::LOADK, 9,  as.AddConstant(1.0f, 2.0f));
        as.Emit(Op::LOADK, 10, as.AddConstant(3.0f, 4.0f));
        as.Emit(Op::STM2, 2, 9, 52);
        as.Emit(Op::LOADK, 11, as.AddConstant(1.0f, 2.0f, 3.0f));
        as.Emit(Op::LOADK, 12, as.AddConstant(4.0f, 5.0f, 6.0f));
        as.Emit(Op::LOADK, 13, as.AddConstant(7.0f, 8.0f, 9.0f));
        as.Emit(Op::STM3, 2, 11, 68);
        // read them all and add up. r14 = total
        as.Emit(Op::LD8, 15, 2, 1);
        as.Emit(Op::I2F, 14, 15);
        as.Emit(Op::LD32, 15, 2, 4);
        as.Emit(Op::ADD_F, 14, 14, 15);
        as.Emit(Op::LD64, 16, 2, 8);
        as.Emit(Op::D2F, 15, 16);
        as.Emit(Op::ADD_F, 14, 14, 15);
        as.Emit(Op::LDV2, 15, 2, 16);
        as.EmitImm(Op::LOADI, 17, 1);
        as.Emit(Op::GET_LANE, 18, 15, 1);
        as.Emit(Op::ADD_F, 14, 14, 18);
        as.Emit(Op::LDV3, 15, 2, 24);
        as.Emit(Op::GET_LANE, 18, 15, 2);
        as.Emit(Op::ADD_F, 14, 14, 18);
        as.Emit(Op::LDV4, 15, 2, 36);
        as.Emit(Op::GET_LANE, 18, 15, 3);
        as.Emit(Op::ADD_F, 14, 14, 18);
        as.Emit(Op::LDM2, 19, 2, 52);
        as.Emit(Op::GET_LANE, 18, 20, 1);
        as.Emit(Op::ADD_F, 14, 14, 18);
        as.Emit(Op::LDM3, 21, 2, 68);
        as.Emit(Op::GET_LANE, 18, 23, 2);
        as.Emit(Op::ADD_F, 14, 14, 18);
        as.Emit(Op::RET, 14);
        as.EndFunction();
        // the neighbours: element 0 and element 2 of the array are untouched
        as.BeginFunction("neighbours", 0, 8);
        as.Emit(Op::ARR_NEW, 0, 3, 112);
        as.EmitImm(Op::LOADI, 1, 1);
        as.Emit(Op::ARR_IDX, 2, 0, 1);
        as.Emit(Op::LOADK, 3, as.AddConstant(6.0f, 7.0f, 8.0f, 9.0f));
        as.Emit(Op::STV4, 2, 3, 36);
        as.EmitImm(Op::LOADI, 1, 0);
        as.Emit(Op::ARR_IDX, 4, 0, 1);
        as.Emit(Op::LDV4, 5, 4, 36);
        as.EmitImm(Op::LOADI, 1, 2);
        as.Emit(Op::ARR_IDX, 4, 0, 1);
        as.Emit(Op::LDV4, 6, 4, 36);
        as.Emit(Op::ADD_V, 5, 5, 6);
        as.Emit(Op::RET, 5);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        // 1 (bool) + 2.5 + 0.125 + 2.0 (the y of the vec2) + 5.0 (z) + 9.0 (w) + 4.0 (the 2nd column's y) + 9.0 (the 3rd column's z)
        TEST_REQUIRE(Near(script::CallOrFail(vm, 0).f, 1.0f + 2.5f + 0.125f + 2.0f + 5.0f + 9.0f + 4.0f + 9.0f));
        const auto sum = script::CallOrFail(vm, 1);
        TEST_REQUIRE(sum.v[0] == 0.0f && sum.v[1] == 0.0f && sum.v[2] == 0.0f && sum.v[3] == 0.0f);
    }

    // fill with the starting value, and copy
    {
        Program program;
        Assembler as(program);
        // the element is 8 bytes: an int 5 and a float 1.5
        std::vector<char> proto(8);
        const int32_t five = 5;
        const float one_and_a_half = 1.5f;
        std::memcpy(proto.data(), &five, 4);
        std::memcpy(proto.data() + 4, &one_and_a_half, 4);
        program.blobs.push_back(proto);

        as.BeginFunction("f", 0, 16);
        as.Emit(Op::ARR_NEW, 0, 3, 8);
        Intr(as, Intrinsic::ArrayFill, 12, 12, {R(0), N(0)});
        as.EmitImm(Op::LOADI, 1, 2);
        as.Emit(Op::ARR_IDX, 2, 0, 1);
        as.Emit(Op::LD32, 3, 2, 0);
        as.Emit(Op::LD32, 4, 2, 4);
        // a copy is a copy: change the copy and read both
        as.Emit(Op::ARR_NEW, 5, 3, 8);
        Intr(as, Intrinsic::ArrayCopy, 12, 12, {R(5), R(0)});
        as.Emit(Op::ARR_IDX, 6, 5, 1);
        as.EmitImm(Op::LOADI, 7, 99);
        as.Emit(Op::ST32, 6, 7, 0);
        as.Emit(Op::ARR_IDX, 8, 0, 1);
        as.Emit(Op::LD32, 9, 8, 0);
        as.Emit(Op::LD32, 10, 6, 0);
        // r3 = 5, r4 = 1.5 (as bits), r9 = 5 (the original), r10 = 99 (the copy)
        as.Emit(Op::MUL_I, 11, 9, 10);
        as.Emit(Op::ADD_I, 11, 11, 3);
        as.Emit(Op::RET, 11);
        as.EndFunction();
        as.BeginFunction("float_of_filled", 0, 12);
        as.Emit(Op::ARR_NEW, 0, 3, 8);
        Intr(as, Intrinsic::ArrayFill, 8, 8, {R(0), N(0)});
        as.EmitImm(Op::LOADI, 1, 1);
        as.Emit(Op::ARR_IDX, 2, 0, 1);
        as.Emit(Op::LD32, 3, 2, 4);
        as.Emit(Op::RET, 3);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0).i == 5 * 99 + 5);
        TEST_REQUIRE(script::CallOrFail(vm, 1).f == 1.5f);
    }

    // the arrays that are script variables: in the storage of the VM, with their headers set when the VM is loaded
    {
        Program program;
        Assembler as(program);
        program.global_bytes = 32;
        program.global_arrays.push_back(Program::GlobalArray {0, 4, 4});
        as.BeginFunction("set", 2, 6);
        as.EmitImm(Op::ARR_GADDR, 2, 0);
        as.Emit(Op::ARR_IDX, 3, 2, 0);
        as.Emit(Op::ST32, 3, 1, 0);
        as.Emit(Op::RET0);
        as.EndFunction();
        as.BeginFunction("get", 1, 6);
        as.EmitImm(Op::ARR_GADDR, 1, 0);
        as.Emit(Op::ARR_IDX, 2, 1, 0);
        as.Emit(Op::LD32, 3, 2, 0);
        as.Emit(Op::RET, 3);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 1, {U(1)}).i == 0);
        script::CallOrFail(vm, 0, {U(1), I(1234)});
        // it is kept from one call to the next
        TEST_REQUIRE(script::CallOrFail(vm, 1, {U(1)}).i == 1234);
        TEST_REQUIRE(script::CallOrFail(vm, 1, {U(0)}).i == 0);
        Slot result {};
        const Slot arg = U(4);
        TEST_REQUIRE(!vm.Call(1, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the index 4 is out of range, the array has 4 elements"));
        // initializing the VM again clears the variables
        TEST_REQUIRE(vm.Initialize(&error));
        TEST_REQUIRE(script::CallOrFail(vm, 1, {U(1)}).i == 0);
    }

    // the verifier
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 0, 8);
        as.Emit(Op::ARR_NEW, 0, 1, 4);
        Intr(as, Intrinsic::ArrayFill, 4, 4, {R(0), N(3)});
        as.Emit(Op::RET0);
        as.EndFunction();
        // (the number of the block is in a register, so it is the call that finds out)
        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        Slot result {};
        TEST_REQUIRE(!vm.Call(0, nullptr, 0, &result, &error));
        TEST_REQUIRE(Contains(error, "the starting value does not exist"));
    }
    // the verifier checks the intrinsic call
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 0, 4);
        as.Emit(Op::CALL_INTRINSIC, 0, 1000, 1);
        as.Emit(Op::RET0);
        as.EndFunction();
        ExpectRejected(program, "the intrinsic 1000 does not exist");
    }
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 0, 4);
        as.Emit(Op::CALL_INTRINSIC, 0, static_cast<unsigned>(Intrinsic::VectorInsert), 3);
        as.Emit(Op::RET0);
        as.EndFunction();
        ExpectRejected(program, "intrinsic arguments starting at r3 are out of range");
    }
    {
        Program program;
        Assembler as(program);
        program.global_bytes = 32;
        program.global_arrays.push_back(Program::GlobalArray {0, 4, 4});
        as.BeginFunction("f", 0, 4);
        as.EmitImm(Op::ARR_GADDR, 0, 16);
        as.Emit(Op::RET0);
        as.EndFunction();
        ExpectRejected(program, "is not the place of an array, a vector or a dict of the script variables");
    }
    {
        Program program;
        Assembler as(program);
        // the array ends after the storage
        program.global_bytes = 31;
        program.global_arrays.push_back(Program::GlobalArray {0, 4, 4});
        as.BeginFunction("f", 0, 4);
        as.Emit(Op::RET0);
        as.EndFunction();
        ExpectRejected(program, "outside of their storage");
    }
}

void unit_test_vectors_in_memory()
{
    TEST_CASE(test::Type::Feature)

    // add, insert, remove, pop and the count of a vector of ints
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 0, 20);
        as.Emit(Op::VEC_NEW, 0, 4, 0);
        for (int value : {10, 20, 30})
        {
            Intr(as, Intrinsic::VectorAdd, 2, 16, {R(0)});
            as.EmitImm(Op::LOADI, 1, value);
            as.Emit(Op::ST32, 2, 1, 0);
        }
        // insert 15 at the index 1: 10 15 20 30
        as.EmitImm(Op::LOADI, 3, 1);
        Intr(as, Intrinsic::VectorInsert, 2, 16, {R(0), R(3)});
        as.EmitImm(Op::LOADI, 1, 15);
        as.Emit(Op::ST32, 2, 1, 0);
        // remove the first: 15 20 30
        as.EmitImm(Op::LOADI, 3, 0);
        Intr(as, Intrinsic::VectorRemove, 16, 16, {R(0), R(3)});
        // take the last: 30, the vector is 15 20
        Intr(as, Intrinsic::VectorPop, 2, 16, {R(0)});
        as.Emit(Op::LD32, 4, 2, 0);
        as.Emit(Op::VEC_COUNT, 5, 0);
        // the element 1 is 20
        as.EmitImm(Op::LOADI, 3, 1);
        as.Emit(Op::VEC_IDX, 2, 0, 3);
        as.Emit(Op::LD32, 6, 2, 0);
        // count * 10000 + popped * 100 + element
        as.EmitImm(Op::LOADI, 7, 10000);
        as.Emit(Op::MUL_I, 7, 5, 7);
        as.EmitImm(Op::LOADI, 8, 100);
        as.Emit(Op::MUL_I, 8, 4, 8);
        as.Emit(Op::ADD_I, 7, 7, 8);
        as.Emit(Op::ADD_I, 7, 7, 6);
        as.Emit(Op::RET, 7);
        as.EndFunction();

        // the errors
        as.BeginFunction("empty_pop", 0, 8);
        as.Emit(Op::VEC_NEW, 0, 4, 0);
        Intr(as, Intrinsic::VectorPop, 1, 4, {R(0)});
        as.Emit(Op::RET0);
        as.EndFunction();
        as.BeginFunction("out_of_range", 1, 8);
        as.Emit(Op::VEC_NEW, 1, 4, 0);
        Intr(as, Intrinsic::VectorAdd, 2, 4, {R(1)});
        as.Emit(Op::VEC_IDX, 2, 1, 0);
        as.Emit(Op::RET0);
        as.EndFunction();
        as.BeginFunction("loop_check", 0, 12);
        as.Emit(Op::VEC_NEW, 0, 4, 0);
        as.Emit(Op::VEC_VERSION, 1, 0);
        as.Emit(Op::VEC_CHECK, 0, 1);
        Intr(as, Intrinsic::VectorAdd, 2, 8, {R(0)});
        as.Emit(Op::VEC_CHECK, 0, 1);
        as.Emit(Op::RET0);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0).i == 2 * 10000 + 30 * 100 + 20);
        Slot result {};
        TEST_REQUIRE(!vm.Call(1, nullptr, 0, &result, &error));
        TEST_REQUIRE(Contains(error, "the vector is empty"));
        const Slot arg = U(1);
        TEST_REQUIRE(!vm.Call(2, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the index 1 is out of range, the vector has 1 elements"));
        TEST_REQUIRE(!vm.Call(3, nullptr, 0, &result, &error));
        TEST_REQUIRE(Contains(error, "the vector was changed while the loop goes through it"));
    }

    // a buffer that grows past the threshold is in the allocator, and is given back when the next call begins
    {
        using Tag = Allocator::Tag;
        const auto before = Allocator::GetStats(Tag::Persistent).in_use;
        Program program;
        Assembler as(program);
        // 3000 elements of 4 bytes
        as.BeginFunction("fill", 0, 12);
        as.Emit(Op::VEC_NEW, 0, 4, 0);
        as.EmitImm(Op::LOADI, 1, 0);
        as.EmitImm(Op::LOADI, 2, 3000);
        auto top = as.NewLabel();
        auto end = as.NewLabel();
        as.Bind(top);
        as.Branch(Op::JLE_I, 2, 1, end);
        Intr(as, Intrinsic::VectorAdd, 3, 8, {R(0)});
        as.Emit(Op::ST32, 3, 1, 0);
        as.Emit(Op::ADDI_I, 1, 1, 1);
        as.Jump(top);
        as.Bind(end);
        // the last element and the count
        as.EmitImm(Op::LOADI, 4, 2999);
        as.Emit(Op::VEC_IDX, 3, 0, 4);
        as.Emit(Op::LD32, 5, 3, 0);
        as.Emit(Op::RET, 5);
        as.EndFunction();
        as.BeginFunction("nothing", 0, 2);
        as.Emit(Op::RET0);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0).i == 2999);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > before);
        script::CallOrFail(vm, 1);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);

        // when the allocator refuses, the script gets an error
        Allocator::SetLimit(Tag::Persistent, before + 1024);
        Slot result {};
        TEST_REQUIRE(!vm.Call(0, nullptr, 0, &result, &error));
        TEST_REQUIRE(Contains(error, "the script used too much memory for the vectors"));
        Allocator::SetLimit(Tag::Persistent, 0);
        TEST_REQUIRE(script::CallOrFail(vm, 0).i == 2999);
    }
    TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 0);

    // a vector that is a script variable keeps its elements, its buffer is in the allocator and the VM gives it back
    {
        using Tag = Allocator::Tag;
        Program program;
        Assembler as(program);
        program.global_bytes = 32;
        program.global_vectors.push_back(Program::GlobalVector {0, 4});
        as.BeginFunction("push", 1, 10);
        as.EmitImm(Op::ARR_GADDR, 2, 0);
        Intr(as, Intrinsic::VectorAdd, 3, 6, {R(2)});
        as.Emit(Op::ST32, 3, 0, 0);
        as.Emit(Op::RET0);
        as.EndFunction();
        as.BeginFunction("sum", 0, 8);
        as.EmitImm(Op::ARR_GADDR, 0, 0);
        as.Emit(Op::VEC_COUNT, 1, 0);
        as.Emit(Op::RET, 1);
        as.EndFunction();
        {
            VM vm(256, 8);
            std::string error;
            TEST_REQUIRE(vm.Load(&program, &error));
            TEST_REQUIRE(script::CallOrFail(vm, 1).u == 0u);
            for (int i=0; i<10; ++i)
                script::CallOrFail(vm, 0, {I(i)});
            TEST_REQUIRE(script::CallOrFail(vm, 1).u == 10u);
            TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > 0);
            // the VM starts again
            TEST_REQUIRE(vm.Initialize(&error));
            TEST_REQUIRE(script::CallOrFail(vm, 1).u == 0u);
            TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 0);
            script::CallOrFail(vm, 0, {I(1)});
            TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > 0);
        }
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 0);
    }

    // the verifier
    {
        Program program;
        Assembler as(program);
        program.global_bytes = 16;
        program.global_vectors.push_back(Program::GlobalVector {0, 4});
        as.BeginFunction("f", 0, 4);
        as.Emit(Op::RET0);
        as.EndFunction();
        ExpectRejected(program, "a vector of the script variables is outside of their storage");
    }
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 0, 8);
        as.Emit(Op::VEC_NEW, 0, 4, 0);
        Intr(as, Intrinsic::VectorAddDefault, 1, 4, {R(0), N(2)});
        as.Emit(Op::RET0);
        as.EndFunction();
        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        Slot result {};
        TEST_REQUIRE(!vm.Call(0, nullptr, 0, &result, &error));
        TEST_REQUIRE(Contains(error, "the starting value does not exist"));
    }
}

void unit_test_dicts_in_memory()
{
    TEST_CASE(test::Type::Feature)

    // an entry is the key (4 bytes) and the value (4 bytes) after it
    {
        Program program;
        Assembler as(program);
        // set(5) = 50, set(7) = 70, set(5) = 55, has, remove, count
        as.BeginFunction("f", 0, 20);
        as.Emit(Op::DICT_NEW, 0, 8, 4);
        for (const auto& [key, value] : {std::pair{5, 50}, std::pair{7, 70}, std::pair{5, 55}})
        {
            as.EmitImm(Op::LOADI, 1, key);
            as.Emit(Op::DICT_SET, 2, 0, 1);
            as.EmitImm(Op::LOADI, 3, value);
            as.Emit(Op::ST32, 2, 3, 0);
        }
        // the count is 2, 5 is 55
        as.Emit(Op::VEC_COUNT, 4, 0);
        as.EmitImm(Op::LOADI, 1, 5);
        as.Emit(Op::DICT_GET, 2, 0, 1);
        as.Emit(Op::LD32, 5, 2, 0);
        // has 7: true, has 9: false
        as.EmitImm(Op::LOADI, 1, 7);
        Intr(as, Intrinsic::DictHas, 6, 16, {R(0), R(1)});
        as.EmitImm(Op::LOADI, 1, 9);
        Intr(as, Intrinsic::DictHas, 7, 16, {R(0), R(1)});
        // remove 5: true, and again: false. 7 is the only one left, it is at the entry 0
        as.EmitImm(Op::LOADI, 1, 5);
        Intr(as, Intrinsic::DictRemove, 8, 16, {R(0), R(1)});
        Intr(as, Intrinsic::DictRemove, 9, 16, {R(0), R(1)});
        as.EmitImm(Op::LOADI, 1, 0);
        as.Emit(Op::DICT_ENTRY, 2, 0, 1);
        as.Emit(Op::LD32, 10, 2, 0);
        as.EmitImm(Op::LOADI, 1, 7);
        as.Emit(Op::DICT_GET, 2, 0, 1);
        as.Emit(Op::LD32, 11, 2, 0);
        as.Emit(Op::VEC_COUNT, 12, 0);
        // count 2, value 55, has 7 true, has 9 false, removed true, removed false, key of entry 0 is 7, value 70, count 1
        // result: 2 * 1000000 + 55 * 10000 + 70 * 100 + 7 + 1, only if the bools are right
        as.Emit(Op::BAND, 6, 6, 8);
        as.Emit(Op::NOT, 7, 7);
        as.Emit(Op::BAND, 6, 6, 7);
        as.Emit(Op::NOT, 9, 9);
        as.Emit(Op::BAND, 6, 6, 9);
        as.EmitImm(Op::LOADI, 13, 1000000);
        as.Emit(Op::MUL_I, 13, 4, 13);
        as.EmitImm(Op::LOADI, 14, 10000);
        as.Emit(Op::MUL_I, 14, 5, 14);
        as.Emit(Op::ADD_I, 13, 13, 14);
        as.EmitImm(Op::LOADI, 14, 100);
        as.Emit(Op::MUL_I, 14, 11, 14);
        as.Emit(Op::ADD_I, 13, 13, 14);
        as.Emit(Op::ADD_I, 13, 13, 10);
        as.Emit(Op::ADD_I, 13, 13, 12);
        as.Emit(Op::MUL_I, 13, 13, 6);
        as.Emit(Op::RET, 13);
        as.EndFunction();

        as.BeginFunction("missing", 1, 6);
        as.Emit(Op::DICT_NEW, 1, 8, 4);
        as.Emit(Op::DICT_GET, 2, 1, 0);
        as.Emit(Op::RET0);
        as.EndFunction();
        as.BeginFunction("missing_unsigned", 1, 6);
        as.Emit(Op::DICT_NEW, 1, 8 | (kDictKeyUnsigned << kDictStrideBits), 4);
        as.Emit(Op::DICT_GET, 2, 1, 0);
        as.Emit(Op::RET0);
        as.EndFunction();
        as.BeginFunction("loop_check", 0, 8);
        as.Emit(Op::DICT_NEW, 0, 8, 4);
        as.Emit(Op::VEC_VERSION, 1, 0);
        as.EmitImm(Op::LOADI, 2, 1);
        as.Emit(Op::DICT_SET, 3, 0, 2);
        as.Emit(Op::VEC_CHECK, 0, 1);
        as.Emit(Op::RET0);
        as.EndFunction();
        // a value that changes does not change the version
        as.BeginFunction("version", 0, 8);
        as.Emit(Op::DICT_NEW, 0, 8, 4);
        as.EmitImm(Op::LOADI, 2, 1);
        as.Emit(Op::DICT_SET, 3, 0, 2);
        as.Emit(Op::VEC_VERSION, 1, 0);
        as.Emit(Op::DICT_SET, 3, 0, 2);
        as.Emit(Op::VEC_CHECK, 0, 1);
        as.EmitImm(Op::LOADI, 4, 1);
        as.Emit(Op::RET, 4);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0).i == 2 * 1000000 + 55 * 10000 + 70 * 100 + 7 + 1);
        Slot result {};
        const Slot arg = I(-3);
        TEST_REQUIRE(!vm.Call(1, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the key -3 is not in the dict"));
        const Slot big = U(4000000000u);
        TEST_REQUIRE(!vm.Call(2, &big, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the key 4000000000 is not in the dict"));
        TEST_REQUIRE(!vm.Call(3, nullptr, 0, &result, &error));
        TEST_REQUIRE(Contains(error, "the vector was changed while the loop goes through it"));
        TEST_REQUIRE(vm.Call(4, nullptr, 0, &result, &error));
    }

    // many entries: the table grows, the order is the order of adding, the buffer spills and is given back
    {
        using Tag = Allocator::Tag;
        const auto before = Allocator::GetStats(Tag::Persistent).in_use;
        Program program;
        Assembler as(program);
        // add 2000 keys (i * 7), the value is i; remove every key that is a multiple of 3 * 7; then sum the keys
        // that are left through the entries
        as.BeginFunction("fill", 0, 16);
        as.Emit(Op::DICT_NEW, 0, 8, 4);
        as.EmitImm(Op::LOADI, 1, 0);
        as.EmitImm(Op::LOADI, 2, 2000);
        as.EmitImm(Op::LOADI, 3, 7);
        auto top = as.NewLabel();
        auto end = as.NewLabel();
        as.Bind(top);
        as.Branch(Op::JLE_I, 2, 1, end);
        as.Emit(Op::MUL_I, 4, 1, 3);
        as.Emit(Op::DICT_SET, 5, 0, 4);
        as.Emit(Op::ST32, 5, 1, 0);
        as.Emit(Op::ADDI_I, 1, 1, 1);
        as.Jump(top);
        as.Bind(end);
        // the key of the entry 1999 and the count, and the value of the key 7 * 1000
        as.EmitImm(Op::LOADI, 6, 1999);
        as.Emit(Op::DICT_ENTRY, 5, 0, 6);
        as.Emit(Op::LD32, 7, 5, 0);
        as.EmitImm(Op::LOADI, 6, 7000);
        as.Emit(Op::DICT_GET, 5, 0, 6);
        as.Emit(Op::LD32, 8, 5, 0);
        as.EmitImm(Op::LOADI, 9, 100000);
        as.Emit(Op::MUL_I, 9, 8, 9);
        as.Emit(Op::ADD_I, 9, 9, 7);
        as.Emit(Op::RET, 9);
        as.EndFunction();
        as.BeginFunction("nothing", 0, 2);
        as.Emit(Op::RET0);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0).i == 1000 * 100000 + 1999 * 7);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > before);
        script::CallOrFail(vm, 1);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
    }

    // a dict that is a script variable
    {
        using Tag = Allocator::Tag;
        const auto before = Allocator::GetStats(Tag::Persistent).in_use;
        Program program;
        Assembler as(program);
        program.global_bytes = 64;
        program.global_dicts.push_back(Program::GlobalDict {0, 8, 4, kDictKeyInt});
        as.BeginFunction("put", 2, 6);
        as.EmitImm(Op::ARR_GADDR, 2, 0);
        as.Emit(Op::DICT_SET, 3, 2, 0);
        as.Emit(Op::ST32, 3, 1, 0);
        as.Emit(Op::RET0);
        as.EndFunction();
        as.BeginFunction("get", 1, 6);
        as.EmitImm(Op::ARR_GADDR, 1, 0);
        as.Emit(Op::DICT_GET, 2, 1, 0);
        as.Emit(Op::LD32, 3, 2, 0);
        as.Emit(Op::RET, 3);
        as.EndFunction();
        {
            VM vm(256, 8);
            std::string error;
            TEST_REQUIRE(vm.Load(&program, &error));
            for (int i=0; i<50; ++i)
                script::CallOrFail(vm, 0, {I(i), I(i * 3)});
            TEST_REQUIRE(script::CallOrFail(vm, 1, {I(10)}).i == 30);
            TEST_REQUIRE(script::CallOrFail(vm, 1, {I(49)}).i == 147);
            TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > before);
            TEST_REQUIRE(vm.Initialize(&error));
            Slot result {};
            const Slot arg = I(10);
            TEST_REQUIRE(!vm.Call(1, &arg, 1, &result, &error));
            TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
        }
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
    }

    // the verifier
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 0, 4);
        as.Emit(Op::DICT_NEW, 0, 8, 8);
        as.Emit(Op::RET0);
        as.EndFunction();
        ExpectRejected(program, "the entry of the dict is not valid");
    }
    {
        Program program;
        Assembler as(program);
        program.global_bytes = 32;
        program.global_dicts.push_back(Program::GlobalDict {0, 8, 4, kDictKeyInt});
        as.BeginFunction("f", 0, 4);
        as.Emit(Op::RET0);
        as.EndFunction();
        ExpectRejected(program, "a dict of the script variables is outside of their storage");
    }
}

void unit_test_float_ops()
{
    TEST_CASE(test::Type::Feature)

    TEST_REQUIRE(RunBinary(Op::ADD_F, F(1.5f), F(2.0f)).f == 3.5f);
    TEST_REQUIRE(RunBinary(Op::SUB_F, F(1.5f), F(2.0f)).f == -0.5f);
    TEST_REQUIRE(RunBinary(Op::MUL_F, F(1.5f), F(2.0f)).f == 3.0f);
    TEST_REQUIRE(RunBinary(Op::DIV_F, F(3.0f), F(2.0f)).f == 1.5f);
    TEST_REQUIRE(RunBinary(Op::MIN_F, F(3.0f), F(2.0f)).f == 2.0f);
    TEST_REQUIRE(RunBinary(Op::MAX_F, F(3.0f), F(2.0f)).f == 3.0f);
    TEST_REQUIRE(RunUnary(Op::NEG_F, F(3.0f)).f == -3.0f);
    TEST_REQUIRE(RunUnary(Op::ABS_F, F(-3.0f)).f == 3.0f);
    TEST_REQUIRE(RunUnary(Op::FLOOR_F, F(-3.5f)).f == -4.0f);
    TEST_REQUIRE(RunUnary(Op::SQRT_F, F(9.0f)).f == 3.0f);
    TEST_REQUIRE(Near(RunUnary(Op::SIN_F, F(1.0f)).f, std::sin(1.0f)));
    TEST_REQUIRE(Near(RunUnary(Op::COS_F, F(1.0f)).f, std::cos(1.0f)));
    TEST_REQUIRE(Near(RunBinary(Op::ATAN2_F, F(1.0f), F(-1.0f)).f, std::atan2(1.0f, -1.0f)));
    TEST_REQUIRE(Near(RunBinary(Op::FMOD_F, F(7.5f), F(2.0f)).f, 1.5f));
    TEST_REQUIRE(Near(RunBinary(Op::FMOD_F, F(-7.5f), F(2.0f)).f, -1.5f));
    TEST_REQUIRE(Near(RunBinary(Op::POW_F, F(2.0f), F(10.0f)).f, 1024.0f));

    TEST_REQUIRE(RunBinary(Op::EQ_F, F(1.0f), F(1.0f)).i == 1);
    TEST_REQUIRE(RunBinary(Op::NE_F, F(1.0f), F(1.0f)).i == 0);
    TEST_REQUIRE(RunBinary(Op::LT_F, F(1.0f), F(2.0f)).i == 1);
    TEST_REQUIRE(RunBinary(Op::LE_F, F(2.0f), F(2.0f)).i == 1);

    // NaN compares false with everything except !=
    const float nan = std::numeric_limits<float>::quiet_NaN();
    TEST_REQUIRE(RunBinary(Op::EQ_F, F(nan), F(nan)).i == 0);
    TEST_REQUIRE(RunBinary(Op::NE_F, F(nan), F(nan)).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_F, F(nan), F(1.0f)).i == 0);
    TEST_REQUIRE(RunBinary(Op::LE_F, F(1.0f), F(nan)).i == 0);
}

void unit_test_control_flow()
{
    TEST_CASE(test::Type::Feature)

    // sum of 1 .. n
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("sum", 1, 3);
        const auto loop = as.NewLabel();
        const auto done = as.NewLabel();
        as.EmitImm(Op::LOADI, 1, 0);   // acc
        as.EmitImm(Op::LOADI, 2, 1);   // i
        as.Bind(loop);
        as.Branch(Op::JLT_I, 0, 2, done);     // if n < i goto done
        as.Emit(Op::ADD_I, 1, 1, 2);
        as.Emit(Op::ADDI_I, 2, 2, static_cast<uint16_t>(1));
        as.Jump(loop);
        as.Bind(done);
        as.Emit(Op::RET, 1);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0, {I(100)}).i == 5050);
        TEST_REQUIRE(script::CallOrFail(vm, 0, {I(0)}).i == 0);
        TEST_REQUIRE(script::CallOrFail(vm, 0, {I(1)}).i == 1);
        // the VM can be reused for any number of calls
        for (int i=0; i<1000; ++i)
            TEST_REQUIRE(script::CallOrFail(vm, 0, {I(10)}).i == 55);
    }

    // all the compare and branch instructions. The function returns 1 if
    // the branch was taken and 0 if not.
    {
        struct Case {
            Op op;
            Slot a;
            Slot b;
            bool taken;
        };
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const Case cases[] = {
            {Op::JEQ_I, I(1), I(1), true},
            {Op::JEQ_I, I(1), I(2), false},
            {Op::JNE_I, I(1), I(2), true},
            {Op::JNE_I, I(1), I(1), false},
            {Op::JLT_I, I(-1), I(1), true},
            {Op::JLT_I, I(1), I(1), false},
            {Op::JLE_I, I(1), I(1), true},
            {Op::JLE_I, I(2), I(1), false},
            {Op::JLT_U, U(1), U(0xffffffffu), true},
            {Op::JLT_U, U(0xffffffffu), U(1), false},
            {Op::JLT_U, U(5), U(5), false},
            {Op::JLE_U, U(5), U(5), true},
            {Op::JLE_U, U(0x80000000u), U(0x7fffffffu), false},
            {Op::JLE_U, U(0x7fffffffu), U(0x80000000u), true},
            {Op::JEQ_F, F(1), F(1), true},
            {Op::JEQ_F, F(1), F(2), false},
            {Op::JNE_F, F(1), F(2), true},
            {Op::JLT_F, F(1), F(2), true},
            {Op::JLT_F, F(2), F(2), false},
            {Op::JLE_F, F(2), F(2), true},
            {Op::JNLT_F, F(2), F(1), true},
            {Op::JNLT_F, F(1), F(2), false},
            {Op::JNLE_F, F(2), F(2), false},
            {Op::JNLE_F, F(3), F(2), true},
            // with a NaN the "not less" jumps are taken but the "less" jumps are not.
            {Op::JLT_F, F(nan), F(1), false},
            {Op::JLE_F, F(nan), F(1), false},
            {Op::JNLT_F, F(nan), F(1), true},
            {Op::JNLE_F, F(nan), F(1), true},
        };
        for (const auto& c : cases)
        {
            Program program;
            Assembler as(program);
            as.BeginFunction("f", 2, 3);
            const auto taken = as.NewLabel();
            as.Branch(c.op, 0, 1, taken);
            as.EmitImm(Op::LOADI, 2, 0);
            as.Emit(Op::RET, 2);
            as.Bind(taken);
            as.EmitImm(Op::LOADI, 2, 1);
            as.Emit(Op::RET, 2);
            as.EndFunction();

            VM vm(256, 8);
            std::string error;
            TEST_REQUIRE(vm.Load(&program, &error));
            TEST_REQUIRE((script::CallOrFail(vm, 0, {c.a, c.b}).i == 1) == c.taken);
        }
    }

    // bool jumps
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 2, 3);
        const auto yes = as.NewLabel();
        const auto no  = as.NewLabel();
        as.Branch(Op::JT, 0, yes);
        as.Branch(Op::JF, 1, no);
        as.EmitImm(Op::LOADI, 2, 10);    // false, true
        as.Emit(Op::RET, 2);
        as.Bind(yes);
        as.EmitImm(Op::LOADI, 2, 20);    // true, any
        as.Emit(Op::RET, 2);
        as.Bind(no);
        as.EmitImm(Op::LOADI, 2, 30);    // false, false
        as.Emit(Op::RET, 2);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0, {I(1), I(0)}).i == 20);
        TEST_REQUIRE(script::CallOrFail(vm, 0, {I(1), I(1)}).i == 20);
        TEST_REQUIRE(script::CallOrFail(vm, 0, {I(0), I(1)}).i == 10);
        TEST_REQUIRE(script::CallOrFail(vm, 0, {I(0), I(0)}).i == 30);
    }

    // constants, moves and immediates
    {
        Program program;
        Assembler as(program);
        const auto k = as.AddConstant(1.0f, 2.0f, 3.0f, 4.0f);
        as.BeginFunction("f", 0, 3);
        as.Emit(Op::LOADK, 0, k);
        as.Emit(Op::MOV, 1, 0);
        as.EmitImm(Op::LOADI, 2, -123456);
        as.Emit(Op::RET, 1);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        const auto ret = script::CallOrFail(vm, 0);
        TEST_REQUIRE(ret.v[0] == 1.0f && ret.v[1] == 2.0f && ret.v[2] == 3.0f && ret.v[3] == 4.0f);
    }
}

void unit_test_calls()
{
    TEST_CASE(test::Type::Feature)

    // recursive fibonacci. also tests that the caller's registers
    // below the argument window are preserved over the call.
    {
        Program program;
        Assembler as(program);
        const auto fib = as.BeginFunction("fib", 1, 5);
        const auto base = as.NewLabel();
        as.EmitImm(Op::LOADI, 1, 2);
        as.Branch(Op::JLT_I, 0, 1, base);
        as.Emit(Op::ADDI_I, 2, 0, static_cast<uint16_t>(-1));
        as.Emit(Op::CALL, 2, fib);                    // r2 = fib(n-1)
        as.Emit(Op::ADDI_I, 3, 0, static_cast<uint16_t>(-2));
        as.Emit(Op::CALL, 3, fib);                    // r3 = fib(n-2)
        as.Emit(Op::ADD_I, 0, 2, 3);
        as.Emit(Op::RET, 0);
        as.Bind(base);
        as.Emit(Op::RET, 0);
        as.EndFunction();

        VM vm(64 * 1024, 64);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, fib, {I(0)}).i == 0);
        TEST_REQUIRE(script::CallOrFail(vm, fib, {I(1)}).i == 1);
        TEST_REQUIRE(script::CallOrFail(vm, fib, {I(10)}).i == 55);
        TEST_REQUIRE(script::CallOrFail(vm, fib, {I(20)}).i == 6765);
    }

    // call a function with several parameters, and a void function
    {
        Program program;
        Assembler as(program);
        const auto madd = as.BeginFunction("madd", 3, 3);   // a * b + c
        as.Emit(Op::MUL_F, 0, 0, 1);
        as.Emit(Op::ADD_F, 0, 0, 2);
        as.Emit(Op::RET, 0);
        as.EndFunction();

        const auto nop = as.BeginFunction("nop", 0, 1);
        as.Emit(Op::RET0);
        as.EndFunction();

        const auto main = as.BeginFunction("main", 1, 6);
        as.Emit(Op::MOV, 1, 0);          // window at r1: (x, 2, 3)
        as.EmitImm(Op::LOADI, 2, 2);
        as.Emit(Op::I2F, 2, 2);
        as.EmitImm(Op::LOADI, 3, 3);
        as.Emit(Op::I2F, 3, 3);
        as.Emit(Op::CALL, 1, madd);
        as.Emit(Op::CALL, 4, nop);
        as.Emit(Op::RET, 1);
        as.EndFunction();

        VM vm(1024, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, main, {F(5.0f)}).f == 13.0f);

        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction("madd", &index) && index == madd);
        TEST_REQUIRE(!program.FindFunction("nope", &index));
    }
}

void unit_test_vector_ops()
{
    TEST_CASE(test::Type::Feature)

    // vec2
    {
        const auto v = RunBinary(Op::MAKE_V2, F(1.0f), F(2.0f));
        TEST_REQUIRE(v.v[0] == 1.0f && v.v[1] == 2.0f && v.v[2] == 0.0f && v.v[3] == 0.0f);
    }

    // vec3 and vec4 are built from consecutive registers
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("v3", 3, 4);
        as.Emit(Op::MAKE_V3, 3, 0);
        as.Emit(Op::RET, 3);
        as.EndFunction();
        as.BeginFunction("v4", 4, 5);
        as.Emit(Op::MAKE_V4, 4, 0);
        as.Emit(Op::RET, 4);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        const auto a = script::CallOrFail(vm, 0, {F(1), F(2), F(3)});
        TEST_REQUIRE(a.v[0] == 1.0f && a.v[1] == 2.0f && a.v[2] == 3.0f && a.v[3] == 0.0f);
        const auto b = script::CallOrFail(vm, 1, {F(1), F(2), F(3), F(4)});
        TEST_REQUIRE(b.v[0] == 1.0f && b.v[1] == 2.0f && b.v[2] == 3.0f && b.v[3] == 4.0f);
    }

    const auto a = MakeSlot(1.0f, 2.0f, 3.0f, 4.0f);
    const auto b = MakeSlot(5.0f, 6.0f, 7.0f, 8.0f);

    {
        const auto r = RunBinary(Op::ADD_V, a, b);
        TEST_REQUIRE(r.v[0] == 6.0f && r.v[1] == 8.0f && r.v[2] == 10.0f && r.v[3] == 12.0f);
    }
    {
        const auto r = RunBinary(Op::SUB_V, a, b);
        TEST_REQUIRE(r.v[0] == -4.0f && r.v[1] == -4.0f && r.v[2] == -4.0f && r.v[3] == -4.0f);
    }
    {
        const auto r = RunBinary(Op::MUL_V, a, b);
        TEST_REQUIRE(r.v[0] == 5.0f && r.v[1] == 12.0f && r.v[2] == 21.0f && r.v[3] == 32.0f);
    }
    {
        const auto r = RunBinary(Op::DIV_V, b, a);
        TEST_REQUIRE(r.v[0] == 5.0f && r.v[1] == 3.0f && r.v[2] == 7.0f/3.0f && r.v[3] == 2.0f);
    }
    {
        const auto r = RunBinary(Op::MUL_VF, a, F(2.0f));
        TEST_REQUIRE(r.v[0] == 2.0f && r.v[1] == 4.0f && r.v[2] == 6.0f && r.v[3] == 8.0f);
    }
    {
        const auto r = RunBinary(Op::DIV_VF, a, F(2.0f));
        TEST_REQUIRE(r.v[0] == 0.5f && r.v[1] == 1.0f && r.v[2] == 1.5f && r.v[3] == 2.0f);
    }
    {
        const auto r = RunUnary(Op::NEG_V, a);
        TEST_REQUIRE(r.v[0] == -1.0f && r.v[1] == -2.0f && r.v[2] == -3.0f && r.v[3] == -4.0f);
    }

    TEST_REQUIRE(RunBinary(Op::DOT_V2, a, b).f == 17.0f);
    TEST_REQUIRE(RunBinary(Op::DOT_V3, a, b).f == 38.0f);
    TEST_REQUIRE(RunBinary(Op::DOT_V4, a, b).f == 70.0f);
    TEST_REQUIRE(Near(RunUnary(Op::LEN_V2, MakeSlot(3.0f, 4.0f)).f, 5.0f));
    TEST_REQUIRE(Near(RunUnary(Op::LEN_V3, MakeSlot(2.0f, 3.0f, 6.0f)).f, 7.0f));
    TEST_REQUIRE(Near(RunUnary(Op::LEN_V4, MakeSlot(1.0f, 2.0f, 2.0f, 4.0f)).f, 5.0f));

    {
        const auto r = RunUnary(Op::NORM_V2, MakeSlot(3.0f, 4.0f));
        TEST_REQUIRE(Near(r.v[0], 0.6f) && Near(r.v[1], 0.8f) && r.v[2] == 0.0f && r.v[3] == 0.0f);
    }
    {
        const auto r = RunUnary(Op::NORM_V3, MakeSlot(2.0f, 3.0f, 6.0f));
        TEST_REQUIRE(Near(r.v[0], 2.0f/7.0f) && Near(r.v[1], 3.0f/7.0f) && Near(r.v[2], 6.0f/7.0f) && r.v[3] == 0.0f);
    }
    {
        const auto r = RunUnary(Op::NORM_V4, MakeSlot(1.0f, 2.0f, 2.0f, 4.0f));
        TEST_REQUIRE(Near(r.v[0], 0.2f) && Near(r.v[1], 0.4f) && Near(r.v[2], 0.4f) && Near(r.v[3], 0.8f));
    }
    {
        // x cross y = z
        const auto r = RunBinary(Op::CROSS_V3, MakeSlot(1.0f, 0.0f, 0.0f), MakeSlot(0.0f, 1.0f, 0.0f));
        TEST_REQUIRE(r.v[0] == 0.0f && r.v[1] == 0.0f && r.v[2] == 1.0f && r.v[3] == 0.0f);
    }

    // lanes
    for (unsigned lane=0; lane<4; ++lane)
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("get", 1, 2);
        as.Emit(Op::GET_LANE, 1, 0, lane);
        as.Emit(Op::RET, 1);
        as.EndFunction();
        as.BeginFunction("set", 2, 2);
        as.Emit(Op::SET_LANE, 0, 1, lane);
        as.Emit(Op::RET, 0);
        as.EndFunction();

        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(script::CallOrFail(vm, 0, {a}).f == a.v[lane]);
        const auto r = script::CallOrFail(vm, 1, {a, F(99.0f)});
        for (unsigned i=0; i<4; ++i)
            TEST_REQUIRE(r.v[i] == (i == lane ? 99.0f : a.v[i]));
    }

    // the destination register may be the same as a source register
    {
        Program program;
        Assembler as(program);
        as.BeginFunction("f", 2, 2);
        as.Emit(Op::ADD_V, 0, 0, 0);
        as.Emit(Op::MUL_VF, 0, 0, 1);
        as.Emit(Op::RET, 0);
        as.EndFunction();
        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        const auto r = script::CallOrFail(vm, 0, {a, F(0.5f)});
        TEST_REQUIRE(r.v[0] == 1.0f && r.v[1] == 2.0f && r.v[2] == 3.0f && r.v[3] == 4.0f);
    }
}

namespace {
struct Counter {
    int value = 0;
    float scale = 1.0f;
    glm::vec2 pos = {0.0f, 0.0f};

    void Add(int amount)                 { value += amount; }
    int Get() const                      { return value; }
    float GetScale() const               { return scale; }
    void SetScale(float s)               { scale = s; }
    bool IsPositive() const              { return value > 0; }
    void SetPos(const glm::vec2& p)      { pos = p; }
    glm::vec2 GetPos() const             { return pos; }
    glm::vec3 Scaled(glm::vec3 v, float s) const { return v * s * scale; }
    perma_ptr<Counter> Self()            { return this; }
    void Merge(Counter& other)           { value += other.value; other.value = 0; }
    void Combine(const Counter* other)   { value += other->value; }
    unsigned Mask(unsigned a, unsigned b) const { return a & b; }
};

unsigned FreeAdd(unsigned a, unsigned b)
{ return a + b; }

glm::vec4 FreeVec(const glm::vec4& v, bool negate)
{ return negate ? -v : v; }
} // namespace

Slot Obj(void* ptr)
{ return MakeSlot(ptr); }

void unit_test_natives()
{
    TEST_CASE(test::Type::Feature)

    Registry registry;
    registry.BindClass<Counter>("Counter", Usage::Ref);
    const auto add     = registry.BindMethod<&Counter::Add>("Counter.Add");
    const auto get     = registry.BindMethod<&Counter::Get>("Counter.Get");
    const auto scale   = registry.BindMethod<&Counter::GetScale>("Counter.GetScale");
    const auto setsc   = registry.BindMethod<&Counter::SetScale>("Counter.SetScale");
    const auto ispos   = registry.BindMethod<&Counter::IsPositive>("Counter.IsPositive");
    const auto setpos  = registry.BindMethod<&Counter::SetPos>("Counter.SetPos");
    const auto getpos  = registry.BindMethod<&Counter::GetPos>("Counter.GetPos");
    const auto scaled  = registry.BindMethod<&Counter::Scaled>("Counter.Scaled");
    const auto self    = registry.BindMethod<&Counter::Self>("Counter.Self");
    const auto merge   = registry.BindMethod<&Counter::Merge>("Counter.Merge");
    const auto combine = registry.BindMethod<&Counter::Combine>("Counter.Combine");
    const auto mask    = registry.BindMethod<&Counter::Mask>("Counter.Mask");
    const auto fadd    = registry.BindMethod<&FreeAdd>("FreeAdd");
    const auto fvec    = registry.BindMethod<&FreeVec>("FreeVec");

    // the descriptors can be used by the compiler to check the calls
    TEST_REQUIRE(registry.Count() == 14);
    {
        uint32_t index = 0;
        TEST_REQUIRE(registry.Find("Counter.Scaled", &index));
        TEST_REQUIRE(index == scaled);
        TEST_REQUIRE(!registry.Find("Counter.Nope", &index));

        const auto& desc = registry.Get(scaled);
        TEST_REQUIRE(desc.name == "Counter.Scaled");
        TEST_REQUIRE(desc.ret == Type::Vec3);
        TEST_REQUIRE(desc.params.size() == 3);
        TEST_REQUIRE(desc.params[0] == Type::Object);
        TEST_REQUIRE(desc.params[1] == Type::Vec3);
        TEST_REQUIRE(desc.params[2] == Type::Float);
        TEST_REQUIRE(desc.self_class == ClassTag<Counter>());
        TEST_REQUIRE(desc.self_class != ClassTag<int>());

        const auto& f = registry.Get(fadd);
        TEST_REQUIRE(f.ret == Type::Unsigned);
        TEST_REQUIRE(f.params.size() == 2);
        TEST_REQUIRE(f.self_class == nullptr);

        TEST_REQUIRE(registry.Get(add).ret == Type::Void);
        TEST_REQUIRE(registry.Get(ispos).ret == Type::Bool);
        TEST_REQUIRE(registry.Get(self).ret == Type::Object);
        TEST_REQUIRE(registry.Get(merge).params[1] == Type::Object);
        TEST_REQUIRE(registry.Get(fvec).params[0] == Type::Vec4);
        TEST_REQUIRE(registry.Get(fvec).params[1] == Type::Bool);
    }

    Program program;
    program.registry = &registry;
    Assembler as(program);

    // c.Add(n); return c.Get()
    const auto f_add = as.BeginFunction("f_add", 2, 4);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::MOV, 3, 1);
    as.Emit(Op::CALL_NATIVE, 2, add, 2);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::CALL_NATIVE, 2, get, 2);
    as.Emit(Op::RET, 2);
    as.EndFunction();

    // c.SetPos(c.GetPos() + vec2(1, 2) * dt). The return value of a native call
    // is written over its first argument.
    const auto k = as.AddConstant(1.0f, 2.0f);
    const auto f_pos = as.BeginFunction("f_pos", 2, 6);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::CALL_NATIVE, 2, getpos, 2);   // r2 = pos
    as.Emit(Op::LOADK, 3, k);
    as.Emit(Op::MUL_VF, 3, 3, 1);
    as.Emit(Op::ADD_V, 3, 2, 3);              // r3 = pos + (1, 2) * dt
    as.Emit(Op::MOV, 4, 0);
    as.Emit(Op::MOV, 5, 3);
    as.Emit(Op::CALL_NATIVE, 4, setpos, 4);
    as.Emit(Op::RET0);
    as.EndFunction();

    // return c.Scaled(v, s)
    const auto f_scaled = as.BeginFunction("f_scaled", 3, 6);
    as.Emit(Op::MOV, 3, 0);
    as.Emit(Op::MOV, 4, 1);
    as.Emit(Op::MOV, 5, 2);
    as.Emit(Op::CALL_NATIVE, 3, scaled, 3);
    as.Emit(Op::RET, 3);
    as.EndFunction();

    // c.SetScale(s); return c.GetScale()
    const auto f_scale = as.BeginFunction("f_scale", 2, 4);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::MOV, 3, 1);
    as.Emit(Op::CALL_NATIVE, 2, setsc, 2);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::CALL_NATIVE, 2, scale, 2);
    as.Emit(Op::RET, 2);
    as.EndFunction();

    // return c.IsPositive()
    const auto f_ispos = as.BeginFunction("f_ispos", 1, 2);
    as.Emit(Op::MOV, 1, 0);
    as.Emit(Op::CALL_NATIVE, 1, ispos, 1);
    as.Emit(Op::RET, 1);
    as.EndFunction();

    // objects returned from natives, and passed by reference and by pointer.
    // a.Self().Merge(*b); a.Combine(b)
    const auto f_objects = as.BeginFunction("f_objects", 2, 5);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::CALL_NATIVE, 2, self, 2);      // r2 = a->Self()
    as.Emit(Op::MOV, 3, 1);
    as.Emit(Op::CALL_NATIVE, 2, merge, 2);     // r2.Merge(b) takes args r2, r3
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::MOV, 3, 1);
    as.Emit(Op::CALL_NATIVE, 2, combine, 2);
    as.Emit(Op::RET0);
    as.EndFunction();

    // return FreeAdd(a, b)
    const auto f_free = as.BeginFunction("f_free", 2, 4);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::MOV, 3, 1);
    as.Emit(Op::CALL_NATIVE, 2, fadd, 2);
    as.Emit(Op::RET, 2);
    as.EndFunction();

    // return c.Mask(a, b)
    const auto f_mask = as.BeginFunction("f_mask", 3, 6);
    as.Emit(Op::MOV, 3, 0);
    as.Emit(Op::MOV, 4, 1);
    as.Emit(Op::MOV, 5, 2);
    as.Emit(Op::CALL_NATIVE, 3, mask, 3);
    as.Emit(Op::RET, 3);
    as.EndFunction();

    // return FreeVec(v, negate)
    const auto f_vec = as.BeginFunction("f_vec", 2, 4);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::MOV, 3, 1);
    as.Emit(Op::CALL_NATIVE, 2, fvec, 2);
    as.Emit(Op::RET, 2);
    as.EndFunction();

    VM vm(1024, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));

    Counter c;
    TEST_REQUIRE(script::CallOrFail(vm, f_add, {Obj(&c), I(5)}).i == 5);
    TEST_REQUIRE(script::CallOrFail(vm, f_add, {Obj(&c), I(-2)}).i == 3);
    TEST_REQUIRE(c.value == 3);

    script::CallOrFail(vm, f_pos, {Obj(&c), F(2.0f)});
    TEST_REQUIRE(c.pos == glm::vec2(2.0f, 4.0f));
    script::CallOrFail(vm, f_pos, {Obj(&c), F(0.5f)});
    TEST_REQUIRE(c.pos == glm::vec2(2.5f, 5.0f));

    TEST_REQUIRE(script::CallOrFail(vm, f_scale, {Obj(&c), F(3.0f)}).f == 3.0f);
    TEST_REQUIRE(c.scale == 3.0f);
    {
        const auto r = script::CallOrFail(vm, f_scaled, {Obj(&c), MakeSlot(1.0f, 2.0f, 3.0f), F(2.0f)});
        TEST_REQUIRE(r.v[0] == 6.0f && r.v[1] == 12.0f && r.v[2] == 18.0f && r.v[3] == 0.0f);
    }

    TEST_REQUIRE(script::CallOrFail(vm, f_ispos, {Obj(&c)}).i == 1);
    c.value = 0;
    TEST_REQUIRE(script::CallOrFail(vm, f_ispos, {Obj(&c)}).i == 0);

    {
        Counter a, b;
        a.value = 1;
        b.value = 10;
        script::CallOrFail(vm, f_objects, {Obj(&a), Obj(&b)});
        // a.Merge(b) moves b's value into a, then a.Combine(b) adds b (now 0)
        TEST_REQUIRE(a.value == 11);
        TEST_REQUIRE(b.value == 0);
    }

    TEST_REQUIRE(script::CallOrFail(vm, f_free, {U(40), U(2)}).u == 42u);
    TEST_REQUIRE(script::CallOrFail(vm, f_mask, {Obj(&c), U(0xff0u), U(0x0ffu)}).u == 0x0f0u);
    {
        const auto r = script::CallOrFail(vm, f_vec, {MakeSlot(1.0f, 2.0f, 3.0f, 4.0f), I(1)});
        TEST_REQUIRE(r.v[0] == -1.0f && r.v[1] == -2.0f && r.v[2] == -3.0f && r.v[3] == -4.0f);
        const auto q = script::CallOrFail(vm, f_vec, {MakeSlot(1.0f, 2.0f, 3.0f, 4.0f), I(0)});
        TEST_REQUIRE(q.v[0] == 1.0f && q.v[3] == 4.0f);
    }

    // the disassembler names the functions, instructions and natives
    const auto text = Disassemble(program);
    TEST_REQUIRE(text.find("f_pos") != std::string::npos);
    TEST_REQUIRE(text.find("CALL_NATIVE") != std::string::npos);
    TEST_REQUIRE(text.find("Counter.GetPos") != std::string::npos);
}

namespace {
Instr Ins(Op op, unsigned a = 0, unsigned b = 0, unsigned c = 0)
{
    Instr instr;
    instr.op = static_cast<uint16_t>(op);
    instr.a  = static_cast<uint16_t>(a);
    instr.b  = static_cast<uint16_t>(b);
    instr.c  = static_cast<uint16_t>(c);
    return instr;
}

Program Single(std::vector<Instr> code, uint16_t num_regs = 4, uint16_t num_params = 0)
{
    Program program;
    Function fn;
    fn.name       = "f";
    fn.code       = std::move(code);
    fn.num_regs   = num_regs;
    fn.num_params = num_params;
    program.functions.push_back(std::move(fn));
    return program;
}
} // namespace

namespace {
// natives with all kinds of integers
size_t SizeEcho(size_t v)                       { return v; }
uint32_t U32Echo(uint32_t v)                    { return v; }
int32_t I32Echo(int32_t v)                      { return v; }
uint8_t ByteAdd(uint8_t a, uint8_t b)           { return static_cast<uint8_t>(a + b); }
int8_t SByteEcho(int8_t v)                      { return v; }
uint16_t U16Echo(uint16_t v)                    { return v; }
short ShortEcho(short v)                        { return v; }
int64_t WideNeg(int64_t v)                      { return -v; }
uint64_t WideAdd(uint64_t a, uint64_t b)        { return a + b; }
long long LongLongEcho(long long v)             { return v; }
unsigned long ULongEcho(unsigned long v)        { return v; }
size_t SizeFromConstRef(const size_t& v)        { return v + 1; }

// run a native with 1 or 2 arguments, the result is the first register of
// its window.
Slot RunNative(const Registry& registry, const char* name, Slot a)
{
    uint32_t index = 0;
    TEST_REQUIRE(registry.Find(name, &index));
    Program program;
    program.registry = &registry;
    Assembler as(program);
    as.BeginFunction("f", 1, 2);
    as.Emit(Op::MOV, 1, 0);
    as.Emit(Op::CALL_NATIVE, 1, index, 1);
    as.Emit(Op::RET, 1);
    as.EndFunction();
    VM vm(256, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));
    return script::CallOrFail(vm, 0, {a});
}

Slot RunNative(const Registry& registry, const char* name, Slot a, Slot b)
{
    uint32_t index = 0;
    TEST_REQUIRE(registry.Find(name, &index));
    Program program;
    program.registry = &registry;
    Assembler as(program);
    as.BeginFunction("f", 2, 4);
    as.Emit(Op::MOV, 2, 0);
    as.Emit(Op::MOV, 3, 1);
    as.Emit(Op::CALL_NATIVE, 2, index, 2);
    as.Emit(Op::RET, 2);
    as.EndFunction();
    VM vm(256, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));
    return script::CallOrFail(vm, 0, {a, b});
}
} // namespace

// The pointers that the host gives to the natives when it binds them.
namespace {
struct Offset {
    int value = 0;
    int Add(int a, const Offset* extra) const { return a + value + extra->value; }
};
int FreeWithCookie(int a, const Offset* offset) { return a * 10 + offset->value; }
int LibraryWithCookie(int a, Offset* offset) { return a + offset->value; }
} // namespace

void unit_test_native_cookie()
{
    TEST_CASE(test::Type::Feature)

    Offset seven;
    seven.value = 7;
    Offset hundred;
    hundred.value = 100;

    Registry registry;
    // a free function: the cookie is the last parameter and not a parameter of the script
    const auto free_index = registry.BindMethod<&FreeWithCookie>("FreeWithCookie", &seven);
    // the same function bound twice with different pointers
    registry.BindMethod<&FreeWithCookie>("FreeWithCookie2", &hundred);
    // a const pointer
    registry.BindMethod<&FreeWithCookie>("FreeWithConstCookie", static_cast<const Offset*>(&seven));
    registry.BindFunction<&LibraryWithCookie>("lib", "Add", &hundred);

    const auto& desc = registry.Get(free_index);
    TEST_REQUIRE(desc.params.size() == 1);
    TEST_REQUIRE(desc.params[0] == Type::Int);
    TEST_REQUIRE(desc.ret == Type::Int);

    TEST_REQUIRE(RunNative(registry, "FreeWithCookie", I(3)).i == 37);
    TEST_REQUIRE(RunNative(registry, "FreeWithCookie2", I(3)).i == 130);
    TEST_REQUIRE(RunNative(registry, "FreeWithConstCookie", I(4)).i == 47);
    // the cookie lives in the host, the host can change what it points to
    seven.value = 8;
    TEST_REQUIRE(RunNative(registry, "FreeWithCookie", I(3)).i == 38);

    uint32_t lib_index = 0;
    TEST_REQUIRE(registry.Find("lib.Add", &lib_index));
    TEST_REQUIRE(registry.Get(lib_index).params.size() == 1);
    TEST_REQUIRE(RunNative(registry, "lib.Add", I(5)).i == 105);

    // a method of a class that has the cookie. The object is the first parameter in the script.
    Registry methods;
    methods.BindClass<Offset>("Offset", Usage::Ref);
    methods.BindMethod<&Offset::Add>("Offset.Add", &hundred);
    uint32_t add_index = 0;
    TEST_REQUIRE(methods.Find("Offset.Add", &add_index));
    TEST_REQUIRE(methods.Get(add_index).params.size() == 2);
    TEST_REQUIRE(methods.Get(add_index).params[0] == Type::Object);
    TEST_REQUIRE(methods.Get(add_index).params[1] == Type::Int);
    Offset self;
    self.value = 1;
    TEST_REQUIRE(RunNative(methods, "Offset.Add", MakeSlot(static_cast<void*>(&self)), I(5)).i == 106);
}

void unit_test_native_integers()
{
    TEST_CASE(test::Type::Feature)

    // The language has two integer types, int and unsigned. The C++ integers
    // are mapped to them by their signedness.
    static_assert(detail::IsIntegerType<int>);
    static_assert(detail::IsIntegerType<size_t>);
    static_assert(detail::IsIntegerType<uint8_t>);
    static_assert(detail::IsIntegerType<int64_t>);
    static_assert(detail::IsIntegerType<unsigned long long>);
    static_assert(!detail::IsIntegerType<bool>);
    static_assert(!detail::IsIntegerType<char>);
    static_assert(!detail::IsIntegerType<wchar_t>);
    static_assert(!detail::IsIntegerType<float>);
    static_assert(detail::TypeOf<int>() == Type::Int);
    static_assert(detail::TypeOf<short>() == Type::Int);
    static_assert(detail::TypeOf<signed char>() == Type::Int);
    static_assert(detail::TypeOf<long>() == Type::Int);
    static_assert(detail::TypeOf<long long>() == Type::Int);
    static_assert(detail::TypeOf<const int64_t&>() == Type::Int);
    static_assert(detail::TypeOf<unsigned>() == Type::Unsigned);
    static_assert(detail::TypeOf<size_t>() == Type::Unsigned);
    static_assert(detail::TypeOf<uint8_t>() == Type::Unsigned);
    static_assert(detail::TypeOf<unsigned short>() == Type::Unsigned);
    static_assert(detail::TypeOf<unsigned long long>() == Type::Unsigned);
    static_assert(detail::TypeOf<const size_t&>() == Type::Unsigned);
    static_assert(detail::TypeOf<bool>() == Type::Bool);

    Registry registry;
    registry.BindMethod<&SizeEcho>("SizeEcho");
    registry.BindMethod<&U32Echo>("U32Echo");
    registry.BindMethod<&I32Echo>("I32Echo");
    registry.BindMethod<&ByteAdd>("ByteAdd");
    registry.BindMethod<&SByteEcho>("SByteEcho");
    registry.BindMethod<&U16Echo>("U16Echo");
    registry.BindMethod<&ShortEcho>("ShortEcho");
    registry.BindMethod<&WideNeg>("WideNeg");
    registry.BindMethod<&WideAdd>("WideAdd");
    registry.BindMethod<&LongLongEcho>("LongLongEcho");
    registry.BindMethod<&ULongEcho>("ULongEcho");
    registry.BindMethod<&SizeFromConstRef>("SizeFromConstRef");

    // the descriptors that the compiler checks the calls with
    const struct {
        const char* name;
        Type ret;
        Type param;
    } types[] = {
        {"SizeEcho",   Type::Unsigned, Type::Unsigned},
        {"U32Echo",    Type::Unsigned, Type::Unsigned},
        {"I32Echo",    Type::Int,      Type::Int},
        {"ByteAdd",    Type::Unsigned, Type::Unsigned},
        {"SByteEcho",  Type::Int,      Type::Int},
        {"U16Echo",    Type::Unsigned, Type::Unsigned},
        {"ShortEcho",  Type::Int,      Type::Int},
        {"WideNeg",    Type::Int,      Type::Int},
        {"WideAdd",    Type::Unsigned, Type::Unsigned},
        {"LongLongEcho", Type::Int,    Type::Int},
        {"ULongEcho",  Type::Unsigned, Type::Unsigned},
        {"SizeFromConstRef", Type::Unsigned, Type::Unsigned},
    };
    for (const auto& t : types)
    {
        uint32_t index = 0;
        TEST_REQUIRE(registry.Find(t.name, &index));
        const auto& desc = registry.Get(index);
        TEST_REQUIRE(desc.ret == t.ret);
        TEST_REQUIRE(desc.params[0] == t.param);
    }

    // values go across as they are, also the extremes of the narrower C++ types
    // and the whole range of the script's integers.
    const uint32_t umax = std::numeric_limits<uint32_t>::max();
    const int32_t imax = std::numeric_limits<int32_t>::max();
    const int32_t imin = std::numeric_limits<int32_t>::min();
    for (uint32_t v : {0u, 1u, 255u, 65535u, 0x7fffffffu, 0x80000000u, umax})
    {
        TEST_REQUIRE(RunNative(registry, "SizeEcho", U(v)).u == v);
        TEST_REQUIRE(RunNative(registry, "U32Echo", U(v)).u == v);
        TEST_REQUIRE(RunNative(registry, "ULongEcho", U(v)).u == v);
    }
    for (int32_t v : {0, 1, -1, 127, -128, 32767, -32768, imax, imin})
    {
        TEST_REQUIRE(RunNative(registry, "I32Echo", I(v)).i == v);
        TEST_REQUIRE(RunNative(registry, "LongLongEcho", I(v)).i == v);
    }
    TEST_REQUIRE(RunNative(registry, "ByteAdd", U(100), U(155)).u == 255u);
    TEST_REQUIRE(RunNative(registry, "ByteAdd", U(255), U(0)).u == 255u);
    TEST_REQUIRE(RunNative(registry, "U16Echo", U(65535)).u == 65535u);
    TEST_REQUIRE(RunNative(registry, "SByteEcho", I(-128)).i == -128);
    TEST_REQUIRE(RunNative(registry, "SByteEcho", I(127)).i == 127);
    TEST_REQUIRE(RunNative(registry, "ShortEcho", I(-32768)).i == -32768);
    TEST_REQUIRE(RunNative(registry, "ShortEcho", I(32767)).i == 32767);
    TEST_REQUIRE(RunNative(registry, "WideNeg", I(5)).i == -5);
    TEST_REQUIRE(RunNative(registry, "WideNeg", I(-7)).i == 7);
    TEST_REQUIRE(RunNative(registry, "WideNeg", I(imax)).i == -imax);
    TEST_REQUIRE(RunNative(registry, "WideAdd", U(0x80000000u), U(0x7fffffffu)).u == umax);
    TEST_REQUIRE(RunNative(registry, "WideAdd", U(1), U(2)).u == 3u);
    TEST_REQUIRE(RunNative(registry, "SizeFromConstRef", U(41)).u == 42u);
    // a wide C++ integer takes the script's value without loss. The 64 bit
    // sum above 32 bits is not representable so it is a programming error
    // to return it, and not tested here.
}

static Slot D(double v)   { return MakeSlot(v); }
static Slot S(const char* text)
{ return MakeSlot(StringRef {text, static_cast<uint32_t>(std::strlen(text))}); }
static std::string Text(const Slot& slot)
{ return std::string(slot.s.data ? slot.s.data : "", slot.s.size); }

// Run an instruction and return the string that it makes. (The string is in the
// memory of the VM so it has to be copied before the VM is gone.)
std::string RunStringOp(Op op, Slot a, Slot b)
{
    Program program;
    Assembler as(program);
    as.BeginFunction("f", 2, 3);
    as.Emit(op, 2, 0, 1);
    as.Emit(Op::RET, 2);
    as.EndFunction();
    VM vm(256, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));
    return Text(script::CallOrFail(vm, 0, {a, b}));
}

std::string RunStringOp(Op op, Slot a)
{
    Program program;
    Assembler as(program);
    as.BeginFunction("f", 1, 2);
    as.Emit(op, 1, 0);
    as.Emit(Op::RET, 1);
    as.EndFunction();
    VM vm(256, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));
    return Text(script::CallOrFail(vm, 0, {a}));
}

void unit_test_double_ops()
{
    TEST_CASE(test::Type::Feature)

    // a double has the digits that a float doesn't. 0.1 + 0.2 isn't 0.3, and
    // the difference is not what a float shows.
    TEST_REQUIRE(RunBinary(Op::ADD_D, D(0.1), D(0.2)).d == 0.1 + 0.2);
    TEST_REQUIRE(RunBinary(Op::ADD_D, D(0.1), D(0.2)).d != 0.3);
    TEST_REQUIRE(RunBinary(Op::SUB_D, D(1.5), D(2.0)).d == -0.5);
    TEST_REQUIRE(RunBinary(Op::MUL_D, D(1.5), D(2.0)).d == 3.0);
    TEST_REQUIRE(RunBinary(Op::DIV_D, D(1.0), D(3.0)).d == 1.0 / 3.0);
    TEST_REQUIRE(RunBinary(Op::MIN_D, D(3.0), D(2.0)).d == 2.0);
    TEST_REQUIRE(RunBinary(Op::MAX_D, D(3.0), D(2.0)).d == 3.0);
    TEST_REQUIRE(RunUnary(Op::NEG_D, D(3.0)).d == -3.0);
    TEST_REQUIRE(RunUnary(Op::ABS_D, D(-3.0)).d == 3.0);
    TEST_REQUIRE(RunUnary(Op::FLOOR_D, D(-3.5)).d == -4.0);
    TEST_REQUIRE(RunUnary(Op::CEIL_D, D(-3.5)).d == -3.0);
    TEST_REQUIRE(RunUnary(Op::SQRT_D, D(2.0)).d == std::sqrt(2.0));
    TEST_REQUIRE(RunUnary(Op::SIN_D, D(1.0)).d == std::sin(1.0));
    TEST_REQUIRE(RunUnary(Op::COS_D, D(1.0)).d == std::cos(1.0));
    TEST_REQUIRE(RunUnary(Op::TAN_D, D(1.0)).d == std::tan(1.0));
    TEST_REQUIRE(RunUnary(Op::ASIN_D, D(0.5)).d == std::asin(0.5));
    TEST_REQUIRE(RunUnary(Op::ACOS_D, D(0.5)).d == std::acos(0.5));
    TEST_REQUIRE(RunUnary(Op::EXP_D, D(1.5)).d == std::exp(1.5));
    TEST_REQUIRE(RunUnary(Op::LOG_D, D(2.5)).d == std::log(2.5));
    TEST_REQUIRE(RunBinary(Op::ATAN2_D, D(1.0), D(-2.0)).d == std::atan2(1.0, -2.0));
    TEST_REQUIRE(RunBinary(Op::FMOD_D, D(-7.5), D(2.0)).d == -1.5);
    TEST_REQUIRE(RunBinary(Op::POW_D, D(2.0), D(0.5)).d == std::pow(2.0, 0.5));

    // the float functions that were added
    TEST_REQUIRE(RunUnary(Op::CEIL_F, F(-3.5f)).f == -3.0f);
    TEST_REQUIRE(RunUnary(Op::TAN_F, F(1.0f)).f == std::tan(1.0f));
    TEST_REQUIRE(RunUnary(Op::ASIN_F, F(0.5f)).f == std::asin(0.5f));
    TEST_REQUIRE(RunUnary(Op::ACOS_F, F(0.5f)).f == std::acos(0.5f));
    TEST_REQUIRE(RunUnary(Op::EXP_F, F(1.5f)).f == std::exp(1.5f));
    TEST_REQUIRE(RunUnary(Op::LOG_F, F(2.5f)).f == std::log(2.5f));

    const double nan = std::numeric_limits<double>::quiet_NaN();
    TEST_REQUIRE(RunBinary(Op::EQ_D, D(1.0), D(1.0)).i == 1);
    TEST_REQUIRE(RunBinary(Op::NE_D, D(1.0), D(1.0)).i == 0);
    TEST_REQUIRE(RunBinary(Op::LT_D, D(1.0), D(2.0)).i == 1);
    TEST_REQUIRE(RunBinary(Op::LE_D, D(2.0), D(2.0)).i == 1);
    TEST_REQUIRE(RunBinary(Op::EQ_D, D(nan), D(nan)).i == 0);
    TEST_REQUIRE(RunBinary(Op::NE_D, D(nan), D(nan)).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_D, D(nan), D(1.0)).i == 0);
    // two doubles that differ by less than a float can tell
    TEST_REQUIRE(RunBinary(Op::EQ_D, D(1.0), D(1.0 + 1e-12)).i == 0);

    // conversions
    TEST_REQUIRE(RunUnary(Op::F2D, F(0.1f)).d == static_cast<double>(0.1f));
    TEST_REQUIRE(RunUnary(Op::D2F, D(0.1)).f == 0.1f);
    TEST_REQUIRE(RunUnary(Op::I2D, I(-5)).d == -5.0);
    TEST_REQUIRE(RunUnary(Op::U2D, U(0xffffffffu)).d == 4294967295.0);
    TEST_REQUIRE(RunUnary(Op::D2I, D(-3.9)).i == -3);
    TEST_REQUIRE(RunUnary(Op::D2I, D(2147483647.5)).i == 2147483647);
    TEST_REQUIRE(RunUnary(Op::D2I, D(-2147483648.0)).i == std::numeric_limits<int32_t>::min());

    // all the compare and branch instructions. NaN included.
    {
        struct Case {
            Op op;
            double a;
            double b;
            bool taken;
        };
        const Case cases[] = {
            {Op::JEQ_D, 1, 1, true},  {Op::JEQ_D, 1, 2, false}, {Op::JEQ_D, nan, nan, false},
            {Op::JNE_D, 1, 2, true},  {Op::JNE_D, 1, 1, false}, {Op::JNE_D, nan, 1, true},
            {Op::JLT_D, 1, 2, true},  {Op::JLT_D, 2, 2, false}, {Op::JLT_D, nan, 1, false},
            {Op::JLE_D, 2, 2, true},  {Op::JLE_D, 3, 2, false}, {Op::JLE_D, nan, 1, false},
            {Op::JNLT_D, 2, 1, true}, {Op::JNLT_D, 1, 2, false}, {Op::JNLT_D, nan, 1, true},
            {Op::JNLE_D, 3, 2, true}, {Op::JNLE_D, 2, 2, false}, {Op::JNLE_D, nan, 1, true},
            // the difference of a double
            {Op::JEQ_D, 1.0, 1.0 + 1e-12, false},
        };
        for (const auto& c : cases)
        {
            Program program;
            Assembler as(program);
            as.BeginFunction("f", 2, 3);
            const auto taken = as.NewLabel();
            as.Branch(c.op, 0, 1, taken);
            as.EmitImm(Op::LOADI, 2, 0);
            as.Emit(Op::RET, 2);
            as.Bind(taken);
            as.EmitImm(Op::LOADI, 2, 1);
            as.Emit(Op::RET, 2);
            as.EndFunction();
            VM vm(256, 8);
            std::string error;
            TEST_REQUIRE(vm.Load(&program, &error));
            TEST_REQUIRE((script::CallOrFail(vm, 0, {D(c.a), D(c.b)}).i == 1) == c.taken);
        }
    }
}

void unit_test_string_ops()
{
    TEST_CASE(test::Type::Feature)

    // concatenation, also with empty strings
    TEST_REQUIRE(RunStringOp(Op::CONCAT, S("foo"), S("bar")) == "foobar");
    TEST_REQUIRE(RunStringOp(Op::CONCAT, S(""), S("bar")) == "bar");
    TEST_REQUIRE(RunStringOp(Op::CONCAT, S("foo"), S("")) == "foo");
    TEST_REQUIRE(RunStringOp(Op::CONCAT, S(""), S("")) == "");
    TEST_REQUIRE(RunStringOp(Op::CONCAT, MakeSlot(StringRef {nullptr, 0}), S("x")) == "x");
    // the bytes are not terminated, only the length matters
    {
        const char buffer[] = "abcdef";
        const auto a = MakeSlot(StringRef {buffer, 3});
        const auto b = MakeSlot(StringRef {buffer + 3, 2});
        TEST_REQUIRE(RunStringOp(Op::CONCAT, a, b) == "abcde");
    }
    // zero bytes are bytes
    {
        const char buffer[] = {'a', '\0', 'b'};
        const auto a = MakeSlot(StringRef {buffer, 3});
        TEST_REQUIRE(RunStringOp(Op::CONCAT, a, a) == std::string("a\0ba\0b", 6));
    }

    // comparisons compare the bytes
    TEST_REQUIRE(RunBinary(Op::EQ_S, S("abc"), S("abc")).i == 1);
    TEST_REQUIRE(RunBinary(Op::EQ_S, S("abc"), S("abd")).i == 0);
    TEST_REQUIRE(RunBinary(Op::EQ_S, S("abc"), S("ab")).i == 0);
    TEST_REQUIRE(RunBinary(Op::EQ_S, S(""), MakeSlot(StringRef {nullptr, 0})).i == 1);
    TEST_REQUIRE(RunBinary(Op::NE_S, S("abc"), S("abd")).i == 1);
    TEST_REQUIRE(RunBinary(Op::NE_S, S("abc"), S("abc")).i == 0);
    TEST_REQUIRE(RunBinary(Op::LT_S, S("abc"), S("abd")).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_S, S("abd"), S("abc")).i == 0);
    TEST_REQUIRE(RunBinary(Op::LT_S, S("ab"), S("abc")).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_S, S("abc"), S("abc")).i == 0);
    TEST_REQUIRE(RunBinary(Op::LE_S, S("abc"), S("abc")).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_S, S(""), S("a")).i == 1);
    TEST_REQUIRE(RunBinary(Op::LT_S, S("a"), S("")).i == 0);
    // the bytes are unsigned. (0xff is larger than 'a')
    TEST_REQUIRE(RunBinary(Op::LT_S, S("a"), S("\xff")).i == 1);

    TEST_REQUIRE(RunUnary(Op::LEN_S, S("hello")).u == 5);
    TEST_REQUIRE(RunUnary(Op::LEN_S, S("")).u == 0);

    // the text of the numbers
    TEST_REQUIRE(RunStringOp(Op::TOSTR_I, I(0)) == "0");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_I, I(-123)) == "-123");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_I, I(std::numeric_limits<int32_t>::min())) == "-2147483648");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_U, U(0xffffffffu)) == "4294967295");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_B, I(1)) == "true");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_B, I(0)) == "false");
    // a float is the shortest text that gives the same number. A whole number has a .0
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(1.5f)) == "1.5");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(5.0f)) == "5.0");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(-5.0f)) == "-5.0");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(0.1f)) == "0.1");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(0.0f)) == "0.0");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(1e20f)) == "1e+20");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(std::numeric_limits<float>::infinity())) == "inf");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_F, F(-std::numeric_limits<float>::infinity())) == "-inf");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_D, D(0.1)) == "0.1");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_D, D(0.1 + 0.2)) == "0.30000000000000004");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_D, D(100.0)) == "100.0");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_D, D(1e100)) == "1e+100");
    TEST_REQUIRE(RunStringOp(Op::TOSTR_D, D(36000.016)) == "36000.016");
    TEST_REQUIRE(Contains(RunStringOp(Op::TOSTR_F, F(std::numeric_limits<float>::quiet_NaN())), "nan"));
}

void unit_test_global_strings()
{
    TEST_CASE(test::Type::Feature)

    // A string that is stored in a script variable is copied and it lives
    // as long as the variable holds it. The strings that are made while a script
    // runs are gone when the next call begins.
    Program program;
    Assembler as(program);
    const auto k_a = as.AddConstant(program.AddString("hello"));
    program.num_globals = 2;

    // set(string s): G0 = s .. "!" (the result is made in the VM's memory)
    const auto set = as.BeginFunction("set", 1, 3);
    as.Emit(Op::LOADK, 1, as.AddConstant(program.AddString("!")));
    as.Emit(Op::CONCAT, 2, 0, 1);
    as.Emit(Op::STOREG_S, 0, 2);
    as.Emit(Op::RET0);
    as.EndFunction();

    // get() : string = G0
    const auto get = as.BeginFunction("get", 0, 1);
    as.Emit(Op::LOADG, 0, 0);
    as.Emit(Op::RET, 0);
    as.EndFunction();

    // churn(): makes a lot of strings, which uses the memory of the VM.
    const auto churn = as.BeginFunction("churn", 0, 4);
    as.Emit(Op::LOADK, 0, k_a);
    as.EmitImm(Op::LOADI, 1, 0);
    as.EmitImm(Op::LOADI, 2, 200);
    const auto loop = as.NewLabel();
    const auto done = as.NewLabel();
    as.Bind(loop);
    as.Branch(Op::JLE_I, 2, 1, done);
    as.Emit(Op::CONCAT, 3, 0, 0);
    as.Emit(Op::ADDI_I, 1, 1, 1);
    as.Jump(loop);
    as.Bind(done);
    as.Emit(Op::RET0);
    as.EndFunction();

    // reassign(): G1 = G1 .. G1, and the old value is used after the assignment
    const auto reassign = as.BeginFunction("reassign", 0, 4);
    as.Emit(Op::LOADG, 0, 1);
    as.Emit(Op::CONCAT, 1, 0, 0);
    as.Emit(Op::STOREG_S, 1, 1);
    as.Emit(Op::CONCAT, 2, 0, 1);    // the old value is still good
    as.Emit(Op::RET, 2);
    as.EndFunction();

    // init(): G1 = "ab"
    const auto init = as.BeginFunction("init", 0, 2);
    as.Emit(Op::LOADK, 0, as.AddConstant(program.AddString("ab")));
    as.Emit(Op::STOREG_S, 1, 0);
    as.Emit(Op::RET0);
    as.EndFunction();

    VM vm(256, 8);
    std::string error;
    TEST_REQUIRE(vm.Load(&program, &error));
    vm.Initialize();

    // the variables start as the empty string
    TEST_REQUIRE(Text(script::CallOrFail(vm, get)) == "");

    script::CallOrFail(vm, set, {S("world")});
    TEST_REQUIRE(Text(script::CallOrFail(vm, get)) == "world!");
    // the string of the variable is not in the memory that is reset
    for (int i=0; i<5; ++i)
    {
        script::CallOrFail(vm, churn);
        TEST_REQUIRE(Text(script::CallOrFail(vm, get)) == "world!");
    }
    // the value that is stored is a copy: the source can go away
    {
        char buffer[8] = "temp";
        script::CallOrFail(vm, set, {MakeSlot(StringRef {buffer, 4})});
        std::memset(buffer, 'x', sizeof(buffer));
        TEST_REQUIRE(Text(script::CallOrFail(vm, get)) == "temp!");
    }
    // assigning an empty string
    script::CallOrFail(vm, set, {S("")});
    TEST_REQUIRE(Text(script::CallOrFail(vm, get)) == "!");

    // a string is replaced while the call is still using the old one
    script::CallOrFail(vm, init);
    TEST_REQUIRE(Text(script::CallOrFail(vm, reassign)) == "ab" "abab");
    TEST_REQUIRE(Text(script::CallOrFail(vm, reassign)) == "abab" "abababab");

    // Initialize begins from the start
    TEST_REQUIRE(vm.Initialize());
    TEST_REQUIRE(Text(script::CallOrFail(vm, get)) == "");
}

namespace {
// natives with strings
size_t StringLength(std::string_view text)               { return text.size(); }
std::string Shout(const std::string& text)               { return text + "!"; }
std::string_view Middle(std::string_view text)           { return text.substr(1, text.size() - 2); }
bool StartsWith(std::string_view text, std::string_view prefix)
{ return text.substr(0, prefix.size()) == prefix; }
std::string Repeat(std::string text, unsigned count)     { std::string out; for (unsigned i=0; i<count; ++i) out += text; return out; }
const std::string& Constant()                            { static const std::string text = "constant"; return text; }
double Half(double v)                                    { return v * 0.5; }
} // namespace

void unit_test_native_strings_and_doubles()
{
    TEST_CASE(test::Type::Feature)

    static_assert(detail::TypeOf<std::string>() == Type::String);
    static_assert(detail::TypeOf<std::string_view>() == Type::String);
    static_assert(detail::TypeOf<const std::string&>() == Type::String);
    static_assert(detail::TypeOf<double>() == Type::Double);
    static_assert(detail::TypeOf<const double&>() == Type::Double);
    static_assert(detail::IsValueType<std::string>::value);
    static_assert(!detail::IsIntegerType<double>);

    Registry registry;
    registry.BindMethod<&StringLength>("StringLength");
    registry.BindMethod<&Shout>("Shout");
    registry.BindMethod<&Middle>("Middle");
    registry.BindMethod<&StartsWith>("StartsWith");
    registry.BindMethod<&Repeat>("Repeat");
    registry.BindMethod<&Constant>("Constant");
    registry.BindMethod<&Half>("Half");

    uint32_t index = 0;
    TEST_REQUIRE(registry.Find("Repeat", &index));
    TEST_REQUIRE(registry.Get(index).ret == Type::String);
    TEST_REQUIRE(registry.Get(index).params[0] == Type::String);
    TEST_REQUIRE(registry.Get(index).params[1] == Type::Unsigned);
    TEST_REQUIRE(registry.Find("Half", &index));
    TEST_REQUIRE(registry.Get(index).ret == Type::Double);
    TEST_REQUIRE(registry.Get(index).params[0] == Type::Double);

    // the strings that the natives return are copied to the VM's memory
    const auto run = [&](const char* name, Slot a) {
        uint32_t index = 0;
        TEST_REQUIRE(registry.Find(name, &index));
        Program program;
        program.registry = &registry;
        Assembler as(program);
        as.BeginFunction("f", 1, 2);
        as.Emit(Op::MOV, 1, 0);
        as.Emit(Op::CALL_NATIVE, 1, index, 1);
        as.Emit(Op::RET, 1);
        as.EndFunction();
        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        const auto ret = script::CallOrFail(vm, 0, {a});
        // the result is valid until the next call
        return std::make_pair(ret.u, Text(ret));
    };
    TEST_REQUIRE(run("StringLength", S("hello")).first == 5);
    TEST_REQUIRE(run("StringLength", S("")).first == 0);
    TEST_REQUIRE(run("Shout", S("hey")).second == "hey!");
    TEST_REQUIRE(run("Middle", S("abcde")).second == "bcd");
    TEST_REQUIRE(run("Constant", I(0)).second == "constant");
    TEST_REQUIRE(RunNative(registry, "StartsWith", S("foobar"), S("foo")).i == 1);
    TEST_REQUIRE(RunNative(registry, "StartsWith", S("foobar"), S("bar")).i == 0);
    TEST_REQUIRE(RunNative(registry, "StartsWith", S(""), S("")).i == 1);
    {
        Program program;
        program.registry = &registry;
        Assembler as(program);
        uint32_t repeat = 0;
        TEST_REQUIRE(registry.Find("Repeat", &repeat));
        as.BeginFunction("f", 2, 4);
        as.Emit(Op::MOV, 2, 0);
        as.Emit(Op::MOV, 3, 1);
        as.Emit(Op::CALL_NATIVE, 2, repeat, 2);
        as.Emit(Op::RET, 2);
        as.EndFunction();
        VM vm(256, 8);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(Text(script::CallOrFail(vm, 0, {S("ab"), U(3)})) == "ababab");
        TEST_REQUIRE(Text(script::CallOrFail(vm, 0, {S("ab"), U(0)})) == "");
    }
    TEST_REQUIRE(RunNative(registry, "Half", D(5.0)).d == 2.5);
    TEST_REQUIRE(RunNative(registry, "Half", D(0.1 + 0.2)).d == (0.1 + 0.2) * 0.5);
}

namespace {
// counts what the allocator asks of its backend
size_t g_backend_allocs = 0;
size_t g_backend_frees = 0;
void* CountingAllocate(size_t size, size_t alignment)
{
    ++g_backend_allocs;
    return ::operator new(size, std::align_val_t(alignment));
}
void CountingRelease(void* ptr, size_t, size_t alignment)
{
    ++g_backend_frees;
    ::operator delete(ptr, std::align_val_t(alignment));
}
} // namespace

void unit_test_allocator()
{
    TEST_CASE(test::Type::Feature)

    using Tag = Allocator::Tag;
    // nothing is left allocated by the other tests, the numbers are from now on
    TEST_REQUIRE(Allocator::GetTotalInUse() == 0);

    // every tag has its own counters
    void* a = Allocator::Allocate(Tag::Persistent, 100);
    void* b = Allocator::Allocate(Tag::Persistent, 50, 1);
    void* c = Allocator::Allocate(Tag::Arena, 1000);
    TEST_REQUIRE(a && b && c);
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 150);
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).count == 2);
    TEST_REQUIRE(Allocator::GetStats(Tag::Arena).in_use == 1000);
    TEST_REQUIRE(Allocator::GetStats(Tag::Arena).count == 1);
    TEST_REQUIRE(Allocator::GetTotalInUse() == 1150);
    std::memset(a, 1, 100);
    std::memset(c, 2, 1000);

    Allocator::Free(Tag::Persistent, a, 100);
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 50);
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).count == 1);
    // the high water mark stays
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).high_water >= 150);
    Allocator::Free(Tag::Persistent, b, 50, 1);
    Allocator::Free(Tag::Arena, c, 1000);
    Allocator::Free(Tag::Arena, nullptr, 10);
    TEST_REQUIRE(Allocator::GetTotalInUse() == 0);
    TEST_REQUIRE(Allocator::Allocate(Tag::Arena, 0) == nullptr);

    // alignment
    for (size_t alignment : {1u, 8u, 16u, 32u, 64u, 256u})
    {
        void* p = Allocator::Allocate(Tag::Persistent, 40, alignment);
        TEST_REQUIRE(p);
        TEST_REQUIRE(reinterpret_cast<uintptr_t>(p) % alignment == 0);
        Allocator::Free(Tag::Persistent, p, 40, alignment);
    }

    // the limit of a tag is for that tag only
    Allocator::SetLimit(Tag::Persistent, 100);
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).limit == 100);
    void* p1 = Allocator::Allocate(Tag::Persistent, 60);
    TEST_REQUIRE(p1);
    TEST_REQUIRE(Allocator::Allocate(Tag::Persistent, 41) == nullptr);
    // a failed allocation counts for nothing
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 60);
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).count == 1);
    void* p2 = Allocator::Allocate(Tag::Persistent, 40);
    TEST_REQUIRE(p2);
    TEST_REQUIRE(Allocator::Allocate(Tag::Persistent, 1) == nullptr);
    void* other = Allocator::Allocate(Tag::Arena, 100000);
    TEST_REQUIRE(other);
    Allocator::Free(Tag::Arena, other, 100000);
    // giving the memory back makes room
    Allocator::Free(Tag::Persistent, p1, 60);
    void* p3 = Allocator::Allocate(Tag::Persistent, 50);
    TEST_REQUIRE(p3);
    // a limit that is lower than what is in use frees nothing and refuses more
    Allocator::SetLimit(Tag::Persistent, 10);
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 90);
    TEST_REQUIRE(Allocator::Allocate(Tag::Persistent, 1) == nullptr);
    Allocator::Free(Tag::Persistent, p2, 40);
    Allocator::Free(Tag::Persistent, p3, 50);
    Allocator::SetLimit(Tag::Persistent, 0);
    TEST_REQUIRE(Allocator::GetTotalInUse() == 0);

    // the block that gives the memory back
    {
        MemoryBlock block(Tag::Persistent, 64);
        TEST_REQUIRE(block && block.Size() == 64);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 64);
        MemoryBlock moved(std::move(block));
        TEST_REQUIRE(!block && moved && Allocator::GetStats(Tag::Persistent).in_use == 64);
        MemoryBlock other_block(Tag::Persistent, 16);
        moved = std::move(other_block);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 16);
    }
    TEST_REQUIRE(Allocator::GetTotalInUse() == 0);
    {
        Allocator::SetLimit(Tag::Persistent, 8);
        MemoryBlock too_big(Tag::Persistent, 16);
        TEST_REQUIRE(!too_big && too_big.Size() == 0);
        Allocator::SetLimit(Tag::Persistent, 0);
    }

    // another allocator can be used
    g_backend_allocs = 0;
    g_backend_frees = 0;
    Allocator::Backend counting;
    counting.allocate = &CountingAllocate;
    counting.release  = &CountingRelease;
    Allocator::SetBackend(counting);
    {
        MemoryBlock block(Tag::Arena, 128);
        TEST_REQUIRE(block);
        TEST_REQUIRE(g_backend_allocs == 1 && g_backend_frees == 0);
    }
    TEST_REQUIRE(g_backend_allocs == 1 && g_backend_frees == 1);
    Allocator::ResetBackend();

    TEST_REQUIRE(!Allocator::Report().empty());
    TEST_REQUIRE(std::string(Allocator::TagName(Tag::Arena)) == "arena");
}

// The arenas get their memory from the allocator, with the tag of the arenas, and the limit of the
// tag is for all of them.
void unit_test_arena_uses_the_allocator()
{
    TEST_CASE(test::Type::Feature)

    using Tag = Allocator::Tag;
    TEST_REQUIRE(Allocator::GetStats(Tag::Arena).in_use == 0);
    {
        Arena first(100000);
        Arena second(100000);
        TEST_REQUIRE(first.Allocate(10));
        TEST_REQUIRE(second.Allocate(10));
        // a chunk of 4 KiB each, and it is counted for both
        TEST_REQUIRE(Allocator::GetStats(Tag::Arena).count == 2);
        TEST_REQUIRE(Allocator::GetStats(Tag::Arena).in_use == 2 * 4096);
        // more chunks, the sizes grow
        TEST_REQUIRE(first.Allocate(5000));
        TEST_REQUIRE(Allocator::GetStats(Tag::Arena).count == 3);
        // reset keeps the first chunk and gives the others back
        first.Reset();
        TEST_REQUIRE(Allocator::GetStats(Tag::Arena).count == 2);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == 0);

        // the limit of the tag is the memory of all the arenas, not the bytes of one
        Allocator::SetLimit(Tag::Arena, Allocator::GetStats(Tag::Arena).in_use + 100);
        // fits in what the arena has
        TEST_REQUIRE(first.Allocate(100));
        // needs a new chunk and the tag has no room: the same as the arena's own limit
        TEST_REQUIRE(first.Allocate(100000 - 1000) == nullptr);
        TEST_REQUIRE(second.Allocate(8000) == nullptr);
        Allocator::SetLimit(Tag::Arena, 0);
        TEST_REQUIRE(first.Allocate(8000));
    }
    TEST_REQUIRE(Allocator::GetStats(Tag::Arena).in_use == 0);
    TEST_REQUIRE(Allocator::GetStats(Tag::Arena).count == 0);
}

void unit_test_arena()
{
    TEST_CASE(test::Type::Feature)

    Arena arena(1000);
    TEST_REQUIRE(arena.Allocate(0) == nullptr);
    char* a = arena.Allocate(10);
    char* b = arena.Allocate(10);
    TEST_REQUIRE(a && b && a != b);
    std::memset(a, 1, 10);
    std::memset(b, 2, 10);
    TEST_REQUIRE(a[9] == 1 && b[0] == 2);
    TEST_REQUIRE(arena.GetUsed() == 20);

    // more than a chunk
    char* big = arena.Allocate(900);
    TEST_REQUIRE(big);
    std::memset(big, 3, 900);
    TEST_REQUIRE(a[0] == 1);
    TEST_REQUIRE(arena.GetUsed() == 920);

    // the limit
    TEST_REQUIRE(arena.Allocate(81) == nullptr);
    TEST_REQUIRE(arena.Allocate(80) != nullptr);
    TEST_REQUIRE(arena.Allocate(1) == nullptr);

    // reset frees all, and it can be used again.
    arena.Reset();
    TEST_REQUIRE(arena.GetUsed() == 0);
    char* c = arena.Allocate(1000);
    TEST_REQUIRE(c);
    std::memset(c, 4, 1000);

    // copies
    arena.Reset();
    const auto copy = arena.Copy("hello");
    TEST_REQUIRE(copy.size == 5 && std::memcmp(copy.data, "hello", 5) == 0);
    const auto empty = arena.Copy("");
    TEST_REQUIRE(empty.size == 0 && empty.data == nullptr);
}

namespace {
struct MatrixNatives {
    static float Trace(const glm::mat3& m, float s) { return s * (m[0][0] + m[1][1] + m[2][2]); }
    static glm::mat4 Make(float v) { return glm::mat4(v); }
};
} // namespace

void unit_test_verifier()
{
    TEST_CASE(test::Type::Feature)

    std::string error;

    // a valid program passes.
    {
        auto program = Single({Ins(Op::ADD_I, 0, 1, 2), Ins(Op::RET, 0)});
        TEST_REQUIRE(Verify(program, &error));
        VM vm(64, 4);
        TEST_REQUIRE(vm.Load(&program, &error));
    }

    // an empty program is ok. nothing to run.
    {
        Program program;
        TEST_REQUIRE(Verify(program, &error));
    }

    ExpectRejected(Single({}), "no code");
    ExpectRejected(Single({Ins(Op::RET0)}, 1, 2), "more parameters");
    ExpectRejected(Single({Ins(Op::ADD_I, 0, 1, 4), Ins(Op::RET0)}), "out of range");
    ExpectRejected(Single({Ins(Op::MOV, 9, 1), Ins(Op::RET0)}), "out of range");

    {
        Instr bad;
        bad.op = 60000;
        ExpectRejected(Single({bad, Ins(Op::RET0)}), "invalid opcode");
    }

    // an unused operand must be zero
    ExpectRejected(Single({Ins(Op::NOP, 1), Ins(Op::RET0)}), "not zero");
    ExpectRejected(Single({Ins(Op::MOV, 0, 1, 1), Ins(Op::RET0)}), "not zero");

    // constants, functions, natives
    ExpectRejected(Single({Ins(Op::LOADK, 0, 3), Ins(Op::RET0)}), "constant");
    ExpectRejected(Single({Ins(Op::CALL, 0, 7), Ins(Op::RET0)}), "function 7");
    ExpectRejected(Single({Ins(Op::CALL_NATIVE, 0, 0, 0), Ins(Op::RET0)}), "native");

    // lanes
    ExpectRejected(Single({Ins(Op::GET_LANE, 0, 1, 4), Ins(Op::RET0)}), "lane");
    ExpectRejected(Single({Ins(Op::SET_LANE, 0, 1, 7), Ins(Op::RET0)}), "lane");

    // vectors are built from several consecutive registers.
    ExpectRejected(Single({Ins(Op::MAKE_V3, 0, 2), Ins(Op::RET0)}, 4), "out of range");
    ExpectRejected(Single({Ins(Op::MAKE_V4, 0, 1), Ins(Op::RET0)}, 4), "out of range");
    {
        auto program = Single({Ins(Op::MAKE_V3, 0, 1), Ins(Op::MAKE_V4, 0, 0), Ins(Op::RET0)}, 4);
        TEST_REQUIRE(Verify(program, &error));
    }

    // jumps
    {
        Instr jmp = Ins(Op::JMP);
        jmp.SetImm32(5);
        ExpectRejected(Single({jmp, Ins(Op::RET0)}), "outside");
        jmp.SetImm32(-2);
        ExpectRejected(Single({jmp, Ins(Op::RET0)}), "outside");
        // the jump may not go past the last instruction either.
        jmp.SetImm32(1);
        ExpectRejected(Single({jmp, Ins(Op::RET0)}), "outside");
        jmp.SetImm32(0);
        TEST_REQUIRE(Verify(Single({jmp, Ins(Op::RET0)}), &error));
        // and a backwards jump to the very first instruction is ok
        jmp.SetImm32(-1);
        TEST_REQUIRE(Verify(Single({jmp}), &error));
    }
    ExpectRejected(Single({Ins(Op::JLT_I, 0, 1, static_cast<uint16_t>(-10)), Ins(Op::RET0)}), "outside");
    ExpectRejected(Single({Ins(Op::JLT_I, 0, 1, 5), Ins(Op::RET0)}), "outside");
    TEST_REQUIRE(Verify(Single({Ins(Op::JLT_I, 0, 1, 0), Ins(Op::RET0)}), &error));

    // the function must end with a terminator
    ExpectRejected(Single({Ins(Op::ADD_I, 0, 1, 2)}), "run off");
    ExpectRejected(Single({Ins(Op::RET0), Ins(Op::NOP)}), "run off");

    // call windows
    {
        Program program;
        Function callee;
        callee.name = "callee";
        callee.num_params = 2;
        callee.num_regs = 2;
        callee.code = {Ins(Op::RET, 0)};
        Function caller;
        caller.name = "caller";
        caller.num_regs = 3;
        caller.code = {Ins(Op::CALL, 2, 0), Ins(Op::RET0)};   // r2, r3 are needed but r3 does not exist
        program.functions = {callee, caller};
        ExpectRejected(program, "out of range");
        program.functions[1].code = {Ins(Op::CALL, 1, 0), Ins(Op::RET0)};
        TEST_REQUIRE(Verify(program, &error));
    }

    // native call windows are checked against the native's parameters
    {
        Registry registry;
        registry.BindClass<Counter>("Counter", Usage::Ref);
        registry.BindMethod<&Counter::Mask>("Counter.Mask");    // 3 parameters
        auto program = Single({Ins(Op::CALL_NATIVE, 0, 0, 2), Ins(Op::RET0)}, 4);
        program.registry = &registry;
        ExpectRejected(program, "out of range");
        program.functions[0].code[0] = Ins(Op::CALL_NATIVE, 0, 0, 1);
        TEST_REQUIRE(Verify(program, &error));
    }

    // a matrix is a window of 2, 3 or 4 registers
    ExpectRejected(Single({Ins(Op::M_ADD_4, 0, 1, 2), Ins(Op::RET0)}, 5), "out of range");
    ExpectRejected(Single({Ins(Op::M_ADD_4, 1, 0, 0), Ins(Op::RET0)}, 4), "out of range");
    ExpectRejected(Single({Ins(Op::M_ADD_3, 0, 2, 0), Ins(Op::RET0)}, 4), "out of range");
    ExpectRejected(Single({Ins(Op::M_ADD_2, 0, 0, 3), Ins(Op::RET0)}, 4), "out of range");
    ExpectRejected(Single({Ins(Op::M_TRANS_3, 2, 0), Ins(Op::RET0)}, 4), "out of range");
    ExpectRejected(Single({Ins(Op::M_MULV_2, 0, 3, 0), Ins(Op::RET0)}, 4), "out of range");
    ExpectRejected(Single({Ins(Op::M_COL_4, 0, 1, 0), Ins(Op::RET0)}, 4), "out of range");
    TEST_REQUIRE(Verify(Single({Ins(Op::M_ADD_4, 0, 0, 0), Ins(Op::RET0)}, 4), &error));
    TEST_REQUIRE(Verify(Single({Ins(Op::M_ADD_3, 0, 1, 0), Ins(Op::RET0)}, 4), &error));
    TEST_REQUIRE(Verify(Single({Ins(Op::M_ADD_2, 0, 2, 1), Ins(Op::RET0)}, 4), &error));
    TEST_REQUIRE(Verify(Single({Ins(Op::M_MULV_4, 3, 0, 3), Ins(Op::M_COL_4, 0, 0, 3), Ins(Op::RET0)}, 4), &error));
    // the unused operands are zero
    ExpectRejected(Single({Ins(Op::M_NEG_2, 0, 0, 1), Ins(Op::RET0)}, 4), "not zero");

    // the natives that take and return matrices: the registers of the window
    {
        Registry registry;
        registry.BindMethod<&MatrixNatives::Trace>("Trace");   // (mat3, float): 4 registers
        registry.BindMethod<&MatrixNatives::Make>("Make");     // (float) : mat4
        auto program = Single({Ins(Op::CALL_NATIVE, 0, 0, 2), Ins(Op::RET0)}, 5);
        program.registry = &registry;
        ExpectRejected(program, "out of range");
        program.functions[0].code[0] = Ins(Op::CALL_NATIVE, 0, 0, 1);
        TEST_REQUIRE(Verify(program, &error));
        // the result is 4 registers
        program.functions[0].code[0] = Ins(Op::CALL_NATIVE, 2, 1, 0);
        ExpectRejected(program, "out of range");
        program.functions[0].code[0] = Ins(Op::CALL_NATIVE, 1, 1, 0);
        TEST_REQUIRE(Verify(program, &error));
    }

    // the error says where the problem is.
    {
        auto program = Single({Ins(Op::NOP), Ins(Op::ADD_I, 0, 1, 99), Ins(Op::RET0)});
        TEST_REQUIRE(!Verify(program, &error));
        TEST_REQUIRE(error.find("function 'f'") != std::string::npos);
        TEST_REQUIRE(error.find("instruction 1") != std::string::npos);
    }

    // the VM does not load a program that does not verify.
    {
        auto program = Single({Ins(Op::ADD_I, 0, 1, 99), Ins(Op::RET0)});
        VM vm(64, 4);
        TEST_REQUIRE(!vm.Load(&program, &error));
        TEST_REQUIRE(!error.empty());
    }
}

EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_integer_ops();
    unit_test_bitwise_ops();
    unit_test_arrays_in_memory();
    unit_test_vectors_in_memory();
    unit_test_dicts_in_memory();
    unit_test_float_ops();
    unit_test_control_flow();
    unit_test_calls();
    unit_test_vector_ops();
    unit_test_natives();
    unit_test_native_integers();
    unit_test_native_cookie();
    unit_test_double_ops();
    unit_test_string_ops();
    unit_test_global_strings();
    unit_test_native_strings_and_doubles();
    unit_test_arena();
    unit_test_allocator();
    unit_test_arena_uses_the_allocator();
    unit_test_verifier();
    return 0;
}
) // TEST_MAIN
