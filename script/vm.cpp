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

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>

#include "warnpush.h"
#  include <glm/glm.hpp>
#include "warnpop.h"

#include "base/assert.h"
#include "script/native.h"
#include "script/dict.h"
#include "script/verify.h"
#include "script/vm.h"

// Computed goto gives every instruction handler its own indirect jump which
// the CPU can predict much better than the single shared jump of a switch.
// The portable switch based dispatch is used when it's not available or
// when forced with SCRIPT_FORCE_SWITCH_DISPATCH.
#if (defined(__GNUC__) || defined(__clang__)) && !defined(SCRIPT_FORCE_SWITCH_DISPATCH)
#  define SCRIPT_COMPUTED_GOTO 1
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define SCRIPT_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#  define SCRIPT_UNLIKELY(x) (x)
#endif

namespace {
// The matrices of the VM are windows of registers, a column in every register.
// That is the layout of glm so the operations are the operations of glm.
template<int N>
glm::mat<N, N, float> LoadMatrix(const script::Slot* slots)
{
    glm::mat<N, N, float> m;
    for (int c=0; c<N; ++c)
        for (int r=0; r<N; ++r)
            m[c][r] = slots[c].v[r];
    return m;
}
template<int N>
void StoreMatrix(script::Slot* slots, const glm::mat<N, N, float>& m)
{
    for (int c=0; c<N; ++c)
    {
        // the lanes that the matrix doesn't use are zero (see Slot)
        slots[c] = script::MakeSlot(0);
        for (int r=0; r<N; ++r)
            slots[c].v[r] = m[c][r];
    }
}
template<int N>
glm::vec<N, float> LoadVector(const script::Slot& slot)
{
    glm::vec<N, float> v;
    for (int i=0; i<N; ++i)
        v[i] = slot.v[i];
    return v;
}
template<int N>
script::Slot MakeVector(const glm::vec<N, float>& v)
{
    script::Slot slot = script::MakeSlot(0);
    for (int i=0; i<N; ++i)
        slot.v[i] = v[i];
    return slot;
}
} // namespace

