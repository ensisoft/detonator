// Copyright (C) 2020-2023 Sami Väisänen
// Copyright (C) 2020-2023 Ensisoft http://www.ensisoft.com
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

#include "warnpush.h"
#  include <QTextDocument>
#include "warnpop.h"

#include "base/test_minimal.h"
#include "editor/app/lua-tools.h"
#include "editor/app/c4-tools.h"
#include "editor/app/code-theme.h"

const char* Str(app::CodeColorTheme::Key key) {
    using K = app::CodeColorTheme::Key;
    if (key == K::MethodCall)
        return "MethodCall";
    else if (key == K::FunctionCall)
        return "FunctionCall";
    else if (key == K::BuiltIn)
        return "BuiltIn";
    else if (key == K::Keyword)
        return "Keyword";
    else if (key == K::Comment)
        return "Comment";
    else if (key == K::Literal)
        return "Literal";
    else if (key == K::Bracket)
        return "Bracket";
    else if (key == K::Operator)
        return "Operator";
    else if (key == K::Punctuation)
        return "Punctuation";
    else if (key == K::FunctionBody)
        return "FuncBody";
    else if (key == K::Property)
        return "Property";
    return "???";
}

const app::CodeParser::SyntaxBlock* FindBlock(const app::CodeParser& p, const QString& code, const QString& key)
{
    for (size_t i=0; i<p.GetNumBlocks(); ++i)
    {
        const auto& block = p.GetBlock(i);
        const auto& tmp = code.mid(block.start, block.length);
        if (tmp == key)
            return &block;
    }
    static app::CodeParser::SyntaxBlock fallback;
    fallback.type = app::CodeKeyword::Other;
    return &fallback;
}

void unit_test_syntax_lua()
{
    TEST_CASE(test::Type::Other)

    app::LuaParser p;

    const QString code = R"(
require('kek')

-- comment line

--[[ a comment ]]

local meh = 123

function SomeFunction()
   local heh = 123
   local str = 'jeesus ajaa mopolla'
   local foo = 1.0
   local bar = true
   local kek = nil

   local meh = foo.property
   local huh = foo.other.property

   foo.property = 45
   foo.other_prop.property2 = 333

   if a and b then
      print('a+b')
   elseif a then
       print('a')
   else
      print('else')
   end

   while true do
      print('loop')
      break
   end

   for i=1, 10 do

   end

   assert()

   MyFunction1()
   MyFunction2(123)

   glm.MyTableMethod3()
   glm.MyTableMethod4(333)

   glm.foo.Method5_1()
   glm.foo.Method5_2(123)

   glm.foo:Method6_1()
   glm.foo:Method6_2(123)

   object:MyObjectMethod7()
   object:MyObjectMethod8(123)

   return 1234
end
    )";
    p.ParseSource(code);

    // debug
    /*
    {
        const auto& str = code.toStdString();
        const auto* ptr = str.c_str();

        for (unsigned i = 0; i < p.GetNumBlocks(); ++i)
        {
            const auto& hilight = p.GetBlock(i);
            const char* beg = ptr + hilight.start;
            const char* end = ptr + hilight.start + hilight.length;
            const std::string str(beg, end);
            printf("%-20s %-20s start=%d\tlen=%d\n", Str(hilight.type), str.c_str(), hilight.start, hilight.length);
        }
    }
     */

    TEST_CHECK(FindBlock(p, code, "require")->type == app::CodeKeyword::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "'kek'")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "-- comment line")->type == app::CodeKeyword::Comment);
    TEST_CHECK(FindBlock(p, code, "--[[ a comment ]]")->type == app::CodeKeyword::Comment);
    TEST_CHECK(FindBlock(p, code, "SomeFunction")->type == app::CodeKeyword::FunctionBody);
    TEST_CHECK(FindBlock(p, code, "local")->type == app::CodeKeyword::Keyword); // multiple
    TEST_CHECK(FindBlock(p, code, "123")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "'jeesus ajaa mopolla'")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "1.0")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "true")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "nil")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "property")->type == app::CodeKeyword::Property);
    TEST_CHECK(FindBlock(p, code, "45")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "other_prop")->type == app::CodeKeyword::Property);
    // todo fix this
    //TEST_REQUIRE(FindBlock(p, code, "property2")->type == app::LuaSyntax::Property);
    TEST_CHECK(FindBlock(p, code, "if")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "and")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "then")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "print")->type == app::CodeKeyword::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "'a+b'")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "elseif")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "else")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "end")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "while")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "do")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "break")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "for")->type == app::CodeKeyword::Keyword);
    TEST_CHECK(FindBlock(p, code, "assert")->type == app::CodeKeyword::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "MyFunction1")->type == app::CodeKeyword::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "MyFunction2")->type == app::CodeKeyword::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "MyTableMethod3")->type == app::CodeKeyword::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "MyTableMethod4")->type == app::CodeKeyword::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "333")->type == app::CodeKeyword::Literal);
    TEST_CHECK(FindBlock(p, code, "Method5_1")->type == app::CodeKeyword::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "Method5_2")->type == app::CodeKeyword::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "Method6_1")->type == app::CodeKeyword::MethodCall);
    TEST_CHECK(FindBlock(p, code, "Method6_2")->type == app::CodeKeyword::MethodCall);
    TEST_CHECK(FindBlock(p, code, "MyObjectMethod7")->type == app::CodeKeyword::MethodCall);
    TEST_CHECK(FindBlock(p, code, "MyObjectMethod8")->type == app::CodeKeyword::MethodCall);
    TEST_CHECK(FindBlock(p, code, "return")->type == app::CodeKeyword::Keyword);
}

