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

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "base/test_minimal.h"
#include "script/lexer.h"
#include "script/parser.h"

using namespace script;

namespace {

std::vector<Token> Lex(const std::string& source)
{
    std::vector<Token> tokens;
    Error error;
    if (!Tokenize(source, &tokens, &error))
    {
        std::fprintf(stderr, "unexpected lexer error: %s\nsource: %s\n", error.Format().c_str(), source.c_str());
        TEST_REQUIRE(!"lexer failed");
    }
    return tokens;
}

// Returns the error text, or an empty string if the source tokenizes.
std::string LexError(const std::string& source)
{
    std::vector<Token> tokens;
    Error error;
    if (Tokenize(source, &tokens, &error))
        return "";
    return error.Format();
}

std::string ParseDump(const std::string& source)
{
    ast::Module module;
    Error error;
    if (!Parse(source, &module, &error))
    {
        std::fprintf(stderr, "unexpected parse error: %s\nsource: %s\n", error.Format().c_str(), source.c_str());
        TEST_REQUIRE(!"parse failed");
    }
    return ast::Dump(module);
}

// Returns the error text, or an empty string if the source parses.
std::string ParseError(const std::string& source)
{
    ast::Module module;
    Error error;
    if (Parse(source, &module, &error))
        return "";
    return error.Format();
}

// Parse a function body and return the dump of the statements.
std::string Body(const std::string& statements)
{
    return ParseDump("function f()\n" + statements + "\nend");
}

bool Contains(const std::string& text, const std::string& part)
{ return text.find(part) != std::string::npos; }

int g_error_mismatches = 0;

// Check the position and the message of a parse error. The mismatches
// are all reported and counted so that one run shows every problem.
void ExpectError(const std::string& source, const std::string& position, const std::string& message)
{
    const auto error = ParseError(source);
    if (error.rfind(position, 0) != 0 || !Contains(error, message))
    {
        std::fprintf(stderr, "expected error '%s ... %s' got '%s'\nsource: %s\n",
                     position.c_str(), message.c_str(), error.c_str(), source.c_str());
        ++g_error_mismatches;
    }
}

} // namespace