namespace script
{

namespace {

// A script error that is thrown from the place where it was found up to TryCall.
// The text is the complete message with the call stack.
struct Failure {
    std::string text;
};

// Compare the bytes of the strings, like strcmp does.
int CompareStrings(const StringRef& a, const StringRef& b)
{
    const uint32_t size = std::min(a.size, b.size);
    if (size)
    {
        const int result = std::memcmp(a.data, b.data, size);
        if (result)
            return result;
    }
    return a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
}

// The text of the numbers. The functions write the text to the
// buffer (of at least 64 bytes) and return its size.
size_t FormatInt(char* buffer, int32_t value)
{ return static_cast<size_t>(std::to_chars(buffer, buffer + 64, value).ptr - buffer); }

size_t FormatUnsigned(char* buffer, uint32_t value)
{ return static_cast<size_t>(std::to_chars(buffer, buffer + 64, value).ptr - buffer); }

// The shortest text that gives the same number back, like 0.1 and 1e+20. A
// whole number gets a ".0" so that the text is a float, like in Lua.
template<typename T>
size_t FormatReal(char* buffer, T value)
{
    char* end = std::to_chars(buffer, buffer + 60, value).ptr;
    bool looks_like_an_int = true;
    for (const char* ch = buffer; ch != end; ++ch)
    {
        if (*ch == '.' || *ch == 'e' || *ch == 'n' || *ch == 'i')
            looks_like_an_int = false;
    }
    if (looks_like_an_int)
    {
        *end++ = '.';
        *end++ = '0';
    }
    return static_cast<size_t>(end - buffer);
}

} // namespace

VM::VM(size_t stack_slots, size_t max_frames, size_t arena_limit)
  : mStack(std::make_unique<Slot[]>(stack_slots))
  , mArena(arena_limit)
  , mFrames(std::make_unique<Frame[]>(max_frames))
  , mStackSize(stack_slots)
  , mMaxFrames(max_frames)
{}

VM::~VM()
{
    ReleaseGlobalVectors();
}

void VM::ReleaseGlobalVectors()
{
    auto* bytes = reinterpret_cast<char*>(mGlobalBytes.data());
    for (const auto offset : mGlobalVectors)
        VectorRelease(reinterpret_cast<VectorHeader*>(bytes + offset));
    mGlobalVectors.clear();
}

bool VM::Load(const Program* program, std::string* error)
{
    ASSERT(program);
    ASSERT(!mRunning);
    if (!Verify(*program, error))
        return false;
    mProgram = program;
    mGlobals.assign(program->num_globals, MakeSlot(0));
    ResetGlobalArrays();
    mGlobalStrings.clear();
    mGlobalStrings.resize(program->num_globals);
    mGraveyard.clear();
    mLinks.assign(program->externals.size(), ExternalLink {});
    mNilHostGlobals.assign(program->registry ? program->registry->GlobalCount() : 0, MakeSlot(0));
    mHostGlobals = mNilHostGlobals.data();
    return true;
}

bool VM::LinkExternal(uint32_t index, VM* target, std::string* error)
{
    ASSERT(mProgram);
    ASSERT(!mRunning);
    ASSERT(index < mProgram->externals.size());
    const auto& external = mProgram->externals[index];
    const auto fail = [&](const std::string& message) {
        if (error)
            *error = "'" + external.module + "." + external.function + "' " + message;
        return false;
    };
    if (!target || !target->mProgram)
        return fail("cannot be linked, the script has not been loaded");
    if (target == this)
        return fail("cannot be linked, a script cannot import itself");
    uint32_t function = 0;
    if (!target->mProgram->FindFunction(external.function, &function))
        return fail("does not exist in the script");
    const auto& callee = target->mProgram->functions[function];
    if (!callee.exported)
        return fail("is not exported by the script");
    if (callee.signature != external.signature)
        return fail("has changed: the script was compiled against different parameters or return type");
    mLinks[index] = ExternalLink {target, function};
    return true;
}

// Run a function of another script. The other VM has its own stack, arena and
// variables so this is a plain call from the host's point of view. A script
// that is already running can't be called (the VMs are not re-entrant).
void VM::CallExternal(uint32_t index, Slot* window, const Function* fn, const Instr* pc, const Frame* top)
{
    const auto& link = mLinks[index];
    const auto& external = mProgram->externals[index];
    if (!link.target)
        Fail("the imported function has not been linked", fn, pc, top);
    if (link.target->mRunning)
        Fail("the imported script is already running, scripts cannot call each other in a circle", fn, pc, top);
    link.target->mCaller = CallerState {this, fn, pc, top};
    Slot result {};
    std::string error;
    const bool ok = link.target->TryCall(link.function, window, external.signature.params.size(), &result, &error);
    link.target->mCaller = CallerState {};
    // the error has the call stack of the other script and also this one's
    if (!ok)
        throw Failure {std::move(error)};
    if (external.signature.ret == Type::Void)
        return;
    if (external.signature.ret == Type::String)
    {
        // the string is in the memory of the other VM, that is reused at its next call
        const auto copy = mArena.Copy(std::string_view(result.s.data, result.s.size));
        if (copy.size != result.s.size)
            Fail("the script used too much memory for strings", fn, pc, top);
        result = MakeSlot(copy);
    }
    window[0] = result;
}

void VM::SetHostGlobals(const Slot* table, size_t count)
{
    ASSERT(mProgram);
    ASSERT(!mRunning);
    // the table is made for the registry that the program uses
    ASSERT(count == (mProgram->registry ? mProgram->registry->GlobalCount() : 0));
    mHostGlobals = table ? table : mNilHostGlobals.data();
}

void VM::Initialize()
{
    std::string error;
    if (!TryInitialize(&error))
    {
        std::fprintf(stderr, "%s\n", error.c_str());
        BUG(error.c_str());
        std::abort();
    }
}

bool VM::TryInitialize(std::string* error)
{
    ASSERT(mProgram);
    ASSERT(!mRunning);
    mGlobals.assign(mProgram->num_globals, MakeSlot(0));
    ResetGlobalArrays();
    mGlobalStrings.clear();
    mGlobalStrings.resize(mProgram->num_globals);
    mGraveyard.clear();
    if (mProgram->has_init)
        return TryCall(mProgram->init_function, nullptr, 0, nullptr, error);
    return true;
}

Slot VM::Call(uint32_t function, const Slot* args, size_t num_args)
{
    Slot result {};
    std::string error;
    if (!TryCall(function, args, num_args, &result, &error))
    {
        std::fprintf(stderr, "%s\n", error.c_str());
        BUG(error.c_str());
        std::abort();
    }
    return result;
}

bool VM::TryCall(uint32_t function, const Slot* args, size_t num_args, Slot* result, std::string* error)
{
    ASSERT(mProgram);
    // calling back into the VM from a native function is not supported.
    ASSERT(!mRunning);
    ASSERT(function < mProgram->functions.size());

    const auto* fn = &mProgram->functions[function];
    ASSERT(num_args == fn->num_params);
    ASSERT(fn->num_regs <= mStackSize);

    std::copy(args, args + num_args, mStack.get());

    // The strings of the previous call are not needed any more.
    mArena.Reset();
    mGraveyard.clear();

    mRunning = true;
    try
    {
        const Slot ret = Run(fn);
        mRunning = false;
        if (result)
        {
            *result = ret;
            // the other columns of a matrix
            for (size_t i=1; i<fn->num_results; ++i)
                result[i] = mStack[i];
        }
        return true;
    }
    catch (const Failure& failure)
    {
        mRunning = false;
        if (error)
            *error = failure.text;
        return false;
    }
    catch (...)
    {
        // not a script error, something that the host's code threw.
        mRunning = false;
        throw;
    }
}

size_t VM::ClearDeadReferences()
{
    ASSERT(!mRunning);
    if (!mProgram || !mProgram->registry)
        return 0;
    size_t cleared = 0;
    for (const auto& weak : mProgram->weak_globals)
    {
        auto& slot = mGlobals[weak.index];
        if (!slot.p)
            continue;
        const auto* cls = mProgram->registry->GetClass(weak.cls);
        ASSERT(cls && cls->kind == Kind::Weak && cls->dead);
        if (cls->dead(slot.p))
        {
            slot = MakeSlot(0);
            ++cleared;
        }
    }
    return cleared;
}

// A string that is stored in a script variable is copied. Its memory lives as
// long as the variable holds it. The new copy is made first because the value
// can be the old string of the variable. The old string is freed later since
// the same call can still be using it.
void VM::ResetGlobalArrays()
{
    ReleaseGlobalVectors();
    mGlobalBytes.assign((mProgram->global_bytes + 15) / 16, MakeSlot(0));
    auto* bytes = reinterpret_cast<char*>(mGlobalBytes.data());
    for (const auto& array : mProgram->global_arrays)
    {
        const ArrayHeader header {array.count, array.stride, {0, 0}};
        std::memcpy(bytes + array.offset, &header, sizeof(header));
    }
    for (const auto& vec : mProgram->global_vectors)
    {
        VectorHeader header {};
        header.stride = vec.stride;
        header.flags  = kVectorPersistent;
        std::memcpy(bytes + vec.offset, &header, sizeof(header));
        mGlobalVectors.push_back(vec.offset);
    }
    for (const auto& dict : mProgram->global_dicts)
    {
        DictHeader header {};
        header.base.stride  = dict.stride;
        header.base.flags   = kVectorPersistent;
        header.value_offset = dict.value_offset;
        header.key_kind     = dict.key_kind;
        std::memcpy(bytes + dict.offset, &header, sizeof(header));
        // (the buffer is released like the one of a vector, the header starts like it)
        mGlobalVectors.push_back(dict.offset);
    }
}

bool VM::StoreGlobalString(uint32_t index, StringRef text)
{
    MemoryBlock copy;
    if (text.size)
    {
        copy = MemoryBlock(Allocator::Tag::Persistent, text.size, 1);
        if (!copy)
            return false;
        std::memcpy(copy.Data(), text.data, text.size);
    }
    auto& holder = mGlobalStrings[index];
    if (holder)
        mGraveyard.push_back(std::move(holder));
    holder = std::move(copy);
    mGlobals[index] = MakeSlot(StringRef {holder.Data(), text.size});
    return true;
}

// Where an instruction is: the function, and the script and line when known.
std::string VM::Describe(const Function* fn, const Instr* pc) const
{
    const auto index = static_cast<size_t>(pc - fn->code.data());
    std::string text = "\n  at " + fn->name;
    const auto& file = fn->file.empty() ? mProgram->name : fn->file;
    const auto line  = index < fn->lines.size() ? fn->lines[index] : 0u;
    if (line)
        text += " (" + (file.empty() ? std::string("line ") : file + ":") + std::to_string(line) + ")";
    else
        text += " (instruction " + std::to_string(index) + ")";
    return text;
}

void VM::AppendStack(std::string* trace, const Function* fn, const Instr* pc, const Frame* top) const
{
    *trace += Describe(fn, pc);
    for (const Frame* frame = top; frame != mFrames.get(); )
    {
        --frame;
        // (the return address is the instruction after the call)
        *trace += Describe(frame->ret_fn, frame->ret_pc - 1);
    }
    // the script that called this one
    if (mCaller.vm)
        mCaller.vm->AppendStack(trace, mCaller.fn, mCaller.pc, mCaller.top);
}

void VM::Fail(const char* message, const Function* fn, const Instr* pc, const Frame* top) const
{
    std::string trace = "Script error: ";
    trace += message;
    trace += "\nScript call stack:";
    AppendStack(&trace, fn, pc, top);
    // The script is stopped. The engine goes on, see TryCall.
    throw Failure {std::move(trace)};
}

// Call a native function. The natives report the mistakes of the script by
// raising a script error (see RaiseError), the error gets the call stack of the
// script here.
void VM::CallNative(uint32_t index, Slot* args, Slot* ret, const Function* fn, const Instr* pc, const Frame* top)
{
    try
    {
        mProgram->registry->GetTable()[index](args, ret, &mArena, mProgram->registry->GetUserTable()[index]);
    }
    catch (const RuntimeError& error)
    {
        const auto message = mProgram->registry->Get(index).name + ": " + error.what();
        Fail(message.c_str(), fn, pc, top);
    }
}

Slot VM::Run(const Function* fn)
{
    const Function* const functions = mProgram->functions.data();
    const Slot* const constants     = mProgram->constants.data();
    Slot* const globals             = mGlobals.data();
    const Slot* const host_globals  = mHostGlobals;
    Arena* const arena              = &mArena;
    char* const global_bytes        = reinterpret_cast<char*>(mGlobalBytes.data());
    const auto& blobs               = mProgram->blobs;
    Slot* const stack_begin         = mStack.get();
    Slot* const stack_end           = stack_begin + mStackSize;
    Frame* const frames_begin       = mFrames.get();
    Frame* const frames_end         = frames_begin + mMaxFrames;

    Slot* base      = stack_begin;
    Frame* frame    = frames_begin;
    const Instr* pc = fn->code.data();

    // the registers of the current frame
    #define RA (base[pc->a])
    #define RB (base[pc->b])
    #define RC (base[pc->c])
    #define FAIL(message) Fail(message, fn, pc, frame)

    #if defined(SCRIPT_COMPUTED_GOTO)
        static const void* const labels[] = {
            #define SCRIPT_OP_LABEL(name, a, b, c) &&L_##name,
            SCRIPT_OPCODES(SCRIPT_OP_LABEL)
            #undef SCRIPT_OP_LABEL
        };
        #define CASE(name) L_##name:
        #define DISPATCH() goto *labels[pc->op]
        DISPATCH();
    #else
        #define CASE(name) case static_cast<uint16_t>(Op::name):
        #define DISPATCH() continue
        for (;;) { switch (pc->op) {
    #endif

    // Note that these must not be do { } while (0) blocks. With the switch
    // based dispatch DISPATCH is a continue statement which would then bind to
    // the inner loop. Never use these as the body of an if-else.
    #define NEXT() { ++pc; DISPATCH(); }
    // branch relative to the next instruction
    #define JUMP(offset) { pc += 1 + (offset); DISPATCH(); }
    #define RETURN_FROM_FRAME() {                       \
        if (frame == frames_begin)                      \
            return stack_begin[0];                      \
        --frame;                                        \
        pc   = frame->ret_pc;                           \
        base = frame->ret_base;                         \
        fn   = frame->ret_fn;                           \
        DISPATCH();                                     \
    }

    #define INT_OP(name, expr)                                          \
        CASE(name) {                                                    \
            const uint32_t x = static_cast<uint32_t>(RB.i);             \
            const uint32_t y = static_cast<uint32_t>(RC.i);             \
            RA.i = static_cast<int32_t>(expr);                          \
            NEXT();                                                     \
        }
    #define UINT_OP(name, expr)                                         \
        CASE(name) {                                                    \
            const uint32_t x = RB.u;                                    \
            const uint32_t y = RC.u;                                    \
            RA.u = (expr);                                              \
            NEXT();                                                     \
        }
    #define FLOAT_OP(name, expr)                                        \
        CASE(name) {                                                    \
            const float x = RB.f;                                       \
            const float y = RC.f;                                       \
            RA.f = (expr);                                              \
            NEXT();                                                     \
        }
    #define FLOAT_FUNC(name, expr)                                      \
        CASE(name) {                                                    \
            const float x = RB.f;                                       \
            RA.f = (expr);                                              \
            NEXT();                                                     \
        }
    #define COMPARE_INT(name, expr)                                     \
        CASE(name) {                                                    \
            const int32_t x = RB.i;                                     \
            const int32_t y = RC.i;                                     \
            RA.i = (expr) ? 1 : 0;                                      \
            NEXT();                                                     \
        }
    #define COMPARE_UINT(name, expr)                                    \
        CASE(name) {                                                    \
            const uint32_t x = RB.u;                                    \
            const uint32_t y = RC.u;                                    \
            RA.i = (expr) ? 1 : 0;                                      \
            NEXT();                                                     \
        }
    #define COMPARE_FLOAT(name, expr)                                   \
        CASE(name) {                                                    \
            const float x = RB.f;                                       \
            const float y = RC.f;                                       \
            RA.i = (expr) ? 1 : 0;                                      \
            NEXT();                                                     \
        }
    #define BRANCH_INT(name, expr)                                      \
        CASE(name) {                                                    \
            const int32_t x = RA.i;                                     \
            const int32_t y = RB.i;                                     \
            if (expr)                                                   \
                JUMP(static_cast<int16_t>(pc->c));                      \
            NEXT();                                                     \
        }
    #define BRANCH_UINT(name, expr)                                     \
        CASE(name) {                                                    \
            const uint32_t x = RA.u;                                    \
            const uint32_t y = RB.u;                                    \
            if (expr)                                                   \
                JUMP(static_cast<int16_t>(pc->c));                      \
            NEXT();                                                     \
        }
    #define BRANCH_FLOAT(name, expr)                                    \
        CASE(name) {                                                    \
            const float x = RA.f;                                       \
            const float y = RB.f;                                       \
            if (expr)                                                   \
                JUMP(static_cast<int16_t>(pc->c));                      \
            NEXT();                                                     \
        }
    #define DOUBLE_OP(name, expr)                                       \
        CASE(name) {                                                    \
            const double x = RB.d;                                      \
            const double y = RC.d;                                      \
            RA.d = (expr);                                              \
            NEXT();                                                     \
        }
    #define DOUBLE_FUNC(name, expr)                                     \
        CASE(name) {                                                    \
            const double x = RB.d;                                      \
            RA.d = (expr);                                              \
            NEXT();                                                     \
        }
    #define COMPARE_DOUBLE(name, expr)                                  \
        CASE(name) {                                                    \
            const double x = RB.d;                                      \
            const double y = RC.d;                                      \
            RA.i = (expr) ? 1 : 0;                                      \
            NEXT();                                                     \
        }
    #define BRANCH_DOUBLE(name, expr)                                   \
        CASE(name) {                                                    \
            const double x = RA.d;                                      \
            const double y = RB.d;                                      \
            if (expr)                                                   \
                JUMP(static_cast<int16_t>(pc->c));                      \
            NEXT();                                                     \
        }
    #define COMPARE_STRING(name, expr)                                  \
        CASE(name) {                                                    \
            const StringRef x = RB.s;                                   \
            const StringRef y = RC.s;                                   \
            RA.i = (expr) ? 1 : 0;                                      \
            NEXT();                                                     \
        }
    // the text of a number. The text is made in a buffer and then copied
    // to the arena.
    #define TOSTR(name, expr)                                           \
        CASE(name) {                                                    \
            char buffer[64];                                            \
            const size_t size = (expr);                                 \
            char* ptr = arena->Allocate(size);                          \
            if (SCRIPT_UNLIKELY(!ptr))                                  \
                FAIL("the script used too much memory for strings");    \
            std::memcpy(ptr, buffer, size);                             \
            RA.s = StringRef {ptr, static_cast<uint32_t>(size)};        \
            NEXT();                                                     \
        }
    // lane-wise operations. Load both operands before storing
    // so that the destination may alias the sources.
    #define VEC_OP(name, op)                                            \
        CASE(name) {                                                    \
            const Slot x = RB;                                          \
            const Slot y = RC;                                          \
            RA.v[0] = x.v[0] op y.v[0];                                 \
            RA.v[1] = x.v[1] op y.v[1];                                 \
            RA.v[2] = x.v[2] op y.v[2];                                 \
            RA.v[3] = x.v[3] op y.v[3];                                 \
            NEXT();                                                     \
        }
    #define VEC_SCALAR_OP(name, op)                                     \
        CASE(name) {                                                    \
            const Slot x = RB;                                          \
            const float s = RC.f;                                       \
            RA.v[0] = x.v[0] op s;                                      \
            RA.v[1] = x.v[1] op s;                                      \
            RA.v[2] = x.v[2] op s;                                      \
            RA.v[3] = x.v[3] op s;                                      \
            NEXT();                                                     \
        }
    #define VEC_DOT(name, expr)                                         \
        CASE(name) {                                                    \
            const Slot x = RB;                                          \
            const Slot y = RC;                                          \
            RA.f = (expr);                                              \
            NEXT();                                                     \
        }
    #define VEC_LEN(name, expr)                                         \
        CASE(name) {                                                    \
            const Slot x = RB;                                          \
            RA.f = std::sqrt(expr);                                     \
            NEXT();                                                     \
        }
    #define VEC_NORM(name, n, expr)                                     \
        CASE(name) {                                                    \
            const Slot x = RB;                                          \
            const float inv = 1.0f / std::sqrt(expr);                   \
            RA.v[0] = n > 0 ? x.v[0] * inv : 0.0f;                      \
            RA.v[1] = n > 1 ? x.v[1] * inv : 0.0f;                      \
            RA.v[2] = n > 2 ? x.v[2] * inv : 0.0f;                      \
            RA.v[3] = n > 3 ? x.v[3] * inv : 0.0f;                      \
            NEXT();                                                     \
        }

    CASE(NOP) { NEXT(); }

    CASE(MOV)   { RA = RB; NEXT(); }
    CASE(LOADK) { RA = constants[pc->b]; NEXT(); }
    CASE(LOADI) { RA = MakeSlot(pc->GetImm32()); NEXT(); }
    CASE(LOADG) { RA = globals[pc->b]; NEXT(); }
    CASE(LOADH) { RA = host_globals[pc->b]; NEXT(); }
    CASE(STOREG) { globals[pc->a] = RB; NEXT(); }
    CASE(STOREG_S) {
        // (not done here, the handlers must not have objects with destructors
        // because the dispatch jumps out of them.)
        if (SCRIPT_UNLIKELY(!StoreGlobalString(pc->a, RB.s)))
            FAIL("the script used too much memory for the strings of its variables");
        NEXT();
    }

    // integer arithmetic wraps around, there is no undefined behaviour
    INT_OP(ADD_I, x + y)
    INT_OP(SUB_I, x - y)
    INT_OP(MUL_I, x * y)
    CASE(DIV_I) {
        const int32_t x = RB.i;
        const int32_t y = RC.i;
        if (SCRIPT_UNLIKELY(y == 0))
            FAIL("integer division by zero");
        // INT_MIN / -1 overflows. wrap around
        RA.i = (y == -1) ? static_cast<int32_t>(0u - static_cast<uint32_t>(x)) : x / y;
        NEXT();
    }
    CASE(MOD_I) {
        const int32_t x = RB.i;
        const int32_t y = RC.i;
        if (SCRIPT_UNLIKELY(y == 0))
            FAIL("integer modulo by zero");
        RA.i = (y == -1) ? 0 : x % y;
        NEXT();
    }
    CASE(ADDI_I) {
        RA.i = static_cast<int32_t>(static_cast<uint32_t>(RB.i) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(pc->c))));
        NEXT();
    }
    CASE(NEG_I) { RA.i = static_cast<int32_t>(0u - static_cast<uint32_t>(RB.i)); NEXT(); }
    CASE(ABS_I) {
        const int32_t x = RB.i;
        RA.i = x < 0 ? static_cast<int32_t>(0u - static_cast<uint32_t>(x)) : x;
        NEXT();
    }
    CASE(MIN_I) { RA.i = std::min(RB.i, RC.i); NEXT(); }
    CASE(MAX_I) { RA.i = std::max(RB.i, RC.i); NEXT(); }
    CASE(MIN_U) { RA.u = std::min(RB.u, RC.u); NEXT(); }
    CASE(MAX_U) { RA.u = std::max(RB.u, RC.u); NEXT(); }