void unit_test_symbols_lua()
{
    TEST_CASE(test::Type::Other)

const QString code = R"(
local bleh = true

function SomeFunction()
   local something = true
   local foo = 'balla'
end
    )";

    app::LuaParser p;
    p.ParseSource(code);

    TEST_CHECK(p.FindSymbol("bleh"));
    TEST_CHECK(p.FindSymbol("something"));
    TEST_CHECK(p.FindSymbol("foo"));

    if (const auto* s = p.FindSymbol("bleh"))
        TEST_REQUIRE(s->type == app::CodeSymbol::LocalVariable);
    if (const auto* s = p.FindSymbol("something"))
        TEST_REQUIRE(s->type == app::CodeSymbol::LocalVariable);
    if (const auto* s = p.FindSymbol("foo"))
        TEST_REQUIRE(s->type == app::CodeSymbol::LocalVariable);
}

void unit_test_syntax_c4()
{
    TEST_CASE(test::Type::Other)

    app::C4Parser p;

    const QString code = R"(
include('common')
import('Counter') as Counter

-- comment line

--[[ a comment ]]

int total = 123
vec2 gravity = vec2(0.0, -9.81)
EntityRef target = nil

export function SomeFunction(Entity e, float dt) : float
   float flt = 1.5
   string str = 'jeesus ajaa mopolla'
   bool flag = true
   float other = -flt * 2.0 + dt

   e.velocity = vec2(1.0, 2.0)
   e.velocity.x += 45.0
   float prop = e.velocity.y

   if flag and not flag then
      Foo1()
   elseif flag or flag then
      Foo2()
   else
      Foo3()
   end

   while true do
      if flt > 1.0 then break end
      if flt >= 0.0 then continue end
   end

   for int i = 0, 10, 2 do
   end

   for Entity b in Scene:ListEntitiesByClassName('Bullet') do
   end

   MyFunction1()
   MyFunction2(123)

   math.MyTableMethod3()
   math.MyTableMethod4(333)

   object:MyObjectMethod5()
   object:MyObjectMethod6(123)

   string text = tostring(total) .. 'abc'
   float conv = float(total)

   return 1.0
end
    )";
    TEST_REQUIRE(p.ParseSource(code));
    TEST_REQUIRE(p.HasParseState());

    using K = app::CodeKeyword;
    TEST_CHECK(FindBlock(p, code, "include")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "'common'")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "import")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "as")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "-- comment line")->type == K::Comment);
    TEST_CHECK(FindBlock(p, code, "--[[ a comment ]]")->type == K::Comment);
    TEST_CHECK(FindBlock(p, code, "int")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "float")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "vec2")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "bool")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "string")->type == K::BuiltIn);
    // the types of the host are not known to the grammar but they are in a type position
    TEST_CHECK(FindBlock(p, code, "EntityRef")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "Entity")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "123")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "-9.81")->type == K::Other); // the minus and the number are separate
    TEST_CHECK(FindBlock(p, code, "9.81")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "nil")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "export")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "function")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "SomeFunction")->type == K::FunctionBody);
    TEST_CHECK(FindBlock(p, code, "1.5")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "'jeesus ajaa mopolla'")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "true")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "and")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "not")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "or")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "+=")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, "*")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, "..")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, ">=")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, "velocity")->type == K::Property);
    TEST_CHECK(FindBlock(p, code, "x")->type == K::Property);
    TEST_CHECK(FindBlock(p, code, "y")->type == K::Property);
    TEST_CHECK(FindBlock(p, code, "45.0")->type == K::Literal);
    TEST_CHECK(FindBlock(p, code, "if")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "then")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "elseif")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "else")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "end")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "while")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "do")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "break")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "continue")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "for")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "in")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "Foo1")->type == K::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "Foo3")->type == K::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "MyFunction1")->type == K::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "MyFunction2")->type == K::FunctionCall);
    // math.Foo() is a function call, not a property
    TEST_CHECK(FindBlock(p, code, "MyTableMethod3")->type == K::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "MyTableMethod4")->type == K::FunctionCall);
    TEST_CHECK(FindBlock(p, code, "ListEntitiesByClassName")->type == K::MethodCall);
    TEST_CHECK(FindBlock(p, code, "MyObjectMethod5")->type == K::MethodCall);
    TEST_CHECK(FindBlock(p, code, "MyObjectMethod6")->type == K::MethodCall);
    TEST_CHECK(FindBlock(p, code, "tostring")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "return")->type == K::Keyword);

    // every function call name is one block: no property block at the same place
    {
        const auto pos = (uint32_t)code.indexOf("MyTableMethod3");
        TEST_REQUIRE(p.FindBlocks(pos, 14).size() == 1);
    }
    // the conversion float(total) is the type, once.
    {
        const auto pos = (uint32_t)code.indexOf("float(total)");
        TEST_REQUIRE(p.FindBlocks(pos, 5).size() == 1);
        TEST_CHECK(p.FindBlock(pos)->type == K::BuiltIn);
    }
    // the blocks are ordered by their position and don't overlap
    for (size_t i=1; i<p.GetNumBlocks(); ++i)
    {
        const auto& prev = p.GetBlock(i-1);
        const auto& next = p.GetBlock(i);
        TEST_REQUIRE(prev.start + prev.length <= next.start);
    }
}

