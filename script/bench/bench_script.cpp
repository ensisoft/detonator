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

// Benchmark the C4 VM against Lua (through sol2) using the same workloads.
//
// The Lua side is set up the way the engine does it: the glm vectors are
// sol2 usertypes (every vector operation allocates a userdata), objects are
// passed as usertype pointers and the entry point is looked up from an
// environment and called through a protected_function on every call.
//
// The C4 side is hand-assembled bytecode since there is no compiler yet.

#include "config.h"

#include "warnpush.h"
#  include <glm/glm.hpp>
#  include <sol/sol.hpp>
#include "warnpop.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "script/assembler.h"
#include "script/builtin/math.h"
#include "script/compiler.h"
#include "script/native.h"
#include "script/vm.h"

namespace {

// The benchmarks don't expect the scripts to fail.
script::Slot CallOrFail(script::VM& vm, uint32_t function, const script::Slot* args, size_t num_args)
{
    script::Slot result {};
    std::string error;
    if (!vm.Call(function, args, num_args, &result, &error))
    {
        std::fprintf(stderr, "%s\n", error.c_str());
        std::abort();
    }
    return result;
}

script::Slot CallOrFail(script::VM& vm, uint32_t function, std::initializer_list<script::Slot> args = {})
{ return CallOrFail(vm, function, args.begin(), args.size()); }


using Clock = std::chrono::steady_clock;

double ElapsedNs(Clock::time_point begin, Clock::time_point end)
{ return std::chrono::duration<double, std::nano>(end - begin).count(); }

// The "engine object" that the scripts manipulate.
struct Node {
    float x = 0.0f;
    float angle = 0.0f;
    float rotation = 0.0f;
    glm::vec2 pos = {0.0f, 0.0f};

    float GetX() const                    { return x; }
    void SetX(float value)                { x = value; }
    float GetAngle() const                { return angle; }
    void SetAngle(float value)            { angle = value; }
    void SetRotation(float value)         { rotation = value; }
    void SetTranslation(const glm::vec2& value) { pos = value; }
    glm::vec2 GetTranslation() const      { return pos; }
};

// The glm binding for Lua, same as in engine/lua_glm.cpp (trimmed).
void BindLua(sol::state& lua)
{
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table);

    auto glm = lua.create_named_table("glm");
    auto vec2 = glm.new_usertype<::glm::vec2>("vec2",
        sol::constructors<::glm::vec2(), ::glm::vec2(float, float)>(),
        sol::meta_function::index, [](const ::glm::vec2& vec, int index) {
            return vec[index];
        });
    vec2["x"] = &::glm::vec2::x;
    vec2["y"] = &::glm::vec2::y;
    vec2.set_function(sol::meta_function::addition, [](const ::glm::vec2& a, const ::glm::vec2& b) {
        return a + b;
    });
    vec2.set_function(sol::meta_function::subtraction, [](const ::glm::vec2& a, const ::glm::vec2& b) {
        return a - b;
    });
    vec2.set_function(sol::meta_function::multiplication, sol::overload(
        [](float scalar, const ::glm::vec2& vector) { return vector * scalar; },
        [](const ::glm::vec2& vector, float scalar) { return vector * scalar; },
        [](const ::glm::vec2& a, const ::glm::vec2& b) { return a * b; }));
    glm["length"]    = [](const ::glm::vec2& vec) { return ::glm::length(vec); };
    glm["normalize"] = [](const ::glm::vec2& vec) { return ::glm::normalize(vec); };

    auto node = lua.new_usertype<Node>("Node");
    node["GetX"]           = &Node::GetX;
    node["SetX"]           = &Node::SetX;
    node["GetAngle"]       = &Node::GetAngle;
    node["SetAngle"]       = &Node::SetAngle;
    node["SetRotation"]    = &Node::SetRotation;
    node["SetTranslation"] = &Node::SetTranslation;
    node["GetTranslation"] = &Node::GetTranslation;
}