    UINT_OP(ADD_U, x + y)
    UINT_OP(SUB_U, x - y)
    UINT_OP(MUL_U, x * y)
    CASE(DIV_U) {
        if (SCRIPT_UNLIKELY(RC.u == 0))
            FAIL("unsigned division by zero");
        RA.u = RB.u / RC.u;
        NEXT();
    }
    CASE(MOD_U) {
        if (SCRIPT_UNLIKELY(RC.u == 0))
            FAIL("unsigned modulo by zero");
        RA.u = RB.u % RC.u;
        NEXT();
    }

    // bitwise, the same for the int and the unsigned: the bits are the same
    UINT_OP(BAND, x & y)
    UINT_OP(BOR,  x | y)
    UINT_OP(BXOR, x ^ y)
    CASE(BNOT) { RA.u = ~RB.u; NEXT(); }
    // a shift by the width of the type or more is not undefined, the bits all go away
    UINT_OP(SHL_U, y >= 32u ? 0u : x << y)
    UINT_OP(SHR_U, y >= 32u ? 0u : x >> y)

    // arrays: the header, then the elements. The address of the header is in a register.
    CASE(ARR_NEW) {
        const size_t count  = pc->b;
        const size_t stride = pc->c;
        const size_t size   = kArrayHeaderSize + count * stride;
        char* ptr = arena->AllocateAligned(size, 16);
        if (SCRIPT_UNLIKELY(!ptr))
            FAIL("the script used too much memory for the arrays");
        std::memset(ptr, 0, size);
        const ArrayHeader header {static_cast<uint32_t>(count), static_cast<uint32_t>(stride), {0, 0}};
        std::memcpy(ptr, &header, sizeof(header));
        RA = MakeSlot(static_cast<void*>(ptr));
        NEXT();
    }
    CASE(ARR_FILL) {
        char* array = static_cast<char*>(RA.p);
        ArrayHeader header;
        std::memcpy(&header, array, sizeof(header));
        const auto& blob = blobs[pc->b];
        if (SCRIPT_UNLIKELY(blob.size() != header.stride))
            FAIL("the starting value does not fit the elements of the array");
        char* element = array + kArrayHeaderSize;
        for (uint32_t i=0; i<header.count; ++i, element += header.stride)
            std::memcpy(element, blob.data(), header.stride);
        NEXT();
    }
    CASE(ARR_GADDR) {
        RA = MakeSlot(static_cast<void*>(global_bytes + pc->GetImm32()));
        NEXT();
    }
    CASE(ARR_IDX) {
        char* array = static_cast<char*>(RB.p);
        ArrayHeader header;
        std::memcpy(&header, array, sizeof(header));
        const uint32_t index = RC.u;
        if (SCRIPT_UNLIKELY(index >= header.count))
        {
            char message[96];
            std::snprintf(message, sizeof(message), "the index %u is out of range, the array has %u elements",
                          static_cast<unsigned>(index), static_cast<unsigned>(header.count));
            FAIL(message);
        }
        RA = MakeSlot(static_cast<void*>(array + kArrayHeaderSize + static_cast<size_t>(index) * header.stride));
        NEXT();
    }
    CASE(ARR_COPY) {
        char* dst = static_cast<char*>(RA.p);
        const char* src = static_cast<const char*>(RB.p);
        ArrayHeader dst_header, src_header;
        std::memcpy(&dst_header, dst, sizeof(dst_header));
        std::memcpy(&src_header, src, sizeof(src_header));
        if (SCRIPT_UNLIKELY(dst_header.count != src_header.count || dst_header.stride != src_header.stride))
            FAIL("the arrays are not of the same type");
        std::memmove(dst + kArrayHeaderSize, src + kArrayHeaderSize, static_cast<size_t>(dst_header.count) * dst_header.stride);
        NEXT();
    }