void unit_test_lexer()
{
    TEST_CASE(test::Type::Feature)

    {
        const auto tokens = Lex("");
        TEST_REQUIRE(tokens.size() == 1);
        TEST_REQUIRE(tokens[0].kind == Tok::Eof);
    }
    {
        const auto tokens = Lex("  -- just a comment\n\t--[[ and a block\n comment ]]  ");
        TEST_REQUIRE(tokens.size() == 1);
        TEST_REQUIRE(tokens[0].kind == Tok::Eof);
        // the position of the end is after the comments
        TEST_REQUIRE(tokens[0].loc.line == 3);
    }

    // keywords, type names and identifiers
    {
        const auto tokens = Lex("function foo vec2 float mat3 end Node _x1 and or not");
        const Tok expected[] = {Tok::Function, Tok::Identifier, Tok::TypeName, Tok::TypeName, Tok::TypeName,
                                Tok::End, Tok::Identifier, Tok::Identifier, Tok::And, Tok::Or, Tok::Not, Tok::Eof};
        TEST_REQUIRE(tokens.size() == sizeof(expected) / sizeof(expected[0]));
        for (size_t i=0; i<tokens.size(); ++i)
            TEST_REQUIRE(tokens[i].kind == expected[i]);
        TEST_REQUIRE(tokens[1].text == "foo");
        TEST_REQUIRE(tokens[2].type == Type::Vec2);
        TEST_REQUIRE(tokens[3].type == Type::Float);
        TEST_REQUIRE(tokens[4].type == Type::Mat3);
        TEST_REQUIRE(tokens[6].text == "Node");
        TEST_REQUIRE(tokens[7].text == "_x1");
    }
    // color is not a type of the language, the host can define it: it is a name
    {
        const auto tokens = Lex("color");
        TEST_REQUIRE(tokens[0].kind == Tok::Identifier);
    }
    // a keyword prefix is just an identifier
    {
        const auto tokens = Lex("endless floating vec22 iffy");
        for (size_t i=0; i<4; ++i)
            TEST_REQUIRE(tokens[i].kind == Tok::Identifier);
    }

    // all the type names
    {
        const char* names[] = {"bool", "int", "unsigned", "float", "string", "vec2", "vec3", "vec4",
                               "mat2", "mat3", "mat4"};
        const Type types[]  = {Type::Bool, Type::Int, Type::Unsigned, Type::Float, Type::String, Type::Vec2,
                               Type::Vec3, Type::Vec4, Type::Mat2, Type::Mat3, Type::Mat4};
        for (size_t i=0; i<11; ++i)
        {
            const auto tokens = Lex(names[i]);
            TEST_REQUIRE(tokens[0].kind == Tok::TypeName);
            TEST_REQUIRE(tokens[0].type == types[i]);
        }
    }

    // punctuation
    {
        const auto tokens = Lex("( ) , . : ; = + - * / % == ~= < <= > >=");
        const Tok expected[] = {Tok::LParen, Tok::RParen, Tok::Comma, Tok::Dot, Tok::Colon, Tok::Semicolon,
                                Tok::Assign, Tok::Plus, Tok::Minus, Tok::Star, Tok::Slash, Tok::Percent,
                                Tok::Eq, Tok::Ne, Tok::Lt, Tok::Le, Tok::Gt, Tok::Ge, Tok::Eof};
        TEST_REQUIRE(tokens.size() == sizeof(expected) / sizeof(expected[0]));
        for (size_t i=0; i<tokens.size(); ++i)
            TEST_REQUIRE(tokens[i].kind == expected[i]);
    }
    // the operators without spaces
    {
        const auto tokens = Lex("a<=b~=c==d>=e");
        const Tok expected[] = {Tok::Identifier, Tok::Le, Tok::Identifier, Tok::Ne, Tok::Identifier,
                                Tok::Eq, Tok::Identifier, Tok::Ge, Tok::Identifier, Tok::Eof};
        TEST_REQUIRE(tokens.size() == sizeof(expected) / sizeof(expected[0]));
        for (size_t i=0; i<tokens.size(); ++i)
            TEST_REQUIRE(tokens[i].kind == expected[i]);
    }

    // the compound assignments, with and without spaces. A comment is not a -=
    {
        const auto tokens = Lex("a += b -= c *= d /= e a+=1 a-=1 a*=1 a/=1 a - = 1 a --= 1\n continue");
        const Tok expected[] = {Tok::Identifier, Tok::PlusAssign, Tok::Identifier, Tok::MinusAssign, Tok::Identifier,
                                Tok::StarAssign, Tok::Identifier, Tok::SlashAssign, Tok::Identifier,
                                Tok::Identifier, Tok::PlusAssign, Tok::Int, Tok::Identifier, Tok::MinusAssign, Tok::Int,
                                Tok::Identifier, Tok::StarAssign, Tok::Int, Tok::Identifier, Tok::SlashAssign, Tok::Int,
                                Tok::Identifier, Tok::Minus, Tok::Assign, Tok::Int, Tok::Identifier,
                                Tok::Continue, Tok::Eof};
        TEST_REQUIRE(tokens.size() == sizeof(expected) / sizeof(expected[0]));
        for (size_t i=0; i<tokens.size(); ++i)
            TEST_REQUIRE(tokens[i].kind == expected[i]);
        TEST_REQUIRE(tokens[1].text == "+=");
    }

    // numbers
    {
        const auto tokens = Lex("0 12 0x1F 7u 0xFFu 1.5 .5 2. 1e3 1.5e-3 2E+2 2147483648");
        TEST_REQUIRE(tokens[0].kind == Tok::Int      && tokens[0].int_value == 0);
        TEST_REQUIRE(tokens[1].kind == Tok::Int      && tokens[1].int_value == 12);
        TEST_REQUIRE(tokens[2].kind == Tok::Int      && tokens[2].int_value == 31);
        TEST_REQUIRE(tokens[3].kind == Tok::Unsigned && tokens[3].int_value == 7);
        TEST_REQUIRE(tokens[4].kind == Tok::Unsigned && tokens[4].int_value == 255);
        TEST_REQUIRE(tokens[5].kind == Tok::Float    && tokens[5].float_value == 1.5);
        TEST_REQUIRE(tokens[6].kind == Tok::Float    && tokens[6].float_value == 0.5);
        TEST_REQUIRE(tokens[7].kind == Tok::Float    && tokens[7].float_value == 2.0);
        TEST_REQUIRE(tokens[8].kind == Tok::Float    && tokens[8].float_value == 1000.0);
        TEST_REQUIRE(tokens[9].kind == Tok::Float    && tokens[9].float_value == 0.0015);
        TEST_REQUIRE(tokens[10].kind == Tok::Float   && tokens[10].float_value == 200.0);
        // only valid with a minus in front, the parser/checker decides.
        TEST_REQUIRE(tokens[11].kind == Tok::Int     && tokens[11].int_value == 2147483648ull);
        TEST_REQUIRE(tokens[5].text == "1.5");
    }
    // a member access on a name that ends in a digit is not a number
    {
        const auto tokens = Lex("v2.x");
        TEST_REQUIRE(tokens[0].kind == Tok::Identifier);
        TEST_REQUIRE(tokens[1].kind == Tok::Dot);
        TEST_REQUIRE(tokens[2].kind == Tok::Identifier);
    }

    // strings and escapes
    {
        const auto tokens = Lex("'single' \"double\" 'a\\nb\\t\\\\\\'\\\"' ''");
        TEST_REQUIRE(tokens[0].kind == Tok::String && tokens[0].text == "single");
        TEST_REQUIRE(tokens[1].kind == Tok::String && tokens[1].text == "double");
        TEST_REQUIRE(tokens[2].kind == Tok::String && tokens[2].text == "a\nb\t\\'\"");
        TEST_REQUIRE(tokens[3].kind == Tok::String && tokens[3].text.empty());
    }

    // positions
    {
        const auto tokens = Lex("ab cd\n  ef -- c\n\tgh");
        TEST_REQUIRE(tokens[0].loc.line == 1 && tokens[0].loc.column == 1);
        TEST_REQUIRE(tokens[1].loc.line == 1 && tokens[1].loc.column == 4);
        TEST_REQUIRE(tokens[2].loc.line == 2 && tokens[2].loc.column == 3);
        TEST_REQUIRE(tokens[3].loc.line == 3 && tokens[3].loc.column == 2);
    }

    // errors
    TEST_REQUIRE(LexError("x = 12abc") == "1:5: malformed number");
    TEST_REQUIRE(LexError("x = 0x") == "1:5: malformed hexadecimal number");
    TEST_REQUIRE(LexError("x = 1.5u") == "1:5: malformed number, a floating point number cannot have the unsigned suffix");
    TEST_REQUIRE(LexError("x = 1e") == "1:5: malformed number, the exponent has no digits");
    TEST_REQUIRE(Contains(LexError("x = 4294967296"), "1:5: integer literal is too large"));
    TEST_REQUIRE(Contains(LexError("x = 99999999999999999999"), "1:5: integer literal is too large"));
    TEST_REQUIRE(LexError("x = 4294967296u") == "1:5: unsigned literal is too large");
    TEST_REQUIRE(LexError("x = 4294967295u").empty());
    TEST_REQUIRE(LexError("s = 'abc") == "1:5: unterminated string");
    TEST_REQUIRE(LexError("s = 'abc\ndef'") == "1:5: unterminated string");
    TEST_REQUIRE(LexError("s = 'a\\qb'") == "1:7: unknown escape sequence in string");
    TEST_REQUIRE(LexError("a\n--[[ never closed") == "2:1: unterminated block comment");
    TEST_REQUIRE(LexError("a = b @ c") == "1:7: unexpected character '@'");
    // '~' alone is the xor and the not, '~=' is not equal
    TEST_REQUIRE(LexError("a ~ b").empty());
    TEST_REQUIRE(LexError("a ~= b").empty());
    TEST_REQUIRE(LexError("x = a & b | ~c << 1 >> 2").empty());
    TEST_REQUIRE(LexError("a = \"x\" # y") == "1:9: unexpected character '#'");
}