script::Registry MakeRegistry()
{
    script::Registry registry;
    script::BindMathLibrary(registry);
    registry.BindClass<Node>("Node", script::Usage::Ref);
    registry.BindMethod<&Node::GetX>("Node.GetX");
    registry.BindMethod<&Node::SetX>("Node.SetX");
    registry.BindMethod<&Node::GetAngle>("Node.GetAngle");
    registry.BindMethod<&Node::SetAngle>("Node.SetAngle");
    registry.BindMethod<&Node::SetRotation>("Node.SetRotation");
    registry.BindMethod<&Node::SetTranslation>("Node.SetTranslation");
    registry.BindMethod<&Node::GetTranslation>("Node.GetTranslation");
    return registry;
}

uint32_t Native(const script::Registry& registry, const char* name)
{
    uint32_t index = 0;
    if (!registry.Find(name, &index))
    {
        std::fprintf(stderr, "no such native '%s'\n", name);
        std::abort();
    }
    return index;
}

using script::Op;

// --- workload 1: float math loop -------------------------------------------

const char* kLuaFloatLoop = R"(
function bench(n)
    local x = 0.0
    for i = 0, n - 1 do
        x = x + (math.sin(i * 0.001) * 0.5 + math.sqrt(x * x + 1.0) * 0.001)
    end
    return x
end
)";

uint32_t AssembleFloatLoop(script::Assembler& as)
{
    const auto k_a = as.AddConstant(0.001f);
    const auto k_b = as.AddConstant(0.5f);
    const auto k_c = as.AddConstant(1.0f);
    const auto k_x = as.AddConstant(0.0f);

    const auto fn = as.BeginFunction("bench", 1, 8);
    const auto loop = as.NewLabel();
    const auto done = as.NewLabel();
    as.Emit(Op::LOADK, 5, k_a);
    as.Emit(Op::LOADK, 6, k_b);
    as.Emit(Op::LOADK, 7, k_c);
    as.Emit(Op::LOADK, 1, k_x);
    as.EmitImm(Op::LOADI, 2, 0);
    as.Bind(loop);
    as.Branch(Op::JLE_I, 0, 2, done);      // n <= i
    as.Emit(Op::I2F,   3, 2);
    as.Emit(Op::MUL_F, 3, 3, 5);
    as.Emit(Op::SIN_F, 3, 3);
    as.Emit(Op::MUL_F, 3, 3, 6);
    as.Emit(Op::MUL_F, 4, 1, 1);
    as.Emit(Op::ADD_F, 4, 4, 7);
    as.Emit(Op::SQRT_F, 4, 4);
    as.Emit(Op::MUL_F, 4, 4, 5);
    as.Emit(Op::ADD_F, 3, 3, 4);
    as.Emit(Op::ADD_F, 1, 1, 3);
    as.Emit(Op::ADDI_I, 2, 2, 1);
    as.Jump(loop);
    as.Bind(done);
    as.Emit(Op::RET, 1);
    as.EndFunction();
    return fn;
}

// --- workload 2: vec2 math loop --------------------------------------------

const char* kLuaVecLoop = R"(
function bench(n)
    local p = glm.vec2:new(0.0, 0.0)
    local a = 0.0
    for i = 0, n - 1 do
        p = p + glm.vec2:new(math.cos(a), math.sin(a)) * 0.01
        a = a + 0.01
    end
    return p.x + p.y
end
)";