    // vectors: the header is where the register points, the elements are in its buffer
    #define VECTOR(reg) (static_cast<VectorHeader*>((reg).p))
    CASE(VEC_NEW) {
        auto* vec = reinterpret_cast<VectorHeader*>(arena->AllocateAligned(kVectorHeaderSize, 16));
        if (SCRIPT_UNLIKELY(!vec))
            FAIL("the script used too much memory for the vectors");
        std::memset(static_cast<void*>(vec), 0, kVectorHeaderSize);
        vec->stride = pc->b;
        if (pc->c && SCRIPT_UNLIKELY(!VectorReserve(vec, pc->c, arena)))
            FAIL("the script used too much memory for the vectors");
        RA = MakeSlot(static_cast<void*>(vec));
        NEXT();
    }
    CASE(VEC_IDX) {
        auto* vec = VECTOR(RB);
        const uint32_t index = RC.u;
        if (SCRIPT_UNLIKELY(index >= vec->count))
        {
            char message[96];
            std::snprintf(message, sizeof(message), "the index %u is out of range, the vector has %u elements",
                          static_cast<unsigned>(index), static_cast<unsigned>(vec->count));
            FAIL(message);
        }
        RA = MakeSlot(static_cast<void*>(vec->data + static_cast<size_t>(index) * vec->stride));
        NEXT();
    }
    CASE(VEC_ADD)
    CASE(VEC_ADD_D) {
        auto* vec = VECTOR(RB);
        if (SCRIPT_UNLIKELY(vec->count == 0xffffffffu || !VectorReserve(vec, vec->count + 1, arena)))
            FAIL("the script used too much memory for the vectors");
        char* element = vec->data + static_cast<size_t>(vec->count) * vec->stride;
        if (pc->GetOp() == Op::VEC_ADD_D)
        {
            const auto& blob = blobs[pc->c];
            if (SCRIPT_UNLIKELY(blob.size() != vec->stride))
                FAIL("the starting value does not fit the elements of the vector");
            std::memcpy(element, blob.data(), vec->stride);
        }
        else std::memset(element, 0, vec->stride);
        vec->count++;
        vec->version++;
        RA = MakeSlot(static_cast<void*>(element));
        NEXT();
    }
    CASE(VEC_INSERT) {
        auto* vec = VECTOR(RB);
        const uint32_t index = RC.u;
        if (SCRIPT_UNLIKELY(index > vec->count))
        {
            char message[96];
            std::snprintf(message, sizeof(message), "the index %u is out of range, the vector has %u elements",
                          static_cast<unsigned>(index), static_cast<unsigned>(vec->count));
            FAIL(message);
        }
        if (SCRIPT_UNLIKELY(vec->count == 0xffffffffu || !VectorReserve(vec, vec->count + 1, arena)))
            FAIL("the script used too much memory for the vectors");
        char* element = vec->data + static_cast<size_t>(index) * vec->stride;
        std::memmove(element + vec->stride, element, static_cast<size_t>(vec->count - index) * vec->stride);
        std::memset(element, 0, vec->stride);
        vec->count++;
        vec->version++;
        RA = MakeSlot(static_cast<void*>(element));
        NEXT();
    }
    CASE(VEC_REMOVE) {
        auto* vec = VECTOR(RA);
        const uint32_t index = RB.u;
        if (SCRIPT_UNLIKELY(index >= vec->count))
        {
            char message[96];
            std::snprintf(message, sizeof(message), "the index %u is out of range, the vector has %u elements",
                          static_cast<unsigned>(index), static_cast<unsigned>(vec->count));
            FAIL(message);
        }
        char* element = vec->data + static_cast<size_t>(index) * vec->stride;
        std::memmove(element, element + vec->stride, static_cast<size_t>(vec->count - index - 1) * vec->stride);
        vec->count--;
        vec->version++;
        NEXT();
    }
    CASE(VEC_POP) {
        auto* vec = VECTOR(RB);
        if (SCRIPT_UNLIKELY(vec->count == 0))
            FAIL("the vector is empty, there is nothing to take");
        vec->count--;
        vec->version++;
        // the element is still in the buffer until the next one is added
        RA = MakeSlot(static_cast<void*>(vec->data + static_cast<size_t>(vec->count) * vec->stride));
        NEXT();
    }
    CASE(VEC_CLEAR) {
        auto* vec = VECTOR(RA);
        vec->count = 0;
        vec->version++;
        NEXT();
    }
    CASE(VEC_COUNT) { RA = MakeSlot(VECTOR(RB)->count); NEXT(); }
    CASE(VEC_VERSION) { RA = MakeSlot(VECTOR(RB)->version); NEXT(); }
    CASE(VEC_CHECK) {
        if (SCRIPT_UNLIKELY(VECTOR(RA)->version != RB.u))
            FAIL("the vector was changed while the loop goes through it");
        NEXT();
    }
    CASE(VEC_COPY) {
        auto* dst = VECTOR(RA);
        const auto* src = VECTOR(RB);
        if (SCRIPT_UNLIKELY(dst->stride != src->stride))
            FAIL("the vectors are not of the same type");
        if (dst != src)
        {
            if (SCRIPT_UNLIKELY(!VectorReserve(dst, src->count, arena)))
                FAIL("the script used too much memory for the vectors");
            if (src->count)
                std::memcpy(dst->data, src->data, static_cast<size_t>(src->count) * src->stride);
            dst->count = src->count;
        }
        dst->version++;
        NEXT();
    }
    #undef VECTOR