void unit_test_parse_containers()
{
    TEST_CASE(test::Type::Feature)

    // the types of the containers, in the declarations of the variables, the parameters and the fields
    TEST_REQUIRE(ParseDump("array<float, 4> a\nvector<int> v\ndict<string, int> d") ==
"(module\n"
"  (var array<float, 4> a)\n"
"  (var vector<int> v)\n"
"  (var dict<string, int> d)\n"
")\n");
    TEST_REQUIRE(ParseDump("function f(array<vec2, 3> a, vector<Particle> v) : array<int, 2> end") ==
"(module\n"
"  (function f ((array<vec2, 3> a) (vector<Particle> v)) array<int, 2>\n"
"  )\n"
")\n");
    // the closing >> of two types is the end of both
    TEST_REQUIRE(ParseDump("dict<string, vector<int>> d") == "(module\n  (var dict<string, vector<int>> d)\n)\n");
    TEST_REQUIRE(ParseDump("dict<string, dict<int, vector<float>>> d") ==
                 "(module\n  (var dict<string, dict<int, vector<float>>> d)\n)\n");
    TEST_REQUIRE(ParseDump("vector<vector<int>> v\nint after") == "(module\n  (var vector<vector<int>> v)\n  (var int after)\n)\n");
    TEST_REQUIRE(ParseDump("array<float, 4u> a") == "(module\n  (var array<float, 4> a)\n)\n");
    // a local variable
    TEST_REQUIRE(Body("array<int, 3> a = array<int, 3>{ 1, 2, 3 }\nvector<int> b = {}") ==
"(module\n"
"  (function f () void\n"
"    (var array<int, 3> a (object array<int, 3> (_ (int 1)) (_ (int 2)) (_ (int 3))))\n"
"    (var vector<int> b (object))\n"
"  )\n"
")\n");

    // the index
    const auto expr = [](const std::string& e) { return Body("return " + e); };
    const auto wrap = [](const std::string& e) {
        return "(module\n  (function f () void\n    (return " + e + ")\n  )\n)\n";
    };
    TEST_REQUIRE(expr("a[0]") == wrap("([] a (int 0))"));
    TEST_REQUIRE(expr("a[i + 1]") == wrap("([] a (+ i (int 1)))"));
    TEST_REQUIRE(expr("a[b[2]]") == wrap("([] a ([] b (int 2)))"));
    TEST_REQUIRE(expr("a[i].x") == wrap("(. ([] a i) x)"));
    TEST_REQUIRE(expr("a[i].p.x") == wrap("(. (. ([] a i) p) x)"));
    TEST_REQUIRE(expr("f(1)[2]") == wrap("([] (call f (int 1)) (int 2))"));
    TEST_REQUIRE(expr("a[1] * b[2]") == wrap("(* ([] a (int 1)) ([] b (int 2)))"));
    TEST_REQUIRE(expr("o:Get()[3]") == wrap("([] (mcall o Get) (int 3))"));

    // the values of an array, without names, and with names for the fields of a struct
    TEST_REQUIRE(expr("{ 1, 2.5, x }") == wrap("(object (_ (int 1)) (_ (float 2.5)) (_ x))"));
    TEST_REQUIRE(expr("{ vec2(1.0, 2.0), -3 }") == wrap("(object (_ (call vec2 (float 1) (float 2))) (_ (neg (int 3))))"));
    TEST_REQUIRE(expr("{ { 1, 2 }, { 3, 4 }, }") ==
                 wrap("(object (_ (object (_ (int 1)) (_ (int 2)))) (_ (object (_ (int 3)) (_ (int 4)))))"));
    TEST_REQUIRE(expr("{ a = 1, 2 }") == wrap("(object (a (int 1)) (_ (int 2)))"));
    TEST_REQUIRE(expr("{ a == 1 }") == wrap("(object (_ (== a (int 1))))"));

    // the targets of the assignments
    TEST_REQUIRE(Body("a[i] = 1") == "(module\n  (function f () void\n    (= ([] a i) (int 1))\n  )\n)\n");
    TEST_REQUIRE(Body("a[i].life = 1.0") == "(module\n  (function f () void\n    (= (. ([] a i) life) (float 1))\n  )\n)\n");
    // += on an element: the target is written twice, so the index cannot call anything
    TEST_REQUIRE(Body("a[i + 1] += 2") ==
"(module\n  (function f () void\n    (= ([] a (+ i (int 1))) (+ ([] a (+ i (int 1))) (int 2)))\n  )\n)\n");
    TEST_REQUIRE(Contains(ParseError("function f()\na[g()] += 1\nend"), "must be a variable, a field or an element, it cannot be a call"));

    // the errors
    const auto error = [](const std::string& source) { return ParseError(source); };
    TEST_REQUIRE(Contains(error("array<float> a"), "expected ',' between the type of the elements and their number"));
    TEST_REQUIRE(Contains(error("array<float, x> a"), "expected the number of the elements of the array"));
    TEST_REQUIRE(Contains(error("array float a"), "expected '<' after the name of the container"));
    TEST_REQUIRE(Contains(error("vector<> v"), "expected a type but found '>'"));
    TEST_REQUIRE(Contains(error("dict<string> d"), "expected ',' between the type of the keys and the type of the values"));
    TEST_REQUIRE(Contains(error("array<float, 3 a"), "expected '>' to close the type"));
    TEST_REQUIRE(Contains(error("function f()\nx = array<int, 2>\nend"), "expected '{' with the values after the type"));
    TEST_REQUIRE(Contains(error("function f()\nx = a[1\nend"), "expected ']' to close the index"));
    // the words of the containers are not names
    TEST_REQUIRE(!error("int array").empty());
    TEST_REQUIRE(!error("function vector() end").empty());
    TEST_REQUIRE(!error("function f(int dict) end").empty());
}

void unit_test_parse_dotted_types()
{
    TEST_CASE(test::Type::Feature)

    // the type of a class that has types in it: Entity.Flags
    TEST_REQUIRE(ParseDump("Entity.Flags f\nfunction g(Entity.Flags a, Scene.Kind.Deep b) : Entity.Flags end") ==
"(module\n"
"  (var Entity.Flags f)\n"
"  (function g ((Entity.Flags a) (Scene.Kind.Deep b)) Entity.Flags\n"
"  )\n"
")\n");
    TEST_REQUIRE(Body("Entity.Flags f = Entity.Flags.Visible\nvector<Entity.Flags> v\nx = Entity.Flags.Visible == f") ==
"(module\n"
"  (function f () void\n"
"    (var Entity.Flags f (. (. Entity Flags) Visible))\n"
"    (var vector<Entity.Flags> v)\n"
"    (= x (== (. (. Entity Flags) Visible) f))\n"
"  )\n"
")\n");
    // it is still a declaration or an expression as before
    TEST_REQUIRE(Body("a.b = 1\nx = a.b") == "(module\n  (function f () void\n    (= (. a b) (int 1))\n    (= x (. a b))\n  )\n)\n");
    TEST_REQUIRE(Body("for Entity.Flags k, int v in d do end") ==
"(module\n  (function f () void\n    (for-in Entity.Flags k int v d\n    )\n  )\n)\n");
    TEST_REQUIRE(!ParseError("function f()\nEntity. x\nend").empty());
}

void unit_test_parse_dicts()
{
    TEST_CASE(test::Type::Feature)

    TEST_REQUIRE(ParseDump("dict<int, vector<float>> d") == "(module\n  (var dict<int, vector<float>> d)\n)\n");
    TEST_REQUIRE(ParseDump("dict<unsigned, dict<int, int>> d") == "(module\n  (var dict<unsigned, dict<int, int>> d)\n)\n");
    TEST_REQUIRE(Body("dict<int, float> a = { [1] = 2.0, [x + 1] = 3.0 }") ==
"(module\n"
"  (function f () void\n"
"    (var dict<int, float> a (object ([(int 1)] (float 2)) ([(+ x (int 1))] (float 3))))\n"
"  )\n"
")\n");
    TEST_REQUIRE(Body("x = dict<int, int>{ [3] = 4, }") ==
"(module\n  (function f () void\n    (= x (object dict<int, int> ([(int 3)] (int 4))))\n  )\n)\n");
    // the loop with the key and the value
    TEST_REQUIRE(Body("for int k, float v in a do end") ==
"(module\n  (function f () void\n    (for-in int k float v a\n    )\n  )\n)\n");
    TEST_REQUIRE(Body("for int k in a do end") ==
"(module\n  (function f () void\n    (for-in int k a\n    )\n  )\n)\n");

    const auto error = [](const std::string& source) { return ParseError("function f()\n" + source + "\nend"); };
    TEST_REQUIRE(Contains(error("for int a, int b do end"), "expected 'in' after the two loop variables"));
    TEST_REQUIRE(Contains(error("for int a, in d do end"), "expected a type but found 'in'"));
    TEST_REQUIRE(Contains(error("x = { [1] 2 }"), "expected '=' after the key"));
    TEST_REQUIRE(Contains(error("x = { [1 = 2 }"), "expected ']' to close the key"));
    TEST_REQUIRE(Contains(error("for int a, int b = 1, 2 do end"), "expected 'in' after the two loop variables"));
}