uint32_t AssembleVecLoop(script::Assembler& as)
{
    const auto k_zero2 = as.AddConstant(0.0f, 0.0f);
    const auto k_step  = as.AddConstant(0.01f);
    const auto k_zero  = as.AddConstant(0.0f);

    const auto fn = as.BeginFunction("bench", 1, 8);
    const auto loop = as.NewLabel();
    const auto done = as.NewLabel();
    as.Emit(Op::LOADK, 1, k_zero2);
    as.Emit(Op::LOADK, 2, k_zero);
    as.Emit(Op::LOADK, 7, k_step);
    as.EmitImm(Op::LOADI, 3, 0);
    as.Bind(loop);
    as.Branch(Op::JLE_I, 0, 3, done);
    as.Emit(Op::COS_F, 5, 2);
    as.Emit(Op::SIN_F, 6, 2);
    as.Emit(Op::MAKE_V2, 4, 5, 6);
    as.Emit(Op::MUL_VF, 4, 4, 7);
    as.Emit(Op::ADD_V, 1, 1, 4);
    as.Emit(Op::ADD_F, 2, 2, 7);
    as.Emit(Op::ADDI_I, 3, 3, 1);
    as.Jump(loop);
    as.Bind(done);
    as.Emit(Op::GET_LANE, 5, 1, 0);
    as.Emit(Op::GET_LANE, 6, 1, 1);
    as.Emit(Op::ADD_F, 5, 5, 6);
    as.Emit(Op::RET, 5);
    as.EndFunction();
    return fn;
}

// --- workload 3: native call overhead --------------------------------------

const char* kLuaNativeLoop = R"(
function bench(node, n)
    for i = 0, n - 1 do
        node:SetX(node:GetX() + 1.0)
    end
    return node:GetX()
end
)";

uint32_t AssembleNativeLoop(script::Assembler& as, const script::Registry& registry)
{
    const auto get = Native(registry, "Node.GetX");
    const auto set = Native(registry, "Node.SetX");
    const auto k_one = as.AddConstant(1.0f);

    const auto fn = as.BeginFunction("bench", 2, 9);
    const auto loop = as.NewLabel();
    const auto done = as.NewLabel();
    as.EmitImm(Op::LOADI, 2, 0);
    as.Emit(Op::LOADK, 5, k_one);
    as.Bind(loop);
    as.Branch(Op::JLE_I, 1, 2, done);
    as.Emit(Op::MOV, 3, 0);
    as.Emit(Op::CALL_NATIVE, 3, get, 3);
    as.Emit(Op::ADD_F, 3, 3, 5);
    as.Emit(Op::MOV, 6, 0);
    as.Emit(Op::MOV, 7, 3);
    as.Emit(Op::CALL_NATIVE, 6, set, 6);
    as.Emit(Op::ADDI_I, 2, 2, 1);
    as.Jump(loop);
    as.Bind(done);
    as.Emit(Op::MOV, 3, 0);
    as.Emit(Op::CALL_NATIVE, 3, get, 3);
    as.Emit(Op::RET, 3);
    as.EndFunction();
    return fn;
}

// --- workload 4: entity update ---------------------------------------------
//
// Modelled on the Blast demo's motion scripts: a bit of float math, a vec2
// built from sin/cos, a few calls into the engine. Called once per entity per
// frame. Every call is timed individually.

const char* kLuaUpdate = R"(
function Update(node, game_time, dt)
    local t = math.fmod(game_time, 20.0) / 20.0
    local x = math.sin(t * 6.2831853)
    local angle = node:GetAngle() + 2.0 * dt * x
    local pos = glm.vec2:new(0.0, 0.0) + glm.vec2:new(math.cos(angle), math.sin(angle)) * 250.0
    node:SetAngle(angle)
    node:SetTranslation(pos)
    node:SetRotation(angle - 1.5707963)
end
)";