    // dicts: the same header as the vector and then more
    #define DICT(reg) (static_cast<DictHeader*>((reg).p))
    #define DICT_KEY_FAIL(dict, key)                                                                           \
        {                                                                                                      \
            char message[96];                                                                                  \
            if ((dict)->key_kind == kDictKeyUnsigned)                                                          \
                std::snprintf(message, sizeof(message), "the key %u is not in the dict", static_cast<unsigned>(key)); \
            else                                                                                               \
                std::snprintf(message, sizeof(message), "the key %d is not in the dict", static_cast<int>(key));      \
            FAIL(message);                                                                                     \
        }
    CASE(DICT_NEW) {
        auto* dict = reinterpret_cast<DictHeader*>(arena->AllocateAligned(kDictHeaderSize, 16));
        if (SCRIPT_UNLIKELY(!dict))
            FAIL("the script used too much memory for the dicts");
        std::memset(static_cast<void*>(dict), 0, kDictHeaderSize);
        dict->base.stride = pc->b & kDictMaxStride;
        dict->key_kind    = pc->b >> kDictStrideBits;
        dict->value_offset = pc->c;
        RA = MakeSlot(static_cast<void*>(dict));
        NEXT();
    }
    CASE(DICT_GET) {
        auto* dict = DICT(RB);
        const uint32_t key = RC.u;
        const uint32_t entry = DictFind(dict, key);
        if (SCRIPT_UNLIKELY(entry == kDictNotFound))
            DICT_KEY_FAIL(dict, key)
        RA = MakeSlot(static_cast<void*>(DictEntry(dict, entry) + dict->value_offset));
        NEXT();
    }
    CASE(DICT_SET) {
        auto* dict = DICT(RB);
        const uint32_t key = RC.u;
        uint32_t entry = DictFind(dict, key);
        if (entry == kDictNotFound)
        {
            entry = DictAdd(dict, key, arena);
            if (SCRIPT_UNLIKELY(entry == kDictNotFound))
                FAIL("the script used too much memory for the dicts");
        }
        RA = MakeSlot(static_cast<void*>(DictEntry(dict, entry) + dict->value_offset));
        NEXT();
    }
    CASE(DICT_HAS) { RA = MakeSlot(DictFind(DICT(RB), RC.u) != kDictNotFound); NEXT(); }
    CASE(DICT_REMOVE) {
        auto* dict = DICT(RB);
        const uint32_t entry = DictFind(dict, RC.u);
        if (entry != kDictNotFound)
            DictRemoveAt(dict, entry);
        RA = MakeSlot(entry != kDictNotFound);
        NEXT();
    }
    CASE(DICT_CLEAR) {
        auto* dict = DICT(RA);
        dict->base.count = 0;
        dict->base.version++;
        if (dict->base.capacity)
            DictRebuild(dict);
        NEXT();
    }
    CASE(DICT_COPY) {
        auto* dst = DICT(RA);
        const auto* src = DICT(RB);
        if (SCRIPT_UNLIKELY(dst->base.stride != src->base.stride || dst->value_offset != src->value_offset || dst->key_kind != src->key_kind))
            FAIL("the dicts are not of the same type");
        if (dst != src)
        {
            if (SCRIPT_UNLIKELY(!DictReserve(dst, src->base.count, arena)))
                FAIL("the script used too much memory for the dicts");
            if (src->base.count)
                std::memcpy(dst->base.data, src->base.data, static_cast<size_t>(src->base.count) * src->base.stride);
            dst->base.count = src->base.count;
            if (dst->base.capacity)
                DictRebuild(dst);
        }
        dst->base.version++;
        NEXT();
    }
    CASE(DICT_ENTRY) {
        auto* dict = DICT(RB);
        const uint32_t index = RC.u;
        if (SCRIPT_UNLIKELY(index >= dict->base.count))
            FAIL("the dict was changed while the loop goes through it");
        RA = MakeSlot(static_cast<void*>(DictEntry(dict, index)));
        NEXT();
    }
    #undef DICT_KEY_FAIL
    #undef DICT