void unit_test_syntax_c4_new_syntax()
{
    TEST_CASE(test::Type::Other)

    app::C4Parser p;

    // the structs, the containers, the types of a class, the literals and the bitwise operators
    const QString code = R"(
struct Particle
   float lifetime = 2.0
   Entity.Flags flags
end

dict<string, vector<int>> table
array<int, 4> scores = array<int, 4>{ 10, 20 }

function Update(Particle p) : unsigned
   Particle q = { speed = 1.0 }
   unsigned bits = ~p.count & 0xFFu << 2 | 1u
   for string key, vector<int> values in table do
   end
   scores[1] += 3
   return bits
end
    )";
    TEST_REQUIRE(p.ParseSource(code));
    TEST_REQUIRE(p.HasParseState());

    using K = app::CodeKeyword;
    TEST_CHECK(FindBlock(p, code, "struct")->type == K::Keyword);
    TEST_CHECK(FindBlock(p, code, "dict")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "vector")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "array")->type == K::BuiltIn);
    // a type that is in a class is one block
    TEST_CHECK(FindBlock(p, code, "Entity.Flags")->type == K::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "lifetime")->type == K::Property);
    TEST_CHECK(FindBlock(p, code, "speed")->type == K::Property);
    TEST_CHECK(FindBlock(p, code, "&")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, "|")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, "~")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, "<<")->type == K::Operator);
    TEST_CHECK(FindBlock(p, code, "[")->type == K::Bracket);
    TEST_CHECK(FindBlock(p, code, "{")->type == K::Bracket);
    TEST_CHECK(FindBlock(p, code, "0xFFu")->type == K::Literal);

    // the symbols: the variables of the loop, both of them
    TEST_CHECK(p.FindSymbol("key"));
    TEST_CHECK(p.FindSymbol("values"));
    TEST_CHECK(p.FindSymbol("bits"));

    // the blocks are ordered by their position and don't overlap
    for (size_t i=1; i<p.GetNumBlocks(); ++i)
    {
        const auto& prev = p.GetBlock(i-1);
        const auto& next = p.GetBlock(i);
        TEST_REQUIRE(prev.start + prev.length <= next.start);
    }
}

void unit_test_symbols_c4()
{
    TEST_CASE(test::Type::Other)

    const QString code = R"(
bool bleh = true
Entity uninitialized

function SomeFunction(Entity e, float dt) : float
   float something = 1.0
   string foo = 'balla'
   for int i = 0, 10 do
   end
   for Entity enemy in Scene:ListEntitiesByClassName('Enemy') do
   end
   return something
end
    )";

    app::C4Parser p;
    TEST_REQUIRE(p.ParseSource(code));

    TEST_REQUIRE(p.FindSymbol("bleh"));
    TEST_REQUIRE(p.FindSymbol("uninitialized"));
    TEST_REQUIRE(p.FindSymbol("something"));
    TEST_REQUIRE(p.FindSymbol("foo"));
    TEST_REQUIRE(p.FindSymbol("e"));
    TEST_REQUIRE(p.FindSymbol("dt"));
    TEST_REQUIRE(p.FindSymbol("i"));
    TEST_REQUIRE(p.FindSymbol("enemy"));
    TEST_REQUIRE(p.FindSymbol("SomeFunction"));
    TEST_CHECK(p.FindSymbol("nothing") == nullptr);
    // the types are not symbols
    TEST_CHECK(p.FindSymbol("float") == nullptr);
    TEST_CHECK(p.FindSymbol("Entity") == nullptr);

    TEST_CHECK(p.FindSymbol("bleh")->type == app::CodeSymbol::LocalVariable);
    TEST_CHECK(p.FindSymbol("something")->type == app::CodeSymbol::LocalVariable);
    TEST_CHECK(p.FindSymbol("dt")->type == app::CodeSymbol::LocalVariable);
    TEST_CHECK(p.FindSymbol("SomeFunction")->type == app::CodeSymbol::Function);

    const auto* s = p.FindSymbol("foo");
    TEST_CHECK(code.mid(s->start, s->length) == "foo");
}