void unit_test_parse_structs()
{
    TEST_CASE(test::Type::Feature)

    // a struct is a list of typed fields, with an optional default
    TEST_REQUIRE(ParseDump("struct P\n    float x\n    vec2 v = vec2(1.0, 2.0)\n    Other o\n    int n = -3\nend") ==
"(module\n"
"  (struct P (float x) (vec2 v (call vec2 (float 1) (float 2))) (Other o) (int n (neg (int 3))))\n"
")\n");
    TEST_REQUIRE(ParseDump("struct Empty end") == "(module\n  (struct Empty)\n)\n");
    // anywhere at the top level, with the functions and the variables
    TEST_REQUIRE(ParseDump("float a\nstruct S bool b end\nfunction f() end") ==
"(module\n"
"  (struct S (bool b))\n"
"  (var float a)\n"
"  (function f () void\n"
"  )\n"
")\n");
    // a new line is not needed, the next field starts with a type
    TEST_REQUIRE(ParseDump("struct S int a = 1 int b = 2 float c end") ==
"(module\n  (struct S (int a (int 1)) (int b (int 2)) (float c))\n)\n");

    TEST_REQUIRE(Contains(ParseError("struct P float x"), "1:17: expected 'end' to close the struct 'P'"));
    TEST_REQUIRE(Contains(ParseError("struct end"), "expected a name (the name of the struct)"));
    TEST_REQUIRE(Contains(ParseError("struct P float end"), "expected a name (the name of the field)"));
    TEST_REQUIRE(Contains(ParseError("struct P x end"), "expected a name (the name of the field)"));
    TEST_REQUIRE(Contains(ParseError("function f() struct P end end"), "structs can only be declared at the top level"));
    TEST_REQUIRE(Contains(ParseError("struct P float x = end"), "expected an expression"));
}

void unit_test_parse_object_literal_errors()
{
    TEST_CASE(test::Type::Feature)

    const auto error = [](const std::string& expression) {
        return ParseError("function f()\nx = " + expression + "\nend");
    };
    TEST_REQUIRE(Contains(error("{ a 1 }"), "expected '}' to close the '{' but found an integer"));
    TEST_REQUIRE(Contains(error("{ a = }"), "expected an expression but found"));
    TEST_REQUIRE(Contains(error("{ a = 1"), "expected '}' to close the '{' but found"));
    TEST_REQUIRE(Contains(error("{ a = 1 b = 2 }"), "expected '}' to close the '{' but found"));
    // (a value that has no name is for the elements of an array, the '=' of a number is a mistake)
    TEST_REQUIRE(Contains(error("{ 1 = 2 }"), "expected '}' to close the '{' but found '='"));
    TEST_REQUIRE(Contains(error("{ , }"), "expected a name in '{ ... }' (the name of a field)"));
    TEST_REQUIRE(Contains(error("{ 'a' = 1 }"), "expected '}' to close the '{' but found '='"));
    TEST_REQUIRE(Contains(error("{ a = 1,, }"), "(the name of a field)"));
    // a brace only follows a name (the type of the object) or starts the object
    TEST_REQUIRE(!error("1 { a = 1 }").empty());
    TEST_REQUIRE(!ParseError("function f()\nx = { a = 1 }\nend").size());
    // the nesting is limited like the parentheses
    std::string deep;
    for (int i=0; i<300; ++i) deep += "{ a = ";
    deep += "1";
    for (int i=0; i<300; ++i) deep += " }";
    TEST_REQUIRE(Contains(error(deep), "nested too deeply"));
}