    // loads and stores in the memory form
    #define ADDR_B (static_cast<char*>(RB.p) + pc->c)
    #define ADDR_A (static_cast<char*>(RA.p) + pc->c)
    CASE(LD8)  { RA = MakeSlot(*reinterpret_cast<const uint8_t*>(ADDR_B) != 0); NEXT(); }
    CASE(LD32) { uint32_t v; std::memcpy(&v, ADDR_B, 4); RA = MakeSlot(v); NEXT(); }
    CASE(LD64) { double v; std::memcpy(&v, ADDR_B, 8); RA = MakeSlot(v); NEXT(); }
    CASE(LDV2) { float v[2]; std::memcpy(v, ADDR_B, 8);  RA = MakeSlot(v[0], v[1], 0.0f, 0.0f); NEXT(); }
    CASE(LDV3) { float v[3]; std::memcpy(v, ADDR_B, 12); RA = MakeSlot(v[0], v[1], v[2], 0.0f); NEXT(); }
    CASE(LDV4) { float v[4]; std::memcpy(v, ADDR_B, 16); RA = MakeSlot(v[0], v[1], v[2], v[3]); NEXT(); }
    CASE(ST8)  { *reinterpret_cast<uint8_t*>(ADDR_A) = RB.i != 0 ? 1 : 0; NEXT(); }
    CASE(ST32) { std::memcpy(ADDR_A, &RB.u, 4); NEXT(); }
    CASE(ST64) { std::memcpy(ADDR_A, &RB.d, 8); NEXT(); }
    CASE(STV2) { std::memcpy(ADDR_A, RB.v, 8);  NEXT(); }
    CASE(STV3) { std::memcpy(ADDR_A, RB.v, 12); NEXT(); }
    CASE(STV4) { std::memcpy(ADDR_A, RB.v, 16); NEXT(); }
    // a matrix is a column after the other, every column has S floats in memory and a register in the frame
    #define MATRIX_MEMORY_CASES(S)                                                                \
        CASE(LDM ## S) {                                                                          \
            const char* src = ADDR_B;                                                             \
            for (int column=0; column<S; ++column)                                                \
            {                                                                                     \
                Slot slot;                                                                        \
                ZeroSlot(slot);                                                                   \
                std::memcpy(slot.v, src + column * S * 4, S * 4);                                 \
                (&RA)[column] = slot;                                                             \
            }                                                                                     \
            NEXT();                                                                               \
        }                                                                                         \
        CASE(STM ## S) {                                                                          \
            char* dst = ADDR_A;                                                                   \
            for (int column=0; column<S; ++column)                                                \
                std::memcpy(dst + column * S * 4, (&RB)[column].v, S * 4);                        \
            NEXT();                                                                               \
        }
    MATRIX_MEMORY_CASES(2)
    MATRIX_MEMORY_CASES(3)
    MATRIX_MEMORY_CASES(4)

    FLOAT_OP(ADD_F, x + y)
    FLOAT_OP(SUB_F, x - y)
    FLOAT_OP(MUL_F, x * y)
    FLOAT_OP(DIV_F, x / y)
    FLOAT_OP(MIN_F, std::min(x, y))
    FLOAT_OP(MAX_F, std::max(x, y))
    FLOAT_OP(ATAN2_F, std::atan2(x, y))
    FLOAT_OP(FMOD_F, std::fmod(x, y))
    FLOAT_OP(POW_F, std::pow(x, y))
    FLOAT_FUNC(NEG_F, -x)
    FLOAT_FUNC(ABS_F, std::fabs(x))
    FLOAT_FUNC(FLOOR_F, std::floor(x))
    FLOAT_FUNC(SQRT_F, std::sqrt(x))
    FLOAT_FUNC(SIN_F, std::sin(x))
    FLOAT_FUNC(COS_F, std::cos(x))
    FLOAT_FUNC(CEIL_F, std::ceil(x))
    FLOAT_FUNC(ROUND_F, std::round(x))
    FLOAT_FUNC(TAN_F, std::tan(x))
    FLOAT_FUNC(ASIN_F, std::asin(x))
    FLOAT_FUNC(ACOS_F, std::acos(x))
    FLOAT_FUNC(EXP_F, std::exp(x))
    FLOAT_FUNC(LOG_F, std::log(x))