void unit_test_unknown_type_c4()
{
    TEST_CASE(test::Type::Other)

    // The grammar doesn't know the host's types: a name in a type position is the same
    // to the parser if the type exists or not. The check against the registry is up to the client.
    app::C4Parser p;
    const QString code = "function Foo()\n    Foobar f = Make()\n    Entity e = nil\nend\n";
    TEST_REQUIRE(p.ParseSource(code));
    TEST_CHECK(FindBlock(p, code, "Foobar")->type == app::CodeKeyword::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "Entity")->type == app::CodeKeyword::BuiltIn);
    TEST_CHECK(FindBlock(p, code, "Make")->type == app::CodeKeyword::FunctionCall);
}

void unit_test_short_source_c4()
{
    TEST_CASE(test::Type::Other)

    app::C4Parser p;
    TEST_CHECK(p.ParseSource("") == false);
    TEST_CHECK(p.HasParseState() == false);

    // a short script, and a script that is not valid are parsed and highlighted as far as they go.
    TEST_REQUIRE(p.ParseSource("int a"));
    TEST_CHECK(p.GetNumBlocks() == 1);
    TEST_CHECK(p.GetBlock(0).type == app::CodeKeyword::BuiltIn);

    // the old tree is reused unless the state is cleared or the change is given with EditSource
    p.ClearParseState();
    const QString broken = "function Foo(\n  float x = = \nend\nint count = 1\n";
    TEST_REQUIRE(p.ParseSource(broken));
    // what the parser recovers from the error is highlighted too
    TEST_CHECK(FindBlock(p, broken, "float")->type == app::CodeKeyword::BuiltIn);
    TEST_CHECK(p.HasParseState());

    p.ClearParseState();
    TEST_CHECK(p.HasParseState() == false);
    TEST_CHECK(p.GetNumBlocks() == 0);
    TEST_CHECK(p.FindSymbol("count") == nullptr);
}

void unit_test_edit_c4()
{
    TEST_CASE(test::Type::Other)

    app::C4Parser p;

    QString old_code = "function Foo()\n    float a = 1.0\nend\n";
    TEST_REQUIRE(p.ParseSource(old_code));
    TEST_CHECK(FindBlock(p, old_code, "Foo")->type == app::CodeKeyword::FunctionBody);

    // insert a line and parse the source incrementally
    {
        QString new_code = old_code;
        const auto position = (uint32_t)old_code.indexOf("end");
        const QString line  = "    Bar(a)\n";
        new_code.insert(position, line);

        app::C4Parser::Edit edit;
        edit.old_source = &old_code;
        edit.new_source = &new_code;
        edit.position   = position;
        edit.characters_added = line.size();
        p.EditSource(edit);
        TEST_REQUIRE(p.ParseSource(new_code));
        TEST_CHECK(FindBlock(p, new_code, "Bar")->type == app::CodeKeyword::FunctionCall);
        TEST_CHECK(FindBlock(p, new_code, "Foo")->type == app::CodeKeyword::FunctionBody);
        old_code = new_code;
    }
    // remove the line
    {
        QString new_code = old_code;
        const auto position = (uint32_t)old_code.indexOf("    Bar(a)\n");
        const auto length   = QString("    Bar(a)\n").size();
        new_code.remove(position, length);

        app::C4Parser::Edit edit;
        edit.old_source = &old_code;
        edit.new_source = &new_code;
        edit.position   = position;
        edit.characters_removed = length;
        p.EditSource(edit);
        TEST_REQUIRE(p.ParseSource(new_code));
        TEST_CHECK(FindBlock(p, new_code, "Bar")->type == app::CodeKeyword::Other);
        TEST_CHECK(FindBlock(p, new_code, "Foo")->type == app::CodeKeyword::FunctionBody);
    }
}

EXPORT_TEST_MAIN(
int test_main(int argc, char* argv[])
{
    unit_test_syntax_lua();
    unit_test_symbols_lua();
    unit_test_syntax_c4();
    unit_test_syntax_c4_new_syntax();
    unit_test_symbols_c4();
    unit_test_unknown_type_c4();
    unit_test_short_source_c4();
    unit_test_edit_c4();
    return 0;
}
) // TEST_MAIN