void unit_test_parse_expressions()
{
    TEST_CASE(test::Type::Feature)

    const auto expr = [](const std::string& e) {
        return Body("return " + e);
    };
    const auto wrap = [](const std::string& e) {
        return "(module\n  (function f () void\n    (return " + e + ")\n  )\n)\n";
    };

    TEST_REQUIRE(expr("1") == wrap("(int 1)"));
    TEST_REQUIRE(expr("7u") == wrap("(uint 7)"));
    TEST_REQUIRE(expr("1.5") == wrap("(float 1.5)"));
    TEST_REQUIRE(expr("true") == wrap("true"));
    TEST_REQUIRE(expr("false") == wrap("false"));
    TEST_REQUIRE(expr("'hi'") == wrap("(string \"hi\")"));
    TEST_REQUIRE(expr("x") == wrap("x"));

    // arithmetic precedence and associativity
    TEST_REQUIRE(expr("a + b * c - d") == wrap("(- (+ a (* b c)) d)"));
    TEST_REQUIRE(expr("a - b - c") == wrap("(- (- a b) c)"));
    TEST_REQUIRE(expr("a / b * c % d") == wrap("(% (* (/ a b) c) d)"));
    TEST_REQUIRE(expr("(a + b) * c") == wrap("(* (+ a b) c)"));
    TEST_REQUIRE(expr("((a))") == wrap("a"));

    // unary operators bind tighter than the binary operators
    TEST_REQUIRE(expr("-x * y") == wrap("(* (neg x) y)"));
    TEST_REQUIRE(expr("- -x") == wrap("(neg (neg x))"));
    TEST_REQUIRE(expr("not a and b") == wrap("(and (not a) b)"));
    TEST_REQUIRE(expr("-a.b") == wrap("(neg (. a b))"));

    // comparison, and, or
    TEST_REQUIRE(expr("a < b + 1") == wrap("(< a (+ b (int 1)))"));
    TEST_REQUIRE(expr("a == b and c ~= d or e >= f") == wrap("(or (and (== a b) (~= c d)) (>= e f))"));
    TEST_REQUIRE(expr("a or b and c") == wrap("(or a (and b c))"));
    TEST_REQUIRE(expr("a <= b") == wrap("(<= a b)"));
    TEST_REQUIRE(expr("a > b") == wrap("(> a b)"));

    // the bitwise operators are in the order of Lua: | ~ & and the shifts. They bind
    // tighter than the comparisons (unlike in C) and looser than the arithmetic.
    TEST_REQUIRE(expr("a | b ~ c & d") == wrap("(| a (~ b (& c d)))"));
    TEST_REQUIRE(expr("a & b << c") == wrap("(& a (<< b c))"));
    TEST_REQUIRE(expr("a << b + c") == wrap("(<< a (+ b c))"));
    TEST_REQUIRE(expr("a + b << c") == wrap("(<< (+ a b) c)"));
    TEST_REQUIRE(expr("a & b == c") == wrap("(== (& a b) c)"));
    TEST_REQUIRE(expr("a < b | c") == wrap("(< a (| b c))"));
    TEST_REQUIRE(expr("a | b | c") == wrap("(| (| a b) c)"));
    TEST_REQUIRE(expr("a >> b >> c") == wrap("(>> (>> a b) c)"));
    TEST_REQUIRE(expr("a & b and c | d") == wrap("(and (& a b) (| c d))"));
    // ~ is the not when it is a prefix and the xor when it is between two operands
    TEST_REQUIRE(expr("~a & b") == wrap("(& (bnot a) b)"));
    TEST_REQUIRE(expr("~ ~a") == wrap("(bnot (bnot a))"));
    TEST_REQUIRE(expr("-~a") == wrap("(neg (bnot a))"));
    TEST_REQUIRE(expr("a ~ ~b") == wrap("(~ a (bnot b))"));
    TEST_REQUIRE(expr("a ~= b") == wrap("(~= a b)"));
    TEST_REQUIRE(expr("a ~ b ~= c") == wrap("(~= (~ a b) c)"));

    // object literals: { name = value, ... } and Type{ name = value, ... }
    TEST_REQUIRE(expr("{ a = 1, b = x }") == wrap("(object (a (int 1)) (b x))"));
    TEST_REQUIRE(expr("EntityArgs{ name = 'x' }") == wrap("(object EntityArgs (name (string \"x\")))"));
    TEST_REQUIRE(expr("{}") == wrap("(object)"));
    TEST_REQUIRE(expr("Args{}") == wrap("(object Args)"));
    TEST_REQUIRE(expr("{ a = 1, }") == wrap("(object (a (int 1)))"));
    TEST_REQUIRE(expr("{\n  a = 1,\n  b = 2,\n}") == wrap("(object (a (int 1)) (b (int 2)))"));
    TEST_REQUIRE(expr("{ a = x + 1 * y }") == wrap("(object (a (+ x (* (int 1) y))))"));
    TEST_REQUIRE(expr("{ p = { x = 1 } }") == wrap("(object (p (object (x (int 1)))))"));
    TEST_REQUIRE(expr("f({ a = 1 }, 2)") == wrap("(call f (object (a (int 1))) (int 2))"));
    TEST_REQUIRE(expr("o:Add(A{ a = 1 })") == wrap("(mcall o Add (object A (a (int 1))))"));
    TEST_REQUIRE(expr("A{ a = 1 }.a") == wrap("(. (object A (a (int 1))) a)"));

    // calls, fields and methods
    TEST_REQUIRE(expr("f()") == wrap("(call f)"));
    TEST_REQUIRE(expr("f(1, x + 2)") == wrap("(call f (int 1) (+ x (int 2)))"));
    TEST_REQUIRE(expr("math.sin(x)") == wrap("(call (. math sin) x)"));
    TEST_REQUIRE(expr("a.b.c") == wrap("(. (. a b) c)"));
    TEST_REQUIRE(expr("node:GetX()") == wrap("(mcall node GetX)"));
    TEST_REQUIRE(expr("node:Set(1, v.x)") == wrap("(mcall node Set (int 1) (. v x))"));
    TEST_REQUIRE(expr("a.b:c(1).d(2)") == wrap("(call (. (mcall (. a b) c (int 1)) d) (int 2))"));
    TEST_REQUIRE(expr("f(1)(2)") == wrap("(call (call f (int 1)) (int 2))"));

    // type names are constructors and conversions in expressions
    TEST_REQUIRE(expr("vec2(1.0, 2.0)") == wrap("(call vec2 (float 1) (float 2))"));
    TEST_REQUIRE(expr("float(i) * 2.0") == wrap("(* (call float i) (float 2))"));
    TEST_REQUIRE(expr("int(x)") == wrap("(call int x)"));
    TEST_REQUIRE(expr("vec3(0, 0, 1).z") == wrap("(. (call vec3 (int 0) (int 0) (int 1)) z)"));

    // the largest negative int
    TEST_REQUIRE(expr("-2147483648") == wrap("(neg (int 2147483648))"));
}