    DOUBLE_OP(ADD_D, x + y)
    DOUBLE_OP(SUB_D, x - y)
    DOUBLE_OP(MUL_D, x * y)
    DOUBLE_OP(DIV_D, x / y)
    DOUBLE_OP(MIN_D, std::min(x, y))
    DOUBLE_OP(MAX_D, std::max(x, y))
    DOUBLE_OP(ATAN2_D, std::atan2(x, y))
    DOUBLE_OP(FMOD_D, std::fmod(x, y))
    DOUBLE_OP(POW_D, std::pow(x, y))
    DOUBLE_FUNC(NEG_D, -x)
    DOUBLE_FUNC(ABS_D, std::fabs(x))
    DOUBLE_FUNC(FLOOR_D, std::floor(x))
    DOUBLE_FUNC(CEIL_D, std::ceil(x))
    DOUBLE_FUNC(ROUND_D, std::round(x))
    DOUBLE_FUNC(SQRT_D, std::sqrt(x))
    DOUBLE_FUNC(SIN_D, std::sin(x))
    DOUBLE_FUNC(COS_D, std::cos(x))
    DOUBLE_FUNC(TAN_D, std::tan(x))
    DOUBLE_FUNC(ASIN_D, std::asin(x))
    DOUBLE_FUNC(ACOS_D, std::acos(x))
    DOUBLE_FUNC(EXP_D, std::exp(x))
    DOUBLE_FUNC(LOG_D, std::log(x))
    COMPARE_DOUBLE(EQ_D, x == y)
    COMPARE_DOUBLE(NE_D, x != y)
    COMPARE_DOUBLE(LT_D, x <  y)
    COMPARE_DOUBLE(LE_D, x <= y)

    CASE(F2D) { const float x = RB.f; RA.d = static_cast<double>(x); NEXT(); }
    CASE(D2F) { const double x = RB.d; RA.f = static_cast<float>(x); NEXT(); }
    CASE(I2D) { const int32_t x = RB.i; RA.d = static_cast<double>(x); NEXT(); }
    CASE(U2D) { const uint32_t x = RB.u; RA.d = static_cast<double>(x); NEXT(); }
    CASE(D2I) {
        const double x = RB.d;
        // the negated form also rejects NaN. These are exact doubles.
        if (SCRIPT_UNLIKELY(!(x >= -2147483648.0 && x < 2147483648.0)))
            FAIL("double to int conversion out of range");
        RA.i = static_cast<int32_t>(x);
        NEXT();
    }

    CASE(CONCAT) {
        const StringRef x = RB.s;
        const StringRef y = RC.s;
        if (y.size == 0)
            RA.s = x;
        else if (x.size == 0)
            RA.s = y;
        else
        {
            const uint64_t total = static_cast<uint64_t>(x.size) + y.size;
            if (SCRIPT_UNLIKELY(total > 0xffffffffull))
                FAIL("the string is too long");
            char* ptr = arena->Allocate(static_cast<size_t>(total));
            if (SCRIPT_UNLIKELY(!ptr))
                FAIL("the script used too much memory for strings");
            std::memcpy(ptr, x.data, x.size);
            std::memcpy(ptr + x.size, y.data, y.size);
            RA.s = StringRef {ptr, static_cast<uint32_t>(total)};
        }
        NEXT();
    }
    COMPARE_STRING(EQ_S, CompareStrings(x, y) == 0)
    COMPARE_STRING(NE_S, CompareStrings(x, y) != 0)
    COMPARE_STRING(LT_S, CompareStrings(x, y) <  0)
    COMPARE_STRING(LE_S, CompareStrings(x, y) <= 0)
    CASE(LEN_S) { const uint32_t size = RB.s.size; RA.u = size; NEXT(); }
    CASE(TOSTR_B) {
        const bool value = RB.i != 0;
        RA.s = value ? StringRef {"true", 4} : StringRef {"false", 5};
        NEXT();
    }
    TOSTR(TOSTR_I, FormatInt(buffer, RB.i))
    TOSTR(TOSTR_U, FormatUnsigned(buffer, RB.u))
    TOSTR(TOSTR_F, FormatReal(buffer, RB.f))
    TOSTR(TOSTR_D, FormatReal(buffer, RB.d))

    CASE(NOT) { RA.i = RB.i == 0 ? 1 : 0; NEXT(); }

    COMPARE_INT(EQ_I, x == y)
    CASE(EQ_P) { RA.i = RB.p == RC.p ? 1 : 0; NEXT(); }
    CASE(NE_P) { RA.i = RB.p != RC.p ? 1 : 0; NEXT(); }
    CASE(NILCHECK) {
        if (SCRIPT_UNLIKELY(RA.p == nullptr))
            FAIL("the object is nil");
        NEXT();
    }
    COMPARE_INT(NE_I, x != y)
    COMPARE_INT(LT_I, x <  y)
    COMPARE_INT(LE_I, x <= y)
    COMPARE_UINT(LT_U, x <  y)
    COMPARE_UINT(LE_U, x <= y)
    COMPARE_FLOAT(EQ_F, x == y)
    COMPARE_FLOAT(NE_F, x != y)
    COMPARE_FLOAT(LT_F, x <  y)
    COMPARE_FLOAT(LE_F, x <= y)

    CASE(I2F) { RA.f = static_cast<float>(RB.i); NEXT(); }
    CASE(U2F) { RA.f = static_cast<float>(RB.u); NEXT(); }
    CASE(F2I) {
        const float x = RB.f;
        // the negated form also rejects NaN. -2^31 and 2^31 are exact floats.
        if (SCRIPT_UNLIKELY(!(x >= -2147483648.0f && x < 2147483648.0f)))
            FAIL("float to int conversion out of range");
        RA.i = static_cast<int32_t>(x);
        NEXT();
    }

    CASE(JMP) { JUMP(pc->GetImm32()); }
    CASE(JT)  { if (RA.i != 0) JUMP(pc->GetImm32()); NEXT(); }
    CASE(JF)  { if (RA.i == 0) JUMP(pc->GetImm32()); NEXT(); }

    BRANCH_INT(JEQ_I, x == y)
    BRANCH_INT(JNE_I, x != y)
    BRANCH_INT(JLT_I, x <  y)
    BRANCH_INT(JLE_I, x <= y)
    BRANCH_UINT(JLT_U, x <  y)
    BRANCH_UINT(JLE_U, x <= y)
    BRANCH_FLOAT(JEQ_F, x == y)
    BRANCH_FLOAT(JNE_F, x != y)
    BRANCH_FLOAT(JLT_F, x <  y)
    BRANCH_FLOAT(JLE_F, x <= y)
    BRANCH_FLOAT(JNLT_F, !(x <  y))
    BRANCH_FLOAT(JNLE_F, !(x <= y))
    BRANCH_DOUBLE(JEQ_D, x == y)
    BRANCH_DOUBLE(JNE_D, x != y)
    BRANCH_DOUBLE(JLT_D, x <  y)
    BRANCH_DOUBLE(JLE_D, x <= y)
    BRANCH_DOUBLE(JNLT_D, !(x <  y))
    BRANCH_DOUBLE(JNLE_D, !(x <= y))