uint32_t AssembleUpdate(script::Assembler& as, const script::Registry& registry)
{
    const auto get_angle = Native(registry, "Node.GetAngle");
    const auto set_angle = Native(registry, "Node.SetAngle");
    const auto set_trans = Native(registry, "Node.SetTranslation");
    const auto set_rot   = Native(registry, "Node.SetRotation");

    const auto k20     = as.AddConstant(20.0f);
    const auto k2pi    = as.AddConstant(6.2831853f);
    const auto k2      = as.AddConstant(2.0f);
    const auto k250    = as.AddConstant(250.0f);
    const auto khalfpi = as.AddConstant(1.5707963f);
    const auto kzero2  = as.AddConstant(0.0f, 0.0f);

    // Update(node, game_time, dt)
    const auto fn = as.BeginFunction("Update", 3, 16);
    as.Emit(Op::LOADK, 3, k20);
    as.Emit(Op::FMOD_F, 4, 1, 3);
    as.Emit(Op::DIV_F, 4, 4, 3);            // t
    as.Emit(Op::LOADK, 5, k2pi);
    as.Emit(Op::MUL_F, 4, 4, 5);
    as.Emit(Op::SIN_F, 4, 4);               // x
    as.Emit(Op::LOADK, 5, k2);
    as.Emit(Op::MUL_F, 5, 5, 2);
    as.Emit(Op::MUL_F, 5, 5, 4);            // 2.0 * dt * x
    as.Emit(Op::MOV, 6, 0);
    as.Emit(Op::CALL_NATIVE, 6, get_angle, 6);
    as.Emit(Op::ADD_F, 6, 6, 5);            // angle
    as.Emit(Op::COS_F, 7, 6);
    as.Emit(Op::SIN_F, 8, 6);
    as.Emit(Op::MAKE_V2, 9, 7, 8);
    as.Emit(Op::LOADK, 10, k250);
    as.Emit(Op::MUL_VF, 9, 9, 10);
    as.Emit(Op::LOADK, 11, kzero2);
    as.Emit(Op::ADD_V, 9, 11, 9);           // pos
    as.Emit(Op::MOV, 12, 0);
    as.Emit(Op::MOV, 13, 6);
    as.Emit(Op::CALL_NATIVE, 12, set_angle, 12);
    as.Emit(Op::MOV, 12, 0);
    as.Emit(Op::MOV, 13, 9);
    as.Emit(Op::CALL_NATIVE, 12, set_trans, 12);
    as.Emit(Op::LOADK, 14, khalfpi);
    as.Emit(Op::SUB_F, 14, 6, 14);
    as.Emit(Op::MOV, 12, 0);
    as.Emit(Op::MOV, 13, 14);
    as.Emit(Op::CALL_NATIVE, 12, set_rot, 12);
    as.Emit(Op::RET0);
    as.EndFunction();
    return fn;
}

// Reference implementations in plain C++, in float and in double. Lua
// computes with doubles and the VM with floats so the two cannot be compared
// to each other when the result is sensitive to rounding (the vec2 loop
// accumulates an angle up to 10000 radians, where a float has a resolution
// of 0.001). Each side is checked against the reference of its own precision.
template<typename T>
double ReferenceFloatLoop(int n)
{
    T x = 0.0;
    for (int i=0; i<n; ++i)
        x = x + (std::sin(static_cast<T>(i) * static_cast<T>(0.001)) * static_cast<T>(0.5) +
                 std::sqrt(x * x + static_cast<T>(1.0)) * static_cast<T>(0.001));
    return static_cast<double>(x);
}

template<typename T>
double ReferenceVecLoop(int n)
{
    T px = 0.0, py = 0.0, a = 0.0;
    const T step = static_cast<T>(0.01);
    for (int i=0; i<n; ++i)
    {
        px = px + std::cos(a) * step;
        py = py + std::sin(a) * step;
        a  = a + step;
    }
    return static_cast<double>(px + py);
}

// The same workloads written in C4 and compiled by the compiler.
const char* kC4Source = R"(
function floatloop(int n) : float
    float x = 0.0
    for int i = 0, n - 1 do
        x = x + (math.sin(float(i) * 0.001) * 0.5 + math.sqrt(x * x + 1.0) * 0.001)
    end
    return x
end

function vecloop(int n) : float
    vec2 p = vec2(0.0, 0.0)
    float a = 0.0
    for int i = 0, n - 1 do
        p = p + vec2(math.cos(a), math.sin(a)) * 0.01
        a = a + 0.01
    end
    return p.x + p.y
end

function nativeloop(NodeRef node, int n) : float
    for int i = 0, n - 1 do
        node:SetX(node:GetX() + 1.0)
    end
    return node:GetX()
end