void unit_test_parse_statements()
{
    TEST_CASE(test::Type::Feature)

    const auto wrap = [](const std::string& stmts) {
        return "(module\n  (function f () void\n" + stmts + "  )\n)\n";
    };

    // declarations
    TEST_REQUIRE(Body("float x = 1.0") == wrap("    (var float x (float 1))\n"));
    TEST_REQUIRE(Body("vec2 v = vec2(1.0, 2.0)") == wrap("    (var vec2 v (call vec2 (float 1) (float 2)))\n"));
    TEST_REQUIRE(Body("int n") == wrap("    (var int n)\n"));
    // a class type is an identifier followed by another identifier
    TEST_REQUIRE(Body("Node n = scene:Find('x')") == wrap("    (var Node n (mcall scene Find (string \"x\")))\n"));
    TEST_REQUIRE(Body("Node n") == wrap("    (var Node n)\n"));

    // assignments
    TEST_REQUIRE(Body("x = 1") == wrap("    (= x (int 1))\n"));
    TEST_REQUIRE(Body("a.b.c = x + 1") == wrap("    (= (. (. a b) c) (+ x (int 1)))\n"));
    // a statement that starts with a name followed by a call, a field, a method
    TEST_REQUIRE(Body("f(1)") == wrap("    (expr (call f (int 1)))\n"));
    TEST_REQUIRE(Body("node:SetX(1.0)") == wrap("    (expr (mcall node SetX (float 1)))\n"));
    TEST_REQUIRE(Body("a.b(1)") == wrap("    (expr (call (. a b) (int 1)))\n"));

    // semicolons are optional separators
    TEST_REQUIRE(Body("x = 1; y = 2;;") == wrap("    (= x (int 1))\n    (= y (int 2))\n"));

    // if
    TEST_REQUIRE(Body("if a then x = 1 end") ==
                 wrap("    (if\n      (if a\n        (= x (int 1))\n      )\n    )\n"));
    TEST_REQUIRE(Body("if a then x = 1 else x = 2 end") ==
                 wrap("    (if\n      (if a\n        (= x (int 1))\n      )\n      (else\n        (= x (int 2))\n      )\n    )\n"));
    TEST_REQUIRE(Body("if a then x = 1 elseif b then x = 2 elseif c then x = 3 else x = 4 end") ==
                 wrap("    (if\n"
                      "      (if a\n        (= x (int 1))\n      )\n"
                      "      (elseif b\n        (= x (int 2))\n      )\n"
                      "      (elseif c\n        (= x (int 3))\n      )\n"
                      "      (else\n        (= x (int 4))\n      )\n"
                      "    )\n"));
    // an empty block
    TEST_REQUIRE(Body("if a then end") == wrap("    (if\n      (if a\n      )\n    )\n"));

    // while and break
    TEST_REQUIRE(Body("while x < 10 do x = x + 1 break end") ==
                 wrap("    (while (< x (int 10))\n      (= x (+ x (int 1)))\n      (break)\n    )\n"));

    // continue
    TEST_REQUIRE(Body("while x < 10 do continue end") ==
                 wrap("    (while (< x (int 10))\n      (continue)\n    )\n"));

    // a compound assignment is the assignment of the operation: a += b is a = a + (b)
    TEST_REQUIRE(Body("x += 1") == wrap("    (= x (+ x (int 1)))\n"));
    TEST_REQUIRE(Body("x -= 1") == wrap("    (= x (- x (int 1)))\n"));
    TEST_REQUIRE(Body("x *= 1") == wrap("    (= x (* x (int 1)))\n"));
    TEST_REQUIRE(Body("x /= 1") == wrap("    (= x (/ x (int 1)))\n"));
    TEST_REQUIRE(Body("x *= a + b") == wrap("    (= x (* x (+ a b)))\n"));
    TEST_REQUIRE(Body("v.x += 2") == wrap("    (= (. v x) (+ (. v x) (int 2)))\n"));
    TEST_REQUIRE(Body("e.pos.y -= f(1)") == wrap("    (= (. (. e pos) y) (- (. (. e pos) y) (call f (int 1))))\n"));

    // for, with and without the step
    TEST_REQUIRE(Body("for int i = 0, n - 1 do f(i) end") ==
                 wrap("    (for int i (int 0) (- n (int 1))\n      (expr (call f i))\n    )\n"));
    TEST_REQUIRE(Body("for float t = 0.0, 1.0, 0.25 do end") ==
                 wrap("    (for float t (float 0) (float 1) (float 0.25)\n    )\n"));

    // return
    TEST_REQUIRE(Body("return") == wrap("    (return)\n"));
    TEST_REQUIRE(Body("return;") == wrap("    (return)\n"));
    TEST_REQUIRE(Body("if a then return end return 1") ==
                 wrap("    (if\n      (if a\n        (return)\n      )\n    )\n    (return (int 1))\n"));

    // the top level: includes, variables, functions with parameters and return types
    TEST_REQUIRE(ParseDump("include('common')\nfloat speed = 2.5\nvec2 v\n"
                           "function Add(int a, float b) : float return float(a) + b end\n"
                           "function Update(Node node, float dt) end") ==
                 "(module\n"
                 "  (include \"common\")\n"
                 "  (var float speed (float 2.5))\n"
                 "  (var vec2 v)\n"
                 "  (function Add ((int a) (float b)) float\n"
                 "    (return (+ (call float a) b))\n"
                 "  )\n"
                 "  (function Update ((Node node) (float dt)) void\n"
                 "  )\n"
                 ")\n");
    TEST_REQUIRE(ParseDump("function Get(Node n) : Node return n end") ==
                 "(module\n  (function Get ((Node n)) Node\n    (return n)\n  )\n)\n");
    TEST_REQUIRE(ParseDump("") == "(module\n)\n");
    TEST_REQUIRE(ParseDump("-- nothing here\n;;") == "(module\n)\n");
}

void unit_test_parse_errors()
{
    TEST_CASE(test::Type::Feature)

    // position and message
    ExpectError("function f()\n  x = \nend", "3:1:", "expected an expression but found 'end'");
    ExpectError("function f()\n  if a x = 1 end\nend", "2:8:", "expected 'then' after the condition");
    ExpectError("function f()\n  while a x = 1 end\nend", "2:11:", "expected 'do' after the condition");
    ExpectError("function f()\n  x = 1\n", "3:1:", "expected 'end' to close the function but found end of file");
    ExpectError("function f()\n  if a then\n  x = 1\nend", "4:4:", "expected 'end' to close the function but found end of file");
    ExpectError("function f(", "1:12:", "expected a type but found end of file");
    ExpectError("function f(int)", "1:15:", "expected a name (the name of the parameter)");
    ExpectError("function f(int a,)", "1:18:", "expected a type but found ')'");
    ExpectError("function (int a) end", "1:10:", "expected a name (the name of the function)");
    ExpectError("function f() : end", "1:16:", "expected a type but found 'end'");

    // statements that are not valid
    ExpectError("function f()\n  a + b\nend", "2:3:", "this expression is not a statement");
    ExpectError("function f()\n  f() = 1\nend", "2:3:", "cannot assign to this expression");
    ExpectError("function f()\n  1 = 2\nend", "2:3:", "cannot assign to this expression");
    ExpectError("function f()\n  return 1\n  x = 2\nend", "3:3:", "'return' must be the last statement in a block");
    ExpectError("function f()\n  function g() end\nend", "2:3:", "functions can only be declared at the top level");
    ExpectError("function f()\n  include('x')\nend", "2:3:", "'include' can only be written at the top level");
    ExpectError("function f()\n  float = 1\nend", "2:9:", "expected a name (the name of the variable)");
    ExpectError("function f()\n  float x = \nend", "3:1:", "expected an expression");
    ExpectError("function f()\n  vec2 = vec2(1.0, 1.0)\nend", "2:8:", "expected a name (the name of the variable)");
    ExpectError("function f()\n  vec2\nend", "3:1:", "expected a name");

    // expressions
    ExpectError("function f()\n  x = vec2 + 1\nend", "2:7:", "expected '(' after the type name 'vec2'");
    ExpectError("function f()\n  x = f(1,)\nend", "2:11:", "expected an expression but found ')'");
    ExpectError("function f()\n  x = f(1\nend", "3:1:", "expected ')' to close the argument list");
    ExpectError("function f()\n  x = (1 + 2\nend", "3:1:", "expected ')' to close the parenthesis");
    ExpectError("function f()\n  x = a.\nend", "3:1:", "expected a name after '.'");
    ExpectError("function f()\n  x = a:b\nend", "3:1:", "expected '(' after the method name");
    ExpectError("function f()\n  x = 1 +\nend", "3:1:", "expected an expression");
    ExpectError("function f()\n  x = * 2\nend", "2:7:", "expected an expression but found '*'");

    // loops
    ExpectError("function f()\n  for i = 0, 1 do end\nend", "2:9:", "expected a name");
    ExpectError("function f()\n  for int i = 0 do end\nend", "2:17:", "expected ',' after the start value of the loop");
    ExpectError("function f()\n  for int i, 1 do end\nend", "2:14:", "expected a type but found an integer");

    // the top level
    // a loop over an object
    TEST_REQUIRE(Body("for Foo f in list do g(f) end") ==
                 "(module\n  (function f () void\n    (for-in Foo f list\n      (expr (call g f))\n    )\n  )\n)\n");
    ExpectError("function f() for Foo x in do end end", "1:27:", "expected an expression");
    ExpectError("function f() for Foo x in list end", "1:32:", "expected 'do' after the object that the loop goes through");
    ExpectError("function f() for Foo x list do end end", "1:24:", "expected '=' after the loop variable (or 'in' to go through an object)");
    ExpectError("function f() int in = 1 end", "1:18:", "expected");
    // the keywords for calling the exported functions of other scripts are reserved
    // importing the exported functions of the script of another class
    {
        ast::Module module;
        Error error;
        TEST_REQUIRE(Parse("import('Bar')\nimport('Bullet/Player') as Bullet\nexport function Heal(Entity e, int amount) end\nfunction Local() end", &module, &error));
        TEST_REQUIRE(module.imports.size() == 2);
        TEST_REQUIRE(module.imports[0].module == "Bar" && module.imports[0].alias.empty());
        TEST_REQUIRE(module.imports[1].module == "Bullet/Player" && module.imports[1].alias == "Bullet");
        TEST_REQUIRE(module.functions.size() == 2);
        TEST_REQUIRE(module.functions[0].exported && module.functions[0].name == "Heal");
        TEST_REQUIRE(!module.functions[1].exported);
        const auto dump = Dump(module);
        TEST_REQUIRE(Contains(dump, "(import \"Bar\")"));
        TEST_REQUIRE(Contains(dump, "(import \"Bullet/Player\" Bullet)"));
        TEST_REQUIRE(Contains(dump, "(export-function Heal"));
    }
    ExpectError("import 'Bar'", "1:8:", "expected '(' after 'import'");
    ExpectError("import(Bar)", "1:8:", "expected a string");
    ExpectError("import('Bar'", "1:13:", "expected ')' to close 'import'");
    ExpectError("import('Bar') as", "1:17:", "expected a name");
    ExpectError("import('Bar') as 5", "1:18:", "expected a name");
    ExpectError("export", "1:7:", "expected 'function' after 'export'");
    ExpectError("export int x = 1", "1:8:", "expected 'function' after 'export'");
    ExpectError("function f()\n  import('Bar')\nend", "2:3:", "'import' can only be written at the top level");
    ExpectError("function f()\n  export function g() end\nend", "2:3:", "'export' can only be written in front of a function at the top level");
    ExpectError("function as() end", "1:10:", "expected");
    ExpectError("function import() end", "1:10:", "expected");
    ExpectError("x = 1", "1:1:", "expected a function, a struct, an include('...'), an import('...') or a variable declaration");
    ExpectError("f()", "1:1:", "expected a function, a struct, an include('...'), an import('...') or a variable declaration");
    ExpectError("include 'x'", "1:9:", "expected '(' after 'include'");
    ExpectError("include(foo)", "1:9:", "expected a string");
    ExpectError("include('x'", "1:12:", "expected ')' to close 'include'");
    ExpectError("include()", "1:9:", "expected a string");
    ExpectError("end", "1:1:", "at the top level");

    // lexer errors come through the parser
    ExpectError("function f()\n  x = 12abc\nend", "2:7:", "malformed number");

    TEST_REQUIRE(g_error_mismatches == 0);
}