    CASE(MAKE_V2) {
        const float x = RB.f;
        const float y = RC.f;
        RA = MakeSlot(x, y);
        NEXT();
    }
    CASE(MAKE_V3) {
        const Slot* s = &RB;
        RA = MakeSlot(s[0].f, s[1].f, s[2].f);
        NEXT();
    }
    CASE(MAKE_V4) {
        const Slot* s = &RB;
        RA = MakeSlot(s[0].f, s[1].f, s[2].f, s[3].f);
        NEXT();
    }
    VEC_OP(ADD_V, +)
    VEC_OP(SUB_V, -)
    VEC_OP(MUL_V, *)
    VEC_OP(DIV_V, /)
    VEC_SCALAR_OP(MUL_VF, *)
    VEC_SCALAR_OP(DIV_VF, /)
    CASE(NEG_V) {
        const Slot x = RB;
        RA.v[0] = -x.v[0];
        RA.v[1] = -x.v[1];
        RA.v[2] = -x.v[2];
        RA.v[3] = -x.v[3];
        NEXT();
    }
    VEC_DOT(DOT_V2, x.v[0]*y.v[0] + x.v[1]*y.v[1])
    VEC_DOT(DOT_V3, x.v[0]*y.v[0] + x.v[1]*y.v[1] + x.v[2]*y.v[2])
    VEC_DOT(DOT_V4, x.v[0]*y.v[0] + x.v[1]*y.v[1] + x.v[2]*y.v[2] + x.v[3]*y.v[3])
    VEC_LEN(LEN_V2, x.v[0]*x.v[0] + x.v[1]*x.v[1])
    VEC_LEN(LEN_V3, x.v[0]*x.v[0] + x.v[1]*x.v[1] + x.v[2]*x.v[2])
    VEC_LEN(LEN_V4, x.v[0]*x.v[0] + x.v[1]*x.v[1] + x.v[2]*x.v[2] + x.v[3]*x.v[3])
    VEC_NORM(NORM_V2, 2, x.v[0]*x.v[0] + x.v[1]*x.v[1])
    VEC_NORM(NORM_V3, 3, x.v[0]*x.v[0] + x.v[1]*x.v[1] + x.v[2]*x.v[2])
    VEC_NORM(NORM_V4, 4, x.v[0]*x.v[0] + x.v[1]*x.v[1] + x.v[2]*x.v[2] + x.v[3]*x.v[3])
    CASE(CROSS_V3) {
        const Slot x = RB;
        const Slot y = RC;
        RA = MakeSlot(x.v[1]*y.v[2] - x.v[2]*y.v[1],
                      x.v[2]*y.v[0] - x.v[0]*y.v[2],
                      x.v[0]*y.v[1] - x.v[1]*y.v[0]);
        NEXT();
    }
    CASE(GET_LANE) {
        const float x = RB.v[pc->c];
        RA = MakeSlot(x);
        NEXT();
    }
    CASE(SET_LANE) {
        RA.v[pc->c] = RB.f;
        NEXT();
    }

    // matrices, a window of registers with a column in each. All the inputs are read
    // before the result is written.
    #define MATRIX_CASES(S)                                                                      \
        CASE(M_ADD_ ## S)  { const auto x = LoadMatrix<S>(&RB); const auto y = LoadMatrix<S>(&RC);  \
                             StoreMatrix<S>(&RA, x + y); NEXT(); }                                \
        CASE(M_SUB_ ## S)  { const auto x = LoadMatrix<S>(&RB); const auto y = LoadMatrix<S>(&RC);  \
                             StoreMatrix<S>(&RA, x - y); NEXT(); }                                \
        CASE(M_MUL_ ## S)  { const auto x = LoadMatrix<S>(&RB); const auto y = LoadMatrix<S>(&RC);  \
                             StoreMatrix<S>(&RA, x * y); NEXT(); }                                \
        CASE(M_MULF_ ## S) { const auto x = LoadMatrix<S>(&RB); const float y = RC.f;               \
                             StoreMatrix<S>(&RA, x * y); NEXT(); }                                \
        CASE(M_DIVF_ ## S) { const auto x = LoadMatrix<S>(&RB); const float y = RC.f;               \
                             StoreMatrix<S>(&RA, x / y); NEXT(); }                                \
        CASE(M_NEG_ ## S)  { const auto x = LoadMatrix<S>(&RB); StoreMatrix<S>(&RA, -x); NEXT(); }  \
        CASE(M_MULV_ ## S) { const auto x = LoadMatrix<S>(&RB); const auto y = LoadVector<S>(RC);   \
                             RA = MakeVector<S>(x * y); NEXT(); }                                 \
        CASE(M_TRANS_ ## S) { const auto x = LoadMatrix<S>(&RB);                                  \
                              StoreMatrix<S>(&RA, glm::transpose(x)); NEXT(); }                   \
        CASE(M_INV_ ## S)  { const auto x = LoadMatrix<S>(&RB);                                   \
                             StoreMatrix<S>(&RA, glm::inverse(x)); NEXT(); }                      \
        CASE(M_DET_ ## S)  { const auto x = LoadMatrix<S>(&RB);                                   \
                             RA = MakeSlot(glm::determinant(x)); NEXT(); }                        \
        CASE(M_DIAG_ ## S) { const float x = RB.f;                                                \
                             StoreMatrix<S>(&RA, glm::mat<S, S, float>(x)); NEXT(); }             \
        CASE(M_COL_ ## S)  {                                                                      \
            const uint32_t column = RC.u;                                                         \
            if (SCRIPT_UNLIKELY(column >= S)) {                                                   \
                char message[96];                                                                 \
                std::snprintf(message, sizeof(message),                                           \
                              "the column index %u is out of range, the matrix has %d columns",   \
                              static_cast<unsigned>(column), S);                                  \
                FAIL(message);                                                                    \
            }                                                                                     \
            RA = (&RB)[column];                                                                   \
            NEXT();                                                                               \
        }
    MATRIX_CASES(2)
    MATRIX_CASES(3)
    MATRIX_CASES(4)

    CASE(CALL) {
        const Function* callee = &functions[pc->b];
        Slot* callee_base = base + pc->a;
        if (SCRIPT_UNLIKELY(callee_base + callee->num_regs > stack_end))
            FAIL("stack overflow");
        if (SCRIPT_UNLIKELY(frame == frames_end))
            FAIL("call stack overflow");
        frame->ret_pc   = pc + 1;
        frame->ret_base = base;
        frame->ret_fn   = fn;
        ++frame;
        fn   = callee;
        base = callee_base;
        pc   = callee->code.data();
        DISPATCH();
    }
    CASE(CALL_NATIVE) {
        CallNative(pc->b, &base[pc->c], &RA, fn, pc, frame);
        NEXT();
    }
    CASE(CALL_EXT) {
        CallExternal(pc->b, &RA, fn, pc, frame);
        NEXT();
    }
    CASE(RET) {
        base[0] = RA;
        RETURN_FROM_FRAME();
    }
    CASE(RET0) {
        RETURN_FROM_FRAME();
    }

    #if !defined(SCRIPT_COMPUTED_GOTO)
        } } // switch, for
    #endif

    // the verifier guarantees that all the opcodes are valid so
    // we never get here.
    BUG("Unreachable code in the VM.");
    return Slot{};
}

} // namespace