function Update(NodeRef node, float game_time, float dt)
    float t = math.fmod(game_time, 20.0) / 20.0
    float x = math.sin(t * 6.2831853)
    float angle = node:GetAngle() + 2.0 * dt * x
    vec2 pos = vec2(0.0, 0.0) + vec2(math.cos(angle), math.sin(angle)) * 250.0
    node:SetAngle(angle)
    node:SetTranslation(pos)
    node:SetRotation(angle - 1.5707963)
end
)";

struct Stats {
    size_t calls = 0;
    double total_ms = 0.0;
    double mean_ns = 0.0;
    double p50_ns = 0.0;
    double p99_ns = 0.0;
    double p999_ns = 0.0;
    double max_ns = 0.0;
    // how much of the total time was spent in the slowest 1% of the calls.
    double tail_share = 0.0;
};

Stats Summarize(std::vector<double> ns)
{
    Stats stats;
    stats.calls = ns.size();
    double total = 0.0;
    for (double v : ns)
        total += v;
    std::sort(ns.begin(), ns.end());
    const auto pick = [&](double q) { return ns[std::min(ns.size() - 1, static_cast<size_t>(q * ns.size()))]; };
    stats.total_ms  = total / 1e6;
    stats.mean_ns   = total / ns.size();
    stats.p50_ns    = pick(0.50);
    stats.p99_ns    = pick(0.99);
    stats.p999_ns   = pick(0.999);
    stats.max_ns    = ns.back();
    double tail = 0.0;
    for (size_t i = static_cast<size_t>(0.99 * ns.size()); i < ns.size(); ++i)
        tail += ns[i];
    stats.tail_share = tail / total;
    return stats;
}

void PrintStatsHeader()
{
    std::printf("  %-34s %9s %9s %9s %9s %9s %10s %7s\n",
                "", "mean ns", "p50 ns", "p99 ns", "p99.9 ns", "max ns", "total ms", "tail%");
}

void PrintStats(const char* name, const Stats& s)
{
    std::printf("  %-34s %9.0f %9.0f %9.0f %9.0f %9.0f %10.2f %6.1f%%\n",
                name, s.mean_ns, s.p50_ns, s.p99_ns, s.p999_ns, s.max_ns, s.total_ms, s.tail_share * 100.0);
}

// Run the function a few times and return the best time. Best-of-N takes the
// noise (other processes, frequency scaling) out of the throughput numbers.
double BestOf(int repeats, const std::function<void()>& fn)
{
    double best = 1e300;
    for (int i=0; i<repeats; ++i)
    {
        const auto begin = Clock::now();
        fn();
        const auto end = Clock::now();
        best = std::min(best, ElapsedNs(begin, end));
    }
    return best;
}

void PrintThroughput(const char* what, double iterations, double lua_ns, double c4_ns)
{
    std::printf("  %-22s Lua %8.1f ns/iter   C4 %8.1f ns/iter   speedup %5.1fx\n",
                what, lua_ns / iterations, c4_ns / iterations, lua_ns / c4_ns);
}

void PrintCompiled(double iterations, double hand_ns, double compiled_ns)
{
    std::printf("  %-22s     compiled C4 %8.1f ns/iter   (%.2fx the time of the hand assembled)\n", "", compiled_ns / iterations, compiled_ns / hand_ns);
}