void unit_test_parse_limits()
{
    TEST_CASE(test::Type::Feature)

    // Pathological input must be rejected with an error. It must not
    // overflow the stack in the parser or in the destructor of the tree.
    const auto rep = [](const std::string& text, size_t count) {
        std::string out;
        out.reserve(text.size() * count);
        for (size_t i=0; i<count; ++i)
            out += text;
        return out;
    };
    const auto fn = [](const std::string& body) {
        return "function f()\n" + body + "\nend";
    };

    // deeply nested parentheses
    TEST_REQUIRE(ParseError(fn("x = " + rep("(", 50) + "1" + rep(")", 50))).empty());
    TEST_REQUIRE(Contains(ParseError(fn("x = " + rep("(", 100) + "1" + rep(")", 100))), "nested too deeply"));
    TEST_REQUIRE(Contains(ParseError(fn("x = " + rep("(", 200000) + "1" + rep(")", 200000))), "nested too deeply"));

    // unary operators
    TEST_REQUIRE(ParseError(fn("x = " + rep("- ", 30) + "1")).empty());
    TEST_REQUIRE(Contains(ParseError(fn("x = " + rep("- ", 100) + "1")), "nested too deeply"));
    TEST_REQUIRE(Contains(ParseError(fn("x = " + rep("not ", 200000) + "1")), "nested too deeply"));

    // nested blocks
    TEST_REQUIRE(ParseError(fn(rep("if a then ", 30) + rep("end ", 30))).empty());
    TEST_REQUIRE(Contains(ParseError(fn(rep("if a then ", 100) + rep("end ", 100))), "nested too deeply"));
    TEST_REQUIRE(Contains(ParseError(fn(rep("while a do ", 100000))), "nested too deeply"));

    // a long chain of operators makes a deep tree even though the parser
    // doesn't recurse for it.
    TEST_REQUIRE(ParseError(fn("x = 1" + rep(" + 1", 400))).empty());
    TEST_REQUIRE(Contains(ParseError(fn("x = 1" + rep(" + 1", 600))), "too long or too complex"));
    TEST_REQUIRE(Contains(ParseError(fn("x = 1" + rep(" + 1", 1000000))), "too long or too complex"));
    TEST_REQUIRE(Contains(ParseError(fn("x = a" + rep(" and a", 600))), "too long or too complex"));
    TEST_REQUIRE(Contains(ParseError(fn("x = a" + rep(".b", 600))), "too long or too complex"));
    TEST_REQUIRE(Contains(ParseError(fn("x = f" + rep("(1)", 600))), "too long or too complex"));
    TEST_REQUIRE(Contains(ParseError(fn("x = a" + rep(":m()", 600))), "too long or too complex"));

    // many statements and many arguments are not a problem, they are flat.
    TEST_REQUIRE(ParseError(fn(rep("x = 1\n", 100000))).empty());
    TEST_REQUIRE(ParseError(fn("f(" + rep("1, ", 100000) + "1)")).empty());
    TEST_REQUIRE(ParseError(rep("float x = 1.0\n", 100000)).empty());
}

