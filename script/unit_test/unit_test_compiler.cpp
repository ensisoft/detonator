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

#ifndef GLM_ENABLE_EXPERIMENTAL
#  define GLM_ENABLE_EXPERIMENTAL
#endif
#include "warnpush.h"
#  include <glm/glm.hpp>
#  include <glm/gtc/matrix_transform.hpp>
#  include <glm/gtx/matrix_transform_2d.hpp>
#include "warnpop.h"

#include <cmath>
#include <csignal>
#include <functional>
#include <string>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>

#include "base/test_minimal.h"
#include "script/allocator.h"
#include "script/builtin/math.h"
#include "script/compiler.h"
#include "script/native.h"
#include "script/property.h"
#include "script/vm.h"
#include "script/unit_test/vm_call.h"

using namespace script;

namespace {

struct Node {
    float x = 0.0f;
    float angle = 0.0f;
    float rotation = 0.0f;
    glm::vec2 pos = {0.0f, 0.0f};

    float GetX() const                          { return x; }
    void SetX(float value)                      { x = value; }
    float GetAngle() const                      { return angle; }
    void SetAngle(float value)                  { angle = value; }
    void SetRotation(float value)               { rotation = value; }
    void SetTranslation(const glm::vec2& value) { pos = value; }
    glm::vec2 GetTranslation() const            { return pos; }
    perma_ptr<Node> Self()                      { return this; }
    bool IsAt(float v) const                    { return x == v; }
};

float Twice(float value)
{ return value * 2.0f; }

// an index or a count of the C++ API is a size_t
size_t SizeTwice(size_t value)
{ return value * 2; }
int64_t WideSum(int64_t a, int64_t b)
{ return a + b; }

void BindNode(Registry& registry)
{
    registry.BindClass<Node>("Node", Usage::Ref);
    registry.BindMethod<&Node::GetX>("Node.GetX");
    registry.BindMethod<&Node::SetX>("Node.SetX");
    registry.BindMethod<&Node::GetAngle>("Node.GetAngle");
    registry.BindMethod<&Node::SetAngle>("Node.SetAngle");
    registry.BindMethod<&Node::SetRotation>("Node.SetRotation");
    registry.BindMethod<&Node::SetTranslation>("Node.SetTranslation");
    registry.BindMethod<&Node::GetTranslation>("Node.GetTranslation");
    registry.BindMethod<&Node::Self>("Node.Self");
    registry.BindMethod<&Node::IsAt>("Node.IsAt");
    registry.BindMethod<&Twice>("Twice");
    registry.BindMethod<&SizeTwice>("SizeTwice");
    registry.BindMethod<&WideSum>("WideSum");
}

using Loader = std::function<bool(const std::string&, std::string*)>;

// A compiled script that is loaded into a VM and initialized.
struct Script {
    Registry registry;
    Program program;
    VM vm;

    explicit Script(const std::string& source, Loader loader = Loader())
      : vm(64 * 1024, 256)
    {
        BindMathLibrary(registry);
        BindNode(registry);
        CompileOptions options;
        options.registry = &registry;
        options.loader   = loader;
        Error error;
        if (!Compile(source, options, &program, &error))
        {
            std::fprintf(stderr, "unexpected compile error: %s\nsource:\n%s\n", error.Format().c_str(), source.c_str());
            TEST_REQUIRE(!"compile failed");
        }
        std::string verify_error;
        if (!vm.Load(&program, &verify_error))
        {
            std::fprintf(stderr, "the program doesn't load: %s\n%s\n", verify_error.c_str(), Disassemble(program).c_str());
            TEST_REQUIRE(!"load failed");
        }
        vm.Initialize();
    }

    uint32_t Find(const std::string& name) const
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return index;
    }

    Slot Call(const std::string& name, std::initializer_list<Slot> args = {})
    { return CallOrFail(vm, Find(name), args); }

    size_t CodeSize(const std::string& name) const
    { return program.functions[Find(name)].code.size(); }
};

Slot I(int32_t v)  { return MakeSlot(v); }
Slot U(uint32_t v) { return MakeSlot(v); }
Slot F(float v)    { return MakeSlot(v); }
Slot B(bool v)     { return MakeSlot(v); }
// a reference to an object that lives for as long as the script runs (a perma_ptr)
Slot O(void* p)    { return MakeSlot(p); }
// a reference to an object of the engine that can go away (a borrowed_ptr)
Slot Borrowed(void* p) { return p ? MakeRefSlot(p, BorrowedControl()) : MakeSlot(0); }

bool SameFloat(float a, float b)
{
    if (std::isnan(a) && std::isnan(b))
        return true;
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

bool Near(float a, float b, float eps = 1e-5f)
{
    const auto scale = std::fmax(1.0f, std::fmax(std::fabs(a), std::fabs(b)));
    return std::fabs(a - b) <= eps * scale;
}

// Returns the error text or an empty string when the script compiles.
std::string CompileError(const std::string& source, Loader loader = Loader())
{
    Registry registry;
    BindMathLibrary(registry);
    BindNode(registry);
    CompileOptions options;
    options.registry = &registry;
    options.loader   = loader;
    Program program;
    Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

int g_error_mismatches = 0;

void ExpectError(const std::string& source, const std::string& position, const std::string& message, Loader loader = Loader())
{
    const auto error = CompileError(source, loader);
    if (error.rfind(position, 0) != 0 || error.find(message) == std::string::npos)
    {
        std::fprintf(stderr, "expected error '%s ... %s' got '%s'\nsource:\n%s\n",
                     position.c_str(), message.c_str(), error.c_str(), source.c_str());
        ++g_error_mismatches;
    }
}

bool Contains(const std::string& text, const std::string& part)
{ return text.find(part) != std::string::npos; }

} // namespace

void unit_test_compile_arithmetic()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        function add(int a, int b) : int return a + b end
        function prec(int a, int b, int c) : int return a + b * c - (a - b) / 2 end
        function mod(int a, int b) : int return a % b end
        function div(int a, int b) : int return a / b end
        function neg(int a) : int return -a end
        function addc(int a) : int return a + 1000 end
        function subc(int a) : int return a - 1000 end
        function bigc(int a) : int return a + 100000 end
        function fl(float a, float b) : float return (a + b) * (a - b) / 2.0 end
        function fmodf(float a, float b) : float return a % b end
        function negf(float a) : float return -a end
        function uns(unsigned a, unsigned b) : unsigned return a * b + 7u - a / b end
        function umod(unsigned a, unsigned b) : unsigned return a % b end
        function conv(int a, float f, unsigned u) : float return float(a) + f + float(u) end
        function toint(float f) : int return int(f) end
        function touns(int a) : unsigned return unsigned(a) end
        function fromuns(unsigned a) : int return int(a) end
        function same(float a) : float return float(a) end
    )");

    const int32_t max = std::numeric_limits<int32_t>::max();
    const int32_t min = std::numeric_limits<int32_t>::min();
    TEST_REQUIRE(s.Call("add", {I(2), I(3)}).i == 5);
    TEST_REQUIRE(s.Call("add", {I(max), I(1)}).i == min);
    TEST_REQUIRE(s.Call("prec", {I(7), I(3), I(5)}).i == 7 + 3 * 5 - (7 - 3) / 2);
    TEST_REQUIRE(s.Call("mod", {I(-7), I(3)}).i == -1);
    TEST_REQUIRE(s.Call("div", {I(-7), I(2)}).i == -3);
    TEST_REQUIRE(s.Call("div", {I(min), I(-1)}).i == min);
    TEST_REQUIRE(s.Call("neg", {I(5)}).i == -5);
    TEST_REQUIRE(s.Call("neg", {I(min)}).i == min);
    TEST_REQUIRE(s.Call("addc", {I(5)}).i == 1005);
    TEST_REQUIRE(s.Call("subc", {I(5)}).i == -995);
    TEST_REQUIRE(s.Call("bigc", {I(5)}).i == 100005);
    TEST_REQUIRE(SameFloat(s.Call("fl", {F(5.0f), F(3.0f)}).f, (5.0f + 3.0f) * (5.0f - 3.0f) / 2.0f));
    TEST_REQUIRE(SameFloat(s.Call("fmodf", {F(7.5f), F(2.0f)}).f, std::fmod(7.5f, 2.0f)));
    TEST_REQUIRE(SameFloat(s.Call("negf", {F(2.5f)}).f, -2.5f));
    TEST_REQUIRE(s.Call("uns", {U(6), U(3)}).u == 6u * 3u + 7u - 6u / 3u);
    TEST_REQUIRE(s.Call("umod", {U(0xffffffffu), U(10)}).u == 5u);
    TEST_REQUIRE(s.Call("conv", {I(-2), F(0.5f), U(4)}).f == 2.5f);
    TEST_REQUIRE(s.Call("toint", {F(-3.9f)}).i == -3);
    TEST_REQUIRE(s.Call("touns", {I(-1)}).u == 0xffffffffu);
    TEST_REQUIRE(s.Call("fromuns", {U(0xffffffffu)}).i == -1);
    TEST_REQUIRE(s.Call("same", {F(1.25f)}).f == 1.25f);
}

void unit_test_compile_bitwise()
{
    TEST_CASE(test::Type::Feature)

    // & | ~ (xor) and the prefix ~ are for the int and the unsigned. The shifts
    // are for the unsigned only, with an unsigned count.
    Script s(R"(
        function band(int a, int b) : int return a & b end
        function bor(int a, int b) : int return a | b end
        function bxor(int a, int b) : int return a ~ b end
        function bnot(int a) : int return ~a end
        function uand(unsigned a, unsigned b) : unsigned return a & b end
        function uor(unsigned a, unsigned b) : unsigned return a | b end
        function uxor(unsigned a, unsigned b) : unsigned return a ~ b end
        function unot(unsigned a) : unsigned return ~a end
        function shl(unsigned a, unsigned n) : unsigned return a << n end
        function shr(unsigned a, unsigned n) : unsigned return a >> n end
        function shlc(unsigned a) : unsigned return a << 4 end
        function shrc(unsigned a) : unsigned return 0x1000 >> 4 end
        function field(unsigned a) : unsigned return (a >> 8) & 0xFF end
        function flag(int flags) : bool return flags & 4 ~= 0 end
        function set(int flags) : int return flags | 4 end
        function clear(int flags) : int return flags & ~4 end
        function toggle(int flags) : int return flags ~ 4 end
        function prec_or_and(unsigned a, unsigned b, unsigned c) : unsigned return a | b & c end
        function prec_xor_or(unsigned a, unsigned b, unsigned c) : unsigned return a ~ b | c end
        function prec_and_xor(unsigned a, unsigned b, unsigned c) : unsigned return a ~ b & c end
        function prec_and_shl(unsigned a, unsigned b, unsigned c) : unsigned return a & b << c end
        function prec_add_shl(unsigned a, unsigned b) : unsigned return a + b << 1 end
        function prec_not_and(unsigned a, unsigned b) : unsigned return ~a & b end
        function k_and() : int return 0xF0 & 0x3C end
        function k_or() : int return 0xF0 | 0x0F end
        function k_xor() : int return 0xFF ~ 0x0F end
        function k_shl() : unsigned return 1 << 31 end
        function k_shr() : unsigned return 0x80000000u >> 31 end
        function k_not_int() : int return ~0 end
        function k_not_uns() : unsigned return ~0u end
        function k_shift_out() : unsigned return 1u << 32 end
        function k_shift_untyped_out() : unsigned return 1 << 40 end
        function k_mask() : unsigned return (1 << 8) - 1 end
    )");

    TEST_REQUIRE(s.Call("band", {I(0x0ff0), I(0x00ff)}).i == 0x00f0);
    TEST_REQUIRE(s.Call("band", {I(-1), I(0x1234)}).i == 0x1234);
    TEST_REQUIRE(s.Call("bor", {I(0x0f00), I(0x00f0)}).i == 0x0ff0);
    TEST_REQUIRE(s.Call("bxor", {I(0x0ff0), I(0x00ff)}).i == 0x0f0f);
    TEST_REQUIRE(s.Call("bnot", {I(0)}).i == -1);
    TEST_REQUIRE(s.Call("bnot", {I(0x0f)}).i == ~0x0f);
    TEST_REQUIRE(s.Call("uand", {U(0xff00ff00u), U(0x0ff00ff0u)}).u == 0x0f000f00u);
    TEST_REQUIRE(s.Call("uor", {U(0xff00ff00u), U(0x0ff00ff0u)}).u == 0xfff0fff0u);
    TEST_REQUIRE(s.Call("uxor", {U(0xff00ff00u), U(0x0ff00ff0u)}).u == 0xf0f0f0f0u);
    TEST_REQUIRE(s.Call("unot", {U(0u)}).u == 0xffffffffu);
    TEST_REQUIRE(s.Call("shl", {U(1), U(10)}).u == 1024u);
    TEST_REQUIRE(s.Call("shl", {U(1), U(31)}).u == 0x80000000u);
    TEST_REQUIRE(s.Call("shl", {U(1), U(32)}).u == 0u);
    TEST_REQUIRE(s.Call("shr", {U(0x80000000u), U(31)}).u == 1u);
    TEST_REQUIRE(s.Call("shr", {U(0xffffffffu), U(36)}).u == 0u);
    TEST_REQUIRE(s.Call("shlc", {U(3)}).u == 48u);
    TEST_REQUIRE(s.Call("shrc", {U(0)}).u == 0x100u);
    TEST_REQUIRE(s.Call("field", {U(0x00abcd12u)}).u == 0xcdu);

    // flags in an int, as the entity properties are
    TEST_REQUIRE(s.Call("flag", {I(4)}).i == 1);
    TEST_REQUIRE(s.Call("flag", {I(3)}).i == 0);
    TEST_REQUIRE(s.Call("flag", {I(7)}).i == 1);
    TEST_REQUIRE(s.Call("set", {I(1)}).i == 5);
    TEST_REQUIRE(s.Call("clear", {I(7)}).i == 3);
    TEST_REQUIRE(s.Call("toggle", {I(5)}).i == 1);

    // the order of the operators is the order of Lua: | ~ & shifts
    TEST_REQUIRE(s.Call("prec_or_and", {U(1), U(6), U(3)}).u == (1u | (6u & 3u)));
    TEST_REQUIRE(s.Call("prec_xor_or", {U(6), U(3), U(8)}).u == ((6u ^ 3u) | 8u));
    TEST_REQUIRE(s.Call("prec_and_xor", {U(6), U(3), U(5)}).u == (6u ^ (3u & 5u)));
    TEST_REQUIRE(s.Call("prec_and_shl", {U(0xff), U(1), U(4)}).u == (0xffu & (1u << 4)));
    TEST_REQUIRE(s.Call("prec_add_shl", {U(1), U(2)}).u == ((1u + 2u) << 1));
    TEST_REQUIRE(s.Call("prec_not_and", {U(0xf0), U(0xff)}).u == (~0xf0u & 0xffu));

    // constants are computed when the script is compiled
    TEST_REQUIRE(s.Call("k_and").i == 0x30);
    TEST_REQUIRE(s.Call("k_or").i == 0xff);
    TEST_REQUIRE(s.Call("k_xor").i == 0xf0);
    TEST_REQUIRE(s.Call("k_shl").u == 0x80000000u);
    TEST_REQUIRE(s.Call("k_shr").u == 1u);
    TEST_REQUIRE(s.Call("k_not_int").i == -1);
    TEST_REQUIRE(s.Call("k_not_uns").u == 0xffffffffu);
    TEST_REQUIRE(s.Call("k_shift_out").u == 0u);
    TEST_REQUIRE(s.Call("k_shift_untyped_out").u == 0u);
    TEST_REQUIRE(s.Call("k_mask").u == 255u);

    // only the int and the unsigned have the bits
    TEST_REQUIRE(Contains(CompileError("function f(float a) : float return a & a end"),
                          "the operator '&' cannot be used with float and float"));
    TEST_REQUIRE(Contains(CompileError("function f(bool a) : bool return a | a end"),
                          "the operator '|' cannot be used with bool and bool"));
    TEST_REQUIRE(Contains(CompileError("function f(vec2 a) : vec2 return a ~ a end"),
                          "the operator '~' cannot be used with vec2 and vec2"));
    TEST_REQUIRE(Contains(CompileError("function f(int a, unsigned b) : int return a & b end"),
                          "the operator '&' cannot be used with int and unsigned"));
    TEST_REQUIRE(Contains(CompileError("function f(float a) : float return ~a end"),
                          "'~' needs an int or an unsigned but the value is float"));
    TEST_REQUIRE(Contains(CompileError("function f(bool a) : bool return ~a end"),
                          "'~' needs an int or an unsigned but the value is bool"));
    TEST_REQUIRE(Contains(CompileError("function f() : float return ~1.5 end"),
                          "'~' needs an int or an unsigned"));

    // the shifts are for the unsigned only, the count has the type of the value
    TEST_REQUIRE(Contains(CompileError("function f(int a) : int return a << 1 end"),
                          "the shifts are for unsigned values only"));
    TEST_REQUIRE(Contains(CompileError("function f(int a) : int return a >> 1 end"),
                          "the shifts are for unsigned values only"));
    TEST_REQUIRE(Contains(CompileError("function f(unsigned a, int n) : unsigned return a << n end"),
                          "the shifts are for unsigned values only"));
    TEST_REQUIRE(Contains(CompileError("function f(float a) : float return a << 1 end"),
                          "the operator '<<' cannot be used with float"));
    TEST_REQUIRE(Contains(CompileError("function f() : unsigned return 1 << -1 end"),
                          "the shifts are for unsigned values"));
    TEST_REQUIRE(Contains(CompileError("function f() : unsigned return -1 >> 1 end"),
                          "the shifts are for unsigned values"));
    TEST_REQUIRE(CompileError("function f(unsigned a) : unsigned return a << 1 end").empty());
    TEST_REQUIRE(CompileError("function f(unsigned a, unsigned n) : unsigned return 1 << n end").empty());
    // a constant that does not fit the type is an error like anywhere else
    TEST_REQUIRE(Contains(CompileError("function f() : int return ~4000000000 end"), "out of the range of the integers"));
    TEST_REQUIRE(Contains(CompileError("function f() : unsigned return ~0 end"), "cannot be an unsigned"));
}

void unit_test_compile_constants()
{
    TEST_CASE(test::Type::Feature)

    // expressions of constants are computed by the compiler. The code is
    // just loading the result and returning.
    Script s(R"(
        function i1() : int return 2 + 3 * 4 end
        function i2() : int return (100 - 1) / 2 % 7 end
        function i4() : int return -2147483648 end
        function i5() : int return - -5 end
        function f1() : float return 1.5 * 2.0 + 0.5 end
        function f2() : float return -(1.0 / 4.0) end
        function f3() : float return math.pi end
        function f4() : float return float(3) * 0.5 end
        function f5() : int return int(7.9) end
        function u1() : unsigned return 0xFFFFFFFFu + 2u end
        function b1() : bool return 1 < 2 end
        function b2() : bool return not (3 == 4) end
        function v1() : vec3 return vec3(1.0, 2.0, 3.0) end
        function v2() : vec2 return vec2(0.5, 1.5) end
        function v3b() : vec3 return vec3(1.0, 2.0, 4.0) end
        function v4a() : vec4 return vec4(1.0, 2.0, 3.0, 4.0) end
        function v4b() : vec4 return vec4(1.0, 2.0, 3.0, 5.0) end
        function v4c() : vec4 return vec4(1.0, 2.0, 5.0, 4.0) end
    )");
    // constants that only differ in the last lanes are different constants
    TEST_REQUIRE(s.Call("v3b").v[2] == 4.0f);
    TEST_REQUIRE(s.Call("v1").v[2] == 3.0f);
    TEST_REQUIRE(s.Call("v4a").v[3] == 4.0f && s.Call("v4a").v[2] == 3.0f);
    TEST_REQUIRE(s.Call("v4b").v[3] == 5.0f && s.Call("v4b").v[2] == 3.0f);
    TEST_REQUIRE(s.Call("v4c").v[3] == 4.0f && s.Call("v4c").v[2] == 5.0f);

    TEST_REQUIRE(s.Call("i1").i == 14);
    TEST_REQUIRE(s.Call("i2").i == (100 - 1) / 2 % 7);
    TEST_REQUIRE(s.Call("i4").i == std::numeric_limits<int32_t>::min());
    TEST_REQUIRE(s.Call("i5").i == 5);
    TEST_REQUIRE(s.Call("f1").f == 3.5f);
    TEST_REQUIRE(s.Call("f2").f == -0.25f);
    TEST_REQUIRE(s.Call("f3").f == 3.14159265358979323846f);
    TEST_REQUIRE(s.Call("f4").f == 1.5f);
    TEST_REQUIRE(s.Call("f5").i == 7);
    TEST_REQUIRE(s.Call("u1").u == 1u);
    TEST_REQUIRE(s.Call("b1").i == 1);
    TEST_REQUIRE(s.Call("b2").i == 1);
    {
        const auto v = s.Call("v1");
        TEST_REQUIRE(v.v[0] == 1.0f && v.v[1] == 2.0f && v.v[2] == 3.0f && v.v[3] == 0.0f);
        const auto w = s.Call("v2");
        TEST_REQUIRE(w.v[0] == 0.5f && w.v[1] == 1.5f && w.v[2] == 0.0f);
    }

    // load the constant and return it: 2 instructions + the final one.
    const char* all[] = {"i1", "i2", "i4", "i5", "f1", "f2", "f3", "f4", "f5", "u1", "b1", "b2", "v1", "v2",
                         "v3b", "v4a", "v4b", "v4c"};
    for (const auto* name : all)
    {
        if (s.CodeSize(name) != 3)
            std::fprintf(stderr, "%s is not folded:\n%s\n", name, Disassemble(s.program).c_str());
        TEST_REQUIRE(s.CodeSize(name) == 3);
    }
}

void unit_test_compile_control_flow()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        function sum(int n) : int
            int total = 0
            for int i = 1, n do total = total + i end
            return total
        end
        function evens(int n) : int
            int count = 0
            for int i = 0, n, 2 do count = count + 1 end
            return count
        end
        function countdown(int n) : int
            int steps = 0
            for int i = n, 1, -1 do steps = steps + i end
            return steps
        end
        function floatloop() : float
            float total = 0.0
            for float t = 0.0, 1.0, 0.25 do total = total + t end
            return total
        end
        function bigstep(int n) : int
            int count = 0
            for int i = 0, n, 100000 do count = count + 1 end
            return count
        end
        function nested(int n) : int
            int total = 0
            for int i = 0, n - 1 do
                for int j = 0, i do
                    total = total + i * j
                end
            end
            return total
        end
        function classify(int x) : int
            if x < 0 then
                return -1
            elseif x == 0 then
                return 0
            elseif x < 10 then
                return 1
            else
                return 2
            end
        end
        function whileloop(int n) : int
            int steps = 0
            while n > 1 do
                if n % 2 == 0 then n = n / 2 else n = 3 * n + 1 end
                steps = steps + 1
            end
            return steps
        end
        function brk(int n) : int
            int i = 0
            while true do
                i = i + 1
                if i * i > n then break end
            end
            return i
        end
        function brk_for(int n) : int
            int found = -1
            for int i = 0, 100 do
                if i * 7 > n then
                    found = i
                    break
                end
            end
            return found
        end
        function shadow(int a) : int
            int x = a
            if a > 0 then
                int x = 100
                x = x + 1
                a = a + x
            end
            return a + x
        end
        function limit_once(int n) : int
            int calls = 0
            for int i = 0, n do calls = calls + 1 n = 0 end
            return calls
        end
        function empty_loops() : int
            for int i = 1, 0 do return 99 end
            while false do return 98 end
            return 1
        end
        function fib(int n) : int
            if n < 2 then return n end
            return fib(n - 1) + fib(n - 2)
        end
        function is_even(int n) : bool
            if n == 0 then return true end
            return is_odd(n - 1)
        end
        function is_odd(int n) : bool
            if n == 0 then return false end
            return is_even(n - 1)
        end
        function early(int a) : int
            if a > 5 then return 1 end
            if a > 3 then return 2 end
            return 3
        end
    )");

    TEST_REQUIRE(s.Call("sum", {I(100)}).i == 5050);
    TEST_REQUIRE(s.Call("sum", {I(0)}).i == 0);
    TEST_REQUIRE(s.Call("evens", {I(10)}).i == 6);
    TEST_REQUIRE(s.Call("countdown", {I(4)}).i == 10);
    TEST_REQUIRE(s.Call("floatloop").f == 0.0f + 0.25f + 0.5f + 0.75f + 1.0f);
    TEST_REQUIRE(s.Call("bigstep", {I(1000000)}).i == 11);
    {
        int total = 0;
        for (int i=0; i<10; ++i)
            for (int j=0; j<=i; ++j)
                total += i * j;
        TEST_REQUIRE(s.Call("nested", {I(10)}).i == total);
    }
    TEST_REQUIRE(s.Call("classify", {I(-5)}).i == -1);
    TEST_REQUIRE(s.Call("classify", {I(0)}).i == 0);
    TEST_REQUIRE(s.Call("classify", {I(7)}).i == 1);
    TEST_REQUIRE(s.Call("classify", {I(10)}).i == 2);
    TEST_REQUIRE(s.Call("whileloop", {I(27)}).i == 111);
    TEST_REQUIRE(s.Call("brk", {I(50)}).i == 8);
    TEST_REQUIRE(s.Call("brk_for", {I(30)}).i == 5);
    TEST_REQUIRE(s.Call("brk_for", {I(10000)}).i == -1);
    TEST_REQUIRE(s.Call("shadow", {I(5)}).i == 5 + 101 + 5);
    TEST_REQUIRE(s.Call("shadow", {I(-5)}).i == -10);
    // the limit is evaluated once
    TEST_REQUIRE(s.Call("limit_once", {I(5)}).i == 6);
    TEST_REQUIRE(s.Call("empty_loops").i == 1);
    TEST_REQUIRE(s.Call("fib", {I(15)}).i == 610);
    TEST_REQUIRE(s.Call("is_even", {I(10)}).i == 1);
    TEST_REQUIRE(s.Call("is_even", {I(7)}).i == 0);
    TEST_REQUIRE(s.Call("early", {I(9)}).i == 1);
    TEST_REQUIRE(s.Call("early", {I(4)}).i == 2);
    TEST_REQUIRE(s.Call("early", {I(1)}).i == 3);
}

void unit_test_compile_logic()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        int calls = 0
        function touch(bool result) : bool
            calls = calls + 1
            return result
        end
        function and_value(bool a, bool b) : bool return a and b end
        function or_value(bool a, bool b) : bool return a or b end
        function not_value(bool a) : bool return not a end
        function mixed(int a, int b, float f) : bool
            return (a < b and f > 0.5) or (a == b and not (f < 0.5))
        end
        function if_and(bool a, bool b) : int
            if a and b then return 1 end
            return 0
        end
        function if_or(bool a, bool b) : int
            if a or b then return 1 end
            return 0
        end
        function if_not(bool a) : int
            if not a then return 1 end
            return 0
        end
        function if_complex(bool a, bool b, bool c) : int
            if (a and not b) or (b and c) then return 1 end
            return 0
        end
        function short_and(bool a) : int
            calls = 0
            bool r = a and touch(true)
            return calls
        end
        function short_or(bool a) : int
            calls = 0
            bool r = a or touch(true)
            return calls
        end
        function short_cond_and(bool a) : int
            calls = 0
            if a and touch(true) then end
            return calls
        end
        function short_cond_or(bool a) : int
            calls = 0
            if a or touch(true) then end
            return calls
        end
        function short_while(int n) : int
            calls = 0
            int i = 0
            while i < n and touch(true) do i = i + 1 end
            return calls
        end
        function compare_vals(int a, int b) : int
            bool lt = a < b
            bool ge = a >= b
            bool eq = a == b
            bool ne = a ~= b
            int r = 0
            if lt then r = r + 1 end
            if ge then r = r + 2 end
            if eq then r = r + 4 end
            if ne then r = r + 8 end
            return r
        end
        function bool_eq(bool a, bool b) : bool return a == b end
        function self_ref(bool a) : bool
            a = a and not a
            return a
        end
    )");

    for (int a=0; a<2; ++a)
    {
        for (int b=0; b<2; ++b)
        {
            TEST_REQUIRE(s.Call("and_value", {B(a), B(b)}).i == (a && b));
            TEST_REQUIRE(s.Call("or_value", {B(a), B(b)}).i == (a || b));
            TEST_REQUIRE(s.Call("if_and", {B(a), B(b)}).i == (a && b));
            TEST_REQUIRE(s.Call("if_or", {B(a), B(b)}).i == (a || b));
            TEST_REQUIRE(s.Call("bool_eq", {B(a), B(b)}).i == (a == b));
            for (int c=0; c<2; ++c)
                TEST_REQUIRE(s.Call("if_complex", {B(a), B(b), B(c)}).i == ((a && !b) || (b && c)));
        }
        TEST_REQUIRE(s.Call("not_value", {B(a)}).i == !a);
        TEST_REQUIRE(s.Call("if_not", {B(a)}).i == !a);
        TEST_REQUIRE(s.Call("self_ref", {B(a)}).i == 0);
    }

    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (int a=-1; a<=1; ++a)
        for (int b=-1; b<=1; ++b)
            for (float f : {0.0f, 0.5f, 0.75f, nan})
                TEST_REQUIRE(s.Call("mixed", {I(a), I(b), F(f)}).i == ((a < b && f > 0.5f) || (a == b && !(f < 0.5f))));

    // the right side is only evaluated when it is needed
    TEST_REQUIRE(s.Call("short_and", {B(false)}).i == 0);
    TEST_REQUIRE(s.Call("short_and", {B(true)}).i == 1);
    TEST_REQUIRE(s.Call("short_or", {B(true)}).i == 0);
    TEST_REQUIRE(s.Call("short_or", {B(false)}).i == 1);
    TEST_REQUIRE(s.Call("short_cond_and", {B(false)}).i == 0);
    TEST_REQUIRE(s.Call("short_cond_and", {B(true)}).i == 1);
    TEST_REQUIRE(s.Call("short_cond_or", {B(true)}).i == 0);
    TEST_REQUIRE(s.Call("short_cond_or", {B(false)}).i == 1);
    TEST_REQUIRE(s.Call("short_while", {I(5)}).i == 5);
    TEST_REQUIRE(s.Call("short_while", {I(0)}).i == 0);

    for (int a=-1; a<=1; ++a)
        for (int b=-1; b<=1; ++b)
            TEST_REQUIRE(s.Call("compare_vals", {I(a), I(b)}).i == ((a < b ? 1 : 0) + (a >= b ? 2 : 0) + (a == b ? 4 : 0) + (a != b ? 8 : 0)));
}

void unit_test_compile_float_branches()
{
    TEST_CASE(test::Type::Feature)

    // every comparison with every combination of ordering and NaN, once as a
    // condition (the fused branches) and once as a value.
    Script s(R"(
        function c_lt(float a, float b) : int if a < b then return 1 end return 0 end
        function c_le(float a, float b) : int if a <= b then return 1 end return 0 end
        function c_gt(float a, float b) : int if a > b then return 1 end return 0 end
        function c_ge(float a, float b) : int if a >= b then return 1 end return 0 end
        function c_eq(float a, float b) : int if a == b then return 1 end return 0 end
        function c_ne(float a, float b) : int if a ~= b then return 1 end return 0 end
        function n_lt(float a, float b) : int if not (a < b) then return 1 end return 0 end
        function n_le(float a, float b) : int if not (a <= b) then return 1 end return 0 end
        function n_gt(float a, float b) : int if not (a > b) then return 1 end return 0 end
        function n_ge(float a, float b) : int if not (a >= b) then return 1 end return 0 end
        function n_eq(float a, float b) : int if not (a == b) then return 1 end return 0 end
        function n_ne(float a, float b) : int if not (a ~= b) then return 1 end return 0 end
        function v_lt(float a, float b) : bool return a < b end
        function v_ge(float a, float b) : bool return a >= b end
        function i_lt(int a, int b) : int if a < b then return 1 end return 0 end
        function i_le(int a, int b) : int if a <= b then return 1 end return 0 end
        function i_gt(int a, int b) : int if a > b then return 1 end return 0 end
        function i_ge(int a, int b) : int if a >= b then return 1 end return 0 end
        function i_eq(int a, int b) : int if a == b then return 1 end return 0 end
        function i_ne(int a, int b) : int if a ~= b then return 1 end return 0 end
        function in_lt(int a, int b) : int if not (a < b) then return 1 end return 0 end
        function in_le(int a, int b) : int if not (a <= b) then return 1 end return 0 end
        function in_gt(int a, int b) : int if not (a > b) then return 1 end return 0 end
        function in_ge(int a, int b) : int if not (a >= b) then return 1 end return 0 end
        function u_lt(unsigned a, unsigned b) : int if a < b then return 1 end return 0 end
        function u_ge(unsigned a, unsigned b) : int if a >= b then return 1 end return 0 end
        function u_eq(unsigned a, unsigned b) : int if a == b then return 1 end return 0 end
    )");

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float values[] = {-1.0f, 0.0f, 1.0f, nan};
    for (float a : values)
    {
        for (float b : values)
        {
            TEST_REQUIRE(s.Call("c_lt", {F(a), F(b)}).i == (a <  b));
            TEST_REQUIRE(s.Call("c_le", {F(a), F(b)}).i == (a <= b));
            TEST_REQUIRE(s.Call("c_gt", {F(a), F(b)}).i == (a >  b));
            TEST_REQUIRE(s.Call("c_ge", {F(a), F(b)}).i == (a >= b));
            TEST_REQUIRE(s.Call("c_eq", {F(a), F(b)}).i == (a == b));
            TEST_REQUIRE(s.Call("c_ne", {F(a), F(b)}).i == (a != b));
            TEST_REQUIRE(s.Call("n_lt", {F(a), F(b)}).i == !(a <  b));
            TEST_REQUIRE(s.Call("n_le", {F(a), F(b)}).i == !(a <= b));
            TEST_REQUIRE(s.Call("n_gt", {F(a), F(b)}).i == !(a >  b));
            TEST_REQUIRE(s.Call("n_ge", {F(a), F(b)}).i == !(a >= b));
            TEST_REQUIRE(s.Call("n_eq", {F(a), F(b)}).i == !(a == b));
            TEST_REQUIRE(s.Call("n_ne", {F(a), F(b)}).i == !(a != b));
            TEST_REQUIRE(s.Call("v_lt", {F(a), F(b)}).i == (a < b));
            TEST_REQUIRE(s.Call("v_ge", {F(a), F(b)}).i == (a >= b));
        }
    }
    const int ints[] = {std::numeric_limits<int32_t>::min(), -1, 0, 1, std::numeric_limits<int32_t>::max()};
    for (int a : ints)
    {
        for (int b : ints)
        {
            TEST_REQUIRE(s.Call("i_lt", {I(a), I(b)}).i == (a <  b));
            TEST_REQUIRE(s.Call("i_le", {I(a), I(b)}).i == (a <= b));
            TEST_REQUIRE(s.Call("i_gt", {I(a), I(b)}).i == (a >  b));
            TEST_REQUIRE(s.Call("i_ge", {I(a), I(b)}).i == (a >= b));
            TEST_REQUIRE(s.Call("i_eq", {I(a), I(b)}).i == (a == b));
            TEST_REQUIRE(s.Call("i_ne", {I(a), I(b)}).i == (a != b));
            TEST_REQUIRE(s.Call("in_lt", {I(a), I(b)}).i == !(a <  b));
            TEST_REQUIRE(s.Call("in_le", {I(a), I(b)}).i == !(a <= b));
            TEST_REQUIRE(s.Call("in_gt", {I(a), I(b)}).i == !(a >  b));
            TEST_REQUIRE(s.Call("in_ge", {I(a), I(b)}).i == !(a >= b));
            const auto ua = static_cast<uint32_t>(a);
            const auto ub = static_cast<uint32_t>(b);
            TEST_REQUIRE(s.Call("u_lt", {U(ua), U(ub)}).i == (ua <  ub));
            TEST_REQUIRE(s.Call("u_ge", {U(ua), U(ub)}).i == (ua >= ub));
            TEST_REQUIRE(s.Call("u_eq", {U(ua), U(ub)}).i == (ua == ub));
        }
    }
}

void unit_test_compile_vectors()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        function len2(float x, float y) : float
            vec2 v = vec2(x, y)
            return math.length(v)
        end
        function addv(float a, float b) : vec2 return vec2(a, b) + vec2(1.0, 2.0) * 2.0 end
        function subv(vec2 a, vec2 b) : vec2 return a - b end
        function mulvv(vec2 a, vec2 b) : vec2 return a * b end
        function fmulv(float s, vec2 v) : vec2 return s * v end
        function divvf(vec2 v, float s) : vec2 return v / s end
        function divvv(vec2 a, vec2 b) : vec2 return a / b end
        function negv(vec2 v) : vec2 return -v end
        function v3(float a, float b, float c) : vec3 return vec3(a, b, c) * 2.0 end
        function v4(float a, float b, float c, float d) : vec4 return vec4(a, b, c, d) end
        function v3calc(float a) : vec3 return vec3(a * 2.0, math.sin(a), a + 1.0) end
        function cross3(vec3 a, vec3 b) : vec3 return math.cross(a, b) end
        function dot2(vec2 a, vec2 b) : float return math.dot(a, b) end
        function dot3(vec3 a, vec3 b) : float return math.dot(a, b) end
        function dot4(vec4 a, vec4 b) : float return math.dot(a, b) end
        function norm2(vec2 v) : vec2 return math.normalize(v) end
        function norm3(vec3 v) : vec3 return math.normalize(v) end
        function norm4(vec4 v) : vec4 return math.normalize(v) end
        function len3(vec3 v) : float return math.length(v) end
        function len4(vec4 v) : float return math.length(v) end
        function lanes(vec4 v) : float return v.x + v.y * 2.0 + v.z * 3.0 + v.w * 4.0 end
        function setx(vec3 v, float f) : vec3
            v.x = f
            v.z = v.z + 1.0
            return v
        end
        function swap(float x, float y) : vec2
            vec2 v = vec2(x, y)
            v = vec2(v.y, v.x)
            return v
        end
        function chain(vec2 a) : vec2
            vec2 b = a + a
            vec2 c = b * 2.0 - a
            return c
        end
        function rotate(vec2 v, float angle) : vec2
            float c = math.cos(angle)
            float s = math.sin(angle)
            return vec2(v.x * c - v.y * s, v.x * s + v.y * c)
        end
        function lane_of_call(float a) : float return vec2(a, a * 2.0).y end
    )");

    TEST_REQUIRE(Near(s.Call("len2", {F(3.0f), F(4.0f)}).f, 5.0f));
    {
        const auto v = s.Call("addv", {F(1.0f), F(2.0f)});
        TEST_REQUIRE(v.v[0] == 3.0f && v.v[1] == 6.0f && v.v[2] == 0.0f && v.v[3] == 0.0f);
    }
    {
        const auto v = s.Call("subv", {MakeSlot(5.0f, 3.0f), MakeSlot(1.0f, 2.0f)});
        TEST_REQUIRE(v.v[0] == 4.0f && v.v[1] == 1.0f);
        const auto w = s.Call("mulvv", {MakeSlot(5.0f, 3.0f), MakeSlot(2.0f, 4.0f)});
        TEST_REQUIRE(w.v[0] == 10.0f && w.v[1] == 12.0f);
        const auto x = s.Call("fmulv", {F(2.0f), MakeSlot(5.0f, 3.0f)});
        TEST_REQUIRE(x.v[0] == 10.0f && x.v[1] == 6.0f);
        const auto y = s.Call("divvf", {MakeSlot(5.0f, 3.0f), F(2.0f)});
        TEST_REQUIRE(y.v[0] == 2.5f && y.v[1] == 1.5f);
        const auto z = s.Call("divvv", {MakeSlot(6.0f, 3.0f), MakeSlot(2.0f, 4.0f)});
        TEST_REQUIRE(z.v[0] == 3.0f && z.v[1] == 0.75f);
        const auto n = s.Call("negv", {MakeSlot(5.0f, -3.0f)});
        TEST_REQUIRE(n.v[0] == -5.0f && n.v[1] == 3.0f);
    }
    {
        const auto v = s.Call("v3", {F(1.0f), F(2.0f), F(3.0f)});
        TEST_REQUIRE(v.v[0] == 2.0f && v.v[1] == 4.0f && v.v[2] == 6.0f && v.v[3] == 0.0f);
        const auto w = s.Call("v4", {F(1.0f), F(2.0f), F(3.0f), F(4.0f)});
        TEST_REQUIRE(w.v[0] == 1.0f && w.v[1] == 2.0f && w.v[2] == 3.0f && w.v[3] == 4.0f);
        const auto x = s.Call("v3calc", {F(0.5f)});
        TEST_REQUIRE(x.v[0] == 1.0f && Near(x.v[1], std::sin(0.5f)) && x.v[2] == 1.5f);
    }
    {
        const auto v = s.Call("cross3", {MakeSlot(1.0f, 0.0f, 0.0f), MakeSlot(0.0f, 1.0f, 0.0f)});
        TEST_REQUIRE(v.v[0] == 0.0f && v.v[1] == 0.0f && v.v[2] == 1.0f);
    }
    TEST_REQUIRE(s.Call("dot2", {MakeSlot(1.0f, 2.0f), MakeSlot(3.0f, 4.0f)}).f == 11.0f);
    TEST_REQUIRE(s.Call("dot3", {MakeSlot(1.0f, 2.0f, 3.0f), MakeSlot(4.0f, 5.0f, 6.0f)}).f == 32.0f);
    TEST_REQUIRE(s.Call("dot4", {MakeSlot(1.0f, 2.0f, 3.0f, 4.0f), MakeSlot(5.0f, 6.0f, 7.0f, 8.0f)}).f == 70.0f);
    {
        const auto v = s.Call("norm2", {MakeSlot(3.0f, 4.0f)});
        TEST_REQUIRE(Near(v.v[0], 0.6f) && Near(v.v[1], 0.8f));
        const auto w = s.Call("norm3", {MakeSlot(2.0f, 3.0f, 6.0f)});
        TEST_REQUIRE(Near(w.v[2], 6.0f / 7.0f));
        const auto x = s.Call("norm4", {MakeSlot(1.0f, 2.0f, 2.0f, 4.0f)});
        TEST_REQUIRE(Near(x.v[3], 0.8f));
    }
    TEST_REQUIRE(Near(s.Call("len3", {MakeSlot(2.0f, 3.0f, 6.0f)}).f, 7.0f));
    TEST_REQUIRE(Near(s.Call("len4", {MakeSlot(1.0f, 2.0f, 2.0f, 4.0f)}).f, 5.0f));
    TEST_REQUIRE(s.Call("lanes", {MakeSlot(1.0f, 2.0f, 3.0f, 4.0f)}).f == 1.0f + 4.0f + 9.0f + 16.0f);
    {
        const auto v = s.Call("setx", {MakeSlot(1.0f, 2.0f, 3.0f), F(9.0f)});
        TEST_REQUIRE(v.v[0] == 9.0f && v.v[1] == 2.0f && v.v[2] == 4.0f);
    }
    {
        // reading a vector's lanes into a new vector over the same variable
        const auto v = s.Call("swap", {F(1.0f), F(2.0f)});
        TEST_REQUIRE(v.v[0] == 2.0f && v.v[1] == 1.0f);
        const auto w = s.Call("chain", {MakeSlot(1.0f, 2.0f)});
        TEST_REQUIRE(w.v[0] == 3.0f && w.v[1] == 6.0f);
        const auto r = s.Call("rotate", {MakeSlot(1.0f, 0.0f), F(1.5707963f)});
        TEST_REQUIRE(Near(r.v[0], 0.0f, 1e-6f) && Near(r.v[1], 1.0f, 1e-6f));
    }
    TEST_REQUIRE(s.Call("lane_of_call", {F(3.0f)}).f == 6.0f);
}

void unit_test_compile_math()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        function f_sin(float x) : float return math.sin(x) end
        function f_cos(float x) : float return math.cos(x) end
        function f_sqrt(float x) : float return math.sqrt(x) end
        function f_floor(float x) : float return math.floor(x) end
        function f_abs(float x) : float return math.abs(x) end
        function i_abs(int x) : int return math.abs(x) end
        function f_atan2(float y, float x) : float return math.atan2(y, x) end
        function f_fmod(float a, float b) : float return math.fmod(a, b) end
        function f_pow(float a, float b) : float return math.pow(a, b) end
        function f_min(float a, float b) : float return math.min(a, b) end
        function f_max(float a, float b) : float return math.max(a, b) end
        function i_min(int a, int b) : int return math.min(a, b) end
        function i_max(int a, int b) : int return math.max(a, b) end
        function clamp(float v, float lo, float hi) : float return math.max(lo, math.min(hi, v)) end
        function pi() : float return math.pi end
        function nest(float x) : float return math.sqrt(math.abs(math.sin(x) * math.cos(x))) end
    )");
    TEST_REQUIRE(SameFloat(s.Call("f_sin", {F(1.0f)}).f, std::sin(1.0f)));
    TEST_REQUIRE(SameFloat(s.Call("f_cos", {F(1.0f)}).f, std::cos(1.0f)));
    TEST_REQUIRE(s.Call("f_sqrt", {F(9.0f)}).f == 3.0f);
    TEST_REQUIRE(s.Call("f_floor", {F(-1.5f)}).f == -2.0f);
    TEST_REQUIRE(s.Call("f_abs", {F(-1.5f)}).f == 1.5f);
    TEST_REQUIRE(s.Call("i_abs", {I(-7)}).i == 7);
    TEST_REQUIRE(SameFloat(s.Call("f_atan2", {F(1.0f), F(2.0f)}).f, std::atan2(1.0f, 2.0f)));
    TEST_REQUIRE(SameFloat(s.Call("f_fmod", {F(7.5f), F(2.0f)}).f, std::fmod(7.5f, 2.0f)));
    TEST_REQUIRE(SameFloat(s.Call("f_pow", {F(2.0f), F(10.0f)}).f, std::pow(2.0f, 10.0f)));
    TEST_REQUIRE(s.Call("f_min", {F(1.0f), F(2.0f)}).f == 1.0f);
    TEST_REQUIRE(s.Call("f_max", {F(1.0f), F(2.0f)}).f == 2.0f);
    TEST_REQUIRE(s.Call("i_min", {I(-1), I(2)}).i == -1);
    TEST_REQUIRE(s.Call("i_max", {I(-1), I(2)}).i == 2);
    TEST_REQUIRE(s.Call("clamp", {F(5.0f), F(0.0f), F(1.0f)}).f == 1.0f);
    TEST_REQUIRE(s.Call("clamp", {F(-5.0f), F(0.0f), F(1.0f)}).f == 0.0f);
    TEST_REQUIRE(s.Call("clamp", {F(0.25f), F(0.0f), F(1.0f)}).f == 0.25f);
    TEST_REQUIRE(s.Call("pi").f == 3.14159265358979323846f);
    TEST_REQUIRE(SameFloat(s.Call("nest", {F(0.7f)}).f, std::sqrt(std::fabs(std::sin(0.7f) * std::cos(0.7f)))));
}

void unit_test_compile_calls()
{
    TEST_CASE(test::Type::Feature)

    // arguments and results built in the call window
    Script s(R"(
        function add(int a, int b) : int return a + b end
        function six(int a, int b, int c, int d, int e, int f) : int
            return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f
        end
        function fib(int n) : int
            if n < 2 then return n end
            return fib(n - 1) + fib(n - 2)
        end
        function nested(int a, int b) : int return add(add(a, b), add(b, a)) + add(a, 1) end
        function in_args(int n) : int return six(n, add(n, 1), fib(n), add(add(n, n), n), 5, fib(add(n, 1))) end
        function fib_of_fib(int n) : int return fib(fib(n)) end
        function in_vec(float a) : vec3 return vec3(Half(a), Half(Half(a)), a) end
        function Half(float x) : float return x * 0.5 end
        function after_call(int a) : int
            int x = a * 2
            int y = add(x, 1)
            int z = add(y, x)
            return x + y + z
        end
        function cond_call(int a) : int
            if add(a, 1) > 5 and add(a, 2) < 20 then return 1 end
            return 0
        end
        function ret_vec(float a) : vec2 return vec2(a, a + 1.0) end
        function use_vec(float a) : float
            vec2 v = ret_vec(a)
            return v.x + v.y
        end
        function void_fn(int a) : int
            int x = a
            nothing()
            return x
        end
        function nothing() end
        function assign_call(int a) : int
            int x = 1
            x = add(a, 10)
            x = add(x, x)
            a = add(x, a)
            return a
        end
        function assign_float_call(float a) : float
            float x = 0.0
            x = Half(a)
            a = Half(x + a)
            return a * 100.0 + x
        end
        function assign_vec_call(float a) : vec2
            vec2 v = vec2(0.0, 0.0)
            v = ret_vec(a)
            v = ret_vec(v.y)
            return v
        end
        function assign_global_call() : int
            gcount = add(gcount, 5)
            gcount = add(gcount, gcount)
            return gcount
        end
        function assign_lane_call(float a) : vec2
            vec2 v = vec2(1.0, 1.0)
            v.y = Half(a)
            v.x = Half(v.y)
            return v
        end
        function arg_from_assign(int a) : int
            int x = a
            x = add(x, add(x, 1))
            return add(x, x)
        end
        int gcount = 1
        function dirty() : int
            int a = 111
            int b = 222
            float c = 3.5
            vec3 v = vec3(7.0, 8.0, 9.0)
            vec4 w = vec4(1.0, 2.0, 3.0, 4.0)
            bool d = true
            return a + b + int(c) + int(v.x) + int(w.w)
        end
        function zeroed() : float
            int a
            float b
            vec3 v
            vec4 w
            bool c
            unsigned u
            float total = float(a) + b + v.x + v.y + v.z + w.x + w.y + w.z + w.w + float(u)
            if c then total = total + 1000.0 end
            return total
        end
        function many_locals(int a) : int
            int b = a + 1
            int c = b + 1
            int d = c + 1
            int e = add(d, add(c, add(b, a)))
            return e + b + c + d
        end
    )");
    TEST_REQUIRE(s.Call("add", {I(2), I(3)}).i == 5);
    TEST_REQUIRE(s.Call("six", {I(1), I(1), I(1), I(1), I(1), I(1)}).i == 21);
    TEST_REQUIRE(s.Call("nested", {I(2), I(3)}).i == 5 + 5 + 3);
    {
        const auto fib = [](int n) { int a = 0, b = 1; for (int i=0; i<n; ++i) { int t = a + b; a = b; b = t; } return a; };
        const int n = 6;
        TEST_REQUIRE(s.Call("in_args", {I(n)}).i == n + 2 * (n + 1) + 3 * fib(n) + 4 * (n * 3) + 5 * 5 + 6 * fib(n + 1));
        TEST_REQUIRE(s.Call("fib_of_fib", {I(5)}).i == fib(fib(5)));
    }
    {
        const auto v = s.Call("in_vec", {F(8.0f)});
        TEST_REQUIRE(v.v[0] == 4.0f && v.v[1] == 2.0f && v.v[2] == 8.0f);
    }
    TEST_REQUIRE(s.Call("after_call", {I(3)}).i == 6 + 7 + 13);
    TEST_REQUIRE(s.Call("cond_call", {I(10)}).i == 1);
    TEST_REQUIRE(s.Call("cond_call", {I(2)}).i == 0);
    TEST_REQUIRE(s.Call("cond_call", {I(30)}).i == 0);
    TEST_REQUIRE(s.Call("use_vec", {F(2.0f)}).f == 5.0f);
    TEST_REQUIRE(s.Call("void_fn", {I(7)}).i == 7);
    TEST_REQUIRE(s.Call("many_locals", {I(1)}).i == (4 + 3 + 2 + 1) + 2 + 3 + 4);
    // a variable without a value is zero, also when the registers have junk in them.
    s.Call("dirty");
    TEST_REQUIRE(s.Call("zeroed").f == 0.0f);
    // the result of a call is moved to the variable that is assigned
    TEST_REQUIRE(s.Call("assign_call", {I(3)}).i == 26 + 3);
    TEST_REQUIRE(s.Call("assign_float_call", {F(8.0f)}).f == 6.0f * 100.0f + 4.0f);
    {
        const auto v = s.Call("assign_vec_call", {F(2.0f)});
        TEST_REQUIRE(v.v[0] == 3.0f && v.v[1] == 4.0f);
        const auto w = s.Call("assign_lane_call", {F(8.0f)});
        TEST_REQUIRE(w.v[0] == 2.0f && w.v[1] == 4.0f);
    }
    TEST_REQUIRE(s.Call("assign_global_call").i == 12);
    TEST_REQUIRE(s.Call("arg_from_assign", {I(3)}).i == 2 * (3 + 4));
}

void unit_test_compile_variables()
{
    TEST_CASE(test::Type::Feature)

    // The script's variables are stored in the VM. Every VM has its own.
    const std::string source = R"(
        int counter = 10
        float scale = 2.5
        vec2 pos = vec2(1.0, 2.0)
        unsigned mask = 0xFFu
        bool flag = true
        int computed = counter * 3 + 1
        int zero
        float fzero
        vec3 vzero

        function bump() : int
            counter = counter + 1
            return counter
        end
        function get_scale() : float return scale * 2.0 end
        function get_pos() : vec2 return pos end
        function move()
            pos.x = pos.x + 1.0
            pos.y = 5.0
        end
        function get_mask() : unsigned return mask end
        function get_flag() : bool return flag end
        function toggle() flag = not flag end
        function get_computed() : int return computed end
        function get_zero() : int return zero end
        function get_vzero() : vec3 return vzero end
        function set_scale(float s) scale = s end
        function shadowed(int counter) : int
            counter = counter + 1
            return counter
        end
        function lane_global() : float
            vzero.z = 4.0
            return vzero.z + vzero.x
        end
        function sum_up(int n) : int
            zero = 0
            for int i = 1, n do zero = zero + i end
            return zero
        end
    )";
    Script s(source);
    TEST_REQUIRE(s.Call("get_scale").f == 5.0f);
    TEST_REQUIRE(s.Call("get_mask").u == 0xffu);
    TEST_REQUIRE(s.Call("get_flag").i == 1);
    TEST_REQUIRE(s.Call("get_computed").i == 31);
    TEST_REQUIRE(s.Call("get_zero").i == 0);
    {
        const auto v = s.Call("get_pos");
        TEST_REQUIRE(v.v[0] == 1.0f && v.v[1] == 2.0f);
    }
    TEST_REQUIRE(s.Call("bump").i == 11);
    TEST_REQUIRE(s.Call("bump").i == 12);
    s.Call("move");
    s.Call("move");
    {
        const auto v = s.Call("get_pos");
        TEST_REQUIRE(v.v[0] == 3.0f && v.v[1] == 5.0f);
    }
    s.Call("toggle");
    TEST_REQUIRE(s.Call("get_flag").i == 0);
    s.Call("set_scale", {F(4.0f)});
    TEST_REQUIRE(s.Call("get_scale").f == 8.0f);
    // a local or a parameter hides the script variable
    TEST_REQUIRE(s.Call("shadowed", {I(100)}).i == 101);
    TEST_REQUIRE(s.Call("bump").i == 13);
    TEST_REQUIRE(s.Call("lane_global").f == 4.0f);
    TEST_REQUIRE(s.Call("sum_up", {I(10)}).i == 55);
    TEST_REQUIRE(s.Call("get_zero").i == 55);

    // a second VM running the same program starts from the initial values
    {
        VM other(1024, 16);
        std::string error;
        TEST_REQUIRE(other.Load(&s.program, &error));
        other.Initialize();
        TEST_REQUIRE(CallOrFail(other, s.Find("bump")).i == 11);
        TEST_REQUIRE(s.Call("bump").i == 14);
        TEST_REQUIRE(CallOrFail(other, s.Find("get_scale")).f == 5.0f);
    }
    // Initialize resets the state
    s.vm.Initialize();
    TEST_REQUIRE(s.Call("bump").i == 11);
    TEST_REQUIRE(s.Call("get_zero").i == 0);

    // a script without initial values has no initializer function
    {
        Script t("int a\nfunction get() : int return a end");
        TEST_REQUIRE(!t.program.has_init);
        TEST_REQUIRE(t.Call("get").i == 0);
    }
    // initializers can call functions, including ones that are defined later
    {
        Script t("int a = Triple(4)\nint b = a + 1\nfunction get() : int return b end\nfunction Triple(int x) : int return x * 3 end");
        TEST_REQUIRE(t.Call("get").i == 13);
    }
}

void unit_test_compile_natives()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        function touch(NodeRef node, float v) : float
            node:SetX(v)
            node:SetX(node:GetX() * 2.0)
            return node:GetX()
        end
        function trans(NodeRef node, float a) : vec2
            node:SetTranslation(vec2(a, a + 1.0))
            vec2 p = node:GetTranslation()
            return p * 2.0
        end
        function chain(NodeRef node) : float
            node:Self():SetX(7.0)
            return node:Self():Self():GetX()
        end
        function is_at(NodeRef node, float v) : bool
            node:SetX(v)
            return node:IsAt(v) and not node:IsAt(v + 1.0)
        end
        function free_fn(float x) : float return Twice(Twice(x)) + 1.0 end
        function in_cond(NodeRef node) : int
            node:SetX(3.0)
            if node:GetX() > 2.0 and node:IsAt(3.0) then return 1 end
            return 0
        end
        function pass(NodeRef a, NodeRef b, float v) : float
            a:SetX(v)
            b:SetX(a:GetX() + 1.0)
            return b:GetX() - a:GetX()
        end
        function local_obj(NodeRef node) : float
            NodeRef alias = node
            alias:SetX(5.0)
            NodeRef other = node:Self()
            return other:GetX()
        end
    )");

    Node node, other;
    TEST_REQUIRE(s.Call("touch", {O(&node), F(2.5f)}).f == 5.0f);
    TEST_REQUIRE(node.x == 5.0f);
    {
        const auto v = s.Call("trans", {O(&node), F(1.5f)});
        TEST_REQUIRE(v.v[0] == 3.0f && v.v[1] == 5.0f);
        TEST_REQUIRE(node.pos == glm::vec2(1.5f, 2.5f));
    }
    TEST_REQUIRE(s.Call("chain", {O(&node)}).f == 7.0f);
    TEST_REQUIRE(s.Call("is_at", {O(&node), F(2.0f)}).i == 1);
    TEST_REQUIRE(s.Call("free_fn", {F(3.0f)}).f == 13.0f);
    TEST_REQUIRE(s.Call("in_cond", {O(&node)}).i == 1);
    TEST_REQUIRE(s.Call("pass", {O(&node), O(&other), F(4.0f)}).f == 1.0f);
    TEST_REQUIRE(node.x == 4.0f && other.x == 5.0f);
    TEST_REQUIRE(s.Call("local_obj", {O(&node)}).f == 5.0f);
}

void unit_test_compile_native_integers()
{
    TEST_CASE(test::Type::Feature)

    // size_t is an unsigned in the script and int64_t is an int.
    Script s(R"(
        function twice(unsigned a) : unsigned return SizeTwice(a) end
        function sum(int a, int b) : int return WideSum(a, b) end
        function nested(unsigned a) : unsigned return SizeTwice(SizeTwice(a) + 1u) end
    )");
    TEST_REQUIRE(s.Call("twice", {U(21)}).u == 42u);
    TEST_REQUIRE(s.Call("twice", {U(0x7fffffffu)}).u == 0xfffffffeu);
    TEST_REQUIRE(s.Call("sum", {I(-5), I(3)}).i == -2);
    TEST_REQUIRE(s.Call("nested", {U(3)}).u == 14u);

    // the types don't convert to each other.
    ExpectError("function f(int a) : unsigned return SizeTwice(a) end", "",
                "argument 1 of 'SizeTwice' must be unsigned but it is int (convert it with unsigned(...))");
    ExpectError("function f(unsigned a) : int return WideSum(a, a) end", "",
                "argument 1 of 'WideSum' must be int but it is unsigned (convert it with int(...))");
    ExpectError("function f(unsigned a) : int return SizeTwice(a) end", "",
                "the returned value must be int but it is unsigned (convert it with int(...))");
    ExpectError("function f(float a) : unsigned return SizeTwice(a) end", "",
                "must be unsigned but it is float (convert it with unsigned(int(...)))");
    TEST_REQUIRE(g_error_mismatches == 0);
}

static Slot D(double v)   { return MakeSlot(v); }
Slot Str(const char* text)
{ return MakeSlot(StringRef {text, static_cast<uint32_t>(std::strlen(text))}); }
static std::string Text(const Slot& slot)
{ return std::string(slot.s.data ? slot.s.data : "", slot.s.size); }

void unit_test_compile_literals()
{
    TEST_CASE(test::Type::Feature)

    // A number that is written in the program has no type until the context wants
    // one. An integer is an int or an unsigned, a float is a float or a double. The
    // variables never convert and an integer never becomes a float.
    Script s(R"(
        function u1() : unsigned return 5 end
        function u2() : unsigned return 4294967295 end
        function u3() : unsigned return 0xFFFFFFFF end
        function u4() : unsigned return 2147483647 + 1 end
        function u5(unsigned x) : unsigned return x + 1 end
        function u6(unsigned x) : unsigned return 3 * x - 1 end
        function u7(unsigned x) : bool return x == 0 end
        function u8(unsigned x) : bool return x > 10 end
        function u9(unsigned x) : unsigned
            unsigned y = 7
            y = y + x
            return y
        end
        function i1() : int return -2147483648 end
        function i2() : int return 2147483647 end
        function i3(int x) : int return x * 2 + 1 end
        function i4() : int return (7 - 10) * 3 end
        function takes(unsigned a, int b, float c, double d) : double
            return double(a) + double(b) + double(c) + d
        end
        function pass() : double return takes(5, 6, 7.5, 8.25) end
        function f1() : float return 0.1 end
        function d1() : double return 0.1 end
        function d2() : double return 0.1 + 0.2 end
        function f2() : float return 0.1 + 0.2 end
        function d3() : double return 1.0 / 3.0 end
        function f3() : float return 1.0 / 3.0 end
        function d4(double x) : double return x * 2.5 + 1.0 end
        function f4(float x) : float return x * 2.5 + 1.0 end
        function d5(double x) : double return math.min(x, 1.5) end
        function d6(double x) : double return math.min(1.5, x) end
        function d7(double x) : double return math.sin(x) + math.pi end
        function f5(float x) : float return math.sin(x) + math.pi end
        function f6() : float return math.sin(0.5) end
        function pi_f() : float return math.pi end
        function pi_d() : double return math.pi end
        function e1() : float return float(5) end
        function e2() : double return double(5) end
        function e3() : unsigned return unsigned(5) end
        function e4() : float return float(2.5) end
        function k1(double x) : bool return x < 0.5 end
        function k2(float x) : bool return 0.5 < x end
        function neg(double x) : double return -x * -2.0 end
        function v1() : vec2 return vec2(1.5, -2.5) end
        function loops() : double
            double t = 0.0
            for double i = 0.0, 1.0, 0.25 do t = t + i end
            return t
        end
        function uloop(unsigned n) : unsigned
            unsigned t = 0
            return t + n
        end
        function mod(double a) : double return a % 2.0 end
        function exact() : double return 16777217.0 end
        function umin(unsigned a, unsigned b) : unsigned return math.min(a, b) end
        function umax(unsigned a, unsigned b) : unsigned return math.max(a, b) end
        function uabs(unsigned a) : unsigned return math.abs(a) end
        function umin_lit(unsigned a) : unsigned return math.min(a, 10) end
        function umax_lit(unsigned a) : unsigned return math.max(100, a) end
        function ucmp(unsigned a, unsigned b) : int
            int r = 0
            if a < b then r = r + 1 end
            if a <= b then r = r + 2 end
            if a > b then r = r + 4 end
            if a >= b then r = r + 8 end
            if a == b then r = r + 16 end
            if a ~= b then r = r + 32 end
            return r
        end
        function unot(unsigned a, unsigned b) : int
            int r = 0
            if not (a < b) then r = r + 1 end
            if not (a <= b) then r = r + 2 end
            if not (a > b) then r = r + 4 end
            if not (a >= b) then r = r + 8 end
            return r
        end
        function uwhile(unsigned n) : unsigned
            unsigned i = 0
            unsigned t = 0
            while i < n do t = t + i i = i + 1 end
            return t
        end
        function usum(unsigned a, unsigned b) : unsigned
            unsigned t = 0
            for unsigned i = a, b do t = t + i end
            return t
        end
        function ustep(unsigned a, unsigned b) : unsigned
            unsigned t = 0
            for unsigned i = a, b, 3 do t = t + i end
            return t
        end
        function ubigstep() : unsigned
            unsigned n = 0
            for unsigned i = 0, 4000000000, 1000000000 do n = n + 1 end
            return n
        end
        function ularge() : unsigned
            unsigned n = 0
            for unsigned i = 2147483646, 2147483650 do n = n + 1 end
            return n
        end
        function utop() : unsigned
            unsigned n = 0
            for unsigned i = 4294967290, 4294967295 do n = n + 1 end
            return n
        end
        function utop_step() : unsigned
            unsigned n = 0
            for unsigned i = 4294967290, 4294967295, 4 do n = n + 1 end
            return n
        end
        function itop() : int
            int n = 0
            for int i = 2147483645, 2147483647 do n = n + 1 end
            return n
        end
        function itop_down() : int
            int n = 0
            for int i = -2147483646, -2147483648, -1 do n = n + 1 end
            return n
        end
        function itop_down_step() : int
            int n = 0
            for int i = -2147483640, -2147483648, -5 do n = n + 1 end
            return n
        end
        function ubreak(unsigned n) : unsigned
            unsigned last = 0
            for unsigned i = 1, n do
                if i > 4 then break end
                last = i
            end
            return last
        end
        function uvar() : unsigned
            unsigned t = 0
            for unsigned i = 1, 3 do t = t * 10 + i end
            return t
        end
        function dv() : int return 7 / 2 end
        function dvn() : int return -7 / 2 end
        function md() : int return -7 % 3 end
        function fd() : double return 7.5 % 2.0 end
        function cmpc() : bool return 1 < 2 and 3 >= 3 and 4 ~= 5 and not (2 > 2) and 1.5 > 1.25 and 2.0 <= 2.0 end
        function big_text() : string return tostring(3000000000) end
        function small_text() : string return tostring(-5) .. tostring(2147483647) end
        function real_text() : string return tostring(0.5) .. ' ' .. tostring(2.0) end
    )");

    TEST_REQUIRE(s.Call("u1").u == 5u);
    TEST_REQUIRE(s.Call("u2").u == 4294967295u);
    TEST_REQUIRE(s.Call("u3").u == 0xffffffffu);
    // the constants are computed exactly, so this is 2147483648 and it is an unsigned
    TEST_REQUIRE(s.Call("u4").u == 2147483648u);
    TEST_REQUIRE(s.Call("u5", {U(3)}).u == 4u);
    TEST_REQUIRE(s.Call("u6", {U(4)}).u == 11u);
    TEST_REQUIRE(s.Call("u7", {U(0)}).i == 1);
    TEST_REQUIRE(s.Call("u7", {U(1)}).i == 0);
    TEST_REQUIRE(s.Call("u8", {U(11)}).i == 1);
    TEST_REQUIRE(s.Call("u8", {U(10)}).i == 0);
    TEST_REQUIRE(s.Call("u8", {U(0xffffffffu)}).i == 1);
    TEST_REQUIRE(s.Call("u9", {U(3)}).u == 10u);
    TEST_REQUIRE(s.Call("i1").i == std::numeric_limits<int32_t>::min());
    TEST_REQUIRE(s.Call("i2").i == std::numeric_limits<int32_t>::max());
    TEST_REQUIRE(s.Call("i3", {I(5)}).i == 11);
    TEST_REQUIRE(s.Call("i4").i == -9);
    TEST_REQUIRE(s.Call("pass").d == 26.75);
    TEST_REQUIRE(s.Call("f1").f == 0.1f);
    TEST_REQUIRE(s.Call("d1").d == 0.1);
    // the sum of the constants is the double sum and it's converted when it is used.
    TEST_REQUIRE(s.Call("d2").d == 0.1 + 0.2);
    TEST_REQUIRE(s.Call("d2").d != 0.3);
    TEST_REQUIRE(s.Call("f2").f == static_cast<float>(0.1 + 0.2));
    TEST_REQUIRE(s.Call("d3").d == 1.0 / 3.0);
    TEST_REQUIRE(s.Call("f3").f == static_cast<float>(1.0 / 3.0));
    TEST_REQUIRE(s.Call("d4", {D(2.0)}).d == 6.0);
    TEST_REQUIRE(s.Call("f4", {F(2.0f)}).f == 6.0f);
    TEST_REQUIRE(s.Call("d5", {D(2.0)}).d == 1.5);
    TEST_REQUIRE(s.Call("d5", {D(1.0)}).d == 1.0);
    TEST_REQUIRE(s.Call("d6", {D(2.0)}).d == 1.5);
    TEST_REQUIRE(s.Call("d6", {D(1.0)}).d == 1.0);
    TEST_REQUIRE(s.Call("d7", {D(0.5)}).d == std::sin(0.5) + 3.14159265358979323846);
    TEST_REQUIRE(s.Call("f5", {F(0.5f)}).f == std::sin(0.5f) + 3.14159265358979323846f);
    // no context: float
    TEST_REQUIRE(s.Call("f6").f == std::sin(0.5f));
    TEST_REQUIRE(s.Call("pi_f").f == 3.14159265358979323846f);
    TEST_REQUIRE(s.Call("pi_d").d == 3.14159265358979323846);
    TEST_REQUIRE(s.Call("e1").f == 5.0f);
    TEST_REQUIRE(s.Call("e2").d == 5.0);
    TEST_REQUIRE(s.Call("e3").u == 5u);
    TEST_REQUIRE(s.Call("e4").f == 2.5f);
    TEST_REQUIRE(s.Call("k1", {D(0.25)}).i == 1);
    TEST_REQUIRE(s.Call("k1", {D(0.75)}).i == 0);
    TEST_REQUIRE(s.Call("k2", {F(1.0f)}).i == 1);
    TEST_REQUIRE(s.Call("neg", {D(3.0)}).d == 6.0);
    {
        const auto v = s.Call("v1");
        TEST_REQUIRE(v.v[0] == 1.5f && v.v[1] == -2.5f);
    }
    TEST_REQUIRE(s.Call("loops").d == 2.5);
    TEST_REQUIRE(s.Call("uloop", {U(9)}).u == 9u);
    TEST_REQUIRE(s.Call("mod", {D(7.5)}).d == 1.5);
    // a double has the digits that a float doesn't
    TEST_REQUIRE(s.Call("exact").d == 16777217.0);
    TEST_REQUIRE(s.Call("umin", {U(0xfffffff0u), U(3)}).u == 3u);
    TEST_REQUIRE(s.Call("umin", {U(3), U(0xfffffff0u)}).u == 3u);
    TEST_REQUIRE(s.Call("umax", {U(0xfffffff0u), U(3)}).u == 0xfffffff0u);
    TEST_REQUIRE(s.Call("umax", {U(3), U(0xfffffff0u)}).u == 0xfffffff0u);
    TEST_REQUIRE(s.Call("uabs", {U(0xfffffff0u)}).u == 0xfffffff0u);
    TEST_REQUIRE(s.Call("umin_lit", {U(0xfffffff0u)}).u == 10u);
    TEST_REQUIRE(s.Call("umin_lit", {U(4)}).u == 4u);
    TEST_REQUIRE(s.Call("umax_lit", {U(0xfffffff0u)}).u == 0xfffffff0u);
    TEST_REQUIRE(s.Call("umax_lit", {U(4)}).u == 100u);
    // unsigned comparisons in conditions (the large values are negative as ints)
    for (uint32_t a : {0u, 1u, 0x7fffffffu, 0x80000000u, 0xffffffffu})
    {
        for (uint32_t b : {0u, 1u, 0x7fffffffu, 0x80000000u, 0xffffffffu})
        {
            const int expected = (a < b ? 1 : 0) + (a <= b ? 2 : 0) + (a > b ? 4 : 0) + (a >= b ? 8 : 0) +
                                 (a == b ? 16 : 0) + (a != b ? 32 : 0);
            TEST_REQUIRE(s.Call("ucmp", {U(a), U(b)}).i == expected);
            const int negated = (!(a < b) ? 1 : 0) + (!(a <= b) ? 2 : 0) + (!(a > b) ? 4 : 0) + (!(a >= b) ? 8 : 0);
            TEST_REQUIRE(s.Call("unot", {U(a), U(b)}).i == negated);
        }
    }
    TEST_REQUIRE(s.Call("uwhile", {U(5)}).u == 10u);
    // for loops with an unsigned counter
    TEST_REQUIRE(s.Call("usum", {U(1), U(4)}).u == 10u);
    TEST_REQUIRE(s.Call("usum", {U(5), U(4)}).u == 0u);
    TEST_REQUIRE(s.Call("usum", {U(0), U(0)}).u == 0u);
    TEST_REQUIRE(s.Call("usum", {U(3), U(3)}).u == 3u);
    TEST_REQUIRE(s.Call("ustep", {U(0), U(10)}).u == 0u + 3u + 6u + 9u);
    TEST_REQUIRE(s.Call("ubigstep").u == 5u);
    // the loop runs through the values that are negative as ints
    TEST_REQUIRE(s.Call("ularge").u == 5u);
    TEST_REQUIRE(s.Call("ubreak", {U(10)}).u == 4u);
    // the counter doesn't wrap around at the end of the range
    TEST_REQUIRE(s.Call("utop").u == 6u);
    TEST_REQUIRE(s.Call("utop_step").u == 2u);
    TEST_REQUIRE(s.Call("itop").i == 3);
    TEST_REQUIRE(s.Call("itop_down").i == 3);
    TEST_REQUIRE(s.Call("itop_down_step").i == 2);
    TEST_REQUIRE(s.Call("uvar").u == 123u);
    TEST_REQUIRE(s.Call("dv").i == 3);
    TEST_REQUIRE(s.Call("dvn").i == -3);
    TEST_REQUIRE(s.Call("md").i == -1);
    TEST_REQUIRE(s.Call("fd").d == 1.5);
    TEST_REQUIRE(s.Call("cmpc").i == 1);
    // when the context doesn't want a type an integer is an int, or an unsigned
    // if it's too large for that. A float is a float.
    TEST_REQUIRE(Text(s.Call("big_text")) == "3000000000");
    TEST_REQUIRE(Text(s.Call("small_text")) == "-52147483647");
    TEST_REQUIRE(Text(s.Call("real_text")) == "0.5 2.0");

    // The constant expressions are folded: no arithmetic is left in the code.
    TEST_REQUIRE(s.CodeSize("u4") == 3);
    TEST_REQUIRE(s.CodeSize("i4") == 3);
    TEST_REQUIRE(s.CodeSize("d2") == 3);
    TEST_REQUIRE(s.CodeSize("u1") == 3);

    // problems
    const auto expect = [](const std::string& body, const std::string& message) {
        const auto error = CompileError("function f(unsigned u, int i, float x, double d) : int\n" + body + "\n return 0 end");
        if (error.find(message) == std::string::npos)
            std::fprintf(stderr, "'%s': expected '%s' got '%s'\n", body.c_str(), message.c_str(), error.c_str());
        TEST_REQUIRE(error.find(message) != std::string::npos);
    };
    expect("for unsigned k = 5, 0, -1 do end", "the value -1 cannot be an unsigned");
    expect("for unsigned k = 0, 5, 0 do end", "the step of a for loop cannot be zero");
    expect("for unsigned k = i, 5 do end", "the first value of the loop must be unsigned but it is int");
    expect("for unsigned k = 0, 5, u do end", "the step of a for loop must be a constant");
    expect("unsigned a = math.min(u, i)", "argument 2 of 'math.min' must be unsigned but it is int");
    expect("unsigned a = math.abs(i)", "the value of 'a' must be unsigned but it is int");
    expect("unsigned a = -1", "the value -1 cannot be an unsigned");
    expect("unsigned a = u - -1", "the value -1 cannot be an unsigned");
    expect("bool b = u == -1", "the value -1 cannot be an unsigned");
    expect("int a = -2147483649", "the constant -2147483649 is out of the range of the integers");
    expect("int a = 4294967295", "the value 4294967295 does not fit in an int");
    expect("int a = 2147483647 + 1", "the value 2147483648 does not fit in an int");
    expect("unsigned a = 3000000000 + 3000000000", "the constant 6000000000 is out of the range of the integers");
    expect("unsigned a = 0 - 1", "the value -1 cannot be an unsigned");
    expect("float a = 1", "the value of 'a' must be float but it is int (convert it with float(...))");
    expect("double a = 1", "the value of 'a' must be double but it is int (convert it with double(...))");
    expect("float a = x * 2", "the operator '*' cannot be used with float and int");
    expect("double a = d + 1", "the operator '+' cannot be used with double and int");
    expect("int a = i + 1.5", "the operator '+' cannot be used with int and float");
    expect("int a = 1 + 1.5", "the operator '+' cannot be used with int and float");
    expect("float a = 1.0 / 0.0", "division by zero");
    expect("float a = x + 1e300", "the number is too large for a float");
    expect("float a = d", "the value of 'a' must be float but it is double (convert it with float(...))");
    // the result of a conversion has the type that was asked for, also when it is a number
    expect("double a = float(2.5)", "the value of 'a' must be double but it is float (convert it with double(...))");
    expect("unsigned a = int(5)", "the value of 'a' must be unsigned but it is int (convert it with unsigned(...))");
    expect("double a = x", "the value of 'a' must be double but it is float (convert it with double(...))");
    expect("vec2 v = vec2(1, 2)", "argument 1 of 'vec2' must be float but it is int (convert it with float(...))");
    expect("unsigned a = i", "the value of 'a' must be unsigned but it is int (convert it with unsigned(...))");
    expect("int a = u", "the value of 'a' must be int but it is unsigned (convert it with int(...))");
    expect("float a = math.sin(1)", "'math.sin' cannot be used with int");
    expect("double a = math.min(d, x)", "argument 2 of 'math.min' must be double but it is float");
    // the type of the typed operand decides
    expect("float a = x + d", "the operator '+' cannot be used with float and double");
    expect("bool b = x < d", "the operator '<' cannot be used with float and double");
    TEST_REQUIRE(CompileError("function f(unsigned u) : unsigned return u + 4294967295 end").empty());
    TEST_REQUIRE(CompileError("function f() : unsigned return -(0 - 5) end").empty());
}

void unit_test_compile_doubles()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        function add(double a, double b) : double return a + b end
        function ops(double a, double b) : double return (a * b - a / b) % 7.5 + -a end
        function cmp(double a, double b) : int
            int r = 0
            if a < b then r = r + 1 end
            if a <= b then r = r + 2 end
            if a > b then r = r + 4 end
            if a >= b then r = r + 8 end
            if a == b then r = r + 16 end
            if a ~= b then r = r + 32 end
            return r
        end
        function notcmp(double a, double b) : int
            int r = 0
            if not (a < b) then r = r + 1 end
            if not (a <= b) then r = r + 2 end
            if not (a > b) then r = r + 4 end
            if not (a >= b) then r = r + 8 end
            if not (a == b) then r = r + 16 end
            if not (a ~= b) then r = r + 32 end
            return r
        end
        function valcmp(double a, double b) : bool return a < b end
        function eqd(double a, double b) : bool return a == b end
        function ned(double a, double b) : bool return a ~= b end
        function led(double a, double b) : bool return a <= b end
        function gtd(double a, double b) : bool return a > b end
        function di(int i) : double return double(i) end
        function du(unsigned u) : double return double(u) end
        function df(float f) : double return double(f) end
        function fi(int i) : float return float(i) end
        function fu(unsigned u) : float return float(u) end
        function accumulate(double t, double dt) : double
            for int i = 1, 1000 do t = t + dt end
            return t
        end
        function accumulate_f(float t, float dt) : float
            for int i = 1, 1000 do t = t + dt end
            return t
        end
        function conv(double d, float f, int i, unsigned u) : double
            return d + double(f) + double(i) + double(u)
        end
        function narrow(double d) : float return float(d) end
        function toint(double d) : int return int(d) end
        function mixed(float x) : double return double(x) * 2.0 end
        function math_d(double x) : double
            return math.sqrt(x) + math.floor(x) + math.ceil(x) + math.abs(-x) + math.exp(x * 0.0) + math.log(x / x) +
                   math.atan2(x, 2.0) + math.fmod(x, 2.0) + math.pow(x, 2.0) + math.max(x, 1.0) + math.min(x, 1.0) +
                   math.tan(x / 4.0) + math.asin(x / 8.0) + math.acos(x / 8.0) + math.sin(x) + math.cos(x)
        end
        function math_f(float x) : float
            return math.exp(x) + math.log(x) + math.tan(x) + math.asin(x * 0.1) + math.acos(x * 0.1) + math.ceil(x)
        end
        function sum(double a, double b) : double
            double s = 0.0
            for double x = a, b, 0.5 do s = s + x end
            return s
        end
        function down(double a) : double
            double s = 0.0
            for double x = a, 0.0, -0.25 do s = s + x end
            return s
        end
        double total = 0.5
        double zero
        function addto(double v) total = total + v end
        function get_total() : double return total end
        function get_zero() : double return zero end
        function sum_up() : double
            double t = total
            total = 0.1 + 0.2
            return t + total
        end
        function id_d(double v) : double return v end
        function call_chain(double a) : double return id_d(id_d(a) + id_d(1.5)) end
        function lane(double d) : vec2 return vec2(float(d), float(d * 2.0)) end
        function cond(double d) : int if d > 1000000000.0 and d < 4000000000.0 then return 1 end return 0 end
        function neg(double d) : double return -d end
    )");

    TEST_REQUIRE(s.Call("add", {D(0.1), D(0.2)}).d == 0.1 + 0.2);
    {
        const double a = 3.75, b = 1.25;
        TEST_REQUIRE(s.Call("ops", {D(a), D(b)}).d == std::fmod(a * b - a / b, 7.5) + -a);
    }
    for (double a : {1.0, 2.0})
    {
        for (double b : {1.0, 2.0})
        {
            const int expected = (a < b ? 1 : 0) + (a <= b ? 2 : 0) + (a > b ? 4 : 0) + (a >= b ? 8 : 0) + (a == b ? 16 : 0) + (a != b ? 32 : 0);
            TEST_REQUIRE(s.Call("cmp", {D(a), D(b)}).i == expected);
            const int negated = (!(a < b) ? 1 : 0) + (!(a <= b) ? 2 : 0) + (!(a > b) ? 4 : 0) + (!(a >= b) ? 8 : 0) + (!(a == b) ? 16 : 0) + (!(a != b) ? 32 : 0);
            TEST_REQUIRE(s.Call("notcmp", {D(a), D(b)}).i == negated);
        }
    }
    {
        // NaN: all the comparisons are false except ~=
        const double nan = std::numeric_limits<double>::quiet_NaN();
        TEST_REQUIRE(s.Call("cmp", {D(nan), D(1.0)}).i == 32);
        TEST_REQUIRE(s.Call("cmp", {D(1.0), D(nan)}).i == 32);
        TEST_REQUIRE(s.Call("notcmp", {D(nan), D(1.0)}).i == 1 + 2 + 4 + 8 + 16);
        TEST_REQUIRE(s.Call("valcmp", {D(nan), D(1.0)}).i == 0);
    }
    TEST_REQUIRE(s.Call("valcmp", {D(1.0), D(2.0)}).i == 1);
    TEST_REQUIRE(s.Call("eqd", {D(1.0), D(1.0)}).i == 1);
    // (these have the same bits in the half of the double that a float would read)
    TEST_REQUIRE(s.Call("eqd", {D(1.0), D(2.0)}).i == 0);
    TEST_REQUIRE(s.Call("ned", {D(1.0), D(2.0)}).i == 1);
    TEST_REQUIRE(s.Call("eqd", {D(1.0), D(1.0 + 1e-12)}).i == 0);
    TEST_REQUIRE(s.Call("ned", {D(1.0), D(1.0 + 1e-12)}).i == 1);
    TEST_REQUIRE(s.Call("ned", {D(1.0), D(1.0)}).i == 0);
    TEST_REQUIRE(s.Call("led", {D(1.0 + 1e-12), D(1.0)}).i == 0);
    TEST_REQUIRE(s.Call("led", {D(1.0), D(1.0 + 1e-12)}).i == 1);
    TEST_REQUIRE(s.Call("gtd", {D(1.0 + 1e-12), D(1.0)}).i == 1);
    // the conversions one by one. The int and the unsigned have the same bits.
    TEST_REQUIRE(s.Call("di", {I(-5)}).d == -5.0);
    TEST_REQUIRE(s.Call("du", {U(3000000000u)}).d == 3000000000.0);
    TEST_REQUIRE(s.Call("df", {F(0.1f)}).d == static_cast<double>(0.1f));
    TEST_REQUIRE(s.Call("fi", {I(-5)}).f == -5.0f);
    TEST_REQUIRE(s.Call("fu", {U(3000000000u)}).f == 3000000000.0f);
    // two doubles that a float can't tell apart
    TEST_REQUIRE(s.Call("cmp", {D(1.0), D(1.0 + 1e-12)}).i == 1 + 2 + 32);
    TEST_REQUIRE(s.Call("cmp", {D(1.0 + 1e-12), D(1.0)}).i == 4 + 8 + 32);
    TEST_REQUIRE(s.Call("notcmp", {D(1.0), D(1.0 + 1e-12)}).i == 4 + 8 + 16);
    TEST_REQUIRE(s.Call("valcmp", {D(1.0), D(1.0 + 1e-12)}).i == 1);

    // This is why there is a double. A time that is accumulated for a few hours
    // in a float is wrong by a lot, in a double it's fine.
    {
        double reference = 36000.0;
        float float_reference = 36000.0f;
        for (int i=0; i<1000; ++i)
        {
            reference += 0.016;
            float_reference += 0.016f;
        }
        const auto as_double = s.Call("accumulate", {D(36000.0), D(0.016)}).d;
        const auto as_float  = s.Call("accumulate_f", {F(36000.0f), F(0.016f)}).f;
        TEST_REQUIRE(as_double == reference);
        TEST_REQUIRE(as_float == float_reference);
        TEST_REQUIRE(std::fabs(as_double - 36016.0) < 1e-6);
        TEST_REQUIRE(std::fabs(as_float - 36016.0f) > 0.01f);
    }

    TEST_REQUIRE(s.Call("conv", {D(0.5), F(1.5f), I(-2), U(4000000000u)}).d == 0.5 + 1.5 - 2.0 + 4000000000.0);
    TEST_REQUIRE(s.Call("narrow", {D(0.1)}).f == 0.1f);
    TEST_REQUIRE(s.Call("toint", {D(-3.9)}).i == -3);
    TEST_REQUIRE(s.Call("toint", {D(2147483647.9)}).i == 2147483647);
    TEST_REQUIRE(s.Call("mixed", {F(0.1f)}).d == static_cast<double>(0.1f) * 2.0);
    {
        const double x = 2.25;
        const double expected = std::sqrt(x) + std::floor(x) + std::ceil(x) + std::fabs(-x) + std::exp(x * 0.0) + std::log(x / x) +
                                std::atan2(x, 2.0) + std::fmod(x, 2.0) + std::pow(x, 2.0) + std::fmax(x, 1.0) + std::fmin(x, 1.0) +
                                std::tan(x / 4.0) + std::asin(x / 8.0) + std::acos(x / 8.0) + std::sin(x) + std::cos(x);
        TEST_REQUIRE(Near(static_cast<float>(s.Call("math_d", {D(x)}).d), static_cast<float>(expected), 1e-6f));
        TEST_REQUIRE(s.Call("math_d", {D(x)}).d == expected);
    }
    {
        const float x = 0.75f;
        const float expected = std::exp(x) + std::log(x) + std::tan(x) + std::asin(x * 0.1f) + std::acos(x * 0.1f) + std::ceil(x);
        TEST_REQUIRE(Near(s.Call("math_f", {F(x)}).f, expected, 1e-6f));
    }
    TEST_REQUIRE(s.Call("sum", {D(1.0), D(3.0)}).d == 1.0 + 1.5 + 2.0 + 2.5 + 3.0);
    TEST_REQUIRE(s.Call("down", {D(1.0)}).d == 1.0 + 0.75 + 0.5 + 0.25 + 0.0);

    // script variables
    TEST_REQUIRE(s.Call("get_total").d == 0.5);
    TEST_REQUIRE(s.Call("get_zero").d == 0.0);
    s.Call("addto", {D(0.1)});
    s.Call("addto", {D(0.2)});
    TEST_REQUIRE(s.Call("get_total").d == 0.5 + 0.1 + 0.2);
    TEST_REQUIRE(s.Call("sum_up").d == (0.5 + 0.1 + 0.2) + (0.1 + 0.2));
    TEST_REQUIRE(s.Call("call_chain", {D(0.25)}).d == 0.25 + 1.5);
    {
        const auto v = s.Call("lane", {D(1.5)});
        TEST_REQUIRE(v.v[0] == 1.5f && v.v[1] == 3.0f);
    }
    TEST_REQUIRE(s.Call("cond", {D(3000000000.0)}).i == 1);
    TEST_REQUIRE(s.Call("cond", {D(5000000000.0)}).i == 0);
    TEST_REQUIRE(s.Call("neg", {D(1.5)}).d == -1.5);
}

void unit_test_compile_strings()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        string greeting = 'hello'
        string name
        int calls = 0
        string computed = 'made ' .. tostring(Compute()) .. ' ' .. tostring(2.5)
        function Compute() : int return 20 + 22 end
        function get_computed() : string return computed end
        function lit() : string return 'a\tb\n' end
        function dq() : string return "say \"hi\"" end
        function cat(string a, string b) : string return a .. b end
        function chain(string a) : string return 'x' .. a .. 'y' .. a .. 'z' end
        function cmp(string a, string b) : int
            int r = 0
            if a == b then r = r + 1 end
            if a ~= b then r = r + 2 end
            if a < b then r = r + 4 end
            if a <= b then r = r + 8 end
            if a > b then r = r + 16 end
            if a >= b then r = r + 32 end
            return r
        end
        function tostrs(int i, unsigned u, float f, double d, bool b) : string
            return tostring(i) .. ',' .. tostring(u) .. ',' .. tostring(f) .. ',' .. tostring(d) .. ',' .. tostring(b)
        end
        function len(string s) : unsigned return s:len() end
        function len_lit() : unsigned return 'hello':len() end
        function consts() : string return 'foo' .. 'bar' end
        function consts_chain() : string return 'a' .. 'b' .. 'c' .. 'd' end
        function consts_cmp() : bool
            return 'a' < 'b' and 'b' > 'a' and 'a' <= 'a' and 'a' >= 'a' and 'a' ~= 'b' and 'x' == 'x' and not ('x' == 'y')
        end
        function consts_cmp2() : bool
            return 'b' < 'a' or 'a' > 'b' or 'a' >= 'b' or 'b' <= 'a' or 'a' == 'b' or 'a' ~= 'a'
        end
        function big() : unsigned
            string s = 'x'
            for int i = 1, 19 do s = s .. s end
            return s:len()
        end
        function set_name(string n) name = n .. '!' end
        function get_name() : string return name end
        function global_cat() : string return greeting .. ' ' .. name end
        function churn(int n) : unsigned
            string s = ''
            for int i = 1, n do s = s .. 'x' end
            return s:len()
        end
        function concat_loop(int n) : string
            string s = ''
            for int i = 1, n do s = s .. tostring(i) .. ',' end
            return s
        end
        function echo(string s) : string return s end
        function pass(string s) : string return echo(echo(s) .. echo('!')) end
        function in_cond(string s) : int
            if s == 'yes' then return 1 elseif s == '' then return 2 end
            return 0
        end
        function ts(string s) : string return tostring(s) end
        function empty() : string
            string e
            return e
        end
        function bump() : int
            calls = calls + 1
            return calls
        end
        function ret_conv() : string return 'calls: ' .. tostring(bump()) end
        function reassign() : string
            string a = 'one'
            string b = a
            a = a .. 'two'
            return b .. ',' .. a
        end
        function swap_global(string n) : string
            string old = name
            name = n
            return old .. '->' .. name
        end
        function nested(string a, string b) : string return echo(a .. b) .. echo(b .. a) end
        function not_equal_empty(string s) : bool return s ~= '' end
        function long() : string
            string s = ''
            for int i = 1, 50 do s = s .. 'abcdefghij' end
            return s
        end
    )");

    TEST_REQUIRE(Text(s.Call("lit")) == "a\tb\n");
    TEST_REQUIRE(Text(s.Call("dq")) == "say \"hi\"");
    TEST_REQUIRE(Text(s.Call("cat", {Str("foo"), Str("bar")})) == "foobar");
    TEST_REQUIRE(Text(s.Call("cat", {Str(""), Str("bar")})) == "bar");
    TEST_REQUIRE(Text(s.Call("cat", {Str(""), Str("")})) == "");
    TEST_REQUIRE(Text(s.Call("chain", {Str("q")})) == "xqyqz");
    TEST_REQUIRE(s.Call("cmp", {Str("a"), Str("b")}).i == 2 + 4 + 8);
    TEST_REQUIRE(s.Call("cmp", {Str("b"), Str("a")}).i == 2 + 16 + 32);
    TEST_REQUIRE(s.Call("cmp", {Str("a"), Str("a")}).i == 1 + 8 + 32);
    TEST_REQUIRE(s.Call("cmp", {Str("ab"), Str("abc")}).i == 2 + 4 + 8);
    TEST_REQUIRE(s.Call("cmp", {Str(""), Str("")}).i == 1 + 8 + 32);
    TEST_REQUIRE(Text(s.Call("tostrs", {I(-5), U(7), F(1.5f), D(0.1), B(true)})) == "-5,7,1.5,0.1,true");
    TEST_REQUIRE(Text(s.Call("tostrs", {I(0), U(0xffffffffu), F(5.0f), D(100.0), B(false)})) == "0,4294967295,5.0,100.0,false");
    TEST_REQUIRE(s.Call("len", {Str("hello")}).u == 5u);
    TEST_REQUIRE(s.Call("len", {Str("")}).u == 0u);
    TEST_REQUIRE(s.Call("len_lit").u == 5u);
    TEST_REQUIRE(Text(s.Call("consts")) == "foobar");
    TEST_REQUIRE(Text(s.Call("consts_chain")) == "abcd");
    TEST_REQUIRE(s.Call("consts_cmp").i == 1);
    TEST_REQUIRE(s.Call("consts_cmp2").i == 0);
    // The memory of the strings is freed when a call begins. Each call makes
    // about a megabyte of strings, the VM allows a few.
    for (int i=0; i<20; ++i)
        TEST_REQUIRE(s.Call("big").u == 524288u);
    TEST_REQUIRE(Text(s.Call("empty")) == "");
    TEST_REQUIRE(Text(s.Call("ts", {Str("same")})) == "same");
    TEST_REQUIRE(Text(s.Call("pass", {Str("hey")})) == "hey!");
    TEST_REQUIRE(Text(s.Call("nested", {Str("ab"), Str("cd")})) == "abcdcdab");
    TEST_REQUIRE(s.Call("in_cond", {Str("yes")}).i == 1);
    TEST_REQUIRE(s.Call("in_cond", {Str("")}).i == 2);
    TEST_REQUIRE(s.Call("in_cond", {Str("no")}).i == 0);
    TEST_REQUIRE(s.Call("not_equal_empty", {Str("")}).i == 0);
    TEST_REQUIRE(s.Call("not_equal_empty", {Str("x")}).i == 1);
    TEST_REQUIRE(Text(s.Call("reassign")) == "one,onetwo");
    TEST_REQUIRE(s.Call("churn", {I(1000)}).u == 1000u);
    TEST_REQUIRE(Text(s.Call("concat_loop", {I(5)})) == "1,2,3,4,5,");
    TEST_REQUIRE(Text(s.Call("long")).size() == 500);

    // the script variables. The strings that they hold are copies that stay
    // while the memory for the strings of a call is reused.
    // a variable that is initialized with a string made by the program holds a copy.
    // (the memory of the strings of the initializer is reused by the calls)
    for (int i=0; i<5; ++i)
    {
        s.Call("churn", {I(500)});
        TEST_REQUIRE(Text(s.Call("get_computed")) == "made 42 2.5");
    }
    TEST_REQUIRE(Text(s.Call("get_name")) == "");
    TEST_REQUIRE(Text(s.Call("global_cat")) == "hello ");
    s.Call("set_name", {Str("bob")});
    TEST_REQUIRE(Text(s.Call("get_name")) == "bob!");
    for (int i=0; i<20; ++i)
    {
        s.Call("churn", {I(500)});
        TEST_REQUIRE(Text(s.Call("get_name")) == "bob!");
    }
    TEST_REQUIRE(Text(s.Call("global_cat")) == "hello bob!");
    TEST_REQUIRE(Text(s.Call("swap_global", {Str("alice")})) == "bob!->alice");
    TEST_REQUIRE(Text(s.Call("get_name")) == "alice");
    TEST_REQUIRE(Text(s.Call("ret_conv")) == "calls: 1");
    TEST_REQUIRE(Text(s.Call("ret_conv")) == "calls: 2");

    // the constants are in the program: nothing is made when the program runs
    TEST_REQUIRE(s.CodeSize("consts") == 3);
    TEST_REQUIRE(s.CodeSize("consts_chain") == 3);

    // problems
    const auto expect = [](const std::string& body, const std::string& message) {
        const auto error = CompileError("function f(string s, int i, float x, bool b) : int\n" + body + "\n return 0 end");
        if (error.find(message) == std::string::npos)
            std::fprintf(stderr, "'%s': expected '%s' got '%s'\n", body.c_str(), message.c_str(), error.c_str());
        TEST_REQUIRE(error.find(message) != std::string::npos);
    };
    expect("string a = s .. 1", "the operator '..' cannot be used with string and int, convert the other one with tostring(...)");
    expect("string a = i .. s", "the operator '..' cannot be used with int and string, convert the other one with tostring(...)");
    expect("string a = 1 .. 2", "the operator '..' cannot be used with int and int");
    expect("string a = s + s", "the operator '+' cannot be used with string and string");
    expect("string a = s * 2", "the operator '*' cannot be used with string and int");
    expect("if s then end", "the condition must be a bool but it is string");
    expect("string a = -s", "cannot negate string");
    expect("string a = not s", "'not' needs a bool but the value is string");
    expect("string a = 5", "the value of 'a' must be string but it is int (convert it with tostring(...))");
    expect("string a = x", "the value of 'a' must be string but it is float (convert it with tostring(...))");
    expect("int a = s", "the value of 'a' must be int but it is string");
    expect("bool a = s == 1", "the operator '==' cannot be used with string and int");
    expect("bool a = s < i", "the operator '<' cannot be used with string and int");
    expect("string a = tostring(s, s)", "'tostring' takes 1 argument but 2 are given");
    expect("string a = tostring()", "'tostring' takes 1 argument but 0 are given");
    expect("string a = string(5)", "'string(...)' doesn't exist, use tostring(...) for the text of a number");
    expect("unsigned n = s:nothing()", "the type 'string' has no method 'nothing'");
    expect("unsigned n = s:len(1)", "'len' takes 0 arguments but 1 is given");
    expect("float a = s.x", "the type 'string' has no field 'x'");
    expect("int n = s:len()", "the value of 'n' must be int but it is unsigned (convert it with int(...))");
    TEST_REQUIRE(CompileError("function f(string s) : string return s end").empty());
    // a string can't be a loop counter or a number
    TEST_REQUIRE(Contains(CompileError("function f() for string s = 'a', 'b' do end end"), "a for loop counts with an int, an unsigned, a float or a double"));
}

// --- the machinery for binding the host's own classes ---
//
// These classes have nothing to do with the engine. They show that the script
// library can be given any class: objects that the engine owns that the scripts
// refer to (FooRef) and values that the scripts make (Bar, Pair, Plain).
struct Foo {
    int value = 0;
    bool dead = false;
    std::string name;
    Foo* next = nullptr;
    int GetValue() const { return value; }
    void SetValue(int v) { value = v; }
    borrowed_ptr<Foo> GetNext() const { return next; }
    const std::string& GetName() const { return name; }
};
bool FooIsDead(const Foo* foo)
{ return foo->dead; }
Foo g_foos[3];
borrowed_ptr<Foo> FindFoo(unsigned index)
{ return index < 3 ? &g_foos[index] : nullptr; }
struct Qux {
    int v = 0;
};
bool QuxIsDead(const Qux*)
{ return false; }
int ReadFoo(nullable_ptr<Foo> foo)
{ return foo ? foo->value : -1; }

struct Bar {
    static int live;
    float x = 0.0f;
    std::string text;
    int number = 7;
    Bar() { ++live; }
    Bar(const Bar& other) : x(other.x), text(other.text), number(other.number) { ++live; }
    ~Bar() { --live; }
    float GetX() const { return x; }
    void SetX(float v) { x = v; }
    const std::string& GetText() const { return text; }
    void SetText(const std::string& v) { text = v; }
    int GetNumber() const { return number; }
    float Sum() const { return x + static_cast<float>(number); }
};
int Bar::live = 0;
float UseBar(const Bar& bar)
{ return bar.x * 2.0f; }

struct Pair {
    float a;
    float b;
    std::string label;
    Pair(float x, float y, std::string l) : a(x), b(y), label(std::move(l)) {}
    float GetA() const { return a; }
    float GetB() const { return b; }
    const std::string& GetLabel() const { return label; }
};

// A list that the host makes and gives to the script by value. The script goes
// through it with: for Foo f in list do ... end
struct FooList {
    static int live;
    std::vector<Foo*> items;
    explicit FooList(std::vector<Foo*> v) : items(std::move(v)) { ++live; }
    FooList(FooList&& other) noexcept : items(std::move(other.items)) { ++live; }
    FooList(const FooList&) = delete;
    ~FooList() { --live; }
    size_t Count() const { return items.size(); }
    borrowed_ptr<Foo> Get(size_t index) const { return items.at(index); }
};
int FooList::live = 0;
FooList MakeFooList(unsigned n)
{
    std::vector<Foo*> items;
    for (unsigned i=0; i<n && i<3; ++i)
        items.push_back(&g_foos[i]);
    return FooList(std::move(items));
}
// A list that the engine owns, of numbers
struct Bag {
    std::vector<int> numbers {3, 4, 5};
    unsigned Count() const { return static_cast<unsigned>(numbers.size()); }
    int Get(unsigned index) const { return numbers.at(index); }
};
Bag g_bag;
unsigned BagCount(const Bag* bag)
{ return bag->Count(); }
int BagGet(const Bag* bag, unsigned index)
{ return bag->Get(index); }
perma_ptr<Bag> TheBag(bool there)
{ return there ? &g_bag : nullptr; }
// has the methods but not like the loops need them
struct Odd {
    int Count() const { return 1; }
    int Get(unsigned) const { return 1; }
};
struct BadGet {
    unsigned Count() const { return 1; }
    int Get(int) const { return 1; }
};
struct Half {
    unsigned Count() const { return 1; }
};

// natives that find a mistake in what the script gave them
int PickNarrow(int8_t value)
{ return value; }
int PickUnsignedNarrow(uint8_t value)
{ return value; }
int ReadFooRef(const Foo& foo)
{ return foo.value; }
int Boom(int n)
{
    RaiseError("boom " + std::to_string(n));
}
std::string Shout(const std::string& text)
{ return text + "!"; }

// has no destructor to run
struct Plain {
    float v;
    explicit Plain(float x) : v(x) {}
    float Get() const { return v; }
};
static_assert(std::is_trivially_destructible_v<Plain>);

// An object that has properties that the compiler doesn't know: the host reads and writes them by their name
struct Store {
    std::map<std::string, std::vector<float>> floats;
    std::map<std::string, int> ints;
    std::map<std::string, std::string> texts;
    Foo* target = nullptr;
};
bool StoreIsDead(const Store*)
{ return false; }

template<typename T>
T& StoreItem(std::map<std::string, T>& map, std::string_view name)
{
    const auto it = map.find(std::string(name));
    if (it == map.end())
        RaiseError("there is no property '" + std::string(name) + "'");
    return it->second;
}
float ReadStoreFloat(const Store* store, std::string_view name, uint32_t index)
{
    auto& values = StoreItem(const_cast<Store*>(store)->floats, name);
    if (index >= values.size())
        RaiseError("the property '" + std::string(name) + "' has no element " + std::to_string(index));
    return values[index];
}
void WriteStoreFloat(Store* store, std::string_view name, uint32_t index, const float& value)
{
    auto& values = StoreItem(store->floats, name);
    if (index >= values.size())
        RaiseError("the property '" + std::string(name) + "' has no element " + std::to_string(index));
    values[index] = value;
}
int ReadStoreInt(const Store* store, std::string_view name, uint32_t)
{ return StoreItem(const_cast<Store*>(store)->ints, name); }
void WriteStoreInt(Store* store, std::string_view name, uint32_t, const int& value)
{ StoreItem(store->ints, name) = value; }
std::string ReadStoreText(const Store* store, std::string_view name, uint32_t)
{ return StoreItem(const_cast<Store*>(store)->texts, name); }
void WriteStoreText(Store* store, std::string_view name, uint32_t, std::string_view value)
{ StoreItem(store->texts, name) = std::string(value); }
borrowed_ptr<Foo> ReadStoreFoo(const Store* store, std::string_view name, uint32_t)
{
    if (name != "target")
        RaiseError("there is no property '" + std::string(name) + "'");
    return store->target;
}
void WriteStoreFoo(Store* store, std::string_view name, uint32_t, nullable_ptr<Foo> value)
{
    if (name != "target")
        RaiseError("there is no property '" + std::string(name) + "'");
    store->target = value.get();
}

void BindStore(Registry& registry, bool all)
{
    registry.BindClass<Store, &StoreIsDead>("Store", Usage::Ref);
    registry.BindPropertyRead<&ReadStoreFloat>();
    registry.BindPropertyWrite<&WriteStoreFloat>();
    registry.BindPropertyWrite<&WriteStoreInt>();
    registry.BindPropertyWrite<&WriteStoreText>();
    registry.BindPropertyRead<&ReadStoreText>();
    registry.BindPropertyRead<&ReadStoreFoo>();
    registry.BindPropertyWrite<&WriteStoreFoo>();
    if (all)
        registry.BindPropertyRead<&ReadStoreInt>();
}

void BindObjects(Registry& registry)
{
    registry.BindClass<Foo, &FooIsDead>("Foo", Usage::Ref);
    registry.BindMethod<&Foo::GetValue>("Foo.GetValue");
    registry.BindMethod<&Foo::SetValue>("Foo.SetValue");
    registry.BindMethod<&Foo::GetNext>("Foo.GetNext");
    registry.BindMethod<&Foo::GetName>("Foo.GetName");
    registry.BindMethod<&FindFoo>("FindFoo");
    registry.BindMethod<&ReadFoo>("ReadFoo");
    registry.BindField<&Foo::GetValue>("Foo.readonly");
    registry.BindField<&Foo::GetValue, &Foo::SetValue>("Foo.value");
    // the objects that the host gives to every script by a name
    registry.BindGlobal<Foo>("Primary");
    registry.BindGlobal<Foo>("Secondary");
    // a second class that the engine owns, with its own reference type
    registry.BindClass<Qux, &QuxIsDead>("Qux", Usage::Ref);

    registry.BindClass<Bar>("Bar", Usage::Value);
    registry.BindConstructor<Bar>();
    registry.BindField<&Bar::GetX, &Bar::SetX>("Bar.x");
    registry.BindField<&Bar::GetText, &Bar::SetText>("Bar.text");
    registry.BindField<&Bar::GetNumber>("Bar.number");
    registry.BindMethod<&Bar::Sum>("Bar.Sum");
    registry.BindMethod<&UseBar>("UseBar");

    registry.BindClass<Pair>("Pair", Usage::Value);
    registry.BindConstructor<Pair, float, float, std::string>();
    registry.BindField<&Pair::GetA>("Pair.a");
    registry.BindField<&Pair::GetB>("Pair.b");
    registry.BindField<&Pair::GetLabel>("Pair.label");

    registry.BindClass<FooList>("FooList", Usage::Value);
    registry.BindMethod<&FooList::Count>("FooList.Count");
    registry.BindMethod<&FooList::Get>("FooList.Get");
    registry.BindMethod<&MakeFooList>("MakeFooList");
    registry.BindClass<Bag>("Bag", Usage::Ref);
    // (bound as functions of the object, not as member functions)
    registry.BindMethod<&BagCount>("Bag.Count");
    registry.BindMethod<&BagGet>("Bag.Get");
    registry.BindMethod<&TheBag>("TheBag");
    registry.BindClass<Odd>("Odd", Usage::Ref);
    registry.BindMethod<&Odd::Count>("Odd.Count");
    registry.BindMethod<&Odd::Get>("Odd.Get");
    registry.BindClass<BadGet>("BadGet", Usage::Ref);
    registry.BindMethod<&BadGet::Count>("BadGet.Count");
    registry.BindMethod<&BadGet::Get>("BadGet.Get");
    registry.BindClass<Half>("Half", Usage::Ref);
    registry.BindMethod<&Half::Count>("Half.Count");

    registry.BindMethod<&PickNarrow>("PickNarrow");
    registry.BindMethod<&PickUnsignedNarrow>("PickUnsignedNarrow");
    registry.BindMethod<&ReadFooRef>("ReadFooRef");
    registry.BindMethod<&Boom>("Boom");
    registry.BindMethod<&Shout>("Shout");

    registry.BindClass<Plain>("Plain", Usage::Value);
    registry.BindConstructor<Plain, float>();
    registry.BindMethod<&Plain::Get>("Plain.Get");

    BindStore(registry, true);
}

struct ObjScript {
    Registry registry;
    Program program;
    VM vm;

    explicit ObjScript(const std::string& source, const std::string& name = "")
      : vm(64 * 1024, 256)
    {
        BindMathLibrary(registry);
        BindObjects(registry);
        CompileOptions options;
        options.registry = &registry;
        options.name = name;
        Error error;
        if (!Compile(source, options, &program, &error))
        {
            std::fprintf(stderr, "unexpected compile error: %s\nsource:\n%s\n", error.Format().c_str(), source.c_str());
            TEST_REQUIRE(!"compile failed");
        }
        std::string verify_error;
        TEST_REQUIRE(vm.Load(&program, &verify_error));
        vm.Initialize();
    }
    Slot Call(const std::string& name, std::initializer_list<Slot> args = {})
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    }
};

std::string ObjectError(const std::string& source)
{
    Registry registry;
    BindMathLibrary(registry);
    BindObjects(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

// Call the function. Returns true when the script failed: a script error is not
// a mistake of the engine, the call is stopped and the engine goes on. Gives the error
// with the call stack of the script.
bool Fails(VM* vm, uint32_t function, std::initializer_list<Slot> args, std::string* error)
{
    Slot result {};
    return !vm->Call(function, args.begin(), args.size(), &result, error);
}

void unit_test_compile_string_variables_use_the_allocator()
{
    TEST_CASE(test::Type::Feature)

    // The strings that the script variables keep are copied to memory of the allocator (with the tag
    // Persistent), and the old copy of a variable waits until the next call.
    TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 0);
    {
        Script s(R"(
            string name
            function store(int n)
                for int i = 0, n do
                    name = 'hello'
                end
            end
            function length() : unsigned return name:len() end
        )");
        TEST_REQUIRE(s.Call("length").u == 0u);
        // an empty string takes no memory
        TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 0);

        s.Call("store", {I(1)});
        TEST_REQUIRE(s.Call("length").u == 5u);
        TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 5);

        // every store of the loop leaves the old copy until the call ends (the loop has 11
        // iterations, both ends are included). The next call frees them.
        s.Call("store", {I(10)});
        TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 5 + 5 * 11);
        s.Call("length");
        TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 5);
    }
    TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 0);
    TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).count == 0);

    // A loop that stores a string without using the arena is stopped by the limit of the
    // allocator and not by the memory of the machine.
    {
        Script s(R"(
            string name
            function store(int n)
                for int i = 0, n do
                    name = 'hello'
                end
            end
        )");
        Allocator::ResetHighWater(Allocator::Tag::Persistent);
        Allocator::SetLimit(Allocator::Tag::Persistent, 1000);
        const auto store = s.Find("store");
        const Slot arg = I(10000000);
        Slot result {};
        std::string error;
        const bool ok = s.vm.Call(store, &arg, 1, &result, &error);
        Allocator::SetLimit(Allocator::Tag::Persistent, 0);
        TEST_REQUIRE(!ok);
        TEST_REQUIRE(Contains(error, "the script used too much memory for the strings of its variables"));
        TEST_REQUIRE(Contains(error, "at store"));
        TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use <= 1000);
        TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).high_water <= 1000 + 5);
    }
    TEST_REQUIRE(Allocator::GetStats(Allocator::Tag::Persistent).in_use == 0);
}

void unit_test_compile_arrays()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        struct Particle
            vec2 position
            float life = 2.0
            bool alive = true
            int count
        end
        array<int, 4> numbers
        array<Particle, 3> particles
        array<float, 3> weights = { 0.5, 1.5, 2.5 }

        function zero() : int
            array<int, 4> a
            return a[0] + a[1] + a[2] + a[3]
        end
        function literal() : int
            array<int, 4> a = { 1, 2, 3, 4 }
            return a[0] * 1000 + a[1] * 100 + a[2] * 10 + a[3]
        end
        function typed_literal() : float
            array<float, 3> a = array<float, 3>{ 1.0, 2.0, 3.0 }
            return a[2]
        end
        function short_literal() : int
            array<int, 4> a = { 7, 8 }
            return a[0] + a[1] + a[2] + a[3]
        end
        function read_write(unsigned i, int v) : int
            array<int, 4> a
            a[i] = v
            a[i] += 1
            return a[i]
        end
        function count() : unsigned
            array<vec2, 6> a
            return a:Count()
        end
        function sum() : int
            array<int, 4> a = { 1, 2, 3, 4 }
            int total = 0
            for int x in a do
                total += x
            end
            return total
        end
        function loop_var_is_a_copy() : int
            array<int, 3> a = { 1, 2, 3 }
            for int x in a do
                int y = x
                y = 100
                a[0] = a[0] + 0 * y
            end
            return a[0] + a[1] + a[2]
        end
        function fill_by_loop() : int
            array<int, 5> a
            for unsigned i = 0, 4 do
                a[i] = int(i) * int(i)
            end
            return a[4] * 10 + a[3]
        end
        function copy_is_a_copy() : int
            array<int, 3> a = { 1, 2, 3 }
            array<int, 3> b = a
            b[0] = 100
            return a[0] * 1000 + b[0]
        end
        function assign_copies() : int
            array<int, 3> a = { 1, 2, 3 }
            array<int, 3> b
            b = a
            a[1] = 50
            return b[1]
        end
        function change(array<int, 3> a)
            a[0] = 99
        end
        function by_reference() : int
            array<int, 3> a = { 1, 2, 3 }
            change(a)
            return a[0]
        end
        function assign_to_parameter(array<int, 3> a)
            a = { 4, 5, 6 }
        end
        function parameter_is_written_through() : int
            array<int, 3> a = { 1, 2, 3 }
            assign_to_parameter(a)
            return a[0] + a[1] + a[2]
        end
        function make() : array<int, 2>
            array<int, 2> a = { 5, 6 }
            return a
        end
        function returned() : int
            array<int, 2> a = make()
            return a[0] * 10 + a[1]
        end
        function vectors() : float
            array<vec3, 2> a
            a[1] = vec3(1.0, 2.0, 3.0)
            a[1].y = 20.0
            a[0] = a[1]
            return a[0].x + a[0].y + a[0].z + a[1].y
        end
        function matrices() : float
            array<mat3, 2> a
            mat3 m = mat3(2.0)
            a[1] = m
            mat3 r = a[1]
            vec3 v = r * vec3(1.0, 1.0, 1.0)
            return v.x + v.y
        end
        function doubles_and_bools() : double
            array<double, 2> d
            array<bool, 2> b
            d[1] = 2.5
            b[1] = true
            if b[1] and not b[0] then
                return d[1]
            end
            return 0.0
        end

        function struct_defaults() : float
            array<Particle, 3> a
            return a[2].life
        end
        function struct_zero() : int
            array<Particle, 3> a
            return a[1].count
        end
        function struct_alive() : bool
            array<Particle, 3> a
            return a[0].alive
        end
        function struct_fields() : float
            array<Particle, 3> a
            a[1].position = vec2(1.0, 2.0)
            a[1].position.x = 10.0
            a[1].life += 1.0
            a[1].count = 4
            Particle p = a[1]
            return p.position.x * 100.0 + p.position.y * 10.0 + p.life + float(p.count)
        end
        function struct_by_variable_index(unsigned i) : float
            array<Particle, 3> a
            a[2].position = vec2(1.0, 2.0)
            a[2].count = 5
            Particle p = a[i]
            return p.position.x * 100.0 + p.position.y * 10.0 + p.life + float(p.count)
        end
        function struct_element_assign() : float
            array<Particle, 2> a
            Particle p = { life = 9.0, count = 3 }
            a[1] = p
            p.life = 1.0
            return a[1].life
        end
        function struct_literal() : float
            array<Particle, 2> a = { { life = 5.0 }, { count = 7 } }
            return a[0].life * 100.0 + a[1].life * 10.0 + float(a[1].count)
        end
        function struct_loop() : float
            array<Particle, 3> a
            float total = 0.0
            for Particle p in a do
                total += p.life
            end
            return total
        end

        function globals_set(unsigned i, int v)
            numbers[i] = v
        end
        function globals_get(unsigned i) : int
            return numbers[i]
        end
        function globals_copy_in() : int
            array<int, 4> a = { 1, 2, 3, 4 }
            numbers = a
            a[0] = 100
            return numbers[0]
        end
        function globals_literal() : int
            numbers = { 9, 8, 7, 6 }
            return numbers[3]
        end
        function globals_pass() : int
            change_four(numbers)
            return numbers[3]
        end
        function change_four(array<int, 4> a)
            a[3] = 44
        end
        function global_particles() : float
            particles[2].life += 1.0
            return particles[2].life + particles[0].life
        end
        function global_defaults() : float
            return weights[0] + weights[1] + weights[2]
        end
        function global_loop() : int
            int total = 0
            for int x in numbers do
                total += x
            end
            return total
        end
    )");

    const auto u = [](uint32_t v) { return MakeSlot(v); };
    TEST_REQUIRE(s.Call("zero").i == 0);
    TEST_REQUIRE(s.Call("literal").i == 1234);
    TEST_REQUIRE(s.Call("typed_literal").f == 3.0f);
    TEST_REQUIRE(s.Call("short_literal").i == 15);
    TEST_REQUIRE(s.Call("read_write", {u(2), MakeSlot(10)}).i == 11);
    TEST_REQUIRE(s.Call("count").u == 6u);
    TEST_REQUIRE(s.Call("sum").i == 10);
    TEST_REQUIRE(s.Call("loop_var_is_a_copy").i == 6);
    TEST_REQUIRE(s.Call("fill_by_loop").i == 16 * 10 + 9);
    TEST_REQUIRE(s.Call("copy_is_a_copy").i == 1100);
    TEST_REQUIRE(s.Call("assign_copies").i == 2);
    TEST_REQUIRE(s.Call("by_reference").i == 99);
    TEST_REQUIRE(s.Call("parameter_is_written_through").i == 15);
    TEST_REQUIRE(s.Call("returned").i == 56);
    TEST_REQUIRE(Near(s.Call("vectors").f, 1.0f + 20.0f + 3.0f + 20.0f));
    TEST_REQUIRE(Near(s.Call("matrices").f, 4.0f));
    TEST_REQUIRE(s.Call("doubles_and_bools").d == 2.5);

    TEST_REQUIRE(s.Call("struct_defaults").f == 2.0f);
    TEST_REQUIRE(s.Call("struct_zero").i == 0);
    TEST_REQUIRE(s.Call("struct_alive").i == 1);
    TEST_REQUIRE(Near(s.Call("struct_fields").f, 1000.0f + 20.0f + 3.0f + 4.0f));
    TEST_REQUIRE(s.Call("struct_element_assign").f == 9.0f);
    TEST_REQUIRE(Near(s.Call("struct_by_variable_index", {u(2)}).f, 100.0f + 20.0f + 2.0f + 5.0f));
    TEST_REQUIRE(Near(s.Call("struct_by_variable_index", {u(0)}).f, 2.0f));
    TEST_REQUIRE(Near(s.Call("struct_literal").f, 500.0f + 20.0f + 7.0f));
    TEST_REQUIRE(s.Call("struct_loop").f == 6.0f);

    // the arrays that are script variables keep their values from a call to the next
    TEST_REQUIRE(s.Call("globals_get", {u(1)}).i == 0);
    s.Call("globals_set", {u(1), MakeSlot(5)});
    TEST_REQUIRE(s.Call("globals_get", {u(1)}).i == 5);
    TEST_REQUIRE(s.Call("globals_copy_in").i == 1);
    TEST_REQUIRE(s.Call("globals_literal").i == 6);
    TEST_REQUIRE(s.Call("globals_pass").i == 44);
    TEST_REQUIRE(s.Call("global_loop").i == 9 + 8 + 7 + 44);
    TEST_REQUIRE(s.Call("global_particles").f == 5.0f);
    TEST_REQUIRE(s.Call("global_particles").f == 6.0f);
    TEST_REQUIRE(s.Call("global_defaults").f == 4.5f);

    // an index that is out of range is an error of the script
    {
        const auto fn = s.Find("globals_get");
        const Slot arg = u(4);
        Slot result {};
        std::string error;
        TEST_REQUIRE(!s.vm.Call(fn, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the index 4 is out of range, the array has 4 elements"));
        // and the VM is fine afterwards
        TEST_REQUIRE(s.Call("globals_get", {u(3)}).i == 44);
    }
}

void unit_test_compile_arrays_use_the_arena()
{
    TEST_CASE(test::Type::Feature)

    // an array that a function makes lives in the memory of the call, it is given back when the call ends. The
    // memory is limited, a script that makes too many arrays gets an error, the engine is fine.
    Script s(R"(
        function many(int n) : float
            float total = 0.0
            for int i = 1, n do
                array<float, 1000> a
                a[999] = 1.0
                total += a[999]
            end
            return total
        end
    )");
    TEST_REQUIRE(s.Call("many", {MakeSlot(10)}).f == 10.0f);
    const auto fn = s.Find("many");
    const Slot arg = MakeSlot(100000);
    Slot result {};
    std::string error;
    TEST_REQUIRE(!s.vm.Call(fn, &arg, 1, &result, &error));
    TEST_REQUIRE(Contains(error, "the script used too much memory for the arrays"));
    // the next call has all the memory again
    TEST_REQUIRE(s.Call("many", {MakeSlot(100)}).f == 100.0f);
}

void unit_test_compile_vector_containers()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        struct Particle
            vec2 position
            float life = 2.0
            bool alive = true
            int count
        end
        vector<int> numbers
        vector<Particle> particles
        vector<float> weights = { 0.5, 1.5, 2.5 }

        function empty() : unsigned
            vector<int> v
            return v:Count()
        end
        function add_and_read() : int
            vector<int> v
            v:Add(10)
            v:Add(20)
            v:Add(30)
            return v[0] * 10000 + v[1] * 100 + v[2] + int(v:Count()) * 1000000
        end
        function literal() : int
            vector<int> v = { 1, 2, 3, 4 }
            return v[0] * 1000 + v[1] * 100 + v[2] * 10 + v[3]
        end
        function typed_literal() : float
            vector<float> v = vector<float>{ 1.0, 2.0, 3.0 }
            return v[2] + float(v:Count())
        end
        function empty_literal() : unsigned
            vector<int> v = {}
            return v:Count()
        end
        function write(unsigned i, int x) : int
            vector<int> v = { 0, 0, 0 }
            v[i] = x
            v[i] += 1
            return v[i]
        end
        function insert_and_remove() : int
            vector<int> v = { 1, 2, 3 }
            v:Insert(1, 15)
            v:Insert(4, 99)
            v:Remove(0)
            -- 15 2 3 99
            return v[0] * 1000000 + v[1] * 10000 + v[2] * 100 + v[3] - 99 * 0 + int(v:Count())
        end
        function pop() : int
            vector<int> v = { 1, 2, 3 }
            int last = v:Pop()
            return last * 100 + int(v:Count()) * 10 + v[1]
        end
        function clear() : unsigned
            vector<int> v = { 1, 2, 3 }
            v:Clear()
            v:Add(5)
            return v:Count()
        end
        function sum() : int
            vector<int> v = { 1, 2, 3, 4 }
            int total = 0
            for int x in v do
                total += x
            end
            return total
        end
        function sum_empty() : int
            vector<int> v
            int total = 7
            for int x in v do
                total += x
            end
            return total
        end
        function grow(int n) : int
            vector<int> v
            for int i = 1, n do
                v:Add(i)
            end
            return v[unsigned(n - 1)] * 10 + int(v:Count())
        end
        function grow_sum(int n) : int
            vector<int> v
            for int i = 1, n do
                v:Add(i)
            end
            int total = 0
            for int x in v do
                total += x
            end
            return total
        end
        function copy_is_a_copy() : int
            vector<int> a = { 1, 2, 3 }
            vector<int> b = a
            b[0] = 100
            b:Add(4)
            return a[0] * 1000 + int(a:Count()) * 100 + b[0] + int(b:Count()) * 10000
        end
        function assign_copies() : int
            vector<int> a = { 1, 2, 3 }
            vector<int> b = { 9 }
            b = a
            a[1] = 50
            return b[1] * 10 + int(b:Count())
        end
        function change(vector<int> v)
            v[0] = 99
            v:Add(7)
        end
        function by_reference() : int
            vector<int> v = { 1, 2, 3 }
            change(v)
            return v[0] * 100 + int(v:Count())
        end
        function assign_to_parameter(vector<int> v)
            v = { 4, 5 }
        end
        function parameter_is_written_through() : int
            vector<int> v = { 1, 2, 3 }
            assign_to_parameter(v)
            return int(v:Count()) * 10 + v[1]
        end
        function make() : vector<int>
            vector<int> v = { 5, 6 }
            return v
        end
        function returned() : int
            vector<int> v = make()
            v:Add(7)
            return v[0] * 100 + v[1] * 10 + v[2]
        end
        function vectors() : float
            vector<vec3> v
            v:Add(vec3(1.0, 2.0, 3.0))
            v:Add()
            v[1] = v[0]
            v[1].y = 20.0
            return v[0].y + v[1].y + v[1].z
        end
        function matrices() : float
            vector<mat3> v
            v:Add(mat3(2.0))
            mat3 m = v[0]
            vec3 r = m * vec3(1.0, 1.0, 1.0)
            return r.x + r.y
        end
        function struct_defaults() : float
            vector<Particle> v
            v:Add()
            v:Add()
            return v[1].life + float(v[0].count)
        end
        function struct_fields() : float
            vector<Particle> v
            v:Add()
            v:Add({ life = 9.0, count = 3 })
            v[0].position = vec2(1.0, 2.0)
            v[0].position.x = 10.0
            v[0].life += 1.0
            unsigned i = 1
            Particle p = v[i]
            return v[0].position.x * 100.0 + v[0].position.y * 10.0 + v[0].life + p.life * 1000.0 + float(p.count)
        end
        function struct_literal() : float
            vector<Particle> v = { { life = 5.0 }, { count = 7 } }
            return v[0].life * 100.0 + v[1].life * 10.0 + float(v[1].count)
        end
        function struct_loop() : float
            vector<Particle> v
            v:Add()
            v:Add({ life = 4.0 })
            float total = 0.0
            for Particle p in v do
                total += p.life
            end
            return total
        end
        function modify_value_in_loop() : int
            vector<int> v = { 1, 2, 3 }
            for int x in v do
                v[0] = 100
            end
            return v[0]
        end
        function add_in_loop()
            vector<int> v = { 1, 2, 3 }
            for int x in v do
                v:Add(x)
            end
        end
        function remove_in_last_round()
            vector<int> v = { 1, 2, 3 }
            for int x in v do
                if x == 3 then
                    v:Clear()
                end
            end
        end
        function add_in_loop_by_call()
            vector<int> v = { 1, 2, 3 }
            for int x in v do
                grow_it(v)
            end
        end
        function grow_it(vector<int> v)
            v:Add(1)
        end
        function value_that_changes_the_vector(vector<int> v) : int
            v:Add(1)
            return 5
        end
        function store_after_the_value() : int
            -- the call moves the buffer of the vector while the element is written
            vector<int> v = { 1 }
            v[0] = value_that_changes_the_vector(v)
            int i = 0
            for int k = 1, 20 do
                v[0] = value_that_changes_the_vector(v)
            end
            return v[0] * 100 + int(v:Count())
        end
        function pop_empty()
            vector<int> v
            int x = v:Pop()
        end
        function remove_out_of_range()
            vector<int> v = { 1 }
            v:Remove(1)
        end
        function insert_out_of_range()
            vector<int> v = { 1 }
            v:Insert(2, 5)
        end

        function globals_add(int x)
            numbers:Add(x)
        end
        function globals_count() : unsigned
            return numbers:Count()
        end
        function globals_get(unsigned i) : int
            return numbers[i]
        end
        function globals_copy_in() : int
            vector<int> a = { 1, 2, 3, 4 }
            numbers = a
            a[0] = 100
            return numbers[0] * 10 + int(numbers:Count())
        end
        function globals_literal() : int
            numbers = { 9, 8, 7 }
            return numbers[2]
        end
        function globals_pass() : int
            grow_it(numbers)
            return int(numbers:Count())
        end
        function globals_clear()
            numbers:Clear()
        end
        function global_particles() : float
            particles:Add()
            return particles[particles:Count() - 1].life
        end
        function global_defaults() : float
            return weights[0] + weights[1] + weights[2]
        end
        function global_loop() : int
            int total = 0
            for int x in numbers do
                total += x
            end
            return total
        end
        function global_grow(int n)
            for int i = 1, n do
                numbers:Add(i)
            end
        end
    )");

    const auto u = [](uint32_t v) { return MakeSlot(v); };
    TEST_REQUIRE(s.Call("empty").u == 0u);
    TEST_REQUIRE(s.Call("add_and_read").i == 3000000 + 10 * 10000 + 20 * 100 + 30);
    TEST_REQUIRE(s.Call("literal").i == 1234);
    TEST_REQUIRE(s.Call("typed_literal").f == 6.0f);
    TEST_REQUIRE(s.Call("empty_literal").u == 0u);
    TEST_REQUIRE(s.Call("write", {u(2), MakeSlot(10)}).i == 11);
    TEST_REQUIRE(s.Call("insert_and_remove").i == 15 * 1000000 + 2 * 10000 + 3 * 100 + 99 + 4);
    TEST_REQUIRE(s.Call("pop").i == 300 + 20 + 2);
    TEST_REQUIRE(s.Call("clear").u == 1u);
    TEST_REQUIRE(s.Call("sum").i == 10);
    TEST_REQUIRE(s.Call("sum_empty").i == 7);
    TEST_REQUIRE(s.Call("grow", {MakeSlot(1000)}).i == 1000 * 10 + 1000);
    TEST_REQUIRE(s.Call("grow_sum", {MakeSlot(5000)}).i == 5000 * 5001 / 2);
    TEST_REQUIRE(s.Call("copy_is_a_copy").i == 1000 + 300 + 100 + 40000);
    TEST_REQUIRE(s.Call("assign_copies").i == 23);
    TEST_REQUIRE(s.Call("by_reference").i == 9904);
    TEST_REQUIRE(s.Call("parameter_is_written_through").i == 25);
    TEST_REQUIRE(s.Call("returned").i == 567);
    TEST_REQUIRE(Near(s.Call("vectors").f, 2.0f + 20.0f + 3.0f));
    TEST_REQUIRE(Near(s.Call("matrices").f, 4.0f));
    TEST_REQUIRE(Near(s.Call("struct_defaults").f, 2.0f));
    TEST_REQUIRE(Near(s.Call("struct_fields").f, 1000.0f + 20.0f + 3.0f + 9000.0f + 3.0f));
    TEST_REQUIRE(Near(s.Call("struct_literal").f, 500.0f + 20.0f + 7.0f));
    TEST_REQUIRE(Near(s.Call("struct_loop").f, 6.0f));
    TEST_REQUIRE(s.Call("modify_value_in_loop").i == 100);
    TEST_REQUIRE(s.Call("store_after_the_value").i == 500 + 22);

    const auto fails = [&](const char* name, const char* text) {
        const auto fn = s.Find(name);
        Slot result {};
        std::string error;
        const bool ok = s.vm.Call(fn, nullptr, 0, &result, &error);
        if (ok || error.find(text) == std::string::npos)
            std::fprintf(stderr, "%s: expected '%s' got ok=%d '%s'\n", name, text, ok, error.c_str());
        TEST_REQUIRE(!ok);
        TEST_REQUIRE(Contains(error, text));
    };
    fails("add_in_loop", "the vector was changed while the loop goes through it");
    fails("remove_in_last_round", "the vector was changed while the loop goes through it");
    fails("add_in_loop_by_call", "the vector was changed while the loop goes through it");
    fails("pop_empty", "the vector is empty");
    fails("remove_out_of_range", "the index 1 is out of range, the vector has 1 elements");
    fails("insert_out_of_range", "the index 2 is out of range, the vector has 1 elements");

    // the vectors that are script variables keep their elements from a call to the next
    TEST_REQUIRE(s.Call("globals_count").u == 0u);
    s.Call("globals_add", {MakeSlot(5)});
    s.Call("globals_add", {MakeSlot(6)});
    TEST_REQUIRE(s.Call("globals_count").u == 2u);
    TEST_REQUIRE(s.Call("globals_get", {u(1)}).i == 6);
    TEST_REQUIRE(s.Call("globals_copy_in").i == 10 + 4);
    TEST_REQUIRE(s.Call("globals_literal").i == 7);
    TEST_REQUIRE(s.Call("globals_pass").i == 4);
    TEST_REQUIRE(s.Call("global_loop").i == 9 + 8 + 7 + 1);
    s.Call("globals_clear");
    TEST_REQUIRE(s.Call("globals_count").u == 0u);
    s.Call("global_grow", {MakeSlot(3000)});
    TEST_REQUIRE(s.Call("globals_count").u == 3000u);
    TEST_REQUIRE(s.Call("globals_get", {u(2999)}).i == 3000);
    TEST_REQUIRE(s.Call("global_particles").f == 2.0f);
    TEST_REQUIRE(s.Call("global_particles").f == 2.0f);
    TEST_REQUIRE(Near(s.Call("global_defaults").f, 4.5f));
    {
        const auto fn = s.Find("globals_get");
        const Slot arg = u(3000);
        Slot result {};
        std::string error;
        TEST_REQUIRE(!s.vm.Call(fn, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the index 3000 is out of range, the vector has 3000 elements"));
    }
}

void unit_test_compile_vectors_use_the_allocator()
{
    TEST_CASE(test::Type::Feature)

    using Tag = Allocator::Tag;
    const auto before = Allocator::GetStats(Tag::Persistent).in_use;
    {
        Script s(R"(
            vector<float> big
            function fill(int n) : float
                vector<float> v
                for int i = 1, n do
                    v:Add(1.0)
                end
                return float(v:Count())
            end
            function fill_big(int n)
                for int i = 1, n do
                    big:Add(1.0)
                end
            end
            function nothing()
            end
        )");
        // a vector that grows past the threshold is in the allocator for the length of the call
        TEST_REQUIRE(s.Call("fill", {MakeSlot(10000)}).f == 10000.0f);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > before);
        s.Call("nothing");
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);

        // a small one never leaves the arena
        TEST_REQUIRE(s.Call("fill", {MakeSlot(100)}).f == 100.0f);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);

        // the limit is an error of the script, and the VM is fine afterwards
        Allocator::SetLimit(Tag::Persistent, before + 16 * 1024);
        const auto fn = s.Find("fill");
        const Slot arg = MakeSlot(100000);
        Slot result {};
        std::string error;
        TEST_REQUIRE(!s.vm.Call(fn, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the script used too much memory for the vectors"));
        s.Call("nothing");
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
        TEST_REQUIRE(!s.vm.Call(s.Find("fill_big"), &arg, 1, &result, &error));
        Allocator::SetLimit(Tag::Persistent, 0);
        s.Call("fill_big", {MakeSlot(10)});
        // the buffers of the script variables are given back with the VM
    }
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
}

void unit_test_compile_dicts()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        struct Stats
            float health = 10.0
            int kills
            vec2 where
        end
        dict<int, float> prices
        dict<unsigned, Stats> stats
        dict<int, int> table = { [1] = 10, [2] = 20, [3] = 30 }

        function empty() : unsigned
            dict<int, int> d
            return d:Count()
        end
        function set_and_get() : int
            dict<int, int> d
            d[5] = 50
            d[7] = 70
            d[5] = 55
            return d[5] * 1000 + d[7] * 10 + int(d:Count())
        end
        function literal() : int
            dict<int, int> d = { [3] = 30, [1] = 10 }
            return d[1] + d[3] + int(d:Count()) * 1000
        end
        function typed_literal() : float
            dict<int, float> d = dict<int, float>{ [1] = 1.5, [2] = 2.5 }
            return d[1] + d[2]
        end
        function literal_twice() : int
            dict<int, int> d = { [1] = 10, [1] = 20 }
            return d[1] * 10 + int(d:Count())
        end
        function empty_literal() : unsigned
            dict<int, int> d = {}
            return d:Count()
        end
        function compound() : int
            dict<int, int> d = { [4] = 1 }
            d[4] += 5
            d[4] *= 2
            return d[4]
        end
        function negative_keys() : int
            dict<int, int> d
            d[-1] = 1
            d[-2] = 2
            return d[-1] * 10 + d[-2]
        end
        function has() : int
            dict<int, int> d = { [1] = 10 }
            int r = 0
            if d:Has(1) then r += 1 end
            if d:Has(2) then r += 10 end
            return r
        end
        function value_or(int key) : int
            dict<int, int> d = { [1] = 10 }
            return d:ValueOr(key, -1)
        end
        function value_or_struct() : float
            dict<unsigned, Stats> d
            Stats fallback = { health = 3.0 }
            Stats got = d:ValueOr(9, fallback)
            return got.health
        end
        function remove() : int
            dict<int, int> d = { [1] = 10, [2] = 20, [3] = 30 }
            bool first = d:Remove(2)
            bool second = d:Remove(2)
            int r = d[1] + d[3] + int(d:Count()) * 100
            if first and not second then
                r += 10000
            end
            return r
        end
        function clear() : int
            dict<int, int> d = { [1] = 10 }
            d:Clear()
            d[2] = 5
            return int(d:Count()) * 10 + d[2]
        end
        function keys_in_order() : int
            dict<int, int> d
            d[30] = 1
            d[10] = 2
            d[20] = 3
            d:Remove(10)
            d[10] = 4
            int r = 0
            for int k in d do
                r = r * 100 + k
            end
            return r
        end
        function pairs() : int
            dict<int, int> d = { [1] = 10, [2] = 20, [3] = 30 }
            int total = 0
            for int k, int v in d do
                total += k * v
            end
            return total
        end
        function modify_values_in_loop() : int
            dict<int, int> d = { [1] = 10, [2] = 20 }
            for int k, int v in d do
                d[k] = v + 1
            end
            return d[1] + d[2]
        end
        function grow(int n) : int
            dict<int, int> d
            for int i = 0, n do
                d[i * 7] = i
            end
            int total = 0
            for int k, int v in d do
                total += v
            end
            return total * 10 + (d[7 * 999] - 999)
        end
        function remove_many(int n) : int
            dict<int, int> d
            for int i = 1, n do
                d[i] = i
            end
            for int i = 1, n do
                if i % 2 == 0 then
                    d:Remove(i)
                end
            end
            int total = 0
            for int k, int v in d do
                total += k - v + 1
            end
            return total + int(d:Count()) * 1000 + d[1] + d[n - 1]
        end
        function copy_is_a_copy() : int
            dict<int, int> a = { [1] = 10 }
            dict<int, int> b = a
            b[1] = 99
            b[2] = 5
            return a[1] * 100 + int(a:Count()) * 10 + int(b:Count())
        end
        function assign_copies() : int
            dict<int, int> a = { [1] = 10, [2] = 20 }
            dict<int, int> b = { [9] = 9 }
            b = a
            a[1] = 50
            int r = b[1] * 10 + int(b:Count())
            if b:Has(9) then r = -1 end
            return r
        end
        function change(dict<int, int> d)
            d[1] = 99
            d[100] = 1
        end
        function by_reference() : int
            dict<int, int> d = { [1] = 10 }
            change(d)
            return d[1] * 10 + int(d:Count())
        end
        function make() : dict<int, int>
            dict<int, int> d = { [5] = 6 }
            return d
        end
        function returned() : int
            dict<int, int> d = make()
            d[7] = 8
            return d[5] * 10 + d[7]
        end
        function struct_values() : float
            dict<unsigned, Stats> d
            Stats s = { kills = 2 }
            d[1] = s
            d[1].health += 5.0
            d[1].where.x = 4.0
            d[2] = { health = 1.0 }
            Stats got = d[1]
            return got.health * 100.0 + float(got.kills) * 10.0 + got.where.x + d[2].health * 1000.0
        end
        function struct_loop() : float
            dict<unsigned, Stats> d
            d[1] = { health = 2.0 }
            d[2] = { health = 3.0 }
            float total = 0.0
            for unsigned k, Stats v in d do
                total += v.health * float(k)
            end
            return total
        end
        function unsigned_keys() : unsigned
            dict<unsigned, unsigned> d
            d[4000000000] = 1
            d[3] = 2
            return d[4000000000] * 10 + d[3]
        end

        function add_in_loop()
            dict<int, int> d = { [1] = 10 }
            for int k, int v in d do
                d[k + 100] = v
            end
        end
        function remove_in_loop()
            dict<int, int> d = { [1] = 10, [2] = 20 }
            for int k in d do
                d:Remove(k)
            end
        end
        function missing_key() : int
            dict<int, int> d = { [1] = 10 }
            return d[2]
        end
        function missing_key_unsigned() : unsigned
            dict<unsigned, unsigned> d
            return d[4000000000]
        end
        function missing_field_write()
            dict<unsigned, Stats> d
            d[1].health = 5.0
        end
        function missing_compound()
            dict<int, int> d
            d[1] += 1
        end

        function globals_set(int k, float v)
            prices[k] = v
        end
        function globals_get(int k) : float
            return prices[k]
        end
        function globals_count() : unsigned
            return prices:Count()
        end
        function globals_copy_in() : int
            dict<int, float> a = { [1] = 1.0, [2] = 2.0 }
            prices = a
            a[1] = 100.0
            return int(prices[1]) * 10 + int(prices:Count())
        end
        function globals_pass() : int
            fill_it(prices)
            return int(prices:Count())
        end
        function fill_it(dict<int, float> d)
            d[1000] = 1.0
        end
        function global_stats() : float
            stats[1] = { kills = 3 }
            stats[1].health += 1.0
            return stats[1].health + float(stats[1].kills)
        end
        function global_literal() : int
            return table[1] + table[2] + table[3]
        end
        function global_loop() : int
            int total = 0
            for int k, float v in prices do
                total += k
            end
            return total
        end
        function global_grow(int n)
            for int i = 1, n do
                prices[i] = float(i)
            end
        end
    )");

    const auto u = [](uint32_t v) { return MakeSlot(v); };
    TEST_REQUIRE(s.Call("empty").u == 0u);
    TEST_REQUIRE(s.Call("set_and_get").i == 55 * 1000 + 700 + 2);
    TEST_REQUIRE(s.Call("literal").i == 2040);
    TEST_REQUIRE(s.Call("typed_literal").f == 4.0f);
    TEST_REQUIRE(s.Call("literal_twice").i == 201);
    TEST_REQUIRE(s.Call("empty_literal").u == 0u);
    TEST_REQUIRE(s.Call("compound").i == 12);
    TEST_REQUIRE(s.Call("negative_keys").i == 12);
    TEST_REQUIRE(s.Call("has").i == 1);
    TEST_REQUIRE(s.Call("value_or", {MakeSlot(1)}).i == 10);
    TEST_REQUIRE(s.Call("value_or", {MakeSlot(2)}).i == -1);
    TEST_REQUIRE(s.Call("value_or_struct").f == 3.0f);
    TEST_REQUIRE(s.Call("remove").i == 10000 + 10 + 30 + 200);
    TEST_REQUIRE(s.Call("clear").i == 15);
    TEST_REQUIRE(s.Call("keys_in_order").i == 30 * 10000 + 20 * 100 + 10);
    TEST_REQUIRE(s.Call("pairs").i == 10 + 40 + 90);
    TEST_REQUIRE(s.Call("modify_values_in_loop").i == 32);
    TEST_REQUIRE(s.Call("grow", {MakeSlot(2000)}).i == (2000 * 2001 / 2) * 10);
    // the entries 1, 3, 5 ... are left, the key and the value are the same so each adds 1
    TEST_REQUIRE(s.Call("remove_many", {MakeSlot(100)}).i == 50 + 50 * 1000 + 1 + 99);
    TEST_REQUIRE(s.Call("copy_is_a_copy").i == 1000 + 10 + 2);
    TEST_REQUIRE(s.Call("assign_copies").i == 10 * 10 + 2);
    TEST_REQUIRE(s.Call("by_reference").i == 992);
    TEST_REQUIRE(s.Call("returned").i == 68);
    TEST_REQUIRE(Near(s.Call("struct_values").f, 1500.0f + 20.0f + 4.0f + 1000.0f));
    TEST_REQUIRE(Near(s.Call("struct_loop").f, 2.0f + 6.0f));
    TEST_REQUIRE(s.Call("unsigned_keys").u == 12u);

    const auto fails = [&](const char* name, const char* text) {
        const auto fn = s.Find(name);
        Slot result {};
        std::string error;
        const bool ok = s.vm.Call(fn, nullptr, 0, &result, &error);
        if (ok || error.find(text) == std::string::npos)
            std::fprintf(stderr, "%s: expected '%s' got ok=%d '%s'\n", name, text, ok, error.c_str());
        TEST_REQUIRE(!ok);
        TEST_REQUIRE(Contains(error, text));
    };
    fails("add_in_loop", "the vector was changed while the loop goes through it");
    fails("remove_in_loop", "the vector was changed while the loop goes through it");
    fails("missing_key", "the key 2 is not in the dict");
    fails("missing_key_unsigned", "the key 4000000000 is not in the dict");
    fails("missing_field_write", "the key 1 is not in the dict");
    fails("missing_compound", "the key 1 is not in the dict");

    // the dicts that are script variables
    TEST_REQUIRE(s.Call("globals_count").u == 0u);
    s.Call("globals_set", {MakeSlot(5), MakeSlot(2.5f)});
    TEST_REQUIRE(s.Call("globals_get", {MakeSlot(5)}).f == 2.5f);
    TEST_REQUIRE(s.Call("globals_copy_in").i == 12);
    TEST_REQUIRE(s.Call("globals_pass").i == 3);
    TEST_REQUIRE(Near(s.Call("global_stats").f, 14.0f));
    TEST_REQUIRE(s.Call("global_literal").i == 60);
    TEST_REQUIRE(s.Call("global_loop").i == 1 + 2 + 1000);
    s.Call("global_grow", {MakeSlot(3000)});
    TEST_REQUIRE(s.Call("globals_count").u == 3000u);
    TEST_REQUIRE(s.Call("globals_get", {MakeSlot(2999)}).f == 2999.0f);
    {
        const auto fn = s.Find("globals_get");
        const Slot arg = MakeSlot(-5);
        Slot result {};
        std::string error;
        TEST_REQUIRE(!s.vm.Call(fn, &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the key -5 is not in the dict"));
    }
    (void)u;
}

void unit_test_compile_dicts_use_the_allocator()
{
    TEST_CASE(test::Type::Feature)

    using Tag = Allocator::Tag;
    const auto before = Allocator::GetStats(Tag::Persistent).in_use;
    {
        Script s(R"(
            dict<int, int> big
            function fill(int n) : int
                dict<int, int> d
                for int i = 1, n do
                    d[i] = i
                end
                return int(d:Count())
            end
            function fill_big(int n)
                for int i = 1, n do
                    big[i] = i
                end
            end
            function nothing()
            end
        )");
        TEST_REQUIRE(s.Call("fill", {MakeSlot(5000)}).i == 5000);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > before);
        s.Call("nothing");
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
        TEST_REQUIRE(s.Call("fill", {MakeSlot(50)}).i == 50);
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);

        Allocator::SetLimit(Tag::Persistent, before + 32 * 1024);
        const Slot arg = MakeSlot(1000000);
        Slot result {};
        std::string error;
        TEST_REQUIRE(!s.vm.Call(s.Find("fill"), &arg, 1, &result, &error));
        TEST_REQUIRE(Contains(error, "the script used too much memory for the dicts"));
        s.Call("nothing");
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
        TEST_REQUIRE(!s.vm.Call(s.Find("fill_big"), &arg, 1, &result, &error));
        Allocator::SetLimit(Tag::Persistent, 0);
        s.Call("fill_big", {MakeSlot(10)});
    }
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
}

void unit_test_compile_dict_errors()
{
    TEST_CASE(test::Type::Feature)

    const auto error = [](const std::string& source) { return CompileError(source); };
    TEST_REQUIRE(Contains(error("function f() dict<float, int> d end"), "a dict cannot have the keys of the type float"));
    TEST_REQUIRE(Contains(error("function f() dict<bool, int> d end"), "a dict cannot have the keys of the type bool"));
    TEST_REQUIRE(Contains(error("function f() dict<int, vector<int>> d end"), "a dict of vectors is not supported yet"));
    TEST_REQUIRE(Contains(error("function f() vector<dict<int, int>> d end"), "a vector of dicts is not supported yet"));
    TEST_REQUIRE(Contains(error("struct S dict<int, int> a end"), "cannot be a dict"));
    TEST_REQUIRE(Contains(error("export function f(dict<int, int> a) end"), "an exported function cannot take a dict yet"));
    TEST_REQUIRE(Contains(error("export function f() : dict<int, int> dict<int, int> a return a end"), "an exported function cannot return a dict yet"));
    // the types are part of the type
    TEST_REQUIRE(Contains(error("function f() dict<int, int> a = dict<int, float>{ [1] = 1.0 } end"), "makes dict<int, float> but dict<int, int> is needed"));
    TEST_REQUIRE(Contains(error("function g(dict<int, int> a) end\nfunction f() dict<unsigned, int> a g(a) end"), "must be dict<int, int> but it is dict<unsigned, int>"));
    // the keys
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d unsigned k = 1 d[k] = 1 end"), "the key of the dict must be int but it is unsigned"));
    TEST_REQUIRE(Contains(error("function f() dict<unsigned, int> d d[-1] = 1 end"), "cannot be an unsigned"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d['a'] = 1 end"), "the key of the dict must be int but it is string"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d:Has(1.5) end"), "the key of the dict must be int but it is float"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d = { 1, 2 } end"), "the values of a dict have a key, write [key] = value"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d = { a = 2 } end"), "the values of a dict have a key"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d = { [1] = 'x' } end"), "the value of the key 0 must be int but it is string"));
    TEST_REQUIRE(Contains(error("function f() vector<int> d = { [1] = 2 } end"), "[key] = value is for a dict"));
    TEST_REQUIRE(Contains(error("function f() array<int, 2> d = { [1] = 2 } end"), "[key] = value is for a dict"));
    TEST_REQUIRE(Contains(error("struct P float x end\nfunction f() P p = { [1] = 2 } end"), "[key] = value is for a dict"));
    // the methods
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d:Add(1) end"), "a dict has no method 'Add'"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d:Get(1) end"), "read a value with d[key]"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d:Has() end"), "'Has' takes 1 argument but 0 are given"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d:ValueOr(1) end"), "'ValueOr' takes 2 arguments but 1 is given"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d:ValueOr(1, 'x') end"), "the value to use when the key is not there must be int but it is string"));
    // the loops
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d for float k in d do end end"), "the keys of the loop must be float but it is int"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d for int k, float v in d do end end"), "the values of the loop must be float but it is int"));
    TEST_REQUIRE(Contains(error("function f() vector<int> d for int k, int v in d do end end"), "a loop with two variables goes through a dict"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d for int k, int k in d do end end"), "'k' is already declared"));
    TEST_REQUIRE(Contains(error("function f() dict<int, int> d d[1] = 1 for int k, int v in d do v = 3 end end"), "cannot assign to the loop variable 'v'"));
    TEST_REQUIRE(Contains(error("function f() : int dict<int, int> a return a == a end"), "the operator '=='"));
    TEST_REQUIRE(CompileError("dict<int, int> a\nfunction f() a[1] = 3 a:Clear() end").empty());
}

void unit_test_compile_container_strings()
{
    TEST_CASE(test::Type::Feature)

    using Tag = Allocator::Tag;
    const auto before = Allocator::GetStats(Tag::Persistent).in_use;
    {
        Script s(R"(
            struct Label
                string name = 'none'
                int count
                string note
            end
            array<string, 3> names
            vector<string> list
            dict<int, string> texts
            vector<Label> labels
            array<Label, 2> label_array
            dict<unsigned, Label> label_dict

            function arr_local() : string
                array<string, 3> a
                a[1] = 'x' .. 'y'
                return a[1] .. a[0] .. '!'
            end
            function arr_literal() : string
                array<string, 3> a = { 'a', 'b' .. 'c', 'd' }
                return a[2] .. a[1] .. a[0]
            end
            function arr_loop() : string
                array<string, 3> a = { 'a', 'b', 'c' }
                string total = ''
                for string x in a do
                    total = total .. x
                end
                return total
            end
            function vec_basic() : string
                vector<string> v
                v:Add('one')
                v:Add('two' .. '!')
                v:Insert(0, 'zero')
                return v[0] .. v[1] .. v[2]
            end
            function vec_literal() : string
                vector<string> v = { 'a', 'b' }
                v[0] = v[0] .. v[1]
                return v[0]
            end
            function vec_pop() : string
                vector<string> v = { 'a', 'b' .. 'c' }
                string s = v:Pop()
                return s .. tostring(v:Count())
            end
            function vec_remove() : string
                vector<string> v = { 'a', 'b', 'c' }
                v:Remove(1)
                return v[0] .. v[1]
            end
            function vec_loop() : string
                vector<string> v = { 'a', 'b' }
                string total = ''
                for string x in v do
                    total = total .. x
                end
                return total
            end
            function labels_defaults() : string
                vector<Label> v
                v:Add()
                v:Add({ name = 'x' .. 'y', count = 2, note = 'n' })
                return v[0].name .. v[1].name .. v[1].note .. tostring(v[1].count) .. '[' .. v[0].note .. ']'
            end
            function label_array_defaults() : string
                array<Label, 2> a
                a[1].note = 'hello'
                Label l = a[1]
                return a[0].name .. l.note .. l.name
            end
            function dict_values() : string
                dict<int, string> d
                d[1] = 'a'
                d[2] = 'b' .. 'c'
                d[1] = d[1] .. d[2]
                return d[1] .. d:ValueOr(7, '?')
            end
            function dict_loop() : string
                dict<int, string> d = { [1] = 'a', [2] = 'b' }
                string total = ''
                for int k, string v in d do
                    total = total .. tostring(k) .. v
                end
                return total
            end
            function copy_is_a_copy() : string
                vector<string> a = { 'x', 'y' }
                vector<string> b = a
                b[0] = 'changed'
                return a[0] .. b[0]
            end

            -- the containers that are script variables keep copies of the strings
            function names_set(unsigned i, string text)
                names[i] = text
            end
            function names_get(unsigned i) : string
                return names[i]
            end
            function names_build(int n)
                names[0] = 'item' .. tostring(n)
            end
            function list_add(string text)
                list:Add(text .. '!')
            end
            function list_join() : string
                string total = ''
                for string x in list do
                    total = total .. x
                end
                return total
            end
            function list_count() : unsigned
                return list:Count()
            end
            function list_replace_keeps_old() : string
                -- the string that was in the vector is still good for the rest of the call
                string old = list[0]
                list[0] = 'new'
                return old .. list[0]
            end
            function list_pop_keeps_value() : string
                string last = list:Pop()
                list:Add('other')
                list:Add('other2')
                return last
            end
            function list_clear_keeps_value() : string
                string first = list[0]
                list:Clear()
                list:Add('after')
                return first .. list[0]
            end
            function list_remove() : string
                string first = list[0]
                list:Remove(0)
                return first
            end
            function list_copy_in() : string
                vector<string> local = { 'p' .. 'q', 'r' }
                list = local
                local[0] = 'changed'
                return list[0]
            end
            function list_clear()
                list:Clear()
            end
            function texts_set(int k, string text)
                texts[k] = text .. ''
            end
            function texts_get(int k) : string
                return texts[k]
            end
            function texts_remove(int k) : string
                string old = texts[k]
                texts:Remove(k)
                return old
            end
            function texts_clear() : unsigned
                texts:Clear()
                return texts:Count()
            end
            function labels_add(string name, string note)
                labels:Add({ name = name .. '', note = note .. '' })
            end
            function labels_get(unsigned i) : string
                return labels[i].name .. '/' .. labels[i].note .. '/' .. tostring(labels[i].count)
            end
            function labels_rename(unsigned i, string name)
                labels[i].name = name .. ''
            end
            function labels_default_add()
                labels:Add()
            end
            function label_array_set(string note)
                label_array[1].note = note .. ''
            end
            function label_array_get() : string
                return label_array[0].name .. label_array[1].note
            end
            function label_dict_set(unsigned k, string name)
                label_dict[k] = { name = name .. '', count = 3 }
            end
            function label_dict_get(unsigned k) : string
                return label_dict[k].name
            end
            function names_many(int n)
                for int i = 1, n do
                    names[0] = 'abcdefghij' .. tostring(i)
                    list:Add('abcdefghij' .. tostring(i))
                end
            end
        )");

        const auto u = [](uint32_t v) { return MakeSlot(v); };
        // (the array of the structs has the default strings, that is what the script variables have)
        const auto baseline = Allocator::GetStats(Tag::Persistent).in_use;
        TEST_REQUIRE(baseline > before);
        TEST_REQUIRE(Text(s.Call("arr_local")) == "xy!");
        TEST_REQUIRE(Text(s.Call("arr_literal")) == "dbca");
        TEST_REQUIRE(Text(s.Call("arr_loop")) == "abc");
        TEST_REQUIRE(Text(s.Call("vec_basic")) == "zeroonetwo!");
        TEST_REQUIRE(Text(s.Call("vec_literal")) == "ab");
        TEST_REQUIRE(Text(s.Call("vec_pop")) == "bc1");
        TEST_REQUIRE(Text(s.Call("vec_remove")) == "ac");
        TEST_REQUIRE(Text(s.Call("vec_loop")) == "ab");
        TEST_REQUIRE(Text(s.Call("labels_defaults")) == "nonexyn2[]");
        TEST_REQUIRE(Text(s.Call("label_array_defaults")) == "nonehellonone");
        TEST_REQUIRE(Text(s.Call("dict_values")) == "abc?");
        TEST_REQUIRE(Text(s.Call("dict_loop")) == "1a2b");
        TEST_REQUIRE(Text(s.Call("copy_is_a_copy")) == "xchanged");
        // (nothing of that is kept, the containers were made by the calls)
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == baseline);

        // an array that is a script variable has copies of the strings: the string of the call is gone in the next call
        s.Call("names_set", {u(1), Str("hello")});
        s.Call("names_build", {MakeSlot(5)});
        TEST_REQUIRE(Text(s.Call("names_get", {u(1)})) == "hello");
        TEST_REQUIRE(Text(s.Call("names_get", {u(0)})) == "item5");
        s.Call("names_build", {MakeSlot(7)});
        TEST_REQUIRE(Text(s.Call("names_get", {u(0)})) == "item7");
        TEST_REQUIRE(Text(s.Call("names_get", {u(2)})).empty());
        // the array that has default strings in a struct
        TEST_REQUIRE(Text(s.Call("label_array_get")) == "none");
        s.Call("label_array_set", {Str("note")});
        TEST_REQUIRE(Text(s.Call("label_array_get")) == "nonenote");

        // a vector
        s.Call("list_add", {Str("a")});
        s.Call("list_add", {Str("b")});
        TEST_REQUIRE(Text(s.Call("list_join")) == "a!b!");
        TEST_REQUIRE(s.Call("list_count").u == 2u);
        // what is taken out of the container is good for the rest of the call
        TEST_REQUIRE(Text(s.Call("list_replace_keeps_old")) == "a!new");
        TEST_REQUIRE(Text(s.Call("list_join")) == "newb!");
        TEST_REQUIRE(Text(s.Call("list_pop_keeps_value")) == "b!");
        TEST_REQUIRE(Text(s.Call("list_join")) == "newotherother2");
        TEST_REQUIRE(Text(s.Call("list_clear_keeps_value")) == "newafter");
        TEST_REQUIRE(Text(s.Call("list_remove")) == "after");
        TEST_REQUIRE(s.Call("list_count").u == 0u);
        TEST_REQUIRE(Text(s.Call("list_copy_in")) == "pq");
        TEST_REQUIRE(Text(s.Call("list_join")) == "pqr");
        s.Call("list_clear");
        TEST_REQUIRE(s.Call("list_count").u == 0u);

        // a dict
        s.Call("texts_set", {MakeSlot(1), Str("one")});
        s.Call("texts_set", {MakeSlot(2), Str("two")});
        TEST_REQUIRE(Text(s.Call("texts_get", {MakeSlot(2)})) == "two");
        TEST_REQUIRE(Text(s.Call("texts_remove", {MakeSlot(1)})) == "one");
        TEST_REQUIRE(Text(s.Call("texts_get", {MakeSlot(2)})) == "two");
        TEST_REQUIRE(s.Call("texts_clear").u == 0u);

        // structs that have strings, in a vector, an array and a dict
        s.Call("labels_add", {Str("n1"), Str("m1")});
        TEST_REQUIRE(Text(s.Call("labels_get", {u(0)})) == "n1/m1/0");
        s.Call("labels_rename", {u(0), Str("zz")});
        TEST_REQUIRE(Text(s.Call("labels_get", {u(0)})) == "zz/m1/0");
        s.Call("labels_default_add");
        TEST_REQUIRE(Text(s.Call("labels_get", {u(1)})) == "none//0");
        s.Call("label_dict_set", {u(5), Str("qq")});
        TEST_REQUIRE(Text(s.Call("label_dict_get", {u(5)})) == "qq");

        // many strings, and the limit of the allocator: a script error and the state is whole
        s.Call("names_many", {MakeSlot(1000)});
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use > before + 1000 * 10);
        TEST_REQUIRE(s.Call("list_count").u == 1000u);
        TEST_REQUIRE(Text(s.Call("names_get", {u(0)})) == "abcdefghij1000");
        const auto now = Allocator::GetStats(Tag::Persistent).in_use;
        Allocator::SetLimit(Tag::Persistent, now + 200);
        {
            const auto fn = s.Find("names_many");
            const Slot arg = MakeSlot(1000);
            Slot result {};
            std::string error;
            TEST_REQUIRE(!s.vm.Call(fn, &arg, 1, &result, &error));
            TEST_REQUIRE(Contains(error, "the script used too much memory"));
        }
        Allocator::SetLimit(Tag::Persistent, 0);
    }
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
}

void unit_test_compile_dict_string_keys()
{
    TEST_CASE(test::Type::Feature)

    using Tag = Allocator::Tag;
    const auto before = Allocator::GetStats(Tag::Persistent).in_use;
    {
        Script s(R"(
            struct Info
                string title = 'untitled'
                int level
            end
            dict<string, int> counts
            dict<string, string> aliases
            dict<string, Info> infos
            dict<string, int> table = { ['one'] = 1, ['two'] = 2 }

            function local_basic() : int
                dict<string, int> d
                d['a'] = 1
                d['b' .. 'c'] = 2
                d['a'] += 5
                return d['a'] * 100 + d['bc'] * 10 + int(d:Count())
            end
            function local_has() : int
                dict<string, int> d = { ['x' .. 'y'] = 1 }
                int r = 0
                if d:Has('xy') then r += 1 end
                if d:Has('x') then r += 10 end
                if d:Has('') then r += 100 end
                return r
            end
            function empty_key() : int
                dict<string, int> d
                d[''] = 7
                return d[''] + int(d:Count())
            end
            function remove_and_order() : string
                dict<string, int> d = { ['a'] = 1, ['b'] = 2, ['c'] = 3 }
                bool had = d:Remove('b')
                d:Remove('missing')
                d['b'] = 9
                string order = ''
                for string k, int v in d do
                    order = order .. k .. tostring(v)
                end
                return order
            end
            function keys_only() : string
                dict<string, int> d = { ['x'] = 1, ['y'] = 2 }
                string order = ''
                for string k in d do
                    order = order .. k
                end
                return order
            end
            function value_or_string() : string
                dict<string, string> d = { ['a'] = 'A' }
                return d:ValueOr('a', '?') .. d:ValueOr('b', '?')
            end
            function struct_values() : string
                dict<string, Info> d
                d['k'] = { level = 3 }
                d['k'].level += 1
                d['j'] = { title = 'jj' }
                return d['k'].title .. tostring(d['k'].level) .. d['j'].title
            end
            function copy_is_a_copy() : int
                dict<string, int> a = { ['x'] = 1 }
                dict<string, int> b = a
                b['x'] = 5
                b['y'] = 6
                return a['x'] * 100 + int(a:Count()) * 10 + int(b:Count())
            end
            function missing() : int
                dict<string, int> d = { ['a'] = 1 }
                return d['zz']
            end
            function missing_long() : int
                dict<string, int> d
                return d['a very long key that is more than forty characters long for sure']
            end
            function many(int n) : int
                dict<string, int> d
                for int i = 1, n do
                    d['key' .. tostring(i)] = i
                end
                int total = 0
                for int i = 1, n do
                    total += d['key' .. tostring(i)]
                end
                return total
            end

            function counts_bump(string key) : int
                counts[key .. ''] = counts:ValueOr(key, 0) + 1
                return counts[key]
            end
            function counts_get(string key) : int
                return counts:ValueOr(key, -1)
            end
            function counts_make(int n) : int
                -- the keys are made in the call
                counts['k' .. tostring(n)] = n
                return int(counts:Count())
            end
            function counts_remove(string key) : bool
                return counts:Remove(key)
            end
            function counts_clear()
                counts:Clear()
            end
            function counts_keys() : string
                string order = ''
                for string k, int v in counts do
                    order = order .. k .. ','
                end
                return order
            end
            function counts_copy_in() : string
                dict<string, int> local = { ['p' .. 'q'] = 1, ['r'] = 2 }
                counts = local
                local['pq'] = 100
                return counts_keys() .. tostring(counts['pq'])
            end
            function aliases_set(string a, string b)
                aliases[a .. ''] = b .. ''
            end
            function aliases_get(string a) : string
                return aliases[a]
            end
            function aliases_replace_keeps_old(string a) : string
                string old = aliases[a]
                aliases[a] = 'replaced'
                return old .. aliases[a]
            end
            function infos_set(string k, string title)
                infos[k .. ''] = { title = title .. '', level = 2 }
            end
            function infos_get(string k) : string
                return infos[k].title .. tostring(infos[k].level)
            end
            function table_get(string k) : int
                return table[k]
            end
            function many_global(int n)
                for int i = 1, n do
                    counts['abcdefghij' .. tostring(i)] = i
                end
            end
        )");

        const auto baseline = Allocator::GetStats(Tag::Persistent).in_use;
        TEST_REQUIRE(s.Call("local_basic").i == 622);
        TEST_REQUIRE(s.Call("local_has").i == 1);
        TEST_REQUIRE(s.Call("empty_key").i == 8);
        TEST_REQUIRE(Text(s.Call("remove_and_order")) == "a1c3b9");
        TEST_REQUIRE(Text(s.Call("keys_only")) == "xy");
        TEST_REQUIRE(Text(s.Call("value_or_string")) == "A?");
        TEST_REQUIRE(Text(s.Call("struct_values")) == "untitled4jj");
        TEST_REQUIRE(s.Call("copy_is_a_copy").i == 100 + 10 + 2);
        TEST_REQUIRE(s.Call("many", {MakeSlot(3000)}).i == 3000 * 3001 / 2);
        // (the table of the last call was in the allocator until now, the next call gives it back)
        s.Call("local_has");
        TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == baseline);

        const auto fails = [&](const char* name, const char* text) {
            const auto fn = s.Find(name);
            Slot result {};
            std::string error;
            const bool ok = s.vm.Call(fn, nullptr, 0, &result, &error);
            if (ok || error.find(text) == std::string::npos)
                std::fprintf(stderr, "%s: expected '%s' got ok=%d '%s'\n", name, text, ok, error.c_str());
            TEST_REQUIRE(!ok);
            TEST_REQUIRE(Contains(error, text));
        };
        fails("missing", "the key 'zz' is not in the dict");
        fails("missing_long", "the key 'a very long key that is more than forty ' is not in the dict");

        // the dicts that are script variables keep copies of the keys and the values
        TEST_REQUIRE(s.Call("counts_bump", {Str("apple")}).i == 1);
        TEST_REQUIRE(s.Call("counts_bump", {Str("apple")}).i == 2);
        TEST_REQUIRE(s.Call("counts_bump", {Str("pear")}).i == 1);
        TEST_REQUIRE(s.Call("counts_get", {Str("apple")}).i == 2);
        TEST_REQUIRE(s.Call("counts_get", {Str("nothing")}).i == -1);
        TEST_REQUIRE(s.Call("counts_make", {MakeSlot(5)}).i == 3);
        TEST_REQUIRE(s.Call("counts_make", {MakeSlot(6)}).i == 4);
        TEST_REQUIRE(s.Call("counts_get", {Str("k5")}).i == 5);
        TEST_REQUIRE(Text(s.Call("counts_keys")) == "apple,pear,k5,k6,");
        TEST_REQUIRE(s.Call("counts_remove", {Str("pear")}).i == 1);
        TEST_REQUIRE(s.Call("counts_remove", {Str("pear")}).i == 0);
        TEST_REQUIRE(Text(s.Call("counts_keys")) == "apple,k5,k6,");
        TEST_REQUIRE(s.Call("counts_get", {Str("k6")}).i == 6);
        TEST_REQUIRE(Text(s.Call("counts_copy_in")) == "pq,r,1");
        s.Call("counts_clear");
        TEST_REQUIRE(Text(s.Call("counts_keys")).empty());

        s.Call("aliases_set", {Str("a"), Str("b")});
        s.Call("aliases_set", {Str("c"), Str("d")});
        TEST_REQUIRE(Text(s.Call("aliases_get", {Str("c")})) == "d");
        TEST_REQUIRE(Text(s.Call("aliases_replace_keeps_old", {Str("a")})) == "breplaced");
        TEST_REQUIRE(Text(s.Call("aliases_get", {Str("a")})) == "replaced");
        s.Call("infos_set", {Str("x"), Str("title x")});
        TEST_REQUIRE(Text(s.Call("infos_get", {Str("x")})) == "title x2");
        TEST_REQUIRE(s.Call("table_get", {Str("two")}).i == 2);

        // many keys, a growing table, and the limit of the allocator
        s.Call("many_global", {MakeSlot(2000)});
        TEST_REQUIRE(s.Call("counts_get", {Str("abcdefghij1234")}).i == 1234);
        TEST_REQUIRE(s.Call("counts_get", {Str("abcdefghij2000")}).i == 2000);
        const auto now = Allocator::GetStats(Tag::Persistent).in_use;
        Allocator::SetLimit(Tag::Persistent, now + 300);
        {
            const auto fn = s.Find("many_global");
            const Slot arg = MakeSlot(100000);
            Slot result {};
            std::string error;
            TEST_REQUIRE(!s.vm.Call(fn, &arg, 1, &result, &error));
            TEST_REQUIRE(Contains(error, "the script used too much memory"));
        }
        Allocator::SetLimit(Tag::Persistent, 0);
        TEST_REQUIRE(s.Call("counts_get", {Str("abcdefghij1234")}).i == 1234);
    }
    TEST_REQUIRE(Allocator::GetStats(Tag::Persistent).in_use == before);
}

// C++ enums that the host binds: one in a namespace and one in a class (with a narrow type).
enum class Fruit { Banana, Kiwi, Apple = 5 };
struct Shop {
    enum class Kind : uint8_t { Small = 1, Big = 100 };
};
namespace enum_natives {
Fruit NextFruit(Fruit f)
{
    switch (f)
    {
        case Fruit::Banana: return Fruit::Kiwi;
        case Fruit::Kiwi:   return Fruit::Apple;
        default:            return Fruit::Banana;
    }
}
Fruit MakeFruit(int n)                   { return static_cast<Fruit>(n); }
bool IsApple(Fruit f)                    { return f == Fruit::Apple; }
Shop::Kind KindOf(int big)               { return big ? Shop::Kind::Big : Shop::Kind::Small; }
int KindSize(Shop::Kind kind)            { return static_cast<int>(kind) * 2; }
} // namespace enum_natives

void BindEnumTest(Registry& registry)
{
    registry.BindEnum<Fruit>("Fruit");
    registry.BindEnum<Shop::Kind>("Shop.Kind");
    registry.BindClass<Shop>("Shop", Usage::Ref);
    registry.BindFunction<&enum_natives::NextFruit>("fruits", "next");
    registry.BindFunction<&enum_natives::MakeFruit>("fruits", "make");
    registry.BindFunction<&enum_natives::IsApple>("fruits", "is_apple");
    registry.BindFunction<&enum_natives::KindOf>("fruits", "kind_of");
    registry.BindFunction<&enum_natives::KindSize>("fruits", "kind_size");
}

std::string EnumError(const std::string& source)
{
    Registry registry;
    BindMathLibrary(registry);
    BindEnumTest(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

void unit_test_compile_enums()
{
    TEST_CASE(test::Type::Feature)

    Registry registry;
    BindMathLibrary(registry);
    BindEnumTest(registry);
    Program program;
    VM vm(64 * 1024, 256);
    const std::string source = R"(
        struct Pair
            Fruit a = Fruit.Kiwi
            Shop.Kind kind = Shop.Kind.Big
            int n
        end
        vector<Fruit> fruits_list
        dict<Fruit, int> counts
        array<Fruit, 2> pair_array
        Fruit global_fruit = Fruit.Apple

        function constants() : int
            Fruit f = Fruit.Kiwi
            if f == Fruit.Kiwi then return 1 end
            return 0
        end
        function not_equal() : bool
            Fruit f = Fruit.Banana
            return f ~= Fruit.Kiwi and Fruit.Apple ~= Fruit.Banana
        end
        function default_is_zero() : bool
            Fruit f
            return f == Fruit.Banana
        end
        function to_int() : int
            return int(Fruit.Apple) * 100 + int(Fruit.Kiwi) * 10 + int(Shop.Kind.Big)
        end
        function to_unsigned() : unsigned
            return unsigned(Shop.Kind.Small)
        end
        function names() : string
            Fruit f = Fruit.Kiwi
            return tostring(Fruit.Apple) .. ',' .. tostring(f) .. ',' .. tostring(fruits.next(f)) .. ',' .. tostring(Shop.Kind.Big)
        end
        function unknown_value() : string
            return tostring(fruits.make(9))
        end
        function natives() : int
            Fruit f = fruits.next(Fruit.Banana)
            Fruit g = fruits.next(f)
            int r = int(f) * 100 + int(g) * 10
            if fruits.is_apple(g) then r += 1 end
            return r
        end
        function kinds(int big) : int
            Shop.Kind k = fruits.kind_of(big)
            return fruits.kind_size(k)
        end
        function pass(Fruit f, Shop.Kind k) : Shop.Kind
            if f == Fruit.Apple then return Shop.Kind.Big end
            return k
        end
        function use_pass() : int
            return int(pass(Fruit.Apple, Shop.Kind.Small)) * 1000 + int(pass(Fruit.Kiwi, Shop.Kind.Small))
        end
        function struct_defaults() : int
            Pair p
            return int(p.a) * 1000 + int(p.kind) * 10 + p.n
        end
        function struct_literal() : int
            Pair p = { a = Fruit.Apple }
            return int(p.a) * 1000 + int(p.kind)
        end
        function vector_of() : int
            vector<Fruit> v
            v:Add(Fruit.Kiwi)
            v:Add(Fruit.Apple)
            v:Add()
            int total = 0
            for Fruit f in v do
                total = total * 10 + int(f)
            end
            return total
        end
        function array_of() : int
            array<Fruit, 2> a
            a[1] = Fruit.Apple
            return int(a[0]) * 10 + int(a[1])
        end
        function dict_keys() : int
            dict<Fruit, int> d
            d[Fruit.Apple] = 3
            d[Fruit.Banana] = 1
            d[Fruit.Apple] += 4
            int r = d[Fruit.Apple] * 10 + d[Fruit.Banana]
            for Fruit k, int v in d do
                r = r * 10 + int(k)
            end
            return r
        end
        function enum_values_of_dict() : int
            dict<int, Fruit> d = { [1] = Fruit.Kiwi }
            return int(d[1]) + int(d:ValueOr(2, Fruit.Apple))
        end
        function globals() : int
            global_fruit = fruits.next(global_fruit)
            fruits_list:Add(global_fruit)
            counts[global_fruit] = 7
            pair_array[0] = Fruit.Apple
            return int(global_fruit) * 100 + int(fruits_list[0]) * 10 + counts[Fruit.Banana] + int(pair_array[0])
        end
    )";
    CompileOptions options;
    options.registry = &registry;
    Error error;
    if (!Compile(source, options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name, std::initializer_list<Slot> args = {}) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    };
    TEST_REQUIRE(call("constants").i == 1);
    TEST_REQUIRE(call("not_equal").i == 1);
    TEST_REQUIRE(call("default_is_zero").i == 1);
    TEST_REQUIRE(call("to_int").i == 500 + 10 + 100);
    TEST_REQUIRE(call("to_unsigned").u == 1u);
    TEST_REQUIRE(Text(call("names")) == "Apple,Kiwi,Apple,Big");
    TEST_REQUIRE(Text(call("unknown_value")) == "Fruit(9)");
    TEST_REQUIRE(call("natives").i == 1 * 100 + 5 * 10 + 1);
    TEST_REQUIRE(call("kinds", {MakeSlot(1)}).i == 200);
    TEST_REQUIRE(call("kinds", {MakeSlot(0)}).i == 2);
    TEST_REQUIRE(call("use_pass").i == 100 * 1000 + 100 * 0 + 1);
    TEST_REQUIRE(call("struct_defaults").i == 1000 + 1000);
    TEST_REQUIRE(call("struct_literal").i == 5000 + 100);
    TEST_REQUIRE(call("vector_of").i == 150);
    TEST_REQUIRE(call("array_of").i == 5);
    TEST_REQUIRE(call("dict_keys").i == (7 * 10 + 1) * 100 + 50);
    TEST_REQUIRE(call("enum_values_of_dict").i == 1 + 5);
    TEST_REQUIRE(call("globals").i == 0 * 100 + 0 * 10 + 7 + 5 + 0);
    // (the variable kept its value: Apple went to Banana, and the next call goes on from there)
    TEST_REQUIRE(call("globals").i == 1 * 100 + 0 * 10 + 7 + 5);

    // the errors
    const auto error_of = [](const std::string& body) { return EnumError(body); };
    TEST_REQUIRE(Contains(error_of("function f() Fruit f = Fruit.Mango end"), "the enum 'Fruit' has no value 'Mango' (the values are: Banana, Kiwi, Apple)"));
    TEST_REQUIRE(Contains(error_of("function f() Fruit f = 1 end"), "the value of 'f' must be Fruit but it is int"));
    TEST_REQUIRE(Contains(error_of("function f() int x = Fruit.Kiwi end"), "the value of 'x' must be int but it is Fruit (convert it with int(...))") ||
                 Contains(error_of("function f() int x = Fruit.Kiwi end"), "must be int but it is Fruit"));
    TEST_REQUIRE(Contains(error_of("function f() : bool return Fruit.Banana < Fruit.Kiwi end"), "the operator '<' cannot be used with Fruit and Fruit"));
    TEST_REQUIRE(Contains(error_of("function f() : bool return Fruit.Banana == Shop.Kind.Big end"), "the operator '==' cannot be used with Fruit and Shop.Kind"));
    TEST_REQUIRE(Contains(error_of("function f() : bool return Fruit.Banana == 0 end"), "the operator '==' cannot be used with Fruit and int"));
    TEST_REQUIRE(Contains(error_of("function f() : int return Fruit.Banana + 1 end"), "cannot be used with Fruit and int"));
    TEST_REQUIRE(Contains(error_of("function f() int x = Fruit end"), "'Fruit' is an enum, use one of its values like Fruit.Banana"));
    TEST_REQUIRE(Contains(error_of("int Fruit"), "'Fruit' is the name of an enum"));
    TEST_REQUIRE(Contains(error_of("function f() int Fruit = 1 end"), "'Fruit' is the name of an enum"));
    TEST_REQUIRE(Contains(error_of("function Fruit() end"), "'Fruit' is the name of an enum"));
    TEST_REQUIRE(Contains(error_of("function f() Shop.Nothing x end"), "unknown type 'Shop.Nothing'"));
    TEST_REQUIRE(Contains(error_of("function f() Fruit f = fruits.next(1) end"), "Fruit"));
    TEST_REQUIRE(Contains(error_of("function f() Shop.Kind k = fruits.next(Fruit.Kiwi) end"), "must be Shop.Kind but it is Fruit"));
    TEST_REQUIRE(Contains(error_of("function f() dict<float, int> d end"), "the keys are int, unsigned, string or an enum"));
    TEST_REQUIRE(EnumError("function f() Shop.Kind k = Shop.Kind.Big  Fruit g = Fruit.Banana  Fruit h = g end").empty());
}

void unit_test_compile_tostring_everything()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        struct Inner
            float x = 1.5
            bool on = true
        end
        struct Particle
            vec2 position
            Inner inner
            string name = 'p'
            int count = -3
            mat3 m
        end
        vector<int> numbers
        array<float, 3> weights
        dict<int, string> texts

        function numbers_text() : string
            return tostring(-5) .. ' ' .. tostring(7u) .. ' ' .. tostring(0.5) .. ' ' .. tostring(2.0) .. ' ' ..
                   tostring(1.5 + 1.0) .. ' ' .. tostring(true) .. ' ' .. tostring(false)
        end
        function string_text(string s) : string return tostring(s) end
        function vec_text() : string
            return tostring(vec2(1.0, 2.5)) .. ' ' .. tostring(vec3(0.0, -1.0, 3.0)) .. ' ' .. tostring(vec4(1.0, 2.0, 3.0, 4.25))
        end
        function vec_variable(vec3 v) : string
            v.y = v.x + 1.0
            return tostring(v)
        end
        function mat_text() : string
            return tostring(mat2()) .. ' ' .. tostring(mat3(2.0)) .. ' ' .. tostring(mat4())
        end
        function nil_text() : string return tostring(nil) end
        function object_text(NodeRef node) : string return tostring(node) end
        function container_text() : string
            vector<int> v = { 1, 2, 3 }
            array<int, 1> a
            dict<int, int> d
            return tostring(v) .. '|' .. tostring(a) .. '|' .. tostring(d)
        end
        function global_container_text() : string
            numbers:Add(1)
            return tostring(numbers) .. '|' .. tostring(weights) .. '|' .. tostring(texts)
        end
        function struct_text() : string
            Particle p
            p.position = vec2(1.0, 2.0)
            p.inner.on = false
            return tostring(p)
        end
        function struct_text_variable(string name) : string
            Inner i = { x = 2.0 }
            Particle p = { name = name .. '!' }
            return tostring(i) .. ' ' .. tostring(p.inner) .. ' ' .. tostring(p)
        end
        function element_text() : string
            vector<Inner> v
            v:Add()
            return tostring(v[0]) .. tostring(v[0].x)
        end
    )");

    TEST_REQUIRE(Text(s.Call("numbers_text")) == "-5 7 0.5 2.0 2.5 true false");
    TEST_REQUIRE(Text(s.Call("string_text", {Str("hello")})) == "hello");
    TEST_REQUIRE(Text(s.Call("vec_text")) == "vec2(1.0, 2.5) vec3(0.0, -1.0, 3.0) vec4(1.0, 2.0, 3.0, 4.25)");
    TEST_REQUIRE(Text(s.Call("vec_variable", {MakeSlot(2.0f, 0.0f, 5.0f, 0.0f)})) == "vec3(2.0, 3.0, 5.0)");
    TEST_REQUIRE(Text(s.Call("mat_text")) == "matrix2x2 matrix3x3 matrix4x4");
    TEST_REQUIRE(Text(s.Call("nil_text")) == "nil");
    {
        Node node;
        const auto text = Text(s.Call("object_text", {O(&node)}));
        TEST_REQUIRE(text.rfind("Node 0x", 0) == 0);
        TEST_REQUIRE(text.size() > 8);
        TEST_REQUIRE(Text(s.Call("object_text", {O(nullptr)})) == "nil");
    }
    {
        const auto text = Text(s.Call("container_text"));
        TEST_REQUIRE(Contains(text, "vector<int>: 0x"));
        TEST_REQUIRE(Contains(text, " (3 elements)|array<int, 1>: 0x"));
        TEST_REQUIRE(Contains(text, " (1 element)|dict<int, int>: 0x"));
        TEST_REQUIRE(Contains(text, " (0 elements)"));
        const auto global = Text(s.Call("global_container_text"));
        TEST_REQUIRE(Contains(global, "vector<int>: 0x"));
        TEST_REQUIRE(Contains(global, " (1 element)|array<float, 3>: 0x"));
        TEST_REQUIRE(Contains(global, " (3 elements)|dict<int, string>: 0x"));
    }
    TEST_REQUIRE(Text(s.Call("struct_text")) ==
                 "Particle{position=vec2(1.0, 2.0), inner=Inner{x=1.5, on=false}, name='p', count=-3, m=matrix3x3}");
    TEST_REQUIRE(Text(s.Call("struct_text_variable", {Str("n")})) ==
                 "Inner{x=2.0, on=true} Inner{x=1.5, on=true} "
                 "Particle{position=vec2(0.0, 0.0), inner=Inner{x=1.5, on=true}, name='n!', count=-3, m=matrix3x3}");
    TEST_REQUIRE(Text(s.Call("element_text")) == "Inner{x=1.5, on=true}1.5");

    const auto error = [](const std::string& source) { return CompileError(source); };
    TEST_REQUIRE(Contains(error("function f() : string return tostring(f()) end"), "this call doesn't return a value") ||
                 Contains(error("function g() end\nfunction f() : string return tostring(g()) end"), "this call doesn't return a value"));
}

void unit_test_compile_vector_errors()
{
    TEST_CASE(test::Type::Feature)

    const auto error = [](const std::string& source) { return CompileError(source); };
    TEST_REQUIRE(Contains(error("function f() vector<array<int, 2>> v end"), "a vector of arrays is not supported yet"));
    TEST_REQUIRE(Contains(error("function f() vector<vector<int>> v end"), "a vector of vectors is not supported yet"));
    TEST_REQUIRE(Contains(error("function f() array<vector<int>, 2> v end"), "an array of vectors is not supported yet"));
    TEST_REQUIRE(Contains(error("struct S vector<int> a end"), "cannot be a vector"));
        // the type of the elements is part of the type
    TEST_REQUIRE(Contains(error("function f() vector<int> a = vector<float>{ 1.0 } end"), "makes vector<float> but vector<int> is needed"));
    TEST_REQUIRE(Contains(error("function g(vector<int> a) end\nfunction f() vector<float> a g(a) end"), "must be vector<int> but it is vector<float>"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a array<int, 2> b = a end"), "must be array<int, 2> but it is vector<int>"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a = { 1.5 } end"), "the value of the element 0 must be int but it is float"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a = { x = 1 } end"), "the values of a vector have no names"));
    // the index and the methods
    TEST_REQUIRE(Contains(error("function f() vector<int> a int i = 0 a[i] = 1 end"), "the index of the vector must be unsigned but it is int"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a a:Size() end"), "a vector has no method 'Size'"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a a:Add('x') end"), "the value that is added must be int but it is string"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a a:Add(1, 2) end"), "'Add' takes 1 argument but 2 are given"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a a:Insert(1) end"), "'Insert' takes 2 arguments but 1 is given"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a int i = 0 a:Remove(i) end"), "the index of the element must be unsigned but it is int"));
    TEST_REQUIRE(Contains(error("function f() vector<int> a a:Count(1) end"), "'Count' takes 0 arguments but 1 is given"));
    TEST_REQUIRE(Contains(error("function f() : int vector<int> a return a:Clear() end"), "this call doesn't return a value"));
    TEST_REQUIRE(Contains(error("function f() : int vector<int> a return a == a end"), "the operator '=='"));
    TEST_REQUIRE(Contains(error("export function f(vector<int> a) end"), "an exported function cannot take a vector yet"));
    TEST_REQUIRE(Contains(error("export function f() : vector<int> vector<int> a return a end"), "an exported function cannot return a vector yet"));
    TEST_REQUIRE(CompileError("vector<int> a\nfunction f() a:Add(1) a[0] = 3 end").empty());
}

void unit_test_compile_array_errors()
{
    TEST_CASE(test::Type::Feature)

    const auto error = [](const std::string& source) { return CompileError(source); };
    TEST_REQUIRE(Contains(error("function f() array<int, 0> a end"), "an array needs at least one element"));
    TEST_REQUIRE(Contains(error("function f() array<int, 70000> a end"), "the array is too large"));
    TEST_REQUIRE(Contains(error("function f() array<array<int, 2>, 2> a end"), "an array of arrays is not supported yet"));
    TEST_REQUIRE(Contains(error("function f() array<NodeRef, 2> a end"), "an array cannot hold"));
    TEST_REQUIRE(Contains(error("struct S array<int, 2> a end"), "cannot be an array"));
        // the type of the elements and the number are part of the type
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a = array<int, 3>{ 1, 2, 3 } end"), "makes array<int, 3> but array<int, 2> is needed"));
    TEST_REQUIRE(Contains(error("function g(array<int, 2> a) end\nfunction f() array<int, 3> a g(a) end"), "must be array<int, 2> but it is array<int, 3>"));
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a = { 1, 2, 3 } end"), "there are 3 values for an array of 2 elements"));
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a = { 1.5, 2 } end"), "the value of the element 0 must be int but it is float"));
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a = { x = 1 } end"), "the values of an array have no names"));
    // the index
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a int i = 0 a[i] = 1 end"), "the index of the array must be unsigned but it is int (convert it with unsigned(...))"));
    TEST_REQUIRE(Contains(error("function f() : int array<int, 2> a return a[2] end"), "the index 2 is out of range, the array has 2 elements"));
    TEST_REQUIRE(Contains(error("function f() : int array<int, 2> a return a[-1] end"), "cannot be an unsigned"));
    TEST_REQUIRE(Contains(error("function f() : int int a return a[0] end"), "only an array, a vector or a dict can be indexed, not int"));
    TEST_REQUIRE(Contains(error("function f() : int array<int, 2> a return a[0].x end"), "the type 'int' has no field 'x'"));
    TEST_REQUIRE(Contains(error("struct P float x end\nfunction f() : float array<P, 2> a return a[0].y end"), "the struct 'P' has no field 'y'"));
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a a[0] = 'text' end"), "the value assigned to the element must be int but it is string"));
    // the use of the whole array
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a a:Size() end"), "an array has no method 'Size', it has Count()"));
    TEST_REQUIRE(Contains(error("function f() array<int, 2> a array<int, 2> b = 1 end"), "the value of 'b' must be array<int, 2> but it is int"));
    TEST_REQUIRE(Contains(error("export function f(array<int, 2> a) end"), "an exported function cannot take an array yet"));
    TEST_REQUIRE(Contains(error("export function f() : array<int, 2> array<int, 2> a return a end"), "an exported function cannot return an array yet"));
    TEST_REQUIRE(CompileError("array<int, 2> a\nfunction f() a[1] = 3 end").empty());
}

void unit_test_compile_structs()
{
    TEST_CASE(test::Type::Feature)

    // A struct is a value that is made of registers, one for each field. The defaults are the starting
    // value wherever one is made.
    Script s(R"(
        struct Particle
            vec2 position
            vec2 velocity
            float life = 2.0
            int count
            bool alive = true
            string name = 'p'
        end
        struct Pair
            Particle first
            Particle second
            float scale = 0.5
        end

        function defaults() : float
            Particle p
            return p.life
        end
        function zero_fields() : int
            Particle p
            return p.count
        end
        function default_bool() : bool
            Particle p
            return p.alive
        end
        function default_string() : bool
            Particle p
            return p.name == 'p'
        end
        function write_read(float v) : float
            Particle p
            p.life = v
            p.life += 1.0
            return p.life
        end
        function vector_field() : float
            Particle p
            p.position = vec2(1.0, 2.0)
            p.position.x = 10.0
            p.velocity.y += 4.0
            return p.position.x * 100.0 + p.position.y * 10.0 + p.velocity.y
        end
        function copy_is_a_copy() : float
            Particle p
            p.life = 3.0
            Particle q = p
            q.life = 7.0
            return p.life * 10.0 + q.life
        end
        function assign_copies() : float
            Particle p
            Particle q
            p.life = 3.0
            q = p
            p.life = 9.0
            return q.life
        end
        function nested() : float
            Pair pair
            pair.first.life = 5.0
            pair.second.position.y = 6.0
            pair.second.velocity = vec2(1.0, 2.0)
            pair.scale *= 4.0
            return pair.first.life + pair.second.position.y + pair.second.velocity.y + pair.scale
        end
        function nested_defaults() : float
            Pair pair
            return pair.first.life + pair.second.life + pair.scale
        end
        function take(Particle p) : float
            p.life = p.life + 100.0
            return p.life
        end
        function pass_by_value() : float
            Particle p
            p.life = 1.0
            const_unused()
            float got = take(p)
            return p.life * 1000.0 + got
        end
        function const_unused() end
        function make(float life) : Particle
            Particle p
            p.life = life
            p.count = 7
            return p
        end
        function returned() : float
            Particle p = make(4.0)
            return p.life * 10.0 + float(p.count)
        end
        function returned_field() : float
            return make(2.5).life
        end
        function literal() : float
            Particle p = Particle{ life = 6.0, count = 2 }
            return p.life * 10.0 + float(p.count)
        end
        function literal_defaults() : float
            Particle p = { count = 5 }
            return p.life * 10.0 + float(p.count)
        end
        function literal_empty() : float
            Particle p = {}
            return p.life
        end
        function literal_in_call() : float
            return take({ life = 1.0 })
        end
        function literal_nested() : float
            Pair pair = { first = { life = 3.0 }, scale = 2.0 }
            return pair.first.life * 100.0 + pair.second.life * 10.0 + pair.scale
        end
        function literal_assign() : float
            Particle p = { life = 4.0 }
            p = { count = 1, life = p.life * 2.0 }
            return p.life + float(p.count)
        end
        function field_literal() : float
            Pair pair
            pair.second = { life = 8.0 }
            return pair.second.life + pair.first.life
        end
        function strings() : bool
            Particle p
            p.name = 'moving'
            Particle q = p
            q.name = q.name .. '!'
            return p.name == 'moving' and q.name == 'moving!'
        end
        function in_loop() : float
            float total = 0.0
            for int i = 0, 3 do
                Particle p = { life = float(i) }
                total += p.life
            end
            return total
        end
        function field_reads_in_expressions() : float
            Particle p = { life = 3.0, count = 4 }
            return p.life * float(p.count) + p.position.x + math.max(p.life, 5.0)
        end
    )");
    TEST_REQUIRE(s.Call("defaults").f == 2.0f);
    TEST_REQUIRE(s.Call("zero_fields").i == 0);
    TEST_REQUIRE(s.Call("default_bool").i == 1);
    TEST_REQUIRE(s.Call("default_string").i == 1);
    TEST_REQUIRE(s.Call("write_read", {F(4.0f)}).f == 5.0f);
    TEST_REQUIRE(s.Call("vector_field").f == 10.0f * 100.0f + 2.0f * 10.0f + 4.0f);
    TEST_REQUIRE(s.Call("copy_is_a_copy").f == 3.0f * 10.0f + 7.0f);
    TEST_REQUIRE(s.Call("assign_copies").f == 3.0f);
    TEST_REQUIRE(s.Call("nested").f == 5.0f + 6.0f + 2.0f + 0.5f * 4.0f);
    TEST_REQUIRE(s.Call("nested_defaults").f == 2.0f + 2.0f + 0.5f);
    TEST_REQUIRE(s.Call("pass_by_value").f == 1.0f * 1000.0f + 101.0f);
    TEST_REQUIRE(s.Call("returned").f == 4.0f * 10.0f + 7.0f);
    TEST_REQUIRE(s.Call("returned_field").f == 2.5f);
    TEST_REQUIRE(s.Call("literal").f == 62.0f);
    TEST_REQUIRE(s.Call("literal_defaults").f == 25.0f);
    TEST_REQUIRE(s.Call("literal_empty").f == 2.0f);
    TEST_REQUIRE(s.Call("literal_in_call").f == 101.0f);
    TEST_REQUIRE(s.Call("literal_nested").f == 3.0f * 100.0f + 2.0f * 10.0f + 2.0f);
    TEST_REQUIRE(s.Call("literal_assign").f == 8.0f + 1.0f);
    TEST_REQUIRE(s.Call("field_literal").f == 8.0f + 2.0f);
    TEST_REQUIRE(s.Call("strings").i == 1);
    TEST_REQUIRE(s.Call("in_loop").f == 0.0f + 1.0f + 2.0f + 3.0f);
    TEST_REQUIRE(s.Call("field_reads_in_expressions").f == 12.0f + 0.0f + 5.0f);
}

void unit_test_compile_struct_variables()
{
    TEST_CASE(test::Type::Feature)

    // A struct that is a script variable keeps its fields from one call to the next. It starts with the defaults.
    Script s(R"(
        struct Counter
            int count
            float step = 0.5
            string label = 'none'
            vec2 where
        end
        Counter counter
        Counter other = { count = 100, step = 2.0 }

        function bump()
            counter.count += 1
            counter.step *= 2.0
        end
        function get_count() : int return counter.count end
        function get_step() : float return counter.step end
        function get_label() : string return counter.label end
        function set_label(string text) counter.label = text end
        function set_where() counter.where.y = 9.0 counter.where.x = 3.0 end
        function get_where() : float return counter.where.x * 10.0 + counter.where.y end
        function copy_out() : float
            Counter c = counter
            c.count = 1000
            return float(c.count) + float(counter.count)
        end
        function copy_in()
            Counter c = { count = 42 }
            counter = c
        end
        function other_count() : int return other.count end
        function other_step() : float return other.step end
        function swap()
            Counter t = counter
            counter = other
            other = t
        end
    )");
    TEST_REQUIRE(s.Call("get_count").i == 0);
    TEST_REQUIRE(s.Call("get_step").f == 0.5f);
    {
        const auto label = s.Call("get_label").s;
        TEST_REQUIRE(std::string(label.data, label.size) == "none");
    }
    TEST_REQUIRE(s.Call("other_count").i == 100);
    TEST_REQUIRE(s.Call("other_step").f == 2.0f);

    s.Call("bump");
    s.Call("bump");
    TEST_REQUIRE(s.Call("get_count").i == 2);
    TEST_REQUIRE(s.Call("get_step").f == 2.0f);

    // a string in a variable is copied to memory that stays
    {
        const auto text = MakeSlot(StringRef {"hello", 5});
        s.Call("set_label", {text});
        const auto label = s.Call("get_label").s;
        TEST_REQUIRE(std::string(label.data, label.size) == "hello");
    }
    s.Call("set_where");
    TEST_REQUIRE(s.Call("get_where").f == 39.0f);
    TEST_REQUIRE(s.Call("copy_out").f == 1002.0f);
    TEST_REQUIRE(s.Call("get_count").i == 2);
    s.Call("copy_in");
    TEST_REQUIRE(s.Call("get_count").i == 42);
    TEST_REQUIRE(s.Call("get_step").f == 0.5f);
    s.Call("swap");
    TEST_REQUIRE(s.Call("get_count").i == 100);
    TEST_REQUIRE(s.Call("other_count").i == 42);
    TEST_REQUIRE(s.Call("get_step").f == 2.0f);
}

void unit_test_compile_struct_layout()
{
    TEST_CASE(test::Type::Feature)

    // The memory form of a struct is the layout of the C++ struct with the same members:
    // each field at the next multiple of its alignment, the size padded to the largest alignment.
    Script s(R"(
        struct Mixed
            int a
            bool b
            float c
            double d
        end
        struct Vectors
            vec3 v
            bool flag
            vec2 w
        end
        struct Text
            string name
            int n
        end
        struct Outer
            Mixed m
            bool tail
        end
        struct Matrices
            bool b
            mat3 m
            mat2 n
        end
        struct Single
            bool only
        end
        function f() end
    )");
    const auto find = [&](const std::string& name) -> const StructType& {
        for (const auto& type : s.program.structs)
        {
            if (type.name == name)
                return type;
        }
        TEST_REQUIRE(!"no such struct");
        return s.program.structs[0];
    };
    TEST_REQUIRE(s.program.structs.size() == 6);

    {
        // a at 0 (4), b at 4 (1), c at 8 (padded to 4), d at 16 (padded to 8)
        const auto& t = find("Mixed");
        TEST_REQUIRE(t.fields.size() == 4);
        TEST_REQUIRE(t.fields[0].offset == 0 && t.fields[1].offset == 4 && t.fields[2].offset == 8 && t.fields[3].offset == 16);
        TEST_REQUIRE(t.size == 24 && t.alignment == 8);
        // the register form is a register for every field
        TEST_REQUIRE(t.slots == 4);
        TEST_REQUIRE(t.fields[0].slot == 0 && t.fields[1].slot == 1 && t.fields[2].slot == 2 && t.fields[3].slot == 3);
        TEST_REQUIRE(t.fields[3].type == Type::Double);
    }
    {
        // v at 0 (12), flag at 12 (1), w at 16 (8, 4 aligned), size 24, aligned to 4
        const auto& t = find("Vectors");
        TEST_REQUIRE(t.fields[0].offset == 0 && t.fields[1].offset == 12 && t.fields[2].offset == 16);
        TEST_REQUIRE(t.size == 24 && t.alignment == 4);
        TEST_REQUIRE(t.slots == 3);
    }
    {
        const auto& t = find("Text");
        const auto string_size = static_cast<uint32_t>(sizeof(StringRef));
        const auto string_align = static_cast<uint32_t>(alignof(StringRef));
        TEST_REQUIRE(t.fields[0].offset == 0);
        TEST_REQUIRE(t.fields[1].offset == string_size);
        TEST_REQUIRE(t.alignment == string_align);
        TEST_REQUIRE(t.size == (string_size + 4 + string_align - 1) / string_align * string_align);
    }
    {
        // a struct in a struct: m at 0 (24, aligned to 8), tail at 24, size 32. Registers: 4 + 1
        const auto& t = find("Outer");
        const auto& mixed = find("Mixed");
        TEST_REQUIRE(t.fields[0].type == Type::Struct && &s.program.structs[t.fields[0].struct_index] == &mixed);
        TEST_REQUIRE(t.fields[0].offset == 0 && t.fields[1].offset == 24);
        TEST_REQUIRE(t.size == 32 && t.alignment == 8);
        TEST_REQUIRE(t.slots == 5 && t.fields[1].slot == 4);
    }
    {
        // b at 0, m at 4 (36), n at 40 (16): size 56. A mat3 has 3 registers and a mat2 has 2.
        const auto& t = find("Matrices");
        TEST_REQUIRE(t.fields[0].offset == 0 && t.fields[1].offset == 4 && t.fields[2].offset == 40);
        TEST_REQUIRE(t.size == 56 && t.alignment == 4);
        TEST_REQUIRE(t.slots == 1 + 3 + 2);
        TEST_REQUIRE(t.fields[1].slot == 1 && t.fields[2].slot == 4);
    }
    {
        const auto& t = find("Single");
        TEST_REQUIRE(t.size == 1 && t.alignment == 1 && t.slots == 1);
    }

    // a struct has at least one field
    TEST_REQUIRE(Contains(CompileError("struct Empty end\nfunction f() end"), "the struct 'Empty' has no fields"));
}

void unit_test_compile_struct_include()
{
    TEST_CASE(test::Type::Feature)

    // The structs of an included script are the structs of the script that includes it, and the other way around
    // the included script's functions can use them.
    const auto loader = [](const std::string& path, std::string* text) {
        if (path == "shapes")
        {
            *text = "struct Size\n float w = 1.0\n float h = 2.0\nend\n"
                    "function area(Size s) : float return s.w * s.h end\n";
            return true;
        }
        if (path == "clash")
        {
            *text = "struct Size int n end\n";
            return true;
        }
        return false;
    };
    Script s(R"(
        include('shapes')
        struct Box
            Size size
            float depth = 3.0
        end
        Box box
        function volume() : float return area(box.size) * box.depth end
        function make() : float
            Box b = { size = { w = 4.0 } }
            return area(b.size) + b.depth
        end
    )", loader);
    TEST_REQUIRE(s.Call("volume").f == 1.0f * 2.0f * 3.0f);
    TEST_REQUIRE(s.Call("make").f == 4.0f * 2.0f + 3.0f);
    TEST_REQUIRE(s.program.structs.size() == 2);

    // the same name in two scripts is an error that says where
    const auto error = CompileError("include('shapes')\ninclude('clash')\nfunction f() end", loader);
    TEST_REQUIRE(Contains(error, "'Size' is already the name of a struct"));
    TEST_REQUIRE(Contains(error, "clash"));
}

void unit_test_compile_struct_errors()
{
    TEST_CASE(test::Type::Feature)

    const auto error = [](const std::string& source) { return CompileError(source); };
    const std::string point = "struct Point\n float x\n float y\nend\n";

    // the declaration
    TEST_REQUIRE(Contains(error("struct S float x float x end"), "the field 'x' is declared twice in 'S'"));
    TEST_REQUIRE(Contains(error("struct S Nothing n end"), "unknown type 'Nothing'"));
    TEST_REQUIRE(Contains(error("struct S float x end\nstruct S int y end"), "'S' is already the name of a struct"));
    TEST_REQUIRE(Contains(error("struct A B b end\nstruct B A a end"), "the struct 'A' contains itself"));
    TEST_REQUIRE(Contains(error("struct A A a end"), "the struct 'A' contains itself"));
    TEST_REQUIRE(Contains(error("struct S NodeRef n end"), "the field 'n' cannot hold NodeRef"));
    TEST_REQUIRE(Contains(error("struct P float x end\nfunction P() end"), "'P' is the name of a struct"));
    TEST_REQUIRE(Contains(error("struct P float x end\nint P"), "'P' is the name of a struct"));
    TEST_REQUIRE(Contains(error("struct P float x end\nfunction f() int P = 1 end"), "'P' is the name of a struct"));
    TEST_REQUIRE(Contains(error("struct Q float x end\nstruct P Q q = { x = 1.0 } end"), "is a struct, it has the defaults of the struct"));
    // the defaults must be constants of the type of the field
    TEST_REQUIRE(Contains(error("float g\nstruct P float x = g end\nfunction f() end"), "the default value of 'x' must be a constant"));
    TEST_REQUIRE(Contains(error("struct P float x = nothing end\nfunction f() end"), "unknown name 'nothing'"));
    TEST_REQUIRE(Contains(error("struct P float x = 'text' end\nfunction f() end"), "the default value of 'x' must be float but it is string"));
    TEST_REQUIRE(Contains(error("struct P float x = math.sqrt(4.0) end\nfunction f() end"), "the default value of 'x' must be a constant"));
    TEST_REQUIRE(CompileError("struct P float x = 1.0 + 2.0 * 3.0 int n = -4 vec2 v = vec2(1.0, 2.0) bool b = true end\nfunction f() end").empty());

    // how a struct is used
    TEST_REQUIRE(Contains(error(point + "function f() Point p p.z = 1.0 end"), "the struct 'Point' has no field 'z' (the fields are: x, y)"));
    TEST_REQUIRE(Contains(error(point + "function f() : float Point p return p.z end"), "the struct 'Point' has no field 'z' (the fields are: x, y)"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p = { z = 1.0 } end"), "the struct 'Point' has no field 'z' (the fields are: x, y)"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p = { x = 1.0, x = 2.0 } end"), "the field 'x' is given twice"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p = { x = 'a' } end"), "the value of the field 'x' must be float but it is string"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p p.x = 'a' end"), "the value assigned to 'x' must be float but it is string"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p p.x.y = 1.0 end"), "the type 'float' has no field 'y'"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p float x = p end"), "the value of 'x' must be float but it is Point"));
    TEST_REQUIRE(Contains(error(point + "function f() float x = 1.0 Point p = x end"), "the value of 'p' must be Point but it is float"));
    TEST_REQUIRE(Contains(error(point + "struct Other float x end\nfunction f() Point p Other o = p end"), "must be Other but it is Point"));
    TEST_REQUIRE(Contains(error(point + "function f() : bool Point a Point b return a == b end"), "the operator '==' cannot be used with Point and Point"));
    TEST_REQUIRE(Contains(error(point + "function f() Point a Point b a = a + b end"), "the operator '+' cannot be used with Point and Point"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p float x = float(p) end"), "cannot convert Point to float"));
    TEST_REQUIRE(Contains(error(point + "function f() Point p if p then end end"), "the condition must be a bool but it is Point"));
    TEST_REQUIRE(Contains(error(point + "function f() : Point return nil end"), "must be Point but it is nil"));
    // a literal needs to know the type
    TEST_REQUIRE(Contains(error(point + "function f() : float return { x = 1.0 }.x end"), "cannot tell the type of this '{ ... }'"));
    // a struct cannot be an exported function's parameter or result yet
    TEST_REQUIRE(Contains(error(point + "export function f(Point p) end"), "an exported function cannot take a struct yet"));
    TEST_REQUIRE(Contains(error(point + "export function f() : Point Point p return p end"), "an exported function cannot return a struct yet"));

    // the size as a value
    std::string big = "struct Big\n";
    for (int i=0; i<32; ++i)
        big += "float f" + std::to_string(i) + "\n";
    big += "end\n";
    TEST_REQUIRE(CompileError(big + "function f() : float Big b return b.f31 end").empty());
    std::string bigger = "struct Bigger\n";
    for (int i=0; i<33; ++i)
        bigger += "float f" + std::to_string(i) + "\n";
    bigger += "end\n";
    TEST_REQUIRE(Contains(error(bigger + "function f() Bigger b end"), "the struct 'Bigger' takes 33 slots as a value, the most is 32"));
    TEST_REQUIRE(Contains(error(bigger + "function f(Bigger b) end"), "takes 33 slots as a value, the most is 32"));
    TEST_REQUIRE(Contains(error(bigger + "function f() : Bigger Bigger b return b end"), "takes 33 slots as a value, the most is 32"));
    TEST_REQUIRE(Contains(error(bigger + "Bigger b"), "takes 33 slots as a value, the most is 32"));
    TEST_REQUIRE(CompileError(bigger + "function f() end").empty());
    // a matrix and a nested struct count with all their slots
    TEST_REQUIRE(CompileError("struct M mat4 a mat4 b mat4 c mat4 d mat4 e mat4 f mat4 g mat4 h end\nfunction f() M m end").empty());
    TEST_REQUIRE(Contains(error("struct M mat4 a mat4 b mat4 c mat4 d mat4 e mat4 f mat4 g mat4 h float x end\nfunction f() M m end"), "takes 33 slots"));
}

void unit_test_compile_object_literals()
{
    TEST_CASE(test::Type::Feature)

    // { name = value, ... } makes an object of the host and sets the fields. Bar has the fields x
    // and text (writable) and number (read only, 7 when the object is made). Its x is 0 and its text is empty.
    ObjScript s(R"(
        function explicit_type() : float
            Bar b = Bar{ x = 2.5, text = 'hi' }
            return b.x
        end
        function explicit_text() : bool
            Bar b = Bar{ x = 2.5, text = 'hi' }
            return b.text == 'hi'
        end
        function declared() : float
            Bar b = { x = 4.0 }
            return b.x
        end
        function not_given() : float
            Bar b = Bar{ text = 'x' }
            return b.x + float(b.number)
        end
        function empty() : float
            Bar b = {}
            return b.x + float(b.number)
        end
        function empty_explicit() : float
            Bar b = Bar{}
            return b:Sum()
        end
        function pass_owned(Bar b) : float
            b.x = b.x + 1.0
            return b.x
        end
        function in_call() : float
            return pass_owned({ x = 1.5 })
        end
        function in_call_explicit() : float
            return pass_owned(Bar{ x = 2.0 })
        end
        function in_native(float v) : float
            return UseBar({ x = v * 3.0 })
        end
        function values_are_expressions(float v, int n) : float
            Bar b = { x = v * 2.0 + float(n), text = 'n' .. tostring(n) }
            return b.x
        end
        function order(float v) : float
            Bar b = { text = 'a', x = v }
            return b.x
        end
        function trailing_comma() : float
            Bar b = {
                x = 3.0,
                text = 'multi',
            }
            return b.x
        end
        function assigned() : float
            Bar b = Bar()
            b.x = 7.0
            b = { x = b.x + 1.0 }
            return b.x
        end
        function reassigned_reads_old(float v) : float
            Bar b = { x = v }
            b = { x = b.x * 2.0, text = 'again' }
            return b.x
        end
        function two() : float
            Bar a = { x = 1.0 }
            Bar b = { x = 2.0 }
            return a.x * 10.0 + b.x
        end
        function loop() : float
            float total = 0.0
            for int i = 0, 3 do
                Bar b = { x = float(i) }
                total = total + UseBar(b)
            end
            return total
        end
        function nested_args() : float
            return pass_owned({ x = pass_owned({ x = 1.0 }) })
        end
    )");
    TEST_REQUIRE(s.Call("explicit_type").f == 2.5f);
    TEST_REQUIRE(s.Call("explicit_text").i == 1);
    TEST_REQUIRE(s.Call("declared").f == 4.0f);
    TEST_REQUIRE(s.Call("not_given").f == 7.0f);
    TEST_REQUIRE(s.Call("empty").f == 7.0f);
    TEST_REQUIRE(s.Call("empty_explicit").f == 7.0f);
    TEST_REQUIRE(s.Call("in_call").f == 2.5f);
    TEST_REQUIRE(s.Call("in_call_explicit").f == 3.0f);
    TEST_REQUIRE(s.Call("in_native", {F(2.0f)}).f == 12.0f);
    TEST_REQUIRE(s.Call("values_are_expressions", {F(1.5f), I(4)}).f == 7.0f);
    TEST_REQUIRE(s.Call("order", {F(5.0f)}).f == 5.0f);
    TEST_REQUIRE(s.Call("trailing_comma").f == 3.0f);
    TEST_REQUIRE(s.Call("assigned").f == 8.0f);
    TEST_REQUIRE(s.Call("reassigned_reads_old", {F(3.0f)}).f == 6.0f);
    TEST_REQUIRE(s.Call("two").f == 12.0f);
    TEST_REQUIRE(s.Call("loop").f == (0.0f + 1.0f + 2.0f + 3.0f) * 2.0f);
    TEST_REQUIRE(s.Call("nested_args").f == 3.0f);

    // the mistakes are found when the script is compiled
    const auto error = [](const std::string& body) {
        return ObjectError("function f() : float\n" + body + "\n return 0.0 end");
    };
    TEST_REQUIRE(Contains(error("Bar b = { y = 1.0 }"), "the type 'Bar' has no field 'y' (the fields are: x, text, number)"));
    TEST_REQUIRE(Contains(error("Bar b = Bar{ y = 1.0 }"), "the type 'Bar' has no field 'y'"));
    TEST_REQUIRE(Contains(error("Bar b = { number = 1 }"), "the field 'number' of 'Bar' is read-only"));
    TEST_REQUIRE(Contains(error("Bar b = { x = 1.0, x = 2.0 }"), "the field 'x' is given twice"));
    TEST_REQUIRE(Contains(error("Bar b = { x = 'text' }"), "the value of the field 'x'"));
    TEST_REQUIRE(Contains(error("Bar b = { text = 1.0 }"), "the value of the field 'text'"));
    TEST_REQUIRE(Contains(error("Bar b = Nothing{ x = 1.0 }"), "unknown type 'Nothing'"));
    TEST_REQUIRE(Contains(error("Bar b = Foo{ value = 1 }"), "'Foo' objects cannot be made by a script"));
    TEST_REQUIRE(Contains(error("Bar b = FooRef{ value = 1 }"), "'FooRef' objects cannot be made by a script"));
    TEST_REQUIRE(Contains(error("FooRef f = { value = 1 }"), "this '{ ... }' makes a value but FooRef is needed here"));
    TEST_REQUIRE(Contains(error("Pair p = { }"), "'Pair' is made with arguments, '{ ... }' cannot make it"));
    TEST_REQUIRE(Contains(error("Pair p = Pair{ }"), "'Pair' is made with arguments"));
    TEST_REQUIRE(Contains(error("float x = { x = 1.0 }"), "this '{ ... }' makes an object but float is needed here"));
    TEST_REQUIRE(Contains(error("Bar b = Bar{ x = 1.0 }\n FooRef f = b"), "Foo"));
    // a type that is not Bar
    TEST_REQUIRE(Contains(error("FooRef f = Bar{ x = 1.0 }"), "Foo"));
    // without a type there is nothing to tell what to make
    TEST_REQUIRE(Contains(error("float y = 1.0\n y = { x = 1.0 }.x"), "cannot tell the type of this '{ ... }'"));
}

void unit_test_compile_object_types()
{
    TEST_CASE(test::Type::Feature)

    for (auto& foo : g_foos)
        foo = Foo();
    g_foos[0].value = 10;
    g_foos[1].value = 20;
    g_foos[2].value = 30;
    g_foos[0].next = &g_foos[1];
    g_foos[0].name = "first";

    ObjScript s(R"(
        FooRef saved
        FooRef other
        function value_of(FooRef f) : int return f:GetValue() end
        function next_value(FooRef f) : int
            FooRef n = f:GetNext()
            if n == nil then return -1 end
            return n:GetValue()
        end
        function is_nil(FooRef f) : bool return f == nil end
        function is_nil_rev(FooRef f) : bool return nil == f end
        function not_nil(FooRef f) : bool return f ~= nil end
        function nil_local() : bool
            FooRef f = nil
            return f == nil
        end
        function find_value(unsigned i) : int
            FooRef f = FindFoo(i)
            if f == nil then return -100 end
            return f:GetValue()
        end
        function same(FooRef a, FooRef b) : bool return a == b end
        function differ(FooRef a, FooRef b) : bool return a ~= b end
        function set_value(FooRef f, int v) f.value = v end
        function get_value(FooRef f) : int return f.value end
        function pass_nil() : int return ReadFoo(nil) end
        function name_of(FooRef f) : string return f:GetName() end

        function save(FooRef f) saved = f end
        function save_other(FooRef f) other = f end
        function save_nil() saved = nil end
        function saved_value() : int
            if saved == nil then return -1 end
            return saved:GetValue()
        end
        function other_value() : int
            if other == nil then return -1 end
            return other:GetValue()
        end
        function saved_is_nil() : bool return saved == nil end
        function saved_is_other() : bool return saved == other end
        function saved_chain() : int return saved:GetValue() end
        function weak_param(FooRef r) : int
            if r == nil then return -1 end
            return r:GetValue()
        end
        function call_weak(FooRef f) : int return weak_param(f) end
        function weak_clear() saved = nil end

        function make_bar() : float
            Bar b = Bar()
            b.x = 2.5
            b.text = 'hi'
            return b.x + float(b.number) + float(b.text:len())
        end
        function make_many(int n) : float
            float total = 0.0
            for int i = 1, n do
                Bar b = Bar()
                b.x = float(i)
                total = total + b:Sum()
            end
            return total
        end
        function use_bar() : float
            Bar b = Bar()
            b.x = 4.0
            return UseBar(b)
        end
        function bar_method() : float
            Bar b = Bar()
            b.x = 1.0
            return b:Sum()
        end
        function pair() : string
            Pair p = Pair(1.5, 2.5, 'lbl')
            return p.label .. tostring(p.a + p.b)
        end
        function plain() : float
            Plain p = Plain(3.0)
            Plain q = Plain(4.0)
            return p:Get() + q:Get()
        end
        function make_nothing() : int return 1 end
        function sum_list(unsigned n) : int
            int total = 0
            for FooRef f in MakeFooList(n) do total = total + f:GetValue() end
            return total
        end
        function count_loop(unsigned n) : int
            int times = 0
            for FooRef f in MakeFooList(n) do times = times + 1 end
            return times
        end
        function first_two() : int
            int total = 0
            for FooRef f in MakeFooList(3) do
                if total >= 30 then break end
                total = total + f:GetValue()
            end
            return total
        end
        function nested() : int
            int pairs = 0
            for FooRef a in MakeFooList(3) do
                for FooRef b in MakeFooList(2) do pairs = pairs + 1 end
            end
            return pairs
        end
        function skip_middle() : int
            int total = 0
            for FooRef f in MakeFooList(3) do
                if f:GetValue() == 20 then continue end
                total = total + f:GetValue()
            end
            return total
        end
        function continue_inner() : int
            int total = 0
            for FooRef a in MakeFooList(3) do
                for FooRef b in MakeFooList(3) do
                    if b:GetValue() == 20 then continue end
                    total = total + 1
                end
                total = total + 100
            end
            return total
        end
        function bar_add() : float
            Bar b = Bar()
            b.x = 1.5
            b.x += 2.0
            b.x *= 2.0
            return b.x
        end
        function with_local() : int
            FooList list = MakeFooList(2)
            int total = 0
            for FooRef f in list do total = total + f:GetValue() end
            for FooRef f in list do total = total + f:GetValue() end
            return total
        end
        function same_loop_var_twice() : int
            int total = 0
            for FooRef f in MakeFooList(1) do total = total + 1 end
            for FooRef f in MakeFooList(2) do total = total + 10 end
            return total
        end
        function sum_bag(bool there) : int
            int total = 0
            for int x in TheBag(there) do total = total + x end
            return total
        end
        function index_of_elements() : int
            int total = 0
            int i = 0
            for int x in TheBag(true) do
                total = total + x * (i + 1)
                i = i + 1
            end
            return total
        end
        function elements_as_objects() : int
            int total = 0
            for FooRef f in MakeFooList(3) do
                FooRef ref = f
                total = total + ref:GetValue()
            end
            return total
        end
        function field_of_arg(FooRef f) : int return f.readonly end
        function return_owned() : float
            Bar b = give_bar()
            return b.x
        end
        function give_bar() : Bar
            Bar b = Bar()
            b.x = 9.0
            return b
        end
        function pass_owned(Bar b) : float
            b.x = b.x + 1.0
            return b.x
        end
        function owned_roundtrip() : float
            Bar b = Bar()
            b.x = 1.0
            return pass_owned(b) + b.x
        end
    )");

    // borrowed objects
    TEST_REQUIRE(s.Call("value_of", {Borrowed(&g_foos[1])}).i == 20);
    TEST_REQUIRE(s.Call("next_value", {Borrowed(&g_foos[0])}).i == 20);
    TEST_REQUIRE(s.Call("next_value", {Borrowed(&g_foos[1])}).i == -1);
    TEST_REQUIRE(s.Call("is_nil", {O(nullptr)}).i == 1);
    TEST_REQUIRE(s.Call("is_nil", {Borrowed(&g_foos[0])}).i == 0);
    TEST_REQUIRE(s.Call("is_nil_rev", {O(nullptr)}).i == 1);
    TEST_REQUIRE(s.Call("not_nil", {Borrowed(&g_foos[0])}).i == 1);
    TEST_REQUIRE(s.Call("not_nil", {O(nullptr)}).i == 0);
    TEST_REQUIRE(s.Call("nil_local").i == 1);
    TEST_REQUIRE(s.Call("find_value", {U(2)}).i == 30);
    TEST_REQUIRE(s.Call("find_value", {U(3)}).i == -100);
    TEST_REQUIRE(s.Call("same", {Borrowed(&g_foos[0]), Borrowed(&g_foos[0])}).i == 1);
    TEST_REQUIRE(s.Call("same", {Borrowed(&g_foos[0]), Borrowed(&g_foos[1])}).i == 0);
    TEST_REQUIRE(s.Call("same", {O(nullptr), O(nullptr)}).i == 1);
    // pointers that only differ in the upper half are different objects
    // (a 32 bit target, WASM, doesn't have an upper half)
#if INTPTR_MAX == INT64_MAX
    TEST_REQUIRE(s.Call("same", {O(reinterpret_cast<void*>(0x100000010ull)), O(reinterpret_cast<void*>(0x200000010ull))}).i == 0);
    TEST_REQUIRE(s.Call("differ", {O(reinterpret_cast<void*>(0x100000010ull)), O(reinterpret_cast<void*>(0x200000010ull))}).i == 1);
    TEST_REQUIRE(s.Call("differ", {O(reinterpret_cast<void*>(0x100000010ull)), O(reinterpret_cast<void*>(0x100000010ull))}).i == 0);
#endif
    // a field with a setter
    s.Call("set_value", {Borrowed(&g_foos[2]), I(31)});
    TEST_REQUIRE(s.Call("get_value", {Borrowed(&g_foos[2])}).i == 31);
    s.Call("set_value", {Borrowed(&g_foos[2]), I(30)});
    TEST_REQUIRE(s.Call("pass_nil").i == -1);
    {
        const auto name = s.Call("name_of", {Borrowed(&g_foos[0])});
        TEST_REQUIRE(std::string(name.s.data, name.s.size) == "first");
    }

    // a weak reference to an object
    TEST_REQUIRE(s.Call("saved_is_nil").i == 1);
    TEST_REQUIRE(s.Call("saved_value").i == -1);
    s.Call("save", {Borrowed(&g_foos[1])});
    TEST_REQUIRE(s.Call("saved_is_nil").i == 0);
    TEST_REQUIRE(s.Call("saved_value").i == 20);
    TEST_REQUIRE(s.Call("saved_chain").i == 20);
    g_foos[1].value = 21;
    TEST_REQUIRE(s.Call("saved_value").i == 21);
    TEST_REQUIRE(s.Call("call_weak", {Borrowed(&g_foos[2])}).i == 30);
    TEST_REQUIRE(s.Call("call_weak", {O(nullptr)}).i == -1);
    s.Call("save_other", {Borrowed(&g_foos[2])});
    TEST_REQUIRE(s.Call("saved_is_other").i == 0);
    // nothing is dead so nothing is cleared
    TEST_REQUIRE(s.vm.ClearDeadReferences() == 0);
    TEST_REQUIRE(s.Call("saved_value").i == 21);
    // the object is gone: only the references to it are cleared
    g_foos[1].dead = true;
    TEST_REQUIRE(s.vm.ClearDeadReferences() == 1);
    TEST_REQUIRE(s.Call("saved_is_nil").i == 1);
    TEST_REQUIRE(s.Call("saved_value").i == -1);
    TEST_REQUIRE(s.Call("other_value").i == 30);
    TEST_REQUIRE(s.vm.ClearDeadReferences() == 0);
    // the same object can be referenced again, and the reference can be dropped
    g_foos[1].dead = false;
    s.Call("save", {Borrowed(&g_foos[1])});
    TEST_REQUIRE(s.Call("saved_value").i == 21);
    s.Call("weak_clear");
    TEST_REQUIRE(s.Call("saved_is_nil").i == 1);
    s.Call("save", {Borrowed(&g_foos[0])});
    s.Call("save_nil");
    TEST_REQUIRE(s.Call("saved_is_nil").i == 1);

    // objects that the script makes. They are destroyed when the memory of the
    // call is released, which is when the next call begins.
    TEST_REQUIRE(Bar::live == 0);
    TEST_REQUIRE(s.Call("make_bar").f == 2.5f + 7.0f + 2.0f);
    TEST_REQUIRE(Bar::live == 1);
    s.Call("make_nothing");
    TEST_REQUIRE(Bar::live == 0);
    {
        float expected = 0.0f;
        for (int i=1; i<=1000; ++i)
            expected += static_cast<float>(i) + 7.0f;
        TEST_REQUIRE(s.Call("make_many", {I(1000)}).f == expected);
        TEST_REQUIRE(Bar::live == 1000);
    }
    s.Call("make_nothing");
    TEST_REQUIRE(Bar::live == 0);
    TEST_REQUIRE(s.Call("use_bar").f == 8.0f);
    TEST_REQUIRE(s.Call("bar_method").f == 8.0f);
    // (the function gets a copy: the object of the caller keeps its value)
    TEST_REQUIRE(s.Call("owned_roundtrip").f == 2.0f + 1.0f);
    TEST_REQUIRE(s.Call("return_owned").f == 9.0f);
    s.Call("make_nothing");
    TEST_REQUIRE(Bar::live == 0);
    {
        const auto text = s.Call("pair");
        TEST_REQUIRE(std::string(text.s.data, text.s.size) == "lbl4.0");
    }
    TEST_REQUIRE(s.Call("plain").f == 7.0f);

    // lists made by the host (returned by value) and the loop over them
    g_foos[0].value = 10;
    g_foos[1].value = 20;
    g_foos[2].value = 30;
    TEST_REQUIRE(FooList::live == 0);
    TEST_REQUIRE(s.Call("sum_list", {U(3)}).i == 60);
    TEST_REQUIRE(s.Call("sum_list", {U(2)}).i == 30);
    TEST_REQUIRE(s.Call("sum_list", {U(1)}).i == 10);
    // an empty list has no iterations
    TEST_REQUIRE(s.Call("sum_list", {U(0)}).i == 0);
    TEST_REQUIRE(s.Call("count_loop", {U(0)}).i == 0);
    TEST_REQUIRE(s.Call("count_loop", {U(3)}).i == 3);
    TEST_REQUIRE(s.Call("first_two").i == 30);
    TEST_REQUIRE(s.Call("nested").i == 6);
    // continue goes to the next element and the loop still ends
    TEST_REQUIRE(s.Call("skip_middle").i == 40);
    TEST_REQUIRE(s.Call("continue_inner").i == 306);
    // compound assignment on the field of an object
    TEST_REQUIRE(s.Call("bar_add").f == 7.0f);
    TEST_REQUIRE(s.Call("with_local").i == 60);
    TEST_REQUIRE(s.Call("same_loop_var_twice").i == 21);
    TEST_REQUIRE(s.Call("sum_bag", {B(true)}).i == 12);
    TEST_REQUIRE(s.Call("index_of_elements").i == 3 * 1 + 4 * 2 + 5 * 3);
    TEST_REQUIRE(s.Call("elements_as_objects").i == 60);
    // the lists made by a call are destroyed with the memory of the next
    TEST_REQUIRE(FooList::live >= 1);
    s.Call("make_nothing");
    TEST_REQUIRE(FooList::live == 0);

    // the field that has no setter
    TEST_REQUIRE(s.Call("field_of_arg", {Borrowed(&g_foos[2])}).i == 30);

    // the errors of the host's types
    const auto expect = [](const std::string& source, const std::string& message) {
        const auto error = ObjectError(source);
        if (error.find(message) == std::string::npos)
            std::fprintf(stderr, "expected '%s' got '%s'\nsource:\n%s\n", message.c_str(), error.c_str(), source.c_str());
        TEST_REQUIRE(error.find(message) != std::string::npos);
    };
    // references to the objects of the engine
    // (the reference can be kept in a script variable, the object cannot be a value)
    TEST_REQUIRE(ObjectError("FooRef f").empty());
    TEST_REQUIRE(ObjectError("QuxRef q").empty());
    expect("Foo f", "'Foo' objects belong to the engine and are not values, use FooRef");
    expect("function f(Foo f) end", "'Foo' objects belong to the engine and are not values, use FooRef");
    expect("function f() FooRef x = Foo() end", "'Foo' objects belong to the engine, a script cannot make one");
    expect("function f() FooRef x = FooRef() end", "'FooRef' cannot be made by a script");
    expect("function f(FooRef a) : bool return a == 1 end", "the operator '==' cannot be used with FooRef and int");
    expect("function f(FooRef a, Bar b) : bool return a == b end", "the operator '==' cannot be used with FooRef and Bar");
    expect("function f(FooRef a) : bool return a < a end", "the operator '<' cannot be used with FooRef and FooRef");
    expect("function f(FooRef a) : int return a.nothing end", "the type 'FooRef' has no field 'nothing'");
    expect("function f() : int return nil:GetValue() end", "nil has no methods");
    expect("function f() : int return nil.x end", "nil has no fields");
    expect("function f(FooRef a) a:Nothing() end", "the type 'FooRef' has no method 'Nothing'");
    expect("function f(FooRef a) a.readonly = 1 end", "the field 'readonly' of 'FooRef' is read-only");
    expect("function f() int x = nil end", "the value of 'x' must be int but it is nil");
    expect("function f() FooRef x = 5 end", "the value of 'x' must be FooRef but it is int");
    // owned
    expect("Bar b", "a script variable of the type 'Bar' needs a value");
    // (a class that cannot be copied can't be kept)
    expect("FooList l = FooList()", "a script variable cannot hold a FooList");
    expect("function f() Bar b = nil end", "the value of 'b' must be Bar but it is nil");
    expect("function f(Bar b) : bool return b == nil end", "the operator '==' cannot be used with Bar and nil");
    expect("function f() Bar b = Bar(1.0) end", "'Bar.new' takes 0 arguments but 1 is given");
    expect("function f() Pair p = Pair(1.0, 2.0) end", "'Pair.new' takes 3 arguments but 2 are given");
    expect("function f() Pair p = Pair(1, 2.0, 'x') end", "argument 1 of 'Pair.new' must be float but it is int");
    expect("function f() Bar b = Bar()\n b.x = 1 end", "the value assigned to 'x' must be float but it is int");
    expect("function f() Bar b = Bar()\n b.number = 1 end", "the field 'number' of 'Bar' is read-only");
    expect("function f() Bar b = Bar()\n b.nothing = 1 end", "the type 'Bar' has no field 'nothing'");
    expect("function f() Bar b = Bar()\n b.text = 5 end", "the value assigned to 'text' must be string but it is int");
    // loops over objects
    expect("function f() for FooRef x in 5 do end end", "a loop goes through an object that has Count() and Get(index), not int");
    expect("function f() for FooRef x in nil do end end", "a loop goes through an object that has Count() and Get(index), not nil");
    expect("function f(FooRef a) for FooRef x in a do end end", "'FooRef' has no Count()");
    expect("function f(HalfRef h) for int x in h do end end", "'HalfRef' has no Get()");
    expect("function f(OddRef o) for int x in o do end end", "'Odd.Count' must take no arguments and return an unsigned to be used in a loop");
    expect("function f(BadGetRef o) for int x in o do end end", "'BadGet.Get' must take an unsigned index and return the element to be used in a loop");
    expect("function f() for int x in MakeFooList(1) do end end", "the elements of the loop must be int but it is FooRef");
    expect("function f() for FooRef x in TheBag(true) do end end", "the elements of the loop must be FooRef but it is int");
    expect("function f() for FooRef x in MakeFooList(1) do x = nil end end", "cannot assign to the loop variable 'x'");
    expect("function f() for FooRef x in MakeFooList(1) do end\n x:GetValue() end", "unknown name 'x'");
    // a reference is a type of its own and nothing else is converted to it
    expect("function f(FooRef r) : int return FooRef(r) end", "'FooRef' cannot be made by a script");
    expect("function f(FooRef r) FooRef x = Bar() end", "the value of 'x' must be FooRef but it is Bar");
    expect("function f(FooRef r) Bar x = r end", "the value of 'x' must be Bar but it is FooRef");
    expect("function f(QuxRef r) FooRef x = r end", "the value of 'x' must be FooRef but it is QuxRef");
    // the natives that take a value take a reference too, the ones that take a reference only take a reference
    TEST_REQUIRE(ObjectError("function f(FooRef r) : int return ReadFooRef(r) end").empty());
    TEST_REQUIRE(ObjectError("function f(FooRef r) : int return ReadFoo(r) + ReadFoo(nil) end").empty());
    expect("function f(Bar b) : int return ReadFoo(b) end", "argument 1 of 'ReadFoo' must be FooRef but it is Bar");
    expect("function f() : int return ReadFooRef(nil) end", "argument 1 of 'ReadFooRef' must be Foo but it is nil");
    TEST_REQUIRE(ObjectError("function f(FooRef r) : bool return r == nil end").empty());
    TEST_REQUIRE(ObjectError("FooRef r\nfunction f(FooRef a) r = a\n r = nil end").empty());
    // host globals
    expect("function f() Primary = nil end", "'Primary' is an object of the host and cannot be assigned to");
    expect("function f(FooRef a) Primary = a end", "'Primary' is an object of the host and cannot be assigned to");
    expect("int Primary", "'Primary' is the name of an object of the host and cannot be used as a name");
    expect("function Primary() end", "'Primary' is the name of an object of the host and cannot be used as a name");
    expect("function f() : int return Primary end", "the returned value must be int but it is FooRef");
    expect("function f() : int return Primary:Nothing() end", "the type 'FooRef' has no method 'Nothing'");
    expect("function f() FooRef x = Primary\n Primary:SetValue(1.5) end", "argument 1 of 'Foo.SetValue' must be int but it is float");
    TEST_REQUIRE(ObjectError("function f() : int return Primary:GetValue() + Secondary:GetValue() end").empty());
    TEST_REQUIRE(ObjectError("function f() : bool return Primary == Secondary end").empty());
    TEST_REQUIRE(ObjectError("FooRef r\nfunction f() r = Primary end").empty());
    // the names of the types are taken
    expect("function Foo() end", "'Foo' is the name of a type and cannot be used as a name");
    expect("int FooRef", "'FooRef' is the name of a type and cannot be used as a name");

    // The host's objects by name. The table is shared by the VMs of the host.
    {
        const char* source = R"(
            function first() : int return Primary:GetValue() end
            function both() : int return Primary:GetValue() * 100 + Secondary:GetValue() end
            function is_set() : bool return Secondary ~= nil end
            function same_object() : bool return Primary == Secondary end
            function via_local() : int
                FooRef f = Primary
                f:SetValue(f:GetValue() + 1)
                return f:GetValue()
            end
            function remember() : bool
                FooRef r = Primary
                return r == Primary
            end
            function pass_along() : int return ReadFoo(Secondary) end
        )";
        ObjScript a(source);
        ObjScript b(source);
        // nothing has been given: all of them are nil
        TEST_REQUIRE(a.Call("is_set").i == 0);
        TEST_REQUIRE(a.Call("pass_along").i == -1);
        TEST_REQUIRE(a.program.registry->GlobalCount() == 2);
        uint32_t primary = 0, secondary = 0;
        TEST_REQUIRE(a.registry.FindGlobal("Primary", &primary));
        TEST_REQUIRE(a.registry.FindGlobal("Secondary", &secondary));
        TEST_REQUIRE(primary != secondary);

        Slot table[2];
        table[primary]   = Borrowed(&g_foos[0]);
        table[secondary] = Borrowed(&g_foos[2]);
        // one table for both VMs
        a.vm.SetHostGlobals(table, 2);
        b.vm.SetHostGlobals(table, 2);
        TEST_REQUIRE(a.Call("first").i == 10);
        TEST_REQUIRE(b.Call("first").i == 10);
        TEST_REQUIRE(a.Call("both").i == 10 * 100 + 30);
        TEST_REQUIRE(a.Call("is_set").i == 1);
        TEST_REQUIRE(a.Call("same_object").i == 0);
        TEST_REQUIRE(a.Call("remember").i == 1);
        TEST_REQUIRE(a.Call("pass_along").i == 30);
        TEST_REQUIRE(a.Call("via_local").i == 11);
        g_foos[0].value = 10;
        // the host changes the table between the calls and the VMs see it
        table[primary] = Borrowed(&g_foos[1]);
        TEST_REQUIRE(a.Call("first").i == g_foos[1].value);
        TEST_REQUIRE(b.Call("first").i == g_foos[1].value);
        table[secondary] = table[primary];
        TEST_REQUIRE(a.Call("same_object").i == 1);
        // back to the default: nil
        a.vm.SetHostGlobals(nullptr, 2);
        TEST_REQUIRE(a.Call("is_set").i == 0);
        TEST_REQUIRE(b.Call("is_set").i == 1);

        // using a host object that isn't set is the same runtime error as any nil
        std::string output;
        uint32_t first = 0;
        TEST_REQUIRE(a.program.FindFunction("first", &first));
        TEST_REQUIRE(Fails(&a.vm, first, {}, &output));
        TEST_REQUIRE(Contains(output, "the object is nil"));
        TEST_REQUIRE(Contains(output, "at first"));
    }

    {
        ObjScript t(R"(
            function sum_bag(bool there) : int
                int total = 0
                for int x in TheBag(there) do total = total + x end
                return total
            end
        )");
        uint32_t sum_bag = 0;
        TEST_REQUIRE(t.program.FindFunction("sum_bag", &sum_bag));
        std::string output;
        // looping over a nil object is the nil error too
        TEST_REQUIRE(Fails(&t.vm, sum_bag, {B(false)}, &output));
        TEST_REQUIRE(Contains(output, "the object is nil"));
        TEST_REQUIRE(!Fails(&t.vm, sum_bag, {B(true)}, &output));
    }

    // Using a nil object is a runtime error that stops the program and shows
    // where it happened.
    {
        ObjScript t(R"(
            function method_of(FooRef f) : int return f:GetValue() end
            function field_of(FooRef f) : int return f.readonly end
            function set_field_of(FooRef f) f.value = 1 end
            function via_ref(FooRef r) : int return r:GetNext():GetValue() end
            function nil_method() : int
                FooRef f = nil
                return f:GetValue()
            end
            function outer() : int return nil_method() end
        )");
        uint32_t method_of = 0, field_of = 0, via_ref = 0, outer = 0, set_field_of = 0;
        TEST_REQUIRE(t.program.FindFunction("set_field_of", &set_field_of));
        TEST_REQUIRE(t.program.FindFunction("method_of", &method_of));
        TEST_REQUIRE(t.program.FindFunction("field_of", &field_of));
        TEST_REQUIRE(t.program.FindFunction("via_ref", &via_ref));
        TEST_REQUIRE(t.program.FindFunction("outer", &outer));
        std::string output;
        TEST_REQUIRE(Fails(&t.vm, method_of, {O(nullptr)}, &output));
        TEST_REQUIRE(Contains(output, "Script error: the object is nil"));
        TEST_REQUIRE(Contains(output, "at method_of"));
        TEST_REQUIRE(Fails(&t.vm, field_of, {O(nullptr)}, &output));
        TEST_REQUIRE(Contains(output, "the object is nil"));
        TEST_REQUIRE(Fails(&t.vm, set_field_of, {O(nullptr)}, &output));
        TEST_REQUIRE(Contains(output, "the object is nil"));
        TEST_REQUIRE(Fails(&t.vm, via_ref, {O(nullptr)}, &output));
        TEST_REQUIRE(Contains(output, "the object is nil"));
        // the call stack is in the message
        TEST_REQUIRE(Fails(&t.vm, outer, {}, &output));
        TEST_REQUIRE(Contains(output, "at nil_method"));
        TEST_REQUIRE(Contains(output, "at outer"));
        // and nothing happens when the object is there
        TEST_REQUIRE(!Fails(&t.vm, method_of, {Borrowed(&g_foos[0])}, &output));
    }

    // The scripts are content and they are wrong sometimes. A script error stops the
    // call of the script, tells where it happened and leaves the engine working.
    // These are not BUG or ASSERT.
    // NOTE: calling a VM again after a script error is undefined (see "Runtime errors" in
    // DESIGN.md), only destroying it is supported. This block does call the VM again
    // after the errors. It works in practice, but it is not guaranteed.
    {
        // (the lines are counted in the text: the first one is line 1)
        const std::string source =
            "int calls = 0\n"                                      // 1
            "function inner(FooRef f) : int\n"                        // 2
            "    calls = calls + 1\n"                              // 3
            "    return f:GetValue()\n"                            // 4
            "end\n"                                                // 5
            "function outer(FooRef f) : int\n"                        // 6
            "    int x = 1\n"                                      // 7
            "    return inner(f) + x\n"                            // 8
            "end\n"                                                // 9
            "function get_calls() : int return calls end\n"        // 10
            "function make_and_fail(FooRef f) : int\n"                // 11
            "    Bar b = Bar()\n"                                  // 12
            "    b.x = 1.0\n"                                      // 13
            "    return f:GetValue()\n"                            // 14
            "end\n"                                                // 15
            "function boom(int n) : int\n"                         // 16
            "    return Boom(n) + 1\n"                             // 17
            "end\n"                                                // 18
            "function narrow(int n) : int return PickNarrow(n) end\n"
            "function narrow_u(unsigned n) : int return PickUnsignedNarrow(n) end\n"
            "function by_ref(FooRef f) : int return ReadFooRef(f) end\n"
            "function recurse(int n) : int return recurse(n + 1) + 1 end\n"
            "function divide(int a, int b) : int return a / b end\n"
            "function grow() : unsigned\n"
            "    string s = 'xxxxxxxxxxxxxxxx'\n"
            "    for int i = 1, 100 do s = s .. s end\n"
            "    return s:len()\n"
            "end\n"
            "function ok() : int return 7 end\n";
        ObjScript t(source, "test.c4");
        const auto find = [&](const char* name) {
            uint32_t index = 0;
            TEST_REQUIRE(t.program.FindFunction(name, &index));
            return index;
        };
        std::string error;

        // the call stack names the script, the functions and the lines
        TEST_REQUIRE(Fails(&t.vm, find("outer"), {O(nullptr)}, &error));
        TEST_REQUIRE(error.rfind("Script error: the object is nil\nScript call stack:", 0) == 0);
        TEST_REQUIRE(Contains(error, "\n  at inner (test.c4:4)"));
        TEST_REQUIRE(Contains(error, "\n  at outer (test.c4:8)"));
        // the script is stopped but it went on until the error and the state is as it was left
        TEST_REQUIRE(CallOrFail(t.vm, find("get_calls")).i == 1);
        // the VM happens to work after the error (not guaranteed, see the note above)
        TEST_REQUIRE(!Fails(&t.vm, find("outer"), {Borrowed(&g_foos[0])}, &error));
        TEST_REQUIRE(CallOrFail(t.vm, find("get_calls")).i == 2);
        TEST_REQUIRE(CallOrFail(t.vm, find("ok")).i == 7);

        // the objects of the failed call are destroyed like the objects of the others
        TEST_REQUIRE(Bar::live == 0);
        TEST_REQUIRE(Fails(&t.vm, find("make_and_fail"), {O(nullptr)}, &error));
        TEST_REQUIRE(Contains(error, "at make_and_fail (test.c4:14)"));
        TEST_REQUIRE(Bar::live == 1);
        TEST_REQUIRE(CallOrFail(t.vm, find("ok")).i == 7);
        TEST_REQUIRE(Bar::live == 0);

        // a native finds the script's arguments unacceptable
        TEST_REQUIRE(Fails(&t.vm, find("boom"), {I(5)}, &error));
        TEST_REQUIRE(Contains(error, "Script error: Boom: boom 5\nScript call stack:\n  at boom (test.c4:17)"));
        TEST_REQUIRE(!Fails(&t.vm, find("narrow"), {I(127)}, &error));
        TEST_REQUIRE(Fails(&t.vm, find("narrow"), {I(300)}, &error));
        TEST_REQUIRE(Contains(error, "PickNarrow: the value 300 is out of range, it must be from -128 to 127"));
        TEST_REQUIRE(Fails(&t.vm, find("narrow"), {I(-129)}, &error));
        TEST_REQUIRE(!Fails(&t.vm, find("narrow_u"), {U(255)}, &error));
        TEST_REQUIRE(Fails(&t.vm, find("narrow_u"), {U(256)}, &error));
        TEST_REQUIRE(Contains(error, "PickUnsignedNarrow: the value 256 is out of range, it must be at most 255"));
        // an object that is passed by reference must be there. A pointer can be nil
        TEST_REQUIRE(Fails(&t.vm, find("by_ref"), {O(nullptr)}, &error));
        TEST_REQUIRE(Contains(error, "ReadFooRef: argument 1 is nil"));
        TEST_REQUIRE(!Fails(&t.vm, find("by_ref"), {Borrowed(&g_foos[0])}, &error));

        // the VM's own limits are the script's errors too
        TEST_REQUIRE(Fails(&t.vm, find("recurse"), {I(0)}, &error));
        TEST_REQUIRE(Contains(error, "call stack overflow") || Contains(error, "stack overflow"));
        TEST_REQUIRE(Contains(error, "at recurse (test.c4:22)"));
        TEST_REQUIRE(Fails(&t.vm, find("divide"), {I(1), I(0)}, &error));
        TEST_REQUIRE(Contains(error, "integer division by zero"));
        TEST_REQUIRE(Fails(&t.vm, find("grow"), {}, &error));
        TEST_REQUIRE(Contains(error, "memory") || Contains(error, "too long"));
        // after all of those the VM is fine
        TEST_REQUIRE(CallOrFail(t.vm, find("ok")).i == 7);
        TEST_REQUIRE(CallOrFail(t.vm, find("divide"), {I(6), I(3)}).i == 2);
    }

    // A VM that has halted on a script error is only destroyed: the objects that the
    // script made before it failed are destroyed with it (calling it again is undefined).
    {
        TEST_REQUIRE(Bar::live == 0);
        {
            ObjScript t(R"(
                function make_and_fail(FooRef f) : int
                    Bar a = Bar()
                    Bar b = Bar()
                    a.x = 1.0
                    string s = 'text' .. tostring(2)
                    return f:GetValue() + int(b.x)
                end
            )", "destroy.c4");
            uint32_t index = 0;
            TEST_REQUIRE(t.program.FindFunction("make_and_fail", &index));
            std::string error;
            TEST_REQUIRE(Fails(&t.vm, index, {O(nullptr)}, &error));
            TEST_REQUIRE(Bar::live == 2);
        }
        TEST_REQUIRE(Bar::live == 0);
    }

    // The script's initializer can fail too. That's an error of the script when it
    // is loaded.
    {
        Registry registry;
        BindMathLibrary(registry);
        BindObjects(registry);
        CompileOptions options;
        options.registry = &registry;
        options.name = "init.c4";
        Program program;
        Error compile_error;
        TEST_REQUIRE(Compile("int x = 1\nint y = Boom(3)\nfunction f() : int return x end", options, &program, &compile_error));
        VM vm(1024, 16);
        std::string error;
        TEST_REQUIRE(vm.Load(&program, &error));
        TEST_REQUIRE(!vm.Initialize(&error));
        TEST_REQUIRE(Contains(error, "Boom: boom 3"));
        TEST_REQUIRE(Contains(error, "init.c4:2"));
    }

    // Too many objects that have a destructor in one call is an error too (the
    // limit protects the host's memory, the destructors can own memory too).
    {
        ObjScript t(R"(
            function many(int n) : int
                int total = 0
                for int i = 1, n do
                    Bar b = Bar()
                    total = total + 1
                end
                return total
            end
        )");
        uint32_t many = 0;
        TEST_REQUIRE(t.program.FindFunction("many", &many));
        std::string output;
        TEST_REQUIRE(!Fails(&t.vm, many, {I(60000)}, &output));
        TEST_REQUIRE(Fails(&t.vm, many, {I(70000)}, &output));
    }
    TEST_REQUIRE(Bar::live >= 0);
}

// --- scripts that call each other (import and export) ---
//
// Every script has a VM of its own. The host compiles the scripts against each
// other's exported functions, then links the imports to the VMs.
struct Part {
    std::unique_ptr<Program> program;
    std::unique_ptr<VM> vm;
};

struct Cluster {
    Registry registry;
    std::map<std::string, std::string> sources;
    std::map<std::string, Part> parts;
    std::string error;

    Cluster()
    {
        BindMathLibrary(registry);
        BindObjects(registry);
    }

    bool Compile(const std::string& name, std::string* message = nullptr)
    {
        CompileOptions options;
        options.registry = &registry;
        options.import_loader = [this](const std::string& module, std::string* source) {
            const auto it = sources.find(module);
            if (it == sources.end())
                return false;
            *source = it->second;
            return true;
        };
        options.loader = options.import_loader;
        options.name = name + ".c4";
        Part part;
        part.program = std::make_unique<Program>();
        Error compile_error;
        if (!script::Compile(sources.at(name), options, part.program.get(), &compile_error))
        {
            if (message)
                *message = compile_error.Format();
            return false;
        }
        part.vm = std::make_unique<VM>(64 * 1024, 256);
        std::string load_error;
        TEST_REQUIRE(part.vm->Load(part.program.get(), &load_error));
        parts[name] = std::move(part);
        return true;
    }

    // Link the imports of the script to the VMs of the others.
    bool Link(const std::string& name, std::string* message = nullptr)
    {
        auto& part = parts.at(name);
        for (uint32_t i=0; i<part.program->externals.size(); ++i)
        {
            const auto& external = part.program->externals[i];
            const auto it = parts.find(external.module);
            std::string link_error;
            if (it == parts.end())
            {
                if (message)
                    *message = "no script " + external.module;
                return false;
            }
            if (!part.vm->LinkExternal(i, it->second.vm.get(), &link_error))
            {
                if (message)
                    *message = link_error;
                return false;
            }
        }
        return true;
    }

    // Compile all of them, link, then initialize.
    void Build(std::initializer_list<const char*> names)
    {
        for (const auto* name : names)
        {
            std::string message;
            if (!Compile(name, &message))
                std::fprintf(stderr, "compile error in '%s': %s\n", name, message.c_str());
            TEST_REQUIRE(parts.count(name));
        }
        for (const auto* name : names)
        {
            std::string message;
            if (!Link(name, &message))
                std::fprintf(stderr, "link error in '%s': %s\n", name, message.c_str());
            TEST_REQUIRE(Link(name));
        }
        for (const auto* name : names)
            parts.at(name).vm->Initialize();
    }

    uint32_t Find(const std::string& name, const std::string& function)
    {
        uint32_t index = 0;
        TEST_REQUIRE(parts.at(name).program->FindFunction(function, &index));
        return index;
    }
    Slot Call(const std::string& name, const std::string& function, std::initializer_list<Slot> args = {})
    { return CallOrFail(*parts.at(name).vm, Find(name, function), args); }
};

void unit_test_compile_import_export()
{
    TEST_CASE(test::Type::Feature)

    for (auto& foo : g_foos)
        foo = Foo();
    g_foos[0].value = 10;

    {
        Cluster c;
        // Alpha and Beta import each other
        c.sources["Beta"] = R"(
            import('Alpha')
            int calls = 0
            string last = ''
            export function Add(int a, int b) : int
                calls = calls + 1
                return a + b
            end
            export function Calls() : int return calls end
            export function Echo(string s) : string
                last = s
                return s .. '!'
            end
            export function Last() : string return last end
            export function Describe(FooRef f, string prefix) : string return prefix .. tostring(f:GetValue()) end
            export function Touch(FooRef f) f:SetValue(f:GetValue() + 1) end
            export function Mixed(float x, double d, unsigned u, bool b, vec2 v) : double
                if not b then return -1.0 end
                return double(x) + d + double(u) + double(v.x) + double(v.y)
            end
            export function Scale(vec2 v, float k) : vec2 return v * k end
            export function Nothing() end
            export function CallAlpha(int n) : int return Alpha.Ping(n) end
            export function MakeBar() : float
                Bar b = Bar()
                b.x = 2.5
                return b.x
            end
            function hidden() : int return 7 end
        )";
        c.sources["Alpha"] = R"(
            import('Beta')
            int mine = 5
            export function Ping(int n) : int return n + 100 end
            function use_add(int a, int b) : int return Beta.Add(a, b) end
            function calls() : int return Beta.Calls() end
            function strings() : string return Beta.Echo('hi') .. Beta.Echo('yo') end
            function last() : string return Beta.Last() end
            function describe(FooRef f) : string return Beta.Describe(f, 'v=') end
            function touch(FooRef f)
                Beta.Touch(f)
                Beta.Touch(f)
            end
            function mixed(bool b) : double return Beta.Mixed(1.5, 0.25, 4, b, vec2(1.0, 2.0)) end
            function scale() : vec2 return Beta.Scale(vec2(1.0, 2.0), 3.0) end
            function nothing() : int
                Beta.Nothing()
                return 1
            end
            function chain(int n) : int return Beta.Add(Beta.Add(n, 1), Beta.Add(n, 2)) end
            function in_loop() : int
                int total = 0
                for int i = 1, 10 do total = total + Beta.Add(i, i) end
                return total
            end
            function cycle(int n) : int return Beta.CallAlpha(n) end
            function mine_value() : int return mine end
            function bar() : float return Beta.MakeBar() end
        )";
        c.Build({"Alpha", "Beta"});

        TEST_REQUIRE(c.Call("Alpha", "use_add", {I(2), I(3)}).i == 5);
        TEST_REQUIRE(c.Call("Alpha", "use_add", {I(-2), I(3)}).i == 1);
        // the state of Beta is in Beta, and Alpha's calls are the same state as Beta's own
        TEST_REQUIRE(c.Call("Alpha", "calls").i == 2);
        TEST_REQUIRE(c.Call("Beta", "Calls").i == 2);
        TEST_REQUIRE(c.Call("Beta", "Add", {I(1), I(1)}).i == 2);
        TEST_REQUIRE(c.Call("Alpha", "calls").i == 3);
        TEST_REQUIRE(c.Call("Alpha", "mine_value").i == 5);
        // the strings that come from the other VM are copied. The second call to
        // Beta begins in Beta's arena again but the first result is not lost.
        TEST_REQUIRE(Text(c.Call("Alpha", "strings")) == "hi!yo!");
        TEST_REQUIRE(Text(c.Call("Alpha", "last")) == "yo");
        // objects of the host and strings as arguments
        TEST_REQUIRE(Text(c.Call("Alpha", "describe", {Borrowed(&g_foos[0])})) == "v=10");
        c.Call("Alpha", "touch", {Borrowed(&g_foos[0])});
        TEST_REQUIRE(g_foos[0].value == 12);
        TEST_REQUIRE(c.Call("Alpha", "mixed", {B(true)}).d == 1.5 + 0.25 + 4.0 + 1.0 + 2.0);
        TEST_REQUIRE(c.Call("Alpha", "mixed", {B(false)}).d == -1.0);
        {
            const auto v = c.Call("Alpha", "scale");
            TEST_REQUIRE(v.v[0] == 3.0f && v.v[1] == 6.0f);
        }
        TEST_REQUIRE(c.Call("Alpha", "nothing").i == 1);
        TEST_REQUIRE(c.Call("Alpha", "chain", {I(10)}).i == (10 + 1) + (10 + 2));
        {
            const auto before = c.Call("Beta", "Calls").i;
            int expected = 0;
            for (int i=1; i<=10; ++i)
                expected += 2 * i;
            TEST_REQUIRE(c.Call("Alpha", "in_loop").i == expected);
            TEST_REQUIRE(c.Call("Beta", "Calls").i == before + 10);
        }
        // calls of the same function share one entry for the import, the others have their own
        {
            const auto& externals = c.parts.at("Alpha").program->externals;
            std::map<std::string, int> counts;
            for (const auto& external : externals)
                ++counts[external.module + "." + external.function];
            for (const auto& pair : counts)
                TEST_REQUIRE(pair.second == 1);
            // Add (used many times), Calls, Echo, Last, Describe, Touch, Mixed, Scale, Nothing, CallAlpha, MakeBar
            TEST_REQUIRE(externals.size() == 11);
        }
        // objects that the other script makes are its own business
        TEST_REQUIRE(c.Call("Alpha", "bar").f == 2.5f);
        // a plain call into the other script from the host works the same
        TEST_REQUIRE(c.Call("Beta", "CallAlpha", {I(1)}).i == 101);

        // the calls in a circle: Alpha is running when Beta calls it
        {
            std::string output;
            auto& alpha = c.parts.at("Alpha");
            const auto cycle = c.Find("Alpha", "cycle");
            TEST_REQUIRE(Fails(alpha.vm.get(), cycle, {I(1)}, &output));
            TEST_REQUIRE(Contains(output, "the imported script is already running"));
            TEST_REQUIRE(Contains(output, "at CallAlpha"));
            TEST_REQUIRE(Contains(output, "at cycle"));
        }
    }

    // The lines of the call stack: a frame is at the line of its call, also when the
    // next statement is on another line, an expression that spans lines is at its
    // operator, and the functions of an included script are in that script.
    {
        Cluster c;
        c.sources["inc"] =
            "function fail(int a) : int\n"                         // 1
            "    return 10 / a\n"                                   // 2
            "end\n";
        c.sources["Main"] =
            "include('inc')\n"                                      // 1
            "function stmt(int a)\n"                                // 2
            "    fail(a)\n"                                         // 3  (a call that is a statement)
            "    int next = 1\n"                                    // 4
            "end\n"                                                 // 5
            "function spans(int a, int b) : int\n"                  // 6
            "    return a /\n"                                      // 7
            "        b\n"                                           // 8
            "end\n";
        std::string message;
        TEST_REQUIRE(c.Compile("Main", &message));
        c.parts.at("Main").vm->Initialize();
        auto* vm = c.parts.at("Main").vm.get();
        std::string error;
        TEST_REQUIRE(Fails(vm, c.Find("Main", "stmt"), {I(0)}, &error));
        TEST_REQUIRE(Contains(error, "integer division by zero"));
        TEST_REQUIRE(Contains(error, "\n  at fail (inc:2)"));
        TEST_REQUIRE(Contains(error, "\n  at stmt (Main.c4:3)"));
        TEST_REQUIRE(Fails(vm, c.Find("Main", "spans"), {I(1), I(0)}, &error));
        TEST_REQUIRE(Contains(error, "\n  at spans (Main.c4:7)"));
    }

    // what compiles, and the errors when it doesn't
    {
        Cluster c;
        c.sources["Beta"] = R"(
            export function Add(int a, int b) : int return a + b end
            export function Obj(FooRef f) : FooRef return f end
            function hidden() : int return 7 end
        )";
        const auto works = [&](const std::string& source) {
            c.sources["Main"] = source;
            std::string error;
            if (!c.Compile("Main", &error))
                std::fprintf(stderr, "'%s': unexpected error '%s'\n", source.c_str(), error.c_str());
            TEST_REQUIRE(c.parts.count("Main"));
            c.parts.erase("Main");
        };
        works("import('Beta')\nfunction f() : int return Beta.Add(1, 2) end");
        works("import('Beta') as B\nfunction f(FooRef x) : FooRef return B.Obj(x) end");
        // the calls can be anywhere that an expression can be
        works("import('Beta')\nfunction f(int a) : bool return Beta.Add(a, 1) > 2 and Beta.Add(a, 2) < 9 end");
    }
    {
        Cluster c;
        c.sources["Beta"] = R"(
            export function Add(int a, int b) : int return a + b end
            export function Obj(FooRef f) : FooRef return f end
            function hidden() : int return 7 end
        )";
        const auto works = [&](const std::string& source) {
            c.sources["Main"] = source;
            std::string error;
            if (!c.Compile("Main", &error))
                std::fprintf(stderr, "'%s': unexpected error '%s'\n", source.c_str(), error.c_str());
            TEST_REQUIRE(c.parts.count("Main"));
            c.parts.erase("Main");
        };
        works("import('Beta')\nfunction f() : int return Beta.Add(1, 2) end");
        works("import('Beta') as B\nfunction f(FooRef x) : FooRef return B.Obj(x) end");
        // the calls can be anywhere that an expression can be
        works("import('Beta')\nfunction f(int a) : bool return Beta.Add(a, 1) > 2 and Beta.Add(a, 2) < 9 end");
    }
    {
        Cluster c;
        c.sources["Beta"] = R"(
            export function Add(int a, int b) : int return a + b end
            export function Obj(FooRef f) : FooRef return f end
            function hidden() : int return 7 end
        )";
        const auto fails = [&](const std::string& source, const std::string& message) {
            c.sources["Main"] = source;
            std::string error;
            const bool ok = c.Compile("Main", &error);
            if (ok || error.find(message) == std::string::npos)
                std::fprintf(stderr, "'%s': expected '%s' got '%s'\n", source.c_str(), message.c_str(), ok ? "no error" : error.c_str());
            TEST_REQUIRE(!ok && error.find(message) != std::string::npos);
            c.parts.erase("Main");
        };
        fails("import('Beta')\nfunction f() : int return Beta.hidden() end", "'hidden' is not an exported function of 'Beta'");
        fails("import('Beta')\nfunction f() : int return Beta.Nothing() end", "'Nothing' is not an exported function of 'Beta'");
        fails("import('Beta')\nfunction f() : int return Beta.Add(1) end", "'Beta.Add' takes 2 arguments but 1 is given");
        fails("import('Beta')\nfunction f() : int return Beta.Add(1, 2, 3) end", "'Beta.Add' takes 2 arguments but 3 are given");
        fails("import('Beta')\nfunction f() : int return Beta.Add(1, 2.5) end", "argument 2 of 'Beta.Add' must be int but it is float");
        fails("import('Beta')\nfunction f() : float return Beta.Add(1, 2) end", "the returned value must be float but it is int");
        fails("import('Beta')\nfunction f(QuxRef q) : FooRef return Beta.Obj(q) end", "argument 1 of 'Beta.Obj' must be FooRef but it is QuxRef");
        fails("import('Beta')\nfunction f() : int return Beta end", "'Beta' is an imported script, call its functions like Beta.Name(...)");
        fails("import('Beta')\nfunction f() : int return Beta.Add end", "'Beta' is an imported script, call its functions like Beta.Add(...)");
        fails("import('Beta')\nfunction f() Beta:Add(1, 2) end", "'Beta' is an imported script, call its functions like Beta.Name(...)");
        fails("import('Beta')\nfunction f() Beta = 5 end", "unknown name 'Beta'");
        fails("import('Beta')\nint Beta", "'Beta' is the name of an imported script and cannot be used as a name");
        fails("import('Beta')\nfunction Beta() end", "'Beta' is the name of an imported script and cannot be used as a name");
        fails("import('Beta')\nfunction f() int Beta = 1 end", "'Beta' is the name of an imported script and cannot be used as a name");
        fails("import('Beta')\nfunction f(int Beta) end", "'Beta' is the name of an imported script and cannot be used as a name");
        fails("import('Beta')\nimport('Beta') as Again", "the script 'Beta' has already been imported as 'Beta'");
        fails("import('Beta')\nimport('Beta2') as Beta", "'Beta' is already the name of an imported script");
        fails("import('Nope')", "cannot load the script of 'Nope' to import it");
        fails("import('Bullet/Player')", "the script 'Bullet/Player' cannot be called by that name, write import('Bullet/Player') as Name");
        fails("import('Beta') as Primary", "'Primary' is the name of an object of the host and cannot be used as a name");
        fails("import('Beta') as Foo", "'Foo' is the name of a type and cannot be used as a name");
        fails("import('Beta') as math", "'math' is the name of a library and cannot be used as a name");
        fails("int x = Beta.Add(1, 2)\nimport('Beta')", "an imported function cannot be called when the variables of the script are initialized");
    }
    {
        Cluster c;
        const auto fails = [&](const std::string& source, const std::string& message) {
            c.sources["Main"] = source;
            std::string error;
            const bool ok = c.Compile("Main", &error);
            if (ok || error.find(message) == std::string::npos)
                std::fprintf(stderr, "'%s': expected '%s' got '%s'\n", source.c_str(), message.c_str(), ok ? "no error" : error.c_str());
            TEST_REQUIRE(!ok && error.find(message) != std::string::npos);
            c.parts.erase("Main");
        };
        // the problems of the declarations of the other script are in the other script
        c.sources["SelfUser"] = "export function f(Self s) end";
        fails("import('SelfUser')", "SelfUser:1:19: an exported function cannot use Self");
        c.sources["Broken"] = "export function f( end";
        fails("import('Broken')", "Broken:1:");
        c.sources["BadType"] = "export function f(Nothing x) end";
        fails("import('BadType')", "BadType:1:19: unknown type 'Nothing'");
        // exported functions of the script itself
        fails("export function f() : Bar return Bar() end", "an exported function cannot return a Bar, the value lives only for the call");
        c.sources["inc"] = "export function g() end";
        fails("include('inc')", "only the functions of the script itself can be exported, not the functions of an included script");
        // exporting is not a way to avoid the other rules
        fails("export function f(int a, int a) end", "the parameter 'a' is declared twice");
        fails("export function f() : int end", "does not return a value on all paths");
    }

    // linking checks that the other script is the one that this one was compiled against
    {
        Cluster c;
        c.sources["Beta"] = "export function Add(int a, int b) : int return a + b end";
        c.sources["Main"] = "import('Beta')\nfunction f() : int return Beta.Add(1, 2) end";
        TEST_REQUIRE(c.Compile("Beta"));
        TEST_REQUIRE(c.Compile("Main"));
        std::string error;
        TEST_REQUIRE(c.Link("Main", &error));
        c.parts.at("Beta").vm->Initialize();
        c.parts.at("Main").vm->Initialize();
        TEST_REQUIRE(c.Call("Main", "f").i == 3);

        // the other script changes after Main was compiled
        const auto relink = [&](const std::string& beta_source, const std::string& message) {
            c.sources["Beta"] = beta_source;
            c.parts.erase("Beta");
            TEST_REQUIRE(c.Compile("Beta"));
            std::string link_error;
            const bool ok = c.Link("Main", &link_error);
            if (ok || link_error.find(message) == std::string::npos)
                std::fprintf(stderr, "expected '%s' got '%s'\n", message.c_str(), ok ? "no error" : link_error.c_str());
            TEST_REQUIRE(!ok && link_error.find(message) != std::string::npos);
        };
        relink("export function Add(int a, float b) : int return a end", "'Beta.Add' has changed");
        relink("export function Add(int a, int b) : float return 1.0 end", "'Beta.Add' has changed");
        relink("export function Add(int a) : int return a end", "'Beta.Add' has changed");
        relink("function Add(int a, int b) : int return a + b end", "'Beta.Add' is not exported by the script");
        relink("export function Other(int a, int b) : int return a + b end", "'Beta.Add' does not exist in the script");
        // the same signature links
        c.sources["Beta"] = "export function Add(int x, int y) : int return x * y end";
        c.parts.erase("Beta");
        TEST_REQUIRE(c.Compile("Beta"));
        TEST_REQUIRE(c.Link("Main", &error));
        c.parts.at("Beta").vm->Initialize();
        TEST_REQUIRE(c.Call("Main", "f").i == 2);
        // a script can't import itself
        c.sources["Self"] = "import('Self')\nexport function f() : int return 1 end\nfunction g() : int return Self.f() end";
        TEST_REQUIRE(c.Compile("Self"));
        TEST_REQUIRE(!c.Link("Self", &error));
        TEST_REQUIRE(Contains(error, "a script cannot import itself"));
    }

    // the class of an object parameter is part of the signature
    {
        Cluster c;
        c.sources["Beta"] = "export function Use(FooRef f) : int return f:GetValue() end";
        c.sources["Main"] = "import('Beta')\nfunction f(FooRef x) : int return Beta.Use(x) end";
        TEST_REQUIRE(c.Compile("Beta"));
        TEST_REQUIRE(c.Compile("Main"));
        std::string error;
        TEST_REQUIRE(c.Link("Main", &error));
        c.sources["Beta"] = "export function Use(QuxRef f) : int return 1 end";
        c.parts.erase("Beta");
        TEST_REQUIRE(c.Compile("Beta"));
        TEST_REQUIRE(!c.Link("Main", &error));
        TEST_REQUIRE(Contains(error, "'Beta.Use' has changed"));
    }

    // a call to a function that has not been linked is a runtime error
    {
        Cluster c;
        c.sources["Beta"] = "export function Add(int a, int b) : int return a + b end";
        c.sources["Main"] = "import('Beta')\nfunction f() : int return Beta.Add(1, 2) end";
        TEST_REQUIRE(c.Compile("Beta"));
        TEST_REQUIRE(c.Compile("Main"));
        c.parts.at("Main").vm->Initialize();
        std::string output;
        auto& main = c.parts.at("Main");
        const auto f = c.Find("Main", "f");
        TEST_REQUIRE(Fails(main.vm.get(), f, {}, &output));
        TEST_REQUIRE(Contains(output, "the imported function has not been linked"));
    }
}

// --- matrices ---
// The natives of the tests that take and return matrices.
glm::mat4 NativeScaleMat4(const glm::mat4& m, float s)
{ return m * s; }
float NativeSpread(float scale, const glm::mat3& m, int k, const glm::mat2& q)
{ return scale * (m[0][0] + m[1][1] + m[2][2]) + static_cast<float>(k) * (q[0][1] + q[1][0]); }
glm::mat3 NativeMat3Of(float v)
{ return glm::mat3(v); }
glm::mat2 NativeFlip(const glm::mat2& m)
{ return glm::transpose(m); }

template<typename M>
constexpr int MatrixSizeOf = std::is_same_v<M, glm::mat2> ? 2 : std::is_same_v<M, glm::mat3> ? 3 : 4;

struct MatScript {
    Registry registry;
    Program program;
    VM vm;

    explicit MatScript(const std::string& source)
      : vm(64 * 1024, 256)
    {
        BindMathLibrary(registry);
        registry.BindMethod<&NativeScaleMat4>("ScaleMat4");
        registry.BindMethod<&NativeSpread>("Spread");
        registry.BindMethod<&NativeMat3Of>("Mat3Of");
        registry.BindMethod<&NativeFlip>("Flip");
        CompileOptions options;
        options.registry = &registry;
        Error error;
        if (!Compile(source, options, &program, &error))
        {
            std::fprintf(stderr, "unexpected compile error: %s\nsource:\n%s\n", error.Format().c_str(), source.c_str());
            TEST_REQUIRE(!"compile failed");
        }
        std::string verify_error;
        if (!vm.Load(&program, &verify_error))
        {
            std::fprintf(stderr, "the program doesn't load: %s\n%s\n", verify_error.c_str(), Disassemble(program).c_str());
            TEST_REQUIRE(!"load failed");
        }
        vm.Initialize();
    }

    // Call with the slots of the arguments, get the slots of the result.
    std::vector<Slot> Call(const std::string& name, const std::vector<Slot>& args, size_t results = 1)
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        std::vector<Slot> out(results);
        std::string error;
        if (!vm.Call(index, args.data(), args.size(), out.data(), &error))
        {
            std::fprintf(stderr, "unexpected error: %s\n", error.c_str());
            TEST_REQUIRE(!"call failed");
        }
        return out;
    }
    std::string CallError(const std::string& name, const std::vector<Slot>& args)
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        Slot out[4];
        std::string error;
        TEST_REQUIRE(!vm.Call(index, args.data(), args.size(), out, &error));
        return error;
    }
};

template<typename M>
std::vector<Slot> Slots(const M& m)
{
    constexpr int N = MatrixSizeOf<M>;
    std::vector<Slot> slots;
    for (int c=0; c<N; ++c)
    {
        Slot slot = MakeSlot(0);
        for (int r=0; r<N; ++r)
            slot.v[r] = m[c][r];
        slots.push_back(slot);
    }
    return slots;
}
std::vector<Slot> Join(std::vector<Slot> a, const std::vector<Slot>& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
template<typename M>
bool Same(const std::vector<Slot>& slots, const M& m, float tolerance = 1e-4f)
{
    constexpr int N = MatrixSizeOf<M>;
    if (slots.size() < static_cast<size_t>(N))
        return false;
    for (int c=0; c<N; ++c)
    {
        for (int r=0; r<N; ++r)
        {
            const auto a = slots[c].v[r];
            const auto b = m[c][r];
            if (!(std::fabs(a - b) <= tolerance * std::max(1.0f, std::fabs(b))))
                return false;
        }
        // the lanes that the matrix doesn't use are zero
        for (int r=N; r<4; ++r)
        {
            if (slots[c].v[r] != 0.0f)
                return false;
        }
    }
    return true;
}

template<typename M>
M RandomMatrix(std::mt19937& rng)
{
    std::uniform_real_distribution<float> dist(-3.0f, 3.0f);
    constexpr int N = MatrixSizeOf<M>;
    M m;
    for (int c=0; c<N; ++c)
        for (int r=0; r<N; ++r)
            m[c][r] = dist(rng);
    return m;
}

bool Close(float a, float b, float tolerance = 1e-4f)
{ return std::fabs(a - b) <= tolerance * std::max(1.0f, std::fabs(b)); }

void unit_test_compile_matrices()
{
    TEST_CASE(test::Type::Feature)

    // A matrix is N registers, a column in each, the layout of glm. Everything that the
    // language does with a matrix is checked against glm with random matrices.
    MatScript s(R"(
        function ident4() : mat4 return mat4() end
        function diag3(float v) : mat3 return mat3(v) end
        function diag2() : mat2 return mat2(2.5) end
        function from_columns2(vec2 a, vec2 b) : mat2 return mat2(a, b) end
        function from_columns3(vec3 a, vec3 b, vec3 c) : mat3 return mat3(a, b, c) end
        function from_columns4(vec4 a, vec4 b, vec4 c, vec4 d) : mat4 return mat4(d, c, b, a) end
        function pass2(mat2 m) : mat2 return m end
        function pass3(mat3 m) : mat3 return m end
        function pass4(mat4 m) : mat4 return m end

        function add4(mat4 a, mat4 b) : mat4 return a + b end
        function sub4(mat4 a, mat4 b) : mat4 return a - b end
        function mul4(mat4 a, mat4 b) : mat4 return a * b end
        function neg4(mat4 a) : mat4 return -a end
        function mulf4(mat4 a, float f) : mat4 return a * f end
        function fmul4(float f, mat4 a) : mat4 return f * a end
        function divf4(mat4 a, float f) : mat4 return a / f end
        function mulv4(mat4 a, vec4 v) : vec4 return a * v end
        function add3(mat3 a, mat3 b) : mat3 return a + b end
        function sub3(mat3 a, mat3 b) : mat3 return a - b end
        function mul3(mat3 a, mat3 b) : mat3 return a * b end
        function neg3(mat3 a) : mat3 return -a end
        function mulf3(mat3 a, float f) : mat3 return a * f end
        function fmul3(float f, mat3 a) : mat3 return f * a end
        function divf3(mat3 a, float f) : mat3 return a / f end
        function mulv3(mat3 a, vec3 v) : vec3 return a * v end
        function add2(mat2 a, mat2 b) : mat2 return a + b end
        function sub2(mat2 a, mat2 b) : mat2 return a - b end
        function mul2(mat2 a, mat2 b) : mat2 return a * b end
        function neg2(mat2 a) : mat2 return -a end
        function mulf2(mat2 a, float f) : mat2 return a * f end
        function divf2(mat2 a, float f) : mat2 return a / f end
        function mulv2(mat2 a, vec2 v) : vec2 return a * v end

        function trans4(mat4 a) : mat4 return math.transpose(a) end
        function trans3(mat3 a) : mat3 return math.transpose(a) end
        function trans2(mat2 a) : mat2 return math.transpose(a) end
        function inv4(mat4 a) : mat4 return math.inverse(a) end
        function inv3(mat3 a) : mat3 return math.inverse(a) end
        function inv2(mat2 a) : mat2 return math.inverse(a) end
        function det4(mat4 a) : float return math.determinant(a) end
        function det3(mat3 a) : float return math.determinant(a) end
        function det2(mat2 a) : float return math.determinant(a) end

        function col4(mat4 a, unsigned i) : vec4 return a:Column(i) end
        function col3(mat3 a, unsigned i) : vec3 return a:Column(i) end
        function col2(mat2 a, unsigned i) : vec2 return a:Column(i) end
        function col4_const(mat4 a) : vec4 return a:Column(3) end
        function col3_y(mat3 a) : float return a:Column(1).y end
        function col_of_product(mat4 a, mat4 b) : vec4 return (a * b):Column(2) end
    )");

    const auto vec = [](const auto& v) {
        Slot slot = MakeSlot(0);
        for (int i=0; i<v.length(); ++i)
            slot.v[i] = v[i];
        return slot;
    };
    const auto fl = [](float x) { return std::vector<Slot> {MakeSlot(x)}; };
    const auto sameVec = [](const Slot& slot, const auto& v) {
        for (int i=0; i<v.length(); ++i)
        {
            if (!Close(slot.v[i], v[i]))
                return false;
        }
        for (int i=v.length(); i<4; ++i)
        {
            if (slot.v[i] != 0.0f)
                return false;
        }
        return true;
    };

    std::mt19937 rng(7);
    for (int round=0; round<50; ++round)
    {
        const auto a4 = RandomMatrix<glm::mat4>(rng);
        const auto b4 = RandomMatrix<glm::mat4>(rng);
        const auto a3 = RandomMatrix<glm::mat3>(rng);
        const auto b3 = RandomMatrix<glm::mat3>(rng);
        const auto a2 = RandomMatrix<glm::mat2>(rng);
        const auto b2 = RandomMatrix<glm::mat2>(rng);
        const float f = 0.5f + static_cast<float>(round) * 0.25f;
        const glm::vec4 v4(1.0f, -2.0f, 3.0f, 0.5f * f);
        const glm::vec3 v3(1.0f, -2.0f, 3.0f * f);
        const glm::vec2 v2(-1.0f, f);

        TEST_REQUIRE(Same(s.Call("pass4", Slots(a4), 4), a4));
        TEST_REQUIRE(Same(s.Call("pass3", Slots(a3), 3), a3));
        TEST_REQUIRE(Same(s.Call("pass2", Slots(a2), 2), a2));

        TEST_REQUIRE(Same(s.Call("add4", Join(Slots(a4), Slots(b4)), 4), a4 + b4));
        TEST_REQUIRE(Same(s.Call("sub4", Join(Slots(a4), Slots(b4)), 4), a4 - b4));
        TEST_REQUIRE(Same(s.Call("mul4", Join(Slots(a4), Slots(b4)), 4), a4 * b4));
        TEST_REQUIRE(Same(s.Call("neg4", Slots(a4), 4), -a4));
        TEST_REQUIRE(Same(s.Call("mulf4", Join(Slots(a4), fl(f)), 4), a4 * f));
        TEST_REQUIRE(Same(s.Call("fmul4", Join(fl(f), Slots(a4)), 4), f * a4));
        TEST_REQUIRE(Same(s.Call("divf4", Join(Slots(a4), fl(f)), 4), a4 / f));
        TEST_REQUIRE(sameVec(s.Call("mulv4", Join(Slots(a4), {vec(v4)}))[0], a4 * v4));
        TEST_REQUIRE(Same(s.Call("add3", Join(Slots(a3), Slots(b3)), 3), a3 + b3));
        TEST_REQUIRE(Same(s.Call("sub3", Join(Slots(a3), Slots(b3)), 3), a3 - b3));
        TEST_REQUIRE(Same(s.Call("mul3", Join(Slots(a3), Slots(b3)), 3), a3 * b3));
        TEST_REQUIRE(Same(s.Call("neg3", Slots(a3), 3), -a3));
        TEST_REQUIRE(Same(s.Call("mulf3", Join(Slots(a3), fl(f)), 3), a3 * f));
        TEST_REQUIRE(Same(s.Call("fmul3", Join(fl(f), Slots(a3)), 3), f * a3));
        TEST_REQUIRE(Same(s.Call("divf3", Join(Slots(a3), fl(f)), 3), a3 / f));
        TEST_REQUIRE(sameVec(s.Call("mulv3", Join(Slots(a3), {vec(v3)}))[0], a3 * v3));
        TEST_REQUIRE(Same(s.Call("add2", Join(Slots(a2), Slots(b2)), 2), a2 + b2));
        TEST_REQUIRE(Same(s.Call("sub2", Join(Slots(a2), Slots(b2)), 2), a2 - b2));
        TEST_REQUIRE(Same(s.Call("mul2", Join(Slots(a2), Slots(b2)), 2), a2 * b2));
        TEST_REQUIRE(Same(s.Call("neg2", Slots(a2), 2), -a2));
        TEST_REQUIRE(Same(s.Call("mulf2", Join(Slots(a2), fl(f)), 2), a2 * f));
        TEST_REQUIRE(Same(s.Call("divf2", Join(Slots(a2), fl(f)), 2), a2 / f));
        TEST_REQUIRE(sameVec(s.Call("mulv2", Join(Slots(a2), {vec(v2)}))[0], a2 * v2));

        TEST_REQUIRE(Same(s.Call("trans4", Slots(a4), 4), glm::transpose(a4)));
        TEST_REQUIRE(Same(s.Call("trans3", Slots(a3), 3), glm::transpose(a3)));
        TEST_REQUIRE(Same(s.Call("trans2", Slots(a2), 2), glm::transpose(a2)));
        TEST_REQUIRE(Same(s.Call("inv4", Slots(a4), 4), glm::inverse(a4), 1e-2f));
        TEST_REQUIRE(Same(s.Call("inv3", Slots(a3), 3), glm::inverse(a3), 1e-2f));
        TEST_REQUIRE(Same(s.Call("inv2", Slots(a2), 2), glm::inverse(a2), 1e-2f));
        TEST_REQUIRE(Close(s.Call("det4", Slots(a4))[0].f, glm::determinant(a4), 1e-3f));
        TEST_REQUIRE(Close(s.Call("det3", Slots(a3))[0].f, glm::determinant(a3), 1e-3f));
        TEST_REQUIRE(Close(s.Call("det2", Slots(a2))[0].f, glm::determinant(a2), 1e-3f));

        for (unsigned i=0; i<4; ++i)
            TEST_REQUIRE(sameVec(s.Call("col4", Join(Slots(a4), {MakeSlot(i)}))[0], a4[i]));
        for (unsigned i=0; i<3; ++i)
            TEST_REQUIRE(sameVec(s.Call("col3", Join(Slots(a3), {MakeSlot(i)}))[0], a3[i]));
        for (unsigned i=0; i<2; ++i)
            TEST_REQUIRE(sameVec(s.Call("col2", Join(Slots(a2), {MakeSlot(i)}))[0], a2[i]));
        TEST_REQUIRE(sameVec(s.Call("col4_const", Slots(a4))[0], a4[3]));
        TEST_REQUIRE(s.Call("col3_y", Slots(a3))[0].f == a3[1][1]);
        TEST_REQUIRE(sameVec(s.Call("col_of_product", Join(Slots(a4), Slots(b4)))[0], (a4 * b4)[2]));
    }

    // the constructors
    TEST_REQUIRE(Same(s.Call("ident4", {}, 4), glm::mat4(1.0f)));
    TEST_REQUIRE(Same(s.Call("diag3", {MakeSlot(3.5f)}, 3), glm::mat3(3.5f)));
    TEST_REQUIRE(Same(s.Call("diag2", {}, 2), glm::mat2(2.5f)));
    {
        Slot a = MakeSlot(1.0f, 2.0f), b = MakeSlot(3.0f, 4.0f);
        TEST_REQUIRE(Same(s.Call("from_columns2", {a, b}, 2), glm::mat2(glm::vec2(1, 2), glm::vec2(3, 4))));
        Slot c = MakeSlot(1.0f, 2.0f, 3.0f), d = MakeSlot(4.0f, 5.0f, 6.0f), e = MakeSlot(7.0f, 8.0f, 9.0f);
        TEST_REQUIRE(Same(s.Call("from_columns3", {c, d, e}, 3),
                          glm::mat3(glm::vec3(1, 2, 3), glm::vec3(4, 5, 6), glm::vec3(7, 8, 9))));
        Slot w = MakeSlot(1.0f, 2.0f, 3.0f, 4.0f), x = MakeSlot(5.0f, 6.0f, 7.0f, 8.0f),
             y = MakeSlot(9.0f, 10.0f, 11.0f, 12.0f), z = MakeSlot(13.0f, 14.0f, 15.0f, 16.0f);
        // the order of the arguments is the order of the columns (reversed here on purpose)
        TEST_REQUIRE(Same(s.Call("from_columns4", {w, x, y, z}, 4),
                          glm::mat4(glm::vec4(13, 14, 15, 16), glm::vec4(9, 10, 11, 12),
                                    glm::vec4(5, 6, 7, 8), glm::vec4(1, 2, 3, 4))));
    }

    // a dynamic column that doesn't exist is an error of the script, with the stack
    {
        const auto error = s.CallError("col4", Join(Slots(glm::mat4(1.0f)), {MakeSlot(4u)}));
        TEST_REQUIRE(Contains(error, "the column index 4 is out of range, the matrix has 4 columns"));
        TEST_REQUIRE(Contains(error, "at col4"));
        TEST_REQUIRE(Contains(s.CallError("col2", Join(Slots(glm::mat2(1.0f)), {MakeSlot(0xffffffffu)})),
                              "the column index 4294967295 is out of range, the matrix has 2 columns"));
        TEST_REQUIRE(Contains(s.CallError("col3", Join(Slots(glm::mat3(1.0f)), {MakeSlot(3u)})), "the matrix has 3 columns"));
        // and the VM works after it
        TEST_REQUIRE(Same(s.Call("pass4", Slots(glm::mat4(2.0f)), 4), glm::mat4(2.0f)));
    }
}

void unit_test_compile_matrices_in_programs()
{
    TEST_CASE(test::Type::Feature)

    // Matrices wherever values go: locals, assignments that overlap the operands,
    // calls with matrices among other arguments, returns, script variables, natives.
    MatScript s(R"(
        mat4 saved = mat4(2.0)
        mat3 state3
        mat2 spin = mat2(vec2(0.0, 1.0), vec2(-1.0, 0.0))
        int swaps = 0

        function square(mat4 m) : mat4
            m = m * m
            return m
        end
        function power(mat4 m, int n) : mat4
            mat4 result = mat4()
            for int i = 1, n do
                result = result * m
            end
            return result
        end
        function aliasing(mat4 a, mat4 b) : mat4
            a = b * a
            b = a - b
            a = a + b * 2.0
            return -a
        end
        function invert_in_place(mat3 m) : mat3
            m = math.inverse(m)
            m = math.transpose(m)
            return m
        end
        function mixed(float scale, mat3 m, int k, mat2 q) : float
            return scale * (m:Column(0).x + m:Column(1).y + m:Column(2).z) + float(k) * (q:Column(0).y + q:Column(1).x)
        end
        function call_mixed(mat3 m, mat2 q) : float
            return mixed(2.0, m * 2.0, 3, q + q) + mixed(1.0, math.transpose(m), 0, q)
        end
        function nested(mat4 a, mat4 b) : mat4
            return square(a * b) + square(b)
        end
        function before_after(float x, mat4 m, float y) : float
            mat4 t = m * 2.0
            return x + y + t:Column(1).y
        end
        function dirty() : float
            mat4 d = mat4(vec4(1.0, 2.0, 3.0, 4.0), vec4(5.0, 6.0, 7.0, 8.0), vec4(9.0, 1.0, 2.0, 3.0), vec4(4.0, 5.0, 6.0, 7.0))
            mat3 e = mat3(vec3(1.0, 2.0, 3.0), vec3(4.0, 5.0, 6.0), vec3(7.0, 8.0, 9.0))
            return d:Column(3).w + e:Column(2).z
        end
        function locals(mat4 a) : float
            mat4 b = a
            mat4 c
            float before = 7.0
            mat2 d = mat2(3.0)
            mat3 e
            b = math.transpose(b)
            float zeros = math.length(c:Column(0)) + math.length(c:Column(1)) + math.length(c:Column(2)) + math.length(c:Column(3))
            zeros = zeros + math.length(e:Column(0)) + math.length(e:Column(1)) + math.length(e:Column(2))
            return before + zeros + d:Column(1).y + b:Column(0).y
        end
        function native_mat3_raw() : mat3 return Mat3Of(2.0) end
        function use_saved(mat4 m) : mat4
            saved = saved * m
            return saved
        end
        function read_saved() : mat4 return saved end
        function swap_spin()
            spin = math.transpose(spin)
            swaps = swaps + 1
        end
        function get_spin() : mat2 return spin end
        function set_state3(mat3 m) state3 = m end
        function get_state3() : mat3 return state3 end
        function native_scale(mat4 m) : mat4 return ScaleMat4(m, 3.0) end
        function native_scale_nested(mat4 m) : mat4 return ScaleMat4(ScaleMat4(m, 2.0) + m, 0.5) end
        function native_spread(mat3 m, mat2 q) : float return Spread(2.0, m, 3, q) end
        function native_mat3() : mat3 return Mat3Of(2.0) * Mat3Of(4.0) end
        function native_flip(mat2 m) : mat2 return Flip(m) end
        function native_flip_twice(mat2 m) : mat2 return Flip(Flip(m)) + m end
        function loop_sum(mat2 m, int n) : mat2
            mat2 total = mat2(0.0)
            for int i = 1, n do
                total = total + m * float(i)
            end
            return total
        end
        function if_matrices(mat2 a, mat2 b, bool pick) : mat2
            mat2 r = a
            if pick then
                r = b
            end
            return r
        end
    )");

    std::mt19937 rng(11);
    const auto a4 = RandomMatrix<glm::mat4>(rng);
    const auto b4 = RandomMatrix<glm::mat4>(rng);
    const auto a3 = RandomMatrix<glm::mat3>(rng);
    const auto a2 = RandomMatrix<glm::mat2>(rng);
    const auto b2 = RandomMatrix<glm::mat2>(rng);

    // an assignment that has the variable on both sides
    TEST_REQUIRE(Same(s.Call("square", Slots(a4), 4), a4 * a4));
    {
        const glm::mat4 m = a4 * 0.3f;
        TEST_REQUIRE(Same(s.Call("power", Join(Slots(m), {MakeSlot(4)}), 4), m * m * m * m, 1e-3f));
        TEST_REQUIRE(Same(s.Call("power", Join(Slots(m), {MakeSlot(0)}), 4), glm::mat4(1.0f)));
    }
    {
        auto a = b4 * a4;
        auto b = a - b4;
        a = a + b * 2.0f;
        TEST_REQUIRE(Same(s.Call("aliasing", Join(Slots(a4), Slots(b4)), 4), -a, 1e-3f));
    }
    TEST_REQUIRE(Same(s.Call("invert_in_place", Slots(a3), 3), glm::transpose(glm::inverse(a3)), 1e-2f));

    // matrices among the other arguments, they take their registers
    {
        const auto expect = [](float scale, const glm::mat3& m, int k, const glm::mat2& q) {
            return scale * (m[0][0] + m[1][1] + m[2][2]) + static_cast<float>(k) * (q[0][1] + q[1][0]);
        };
        const float got = s.Call("mixed", Join(Join({MakeSlot(1.5f)}, Slots(a3)), Join({MakeSlot(4)}, Slots(a2))))[0].f;
        TEST_REQUIRE(Close(got, expect(1.5f, a3, 4, a2)));
        const float nested = s.Call("call_mixed", Join(Slots(a3), Slots(a2)))[0].f;
        const float want = expect(2.0f, a3 * 2.0f, 3, a2 + a2) + expect(1.0f, glm::transpose(a3), 0, a2);
        TEST_REQUIRE(Close(nested, want, 1e-3f));
        const glm::mat4 ha = a4 * 0.5f;
        const glm::mat4 hb = b4 * 0.5f;
        TEST_REQUIRE(Same(s.Call("nested", Join(Slots(ha), Slots(hb)), 4), (ha * hb) * (ha * hb) + hb * hb, 1e-3f));
        const float x = s.Call("before_after", Join(Join({MakeSlot(1.0f)}, Slots(a4)), {MakeSlot(10.0f)}))[0].f;
        TEST_REQUIRE(Close(x, 11.0f + 2.0f * a4[1][1]));
    }
    // the locals that are not initialized are zero, all the registers of them (the earlier call left
    // other values in the registers)
    TEST_REQUIRE(Close(s.Call("dirty", {})[0].f, 16.0f));
    TEST_REQUIRE(Close(s.Call("locals", Slots(a4))[0].f, 7.0f + 0.0f + 3.0f + a4[1][0]));
    // a matrix that a native returns has the unused lanes zero, whatever the registers had
    TEST_REQUIRE(Close(s.Call("dirty", {})[0].f, 16.0f));
    TEST_REQUIRE(Same(s.Call("native_mat3_raw", {}, 3), glm::mat3(2.0f)));

    // the variables of the script, a slot for every column
    TEST_REQUIRE(Same(s.Call("read_saved", {}, 4), glm::mat4(2.0f)));
    TEST_REQUIRE(Same(s.Call("use_saved", Slots(a4), 4), glm::mat4(2.0f) * a4));
    TEST_REQUIRE(Same(s.Call("use_saved", Slots(b4), 4), glm::mat4(2.0f) * a4 * b4, 1e-3f));
    TEST_REQUIRE(Same(s.Call("read_saved", {}, 4), glm::mat4(2.0f) * a4 * b4, 1e-3f));
    const glm::mat2 spin(glm::vec2(0, 1), glm::vec2(-1, 0));
    TEST_REQUIRE(Same(s.Call("get_spin", {}, 2), spin));
    s.Call("swap_spin", {});
    TEST_REQUIRE(Same(s.Call("get_spin", {}, 2), glm::transpose(spin)));
    TEST_REQUIRE(Same(s.Call("get_state3", {}, 3), glm::mat3(0.0f)));
    s.Call("set_state3", Slots(a3));
    TEST_REQUIRE(Same(s.Call("get_state3", {}, 3), a3));
    // (the variables next to a matrix are not touched)
    s.Call("swap_spin", {});
    TEST_REQUIRE(Same(s.Call("get_spin", {}, 2), spin));
    TEST_REQUIRE(Same(s.Call("get_state3", {}, 3), a3));
    TEST_REQUIRE(Same(s.Call("read_saved", {}, 4), glm::mat4(2.0f) * a4 * b4, 1e-3f));

    // natives that take and return matrices
    TEST_REQUIRE(Same(s.Call("native_scale", Slots(a4), 4), a4 * 3.0f));
    TEST_REQUIRE(Same(s.Call("native_scale_nested", Slots(a4), 4), (a4 * 2.0f + a4) * 0.5f));
    TEST_REQUIRE(Close(s.Call("native_spread", Join(Slots(a3), Slots(a2)))[0].f,
                       2.0f * (a3[0][0] + a3[1][1] + a3[2][2]) + 3.0f * (a2[0][1] + a2[1][0]), 1e-3f));
    TEST_REQUIRE(Same(s.Call("native_mat3", {}, 3), glm::mat3(8.0f)));
    TEST_REQUIRE(Same(s.Call("native_flip", Slots(a2), 2), glm::transpose(a2)));
    TEST_REQUIRE(Same(s.Call("native_flip_twice", Slots(a2), 2), a2 + a2));

    TEST_REQUIRE(Same(s.Call("loop_sum", Join(Slots(a2), {MakeSlot(4)}), 2), a2 * 10.0f, 1e-3f));
    TEST_REQUIRE(Same(s.Call("if_matrices", Join(Join(Slots(a2), Slots(b2)), {MakeSlot(true)}), 2), b2));
    TEST_REQUIRE(Same(s.Call("if_matrices", Join(Join(Slots(a2), Slots(b2)), {MakeSlot(false)}), 2), a2));
}

void unit_test_compile_matrix_errors()
{
    TEST_CASE(test::Type::Feature)

    g_error_mismatches = 0;
    // the types of the operands
    ExpectError("function f(mat4 a, mat3 b) : mat4 return a + b end", "1:", "the operator '+' cannot be used with mat4 and mat3");
    ExpectError("function f(mat4 a, mat4 b) : mat4 return a - 1.0 end", "1:", "the operator '-' cannot be used with mat4 and float");
    ExpectError("function f(mat4 a, vec3 v) : vec3 return a * v end", "1:", "the operator '*' cannot be used with mat4 and vec3");
    ExpectError("function f(mat3 a, vec4 v) : vec4 return a * v end", "1:", "the operator '*' cannot be used with mat3 and vec4");
    ExpectError("function f(mat4 a, vec4 v) : vec4 return v * a end", "1:", "the operator '*' cannot be used with vec4 and mat4");
    ExpectError("function f(mat4 a, mat4 b) : bool return a == b end", "1:", "the operator '==' cannot be used with mat4 and mat4");
    ExpectError("function f(mat4 a, mat4 b) : mat4 return a / b end", "1:", "the operator '/' cannot be used with mat4 and mat4");
    ExpectError("function f(mat4 a, int i) : mat4 return a * i end", "1:", "the operator '*' cannot be used with mat4 and int");
    ExpectError("function f(mat4 a) : float return a end", "1:", "the returned value must be float but it is mat4");
    ExpectError("function f(mat4 a) : mat3 return a end", "1:", "the returned value must be mat3 but it is mat4");
    ExpectError("function f(mat4 a) mat3 b = a end", "1:", "the value of 'b' must be mat3 but it is mat4");
    ExpectError("function f(mat4 a) : bool return a < a end", "1:", "cannot be used with mat4 and mat4");
    ExpectError("function f(mat4 a) : float return a.x end", "1:", "the type 'mat4' has no field 'x'");

    // the constructors
    ExpectError("function f() : mat4 return mat4(1.0, 2.0) end", "1:", "'mat4' takes no arguments (the identity), a float (the diagonal) or 4 columns of the type vec4 but 2 are given");
    ExpectError("function f(vec3 a) : mat3 return mat3(a, a) end", "1:", "'mat3' takes no arguments");
    ExpectError("function f(vec2 a, vec3 b) : mat2 return mat2(a, b) end", "1:", "argument 2 of 'mat2' must be vec2 but it is vec3");
    ExpectError("function f(vec3 a) : mat4 return mat4(a, a, a, a) end", "1:", "argument 1 of 'mat4' must be vec4 but it is vec3");
    ExpectError("function f() : mat2 return mat2(1) end", "1:", "argument 1 of 'mat2' must be float");

    // columns
    ExpectError("function f(mat4 a) : vec4 return a:Column(4) end", "1:", "the matrix has 4 columns, there is no column 4");
    ExpectError("function f(mat2 a) : vec2 return a:Column(2) end", "1:", "the matrix has 2 columns, there is no column 2");
    ExpectError("function f(mat3 a) : vec3 return a:Column(-1) end", "1:", "cannot be an unsigned");
    ExpectError("function f(mat3 a) : vec3 return a:Row(1) end", "1:", "the type 'mat3' has no method 'Row'");
    ExpectError("function f(mat3 a) : vec3 return a:Column() end", "1:", "'Column' takes 1 argument but 0 are given");
    ExpectError("function f(mat3 a) : vec4 return a:Column(1) end", "1:", "the returned value must be vec4 but it is vec3");
    ExpectError("function f(mat3 a, float i) : vec3 return a:Column(i) end", "1:", "must be unsigned but it is float");

    // the library
    ExpectError("function f(mat4 a) : mat3 return math.inverse(a) end", "1:", "the returned value must be mat3 but it is mat4");
    ExpectError("function f(vec4 a) : vec4 return math.inverse(a) end", "1:", "'math.inverse' cannot be used with vec4");
    ExpectError("function f(mat4 a) : mat4 return math.determinant(a) end", "1:", "the returned value must be mat4 but it is float");

    // not yet
    ExpectError("export function f(mat4 a) end", "1:", "an exported function cannot take a matrix yet");
    ExpectError("export function f() : mat2 return mat2() end", "1:", "an exported function cannot return a matrix yet");
    TEST_REQUIRE(g_error_mismatches == 0);
}

// --- libraries ---
// The functions of the math library are also instructions of the VM, and the compiler uses the
// instructions. The function is the definition of what the instruction does: here every one
// of them is run both ways with the same arguments.
void unit_test_math_library_functions_match_instructions()
{
    TEST_CASE(test::Type::Feature)

    Registry registry;
    BindMathLibrary(registry);
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> dist(-3.0f, 3.0f);
    std::uniform_int_distribution<int32_t> ints(-100, 100);
    std::uniform_int_distribution<uint32_t> uints(0, 1000);

    const auto random_slots = [&](Type type, int round) {
        std::vector<Slot> slots;
        const unsigned count = SlotCount(type);
        switch (type)
        {
            case Type::Int: {
                const int32_t edge[] = {0, 1, -1, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()};
                slots.push_back(MakeSlot(round < 5 ? edge[round] : ints(rng)));
                break;
            }
            case Type::Unsigned: {
                const uint32_t edge[] = {0u, 1u, 0xffffffffu};
                slots.push_back(MakeSlot(round < 3 ? edge[round] : uints(rng)));
                break;
            }
            case Type::Float: {
                const float edge[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 1e30f, -1e30f, std::numeric_limits<float>::infinity()};
                slots.push_back(MakeSlot(round < 8 ? edge[round] : dist(rng)));
                break;
            }
            case Type::Double: {
                const double edge[] = {0.0, -0.0, 1.0, -1.0, 0.5, 1e300, -1e300, std::numeric_limits<double>::infinity()};
                slots.push_back(MakeSlot(round < 8 ? edge[round] : static_cast<double>(dist(rng))));
                break;
            }
            case Type::Vec2: case Type::Vec3: case Type::Vec4: {
                Slot slot = MakeSlot(0);
                const unsigned n = type == Type::Vec2 ? 2 : type == Type::Vec3 ? 3 : 4;
                for (unsigned i=0; i<n; ++i)
                    slot.v[i] = round == 0 ? 0.0f : dist(rng);
                slots.push_back(slot);
                break;
            }
            default: {
                // a matrix: the columns. The first is a singular matrix.
                const unsigned n = count;
                for (unsigned c=0; c<n; ++c)
                {
                    Slot slot = MakeSlot(0);
                    for (unsigned r=0; r<n; ++r)
                        slot.v[r] = round == 0 ? 1.0f : dist(rng);
                    slots.push_back(slot);
                }
                break;
            }
        }
        return slots;
    };

    const auto same = [](Type type, const Slot* a, const Slot* b) {
        const auto close = [](float x, float y) {
            if (std::isnan(x) && std::isnan(y))
                return true;
            if (x == y)
                return true;
            return std::fabs(x - y) <= 1e-4f * std::max(1.0f, std::fabs(y));
        };
        switch (type)
        {
            case Type::Bool: case Type::Int: case Type::Unsigned:
                return a->i == b->i;
            case Type::Double: {
                if (std::isnan(a->d) && std::isnan(b->d))
                    return true;
                return a->d == b->d || std::fabs(a->d - b->d) <= 1e-9 * std::max(1.0, std::fabs(b->d));
            }
            default: break;
        }
        for (unsigned c=0; c<SlotCount(type); ++c)
        {
            for (int lane=0; lane<4; ++lane)
            {
                if (!close(a[c].v[lane], b[c].v[lane]))
                    return false;
            }
        }
        return true;
    };

    size_t checked = 0;
    for (uint32_t index=0; index<registry.Count(); ++index)
    {
        const auto& desc = registry.Get(index);
        if (desc.library != "math" || desc.intrinsic == Op::NOP)
            continue;
        unsigned param_slots = 0;
        for (const auto type : desc.params)
            param_slots += SlotCount(type);
        const auto ret_slots = SlotCount(desc.ret);
        const unsigned result = param_slots;

        // two functions: the instruction, and the call of the native
        Program program;
        program.registry = &registry;
        for (int variant=0; variant<2; ++variant)
        {
            Function fn;
            fn.name       = variant ? "native" : "instruction";
            fn.num_params = static_cast<uint16_t>(param_slots);
            fn.num_regs   = static_cast<uint16_t>(param_slots + ret_slots);
            fn.num_results = static_cast<uint16_t>(ret_slots);
            Instr instr;
            if (variant == 0)
            {
                instr.op = static_cast<uint16_t>(desc.intrinsic);
                instr.a  = static_cast<uint16_t>(result);
                instr.b  = 0;
                instr.c  = desc.params.size() > 1 ? static_cast<uint16_t>(SlotCount(desc.params[0])) : 0;
            }
            else
            {
                instr.op = static_cast<uint16_t>(Op::CALL_NATIVE);
                instr.a  = static_cast<uint16_t>(result);
                instr.b  = static_cast<uint16_t>(index);
                instr.c  = 0;
            }
            fn.code.push_back(instr);
            for (unsigned i=0; i<ret_slots; ++i)
            {
                Instr mov;
                mov.op = static_cast<uint16_t>(Op::MOV);
                mov.a  = static_cast<uint16_t>(i);
                mov.b  = static_cast<uint16_t>(result + i);
                fn.code.push_back(mov);
            }
            Instr ret;
            ret.op = static_cast<uint16_t>(Op::RET);
            fn.code.push_back(ret);
            program.functions.push_back(std::move(fn));
        }
        VM vm(1024, 16);
        std::string error;
        if (!vm.Load(&program, &error))
        {
            std::fprintf(stderr, "%s: %s\n%s\n", desc.name.c_str(), error.c_str(), Disassemble(program).c_str());
            TEST_REQUIRE(!"load failed");
        }
        vm.Initialize();

        for (int round=0; round<60; ++round)
        {
            std::vector<Slot> args;
            for (const auto type : desc.params)
            {
                const auto slots = random_slots(type, round);
                args.insert(args.end(), slots.begin(), slots.end());
            }
            // (two arguments of the same kind that are the same edge value is enough, but mix them up)
            std::vector<Slot> a(std::max<size_t>(ret_slots, 1)), b(std::max<size_t>(ret_slots, 1));
            TEST_REQUIRE(vm.Call(0, args.data(), args.size(), a.data(), &error));
            TEST_REQUIRE(vm.Call(1, args.data(), args.size(), b.data(), &error));
            if (!same(desc.ret, a.data(), b.data()))
            {
                std::fprintf(stderr, "%s round %d: the instruction and the function differ\n", desc.name.c_str(), round);
                TEST_REQUIRE(!"differ");
            }
            ++checked;
        }
    }
    // (every function that has an instruction)
    TEST_REQUIRE(checked == 60 * 59);
}

// A library of the host, to try the way that a host adds its own.
namespace phys {
float ClampFloat(float v, float lo, float hi)   { return v < lo ? lo : v > hi ? hi : v; }
int ClampInt(int v, int lo, int hi)             { return v < lo ? lo : v > hi ? hi : v; }
int ScaleInt(int v)                             { return v * 10; }
float ScaleFloat(float v)                       { return v * 0.5f; }
double ScaleDouble(double v)                    { return v * 0.25; }
glm::vec2 Reflect(const glm::vec2& v, const glm::vec2& n)
{ return v - 2.0f * glm::dot(v, n) * n; }
glm::mat3 Place(const glm::vec2& position, float angle)
{
    const float c = std::cos(angle), s = std::sin(angle);
    return glm::mat3(glm::vec3(c, s, 0.0f), glm::vec3(-s, c, 0.0f), glm::vec3(position, 1.0f));
}
glm::vec2 Apply(const glm::mat3& m, const glm::vec2& p)
{ return glm::vec2(m * glm::vec3(p, 1.0f)); }
int Counter = 0;
void Poke(int amount)                           { Counter += amount; }
int CountOf(const Foo& foo)                     { return foo.value; }
int NarrowIt(int8_t v)                          { return v; }
float RotateOne(float a)                        { return a + 1.0f; }
float RotateTwo(float a, float b)               { return a + b; }
float Fail(float v)
{
    if (v < 0.0f)
        RaiseError("a negative number");
    return v;
}
float AddFloats(float a, float b)               { return a + b; }
int UseFoo(const Foo&)                          { return 1; }
int UseQux(const Qux&)                          { return 2; }
} // namespace phys

void BindPhysics(Registry& registry)
{
    registry.BindConstant("physics", "gravity", 9.81);
    registry.BindFunction<&phys::ClampFloat>("physics", "Clamp");
    registry.BindFunction<&phys::ClampInt>("physics", "Clamp");
    registry.BindFunction<&phys::ScaleInt>("physics", "Scale");
    registry.BindFunction<&phys::ScaleFloat>("physics", "Scale");
    registry.BindFunction<&phys::ScaleDouble>("physics", "Scale");
    registry.BindFunction<&phys::Reflect>("physics", "Reflect");
    registry.BindFunction<&phys::Place>("physics", "Place");
    registry.BindFunction<&phys::Apply>("physics", "Apply");
    registry.BindFunction<&phys::Poke>("physics", "Poke");
    registry.BindFunction<&phys::CountOf>("physics", "CountOf");
    registry.BindFunction<&phys::NarrowIt>("physics", "Narrow");
    registry.BindFunction<&phys::RotateOne>("physics", "Rotate");
    registry.BindFunction<&phys::RotateTwo>("physics", "Rotate");
    registry.BindFunction<&phys::Fail>("physics", "Fail");
    // a function of a host library can be an instruction too
    registry.BindFunction<&phys::AddFloats>("physics", "Add", Op::ADD_F);
    registry.BindFunction<&phys::UseFoo>("physics", "Use");
    registry.BindFunction<&phys::UseQux>("physics", "Use");
    // the host can add to the library of the language
    registry.BindFunction<&phys::ClampFloat>("math", "clamp");
    registry.BindFunction<&phys::ClampInt>("math", "clamp");
}

struct PhysScript {
    Registry registry;
    Program program;
    VM vm;

    explicit PhysScript(const std::string& source)
      : vm(64 * 1024, 256)
    {
        BindMathLibrary(registry);
        BindObjects(registry);
        BindPhysics(registry);
        CompileOptions options;
        options.registry = &registry;
        Error error;
        if (!Compile(source, options, &program, &error))
        {
            std::fprintf(stderr, "unexpected compile error: %s\nsource:\n%s\n", error.Format().c_str(), source.c_str());
            TEST_REQUIRE(!"compile failed");
        }
        std::string verify_error;
        TEST_REQUIRE(vm.Load(&program, &verify_error));
        vm.Initialize();
    }
    Slot Call(const std::string& name, std::initializer_list<Slot> args = {})
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    }
    std::string CallError(const std::string& name, std::initializer_list<Slot> args = {})
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        Slot result {};
        std::string error;
        TEST_REQUIRE(!vm.Call(index, args.begin(), args.size(), &result, &error));
        return error;
    }
};

std::string PhysError(const std::string& source)
{
    Registry registry;
    BindMathLibrary(registry);
    BindObjects(registry);
    BindPhysics(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

void unit_test_host_libraries()
{
    TEST_CASE(test::Type::Feature)

    PhysScript s(R"(
        function clamp_f(float v) : float return physics.Clamp(v, 0.0, 1.0) end
        function clamp_i(int v) : int return physics.Clamp(v, 0, 10) end
        function clamp_literals() : int return physics.Clamp(50, 0, 10) end
        function clamp_float_literals() : float return physics.Clamp(5.5, 0.0, 1.0) end
        function nested(float v) : float return physics.Clamp(physics.Clamp(v, -1.0, 4.0) * 2.0, 0.0, 5.0) + 1.0 end
        function scale_int() : int return physics.Scale(2) end
        function scale_float() : float return physics.Scale(2.0) end
        function scale_double(double d) : double return physics.Scale(d) end
        function scale_var(int i, float f) : float return float(physics.Scale(i)) + physics.Scale(f) end
        function gravity() : float return physics.gravity end
        function gravity_double() : double
            double g = physics.gravity
            return g
        end
        function reflect(vec2 v, vec2 n) : vec2 return physics.Reflect(v, n) end
        function place(vec2 p, float a) : mat3 return physics.Place(p, a) end
        function place_apply(vec2 p, float a, vec2 q) : vec2
            mat3 m = physics.Place(p, a)
            return physics.Apply(m * m, q) + physics.Apply(physics.Place(q, 0.0), p)
        end
        function poke(int n) physics.Poke(n) physics.Poke(n * 2) end
        function count_of(FooRef f) : int return physics.CountOf(f) end
        function narrow(int n) : int return physics.Narrow(n) end
        function rotate1(float a) : float return physics.Rotate(a) end
        function rotate2(float a, float b) : float return physics.Rotate(a, b) end
        function fail(float v) : float return physics.Fail(v) end
        function fail_deep(float v) : float return fail(v) end
        function add(float a, float b) : float return physics.Add(a, b) end
        function add_literals() : float return physics.Add(1.5, 2.0) end
        function use_foo(FooRef f) : int return physics.Use(f) end
        function use_qux(QuxRef q) : int return physics.Use(q) end
        function math_clamp(float v) : float return math.clamp(v, 1.0, 2.0) end
        function math_clamp_int(int v) : int return math.clamp(v, 1, 2) end
        function math_still(float v) : float return math.sin(v) + math.pi end
    )");

    TEST_REQUIRE(s.Call("clamp_f", {F(5.0f)}).f == 1.0f);
    TEST_REQUIRE(s.Call("clamp_f", {F(-5.0f)}).f == 0.0f);
    TEST_REQUIRE(s.Call("clamp_f", {F(0.25f)}).f == 0.25f);
    // the overload follows the types: all of these are ints
    TEST_REQUIRE(s.Call("clamp_i", {I(50)}).i == 10);
    TEST_REQUIRE(s.Call("clamp_i", {I(-3)}).i == 0);
    TEST_REQUIRE(s.Call("clamp_literals").i == 10);
    TEST_REQUIRE(s.Call("clamp_float_literals").f == 1.0f);
    TEST_REQUIRE(s.Call("nested", {F(3.0f)}).f == 6.0f);
    TEST_REQUIRE(s.Call("nested", {F(1.5f)}).f == 4.0f);
    // an integer is an int and a float is a float unless something says otherwise
    TEST_REQUIRE(s.Call("scale_int").i == 20);
    TEST_REQUIRE(s.Call("scale_float").f == 1.0f);
    TEST_REQUIRE(s.Call("scale_double", {MakeSlot(8.0)}).d == 2.0);
    TEST_REQUIRE(s.Call("scale_var", {I(3), F(4.0f)}).f == 32.0f);
    TEST_REQUIRE(std::fabs(s.Call("gravity").f - 9.81f) < 1e-5f);
    TEST_REQUIRE(std::fabs(s.Call("gravity_double").d - 9.81) < 1e-12);
    {
        const auto r = s.Call("reflect", {MakeSlot(1.0f, -1.0f), MakeSlot(0.0f, 1.0f)});
        TEST_REQUIRE(r.v[0] == 1.0f && r.v[1] == 1.0f && r.v[2] == 0.0f);
    }
    // natives that take and return matrices
    {
        const auto m = phys::Place(glm::vec2(3, 4), 0.5f);
        uint32_t index = 0;
        TEST_REQUIRE(s.program.FindFunction("place", &index));
        Slot args[2] = {MakeSlot(3.0f, 4.0f), MakeSlot(0.5f)};
        Slot out[3];
        std::string error;
        // (the arguments are in 2 registers, the result is 3)
        TEST_REQUIRE(s.vm.Call(index, args, 2, out, &error));
        for (int c=0; c<3; ++c)
            for (int r=0; r<3; ++r)
                TEST_REQUIRE(Close(out[c].v[r], m[c][r]));
        const auto p = glm::vec2(1, 2), q = glm::vec2(-2, 0.5f);
        const auto placed = phys::Place(p, 0.5f);
        const auto expect = phys::Apply(placed * placed, q) + phys::Apply(phys::Place(q, 0.0f), p);
        const auto r = s.Call("place_apply", {MakeSlot(p.x, p.y), MakeSlot(0.5f), MakeSlot(q.x, q.y)});
        TEST_REQUIRE(Close(r.v[0], expect.x) && Close(r.v[1], expect.y));
    }
    // a function that returns nothing
    phys::Counter = 0;
    s.Call("poke", {I(5)});
    TEST_REQUIRE(phys::Counter == 15);
    // an instruction of the host's library
    TEST_REQUIRE(s.Call("add", {F(1.0f), F(2.5f)}).f == 3.5f);
    TEST_REQUIRE(s.Call("add_literals").f == 3.5f);
    // a number for the library of the language that the host added
    TEST_REQUIRE(s.Call("math_clamp", {F(5.0f)}).f == 2.0f);
    TEST_REQUIRE(s.Call("math_clamp_int", {I(-5)}).i == 1);
    TEST_REQUIRE(std::fabs(s.Call("math_still", {F(0.0f)}).f - 3.14159265f) < 1e-5f);
    // the overloads that take objects
    TEST_REQUIRE(s.Call("rotate1", {F(1.0f)}).f == 2.0f);
    TEST_REQUIRE(s.Call("rotate2", {F(1.0f), F(5.0f)}).f == 6.0f);

    // The instructions that a function of a library compiles to: the instruction, not a call
    {
        const auto listing = Disassemble(s.program);
        TEST_REQUIRE(Contains(listing, "ADD_F"));
        TEST_REQUIRE(Contains(listing, "CALL_NATIVE"));
        uint32_t index = 0;
        TEST_REQUIRE(s.program.FindFunction("add", &index));
        for (const auto& instr : s.program.functions[index].code)
            TEST_REQUIRE(instr.GetOp() != Op::CALL_NATIVE);
        TEST_REQUIRE(s.program.FindFunction("math_still", &index));
        for (const auto& instr : s.program.functions[index].code)
            TEST_REQUIRE(instr.GetOp() != Op::CALL_NATIVE);
        TEST_REQUIRE(s.program.FindFunction("clamp_f", &index));
        bool calls = false;
        for (const auto& instr : s.program.functions[index].code)
            calls = calls || instr.GetOp() == Op::CALL_NATIVE;
        TEST_REQUIRE(calls);
    }

    // The mistakes of the script in a library function are errors of the script, with the name
    {
        g_foos[0] = Foo();
        auto error = s.CallError("narrow", {I(300)});
        TEST_REQUIRE(Contains(error, "physics.Narrow: the value 300 is out of range"));
        TEST_REQUIRE(Contains(error, "at narrow"));
        error = s.CallError("fail", {F(-1.0f)});
        TEST_REQUIRE(Contains(error, "physics.Fail: a negative number"));
        error = s.CallError("fail_deep", {F(-1.0f)});
        TEST_REQUIRE(Contains(error, "at fail_deep"));
        TEST_REQUIRE(Contains(error, "at fail\n") || Contains(error, "at fail ("));
        TEST_REQUIRE(Contains(s.CallError("count_of", {MakeSlot(static_cast<void*>(nullptr))}), "physics.CountOf: argument 1 is nil"));
        TEST_REQUIRE(s.Call("fail", {F(2.0f)}).f == 2.0f);
        g_foos[1].value = 77;
        TEST_REQUIRE(s.Call("count_of", {MakeSlot(static_cast<void*>(&g_foos[1]))}).i == 77);
    }

    // the overload of objects is the one of the type
    TEST_REQUIRE(s.Call("use_foo", {MakeSlot(static_cast<void*>(&g_foos[0]))}).i == 1);
    TEST_REQUIRE(s.Call("use_qux", {MakeSlot(static_cast<void*>(&g_foos[0]))}).i == 2);
}

void ExpectPhysError(const std::string& source, const std::string& position, const std::string& message)
{
    const auto error = PhysError(source);
    if (error.rfind(position, 0) != 0 || error.find(message) == std::string::npos)
    {
        std::fprintf(stderr, "expected error '%s ... %s' got '%s'\nsource:\n%s\n",
                     position.c_str(), message.c_str(), error.c_str(), source.c_str());
        ++g_error_mismatches;
    }
}

void unit_test_host_libraries_errors()
{
    TEST_CASE(test::Type::Feature)

    g_error_mismatches = 0;
    // what is in a library
    ExpectPhysError("function f() : float return physics.Nothing(1.0) end", "1:", "unknown function 'physics.Nothing'");
    // (the error of a library that is not there is the one of any unknown name)
    ExpectPhysError("function f() : float return physics2.Clamp(1.0) end", "1:", "this expression cannot be called");
    ExpectPhysError("function f() : float return physics.gravity(1.0) end", "1:", "'physics.gravity' is a constant, not a function");
    ExpectPhysError("function f() : float return physics.Clamp end", "1:", "'physics.Clamp' is a function, call it with parentheses");
    ExpectPhysError("function f() : float return physics.nothing end", "1:", "unknown member 'physics.nothing'");
    ExpectPhysError("function f() : float return physics end", "1:", "'physics' is a library, use it like physics.name");
    ExpectPhysError("function f() physics = 1 end", "1:", "");

    // the arguments
    ExpectPhysError("function f() : float return physics.Clamp(1.0) end", "1:", "'physics.Clamp' takes 3 arguments but 1 is given");
    ExpectPhysError("function f() : float return physics.Rotate() end", "1:", "'physics.Rotate' takes 1 argument but 0 are given");
    ExpectPhysError("function f() : float return physics.Rotate(1.0, 2.0, 3.0) end", "1:", "'physics.Rotate' takes 1 argument but 3 are given");
    ExpectPhysError("function f(float a) : float return physics.Clamp(a, 0, 1) end", "1:", "argument 2 of 'physics.Clamp' must be float but it is int");
    ExpectPhysError("function f(float a, int b) : float return physics.Clamp(a, 0.0, b) end", "1:", "argument 3 of 'physics.Clamp' must be float but it is int");
    ExpectPhysError("function f() : float return physics.Clamp(7u, 0u, 9u) end", "1:", "'physics.Clamp' cannot be used with unsigned");
    ExpectPhysError("function f() : int return physics.Scale(3000000000) end", "1:", "'physics.Scale' cannot be used with unsigned");
    ExpectPhysError("function f(vec3 a) : vec2 return physics.Reflect(a, a) end", "1:", "argument 1 of 'physics.Reflect' must be vec2 but it is vec3");
    ExpectPhysError("function f(vec2 a, vec3 b) : vec2 return physics.Reflect(a, b) end", "1:", "argument 2 of 'physics.Reflect' must be vec2 but it is vec3");
    ExpectPhysError("function f() : float return physics.Scale(true) end", "1:", "'physics.Scale' cannot be used with bool");
    ExpectPhysError("function f() : int return physics.Scale(2.5) end", "1:", "the returned value must be int but it is float");
    ExpectPhysError("function f() : float return physics.Poke(1) end", "1:", "this call doesn't return a value");
    ExpectPhysError("function f(FooRef a) : int return physics.CountOf(1) end", "1:", "argument 1 of 'physics.CountOf' must be Foo but it is int");
    // a nil fits both of the overloads
    // (a native that takes a value is never given nil)
    ExpectPhysError("function f() : int return physics.Use(nil) end", "1:", "'physics.Use' cannot be used with nil");

    // the names of the libraries are not for the script's own use
    ExpectPhysError("physics = 1", "1:", "");
    ExpectPhysError("int physics = 1", "1:", "'physics' is the name of a library and cannot be used as a name");
    ExpectPhysError("function physics() end", "1:", "'physics' is the name of a library and cannot be used as a name");
    ExpectPhysError("function f() int physics = 1 end", "1:", "'physics' is the name of a library and cannot be used as a name");
    ExpectPhysError("function f(int math) end", "1:", "'math' is the name of a library and cannot be used as a name");
    ExpectPhysError("import('Other') as physics", "1:", "'physics' is the name of a library and cannot be used as a name");
    TEST_REQUIRE(g_error_mismatches == 0);

    // A library that the host hasn't bound is not there: the script cannot use what the host
    // doesn't give. (Here the host binds no math.)
    {
        Registry registry;
        BindObjects(registry);
        CompileOptions options;
        options.registry = &registry;
        Program program;
        Error error;
        TEST_REQUIRE(!Compile("function f(float a) : float return math.sin(a) end", options, &program, &error));
        TEST_REQUIRE(Contains(error.Format(), "this expression cannot be called"));
        // and so a script can use the name for its own
        TEST_REQUIRE(Compile("int math = 1\nfunction f() : int return math end", options, &program, &error));
        // no registry at all is the same
        CompileOptions bare;
        Program program2;
        TEST_REQUIRE(!Compile("function f(float a) : float return math.sin(a) end", bare, &program2, &error));
        TEST_REQUIRE(Contains(error.Format(), "this expression cannot be called"));
    }
}

void unit_test_matrix_transforms()
{
    TEST_CASE(test::Type::Feature)

    MatScript s(R"(
        function t4(mat4 m, vec3 v) : mat4 return math.translate(m, v) end
        function s4(mat4 m, vec3 v) : mat4 return math.scale(m, v) end
        function r4(mat4 m, float a, vec3 axis) : mat4 return math.rotate(m, a, axis) end
        function t3(mat3 m, vec2 v) : mat3 return math.translate(m, v) end
        function s3(mat3 m, vec2 v) : mat3 return math.scale(m, v) end
        function r3(mat3 m, float a) : mat3 return math.rotate(m, a) end
        function ortho_literals() : mat4 return math.ortho(0.0, 800.0, 600.0, 0.0) end
        function ortho4(float l, float r, float b, float t) : mat4 return math.ortho(l, r, b, t) end
        function ortho6(float l, float r, float b, float t, float n, float f) : mat4 return math.ortho(l, r, b, t, n, f) end
        function persp(float fovy, float aspect, float n, float f) : mat4 return math.perspective(fovy, aspect, n, f) end
        function persp_literals() : mat4 return math.perspective(1.0, 1.5, 0.1, 100.0) end
        function chain() : mat4
            return math.rotate(math.translate(mat4(), vec3(1.0, 2.0, 3.0)), 0.5, vec3(0.0, 0.0, 1.0))
        end
        function point2d(vec2 p, vec2 t, float a, vec2 sc) : vec2
            mat3 m = math.rotate(math.translate(mat3(), t), a)
            m = math.scale(m, sc)
            vec3 r = m * vec3(p.x, p.y, 1.0)
            return vec2(r.x, r.y)
        end
        function view_projection(float aspect) : mat4
            mat4 projection = math.perspective(1.0, aspect, 0.1, 100.0)
            mat4 view = math.translate(mat4(), vec3(0.0, 0.0, -5.0))
            return projection * view
        end

        function translation_of(mat4 m) : vec3
            Decomposition d = math.decompose(m)
            return d.translation
        end
        function scaling_of(mat4 m) : vec3
            Decomposition d = math.decompose(m)
            return d.scaling
        end
        function rotation_of(mat4 m) : mat3
            Decomposition d = math.decompose(m)
            return d.rotation
        end
        function ok_of(mat4 m) : bool
            Decomposition d = math.decompose(m)
            return d.ok
        end
        function skew_of(mat4 m) : vec3 return math.decompose(m).skew end
        function perspective_of(mat4 m) : vec4 return math.decompose(m).perspective end
        function direct(mat4 m) : vec3 return math.decompose(m).translation end
        function round_trip(vec3 t, float a, vec3 axis, vec3 sc) : mat4
            mat4 m = math.translate(mat4(), t) * math.rotate(mat4(), a, axis)
            m = math.scale(m, sc)
            Decomposition d = math.decompose(m)
            mat4 r = mat4(vec4(d.rotation:Column(0).x, d.rotation:Column(0).y, d.rotation:Column(0).z, 0.0),
                          vec4(d.rotation:Column(1).x, d.rotation:Column(1).y, d.rotation:Column(1).z, 0.0),
                          vec4(d.rotation:Column(2).x, d.rotation:Column(2).y, d.rotation:Column(2).z, 0.0),
                          vec4(0.0, 0.0, 0.0, 1.0))
            return math.translate(mat4(), d.translation) * r * math.scale(mat4(), d.scaling)
        end
        function many(int n) : float
            float total = 0.0
            for int i = 1, n do
                Decomposition d = math.decompose(mat4())
                total = total + d.scaling.x
            end
            return total
        end
    )");

    std::mt19937 rng(23);
    const auto vec = [](const auto& v) {
        Slot slot = MakeSlot(0);
        for (int i=0; i<v.length(); ++i)
            slot.v[i] = v[i];
        return slot;
    };
    const auto sameVec = [](const Slot& slot, const auto& v, float tolerance = 1e-4f) {
        for (int i=0; i<v.length(); ++i)
        {
            if (!Close(slot.v[i], v[i], tolerance))
                return false;
        }
        return true;
    };
    std::uniform_real_distribution<float> dist(-3.0f, 3.0f);
    for (int round=0; round<30; ++round)
    {
        const auto m4 = RandomMatrix<glm::mat4>(rng);
        const auto m3 = RandomMatrix<glm::mat3>(rng);
        const glm::vec3 v3(dist(rng), dist(rng), dist(rng));
        const glm::vec2 v2(dist(rng), dist(rng));
        const float angle = dist(rng);
        const glm::vec3 axis = glm::normalize(glm::vec3(dist(rng), dist(rng), dist(rng)));

        TEST_REQUIRE(Same(s.Call("t4", Join(Slots(m4), {vec(v3)}), 4), glm::translate(m4, v3)));
        TEST_REQUIRE(Same(s.Call("s4", Join(Slots(m4), {vec(v3)}), 4), glm::scale(m4, v3)));
        TEST_REQUIRE(Same(s.Call("r4", Join(Join(Slots(m4), {MakeSlot(angle)}), {vec(axis)}), 4), glm::rotate(m4, angle, axis)));
        TEST_REQUIRE(Same(s.Call("t3", Join(Slots(m3), {vec(v2)}), 3), glm::translate(m3, v2)));
        TEST_REQUIRE(Same(s.Call("s3", Join(Slots(m3), {vec(v2)}), 3), glm::scale(m3, v2)));
        TEST_REQUIRE(Same(s.Call("r3", Join(Slots(m3), {MakeSlot(angle)}), 3), glm::rotate(m3, angle)));

        const float l = dist(rng) - 4.0f, r = dist(rng) + 4.0f, b = dist(rng) - 4.0f, t = dist(rng) + 4.0f;
        const float n = 0.1f + std::fabs(dist(rng)), f = n + 10.0f + std::fabs(dist(rng));
        TEST_REQUIRE(Same(s.Call("ortho4", {MakeSlot(l), MakeSlot(r), MakeSlot(b), MakeSlot(t)}, 4), glm::ortho(l, r, b, t)));
        TEST_REQUIRE(Same(s.Call("ortho6", {MakeSlot(l), MakeSlot(r), MakeSlot(b), MakeSlot(t), MakeSlot(n), MakeSlot(f)}, 4),
                          glm::ortho(l, r, b, t, n, f)));
        const float fovy = 0.3f + std::fabs(dist(rng)) * 0.4f, aspect = 0.5f + std::fabs(dist(rng));
        TEST_REQUIRE(Same(s.Call("persp", {MakeSlot(fovy), MakeSlot(aspect), MakeSlot(n), MakeSlot(f)}, 4),
                          glm::perspective(fovy, aspect, n, f)));
        TEST_REQUIRE(Same(s.Call("view_projection", {MakeSlot(aspect)}, 4),
                          glm::perspective(1.0f, aspect, 0.1f, 100.0f) * glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -5))));
        const auto p = glm::vec2(dist(rng), dist(rng)), sc = glm::vec2(0.5f + std::fabs(dist(rng)), 0.5f + std::fabs(dist(rng)));
        {
            glm::mat3 m = glm::rotate(glm::translate(glm::mat3(1.0f), v2), angle);
            m = glm::scale(m, sc);
            const auto e = glm::vec2(m * glm::vec3(p, 1.0f));
            TEST_REQUIRE(sameVec(s.Call("point2d", {vec(p), vec(v2), MakeSlot(angle), vec(sc)})[0], e));
        }

        // taking a transform apart: the parts that it was made of come out
        const glm::vec3 scale3(0.5f + std::fabs(dist(rng)), 0.5f + std::fabs(dist(rng)), 0.5f + std::fabs(dist(rng)));
        const glm::mat4 rotation = glm::rotate(glm::mat4(1.0f), angle, axis);
        const glm::mat4 composed = glm::scale(glm::translate(glm::mat4(1.0f), v3) * rotation, scale3);
        TEST_REQUIRE(sameVec(s.Call("translation_of", Slots(composed))[0], v3, 1e-3f));
        TEST_REQUIRE(sameVec(s.Call("scaling_of", Slots(composed))[0], scale3, 1e-3f));
        TEST_REQUIRE(Same(s.Call("rotation_of", Slots(composed), 3), glm::mat3(rotation), 1e-3f));
        TEST_REQUIRE(s.Call("ok_of", Slots(composed))[0].i == 1);
        TEST_REQUIRE(sameVec(s.Call("direct", Slots(composed))[0], v3, 1e-3f));
        TEST_REQUIRE(Same(s.Call("round_trip", {vec(v3), MakeSlot(angle), vec(axis), vec(scale3)}, 4), composed, 1e-3f));
    }

    // (the identity)
    TEST_REQUIRE(sameVec(s.Call("scaling_of", Slots(glm::mat4(1.0f)))[0], glm::vec3(1.0f)));
    TEST_REQUIRE(sameVec(s.Call("translation_of", Slots(glm::mat4(1.0f)))[0], glm::vec3(0.0f)));
    TEST_REQUIRE(Same(s.Call("rotation_of", Slots(glm::mat4(1.0f)), 3), glm::mat3(1.0f)));
    TEST_REQUIRE(sameVec(s.Call("skew_of", Slots(glm::mat4(1.0f)))[0], glm::vec3(0.0f)));
    TEST_REQUIRE(sameVec(s.Call("perspective_of", Slots(glm::mat4(1.0f)))[0], glm::vec4(0, 0, 0, 1)));
    // and a matrix that is not a transform: the parts are the defaults and ok says so
    TEST_REQUIRE(s.Call("ok_of", Slots(glm::mat4(0.0f)))[0].i == 0);
    TEST_REQUIRE(sameVec(s.Call("scaling_of", Slots(glm::mat4(0.0f)))[0], glm::vec3(1.0f)));
    TEST_REQUIRE(Same(s.Call("rotation_of", Slots(glm::mat4(0.0f)), 3), glm::mat3(1.0f)));

    // literals and a chain of calls
    TEST_REQUIRE(Same(s.Call("ortho_literals", {}, 4), glm::ortho(0.0f, 800.0f, 600.0f, 0.0f)));
    TEST_REQUIRE(Same(s.Call("persp_literals", {}, 4), glm::perspective(1.0f, 1.5f, 0.1f, 100.0f)));
    TEST_REQUIRE(Same(s.Call("chain", {}, 4),
                      glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(1, 2, 3)), 0.5f, glm::vec3(0, 0, 1))));

    // the mistakes of a script are the errors of the script, not asserts of glm
    {
        const auto error = s.CallError("persp", {MakeSlot(1.0f), MakeSlot(0.0f), MakeSlot(0.1f), MakeSlot(10.0f)});
        TEST_REQUIRE(Contains(error, "math.perspective: the aspect ratio is zero"));
        TEST_REQUIRE(Contains(error, "at persp"));
        // the others give what the maths gives, they don't stop
        const auto a = s.Call("r4", Join(Join(Slots(glm::mat4(1.0f)), {MakeSlot(1.0f)}), {MakeSlot(0.0f, 0.0f, 0.0f)}), 4);
        (void)a;
        (void)s.Call("ortho4", {MakeSlot(1.0f), MakeSlot(1.0f), MakeSlot(0.0f), MakeSlot(1.0f)}, 4);
        (void)s.Call("persp", {MakeSlot(1.0f), MakeSlot(1.0f), MakeSlot(1.0f), MakeSlot(1.0f)}, 4);
    }
    // the objects are in the memory of the call: a script that makes too many is stopped
    TEST_REQUIRE(s.Call("many", {MakeSlot(1000)})[0].f == 1000.0f);
    TEST_REQUIRE(Contains(s.CallError("many", {MakeSlot(2000000)}), "too many objects or used too much memory"));
    TEST_REQUIRE(s.Call("many", {MakeSlot(10)})[0].f == 10.0f);
}

void unit_test_matrix_transform_errors()
{
    TEST_CASE(test::Type::Feature)

    g_error_mismatches = 0;
    ExpectError("function f(mat4 m, vec2 v) : mat4 return math.translate(m, v) end", "1:", "argument 2 of 'math.translate' must be vec3 but it is vec2");
    ExpectError("function f(mat3 m, vec3 v) : mat3 return math.scale(m, v) end", "1:", "argument 2 of 'math.scale' must be vec2 but it is vec3");
    ExpectError("function f(mat4 m) : mat4 return math.translate(m) end", "1:", "'math.translate' takes 2 arguments but 1 is given");
    ExpectError("function f(mat2 m, vec2 v) : mat2 return math.translate(m, v) end", "1:", "'math.translate' cannot be used with mat2");
    ExpectError("function f(mat4 m) : mat4 return math.rotate(m, 1.0) end", "1:", "argument 1 of 'math.rotate' must be mat3 but it is mat4");
    ExpectError("function f(mat4 m, vec3 v) : mat4 return math.rotate(m, 1, v) end", "1:", "argument 2 of 'math.rotate' must be float but it is int");
    ExpectError("function f() : mat4 return math.ortho(0.0, 1.0, 2.0) end", "1:", "'math.ortho' takes 4 arguments but 3 are given");
    ExpectError("function f(int a) : mat4 return math.perspective(1.0, a, 1.0, 2.0) end", "1:", "argument 2 of 'math.perspective' must be float but it is int");
    ExpectError("function f(mat3 m) : vec3 return math.decompose(m).translation end", "1:", "argument 1 of 'math.decompose' must be mat4 but it is mat3");
    ExpectError("function f(mat4 m) : vec3 return math.decompose(m).nothing end", "1:", "the type 'Decomposition' has no field 'nothing'");
    ExpectError("function f(mat4 m) Decomposition d = math.decompose(m) d.ok = true end", "1:", "the field 'ok' of 'Decomposition' is read-only");
    ExpectError("function f(mat4 m) : vec3 return math.decompose(m):translation() end", "1:", "the type 'Decomposition' has no method 'translation'");
    ExpectError("Decomposition kept", "1:", "a script variable cannot hold a Decomposition, the value lives only for the call");
    ExpectError("function f() : mat4 return math.decompose(mat4()) end", "1:", "the returned value must be mat4 but it is Decomposition");
    ExpectError("function f() : Decomposition return Decomposition() end", "1:", "the host has not given 'Decomposition' a constructor");
    TEST_REQUIRE(g_error_mismatches == 0);
}

void unit_test_compile_utf8_strings()
{
    TEST_CASE(test::Type::Feature)

    // A string is UTF-8 encoded text and the language works on the bytes: a literal that has
    // characters that are not ASCII goes through the compiler and the VM as it is, the length is
    // the number of bytes and the comparisons compare the bytes.
    Script s(u8R"(
        function text() : string return 'héllo wörld ✓ 日本語' end
        function joined(string a) : string return a .. ' → ' .. 'ÿ' end
        function bytes(string a) : unsigned return a:len() end
        function e_acute() : unsigned return 'é':len() end
        function euro() : unsigned return '€':len() end
        function emoji() : unsigned return '😀':len() end
        function ascii() : unsigned return 'abc':len() end
        function less(string a, string b) : bool return a < b end
        function same(string a, string b) : bool return a == b end
        -- a comment with ö and ✓ in it
        function after_comment() : int return 1 end
    )");
    const auto view = [](const Slot& slot) { return std::string(slot.s.data, slot.s.size); };
    const std::string expected = "h\xc3\xa9llo w\xc3\xb6rld \xe2\x9c\x93 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e";
    TEST_REQUIRE(view(s.Call("text")) == expected);
    TEST_REQUIRE(s.Call("e_acute").u == 2u);
    TEST_REQUIRE(s.Call("euro").u == 3u);
    TEST_REQUIRE(s.Call("emoji").u == 4u);
    TEST_REQUIRE(s.Call("ascii").u == 3u);
    TEST_REQUIRE(s.Call("after_comment").i == 1);
    // (the strings that the host gives are bytes too)
    const std::string given = "\xc3\xa4\xc3\xb6";
    Slot arg = MakeSlot(StringRef {given.data(), static_cast<uint32_t>(given.size())});
    TEST_REQUIRE(s.Call("bytes", {arg}).u == 4u);
    TEST_REQUIRE(view(s.Call("joined", {arg})) == given + " \xe2\x86\x92 \xc3\xbf");
    // the order is the order of the bytes: 'z' (0x7a) comes before 'é' (0xc3 0xa9)
    const std::string z = "z", e = "\xc3\xa9";
    Slot sz = MakeSlot(StringRef {z.data(), 1});
    Slot se = MakeSlot(StringRef {e.data(), 2});
    TEST_REQUIRE(s.Call("less", {sz, se}).i == 1);
    TEST_REQUIRE(s.Call("less", {se, sz}).i == 0);
    TEST_REQUIRE(s.Call("same", {se, se}).i == 1);
    TEST_REQUIRE(s.Call("same", {sz, se}).i == 0);
}

void unit_test_math_round_lerp_min_max()
{
    TEST_CASE(test::Type::Feature)

    MatScript s(R"(
        function round_f(float x) : float return math.round(x) end
        function round_d(double x) : double return math.round(x) end
        function round_int(float x) : int return int(math.round(x)) end
        function lerp2(vec2 a, vec2 b, float t) : vec2 return math.lerp(a, b, t) end
        function lerp3(vec3 a, vec3 b, float t) : vec3 return math.lerp(a, b, t) end
        function lerp4(vec4 a, vec4 b, float t) : vec4 return math.lerp(a, b, t) end
        function lerp_literals() : vec2 return math.lerp(vec2(0.0, 10.0), vec2(10.0, 20.0), 0.25) end
        function min_f(float a, float b) : float return math.min(a, b) end
        function max_f(float a, float b) : float return math.max(a, b) end
        function min_d(double a, double b) : double return math.min(a, b) end
        function max_d(double a, double b) : double return math.max(a, b) end
        function min_i(int a, int b) : int return math.min(a, b) end
        function max_u(unsigned a, unsigned b) : unsigned return math.max(a, b) end
    )");

    // the half way cases go away from zero
    for (const float x : {0.0f, 0.4f, 0.5f, 0.6f, 1.5f, 2.5f, -0.4f, -0.5f, -1.5f, -2.5f, 123456.5f, -7.49f})
    {
        TEST_REQUIRE(s.Call("round_f", {MakeSlot(x)})[0].f == std::round(x));
        TEST_REQUIRE(s.Call("round_d", {MakeSlot(static_cast<double>(x))})[0].d == std::round(static_cast<double>(x)));
    }
    TEST_REQUIRE(s.Call("round_f", {MakeSlot(2.5f)})[0].f == 3.0f);
    TEST_REQUIRE(s.Call("round_f", {MakeSlot(-2.5f)})[0].f == -3.0f);
    TEST_REQUIRE(s.Call("round_int", {MakeSlot(2.5f)})[0].i == 3);
    TEST_REQUIRE(s.Call("round_int", {MakeSlot(-0.4f)})[0].i == 0);
    TEST_REQUIRE(std::isnan(s.Call("round_f", {MakeSlot(std::nanf(""))})[0].f));

    // the interpolation is the one of glm and it is not limited to 0 ... 1
    std::mt19937 rng(31);
    std::uniform_real_distribution<float> dist(-3.0f, 3.0f);
    for (int round=0; round<40; ++round)
    {
        const glm::vec4 a(dist(rng), dist(rng), dist(rng), dist(rng)), b(dist(rng), dist(rng), dist(rng), dist(rng));
        const float t = round == 0 ? 0.0f : round == 1 ? 1.0f : dist(rng);
        const auto slot = [](const glm::vec4& v, int n) {
            Slot slot = MakeSlot(0);
            for (int i=0; i<n; ++i)
                slot.v[i] = v[i];
            return slot;
        };
        const auto r2 = s.Call("lerp2", {slot(a, 2), slot(b, 2), MakeSlot(t)})[0];
        const auto e2 = glm::mix(glm::vec2(a), glm::vec2(b), t);
        TEST_REQUIRE(Close(r2.v[0], e2.x) && Close(r2.v[1], e2.y) && r2.v[2] == 0.0f && r2.v[3] == 0.0f);
        const auto r3 = s.Call("lerp3", {slot(a, 3), slot(b, 3), MakeSlot(t)})[0];
        const auto e3 = glm::mix(glm::vec3(a), glm::vec3(b), t);
        TEST_REQUIRE(Close(r3.v[0], e3.x) && Close(r3.v[1], e3.y) && Close(r3.v[2], e3.z) && r3.v[3] == 0.0f);
        const auto r4 = s.Call("lerp4", {slot(a, 4), slot(b, 4), MakeSlot(t)})[0];
        const auto e4 = glm::mix(a, b, t);
        for (int i=0; i<4; ++i)
            TEST_REQUIRE(Close(r4.v[i], e4[i]));
        if (round == 0)
            TEST_REQUIRE(r4.v[0] == a.x);
        if (round == 1)
            TEST_REQUIRE(Close(r4.v[3], b.w));
    }
    {
        const auto r = s.Call("lerp_literals", {})[0];
        TEST_REQUIRE(r.v[0] == 2.5f && r.v[1] == 12.5f);
    }

    // min and max are std::min and std::max, the instructions too, also for NaN and the integers
    const float nan = std::nanf("");
    const float values[] = {1.0f, -2.0f, 0.0f, nan, std::numeric_limits<float>::infinity()};
    for (const float a : values)
    {
        for (const float b : values)
        {
            const auto same = [](float x, float y) { return (std::isnan(x) && std::isnan(y)) || x == y; };
            TEST_REQUIRE(same(s.Call("min_f", {MakeSlot(a), MakeSlot(b)})[0].f, std::min(a, b)));
            TEST_REQUIRE(same(s.Call("max_f", {MakeSlot(a), MakeSlot(b)})[0].f, std::max(a, b)));
            const double da = a, db = b;
            const auto d1 = s.Call("min_d", {MakeSlot(da), MakeSlot(db)})[0].d;
            const auto d2 = s.Call("max_d", {MakeSlot(da), MakeSlot(db)})[0].d;
            TEST_REQUIRE((std::isnan(d1) && std::isnan(std::min(da, db))) || d1 == std::min(da, db));
            TEST_REQUIRE((std::isnan(d2) && std::isnan(std::max(da, db))) || d2 == std::max(da, db));
        }
    }
    TEST_REQUIRE(s.Call("min_i", {MakeSlot(-3), MakeSlot(2)})[0].i == -3);
    TEST_REQUIRE(s.Call("max_u", {MakeSlot(3u), MakeSlot(4000000000u)})[0].u == 4000000000u);
}

void unit_test_math_round_lerp_errors()
{
    TEST_CASE(test::Type::Feature)

    g_error_mismatches = 0;
    ExpectError("function f(int a) : int return math.round(a) end", "1:", "'math.round' cannot be used with int");
    ExpectError("function f(vec2 a, vec3 b) : vec2 return math.lerp(a, b, 0.5) end", "1:", "argument 2 of 'math.lerp' must be vec2 but it is vec3");
    ExpectError("function f(vec2 a, vec2 b) : vec2 return math.lerp(a, b, 1) end", "1:", "argument 3 of 'math.lerp' must be float but it is int");
    ExpectError("function f(vec2 a, vec2 b) : vec2 return math.lerp(a, b) end", "1:", "'math.lerp' takes 3 arguments but 2 are given");
    ExpectError("function f(float a, float b) : float return math.lerp(a, b, 0.5) end", "1:", "'math.lerp' cannot be used with float");
    ExpectError("function f(vec2 a, vec2 b) : vec3 return math.lerp(a, b, 0.5) end", "1:", "the returned value must be vec3 but it is vec2");
    TEST_REQUIRE(g_error_mismatches == 0);
}

// The code samples of the user guide (script/doc/guide.html) are scripts that must
// compile. The guide is about the language and not about an application, its examples
// imagine a host that has items. A sample that is not meant to be compiled alone has
// the class "unchecked".
// The host that the examples of the guide imagine: an entity and the things around it. (The
// real ones are in the engine, these only have the shape that the samples use.)
namespace guide {
struct Node {
    glm::vec2 position {0.0f};
    float rotation = 0.0f;
    glm::vec2 GetTranslation() const { return position; }
    void SetTranslation(const glm::vec2& p) { position = p; }
    void SetRotation(float r) { rotation = r; }
};
struct Entity {
    Node node;
    std::string GetName() const { return "entity"; }
    bool IsDying() const { return false; }
    borrowed_ptr<Node> GetNode(size_t) { return &node; }
};
bool NodeIsDead(const Node*) { return false; }
bool EntityIsDead(const Entity*) { return false; }
struct Scene {
    Entity entity;
    borrowed_ptr<Entity> FindEntityByInstanceName(const std::string&) { return &entity; }
};
struct EntityArgs {
    std::string name;
    glm::vec2 position {0.0f};
    const std::string& GetName() const { return name; }
    void SetName(const std::string& n) { name = n; }
    glm::vec2 GetPosition() const { return position; }
    void SetPosition(const glm::vec2& p) { position = p; }
};
struct Game {
    borrowed_ptr<Entity> SpawnEntity(const EntityArgs&, const std::string&) { return nullptr; }
    void DebugPrint(const std::string&) {}
};
} // namespace guide

void unit_test_compile_compound_assignment_and_continue()
{
    TEST_CASE(test::Type::Feature)

    Script s(R"(
        int counter = 10
        float scale = 2.0

        function ints(int a) : int
            a += 5
            a -= 2
            a *= 4
            a /= 3
            return a
        end
        function unsigneds(unsigned a) : unsigned
            a += 3u
            a *= 2u
            a -= 1u
            return a
        end
        function floats(float a) : float
            a += 1.5
            a *= 2.0
            a -= 0.5
            a /= 4.0
            return a
        end
        function doubles(double a) : double
            a += 1.5
            a *= 2.0
            return a
        end
        function precedence(int a) : int
            a *= 2 + 3
            a -= 1 + 1
            return a
        end
        function globals() : float
            counter += 5
            counter *= 2
            scale *= 1.5
            scale += 1.0
            return float(counter) + scale
        end
        function vectors(vec2 v) : vec2
            v += vec2(1.0, 2.0)
            v *= 2.0
            v -= vec2(0.5, 0.5)
            v /= 2.0
            return v
        end
        function vector_component(vec3 v) : vec3
            v.x += 1.0
            v.y *= 3.0
            v.z -= 0.5
            v.x /= 2.0
            return v
        end
        function matrix(mat2 m) : vec2
            m *= 2.0
            m += mat2(1.0)
            m /= 2.0
            m -= mat2(1.0)
            return m:Column(0) + m:Column(1) * 10.0
        end
        function sum_in_loop(int n) : int
            int total = 0
            for int i = 0, n do total += i end
            return total
        end
        function same_target_twice(int a) : int
            a += a
            a *= a
            return a
        end
        function comments(int a) : int
            a += 1 -- a comment
            a -= 1 --[[ another ]]
            return a
        end

        function while_continue(int n) : int
            int i = 0
            int total = 0
            while i < n do
                i += 1
                if i % 2 == 0 then continue end
                total += i
            end
            return total
        end
        function for_continue(int n) : int
            int total = 0
            for int i = 0, n do
                if i % 3 == 0 then continue end
                total += i
            end
            return total
        end
        function for_step_continue() : int
            int total = 0
            for int i = 10, 0, -2 do
                if i == 6 then continue end
                total += i
            end
            return total
        end
        function for_float_continue() : float
            float total = 0.0
            for float x = 0.0, 3.0 do
                if x == 1.0 then continue end
                total += x
            end
            return total
        end
        function unsigned_continue() : unsigned
            unsigned total = 0u
            for unsigned i = 0u, 5u do
                if i == 2u then continue end
                total += i
            end
            return total
        end
        function nested_continue() : int
            int total = 0
            for int i = 0, 3 do
                if i == 1 then continue end
                for int j = 0, 3 do
                    if j == 2 then continue end
                    total += 1
                end
                total += 100
            end
            return total
        end
        function continue_then_break() : int
            int total = 0
            for int i = 0, 100 do
                if i < 5 then continue end
                total += i
                if i == 7 then break end
            end
            return total
        end
        function continue_in_else(int n) : int
            int total = 0
            int i = 0
            while i < n do
                i += 1
                if i < 3 then
                    total += 1
                else
                    continue
                end
                total += 10
            end
            return total
        end
        function only_continue_in_loop() : int
            int i = 0
            while i < 3 do
                i += 1
                continue
            end
            return i
        end
    )");
    TEST_REQUIRE(s.Call("ints", {I(1)}).i == ((1 + 5 - 2) * 4) / 3);
    TEST_REQUIRE(s.Call("ints", {I(-7)}).i == ((-7 + 5 - 2) * 4) / 3);
    TEST_REQUIRE(s.Call("unsigneds", {U(4)}).u == (4u + 3u) * 2u - 1u);
    TEST_REQUIRE(s.Call("floats", {F(1.0f)}).f == (((1.0f + 1.5f) * 2.0f) - 0.5f) / 4.0f);
    TEST_REQUIRE(s.Call("doubles", {MakeSlot(2.0)}).d == 7.0);
    // the whole right side is one operand: a *= 2 + 3 is a = a * (2 + 3)
    TEST_REQUIRE(s.Call("precedence", {I(4)}).i == 18);
    TEST_REQUIRE(s.Call("globals").f == 30.0f + 4.0f);
    // the state of the script is changed and kept
    TEST_REQUIRE(s.Call("globals").f == 70.0f + 7.0f);
    {
        const auto r = s.Call("vectors", {MakeSlot(1.0f, 2.0f)});
        TEST_REQUIRE(r.v[0] == ((1.0f + 1.0f) * 2.0f - 0.5f) / 2.0f);
        TEST_REQUIRE(r.v[1] == ((2.0f + 2.0f) * 2.0f - 0.5f) / 2.0f);
    }
    {
        const auto r = s.Call("vector_component", {MakeSlot(1.0f, 2.0f, 3.0f)});
        TEST_REQUIRE(r.v[0] == 1.0f);
        TEST_REQUIRE(r.v[1] == 6.0f);
        TEST_REQUIRE(r.v[2] == 2.5f);
    }
    TEST_REQUIRE(s.Call("sum_in_loop", {I(4)}).i == 10);
    TEST_REQUIRE(s.Call("same_target_twice", {I(3)}).i == 36);
    TEST_REQUIRE(s.Call("comments", {I(9)}).i == 9);

    TEST_REQUIRE(s.Call("while_continue", {I(10)}).i == 25);
    TEST_REQUIRE(s.Call("while_continue", {I(0)}).i == 0);
    TEST_REQUIRE(s.Call("for_continue", {I(10)}).i == 1 + 2 + 4 + 5 + 7 + 8 + 10);
    TEST_REQUIRE(s.Call("for_step_continue").i == 10 + 8 + 4 + 2 + 0);
    TEST_REQUIRE(s.Call("for_float_continue").f == 0.0f + 2.0f + 3.0f);
    TEST_REQUIRE(s.Call("unsigned_continue").u == 0u + 1u + 3u + 4u + 5u);
    TEST_REQUIRE(s.Call("nested_continue").i == 3 * 3 + 100 * 3);
    TEST_REQUIRE(s.Call("continue_then_break").i == 5 + 6 + 7);
    TEST_REQUIRE(s.Call("continue_in_else", {I(10)}).i == 2 * 11);
    TEST_REQUIRE(s.Call("only_continue_in_loop").i == 3);

    {
        // [[1, 2], [3, 4]] * 2 + 1 / 2 - 1 is [[0.5, 2], [3, 3.5]]
        const auto r = s.Call("matrix", {MakeSlot(1.0f, 2.0f), MakeSlot(3.0f, 4.0f)});
        TEST_REQUIRE(r.v[0] == 0.5f + 30.0f);
        TEST_REQUIRE(r.v[1] == 2.0f + 35.0f);
    }

    // errors
    ExpectError("function f() continue end", "1:14:", "'continue' is not inside a loop");
    ExpectError("function f() if true then continue end end", "1:27:", "'continue' is not inside a loop");
    // continue is only for the loop that it is written in, and a loop that has ended is not one
    ExpectError("function f() while true do end continue end", "1:32:", "'continue' is not inside a loop");
    ExpectError("function f(bool a) a += 1 end", "1:22:", "the operator '+' cannot be used with bool and int");
    ExpectError("function f(string a) a -= 'x' end", "1:24:", "the operator '-' cannot be used with string and string");
    ExpectError("function f(int a, float b) a += b end", "1:30:", "cannot be used with int and float");
    ExpectError("function f(float a) a /= true end", "1:23:", "the operator '/' cannot be used with float and bool");
    ExpectError("function f(NodeRef n) n += n end", "1:25:", "cannot be used with NodeRef and NodeRef");
    // the target is written twice so it cannot have a call in it
    ExpectError("function f(NodeRef n) n:GetTranslation().x += 1.0 end", "1:", "cannot be a call");
    ExpectError("function f(NodeRef n) n:Self().x += 1.0 end", "1:", "cannot be a call");
    ExpectError("function f() Twice(1.0) += 1.0 end", "1:", "cannot be a call");
    ExpectError("function f() 5 += 1 end", "1:14:", "cannot be a call");
    // a loop variable cannot be assigned
    ExpectError("function f() for int i = 0, 3 do i += 1 end end", "1:34:", "cannot assign to the loop variable 'i'");
    // there is no %=
    ExpectError("function f(int a) a %= 2 end", "1:19:", "this expression is not a statement");
    // ++ is not an operator
    ExpectError("function f(int a) a++ end", "1:19:", "this expression is not a statement");
    // += needs a value
    ExpectError("function f(int a) a += end", "1:24:", "expected an expression but found 'end'");
    // a name that was a continue
    ExpectError("function f() int continue = 1 end", "1:18:", "but found 'continue'");
}

void unit_test_compile_user_guide()
{
    TEST_CASE(test::Type::Feature)

#if defined(DETONATOR_UNIT_TEST_WASM_BUILD)
    // the example scripts and the user guide are files of the source tree, which
    // the browser does not have.
    return;
#endif

    Registry registry;
    BindMathLibrary(registry);
    registry.BindClass<guide::Node, &guide::NodeIsDead>("EntityNode", Usage::Ref);
    registry.BindMethod<&guide::Node::GetTranslation>("EntityNode.GetTranslation");
    registry.BindMethod<&guide::Node::SetTranslation>("EntityNode.SetTranslation");
    registry.BindMethod<&guide::Node::SetRotation>("EntityNode.SetRotation");
    registry.BindClass<guide::Entity, &guide::EntityIsDead>("Entity", Usage::Ref);
    registry.BindMethod<&guide::Entity::GetName>("Entity.GetName");
    registry.BindMethod<&guide::Entity::IsDying>("Entity.IsDying");
    registry.BindMethod<&guide::Entity::GetNode>("Entity.GetNode");
    registry.BindClass<guide::Scene>("Scene", Usage::Ref);
    registry.BindMethod<&guide::Scene::FindEntityByInstanceName>("Scene.FindEntityByInstanceName");
    registry.BindGlobal<guide::Scene>("Scene");
    registry.BindClass<guide::EntityArgs>("EntityArgs", Usage::Value);
    registry.BindConstructor<guide::EntityArgs>();
    registry.BindField<&guide::EntityArgs::GetName, &guide::EntityArgs::SetName>("EntityArgs.name");
    registry.BindField<&guide::EntityArgs::GetPosition, &guide::EntityArgs::SetPosition>("EntityArgs.position");
    registry.BindClass<guide::Game>("Game", Usage::Ref);
    registry.BindMethod<&guide::Game::SpawnEntity>("Game.SpawnEntity");
    registry.BindMethod<&guide::Game::DebugPrint>("Game.DebugPrint");
    registry.BindGlobal<guide::Game>("Game");

    std::string path = SCRIPT_EXAMPLES_DIR;
    path += "/../doc/guide.html";
    std::ifstream in(path, std::ios::binary);
    TEST_REQUIRE(in.good());
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string html = buffer.str();

    const auto unescape = [](std::string text) {
        for (const auto& pair : {std::make_pair(std::string("&lt;"), std::string("<")),
                                 std::make_pair(std::string("&gt;"), std::string(">")),
                                 std::make_pair(std::string("&amp;"), std::string("&"))})
        {
            for (size_t pos = text.find(pair.first); pos != std::string::npos; pos = text.find(pair.first, pos + 1))
                text.replace(pos, pair.first.size(), pair.second);
        }
        return text;
    };

    size_t checked = 0;
    const std::string open = "<pre class=\"c4\"><code>";
    for (size_t pos = html.find(open); pos != std::string::npos; pos = html.find(open, pos + 1))
    {
        const auto begin = pos + open.size();
        const auto end   = html.find("</code>", begin);
        TEST_REQUIRE(end != std::string::npos);
        const auto source = unescape(html.substr(begin, end - begin));
        CompileOptions options;
        options.registry = &registry;
        Program program;
        Error error;
        if (!Compile(source, options, &program, &error))
            std::fprintf(stderr, "guide sample %zu does not compile: %s\n--\n%s\n", checked, error.Format().c_str(), source.c_str());
        TEST_REQUIRE(Compile(source, options, &program, &error));
        std::string verify_error;
        VM vm(64 * 1024, 256);
        TEST_REQUIRE(vm.Load(&program, &verify_error));
        ++checked;
    }
    TEST_REQUIRE(checked >= 13);

    // The reference of the math library has a row for every function and constant that the
    // library has, and only for those: a function that is added to the library has to be written
    // in the guide, and the guide can't describe a function that isn't there.
    std::set<std::string> documented;
    const std::string marker = "id=\"math-";
    for (size_t pos = html.find(marker); pos != std::string::npos; pos = html.find(marker, pos + 1))
    {
        const auto begin = pos + marker.size();
        const auto end   = html.find('"', begin);
        TEST_REQUIRE(end != std::string::npos);
        documented.insert(html.substr(begin, end - begin));
    }
    std::set<std::string> in_library;
    for (uint32_t i=0; i<registry.Count(); ++i)
    {
        if (registry.Get(i).library == "math")
            in_library.insert(registry.Get(i).function);
    }
    in_library.insert("pi");
    TEST_REQUIRE(registry.FindConstant("math", "pi"));
    for (const auto& name : in_library)
    {
        if (!documented.count(name))
            std::fprintf(stderr, "math.%s is not in the reference of the guide\n", name.c_str());
        TEST_REQUIRE(documented.count(name));
    }
    for (const auto& name : documented)
    {
        if (!in_library.count(name))
            std::fprintf(stderr, "the guide describes math.%s that doesn't exist\n", name.c_str());
        TEST_REQUIRE(in_library.count(name));
    }
}

void unit_test_compile_examples()
{
    TEST_CASE(test::Type::Feature)

#if defined(DETONATOR_UNIT_TEST_WASM_BUILD)
    // the example scripts and the user guide are files of the source tree, which
    // the browser does not have.
    return;
#endif

    const std::string dir = SCRIPT_EXAMPLES_DIR;
    const auto read = [&](const std::string& name) {
        std::ifstream in(dir + "/" + name);
        TEST_REQUIRE(in.good());
        std::stringstream buffer;
        buffer << in.rdbuf();
        return buffer.str();
    };
    const Loader loader = [&](const std::string& path, std::string* source) {
        std::ifstream in(dir + "/" + path + ".c4");
        if (!in)
            return false;
        std::stringstream buffer;
        buffer << in.rdbuf();
        *source = buffer.str();
        return true;
    };

    // the language tour, with the script that it includes
    {
        Script s(read("basics.c4"), loader);
        TEST_REQUIRE(s.Call("Fib", {I(15)}).i == 610);
        TEST_REQUIRE(s.Call("Sum", {I(100)}).i == 5050);
        TEST_REQUIRE(s.Call("Evens", {I(10)}).i == 6);
        TEST_REQUIRE(s.Call("Countdown", {F(3.0f), F(1.0f)}).f == 0.0f);
        TEST_REQUIRE(s.Call("Logic", {I(1), I(2), F(0.5f)}).i == 1);
        TEST_REQUIRE(s.Call("Logic", {I(5), I(5), F(0.0f)}).i == 0);
        TEST_REQUIRE(s.Call("Hypot2", {F(3.0f), F(4.0f)}).f == 25.0f);
        TEST_REQUIRE(s.Call("CommonCalls").i == 2);
        s.Call("Nothing");
    }

    // The entity update of the benchmark against the same thing in C++.
    {
        Script s(read("entity_update.c4"));
        Node script_node, ref_node;
        float game_time = 0.0f;
        const float dt = 1.0f / 60.0f;
        for (int frame=0; frame<500; ++frame)
        {
            game_time += dt;
            s.Call("Update", {O(&script_node), F(game_time), F(dt)});

            const float t = std::fmod(game_time, 20.0f) / 20.0f;
            const float x = std::sin(t * 6.2831853f);
            const float angle = ref_node.GetAngle() + 2.0f * dt * x;
            const glm::vec2 pos = glm::vec2(0.0f, 0.0f) + glm::vec2(std::cos(angle), std::sin(angle)) * 250.0f;
            ref_node.SetAngle(angle);
            ref_node.SetTranslation(pos);
            ref_node.SetRotation(angle - 1.5707963f);

            TEST_REQUIRE(SameFloat(script_node.angle, ref_node.angle));
            TEST_REQUIRE(SameFloat(script_node.pos.x, ref_node.pos.x));
            TEST_REQUIRE(SameFloat(script_node.pos.y, ref_node.pos.y));
            TEST_REQUIRE(SameFloat(script_node.rotation, ref_node.rotation));
        }
    }
}

void unit_test_compile_include()
{
    TEST_CASE(test::Type::Feature)

    std::map<std::string, std::string> files;
    int loads = 0;
    const Loader loader = [&](const std::string& path, std::string* source) {
        const auto it = files.find(path);
        if (it == files.end())
            return false;
        ++loads;
        *source = it->second;
        return true;
    };

    files["common"] = "int shared = 5\nfunction Twice(int x) : int return x * 2 end";
    {
        Script s("include('common')\nfunction f() : int return Twice(shared) end", loader);
        TEST_REQUIRE(s.Call("f").i == 10);
        TEST_REQUIRE(s.Call("Twice", {I(4)}).i == 8);
    }

    // a script that is included by several others is included once.
    files["a"] = "include('c')\nfunction FromA() : int return Base() + 1 end";
    files["b"] = "include('c')\nfunction FromB() : int return Base() + 2 end";
    files["c"] = "int base = 100\nfunction Base() : int base = base + 1 return base end";
    loads = 0;
    {
        Script s("include('a')\ninclude('b')\nfunction f() : int return FromA() + FromB() end", loader);
        TEST_REQUIRE(loads == 3);
        // c has a single copy of its state. (101 + 1) + (102 + 2)
        TEST_REQUIRE(s.Call("f").i == 206);
    }

    // the variables of the included scripts are initialized first, and each
    // script's variables in the order that they are written.
    files["first"] = "int one = 1";
    {
        Script s("include('first')\nint two = one + 1\nfunction f() : int return two end", loader);
        TEST_REQUIRE(s.Call("f").i == 2);
    }
    files["chain"] = "int a = 1\nint b = a + 1\nint c = b + 1";
    files["chain2"] = "include('chain')\nint d = c + 1\nint e = d + 1";
    {
        Script s("include('chain2')\nint f = e + 1\nfunction get() : int return f end", loader);
        TEST_REQUIRE(s.Call("get").i == 6);
    }

    // errors
    files["x"] = "include('y')";
    files["y"] = "include('x')";
    ExpectError("include('x')", "y:1:1:", "circular include of 'x'", loader);
    ExpectError("include('nothing')", "1:1:", "cannot load the script 'nothing'", loader);
    ExpectError("include('common')", "1:1:", "cannot load the script 'common'", Loader());
    // an error in the included script says which script it is in
    files["bad"] = "function f() : int\n  return 1.5\nend";
    {
        const auto error = CompileError("include('bad')", loader);
        TEST_REQUIRE(error.rfind("bad:2:10:", 0) == 0);
        TEST_REQUIRE(error.find("the returned value must be int") != std::string::npos);
    }
    files["syntax"] = "function f(\nend";
    {
        const auto error = CompileError("include('syntax')", loader);
        TEST_REQUIRE(error.rfind("syntax:", 0) == 0);
    }
    // the same name in two scripts
    files["dup"] = "function Twice(int x) : int return x end";
    ExpectError("include('common')\ninclude('dup')", "", "already the name of a function", loader);
}

void unit_test_compile_errors()
{
    TEST_CASE(test::Type::Feature)

    // the mismatches are all reported before the test fails.
    ExpectError("function f(int a, float b) : float return a + b end", "1:45:",
                "the operator '+' cannot be used with int and float, convert one of them first");
    ExpectError("function f() : int return 1.5 end", "1:27:", "the returned value must be int but it is float (convert it with int(...))");
    ExpectError("function f() : float return 1 end", "1:29:", "the returned value must be float but it is int (convert it with float(...))");
    ExpectError("function f() : int return y end", "1:27:", "unknown name 'y'");
    ExpectError("function g(int a) : int return a end\nfunction f() : int return g(1, 2) end", "2:27:", "'g' takes 1 argument but 2 are given");
    ExpectError("function g(int a, int b) : int return a end\nfunction f() : int return g(1) end", "2:27:", "'g' takes 2 arguments but 1 is given");
    ExpectError("function g(int a) : int return a end\nfunction f() : int return g(1.5) end", "2:29:", "argument 1 of 'g' must be int but it is float");
    ExpectError("function f() : int return h(1) end", "1:27:", "unknown function 'h'");
    ExpectError("function f(int a) : int\n  if a > 0 then return 1 end\nend", "1:1:", "does not return a value on all paths");
    ExpectError("function f() return 1 end", "1:14:", "this function doesn't return a value");
    ExpectError("function f() : int return end", "1:20:", "this function must return a int");
    ExpectError("function g() end\nfunction f() : int return g() end", "2:27:", "this call doesn't return a value");
    ExpectError("function f() break end", "1:14:", "'break' is not inside a loop");
    ExpectError("function f() for int i = 0, 3 do i = 1 end end", "1:34:", "cannot assign to the loop variable 'i'");
    // color is not built in: it is an unknown type unless the host defines a class of that name
    ExpectError("function f() color c end", "1:14:", "unknown type 'color'");
    ExpectError("function f() int a = 1 int a = 2 end", "1:24:", "'a' is already declared in this block");
    ExpectError("function f(int a) int a = 2 end", "1:19:", "'a' is already declared in this block");
    ExpectError("function f(int a, int a) end", "1:19:", "the parameter 'a' is declared twice");
    ExpectError("function f() if 1 then end end", "1:17:", "the condition must be a bool but it is int");
    ExpectError("function f() while 1.5 do end end", "1:20:", "the condition must be a bool but it is float");
    ExpectError("function f() : bool return not 1 end", "1:28:", "'not' needs a bool but the value is int");
    ExpectError("function f() : bool return 1 and true end", "1:28:", "'and' needs bools but the value is int");
    ExpectError("function f() : float\n  float x = 1.0\n  return x.y\nend", "3:11:", "the type 'float' has no field 'y'");
    ExpectError("function f(vec2 v) : float return v.z end", "1:36:", "the type 'vec2' has no field 'z'");
    ExpectError("function f(vec2 v) : float return v.q end", "1:36:", "the type 'vec2' has no field 'q'");
    ExpectError("function f(FooRef x) end", "1:12:", "unknown type 'FooRef'");
    ExpectError("function f(NodeRef n) n:Nope() end", "1:24:", "the type 'NodeRef' has no method 'Nope'");
    ExpectError("function f(float x) x:Nope() end", "1:22:", "the type 'float' has no methods");
    ExpectError("function f(NodeRef n) n:SetX(1) end", "1:30:", "argument 1 of 'Node.SetX' must be float but it is int (convert it with float(...))");
    ExpectError("function f(NodeRef n) n:SetX() end", "1:24:", "'Node.SetX' takes 1 argument but 0 are given");
    ExpectError("function f(NodeRef n) : int return n:GetX() end", "1:37:", "the returned value must be int but it is float");
    ExpectError("function f(NodeRef n) float x = n:SetX(1.0) end", "1:34:", "this call doesn't return a value");
    ExpectError("function f(NodeRef n) : float return n.x end", "1:39:", "the type 'NodeRef' has no field 'x'");
    ExpectError("function f(NodeRef n) n.x = 1.0 end", "1:24:", "the type 'NodeRef' has no field 'x'");
    ExpectError("function f() : int return 5 / 0 end", "1:29:", "division by zero");
    ExpectError("function f() : int return 5 % 0 end", "1:29:", "division by zero");
    ExpectError("function f() : int return 2147483648 end", "1:27:", "the value 2147483648 does not fit in an int");
    ExpectError("function f(int s) for int i = 0, 3, s do end end", "1:37:", "the step of a for loop must be a constant");
    ExpectError("function f() for int i = 0, 3, 0 do end end", "1:32:", "the step of a for loop cannot be zero");
    ExpectError("function f() for int i = 0, 3, 1.0 do end end", "1:32:", "the step of the loop must be int but it is float");
    ExpectError("function f() for bool i = 0, 3 do end end", "1:18:", "a for loop counts with an int, an unsigned, a float or a double");
    ExpectError("function f() for int i = 0.5, 3 do end end", "1:26:", "the first value of the loop must be int");
    // a reference can be kept in a variable, the object is not a value
    TEST_REQUIRE(CompileError("NodeRef n").empty());
    ExpectError("Node n", "1:1:", "'Node' objects belong to the engine and are not values, use NodeRef");
    ExpectError("function f() end\nfunction f() end", "2:1:", "already the name of a function");
    ExpectError("int a\nfunction a() end", "2:1:", "already the name of a script variable");
    ExpectError("int a\nint a", "2:1:", "already the name of a script variable");
    ExpectError("function f() int math = 1 end", "1:14:", "'math' is the name of a library");
    ExpectError("function f() : float return math.foo(1.0) end", "1:29:", "unknown function 'math.foo'");
    ExpectError("function f() : float return math.sin(1) end", "1:38:", "'math.sin' cannot be used with int");
    ExpectError("function f() : float return math.atan2(1.0, 2) end", "1:45:", "argument 2 of 'math.atan2' must be float but it is int");
    ExpectError("function f() : float return math.sin(1.0, 2.0) end", "1:29:", "'math.sin' takes 1 argument but 2 are given");
    ExpectError("function f() : float return math.pi2 end", "1:33:", "unknown member 'math.pi2'");
    ExpectError("function f() : vec2 return vec2(1, 2) end", "1:33:", "argument 1 of 'vec2' must be float but it is int (convert it with float(...))");
    ExpectError("function f() : vec3 return vec3(1.0, 2.0) end", "1:28:", "'vec3' takes 3 arguments but 2 are given");
    ExpectError("function f() : float return math.dot(1.0, 2.0) end", "1:38:", "'math.dot' cannot be used with float");
    ExpectError("function f(vec2 a, vec3 b) : float return math.dot(a, b) end", "1:55:", "argument 2 of 'math.dot' must be vec2 but it is vec3");
    ExpectError("function f() : int\n  int x = f\n  return x\nend", "2:11:", "'f' is a function, call it with parentheses");
    ExpectError("function f() 1(2) end", "1:15:", "this expression cannot be called");
    ExpectError("function f(NodeRef n) NodeRef m end", "1:23:", "a variable of the type 'NodeRef' needs a value");
    ExpectError("function f() int a = 1 a = 2.0 end", "1:28:", "the value assigned to 'a' must be int but it is float");
    ExpectError("function f() int a = 1.5 end", "1:22:", "the value of 'a' must be int but it is float");
    ExpectError("int g = 1.5", "1:9:", "the initial value of 'g' must be int but it is float");
    ExpectError("function f() : bool return true + 1 end", "1:33:", "the operator '+' cannot be used with bool and int");
    ExpectError("function f(vec2 a, vec3 b) : vec2 return a + b end", "1:44:", "the operator '+' cannot be used with vec2 and vec3");
    ExpectError("function f(vec2 a, float b) : vec2 return b - a end", "1:45:", "the operator '-' cannot be used with float and vec2");
    ExpectError("function f(float b, vec2 a) : vec2 return b / a end", "1:45:", "the operator '/' cannot be used with float and vec2");
    ExpectError("function f(vec2 a, vec2 b) : bool return a == b end", "1:44:", "the operator '==' cannot be used with vec2 and vec2");
    ExpectError("function f(bool a, bool b) : bool return a < b end", "1:44:", "the operator '<' cannot be used with bool and bool");
    ExpectError("function f(unsigned a) : unsigned return -a end", "1:42:", "cannot negate unsigned");
    ExpectError("function f(int a, unsigned b) : bool return a < b end", "1:47:", "the operator '<' cannot be used with int and unsigned");
    ExpectError("function f(float a) : int return int(a, a) end", "1:34:", "'int' takes 1 argument but 2 are given");
    ExpectError("function f(bool a) : int return int(a) end", "1:37:", "cannot convert bool to int");
    ExpectError("function f(float a) : unsigned return unsigned(a) end", "1:48:", "cannot convert float to unsigned, convert to int first");
    ExpectError("function f(float a) : bool return bool(a) end", "1:35:", "'bool(...)' is not supported yet");
    ExpectError("function f() : int return math end", "1:27:", "'math' is a library");
    ExpectError("function f(vec2 v) v.x = 1 end", "1:26:", "the value assigned to 'x' must be float but it is int");
    ExpectError("function f(float v) v.x = 1.0 end", "1:22:", "the type 'float' has no field 'x'");
    ExpectError("function f() undefined = 1 end", "1:14:", "unknown name 'undefined'");

    // things that are fine
    TEST_REQUIRE(CompileError("function f(int a) : int\n  if a > 0 then return 1 else return 2 end\nend").empty());
    TEST_REQUIRE(CompileError("function f() for int i = 0, 3, 1 + 0 do end end").empty());
    TEST_REQUIRE(CompileError("function f() : int return -2147483648 end").empty());
    TEST_REQUIRE(CompileError("function f() : int int x = 1 if true then int x = 2 end return x end").empty());

    TEST_REQUIRE(g_error_mismatches == 0);
}

// ---------------------------------------------------------------------------
// Random programs. Generate expressions and statements, write them as source,
// evaluate them in C++ and compare with the result of the compiled program.
// This exercises the register allocation, the constant folding and the branch
// code generation with combinations that nobody would write by hand.
// ---------------------------------------------------------------------------
namespace {

enum class K { Const, Param, Local, Loop, Add, Sub, Mul, DivC, Neg, Min, Max, Abs, FromInt, Sqrt, Sin, Cos, Cmp, And, Or, Not, Var, Call };

struct Gen {
    K kind;
    int op = 0;
    int index = 0;
    int32_t ivalue = 0;
    float fvalue = 0.0f;
    std::vector<std::unique_ptr<Gen>> kids;
};
using GenPtr = std::unique_ptr<Gen>;

// the state of the generated function's variables
struct Env {
    int32_t a = 0, b = 0, c = 0;
    float x = 0.0f, y = 0.0f;
    bool p = false;
    int32_t t = 0;
    float u = 0.0f;
    int32_t i = 0;
    bool in_loop = false;
};

class Fuzzer
{
public:
    explicit Fuzzer(uint32_t seed) : mRng(seed) {}

    int Rand(int n) { return static_cast<int>(mRng() % static_cast<uint32_t>(n)); }

    GenPtr Make(K kind) { auto g = std::make_unique<Gen>(); g->kind = kind; return g; }

    GenPtr IntExpr(int depth, bool in_loop)
    {
        if (depth <= 0 || Rand(5) == 0)
        {
            switch (Rand(in_loop ? 5 : 4))
            {
                case 0: { auto g = Make(K::Const); g->ivalue = Rand(3) == 0 ? static_cast<int32_t>(mRng()) : Rand(40) - 20; return g; }
                case 1: { auto g = Make(K::Param); g->index = Rand(3); return g; }
                case 2: { return Make(K::Local); }
                case 3: { auto g = Make(K::Const); g->ivalue = Rand(100000) - 50000; return g; }
                default: return Make(K::Loop);
            }
        }
        auto g = Make(K::Add);
        switch (Rand(11))
        {
            case 0: g->kind = K::Add; break;
            case 1: g->kind = K::Sub; break;
            case 2: g->kind = K::Mul; break;
            case 3: g->kind = K::DivC; g->ivalue = Rand(2) ? Rand(7) + 1 : -(Rand(7) + 1); break;
            case 4: g->kind = K::Neg; break;
            case 5: g->kind = K::Min; break;
            case 6: g->kind = K::Max; break;
            case 7: g->kind = K::Abs; break;
            default: g->kind = K::Call; break;
        }
        g->kids.push_back(IntExpr(depth - 1, in_loop));
        if (g->kind != K::Neg && g->kind != K::Abs && g->kind != K::DivC)
            g->kids.push_back(IntExpr(depth - 1, in_loop));
        return g;
    }

    GenPtr FloatExpr(int depth, bool in_loop)
    {
        if (depth <= 0 || Rand(5) == 0)
        {
            switch (Rand(4))
            {
                case 0: { auto g = Make(K::Const); g->fvalue = static_cast<float>(Rand(2000) - 1000) / 8.0f; return g; }
                case 1: { auto g = Make(K::Param); g->index = Rand(2); return g; }
                case 2: return Make(K::Local);
                default: { auto g = Make(K::FromInt); g->kids.push_back(IntExpr(0, in_loop)); return g; }
            }
        }
        auto g = Make(K::Add);
        switch (Rand(12))
        {
            case 0: g->kind = K::Add; break;
            case 1: g->kind = K::Sub; break;
            case 2: g->kind = K::Mul; break;
            case 3: g->kind = K::DivC; g->fvalue = static_cast<float>(Rand(8) + 1) / 2.0f; break;
            case 4: g->kind = K::Neg; break;
            case 5: g->kind = K::Min; break;
            case 6: g->kind = K::Max; break;
            case 7: g->kind = K::Abs; break;
            case 8: g->kind = K::Sin; break;
            case 9: g->kind = Rand(2) ? K::Cos : K::Sqrt; break;
            default: g->kind = K::Call; break;
        }
        g->kids.push_back(FloatExpr(depth - 1, in_loop));
        if (g->kind == K::Add || g->kind == K::Sub || g->kind == K::Mul || g->kind == K::Min || g->kind == K::Max)
            g->kids.push_back(FloatExpr(depth - 1, in_loop));
        return g;
    }

    GenPtr BoolExpr(int depth, bool in_loop)
    {
        if (depth <= 0 || Rand(4) == 0)
        {
            if (Rand(4) == 0) return Make(K::Var);
            auto g = Make(K::Cmp);
            g->op = Rand(6);
            const bool is_float = Rand(2) == 0;
            g->index = is_float ? 1 : 0;
            g->kids.push_back(is_float ? FloatExpr(1, in_loop) : IntExpr(1, in_loop));
            g->kids.push_back(is_float ? FloatExpr(1, in_loop) : IntExpr(1, in_loop));
            return g;
        }
        switch (Rand(3))
        {
            case 0: { auto g = Make(K::And); g->kids.push_back(BoolExpr(depth - 1, in_loop)); g->kids.push_back(BoolExpr(depth - 1, in_loop)); return g; }
            case 1: { auto g = Make(K::Or);  g->kids.push_back(BoolExpr(depth - 1, in_loop)); g->kids.push_back(BoolExpr(depth - 1, in_loop)); return g; }
            default: { auto g = Make(K::Not); g->kids.push_back(BoolExpr(depth - 1, in_loop)); return g; }
        }
    }

    // source text
    static std::string Num(int32_t v)
    {
        if (v < 0)
            return "(0 - " + std::to_string(-static_cast<int64_t>(v)) + ")";
        return std::to_string(v);
    }
    static std::string FNum(float v)
    {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.9g", std::fabs(v));
        std::string text = buffer;
        if (text.find_first_of(".eEn") == std::string::npos)
            text += ".0";
        return v < 0.0f ? "(0.0 - " + text + ")" : text;
    }

    static std::string Src(const Gen& g, bool is_float)
    {
        static const char* params[] = {"a", "b", "c"};
        static const char* fparams[] = {"x", "y"};
        static const char* cmp[] = {"<", "<=", ">", ">=", "==", "~="};
        const auto& k = g.kids;
        switch (g.kind)
        {
            case K::Const: return is_float ? FNum(g.fvalue) : Num(g.ivalue);
            case K::Param: return is_float ? fparams[g.index] : params[g.index];
            case K::Local: return is_float ? "u" : "t";
            case K::Loop:  return "i";
            case K::Var:   return "p";
            case K::Add:   return "(" + Src(*k[0], is_float) + " + " + Src(*k[1], is_float) + ")";
            case K::Sub:   return "(" + Src(*k[0], is_float) + " - " + Src(*k[1], is_float) + ")";
            case K::Mul:   return "(" + Src(*k[0], is_float) + " * " + Src(*k[1], is_float) + ")";
            case K::DivC:  return "(" + Src(*k[0], is_float) + " / " + (is_float ? FNum(g.fvalue) : Num(g.ivalue)) + ")";
            case K::Neg:   return "(-" + Src(*k[0], is_float) + ")";
            case K::Min:   return "math.min(" + Src(*k[0], is_float) + ", " + Src(*k[1], is_float) + ")";
            case K::Max:   return "math.max(" + Src(*k[0], is_float) + ", " + Src(*k[1], is_float) + ")";
            case K::Abs:   return "math.abs(" + Src(*k[0], is_float) + ")";
            case K::Call:  return is_float ? "hf(" + Src(*k[0], true) + ")"
                                           : "h(" + Src(*k[0], false) + ", " + Src(*k[1], false) + ")";
            case K::FromInt: return "float(" + Src(*k[0], false) + ")";
            case K::Sqrt:  return "math.sqrt(" + Src(*k[0], true) + ")";
            case K::Sin:   return "math.sin(" + Src(*k[0], true) + ")";
            case K::Cos:   return "math.cos(" + Src(*k[0], true) + ")";
            case K::Cmp:   return "(" + Src(*k[0], g.index == 1) + " " + cmp[g.op] + " " + Src(*k[1], g.index == 1) + ")";
            case K::And:   return "(" + Src(*k[0], false) + " and " + Src(*k[1], false) + ")";
            case K::Or:    return "(" + Src(*k[0], false) + " or " + Src(*k[1], false) + ")";
            case K::Not:   return "(not " + Src(*k[0], false) + ")";
        }
        return "";
    }

    // The numbers that are written in a program have no type until the context
    // wants one and the arithmetic of such numbers is exact: a part of an expression
    // that has only numbers, and + - * / and a minus, is computed exactly by the
    // compiler and converted once to the type that is wanted.
    static bool IsConstTree(const Gen& g)
    {
        switch (g.kind)
        {
            case K::Const: return true;
            case K::Add: case K::Sub: case K::Mul: return IsConstTree(*g.kids[0]) && IsConstTree(*g.kids[1]);
            case K::DivC: case K::Neg: return IsConstTree(*g.kids[0]);
            default: return false;
        }
    }
    static int64_t ConstInt(const Gen& g)
    {
        switch (g.kind)
        {
            case K::Const: return g.ivalue;
            case K::Add:   return ConstInt(*g.kids[0]) + ConstInt(*g.kids[1]);
            case K::Sub:   return ConstInt(*g.kids[0]) - ConstInt(*g.kids[1]);
            case K::Mul:   return ConstInt(*g.kids[0]) * ConstInt(*g.kids[1]);
            case K::DivC:  return ConstInt(*g.kids[0]) / g.ivalue;
            case K::Neg:   return -ConstInt(*g.kids[0]);
            default: break;
        }
        return 0;
    }
    static double ConstDouble(const Gen& g)
    {
        switch (g.kind)
        {
            case K::Const: return g.fvalue;
            case K::Add:   return ConstDouble(*g.kids[0]) + ConstDouble(*g.kids[1]);
            case K::Sub:   return ConstDouble(*g.kids[0]) - ConstDouble(*g.kids[1]);
            case K::Mul:   return ConstDouble(*g.kids[0]) * ConstDouble(*g.kids[1]);
            case K::DivC:  return ConstDouble(*g.kids[0]) / static_cast<double>(g.fvalue);
            case K::Neg:   return -ConstDouble(*g.kids[0]);
            default: break;
        }
        return 0.0;
    }

    // evaluation, the same semantics as the VM.
    static int32_t EvalInt(const Gen& g, const Env& e)
    {
        // (when the program compiled the exact value fits in an int)
        if (IsConstTree(g))
            return static_cast<int32_t>(ConstInt(g));
        const auto& k = g.kids;
        const auto wrap = [](uint32_t v) { return static_cast<int32_t>(v); };
        switch (g.kind)
        {
            case K::Const: return g.ivalue;
            case K::Param: return g.index == 0 ? e.a : g.index == 1 ? e.b : e.c;
            case K::Local: return e.t;
            case K::Loop:  return e.i;
            case K::Add:   return wrap(static_cast<uint32_t>(EvalInt(*k[0], e)) + static_cast<uint32_t>(EvalInt(*k[1], e)));
            case K::Sub:   return wrap(static_cast<uint32_t>(EvalInt(*k[0], e)) - static_cast<uint32_t>(EvalInt(*k[1], e)));
            case K::Mul:   return wrap(static_cast<uint32_t>(EvalInt(*k[0], e)) * static_cast<uint32_t>(EvalInt(*k[1], e)));
            case K::DivC: {
                const auto v = EvalInt(*k[0], e);
                return g.ivalue == -1 ? wrap(0u - static_cast<uint32_t>(v)) : v / g.ivalue;
            }
            case K::Neg:   return wrap(0u - static_cast<uint32_t>(EvalInt(*k[0], e)));
            case K::Min:   return std::min(EvalInt(*k[0], e), EvalInt(*k[1], e));
            case K::Max:   return std::max(EvalInt(*k[0], e), EvalInt(*k[1], e));
            case K::Abs: {
                const auto v = EvalInt(*k[0], e);
                return v < 0 ? wrap(0u - static_cast<uint32_t>(v)) : v;
            }
            case K::Call:  return wrap(static_cast<uint32_t>(EvalInt(*k[0], e)) * 3u - static_cast<uint32_t>(EvalInt(*k[1], e)));
            default: break;
        }
        return 0;
    }

    static float EvalFloat(const Gen& g, const Env& e)
    {
        if (IsConstTree(g))
            return static_cast<float>(ConstDouble(g));
        const auto& k = g.kids;
        switch (g.kind)
        {
            case K::Const: return g.fvalue;
            case K::Param: return g.index == 0 ? e.x : e.y;
            case K::Local: return e.u;
            case K::Add:   return EvalFloat(*k[0], e) + EvalFloat(*k[1], e);
            case K::Sub:   return EvalFloat(*k[0], e) - EvalFloat(*k[1], e);
            case K::Mul:   return EvalFloat(*k[0], e) * EvalFloat(*k[1], e);
            case K::DivC:  return EvalFloat(*k[0], e) / g.fvalue;
            case K::Neg:   return -EvalFloat(*k[0], e);
            case K::Min: { const float a = EvalFloat(*k[0], e), b = EvalFloat(*k[1], e); return std::min(a, b); }
            case K::Max: { const float a = EvalFloat(*k[0], e), b = EvalFloat(*k[1], e); return std::max(a, b); }
            case K::Abs:   return std::fabs(EvalFloat(*k[0], e));
            case K::Call:  return EvalFloat(*k[0], e) * 0.5f + 1.0f;
            case K::FromInt: return static_cast<float>(EvalInt(*k[0], e));
            case K::Sqrt:  return std::sqrt(EvalFloat(*k[0], e));
            case K::Sin:   return std::sin(EvalFloat(*k[0], e));
            case K::Cos:   return std::cos(EvalFloat(*k[0], e));
            default: break;
        }
        return 0.0f;
    }

    static bool EvalBool(const Gen& g, const Env& e)
    {
        const auto& k = g.kids;
        switch (g.kind)
        {
            case K::Var: return e.p;
            case K::And: return EvalBool(*k[0], e) && EvalBool(*k[1], e);
            case K::Or:  return EvalBool(*k[0], e) || EvalBool(*k[1], e);
            case K::Not: return !EvalBool(*k[0], e);
            case K::Cmp:
                if (g.index == 1)
                {
                    const float a = EvalFloat(*k[0], e), b = EvalFloat(*k[1], e);
                    switch (g.op) { case 0: return a < b; case 1: return a <= b; case 2: return a > b; case 3: return a >= b; case 4: return a == b; default: return a != b; }
                }
                else
                {
                    const int32_t a = EvalInt(*k[0], e), b = EvalInt(*k[1], e);
                    switch (g.op) { case 0: return a < b; case 1: return a <= b; case 2: return a > b; case 3: return a >= b; case 4: return a == b; default: return a != b; }
                }
            default: break;
        }
        return false;
    }

    // The initial value of a variable cannot use the variable.
    static void RemoveLocals(Gen& g, bool is_float, bool int_ok, bool float_ok)
    {
        if (g.kind == K::Local && ((is_float && !float_ok) || (!is_float && !int_ok)))
        {
            g.kind = K::Const;
            g.kids.clear();
            g.ivalue = 7;
            g.fvalue = 1.5f;
            return;
        }
        for (auto& kid : g.kids)
        {
            bool kid_float = is_float;
            if (g.kind == K::FromInt)
                kid_float = false;
            else if (g.kind == K::Cmp)
                kid_float = g.index == 1;
            RemoveLocals(*kid, kid_float, int_ok, float_ok);
        }
    }

    std::mt19937& Rng() { return mRng; }
private:
    std::mt19937 mRng;
};

} // namespace

void unit_test_compile_fuzz()
{
    TEST_CASE(test::Type::Feature)

    Fuzzer fuzz(20261215);
    int programs = 0;
    int failures = 0;
    int too_large = 0;

    for (int round=0; round<1500; ++round)
    {
        // The program:
        //   int t = <int>
        //   float u = <float>
        //   if <bool> then t = <int> u = <float> elseif <bool> then t = t + <int> else u = u * <float> end
        //   for int i = 0, 3 do t = t + <int using i> if <bool> then u = u + <float> end end
        //   while <bool using the loop counter> do t = t - 1 ... (bounded)
        auto t0 = fuzz.IntExpr(3, false);
        auto u0 = fuzz.FloatExpr(3, false);
        Fuzzer::RemoveLocals(*t0, false, false, false);
        Fuzzer::RemoveLocals(*u0, true, true, false);
        auto c1 = fuzz.BoolExpr(2, false);
        auto c2 = fuzz.BoolExpr(2, false);
        auto t1 = fuzz.IntExpr(3, false);
        auto u1 = fuzz.FloatExpr(2, false);
        auto t2 = fuzz.IntExpr(2, false);
        auto u2 = fuzz.FloatExpr(2, false);
        auto lt = fuzz.IntExpr(2, true);
        auto lc = fuzz.BoolExpr(1, true);
        auto lu = fuzz.FloatExpr(2, true);
        const int loop_end = fuzz.Rand(4);
        const int loop_step = fuzz.Rand(2) ? 1 : 2;

        const auto I_ = [](const Gen& g) { return Fuzzer::Src(g, false); };
        const auto F_ = [](const Gen& g) { return Fuzzer::Src(g, true); };
        std::string body;
        body += "    int t = " + I_(*t0) + "\n";
        body += "    float u = " + F_(*u0) + "\n";
        body += "    if " + I_(*c1) + " then\n        t = " + I_(*t1) + "\n        u = " + F_(*u1) + "\n";
        body += "    elseif " + I_(*c2) + " then\n        t = t + " + I_(*t2) + "\n";
        body += "    else\n        u = u * " + F_(*u2) + "\n    end\n";
        body += "    for int i = 0, " + std::to_string(loop_end) + ", " + std::to_string(loop_step) + " do\n";
        body += "        t = t + " + I_(*lt) + "\n";
        body += "        if " + I_(*lc) + " then u = u + " + F_(*lu) + " end\n    end\n";
        const std::string params = "int a, int b, int c, float x, float y, bool p";
        const std::string source = "function h(int p, int q) : int return p * 3 - q end\n"
                                   "function hf(float p) : float return p * 0.5 + 1.0 end\n"
                                   "function fi(" + params + ") : int\n" + body + "    return t\nend\n" +
                                   "function ff(" + params + ") : float\n" + body + "    return u\nend\n";

        Registry registry;

        BindMathLibrary(registry);
        CompileOptions options;
        options.registry = &registry;
        Program program;
        Error error;
        if (!Compile(source, options, &program, &error))
        {
            // The constants are computed exactly at compile time. A constant that
            // is too large for its type is an error. Random programs make those.
            if (Contains(error.message, "does not fit") || Contains(error.message, "out of the range of the integers") ||
                Contains(error.message, "cannot be an unsigned") || Contains(error.message, "overflows") ||
                // a constant that is too large for an int is an unsigned and there is no math.min for that yet
                Contains(error.message, "cannot be used with unsigned"))
            {
                ++too_large;
                continue;
            }
            std::fprintf(stderr, "fuzz: compile error %s\n%s\n", error.Format().c_str(), source.c_str());
            ++failures;
            continue;
        }
        VM vm(8 * 1024, 32);
        std::string verify_error;
        TEST_REQUIRE(vm.Load(&program, &verify_error));
        vm.Initialize();
        ++programs;

        for (int run=0; run<8; ++run)
        {
            Env env;
            env.a = fuzz.Rand(5) == 0 ? static_cast<int32_t>(fuzz.Rng()()) : fuzz.Rand(40) - 20;
            env.b = fuzz.Rand(40) - 20;
            env.c = fuzz.Rand(5) == 0 ? std::numeric_limits<int32_t>::max() : fuzz.Rand(200) - 100;
            env.x = static_cast<float>(fuzz.Rand(400) - 200) / 8.0f;
            env.y = fuzz.Rand(6) == 0 ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(fuzz.Rand(400) - 200) / 16.0f;
            env.p = fuzz.Rand(2) == 0;

            // evaluate the same program in C++
            Env e = env;
            e.t = Fuzzer::EvalInt(*t0, e);
            e.u = Fuzzer::EvalFloat(*u0, e);
            if (Fuzzer::EvalBool(*c1, e))
            {
                e.t = Fuzzer::EvalInt(*t1, e);
                e.u = Fuzzer::EvalFloat(*u1, e);
            }
            else if (Fuzzer::EvalBool(*c2, e))
            {
                e.t = static_cast<int32_t>(static_cast<uint32_t>(e.t) + static_cast<uint32_t>(Fuzzer::EvalInt(*t2, e)));
            }
            else e.u = e.u * Fuzzer::EvalFloat(*u2, e);
            for (int i=0; i<=loop_end; i+=loop_step)
            {
                e.i = i;
                e.t = static_cast<int32_t>(static_cast<uint32_t>(e.t) + static_cast<uint32_t>(Fuzzer::EvalInt(*lt, e)));
                if (Fuzzer::EvalBool(*lc, e))
                    e.u = e.u + Fuzzer::EvalFloat(*lu, e);
            }

            const Slot args[] = {I(env.a), I(env.b), I(env.c), F(env.x), F(env.y), B(env.p)};
            const auto got_t = CallOrFail(vm, 2, args, 6).i;
            const auto got_u = CallOrFail(vm, 3, args, 6).f;
            if (got_t != e.t || !SameFloat(got_u, e.u))
            {
                if (failures < 3)
                {
                    std::fprintf(stderr, "fuzz mismatch: t %d vs %d, u %g vs %g\ninputs a=%d b=%d c=%d x=%g y=%g p=%d\n%s\n%s\n",
                                 got_t, e.t, got_u, e.u, env.a, env.b, env.c, env.x, env.y, env.p, source.c_str(),
                                 Disassemble(program).c_str());
                }
                ++failures;
                break;
            }
        }
    }
    std::printf("  (%d random programs, %d with a constant that is too large)\n", programs, too_large);
    TEST_REQUIRE(failures == 0);
    TEST_REQUIRE(programs > 1000);
}

namespace {

// A host with objects that have properties: what the compiler needs
// from the game for the scripts of an entity class.
struct Thing {
    Slot values[10];
    int id = 7;
    std::string label = "thing";
    float items[3] = {1.0f, 2.0f, 3.0f};
    glm::vec2 points[2] = {glm::vec2(1.0f, 2.0f), glm::vec2(3.0f, 4.0f)};
    int32_t counts[4] = {10, 20, 30, 40};
    // how many times the host's code was called, for the tests of the mistakes
    int reads  = 0;
    int writes = 0;
    // when set the properties of the host think that the data has changed since the script was compiled
    bool stale = false;
};

float LoadSlot(const Slot& slot, float*)         { return slot.f; }
int32_t LoadSlot(const Slot& slot, int32_t*)     { return slot.i; }
bool LoadSlot(const Slot& slot, bool*)           { return slot.i != 0; }
glm::vec2 LoadSlot(const Slot& slot, glm::vec2*) { return glm::vec2(slot.v[0], slot.v[1]); }
glm::vec3 LoadSlot(const Slot& slot, glm::vec3*) { return glm::vec3(slot.v[0], slot.v[1], slot.v[2]); }
glm::vec4 LoadSlot(const Slot& slot, glm::vec4*) { return glm::vec4(slot.v[0], slot.v[1], slot.v[2], slot.v[3]); }
Slot StoreSlot(float v)             { return MakeSlot(v); }
Slot StoreSlot(int32_t v)           { return MakeSlot(v); }
Slot StoreSlot(bool v)              { return MakeSlot(v); }
Slot StoreSlot(const glm::vec2& v)  { return MakeSlot(v.x, v.y); }
Slot StoreSlot(const glm::vec3& v)  { return MakeSlot(v.x, v.y, v.z); }
Slot StoreSlot(const glm::vec4& v)  { return MakeSlot(v.x, v.y, v.z, v.w); }

// the value of the property is in one of the slots of the object
template<typename T>
class ThingSlot : public ValueProperty<Thing, T> {
public:
    ThingSlot(const char* name, unsigned slot, bool read_only = false)
      : ValueProperty<Thing, T>(name, read_only)
      , mSlot(slot)
    {}
    T Read(const Thing* thing) override
    { return LoadSlot(thing->values[mSlot], static_cast<T*>(nullptr)); }
    void Write(Thing* thing, const T& value) override
    { thing->values[mSlot] = StoreSlot(value); }
private:
    const unsigned mSlot;
};

class ThingLabel : public ValueProperty<Thing, std::string> {
public:
    ThingLabel() : ValueProperty("label") {}
    std::string Read(const Thing* thing) override
    { return thing->label; }
    void Write(Thing* thing, const std::string& value) override
    { thing->label = value; }
};

class ThingItems : public ValueArrayProperty<Thing, float> {
public:
    ThingItems(const char* name, bool read_only) : ValueArrayProperty(name, 3, read_only) {}
    float Read(const Thing* thing, uint32_t index) override
    {
        ++const_cast<Thing*>(thing)->reads;
        if (thing->stale)
            RaiseError("the variable has changed");
        return thing->items[index];
    }
    void Write(Thing* thing, const float& value, uint32_t index) override
    {
        ++thing->writes;
        thing->items[index] = value;
    }
};

class ThingPoints : public ValueArrayProperty<Thing, glm::vec2> {
public:
    ThingPoints() : ValueArrayProperty("points", 2) {}
    glm::vec2 Read(const Thing* thing, uint32_t index) override
    { return thing->points[index]; }
    void Write(Thing* thing, const glm::vec2& value, uint32_t index) override
    { thing->points[index] = value; }
};

class ThingCounts : public ValueArrayProperty<Thing, int32_t> {
public:
    ThingCounts() : ValueArrayProperty("counts", 4) {}
    int32_t Read(const Thing* thing, uint32_t index) override
    { return thing->counts[index]; }
    void Write(Thing* thing, const int32_t& value, uint32_t index) override
    { thing->counts[index] = value; }
};

class ThingStale : public ValueProperty<Thing, float> {
public:
    ThingStale() : ValueProperty("fragile") {}
    float Read(const Thing* thing) override
    {
        if (thing->stale)
            RaiseError("the variable was removed");
        return 1.0f;
    }
    void Write(Thing* thing, const float&) override
    {
        if (thing->stale)
            RaiseError("the variable was removed");
    }
};

int ThingId(Thing* t)                     { return t->id; }
int Describe(Thing* t)                    { return t->id * 10; }
float OtherSpeed(Thing* t)                { return t->values[0].f; }

void BindThing(Registry& registry)
{
    registry.BindClass<Thing>("Thing", Usage::Ref);
    registry.BindMethod<&ThingId>("Thing.Id");
    registry.BindMethod<&Describe>("Describe");
    registry.BindMethod<&OtherSpeed>("Thing.OtherSpeed");
}

SelfDesc MakeThingDesc()
{
    SelfDesc desc;
    desc.type_name = "Thing";
    const TypeDesc thing {Type::Object, "Thing"};
    const TypeDesc number {Type::Float, ""};
    desc.callbacks.push_back({"Update", {thing, number, number}});
    desc.callbacks.push_back({"Begin", {thing}});
    desc.properties.push_back(std::make_shared<ThingSlot<float>>("speed", 0));        // slot 0
    desc.properties.push_back(std::make_shared<ThingSlot<int32_t>>("count", 1));
    desc.properties.push_back(std::make_shared<ThingSlot<bool>>("on", 2));
    desc.properties.push_back(std::make_shared<ThingSlot<glm::vec2>>("pos", 3));
    desc.properties.push_back(std::make_shared<ThingSlot<glm::vec3>>("dir", 4));
    desc.properties.push_back(std::make_shared<ThingSlot<glm::vec4>>("col", 5));
    desc.properties.push_back(std::make_shared<ThingSlot<float>>("limit", 6, true));
    desc.properties.push_back(std::make_shared<ThingLabel>());
    desc.properties.push_back(std::make_shared<ThingSlot<glm::vec2>>("origin", 8, true));
    desc.properties.push_back(std::make_shared<ThingItems>("items", false));
    desc.properties.push_back(std::make_shared<ThingItems>("fixed", true));
    desc.properties.push_back(std::make_shared<ThingPoints>());
    desc.properties.push_back(std::make_shared<ThingCounts>());
    desc.properties.push_back(std::make_shared<ThingStale>());
    desc.unsupported.push_back({"tint", "color"});
    return desc;
}

struct ThingScript {
    Registry registry;
    SelfDesc desc;
    Program program;
    VM vm;

    explicit ThingScript(const std::string& source, bool expect_ok = true)
      : vm(1024, 32)
    {
        BindMathLibrary(registry);
        BindThing(registry);
        desc = MakeThingDesc();
        CompileOptions options;
        options.registry = &registry;
        options.self     = &desc;
        Error error;
        const bool ok = Compile(source, options, &program, &error);
        if (!ok)
        {
            last_error = error.Format();
            if (expect_ok)
            {
                std::fprintf(stderr, "unexpected compile error: %s\nsource:\n%s\n", last_error.c_str(), source.c_str());
                TEST_REQUIRE(!"compile failed");
            }
            return;
        }
        std::string load_error;
        TEST_REQUIRE(vm.Load(&program, &load_error));
        vm.Initialize();
    }
    Slot Call(const char* name, std::initializer_list<Slot> args)
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    }
    std::string last_error;
};

// Call the function and expect a script error that has the text.
template<typename Script>
bool RunError(Script& s, const char* name, std::initializer_list<Slot> args, const char* text)
{
    uint32_t index = 0;
    TEST_REQUIRE(s.program.FindFunction(name, &index));
    Slot result {};
    std::string error;
    const bool ok = s.vm.Call(index, args.begin(), args.size(), &result, &error);
    return !ok && Contains(error, text);
}

std::string ThingError(const std::string& source)
{
    ThingScript script(source, false);
    return script.last_error;
}

} // namespace

void unit_test_compile_self_properties()
{
    TEST_CASE(test::Type::Feature)

    ThingScript s(R"(
        function Update(ThingRef t, float game_time, float dt)
            t.speed = t.speed + dt * 2.0 + t.limit
            t.count = t.count * 2 + 1
            t.on = not t.on
            t.pos = vec2(t.pos.y, t.pos.x) * 2.0
            t.dir = t.dir + vec3(1.0, 2.0, 3.0)
            t.col = vec4(t.col.w, t.col.z, t.col.y, t.col.x)
        end
        function Begin(Self t)
            t.speed = 1.0
            t.count = t:Id()
            t.pos = vec2(1.0, 2.0)
            t.dir = vec3(0.0, 0.0, 0.0)
            t.col = vec4(1.0, 2.0, 3.0, 4.0)
        end
        function Helper(Self t, float amount) : float
            t.speed = t.speed + amount
            return t.speed
        end
        function Ident(Self t) : int return Describe(t) + t:Id() end
        function Condition(Self t) : int
            if t.on and t.speed > 1.5 then return 1 end
            if t.count >= 3 or not t.on then return 2 end
            return 3
        end
        function Lane(Self t) : float return t.dir.z + t.pos.x + t.col.w end
        function Swap(Self t, float game_time, float dt)
            t.pos = vec2(t.pos.y, t.pos.x)
        end
        function ChainMethod(Self t) : int return t:Id() + t:Id() * 2 end
        function Lanes(Self t, float game_time, float dt)
            t.pos.x = t.pos.x + 10.0
            t.dir.z = t.dir.x * 2.0
            t.col.w = 0.75
            t.dir.y = Helper(t, 1.0)
        end
    )");

    Thing thing;
    thing.values[0] = MakeSlot(4.0f);                     // speed
    thing.values[1] = MakeSlot(3);                        // count
    thing.values[2] = MakeSlot(true);                     // on
    thing.values[3] = MakeSlot(1.0f, 5.0f);               // pos
    thing.values[4] = MakeSlot(1.0f, 1.0f, 1.0f);         // dir
    thing.values[5] = MakeSlot(0.1f, 0.2f, 0.3f, 0.4f);   // col
    thing.values[6] = MakeSlot(0.5f);                     // limit

    s.Call("Update", {O(&thing), F(0.0f), F(0.25f)});
    TEST_REQUIRE(thing.values[0].f == 4.0f + 0.25f * 2.0f + 0.5f);
    TEST_REQUIRE(thing.values[1].i == 7);
    TEST_REQUIRE(thing.values[2].i == 0);
    TEST_REQUIRE(thing.values[3].v[0] == 10.0f && thing.values[3].v[1] == 2.0f);
    TEST_REQUIRE(thing.values[4].v[0] == 2.0f && thing.values[4].v[1] == 3.0f && thing.values[4].v[2] == 4.0f);
    TEST_REQUIRE(thing.values[5].v[0] == 0.4f && thing.values[5].v[3] == 0.1f);

    s.Call("Begin", {O(&thing)});
    TEST_REQUIRE(thing.values[0].f == 1.0f);
    TEST_REQUIRE(thing.values[1].i == 7);
    TEST_REQUIRE(thing.values[3].v[0] == 1.0f && thing.values[3].v[1] == 2.0f);

    TEST_REQUIRE(s.Call("Helper", {O(&thing), F(2.0f)}).f == 3.0f);
    TEST_REQUIRE(s.Call("Ident", {O(&thing)}).i == 77);
    TEST_REQUIRE(s.Call("ChainMethod", {O(&thing)}).i == 21);
    thing.values[2] = MakeSlot(true);
    thing.values[0] = MakeSlot(2.0f);
    TEST_REQUIRE(s.Call("Condition", {O(&thing)}).i == 1);
    thing.values[0] = MakeSlot(1.0f);
    TEST_REQUIRE(s.Call("Condition", {O(&thing)}).i == 2);
    thing.values[1] = MakeSlot(1);
    TEST_REQUIRE(s.Call("Condition", {O(&thing)}).i == 3);
    thing.values[4] = MakeSlot(0.0f, 0.0f, 5.0f);
    thing.values[3] = MakeSlot(2.0f, 0.0f);
    thing.values[5] = MakeSlot(0.0f, 0.0f, 0.0f, 0.5f);
    TEST_REQUIRE(s.Call("Lane", {O(&thing)}).f == 7.5f);
    s.Call("Swap", {O(&thing), F(0.0f), F(0.0f)});
    TEST_REQUIRE(thing.values[3].v[0] == 0.0f && thing.values[3].v[1] == 2.0f);

    // components of the vector properties
    thing.values[0] = MakeSlot(5.0f);
    thing.values[3] = MakeSlot(1.0f, 2.0f);
    thing.values[4] = MakeSlot(3.0f, 4.0f, 5.0f);
    thing.values[5] = MakeSlot(0.1f, 0.2f, 0.3f, 0.4f);
    s.Call("Lanes", {O(&thing), F(0.0f), F(0.0f)});
    TEST_REQUIRE(thing.values[3].v[0] == 11.0f && thing.values[3].v[1] == 2.0f);
    TEST_REQUIRE(thing.values[4].v[0] == 3.0f && thing.values[4].v[1] == 6.0f && thing.values[4].v[2] == 6.0f);
    TEST_REQUIRE(thing.values[5].v[0] == 0.1f && thing.values[5].v[3] == 0.75f);

    // Self can be used as the host's type, but the host's type
    // isn't the script's own
    TEST_REQUIRE(ThingError("function Update(ThingRef t, float a, float b) ThingRef other = t\n Describe(other)\n Describe(t) end").empty());
    TEST_REQUIRE(Contains(ThingError("function F(Self s) end\nfunction Update(ThingRef t, float a, float b)\n  ThingRef other = t\n  F(other)\nend"),
                          "argument 1 of 'F' must be Self but it is ThingRef"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b)\n  ThingRef other = t\n  other.speed = 1.0\nend"),
                          "the type 'ThingRef' has no field 'speed'"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b)\n  ThingRef other = t\n  float x = other.speed\nend"),
                          "the type 'ThingRef' has no field 'speed'"));
    TEST_REQUIRE(Contains(ThingError("function Get() : Self return nothing end"), "unknown name 'nothing'"));
    // there is no Self when the script has no object.
    TEST_REQUIRE(Contains(CompileError("function F(Self s) end"), "unknown type 'Self'"));

    // problems with the properties
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.limit = 1.0 end"), "the property 'limit' is read-only"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.speed = 1 end"), "the value assigned to 'speed' must be float but it is int"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.count = 1.0 end"), "the value assigned to 'count' must be int but it is float"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.on = 1 end"), "the value assigned to 'on' must be bool but it is int"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.pos = vec3(1.0, 1.0, 1.0) end"), "must be vec2 but it is vec3"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.nope = 1 end"), "there is no property 'nope'"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) float x = t.nope end"), "there is no property 'nope'"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) int x = t.speed end"), "the value of 'x' must be int but it is float"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.speed.x = 1.0 end"), "the type 'float' has no field 'x'"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.pos.z = 1.0 end"), "the type 'vec2' has no field 'z'"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.pos.x = 1 end"), "the value assigned to 'x' must be float but it is int"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.limit.x = 1.0 end"), "the type 'float' has no field 'x'"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.nope.x = 1.0 end"), "there is no property 'nope'"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.origin.x = 1.0 end"), "the property 'origin' is read-only"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.origin = vec2(1.0, 1.0) end"), "the property 'origin' is read-only"));
    // but it can be read
    TEST_REQUIRE(ThingError("function Update(ThingRef t, float a, float b) t.speed = t.origin.x + t.origin.y end").empty());
    // a property of a type that the language has no equivalent for (yet) can be declared, using it is an error
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) float x = t.tint end"), "the property 'tint' has the type 'color' which is not supported yet"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) t.tint = 1.0 end"), "the property 'tint' has the type 'color' which is not supported yet"));
    // an unused property is not a problem
    TEST_REQUIRE(ThingError("function Update(ThingRef t, float a, float b) t.speed = 1.0 end").empty());
    // the callbacks
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t) end"), "must be declared as Update(ThingRef, float, float)"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, int b) end"), "must be declared as Update(ThingRef, float, float)"));
    TEST_REQUIRE(Contains(ThingError("function Update(int t, float a, float b) end"), "must be declared as Update(ThingRef, float, float)"));
    TEST_REQUIRE(Contains(ThingError("function Update(ThingRef t, float a, float b) : int return 1 end"), "must be declared as Update(ThingRef, float, float)"));
    TEST_REQUIRE(Contains(ThingError("function Begin(ThingRef t, float a) end"), "must be declared as Begin(ThingRef)"));
    TEST_REQUIRE(ThingError("function Begin(ThingRef t) end\nfunction Update(Self t, float a, float b) end").empty());
    // the functions that are not callbacks are free to have any parameters
    TEST_REQUIRE(ThingError("function Other(int a) end").empty());
    TEST_REQUIRE(ThingError("function Other(ThingRef t, float a) end").empty());
}

void unit_test_compile_self_property_arrays()
{
    TEST_CASE(test::Type::Feature)

    ThingScript s(R"(
        function Sum(Self t) : float
            return t.items[0] + t.items[1] + t.items[2]
        end
        function Scale(Self t, float f)
            t.items[0] = t.items[0] * f
            t.items[1] *= f
            t.items[2] += 1.0
        end
        function At(Self t, unsigned i) : float return t.items[i] end
        function SetAt(Self t, unsigned i, float v) t.items[i] = v end
        function Count(Self t, unsigned i) : int return t.counts[i] * 2 end
        function SetCount(Self t, unsigned i) t.counts[i] = t.counts[i] + 1 end
        function Point(Self t, unsigned i) : vec2 return t.points[i] end
        function PointX(Self t, unsigned i) : float return t.points[i].x + t.points[i].y end
        function MovePoint(Self t, unsigned i)
            t.points[i].x = 10.0
            t.points[1].y += 0.5
        end
        function SetPoint(Self t) t.points[0] = vec2(7.0, 8.0) end
        function Fixed(Self t) : float return t.fixed[1] end
        function Label(Self t) : string return t.label end
        function SetLabel(Self t, string text) t.label = text .. '!' end
        function Fragile(Self t) : float return t.fragile end
        function SetFragile(Self t) t.fragile = 2.0 end
    )");

    Thing thing;
    TEST_REQUIRE(s.Call("Sum", {O(&thing)}).f == 6.0f);
    s.Call("Scale", {O(&thing), F(2.0f)});
    TEST_REQUIRE(thing.items[0] == 2.0f && thing.items[1] == 4.0f && thing.items[2] == 4.0f);
    TEST_REQUIRE(s.Call("At", {O(&thing), U(1)}).f == 4.0f);
    s.Call("SetAt", {O(&thing), U(2), F(9.0f)});
    TEST_REQUIRE(thing.items[2] == 9.0f);
    TEST_REQUIRE(s.Call("Count", {O(&thing), U(3)}).i == 80);
    s.Call("SetCount", {O(&thing), U(0)});
    TEST_REQUIRE(thing.counts[0] == 11);
    const auto point = s.Call("Point", {O(&thing), U(1)});
    TEST_REQUIRE(point.v[0] == 3.0f && point.v[1] == 4.0f);
    TEST_REQUIRE(s.Call("PointX", {O(&thing), U(1)}).f == 7.0f);
    s.Call("MovePoint", {O(&thing), U(0)});
    TEST_REQUIRE(thing.points[0] == glm::vec2(10.0f, 2.0f));
    TEST_REQUIRE(thing.points[1] == glm::vec2(3.0f, 4.5f));
    s.Call("SetPoint", {O(&thing)});
    TEST_REQUIRE(thing.points[0] == glm::vec2(7.0f, 8.0f));
    TEST_REQUIRE(s.Call("Fixed", {O(&thing)}).f == 4.0f);
    // strings
    TEST_REQUIRE(Text(s.Call("Label", {O(&thing)})) == "thing");
    s.Call("SetLabel", {O(&thing), Str("abc")});
    TEST_REQUIRE(thing.label == "abc!");

    // the index is checked by the VM when the compiler doesn't know it, the host never sees a bad one
    TEST_REQUIRE(RunError(s, "At", {O(&thing), U(3)}, "the index 3 is out of range, the property 'items' has 3 elements"));
    TEST_REQUIRE(RunError(s, "SetAt", {O(&thing), U(100), F(1.0f)}, "the property 'items' has 3 elements"));
    TEST_REQUIRE(RunError(s, "Point", {O(&thing), U(2)}, "the property 'points' has 2 elements"));
    TEST_REQUIRE(thing.items[0] == 2.0f);

    // the host's code raises a script error when the data of the object is not what the property was made for
    thing.stale = true;
    TEST_REQUIRE(RunError(s, "Fragile", {O(&thing)}, "property 'fragile': the variable was removed"));
    TEST_REQUIRE(RunError(s, "SetFragile", {O(&thing)}, "property 'fragile': the variable was removed"));
    TEST_REQUIRE(RunError(s, "At", {O(&thing), U(0)}, "property 'items': the variable has changed"));
    // and the script can be called again
    thing.stale = false;
    TEST_REQUIRE(s.Call("Fragile", {O(&thing)}).f == 1.0f);

    // the compiler's errors
    const auto start = std::string("function Update(ThingRef t, float a, float b) ");
    TEST_REQUIRE(Contains(ThingError(start + "float x = t.items end"), "the property 'items' is an array of 3 elements, use an index: items[0]"));
    TEST_REQUIRE(Contains(ThingError(start + "t.items = 1.0 end"), "the property 'items' is an array of 3 elements"));
    TEST_REQUIRE(Contains(ThingError(start + "float x = t.speed[0] end"), "the property 'speed' is not an array"));
    TEST_REQUIRE(Contains(ThingError(start + "t.speed[0] = 1.0 end"), "the property 'speed' is not an array"));
    TEST_REQUIRE(Contains(ThingError(start + "float x = t.items[3] end"), "the index 3 is out of range, the property 'items' has 3 elements"));
    TEST_REQUIRE(Contains(ThingError(start + "t.items[5] = 1.0 end"), "the index 5 is out of range, the property 'items' has 3 elements"));
    TEST_REQUIRE(Contains(ThingError(start + "t.fixed[0] = 1.0 end"), "the property 'fixed' is read-only"));
    TEST_REQUIRE(Contains(ThingError(start + "t.fixed[0] += 1.0 end"), "the property 'fixed' is read-only"));
    TEST_REQUIRE(Contains(ThingError(start + "t.items[0] = 1 end"), "the value assigned to 'items' must be float but it is int"));
    TEST_REQUIRE(Contains(ThingError(start + "t.items[0.5] = 1.0 end"), "the index of the property 'items' must be unsigned"));
    TEST_REQUIRE(Contains(ThingError(start + "t.items[0].x = 1.0 end"), "the type 'float' has no field 'x'"));
    TEST_REQUIRE(Contains(ThingError(start + "float x = t.items[0].x end"), "the type 'float' has no field 'x'"));
    TEST_REQUIRE(Contains(ThingError(start + "t.points[0].z = 1.0 end"), "the type 'vec2' has no field 'z'"));
    TEST_REQUIRE(ThingError(start + "float x = t.fixed[2] end").empty());
}


void unit_test_compile_properties_by_name()
{
    TEST_CASE(test::Type::Feature)

    ObjScript s(R"(
        function GetHealth(StoreRef s) : float
            float h = s.health
            return h
        end
        function SetHealth(StoreRef s) s.health = 2.5 end
        function GetLevel(StoreRef s) : int
            int v = s.level
            return v
        end
        function SetLevel(StoreRef s, int v) s.level = v end
        function SetBig(StoreRef s) s.level = 7 end
        function GetItem(StoreRef s, unsigned i) : float
            float v = s.items[i]
            return v
        end
        function SetItem(StoreRef s, unsigned i, float v) s.items[i] = v end
        function SetFirst(StoreRef s) s.items[0] = 1.5 end
        function GetName(StoreRef s) : string
            string t = s.name
            return t
        end
        function SetName(StoreRef s) s.name = 'abc' end
        function TargetValue(StoreRef s) : int
            FooRef f = s.target
            if f == nil then return -1 end
            return f:GetValue()
        end
        function SetTarget(StoreRef s, FooRef f) s.target = f end
        function ClearTarget(StoreRef s) s.target = nil end
        function Returned(StoreRef s) : float return s.health end
        function Sum(StoreRef s) : float
            float a = s.health
            float b = s.items[1]
            return a + b
        end
    )");

    Store store;
    store.floats["health"] = {4.0f};
    store.floats["items"] = {1.0f, 2.0f, 3.0f};
    store.ints["level"] = 3;
    store.texts["name"] = "bob";
    Foo foo;
    foo.value = 42;

    TEST_REQUIRE(s.Call("GetHealth", {O(&store)}).f == 4.0f);
    s.Call("SetHealth", {O(&store)});
    TEST_REQUIRE(store.floats["health"][0] == 2.5f);
    TEST_REQUIRE(s.Call("GetLevel", {O(&store)}).i == 3);
    s.Call("SetLevel", {O(&store), MakeSlot(9)});
    TEST_REQUIRE(store.ints["level"] == 9);
    // a number that has no type is written as an int
    s.Call("SetBig", {O(&store)});
    TEST_REQUIRE(store.ints["level"] == 7);
    // the index of an array property is given to the host
    TEST_REQUIRE(s.Call("GetItem", {O(&store), U(2)}).f == 3.0f);
    s.Call("SetItem", {O(&store), U(1), F(8.0f)});
    TEST_REQUIRE(store.floats["items"][1] == 8.0f);
    s.Call("SetFirst", {O(&store)});
    TEST_REQUIRE(store.floats["items"][0] == 1.5f);
    TEST_REQUIRE(s.Call("Sum", {O(&store)}).f == 10.5f);
    TEST_REQUIRE(Text(s.Call("GetName", {O(&store)})) == "bob");
    s.Call("SetName", {O(&store)});
    TEST_REQUIRE(store.texts["name"] == "abc");
    // a reference type, that can be nil
    TEST_REQUIRE(s.Call("TargetValue", {O(&store)}).i == -1);
    s.Call("SetTarget", {O(&store), O(&foo)});
    TEST_REQUIRE(store.target == &foo);
    TEST_REQUIRE(s.Call("TargetValue", {O(&store)}).i == 42);
    s.Call("ClearTarget", {O(&store)});
    TEST_REQUIRE(store.target == nullptr);

    // the host raises a script error for a property that isn't there
    TEST_REQUIRE(RunError(s, "GetItem", {O(&store), U(3)}, "the property 'items' has no element 3"));
    store.floats.clear();
    TEST_REQUIRE(RunError(s, "GetHealth", {O(&store)}, "there is no property 'health'"));

    // the compiler's errors
    const auto start = std::string("function F(StoreRef s) ");
    // the readers are for several types: the type must be known
    TEST_REQUIRE(Contains(ObjectError(start + "float x = s.health + 1.0 end"), "the type of the property 'health' is not known here"));
    TEST_REQUIRE(Contains(ObjectError(start + "bool x = s.health end"), "the property 'health' of 'StoreRef' cannot be read as bool"));
    TEST_REQUIRE(Contains(ObjectError(start + "s.health = true end"), "cannot be written as bool"));
    TEST_REQUIRE(Contains(ObjectError(start + "s.items['a'] = 1.0 end"), "the index of the property 'items' must be unsigned"));
    TEST_REQUIRE(ObjectError(start + "s.health = 1.0 end").empty());
    TEST_REQUIRE(ObjectError(start + "float x = s.health end").empty());
    // the classes that have no such properties
    TEST_REQUIRE(Contains(ObjectError("function F(FooRef f) float x = f.health end"), "the type 'FooRef' has no field 'health'"));
}

// The methods of a class can have overloads: the same name with other parameter types. The
// types of the arguments of the call select the overload, as with the functions of a library.
namespace overloads {
struct Pad {
    glm::vec2 pos {0.0f};
    int steps = 0;
    float scaled = 0.0f;
    void Move(const glm::vec2& d)   { pos += d; }
    void Move(float x, float y)     { pos += glm::vec2(x, y); }
    void Step()                     { steps += 1; }
    void Step(int n)                { steps += n; }
    void Scale(int n)               { scaled = static_cast<float>(n); }
    void Scale(float f)             { scaled = f * 2.0f; }
    glm::vec2 Pos() const           { return pos; }
    int Steps() const               { return steps; }
    float Scaled() const            { return scaled; }
};
} // namespace

void unit_test_compile_method_overloads()
{
    TEST_CASE(test::Type::Feature)

    using overloads::Pad;
    Registry registry;
    registry.BindClass<Pad>("Pad", Usage::Ref);
    registry.BindMethod<Overload<void(const glm::vec2&)>(&Pad::Move)>("Pad.Move");
    registry.BindMethod<Overload<void(float, float)>(&Pad::Move)>("Pad.Move");
    registry.BindMethod<Overload<void()>(&Pad::Step)>("Pad.Step");
    registry.BindMethod<Overload<void(int)>(&Pad::Step)>("Pad.Step");
    registry.BindMethod<Overload<void(int)>(&Pad::Scale)>("Pad.Scale");
    registry.BindMethod<Overload<void(float)>(&Pad::Scale)>("Pad.Scale");
    registry.BindMethod<&Pad::Pos>("Pad.Pos");
    registry.BindMethod<&Pad::Steps>("Pad.Steps");
    registry.BindMethod<&Pad::Scaled>("Pad.Scaled");

    CompileOptions options;
    options.registry = &registry;
    Program program;
    Error error;
    const std::string source = R"(
        function f(PadRef p, float x)
            p:Move(vec2(1.0, 2.0))
            p:Move(10.0, 20.0)
            p:Move(x, x)
            p:Step()
            p:Step(5)
            int n = 3
            p:Step(n)
            p:Scale(4)
            p:Scale(1.5)
            float scaled = 2.0
            p:Scale(scaled)
        end
        function g(PadRef p) : vec2 return p:Pos() end
    )";
    if (!Compile(source, options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();

    Pad pad;
    uint32_t index = 0;
    TEST_REQUIRE(program.FindFunction("f", &index));
    Slot args[2] {};
    args[0].p = &pad;
    args[1].f = 0.5f;
    CallOrFail(vm, index, {args[0], args[1]});
    // vec2 overload, two floats overload, a variable
    TEST_REQUIRE(pad.pos == glm::vec2(11.5f, 22.5f));
    // no arguments, a literal, a variable
    TEST_REQUIRE(pad.steps == 1 + 5 + 3);
    // a literal 4 is an int, the 1.5 and the variable are floats (the float overload doubles)
    TEST_REQUIRE(pad.scaled == 4.0f);

    // the errors
    const auto expect = [&](const std::string& body, const std::string& message) {
        Program p;
        Error e;
        const auto source = "function f(PadRef p) " + body + " end";
        TEST_REQUIRE(!Compile(source, options, &p, &e));
        if (e.Format().find(message) == std::string::npos)
        {
            std::fprintf(stderr, "expected '%s' in '%s'\n", message.c_str(), e.Format().c_str());
            TEST_REQUIRE(!"wrong error");
        }
    };
    expect("p:Move(1.0, 2.0, 3.0)", "'Pad.Move' takes 1 or 2 arguments but 3 are given");
    expect("p:Move(true)", "argument 1 of 'Pad.Move' cannot be bool");
    expect("p:Move(\"a\", 1.0)", "argument 1 of 'Pad.Move' cannot be string");
}

// --- the references to the objects of the host: what keeps the object valid ---
namespace refs {

struct Widget {
    static int live;
    int value = 0;
    bool dead = false;
    explicit Widget(int v = 0) : value(v) { ++live; }
    Widget(const Widget& other) : value(other.value) { ++live; }
    ~Widget() { --live; }
    int Get() const { return value; }
    void Set(int v) { value = v; }
};
int Widget::live = 0;
bool WidgetIsDead(const Widget* widget)
{ return widget->dead; }

// a class that is both a value and a reference
struct Gadget {
    int n = 0;
    int Get() const { return n; }
    void Set(int v) { n = v; }
};

// a class that is only a value
struct Chip {
    int n = 0;
    int Get() const { return n; }
    void Set(int v) { n = v; }
};
Chip g_chip;

// a class whose objects are only valid in the function that gets them (Usage::Scoped)
struct Probe {
    int n = 0;
    int Get() const { return n; }
    void Set(int v) { n = v; }
};
Probe g_probe;

Widget g_perma(100);
Widget g_borrowed[2] = {Widget(1), Widget(2)};
std::shared_ptr<Widget> g_shared;
Gadget g_gadget;

perma_ptr<Widget> PermaWidget()
{ return &g_perma; }
scoped_ptr<Probe> PeekProbe(bool there)
{ return there ? &g_probe : nullptr; }
int ReadProbe(const Probe* probe)
{ return probe->n + 5000; }
// the objects that the engine gives are pointers that say how long they live, or copies
Chip ChipCopy()
{ return g_chip; }
borrowed_ptr<Widget> BorrowedWidget(unsigned i)
{ return i < 2 ? &g_borrowed[i] : nullptr; }
std::shared_ptr<Widget> HostShared(int v)
{
    g_shared = std::make_shared<Widget>(v);
    return g_shared;
}
std::unique_ptr<Widget> GiveWidget(int v)
{ return v < 0 ? nullptr : std::make_unique<Widget>(v); }

int ReadPtr(const Widget* widget)
{ return widget->value; }
int ReadRef(const Widget& widget)
{ return widget.value; }
int ReadNullable(nullable_ptr<Widget> widget)
{ return widget ? widget->value : -1; }
int ReadShared(std::shared_ptr<Widget> widget)
{ return widget->value; }
int ReadCopy(Widget widget)
{ return widget.value; }

// A class whose objects are immutable: the scripts only get references to const objects (std::shared_ptr<const T>)
// and nothing that changes the object is bound.
struct Blueprint {
    int value = 0;
    explicit Blueprint(int v) : value(v) { ++Widget::live; }
    ~Blueprint() { --Widget::live; }
    int Get() const { return value; }
    void Mutate() { ++value; }
};
std::shared_ptr<const Blueprint> g_const_shared;
std::shared_ptr<const Blueprint> HostConstShared(int v)
{
    g_const_shared = std::make_shared<const Blueprint>(v);
    return g_const_shared;
}
int ReadConstShared(std::shared_ptr<const Blueprint> blueprint)
{ return blueprint->value + 1000; }
int ReadConstSharedRef(const std::shared_ptr<const Blueprint>& blueprint)
{ return blueprint->value + 2000; }
int ReadConstPtr(const Blueprint* blueprint)
{ return blueprint->value + 3000; }
std::unique_ptr<const Blueprint> GiveConstBlueprint(int v)
{ return std::make_unique<const Blueprint>(v); }

Gadget MakeGadget(int n)
{
    Gadget g;
    g.n = n;
    return g;
}
perma_ptr<Gadget> TheGadget()
{ return &g_gadget; }
int GadgetConstRef(const Gadget& g)
{ return g.n + 1000; }
int GadgetCopy(Gadget g)
{
    g.n += 1;
    return g.n + 2000;
}
int GadgetPtr(const Gadget* g)
{ return g->n + 3000; }

void BindRefs(Registry& registry)
{
    registry.BindClass<Widget, &WidgetIsDead>("Widget", Usage::Ref);
    registry.BindMethod<&Widget::Get>("Widget.Get");
    registry.BindMethod<&Widget::Set>("Widget.Set");
    registry.BindClass<Gadget>("Gadget", Usage::Ref | Usage::Value);
    registry.BindConstructor<Gadget>();
    registry.BindMethod<&Gadget::Get>("Gadget.Get");
    registry.BindMethod<&Gadget::Set>("Gadget.Set");
    registry.BindClass<Chip>("Chip", Usage::Value);
    registry.BindMethod<&Chip::Get>("Chip.Get");
    registry.BindMethod<&Chip::Set>("Chip.Set");
    registry.BindMethod<&ChipCopy>("ChipCopy");
    registry.BindClass<Probe>("Probe", Usage::Ref | Usage::Scoped);
    registry.BindMethod<&Probe::Get>("Probe.Get");
    registry.BindMethod<&Probe::Set>("Probe.Set");
    registry.BindMethod<&PeekProbe>("PeekProbe");
    registry.BindMethod<&ReadProbe>("ReadProbe");
    registry.BindMethod<&PermaWidget>("PermaWidget");
    registry.BindMethod<&BorrowedWidget>("BorrowedWidget");
    registry.BindMethod<&HostShared>("HostShared");
    registry.BindMethod<&GiveWidget>("GiveWidget");
    registry.BindMethod<&ReadPtr>("ReadPtr");
    registry.BindMethod<&ReadRef>("ReadRef");
    registry.BindMethod<&ReadNullable>("ReadNullable");
    registry.BindMethod<&ReadShared>("ReadShared");
    registry.BindMethod<&ReadCopy>("ReadCopy");
    registry.BindClass<const Blueprint>("Blueprint", Usage::Ref);
    registry.BindMethod<&Blueprint::Get>("Blueprint.Get");
    registry.BindMethod<&HostConstShared>("HostConstShared");
    registry.BindMethod<&ReadConstShared>("ReadConstShared");
    registry.BindMethod<&ReadConstSharedRef>("ReadConstSharedRef");
    registry.BindMethod<&ReadConstPtr>("ReadConstPtr");
    registry.BindMethod<&GiveConstBlueprint>("GiveConstBlueprint");
    registry.BindMethod<&MakeGadget>("MakeGadget");
    registry.BindMethod<&TheGadget>("TheGadget");
    registry.BindMethod<&GadgetConstRef>("GadgetConstRef");
    registry.BindMethod<&GadgetCopy>("GadgetCopy");
    registry.BindMethod<&GadgetPtr>("GadgetPtr");
}

struct RefScript {
    Registry registry;
    Program program;
    std::unique_ptr<VM> vm;

    explicit RefScript(const std::string& source)
      : vm(new VM(64 * 1024, 256))
    {
        BindRefs(registry);
        CompileOptions options;
        options.registry = &registry;
        script::Error error;
        if (!Compile(source, options, &program, &error))
        {
            std::fprintf(stderr, "unexpected compile error: %s\nsource:\n%s\n", error.Format().c_str(), source.c_str());
            TEST_REQUIRE(!"compile failed");
        }
        std::string verify_error;
        TEST_REQUIRE(vm->Load(&program, &verify_error));
        vm->Initialize();
    }
    uint32_t Find(const std::string& name) const
    {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return index;
    }
    Slot Call(const std::string& name, std::initializer_list<Slot> args = {})
    { return CallOrFail(*vm, Find(name), args); }
    std::string FailureOf(const std::string& name, std::initializer_list<Slot> args = {})
    {
        std::string error;
        Slot result {};
        TEST_REQUIRE(!vm->Call(Find(name), args.begin(), args.size(), &result, &error));
        return error;
    }
};

std::string RefError(const std::string& source)
{
    Registry registry;
    BindRefs(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

} // namespace refs

void unit_test_compile_reference_kinds()
{
    TEST_CASE(test::Type::Feature)

    using namespace refs;
    g_perma.dead = false;
    for (auto& w : g_borrowed)
        w.dead = false;

    // the references that the engine owns: the ones that outlive the scripts and the ones that can go away
    {
        RefScript s(R"(
            WidgetRef forever
            WidgetRef first
            WidgetRef second
            function keep()
                forever = PermaWidget()
                first = BorrowedWidget(0)
                second = BorrowedWidget(1)
            end
            function sum() : int
                int total = 0
                if forever ~= nil then total += forever:Get() end
                if first ~= nil then total += first:Get() end
                if second ~= nil then total += second:Get() end
                return total
            end
            function nothing() : bool return BorrowedWidget(5) == nil end
            function through_local() : int
                WidgetRef w = PermaWidget()
                w:Set(7)
                return w:Get() + PermaWidget():Get()
            end
        )");
        TEST_REQUIRE(s.Call("sum").i == 0);
        s.Call("keep");
        TEST_REQUIRE(s.Call("sum").i == 100 + 1 + 2);
        TEST_REQUIRE(s.Call("nothing").i == 1);
        // nothing is gone
        TEST_REQUIRE(s.vm->ClearDeadReferences() == 0);
        // the objects that are marked dead are not nil until the host clears the references: they are valid objects
        g_borrowed[1].dead = true;
        g_perma.dead = true;
        TEST_REQUIRE(s.Call("sum").i == 100 + 1 + 2);
        // only the references to objects that can go away are cleared, not the ones of the objects that live forever
        TEST_REQUIRE(s.vm->ClearDeadReferences() == 1);
        TEST_REQUIRE(s.Call("sum").i == 100 + 1);
        TEST_REQUIRE(s.vm->ClearDeadReferences() == 0);
        g_perma.dead = false;
        g_borrowed[1].dead = false;
        TEST_REQUIRE(s.Call("through_local").i == 7 + 7);
        TEST_REQUIRE(g_perma.value == 7);
        g_perma.value = 100;
    }

    // the objects that the VM owns for the script: a shared pointer and a unique pointer
    TEST_REQUIRE(Widget::live == 2 + 1);
    {
        RefScript s(R"(
            WidgetRef kept
            function keep_shared(int v) kept = HostShared(v) end
            function keep_unique(int v) kept = GiveWidget(v) end
            function value() : int
                if kept == nil then return -1 end
                return kept:Get()
            end
            function drop() kept = nil end
            function use_and_forget(int v) : int
                WidgetRef w = GiveWidget(v)
                return w:Get() * 2
            end
            function nil_unique() : bool return GiveWidget(-1) == nil end
            function swap(int v)
                kept = GiveWidget(v)
                kept = GiveWidget(v + 1)
            end
            function read_shared_param() : int
                WidgetRef w = HostShared(4)
                return ReadShared(w)
            end
            function read_with(WidgetRef w) : int return ReadShared(w) end
        )");
        const int base = Widget::live;
        // an object that is not kept lives until the call that made it is over, and the next call begins
        TEST_REQUIRE(s.Call("use_and_forget", {I(21)}).i == 42);
        TEST_REQUIRE(Widget::live == base + 1);
        TEST_REQUIRE(s.Call("nil_unique").i == 1);
        TEST_REQUIRE(Widget::live == base);

        // an object that a variable refers to lives for as long as it does
        s.Call("keep_unique", {I(11)});
        TEST_REQUIRE(Widget::live == base + 1);
        TEST_REQUIRE(s.Call("value").i == 11);
        TEST_REQUIRE(s.Call("value").i == 11);
        TEST_REQUIRE(Widget::live == base + 1);
        s.Call("drop");
        // (the call that drops it is over, nothing refers to it any more)
        TEST_REQUIRE(Widget::live == base);
        TEST_REQUIRE(s.Call("value").i == -1);

        // the variable is assigned again and again in one call: all of them live to the end of the call and then only one stays
        s.Call("swap", {I(30)});
        TEST_REQUIRE(Widget::live == base + 2);
        TEST_REQUIRE(s.Call("value").i == 31);
        TEST_REQUIRE(Widget::live == base + 1);

        // a shared pointer: the host's pointer and the VM's both count
        // (the unique one that the variable held is replaced and destroyed)
        s.Call("keep_shared", {I(5)});
        TEST_REQUIRE(Widget::live == base + 1);
        TEST_REQUIRE(g_shared.use_count() == 2);
        TEST_REQUIRE(s.Call("value").i == 5);
        TEST_REQUIRE(g_shared.use_count() == 2);
        // the host gives its pointer up, the script still has the object
        const auto weak = std::weak_ptr<Widget>(g_shared);
        g_shared.reset();
        TEST_REQUIRE(!weak.expired());
        TEST_REQUIRE(s.Call("value").i == 5);
        s.Call("drop");
        TEST_REQUIRE(weak.expired());
        TEST_REQUIRE(Widget::live == base);

        // a native that takes a shared pointer takes the one of the VM: the objects that are not shared are an error
        TEST_REQUIRE(s.Call("read_shared_param").i == 4);
        TEST_REQUIRE(Contains(s.FailureOf("read_with", {O(&g_perma)}), "argument 1 is not a shared object"));
        TEST_REQUIRE(Contains(s.FailureOf("read_with", {Borrowed(&g_borrowed[0])}), "argument 1 is not a shared object"));
        TEST_REQUIRE(Contains(s.FailureOf("read_with", {O(nullptr)}), "argument 1 is nil"));
    }
    // the VM is gone, so is what it kept (the host still has the last shared pointer that it gave)
    TEST_REQUIRE(Widget::live == 2 + 1 + 1);
    g_shared.reset();
    TEST_REQUIRE(Widget::live == 2 + 1);

    // an object that the script variable holds is destroyed with the VM
    {
        RefScript s(R"(
            WidgetRef kept
            function keep(int v) kept = GiveWidget(v) end
        )");
        s.Call("keep", {I(1)});
        TEST_REQUIRE(Widget::live == 2 + 1 + 1);
    }
    TEST_REQUIRE(Widget::live == 2 + 1);

    // Objects that are immutable (a class bound as const): the references are to const objects,
    // std::shared_ptr<const T> is the same reference type as std::shared_ptr<T>
    {
        TEST_REQUIRE(detail::ReturnClassOf<std::shared_ptr<const Blueprint>>() == RefClassTag<Blueprint>());
        TEST_REQUIRE(detail::ParamClassOf<std::shared_ptr<const Blueprint>>() == RefClassTag<Blueprint>());
        TEST_REQUIRE(detail::ParamClassOf<const std::shared_ptr<const Blueprint>&>() == RefClassTag<Blueprint>());
        TEST_REQUIRE(detail::ReturnClassOf<std::unique_ptr<const Blueprint>>() == RefClassTag<Blueprint>());
        // what can change the object
        static_assert(detail::IsMutableParam<Widget*>() && detail::IsMutableParam<Widget&>());
        static_assert(detail::IsMutableParam<std::shared_ptr<Widget>>() && detail::IsMutableParam<nullable_ptr<Widget>>());
        static_assert(!detail::IsMutableParam<const Widget*>() && !detail::IsMutableParam<const Widget&>());
        static_assert(!detail::IsMutableParam<std::shared_ptr<const Widget>>() && !detail::IsMutableParam<Widget>());
        static_assert(!detail::IsMutableParam<int>() && !detail::IsMutableParam<const std::string&>());
        static_assert(detail::ReturnsConstObject<std::shared_ptr<const Widget>>() && detail::ReturnsConstObject<borrowed_ptr<const Widget>>());
        static_assert(!detail::ReturnsConstObject<std::shared_ptr<Widget>>() && !detail::ReturnsConstObject<perma_ptr<Widget>>());
        static_assert(!detail::ReturnsConstObject<int>());
        Registry registry;
        BindRefs(registry);
        TEST_REQUIRE(registry.GetClass(ClassTag<Blueprint>())->immutable);
        TEST_REQUIRE(!registry.GetClass(ClassTag<Widget>())->immutable);
        RefScript s(R"(
            BlueprintRef kept
            function keep(int v) kept = HostConstShared(v) end
            function read() : int
                if kept == nil then return -1 end
                return ReadConstShared(kept)
            end
            function read_ref() : int return ReadConstSharedRef(kept) end
            function read_ptr() : int return ReadConstPtr(kept) end
            function get() : int return kept:Get() end
            function drop() kept = nil end
            function unique() : int
                BlueprintRef b = GiveConstBlueprint(6)
                return b:Get() * 10 + ReadConstPtr(b) - 3000
            end
            function unique_as_shared() : int return ReadConstShared(GiveConstBlueprint(6)) end
            function read_nil() : int return ReadConstShared(nil) end
        )");
        const int base = Widget::live;
        TEST_REQUIRE(s.Call("read").i == -1);
        s.Call("keep", {I(8)});
        TEST_REQUIRE(Widget::live == base + 1);
        TEST_REQUIRE(g_const_shared.use_count() == 2);
        TEST_REQUIRE(s.Call("read").i == 1008);
        TEST_REQUIRE(s.Call("read_ref").i == 2008);
        TEST_REQUIRE(s.Call("read_ptr").i == 3008);
        TEST_REQUIRE(s.Call("get").i == 8);
        // the host gives its pointer up, the script keeps the object until the variable lets go
        const auto weak = std::weak_ptr<const Blueprint>(g_const_shared);
        g_const_shared.reset();
        TEST_REQUIRE(!weak.expired());
        TEST_REQUIRE(s.Call("get").i == 8);
        s.Call("drop");
        TEST_REQUIRE(weak.expired());
        TEST_REQUIRE(Widget::live == base);
        TEST_REQUIRE(s.Call("unique").i == 60 + 6);
        // a unique pointer to a const object is the VM's, and it is not a shared object
        TEST_REQUIRE(Contains(s.FailureOf("unique_as_shared"), "argument 1 is not a shared object"));
        TEST_REQUIRE(Contains(s.FailureOf("read_nil"), "argument 1 is nil"));
        // (the object of the call before is gone when the next call begins)
        TEST_REQUIRE(Widget::live == base);
        // the object of the immutable class is not a Widget and the other way around
        TEST_REQUIRE(Contains(RefError("function f(BlueprintRef b) : int return ReadShared(b) end"),
                              "argument 1 of 'ReadShared' must be WidgetRef but it is BlueprintRef"));
        TEST_REQUIRE(Contains(RefError("function f(BlueprintRef b) b:Mutate() end"), "the type 'BlueprintRef' has no method 'Mutate'"));
    }
    TEST_REQUIRE(Widget::live == 2 + 1);

    // The objects of a scoped class are only valid in the function: the script can have the reference in a local variable, as a parameter
    // and a result of its functions, but not in a script variable
    {
        RefScript s(R"(
            function use(ProbeRef p) : int
                if p == nil then return -1 end
                p:Set(p:Get() + 1)
                return p:Get()
            end
            function pass_on() : int
                ProbeRef local = PeekProbe(true)
                return use(local) * 10 + ReadProbe(local) - 5000
            end
            function pick() : ProbeRef return PeekProbe(true) end
            function through_function() : int
                ProbeRef p = pick()
                return p:Get()
            end
            function nothing() : int return use(PeekProbe(false)) end
            export function from_host(ProbeRef p) : int return use(p) end
        )");
        g_probe.n = 1;
        TEST_REQUIRE(s.Call("pass_on").i == 2 * 10 + 2);
        TEST_REQUIRE(s.Call("through_function").i == 2);
        TEST_REQUIRE(s.Call("nothing").i == -1);
        TEST_REQUIRE(s.Call("from_host", {O(&g_probe)}).i == 3);
    }

    // what the natives are given: nothing is nil unless the function says so
    {
        RefScript s(R"(
            function ptr(WidgetRef w) : int return ReadPtr(w) end
            function by_ref(WidgetRef w) : int return ReadRef(w) end
            function by_copy(WidgetRef w) : int return ReadCopy(w) end
            function nullable(WidgetRef w) : int return ReadNullable(w) end
            function nullable_nil() : int return ReadNullable(nil) end
            function method(WidgetRef w) : int return w:Get() end
        )");
        Widget w(9);
        const auto before = Widget::live;
        for (const auto& name : {"ptr", "by_ref", "by_copy", "method"})
        {
            TEST_REQUIRE(s.Call(name, {O(&w)}).i == 9);
            TEST_REQUIRE(Contains(s.FailureOf(name, {O(nullptr)}), name == std::string("method") ? "the object is nil" : "argument 1 is nil"));
        }
        // the copy is gone when the call ends
        TEST_REQUIRE(Widget::live == before);
        TEST_REQUIRE(s.Call("nullable", {O(&w)}).i == 9);
        TEST_REQUIRE(s.Call("nullable", {O(nullptr)}).i == -1);
        TEST_REQUIRE(s.Call("nullable_nil").i == -1);
    }

    // a class that is a value and a reference: the natives that take a value take both
    {
        RefScript s(R"(
            function value_to_const() : int
                Gadget g = MakeGadget(5)
                return GadgetConstRef(g)
            end
            function ref_to_const() : int
                GadgetRef r = TheGadget()
                return GadgetConstRef(r)
            end
            function value_to_copy() : int
                Gadget g = Gadget()
                g:Set(8)
                return GadgetCopy(g) * 10 + g:Get()
            end
            function ref_to_copy() : int
                GadgetRef r = TheGadget()
                return GadgetCopy(r) * 10 + r:Get()
            end
            function ref_to_ptr() : int return GadgetPtr(TheGadget()) end
            function methods() : int
                Gadget g = MakeGadget(3)
                GadgetRef r = TheGadget()
                r:Set(g:Get() + 1)
                return r:Get()
            end
        )");
        g_gadget.n = 40;
        TEST_REQUIRE(s.Call("value_to_const").i == 1005);
        TEST_REQUIRE(s.Call("ref_to_const").i == 1040);
        // (a copy: the script's gadget does not change)
        TEST_REQUIRE(s.Call("value_to_copy").i == 2009 * 10 + 8);
        TEST_REQUIRE(s.Call("ref_to_copy").i == 2041 * 10 + 40);
        TEST_REQUIRE(g_gadget.n == 40);
        TEST_REQUIRE(s.Call("ref_to_ptr").i == 3040);
        TEST_REQUIRE(s.Call("methods").i == 4);
        TEST_REQUIRE(g_gadget.n == 4);
    }

    // an object of a value class that a native returns by value is a copy of the script
    {
        RefScript s(R"(
            function copy() : int
                Chip c = ChipCopy()
                c:Set(c:Get() + 5)
                return c:Get()
            end
        )");
        g_chip.n = 10;
        TEST_REQUIRE(s.Call("copy").i == 15);
        TEST_REQUIRE(g_chip.n == 10);
    }
    // What a native can return: the values of the language, a value of a class (a copy) and the pointers that say how
    // long the object lives. A reference to an object (T&, const T&) doesn't say it, so it does not compile (the
    // check is the static_assert in StoreReturn).
    static_assert(detail::IsObjectClass<Widget&> && detail::IsObjectClass<const Widget&>);
    static_assert(!detail::IsObjectClass<std::string&> && !detail::IsObjectClass<perma_ptr<Widget>>);

    // the errors
    const auto expect = [](const std::string& source, const std::string& message) {
        const auto error = RefError(source);
        if (error.find(message) == std::string::npos)
            std::fprintf(stderr, "expected '%s' got '%s'\nsource:\n%s\n", message.c_str(), error.c_str(), source.c_str());
        TEST_REQUIRE(error.find(message) != std::string::npos);
    };
    // a reference is not a value and the value is not a reference
    expect("function f(GadgetRef r) Gadget g = r end", "the value of 'g' must be Gadget but it is GadgetRef");
    expect("function f(Gadget g) GadgetRef r = g end", "the value of 'r' must be GadgetRef but it is Gadget");
    // the natives that take a pointer take a reference only
    expect("function f(Gadget g) : int return GadgetPtr(g) end", "argument 1 of 'GadgetPtr' must be GadgetRef but it is Gadget");
    expect("function f(WidgetRef w) : int return ReadPtr(5) end", "argument 1 of 'ReadPtr' must be WidgetRef but it is int");
    // a reference of another class
    expect("function f(WidgetRef w) : int return GadgetConstRef(w) end", "argument 1 of 'GadgetConstRef' must be Gadget but it is WidgetRef");
    // a class that is only a reference has no value type
    expect("function f(Widget w) end", "'Widget' objects belong to the engine and are not values, use WidgetRef");
    expect("function f() Widget w = Widget() end", "'Widget' objects belong to the engine and are not values, use WidgetRef");
    expect("function f() WidgetRef w = WidgetRef() end", "'WidgetRef' cannot be made by a script");
    // and the one that is a value too can be made
    TEST_REQUIRE(RefError("function f() Gadget g = Gadget() end").empty());
    // a value cannot be kept in a variable, a reference can
    // (a class that is both a value and a reference: the variable of the value type keeps its own copy)
    expect("Gadget g", "a script variable of the type 'Gadget' needs a value");
    TEST_REQUIRE(RefError("GadgetRef g").empty());
    // a scoped class: the reference is not kept
    expect("ProbeRef p", "a script variable cannot hold a ProbeRef, the object is only valid in the function that gets it");
    expect("export function f() : ProbeRef return PeekProbe(true) end", "an exported function cannot return a ProbeRef, the object is only valid in the function that gets it");
    TEST_REQUIRE(RefError("function f(ProbeRef p) ProbeRef q = p end").empty());
    TEST_REQUIRE(RefError("export function f(ProbeRef p) : int return p:Get() end").empty());
    expect("function f(ProbeRef p) WidgetRef w = p end", "the value of 'w' must be WidgetRef but it is ProbeRef");
    // the types of the callbacks
    TEST_REQUIRE(detail::ParamClassOf<const Widget*>() == RefClassTag<Widget>());
    TEST_REQUIRE(detail::ParamClassOf<nullable_ptr<Widget>>() == RefClassTag<Widget>());
    TEST_REQUIRE(detail::ParamClassOf<std::shared_ptr<Widget>>() == RefClassTag<Widget>());
    TEST_REQUIRE(detail::ParamClassOf<const Widget&>() == ClassTag<Widget>());
    TEST_REQUIRE(detail::ParamClassOf<Widget>() == ClassTag<Widget>());
    TEST_REQUIRE(detail::ReturnClassOf<perma_ptr<Widget>>() == RefClassTag<Widget>());
    TEST_REQUIRE(detail::ReturnClassOf<borrowed_ptr<const Widget>>() == RefClassTag<Widget>());
    TEST_REQUIRE(detail::ReturnClassOf<std::unique_ptr<Widget>>() == RefClassTag<Widget>());
    TEST_REQUIRE(detail::ReturnClassOf<Widget>() == ClassTag<Widget>());
}

namespace ops {

// A value class with operators: a point.
struct Pt {
    float x = 0.0f;
    float y = 0.0f;
    Pt() = default;
    Pt(float x, float y) : x(x), y(y) {}
    float GetX() const { return x; }
    float GetY() const { return y; }
    // the natives that give several values
    std::tuple<bool, float> Measure(float limit) const { return {x < limit, x * 10.0f}; }
    std::tuple<Pt, Pt> Halves() const { return {Pt(x / 2.0f, y / 2.0f), Pt(x / 4.0f, y / 4.0f)}; }
    std::tuple<int, glm::mat2, std::string, glm::vec3> Mixed(int a) const
    { return {a + 1, glm::mat2(2.0f), "mix", glm::vec3(1.0f, 2.0f, 3.0f)}; }
};
struct Other {
    float v = 0.0f;
    float GetV() const { return v; }
};
Pt Add(const Pt& a, const Pt& b) { return Pt(a.x + b.x, a.y + b.y); }
Pt Sub(const Pt& a, const Pt& b) { return Pt(a.x - b.x, a.y - b.y); }
Pt ScaleRight(const Pt& a, float s) { return Pt(a.x * s, a.y * s); }
Pt ScaleLeft(float s, const Pt& a) { return Pt(a.x * s, a.y * s); }
Pt ScaleInt(const Pt& a, int s) { return Pt(a.x * float(s) * 10.0f, a.y * float(s) * 10.0f); }
float Dot(const Pt& a, const Pt& b) { return a.x * b.x + a.y * b.y; }
Pt Neg(const Pt& a) { return Pt(-a.x, -a.y); }
Pt Divide(const Pt& a, float s) { return Pt(a.x / s, a.y / s); }

void BindOps(Registry& registry, bool all = true)
{
    registry.BindClass<Pt>("Pt", Usage::Value);
    registry.BindConstructor<Pt, float, float>();
    registry.BindMethod<&Pt::GetX>("Pt.GetX");
    registry.BindMethod<&Pt::GetY>("Pt.GetY");
    registry.BindMethod<&Pt::Measure>("Pt.Measure");
    registry.BindMethod<&Pt::Halves>("Pt.Halves");
    registry.BindMethod<&Pt::Mixed>("Pt.Mixed");
    registry.BindClass<Other>("Other", Usage::Value);
    registry.BindMethod<&Other::GetV>("Other.GetV");
    if (!all)
        return;
    registry.BindOperator<&Add>(Operator::Add);
    registry.BindOperator<&Sub>(Operator::Sub);
    // Pt * float, float * Pt, Pt * int, Pt * Pt are overloads
    registry.BindOperator<&ScaleRight>(Operator::Mul);
    registry.BindOperator<&ScaleLeft>(Operator::Mul);
    registry.BindOperator<&ScaleInt>(Operator::Mul);
    registry.BindOperator<&Dot>(Operator::Mul);
    registry.BindOperator<&Divide>(Operator::Div);
    registry.BindOperator<&Neg>(Operator::Negate);
}

std::string OpsError(const std::string& source, bool all = true)
{
    Registry registry;
    BindOps(registry, all);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

} // namespace ops

void unit_test_compile_operators()
{
    TEST_CASE(test::Type::Feature)

    using namespace ops;
    Registry registry;
    BindOps(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (!Compile(R"(
        function add() : float
            Pt a = Pt(1.0, 2.0)
            Pt b = Pt(10.0, 20.0)
            Pt c = a + b
            return c:GetX() + c:GetY()
        end
        function sub() : float
            Pt c = Pt(10.0, 20.0) - Pt(1.0, 2.0)
            return c:GetX() * 100.0 + c:GetY()
        end
        function chain() : float
            Pt c = Pt(1.0, 1.0) + Pt(2.0, 2.0) - Pt(0.5, 0.5) + Pt(0.5, 0.5)
            return c:GetX()
        end
        function precedence() : float
            Pt c = Pt(1.0, 1.0) + Pt(2.0, 2.0) * 2.0
            return c:GetX()
        end
        function scale_right() : float
            Pt a = Pt(1.0, 2.0)
            Pt c = a * 3.0
            return c:GetY()
        end
        function scale_left() : float
            Pt a = Pt(1.0, 2.0)
            Pt c = 3.0 * a
            return c:GetY()
        end
        function scale_untyped_int() : float
            Pt a = Pt(1.0, 2.0)
            return (a * 3):GetY()
        end
        function scale_int_variable(int s) : float
            Pt a = Pt(1.0, 2.0)
            return (a * s):GetY()
        end
        function dot() : float
            return Pt(1.0, 2.0) * Pt(3.0, 4.0)
        end
        function divide() : float
            return (Pt(8.0, 4.0) / 2.0):GetX()
        end
        function negate() : float
            Pt a = Pt(1.0, -2.0)
            Pt c = -a
            return c:GetX() * 10.0 + c:GetY()
        end
        function negate_twice() : float
            Pt c = - -Pt(1.0, 2.0)
            return c:GetY()
        end
        function in_arguments(Pt a) : float
            return (a + a):GetX() + (-a):GetX()
        end
        function self_assign() : float
            Pt a = Pt(1.0, 1.0)
            a = a + a
            a = a + a
            return a:GetX()
        end
    )", options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name, std::initializer_list<Slot> args = {}) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    };
    TEST_REQUIRE(call("add").f == 33.0f);
    TEST_REQUIRE(call("sub").f == 918.0f);
    TEST_REQUIRE(call("chain").f == 3.0f);
    TEST_REQUIRE(call("precedence").f == 5.0f);
    TEST_REQUIRE(call("scale_right").f == 6.0f);
    TEST_REQUIRE(call("scale_left").f == 6.0f);
    // a number with no type is an int when the overload takes an int, the float one is the same rank for 3.0 only
    TEST_REQUIRE(call("scale_untyped_int").f == 60.0f);
    TEST_REQUIRE(call("scale_int_variable", {MakeSlot(2)}).f == 40.0f);
    TEST_REQUIRE(call("dot").f == 11.0f);
    TEST_REQUIRE(call("divide").f == 4.0f);
    TEST_REQUIRE(call("negate").f == -10.0f + 2.0f);
    TEST_REQUIRE(call("negate_twice").f == 2.0f);
    TEST_REQUIRE(call("self_assign").f == 4.0f);

    // errors
    TEST_REQUIRE(Contains(OpsError("function f(Pt a, Pt b) : Pt return a % b end"), "cannot be used with Pt and Pt"));
    TEST_REQUIRE(Contains(OpsError("function f(Pt a, Other b) : Pt return a + b end"), "the overloads take: (Pt, Pt)"));
    TEST_REQUIRE(Contains(OpsError("function f(Other a) : Other return -a end"), "cannot be used with Other"));
    TEST_REQUIRE(Contains(OpsError("function f(Pt a, string b) : Pt return a * b end"), "'*' cannot be used with Pt and string"));
    TEST_REQUIRE(Contains(OpsError("function f(Pt a) : Pt return a + 1 end"), "cannot be used with Pt and int"));
    // an operator that has not been bound is not there
    TEST_REQUIRE(Contains(OpsError("function f(Pt a, Pt b) : Pt return a + b end", false), "cannot be used with Pt and Pt"));
    TEST_REQUIRE(Contains(OpsError("function f(Pt a) : Pt return -a end", false), "the operator 'unary -' cannot be used with Pt"));
}

namespace casts {

// A hierarchy like the widgets of the UI: the interface is the root, the concrete classes have another base
// class too (multiple inheritance), so the pointer to the root is not the pointer to the object.
struct Model {
    int text = 77;
    virtual ~Model() = default;
};
struct Widget {
    int type;
    int id;
    Widget(int type, int id) : type(type), id(id) {}
    virtual ~Widget() = default;
    int GetId() const { return id; }
    void SetId(int value) { id = value; }
};
struct Button : public Model, public Widget {
    explicit Button(int id) : Widget(1, id) {}
    ~Button() override { ++destroyed; }
    int Press(int times) { presses += times; return presses; }
    int presses = 0;
    static inline int destroyed = 0;
};
struct Slider : public Widget {
    explicit Slider(int id) : Widget(2, id) {}
    int Value() const { return 5; }
};
struct Gadget {};
} // namespace casts

namespace script {
template<> struct ClassRoot<casts::Button> { using Type = casts::Widget; };
template<> struct ClassRoot<casts::Slider> { using Type = casts::Widget; };
}

namespace casts {

casts::Button gButton(10);
casts::Slider gSlider(20);

bool IsButton(const Widget* widget) { return widget->type == 1; }
bool IsSlider(const Widget* widget) { return widget->type == 2; }

perma_ptr<Widget> FindWidget(int index) { return index == 0 ? perma_ptr<Widget>(&gButton) : perma_ptr<Widget>(&gSlider); }
perma_ptr<Button> TheButton() { return perma_ptr<Button>(&gButton); }
std::shared_ptr<Widget> MakeShared() { return std::make_shared<Button>(30); }
std::unique_ptr<Widget> MakeUnique() { return std::make_unique<Button>(40); }
int ButtonText(Button* button) { return button->text; }
int WidgetType(Widget* widget) { return widget->type; }
int SharedId(std::shared_ptr<Button> button) { return button->id; }
int WidgetCount(Widget* widget) { return widget->id; }

void BindCasts(Registry& registry)
{
    registry.BindClass<Widget>("Widget", Usage::Ref);
    registry.BindMethod<&Widget::GetId>("Widget.GetId");
    registry.BindMethod<&Widget::SetId>("Widget.SetId");
    registry.BindDerived<Button, Widget, &IsButton>("Button");
    registry.BindMethod<&Button::Press>("Button.Press");
    registry.BindMethod<&ButtonText>("Button.GetText");
    registry.BindDerived<Slider, Widget, &IsSlider>("Slider");
    registry.BindMethod<&Slider::Value>("Slider.Value");
    registry.BindClass<Gadget>("Gadget", Usage::Ref);
    registry.BindMethod<&FindWidget>("FindWidget");
    registry.BindMethod<&TheButton>("TheButton");
    registry.BindMethod<&MakeShared>("MakeShared");
    registry.BindMethod<&MakeUnique>("MakeUnique");
    registry.BindMethod<&WidgetType>("WidgetType");
    registry.BindMethod<&SharedId>("SharedId");
}

std::string CastError(const std::string& source)
{
    Registry registry;
    BindCasts(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

} // namespace casts

namespace ctors {

struct Box {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    Box() = default;
    Box(float x, float y) : x(x), y(y) {}
    Box(float x, float y, float w, float h) : x(x), y(y), w(w), h(h) {}
    explicit Box(int side) : w(static_cast<float>(side)), h(static_cast<float>(side)) {}
    Box(const Box& other, float shift) : x(other.x + shift), y(other.y), w(other.w), h(other.h) {}
    float GetX() const { return x; }
    void SetX(float value) { x = value; }
    float Area() const { return w * h; }
};
// a class that has no constructor without parameters
struct Seg {
    float a = 0.0f;
    Seg(float a, float b) : a(a + b) {}
    explicit Seg(float a) : a(a) {}
    float GetA() const { return a; }
};

void BindCtors(Registry& registry)
{
    registry.BindClass<Box>("Box", Usage::Value);
    registry.BindConstructor<Box>();
    registry.BindConstructor<Box, float, float>();
    registry.BindConstructor<Box, float, float, float, float>();
    registry.BindConstructor<Box, int>();
    registry.BindConstructor<Box, const Box&, float>();
    registry.BindMethod<&Box::Area>("Box.Area");
    registry.BindField<&Box::GetX, &Box::SetX>("Box.x");
    registry.BindClass<Seg>("Seg", Usage::Value);
    registry.BindConstructor<Seg, float, float>();
    registry.BindConstructor<Seg, float>();
    registry.BindMethod<&Seg::GetA>("Seg.GetA");
}

std::string CtorError(const std::string& source)
{
    Registry registry;
    BindCtors(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

} // namespace ctors

// The objects of the classes that the host defines (the value classes) can be the variables of the script. A variable
// at the top level keeps its object from one call to the next, and it is a value like any other: the others get copies.
void unit_test_compile_value_class_variables()
{
    TEST_CASE(test::Type::Feature)

    using namespace ctors;
    Registry registry;
    BindCtors(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (!Compile(R"(
        Box saved = Box(1.0, 2.0)
        Box other = Box()
        Box shape = Box(1.0, 2.0, 3.0, 4.0)
        float calls = 0.0

        function bump() : float
            saved.x = saved.x + 1.0
            return saved.x
        end
        function read() : float
            return saved.x
        end
        function area() : float
            return shape:Area()
        end
        function snapshot() : float
            Box copy = saved
            copy.x = 100.0
            return saved.x
        end
        function replace(float v)
            saved = Box(v, 0.0)
        end
        function store_local(float v)
            Box local = Box(v, 0.0)
            saved = local
            local.x = -1.0
        end
        function store_global_to_global()
            other = saved
            saved.x = 55.0
        end
        function read_other() : float
            return other.x
        end
        function pass_global() : float
            change(saved)
            return saved.x
        end
        function change(Box b)
            b.x = 77.0
        end
        function returned() : float
            Box b = give()
            b.x = 5.0
            return saved.x
        end
        function give() : Box
            return saved
        end
    )", options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name, std::initializer_list<Slot> args = {}) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    };

    // the variables keep their objects between the calls
    TEST_REQUIRE(call("read").f == 1.0f);
    TEST_REQUIRE(call("bump").f == 2.0f);
    TEST_REQUIRE(call("bump").f == 3.0f);
    TEST_REQUIRE(call("read").f == 3.0f);
    TEST_REQUIRE(call("area").f == 12.0f);

    // copies are not the variable
    TEST_REQUIRE(call("snapshot").f == 3.0f);
    TEST_REQUIRE(call("pass_global").f == 3.0f);
    TEST_REQUIRE(call("returned").f == 3.0f);

    // assigning a variable
    call("replace", {MakeSlot(10.0f)});
    TEST_REQUIRE(call("read").f == 10.0f);
    call("store_local", {MakeSlot(20.0f)});
    TEST_REQUIRE(call("read").f == 20.0f);
    call("store_global_to_global");
    TEST_REQUIRE(call("read").f == 55.0f);
    TEST_REQUIRE(call("read_other").f == 20.0f);

    // and the objects were not lost when the memory of the calls was released
    for (int i=0; i<10; ++i)
        call("bump");
    TEST_REQUIRE(call("read").f == 65.0f);
    TEST_REQUIRE(call("area").f == 12.0f);
}

void unit_test_compile_constructors()
{
    TEST_CASE(test::Type::Feature)

    using namespace ctors;
    Registry registry;
    BindCtors(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (!Compile(R"(
        function empty() : float
            Box b = Box()
            return b.x + b:Area()
        end
        function two() : float
            Box b = Box(3.0, 4.0)
            return b.x * 10.0 + b:Area()
        end
        function four() : float
            Box b = Box(1.0, 2.0, 3.0, 4.0)
            return b.x + b:Area()
        end
        function side() : float
            Box b = Box(5)
            return b:Area()
        end
        function copy() : float
            Box a = Box(1.0, 2.0, 3.0, 4.0)
            Box b = Box(a, 10.0)
            return b.x + b:Area()
        end
        function initializer() : float
            Box b = Box{ x = 7.0 }
            return b.x
        end
        function argument(Box b) : float
            return b.x
        end
        function nested() : float
            return argument(Box(9.0, 1.0))
        end
        function assigned() : float
            Box a = Box(1.0, 2.0)
            Box b = a
            b.x = 9.0
            return a.x * 100.0 + b.x
        end
        function reassigned() : float
            Box a = Box(1.0, 2.0)
            Box b = Box(5.0, 6.0)
            b = a
            a.x = 7.0
            return b.x
        end
        function passed() : float
            Box a = Box(1.0, 2.0)
            change(a)
            return a.x
        end
        function change(Box b)
            b.x = 9.0
        end
        function chained() : float
            Box a = Box(1.0, 2.0)
            Box b = a
            Box c = b
            c.x = 3.0
            b.x = 2.0
            return a.x * 100.0 + b.x * 10.0 + c.x
        end
        function seg() : float
            Seg a = Seg(1.0, 2.0)
            Seg b = Seg(10.0)
            return a:GetA() + b:GetA()
        end
    )", options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, {});
    };
    TEST_REQUIRE(call("empty").f == 0.0f);
    TEST_REQUIRE(call("two").f == 30.0f);
    TEST_REQUIRE(call("four").f == 1.0f + 12.0f);
    TEST_REQUIRE(call("side").f == 25.0f);
    TEST_REQUIRE(call("copy").f == 11.0f + 12.0f);
    TEST_REQUIRE(call("initializer").f == 7.0f);
    TEST_REQUIRE(call("nested").f == 9.0f);
    TEST_REQUIRE(call("seg").f == 13.0f);
    // the objects of a class are values: changing a copy does not change the original
    TEST_REQUIRE(call("assigned").f == 100.0f + 9.0f);
    TEST_REQUIRE(call("reassigned").f == 1.0f);
    TEST_REQUIRE(call("passed").f == 1.0f);
    TEST_REQUIRE(call("chained").f == 100.0f + 20.0f + 3.0f);

    const auto Err = [](const std::string& body) { return CtorError("function f() " + body + " end"); };
    TEST_REQUIRE(Contains(Err("Box b = Box(1.0, 2.0, 3.0) return"), "takes 0 or 2 or 4 or 1 arguments but 3 are given"));
    TEST_REQUIRE(Contains(Err("Box b = Box('x') return"), "cannot be string, the constructors take: "));
    TEST_REQUIRE(Contains(Err("Box b = Box('x') return"), "(int)"));
    TEST_REQUIRE(Contains(Err("Box b = Box(1.0, 'x') return"), "argument 2 of 'Box' cannot be string"));
    TEST_REQUIRE(Contains(Err("Seg s = Seg{ } return"), "'Seg' is made with arguments"));
    TEST_REQUIRE(Contains(Err("Box b = Box(1.0, 2) return"), "cannot be"));
}

void unit_test_compile_casts()
{
    TEST_CASE(test::Type::Feature)

    using namespace casts;
    Registry registry;
    BindCasts(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (!Compile(R"(
        ButtonRef kept = nil

        function cast_works() : int
            WidgetRef w = FindWidget(0)
            ButtonRef b = w as Button
            if b == nil then return -1 end
            return b:GetId() * 100 + b:Press(3)
        end
        function cast_other_type() : bool
            WidgetRef w = FindWidget(1)
            ButtonRef b = w as Button
            return b == nil
        end
        function cast_slider() : int
            WidgetRef w = FindWidget(1)
            SliderRef s = w as Slider
            if s == nil then return -1 end
            return s:Value() + s:GetId()
        end
        function cast_nil() : bool
            WidgetRef w = nil
            ButtonRef b = w as Button
            return b == nil
        end
        function upcast() : int
            ButtonRef b = TheButton()
            WidgetRef w = b
            return w:GetId() + WidgetType(b)
        end
        function same_object() : bool
            WidgetRef w = FindWidget(0)
            ButtonRef b = w as Button
            ButtonRef c = TheButton()
            return b == w and b == c and c == w
        end
        function inherited() : int
            ButtonRef b = TheButton()
            b:SetId(11)
            return b:GetId() + b:GetText()
        end
        function parenthesis() : int
            return (FindWidget(0) as Button):GetId()
        end
        function as_base() : int
            ButtonRef b = TheButton()
            WidgetRef w = b as Widget
            ButtonRef again = w as Button
            return w:GetId() + again:Press(1)
        end
        function shared() : int
            WidgetRef w = MakeShared()
            ButtonRef b = w as Button
            return SharedId(b)
        end
        function unique_kept() : int
            kept = MakeUnique() as Button
            return kept:GetId()
        end
        function unique_dropped() : int
            kept = nil
            return 0
        end
        function unique_temporary() : int
            ButtonRef b = MakeUnique() as Button
            return b:GetId()
        end
    )", options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name, std::initializer_list<Slot> args = {}) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    };
    TEST_REQUIRE(call("cast_works").i == 10 * 100 + 3);
    TEST_REQUIRE(call("cast_other_type").i == 1);
    TEST_REQUIRE(call("cast_slider").i == 25);
    TEST_REQUIRE(call("cast_nil").i == 1);
    TEST_REQUIRE(call("upcast").i == 10 + 1);
    TEST_REQUIRE(call("same_object").i == 1);
    TEST_REQUIRE(call("inherited").i == 11 + 77);
    TEST_REQUIRE(call("parenthesis").i == 11);
    TEST_REQUIRE(call("as_base").i == 11 + 4);
    TEST_REQUIRE(call("shared").i == 30);

    // the object that the VM owns lives while a script variable keeps the cast reference, and dies after it
    // (the objects that the calls made are released when the next call begins)
    const auto flush = [&]() { call("cast_nil"); };
    flush();
    TEST_REQUIRE(Button::destroyed == 1);
    TEST_REQUIRE(call("unique_temporary").i == 40);
    flush();
    TEST_REQUIRE(Button::destroyed == 2);
    // the object that the VM owns lives while a script variable keeps the cast reference, and dies after it
    TEST_REQUIRE(call("unique_kept").i == 40);
    flush();
    TEST_REQUIRE(Button::destroyed == 2);
    TEST_REQUIRE(call("unique_dropped").i == 0);
    flush();
    TEST_REQUIRE(Button::destroyed == 3);

    // the errors
    TEST_REQUIRE(Contains(CastError("function f(WidgetRef w) : bool GadgetRef g = w as Gadget return g == nil end"),
                          "cannot cast Widget"));
    TEST_REQUIRE(Contains(CastError("function f(WidgetRef w) : bool GadgetRef g = w as Gadget return g == nil end"),
                          "does not derive from Widget"));
    TEST_REQUIRE(Contains(CastError("function f(ButtonRef b) : bool SliderRef s = b as Slider return s == nil end"),
                          "Slider does not derive from Button"));
    TEST_REQUIRE(Contains(CastError("function f(WidgetRef w) : bool ButtonRef b = w as ButtonRef return b == nil end"),
                          "written without Ref: as Button"));
    TEST_REQUIRE(Contains(CastError("function f(WidgetRef w) : bool ButtonRef b = w as Nothing return b == nil end"),
                          "'Nothing' is not a class"));
    TEST_REQUIRE(Contains(CastError("function f(int a) : bool ButtonRef b = a as Button return b == nil end"),
                          "'as' needs a reference"));
    TEST_REQUIRE(Contains(CastError("function f(WidgetRef w) : int return w as Button:GetId() end"),
                          "put the cast in parentheses"));
    // a reference to a class above the class does not fit a variable of the class below
    TEST_REQUIRE(Contains(CastError("function f(WidgetRef w) : bool ButtonRef b = w return b == nil end"), "ButtonRef"));
    TEST_REQUIRE(Contains(CastError("function f(WidgetRef w) : int return w:Press(1) end"), "no method 'Press'"));
    TEST_REQUIRE(CastError("function f(ButtonRef b) : int return b:GetId() end").empty());
}

namespace text_ops {
// a value class that has its own text
struct Money {
    int cents = 0;
    Money() = default;
    explicit Money(int c) : cents(c) {}
};
// a class that is only a reference and has its own text
struct Account {
    std::string owner;
};
// a class that has no text function
struct Plain {
    int n = 0;
};
Account g_account {"sam"};
perma_ptr<Account> TheAccount(bool there)
{ return there ? perma_ptr<Account>(&g_account) : perma_ptr<Account>(nullptr); }
std::string MoneyText(const Money& m)
{ return std::to_string(m.cents / 100) + "." + (m.cents % 100 < 10 ? "0" : "") + std::to_string(m.cents % 100) + " EUR"; }
std::string AccountText(const Account& a)
{ return "Account of " + a.owner; }

void Bind(Registry& registry, bool with_text = true)
{
    registry.BindClass<Money>("Money", Usage::Value);
    registry.BindConstructor<Money, int>();
    registry.BindClass<Account>("Account", Usage::Ref);
    registry.BindMethod<&TheAccount>("TheAccount");
    registry.BindClass<Plain>("Plain", Usage::Value);
    registry.BindConstructor<Plain>();
    if (with_text)
    {
        registry.BindOperator<&MoneyText>(Operator::ToString);
        registry.BindOperator<&AccountText>(Operator::ToString);
    }
}
} // namespace text_ops

void unit_test_compile_host_tostring()
{
    TEST_CASE(test::Type::Feature)

    using namespace text_ops;
    Registry registry;
    Bind(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (!Compile(R"(
        function value() : string return tostring(Money(1250)) end
        function variable(int c) : string
            Money m = Money(c)
            return 'cost ' .. tostring(m) .. '!'
        end
        function ref() : string return tostring(TheAccount(true)) end
        function ref_nil() : string return tostring(TheAccount(false)) end
        function ref_variable(bool there) : string
            AccountRef a = TheAccount(there)
            string t = tostring(a)
            return t .. '|' .. tostring(a)
        end
        function literal_nil() : string return tostring(nil) end
        function default_text() : string return tostring(Plain())
        end
        function in_a_param(Money m) : string return tostring(m) end
        function concatenated() : string
            return tostring(5) .. tostring(Money(5))
        end
    )", options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name, std::initializer_list<Slot> args = {}) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return Text(CallOrFail(vm, index, args));
    };
    TEST_REQUIRE(call("value") == "12.50 EUR");
    TEST_REQUIRE(call("variable", {MakeSlot(305)}) == "cost 3.05 EUR!");
    TEST_REQUIRE(call("ref") == "Account of sam");
    TEST_REQUIRE(call("ref_nil") == "nil");
    TEST_REQUIRE(call("ref_variable", {MakeSlot(true)}) == "Account of sam|Account of sam");
    TEST_REQUIRE(call("ref_variable", {MakeSlot(false)}) == "nil|nil");
    TEST_REQUIRE(call("literal_nil") == "nil");
    // a class with no text function keeps the default text: the class and the address
    TEST_REQUIRE(call("default_text").rfind("Plain 0x", 0) == 0);
    TEST_REQUIRE(call("concatenated") == "50.05 EUR");

    // without the text function the default is used
    {
        Registry plain;
        Bind(plain, false);
        options.registry = &plain;
        Program other;
        TEST_REQUIRE(Compile("function f() : string return tostring(Money(5)) end", options, &other, &error));
        VM vm2(64 * 1024, 256);
        TEST_REQUIRE(vm2.Load(&other, &verify_error));
        vm2.Initialize();
        uint32_t index = 0;
        TEST_REQUIRE(other.FindFunction("f", &index));
        TEST_REQUIRE(Text(CallOrFail(vm2, index, {})).rfind("Money 0x", 0) == 0);
    }
}

namespace lib_tuple {
std::tuple<bool, float> Probe(float limit) { return {limit > 1.0f, limit * 2.0f}; }
}

void unit_test_compile_library_tuple()
{
    TEST_CASE(test::Type::Feature)

    Registry registry;
    registry.BindFunction<&lib_tuple::Probe>("probe", "Measure");
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    TEST_REQUIRE(Compile(R"(
        function f(float x) : float
            bool ok, float twice = probe.Measure(x)
            if ok then return twice end
            return -1.0
        end
    )", options, &program, &error));
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    uint32_t index = 0;
    TEST_REQUIRE(program.FindFunction("f", &index));
    TEST_REQUIRE(CallOrFail(vm, index, {MakeSlot(3.0f)}).f == 6.0f);
    TEST_REQUIRE(CallOrFail(vm, index, {MakeSlot(0.5f)}).f == -1.0f);

    // the values must be taken apart in a declaration
    Program other;
    TEST_REQUIRE(!Compile("function f() : float return probe.Measure(1.0) end", options, &other, &error));
    TEST_REQUIRE(Contains(error.Format(), "gives several values"));
}

// format(text, values...)
std::string FormatError(const std::string& source)
{
    Registry registry;
    text_ops::Bind(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (Compile(source, options, &program, &error))
        return "";
    return error.Format();
}

void unit_test_compile_format()
{
    TEST_CASE(test::Type::Feature)

    Registry registry;
    text_ops::Bind(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    const bool compiled = Compile(R"(
        int counter = 0
        struct Pair
            int a
            string b
        end
        function Next() : int
            counter = counter + 1
            return counter
        end
        function example() : string
            return format("hello %1, it's %2pm", "world", 2)
        end
        function variables(string who, int hour) : string
            return format("hello %1, it's %2pm", who, hour)
        end
        function reordered(string a, string b) : string return format('%2 %1 %2', a, b) end
        function percent(int n) : string return format('%1% of 100%%, 50% and %x and %', n) end
        function nothing() : string return format('plain text') end
        function empty() : string return format('') end
        function only(int n) : string return format('%1', n) end
        function adjacent(int a, int b) : string return format('%1%2', a, b) end
        function many(int a) : string
            return format('%1 %2 %3 %4 %5 %6 %7 %8 %9 %10 %11', a, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)
        end
        function types(int i, unsigned u, float f, double d, bool b, vec3 v) : string
            return format('%1|%2|%3|%4|%5|%6', i, u, f, d, b, v)
        end
        function structs() : string
            Pair p = Pair{ a = 3, b = 'x' }
            return format('pair: %1', p)
        end
        function host(int cents) : string
            Money m = Money(cents)
            return format('%1 and %2', m, 'nobody')
        end
        function constants() : string return format('%1 %2 %3', 5, 'five', 2.5) end
        function no_rescan(string s) : string return format('%1 %2', s, 7) end
        -- each value is evaluated once, in the order that it is written: the first is 1, the second 2 ...
        function once() : string return format('%2 %2 %1', Next(), Next()) end
        function unused() : string
            string text = format('%1', 'used', Next(), Next())
            return text .. tostring(counter)
        end
    )", options, &program, &error);
    if (!compiled)
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
    TEST_REQUIRE(compiled);
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name, std::initializer_list<Slot> args = {}) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return Text(CallOrFail(vm, index, args));
    };
    TEST_REQUIRE(call("example") == "hello world, it's 2pm");
    TEST_REQUIRE(call("variables", {Str("sam"), MakeSlot(11)}) == "hello sam, it's 11pm");
    TEST_REQUIRE(call("reordered", {Str("a"), Str("b")}) == "b a b");
    // %% is a %, and a % that is not followed by a digit stays a %
    TEST_REQUIRE(call("percent", {MakeSlot(5)}) == "5% of 100%, 50% and %x and %");
    TEST_REQUIRE(call("nothing") == "plain text");
    TEST_REQUIRE(call("empty") == "");
    TEST_REQUIRE(call("only", {MakeSlot(-4)}) == "-4");
    TEST_REQUIRE(call("adjacent", {MakeSlot(1), MakeSlot(2)}) == "12");
    // %10 is the tenth value, not the first followed by a 0
    TEST_REQUIRE(call("many", {MakeSlot(1)}) == "1 2 3 4 5 6 7 8 9 10 11");
    TEST_REQUIRE(call("types", {MakeSlot(-1), MakeSlot(2u), MakeSlot(0.5f), MakeSlot(2.25), MakeSlot(true), MakeSlot(1.0f, 2.0f, 3.0f)}) ==
                 "-1|2|0.5|2.25|true|vec3(1.0, 2.0, 3.0)");
    TEST_REQUIRE(call("structs") == "pair: Pair{a=3, b='x'}");
    // the tostring that the host gave to its class
    TEST_REQUIRE(call("host", {MakeSlot(1250)}) == "12.50 EUR and nobody");
    TEST_REQUIRE(call("constants") == "5 five 2.5");
    // the text of a value is not read for placeholders again
    TEST_REQUIRE(call("no_rescan", {Str("%2")}) == "%2 7");
    TEST_REQUIRE(call("once") == "2 2 1");

    // the mistakes
    const auto Err = [](const std::string& body) { return FormatError("function f(string s, int i) : string " + body + " end"); };
    TEST_REQUIRE(Contains(Err("return format()"), "needs the text and the values"));
    TEST_REQUIRE(Contains(Err("return format(s, i)"), "must be a constant"));
    TEST_REQUIRE(Contains(Err("return format(5, i)"), "must be the text, a string"));
    TEST_REQUIRE(Contains(Err("return format('%3', i, i)"), "placeholder %3 but only 2 values are given"));
    TEST_REQUIRE(Contains(Err("return format('%1')"), "placeholder %1 but no values are given"));
    TEST_REQUIRE(Contains(Err("return format('%2', i)"), "placeholder %2 but only 1 value is given"));
    TEST_REQUIRE(Contains(Err("return format('%0', i)"), "start from %1"));
    TEST_REQUIRE(Contains(FormatError("function format() end"), "'format' is a built-in function"));
    TEST_REQUIRE(Contains(FormatError("int format = 1"), "'format' is a built-in function"));
    TEST_REQUIRE(Err("return format('%1 %%', i)").empty());
}

void unit_test_compile_tuples()
{
    TEST_CASE(test::Type::Feature)

    using namespace ops;
    Registry registry;
    BindOps(registry);
    CompileOptions options;
    options.registry = &registry;
    Program program;
    script::Error error;
    if (!Compile(R"(
        function measure(float limit) : float
            Pt p = Pt(3.0, 4.0)
            bool below, float scaled = p:Measure(limit)
            if below then return scaled end
            return -scaled
        end
        function skip_second() : bool
            Pt p = Pt(3.0, 4.0)
            bool below, _ = p:Measure(5.0)
            return below
        end
        function skip_first() : float
            Pt p = Pt(3.0, 4.0)
            _, float scaled = p:Measure(5.0)
            return scaled
        end
        function objects() : float
            Pt p = Pt(8.0, 4.0)
            Pt a, Pt b = p:Halves()
            return a:GetX() * 10.0 + b:GetY()
        end
        function only_one() : float
            _, Pt b = Pt(8.0, 4.0):Halves()
            return b:GetX()
        end
        function mixed() : float
            int n, mat2 m, string s, vec3 v = Pt(1.0, 1.0):Mixed(41)
            float r = float(n)
            if s == 'mix' then r += 0.5 end
            vec2 scaled = m * vec2(1.0, 1.0)
            return r + scaled.x + v.z
        end
        function after() : int
            int before = 5
            bool ok, float scaled = Pt(1.0, 1.0):Measure(2.0)
            int later = 7
            if ok then return before + later end
            return 0
        end
        function twice() : float
            bool a, float x = Pt(1.0, 1.0):Measure(0.0)
            bool b, float y = Pt(2.0, 1.0):Measure(5.0)
            if b and not a then return x + y end
            return 0.0
        end
    )", options, &program, &error))
    {
        std::fprintf(stderr, "unexpected compile error: %s\n", error.Format().c_str());
        TEST_REQUIRE(!"compile failed");
    }
    VM vm(64 * 1024, 256);
    std::string verify_error;
    TEST_REQUIRE(vm.Load(&program, &verify_error));
    vm.Initialize();
    const auto call = [&](const char* name, std::initializer_list<Slot> args = {}) {
        uint32_t index = 0;
        TEST_REQUIRE(program.FindFunction(name, &index));
        return CallOrFail(vm, index, args);
    };
    TEST_REQUIRE(call("measure", {MakeSlot(5.0f)}).f == 30.0f);
    TEST_REQUIRE(call("measure", {MakeSlot(1.0f)}).f == -30.0f);
    TEST_REQUIRE(call("skip_second").i == 1);
    TEST_REQUIRE(call("skip_first").f == 30.0f);
    TEST_REQUIRE(call("objects").f == 40.0f + 1.0f);
    TEST_REQUIRE(call("only_one").f == 2.0f);
    TEST_REQUIRE(call("mixed").f == 42.5f + 2.0f + 3.0f);
    TEST_REQUIRE(call("after").i == 12);
    TEST_REQUIRE(call("twice").f == 10.0f + 20.0f);

    // errors
    const auto Err = [](const std::string& body) { return OpsError("function f() " + body + " end"); };
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) bool a, float b, float c = p:Measure(1.0)"), "gives 2 values (bool, float) but 3 variables are given"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) bool a = p:Measure(1.0)"), "gives several values (bool, float), take them apart"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) bool a, int b = p:Measure(1.0)"), "must be int but it is float"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) float a, float b = p:Measure(1.0)"), "must be float but it is bool"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) p:Measure(1.0)"), "gives several values"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) float x = 1.0 + p:Measure(1.0)"), "gives several values"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) bool a, float b = p:GetX()"), "does not give several values"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) bool a, float a = p:Measure(1.0)"), "'a' is already declared"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) bool a, float b = p:Measure(1.0) return b"), "return"));
    TEST_REQUIRE(Contains(Err("int _ = 1"), "'_' is not a name"));
    TEST_REQUIRE(Contains(Err("Pt p = Pt(1.0, 1.0) bool a, float b = 1.0"), "values of a call"));
}

EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_compile_arithmetic();
    unit_test_compile_object_literals();
    unit_test_compile_structs();
    unit_test_compile_arrays();
    unit_test_compile_arrays_use_the_arena();
    unit_test_compile_array_errors();
    unit_test_compile_vector_containers();
    unit_test_compile_vector_errors();
    unit_test_compile_enums();
    unit_test_compile_tostring_everything();
    unit_test_compile_container_strings();
    unit_test_compile_dict_string_keys();
    unit_test_compile_dicts();
    unit_test_compile_dict_errors();
    unit_test_compile_struct_variables();
    unit_test_compile_struct_layout();
    unit_test_compile_struct_include();
    unit_test_compile_struct_errors();
    unit_test_compile_string_variables_use_the_allocator();
    unit_test_compile_vectors_use_the_allocator();
    unit_test_compile_dicts_use_the_allocator();
    unit_test_compile_bitwise();
    unit_test_compile_literals();
    unit_test_compile_doubles();
    unit_test_compile_strings();
    unit_test_compile_constants();
    unit_test_compile_control_flow();
    unit_test_compile_logic();
    unit_test_compile_float_branches();
    unit_test_compile_vectors();
    unit_test_compile_math();
    unit_test_compile_calls();
    unit_test_compile_variables();
    unit_test_compile_natives();
    unit_test_compile_native_integers();
    unit_test_compile_self_properties();
    unit_test_compile_self_property_arrays();
    unit_test_compile_properties_by_name();
    unit_test_compile_object_types();
    unit_test_compile_import_export();
    unit_test_compile_examples();
    unit_test_compile_matrices();
    unit_test_compile_matrices_in_programs();
    unit_test_compile_matrix_errors();
    unit_test_math_library_functions_match_instructions();
    unit_test_host_libraries();
    unit_test_host_libraries_errors();
    unit_test_compile_method_overloads();
    unit_test_compile_reference_kinds();
    unit_test_compile_operators();
    unit_test_compile_host_tostring();
    unit_test_compile_format();
    unit_test_compile_tuples();
    unit_test_compile_library_tuple();
    unit_test_compile_casts();
    unit_test_compile_constructors();
    unit_test_compile_value_class_variables();
    unit_test_compile_utf8_strings();
    unit_test_math_round_lerp_min_max();
    unit_test_math_round_lerp_errors();
    unit_test_matrix_transforms();
    unit_test_matrix_transform_errors();
    unit_test_compile_compound_assignment_and_continue();
    unit_test_compile_user_guide();
    unit_test_compile_include();
    unit_test_compile_errors();
    unit_test_compile_fuzz();
    return 0;
}
) // TEST_MAIN