bool CheckClose(const char* what, double a, double b, double tolerance)
{
    const double scale = std::max(1.0, std::max(std::fabs(a), std::fabs(b)));
    if (std::fabs(a - b) > tolerance * scale)
    {
        std::printf("  WARNING: %s differ: %.6f vs %.6f\n", what, a, b);
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char* argv[])
{
    const int kLoopIterations = argc > 1 ? std::atoi(argv[1]) : 2000000;
    const int kFrames         = argc > 2 ? std::atoi(argv[2]) : 20000;
    const int kEntities       = 8;

    auto registry = MakeRegistry();
    script::Program program;
    program.registry = &registry;
    script::Assembler as(program);
    const auto fn_float  = AssembleFloatLoop(as);
    const auto fn_vec    = AssembleVecLoop(as);
    const auto fn_native = AssembleNativeLoop(as, registry);
    const auto fn_update = AssembleUpdate(as, registry);

    script::VM vm;
    std::string error;
    if (!vm.Load(&program, &error))
    {
        std::fprintf(stderr, "program does not verify: %s\n", error.c_str());
        return 1;
    }

    // the compiled version of the same functions
    script::Program compiled;
    {
        script::CompileOptions options;
        options.registry = &registry;
        script::Error compile_error;
        if (!script::Compile(kC4Source, options, &compiled, &compile_error))
        {
            std::fprintf(stderr, "compile error: %s\n", compile_error.Format().c_str());
            return 1;
        }
    }
    script::VM compiled_vm;
    if (!compiled_vm.Load(&compiled, &error))
    {
        std::fprintf(stderr, "compiled program does not verify: %s\n", error.c_str());
        return 1;
    }

    ASSERT(compiled_vm.Initialize());
    const auto find = [&](const char* name) {
        uint32_t index = 0;
        if (!compiled.FindFunction(name, &index))
        {
            std::fprintf(stderr, "no function %s\n", name);
            std::abort();
        }
        return index;
    };
    const auto c_float  = find("floatloop");
    const auto c_vec    = find("vecloop");
    const auto c_native = find("nativeloop");
    const auto c_update = find("Update");

    std::printf("C4 VM vs Lua (sol2), loop iterations %d, frames %d x %d entities\n\n",
                kLoopIterations, kFrames, kEntities);

    std::printf("Code size, hand assembled vs compiled (instructions)\n");
    std::printf("  %-14s hand %3zu   compiled %3zu\n", "float loop", program.functions[fn_float].code.size(), compiled.functions[c_float].code.size());
    std::printf("  %-14s hand %3zu   compiled %3zu\n", "vec2 loop", program.functions[fn_vec].code.size(), compiled.functions[c_vec].code.size());
    std::printf("  %-14s hand %3zu   compiled %3zu\n", "native loop", program.functions[fn_native].code.size(), compiled.functions[c_native].code.size());
    std::printf("  %-14s hand %3zu   compiled %3zu\n\n", "entity update", program.functions[fn_update].code.size(), compiled.functions[c_update].code.size());

    sol::state lua;
    BindLua(lua);

    // ---- throughput -------------------------------------------------------
    std::printf("Throughput (best of 3)\n");
    {
        lua.script(kLuaFloatLoop);
        sol::function bench = lua["bench"];
        double lua_result = 0.0, c4_result = 0.0;
        const double lua_ns = BestOf(3, [&] { lua_result = bench(kLoopIterations); });
        const double c4_ns  = BestOf(3, [&] { c4_result  = CallOrFail(vm, fn_float, {script::MakeSlot(kLoopIterations)}).f; });
        double compiled_result = 0.0;
        const double compiled_ns = BestOf(3, [&] { compiled_result = CallOrFail(compiled_vm, c_float, {script::MakeSlot(kLoopIterations)}).f; });
        PrintThroughput("float math loop", kLoopIterations, lua_ns, c4_ns);
        PrintCompiled(kLoopIterations, c4_ns, compiled_ns);
        CheckClose("float loop, compiled vs hand assembled", compiled_result, c4_result, 1e-5);
        CheckClose("float loop, Lua vs double reference", lua_result, ReferenceFloatLoop<double>(kLoopIterations), 1e-6);
        CheckClose("float loop, C4 vs float reference", c4_result, ReferenceFloatLoop<float>(kLoopIterations), 1e-4);
    }
    {
        lua.script(kLuaVecLoop);
        sol::function bench = lua["bench"];
        const int n = kLoopIterations / 2;
        double lua_result = 0.0, c4_result = 0.0;
        const double lua_ns = BestOf(3, [&] { lua_result = bench(n); });
        const double c4_ns  = BestOf(3, [&] { c4_result  = CallOrFail(vm, fn_vec, {script::MakeSlot(n)}).f; });
        double compiled_result = 0.0;
        const double compiled_ns = BestOf(3, [&] { compiled_result = CallOrFail(compiled_vm, c_vec, {script::MakeSlot(n)}).f; });
        PrintThroughput("vec2 math loop", n, lua_ns, c4_ns);
        PrintCompiled(n, c4_ns, compiled_ns);
        CheckClose("vec2 loop, compiled vs hand assembled", compiled_result, c4_result, 1e-5);
        // the Lua vectors are glm::vec2 so the accumulated position is a float even though
        // the angle is a double.
        CheckClose("vec2 loop, Lua vs double reference", lua_result, ReferenceVecLoop<double>(n), 1e-4);
        CheckClose("vec2 loop, C4 vs float reference", c4_result, ReferenceVecLoop<float>(n), 1e-4);
    }
    {
        lua.script(kLuaNativeLoop);
        sol::function bench = lua["bench"];
        Node lua_node, c4_node;
        double lua_result = 0.0, c4_result = 0.0;
        // the loop does 2 native calls per iteration.
        const double lua_ns = BestOf(3, [&] { lua_node.x = 0.0f; lua_result = bench(&lua_node, kLoopIterations); });
        const double c4_ns  = BestOf(3, [&] {
            c4_node.x = 0.0f;
            c4_result = CallOrFail(vm, fn_native, {script::MakeSlot(static_cast<void*>(&c4_node)),
                                            script::MakeSlot(kLoopIterations)}).f;
        });
        Node compiled_node;
        double compiled_result = 0.0;
        const double compiled_ns = BestOf(3, [&] {
            compiled_node.x = 0.0f;
            compiled_result = CallOrFail(compiled_vm, c_native, {script::MakeSlot(static_cast<void*>(&compiled_node)),
                                                          script::MakeSlot(kLoopIterations)}).f;
        });
        PrintThroughput("2 native calls/iter", kLoopIterations, lua_ns, c4_ns);
        PrintCompiled(kLoopIterations, c4_ns, compiled_ns);
        CheckClose("native loop, compiled vs hand assembled", compiled_result, c4_result, 1e-6);
        CheckClose("native loop", lua_result, c4_result, 1e-6);
    }

    // ---- equivalence of the entity update --------------------------------
    {
        sol::state check;
        BindLua(check);
        check.script(kLuaUpdate);
        sol::function update = check["Update"];
        Node lua_node, c4_node;
        double game_time = 0.0;
        const double dt = 1.0 / 60.0;
        for (int i=0; i<200; ++i)
        {
            game_time += dt;
            update(&lua_node, game_time, dt);
            CallOrFail(vm, fn_update, {script::MakeSlot(static_cast<void*>(&c4_node)),
                                script::MakeSlot(static_cast<float>(game_time)),
                                script::MakeSlot(static_cast<float>(dt))});
        }
        std::printf("\nEntity update, state after 200 frames: Lua pos (%.3f, %.3f) C4 pos (%.3f, %.3f)\n",
                    lua_node.pos.x, lua_node.pos.y, c4_node.pos.x, c4_node.pos.y);
        CheckClose("update pos x", lua_node.pos.x, c4_node.pos.x, 1e-3);
        CheckClose("update pos y", lua_node.pos.y, c4_node.pos.y, 1e-3);
    }

    // ---- per call latency -------------------------------------------------
    std::printf("\nEntity update, latency of every call (%d calls)\n", kFrames * kEntities);
    PrintStatsHeader();

    const double dt = 1.0 / 60.0;

    // the cost of reading the clock twice is included in every sample.
    {
        std::vector<double> samples;
        samples.reserve(kFrames * kEntities);
        for (int i=0; i<kFrames * kEntities; ++i)
        {
            const auto begin = Clock::now();
            const auto end = Clock::now();
            samples.push_back(ElapsedNs(begin, end));
        }
        PrintStats("(empty, the timer overhead)", Summarize(std::move(samples)));
    }

    // C4
    {
        std::vector<Node> nodes(kEntities);
        std::vector<double> samples;
        samples.reserve(kFrames * kEntities);
        double game_time = 0.0;
        for (int frame=0; frame<kFrames; ++frame)
        {
            game_time += dt;
            for (auto& node : nodes)
            {
                const script::Slot args[3] = {
                    script::MakeSlot(static_cast<void*>(&node)),
                    script::MakeSlot(static_cast<float>(game_time)),
                    script::MakeSlot(static_cast<float>(dt))
                };
                const auto begin = Clock::now();
                CallOrFail(vm, fn_update, args, 3);
                const auto end = Clock::now();
                samples.push_back(ElapsedNs(begin, end));
            }
        }
        PrintStats("C4 (hand assembled)", Summarize(std::move(samples)));
    }

    // C4 compiled from source
    {
        std::vector<Node> nodes(kEntities);
        std::vector<double> samples;
        samples.reserve(kFrames * kEntities);
        double game_time = 0.0;
        for (int frame=0; frame<kFrames; ++frame)
        {
            game_time += dt;
            for (auto& node : nodes)
            {
                const script::Slot args[3] = {
                    script::MakeSlot(static_cast<void*>(&node)),
                    script::MakeSlot(static_cast<float>(game_time)),
                    script::MakeSlot(static_cast<float>(dt))
                };
                const auto begin = Clock::now();
                CallOrFail(compiled_vm, c_update, args, 3);
                const auto end = Clock::now();
                samples.push_back(ElapsedNs(begin, end));
            }
        }
        PrintStats("C4 (compiled)", Summarize(std::move(samples)));
    }

    // Lua with different garbage collector settings. The call is made like the
    // engine does it: the function is looked up from the script's environment
    // and called through a protected_function.
    const struct {
        const char* name;
        const char* setup;
    } modes[] = {
        {"Lua (incremental GC, default)", ""},
        {"Lua (generational GC)",         "collectgarbage('generational')"},
        {"Lua (GC stopped)",              "collectgarbage('stop')"},
        // The cost of a garbage collection step grows with the amount of live
        // data. A game's Lua state holds the scripts, the bindings and
        // whatever state the game keeps, much more than the tiny state above.
        {"Lua (incremental, 50k live tables)",  "live = {} for i = 1, 50000 do live[i] = {i, tostring(i)} end collectgarbage('collect')"},
        {"Lua (incremental, 500k live tables)", "live = {} for i = 1, 500000 do live[i] = {i, tostring(i)} end collectgarbage('collect')"},
    };
    for (const auto& mode : modes)
    {
        sol::state state;
        BindLua(state);
        if (*mode.setup)
            state.script(mode.setup);
        sol::environment env(state, sol::create, state.globals());
        state.script(kLuaUpdate, env);

        std::vector<Node> nodes(kEntities);
        std::vector<double> samples;
        samples.reserve(kFrames * kEntities);
        double game_time = 0.0;
        // warm up, not measured.
        for (int frame=0; frame<500; ++frame)
        {
            game_time += dt;
            for (auto& node : nodes)
            {
                const sol::protected_function& func = env["Update"];
                func(&node, game_time, dt);
            }
        }
        for (int frame=0; frame<kFrames; ++frame)
        {
            game_time += dt;
            for (auto& node : nodes)
            {
                const auto begin = Clock::now();
                const sol::protected_function& func = env["Update"];
                const auto result = func(&node, game_time, dt);
                const auto end = Clock::now();
                if (!result.valid())
                {
                    const sol::error err = result;
                    std::fprintf(stderr, "Lua error: %s\n", err.what());
                    return 1;
                }
                samples.push_back(ElapsedNs(begin, end));
            }
        }
        PrintStats(mode.name, Summarize(std::move(samples)));
    }

    std::printf("\ntail%% is the share of the total time spent in the slowest 1%% of the calls.\n");
    return 0;
}