void unit_test_parse_strings_and_doubles()
{
    TEST_CASE(test::Type::Feature)

    // the tokens
    TEST_REQUIRE(Contains(LexError("a ... b"), "1:3: unexpected '...'"));
    {
        const auto tokens = Lex("a..b 1..2 double");
        const Tok expected[] = {Tok::Identifier, Tok::Concat, Tok::Identifier, Tok::Int, Tok::Concat, Tok::Int,
                                Tok::TypeName, Tok::Eof};
        TEST_REQUIRE(tokens.size() == sizeof(expected) / sizeof(expected[0]));
        for (size_t i=0; i<tokens.size(); ++i)
            TEST_REQUIRE(tokens[i].kind == expected[i]);
        TEST_REQUIRE(tokens[6].type == Type::Double);
        TEST_REQUIRE(tokens[3].int_value == 1 && tokens[5].int_value == 2);
    }
    // a number that is written has no type until the context wants one. An integer
    // can be an int or an unsigned so it can be as large as the largest unsigned.
    {
        const auto tokens = Lex("2147483648 4294967295 0xFFFFFFFF");
        TEST_REQUIRE(tokens[0].kind == Tok::Int && tokens[0].int_value == 2147483648ull);
        TEST_REQUIRE(tokens[1].kind == Tok::Int && tokens[1].int_value == 4294967295ull);
        TEST_REQUIRE(tokens[2].kind == Tok::Int && tokens[2].int_value == 4294967295ull);
    }
    TEST_REQUIRE(LexError("x = 4294967296") == "1:5: integer literal is too large");
    TEST_REQUIRE(LexError("x = 0x100000000") == "1:5: integer literal is too large");

    const auto expr = [](const std::string& e) { return Body("return " + e); };
    const auto wrap = [](const std::string& e) {
        return "(module\n  (function f () void\n    (return " + e + ")\n  )\n)\n";
    };

    // the concatenation is right associative, it binds looser than + and - and
    // tighter than the comparisons
    TEST_REQUIRE(expr("a .. b") == wrap("(.. a b)"));
    TEST_REQUIRE(expr("a .. b .. c") == wrap("(.. a (.. b c))"));
    TEST_REQUIRE(expr("a .. b .. c .. d") == wrap("(.. a (.. b (.. c d)))"));
    TEST_REQUIRE(expr("a + b .. c + d") == wrap("(.. (+ a b) (+ c d))"));
    TEST_REQUIRE(expr("a .. b * c") == wrap("(.. a (* b c))"));
    TEST_REQUIRE(expr("a .. b == c .. d") == wrap("(== (.. a b) (.. c d))"));
    TEST_REQUIRE(expr("a .. b and c .. d") == wrap("(and (.. a b) (.. c d))"));
    TEST_REQUIRE(expr("-a .. b") == wrap("(.. (neg a) b)"));
    TEST_REQUIRE(expr("(a .. b) .. c") == wrap("(.. (.. a b) c)"));
    TEST_REQUIRE(expr("'a' .. f(x) .. g:h()") == wrap("(.. (string \"a\") (.. (call f x) (mcall g h)))"));
    TEST_REQUIRE(expr("1..2") == wrap("(.. (int 1) (int 2))"));
    TEST_REQUIRE(expr("s:len()") == wrap("(mcall s len)"));
    TEST_REQUIRE(expr("'abc':len()") == wrap("(mcall (string \"abc\") len)"));
    TEST_REQUIRE(expr("tostring(5) .. 'x'") == wrap("(.. (call tostring (int 5)) (string \"x\"))"));

    TEST_REQUIRE(Body("double d = 1.5") == "(module\n  (function f () void\n    (var double d (float 1.5))\n  )\n)\n");
    TEST_REQUIRE(Body("string s = 'x' .. 'y'") ==
                 "(module\n  (function f () void\n    (var string s (.. (string \"x\") (string \"y\")))\n  )\n)\n");

    // a long chain doesn't need a deep recursion, but is limited like the other expressions.
    {
        std::string chain = "x = 'a'";
        for (int i=0; i<400; ++i)
            chain += " .. 'a'";
        TEST_REQUIRE(ParseError("function f()\n" + chain + "\nend").empty());
        for (int i=0; i<200000; ++i)
            chain += " .. 'a'";
        TEST_REQUIRE(Contains(ParseError("function f()\n" + chain + "\nend"), "too long or too complex"));
    }

    ExpectError("function f()\n  x = a ..\nend", "3:1:", "expected an expression but found 'end'");
    ExpectError("function f()\n  x = .. a\nend", "2:7:", "expected an expression but found '..'");
    TEST_REQUIRE(g_error_mismatches == 0);
}

void unit_test_parse_examples()
{
    TEST_CASE(test::Type::Feature)

#if defined(DETONATOR_UNIT_TEST_WASM_BUILD)
    // the example scripts and the user guide are files of the source tree, which
    // the browser does not have.
    return;
#endif

    // the example scripts document the syntax, they must always parse.
    const char* files[] = {"basics.c4", "common.c4", "entity_update.c4", "vehicle.c4"};
    for (const auto* name : files)
    {
        const std::string path = std::string(SCRIPT_EXAMPLES_DIR) + "/" + name;
        std::ifstream in(path);
        if (!in)
            std::fprintf(stderr, "cannot open %s\n", path.c_str());
        TEST_REQUIRE(in.good());
        std::stringstream buffer;
        buffer << in.rdbuf();

        ast::Module module;
        Error error;
        if (!Parse(buffer.str(), &module, &error))
            std::fprintf(stderr, "%s:%s\n", name, error.Format().c_str());
        TEST_REQUIRE(Parse(buffer.str(), &module, &error));
    }

    // spot check the contents of one.
    {
        std::ifstream in(std::string(SCRIPT_EXAMPLES_DIR) + "/basics.c4");
        std::stringstream buffer;
        buffer << in.rdbuf();
        ast::Module module;
        Error error;
        TEST_REQUIRE(Parse(buffer.str(), &module, &error));
        TEST_REQUIRE(module.includes.size() == 1);
        TEST_REQUIRE(module.includes[0].path == "common");
        TEST_REQUIRE(module.variables.size() == 5);
        TEST_REQUIRE(module.variables[3]->name == "enabled");
        TEST_REQUIRE(module.variables[4]->name == "axis");
        TEST_REQUIRE(module.functions.size() == 7);
        TEST_REQUIRE(module.functions[0].name == "Fib");
        TEST_REQUIRE(module.functions[0].params.size() == 1);
        TEST_REQUIRE(module.functions[0].ret.builtin && module.functions[0].ret.type == Type::Int);
        TEST_REQUIRE(module.functions[6].name == "Nothing");
        TEST_REQUIRE(module.functions[6].ret.IsVoid());
    }
    {
        std::ifstream in(std::string(SCRIPT_EXAMPLES_DIR) + "/vehicle.c4");
        std::stringstream buffer;
        buffer << in.rdbuf();
        ast::Module module;
        Error error;
        TEST_REQUIRE(Parse(buffer.str(), &module, &error));
        const auto& update = module.functions.back();
        TEST_REQUIRE(update.name == "Update");
        TEST_REQUIRE(update.params.size() == 3);
        TEST_REQUIRE(!update.params[0].type.builtin);
        TEST_REQUIRE(update.params[0].type.name == "EntityRef");
        TEST_REQUIRE(update.params[1].type.type == Type::Double);
    }
}

EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_lexer();
    unit_test_parse_expressions();
    unit_test_parse_object_literal_errors();
    unit_test_parse_structs();
    unit_test_parse_containers();
    unit_test_parse_dicts();
    unit_test_parse_dotted_types();
    unit_test_parse_statements();
    unit_test_parse_errors();
    unit_test_parse_limits();
    unit_test_parse_strings_and_doubles();
    unit_test_parse_examples();
    return 0;
}
) // TEST_MAIN
