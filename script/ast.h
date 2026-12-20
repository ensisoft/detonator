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
#include <memory>
#include <string>
#include <vector>

#include "script/lexer.h"
#include "script/value.h"

// The syntax tree that the parser produces. It is only the structure of the
// program, nothing has been resolved yet: names, types and calls are checked
// later by the type checker.
namespace script::ast
{
    enum class Container {
        None,
        // array<Element, Count>
        Array,
        // vector<Element>
        Vector,
        // dict<Key, Element>
        Dict
    };

    // A type as written in the source, for example 'vec2' or 'Node'.
    struct TypeSpec {
        SourceLoc loc;
        // True for the built-in types. Otherwise the type is a class
        // provided by the host and is identified by its name.
        bool builtin = true;
        // The type when builtin. Void means that no type was written,
        // for example in a function without a return type.
        Type type = Type::Void;
        // The class name when not builtin.
        std::string name;
        // A container, and then the type is not builtin and the name is that of the container.
        Container container = Container::None;
        // The type of the elements, or of the values of a dictionary.
        std::shared_ptr<TypeSpec> element;
        // The type of the keys of a dictionary.
        std::shared_ptr<TypeSpec> key;
        // The number of the elements of an array.
        uint64_t count = 0;

        bool IsVoid() const
        { return builtin && type == Type::Void; }
    };

    enum class ExprKind {
        // A literal. int_value, float_value, bool_value or text for strings.
        Int, Unsigned, Float, Bool, String,
        // The nil object, the value of an object reference that has no object.
        Nil,
        // A name. text is the name.
        Name,
        // operands[0].text
        Field,
        // operands[0](operands[1], ...)
        Call,
        // operands[0]:text(operands[1], ...)
        MethodCall,
        // operands[0][operands[1]]
        Index,
        // unary_op operands[0]
        Unary,
        // operands[0] binary_op operands[1]
        Binary,
        // operands[0] as text: the reference as a reference to the class that has the name text
        Cast,
        // { name = value, ... } or Type{ name = value, ... }: makes an object of a class of
        // the host and sets the fields. text is the name of the type, empty when the
        // type is the one that the context needs. operands are FieldInit.
        Object,
        // name = value in an Object. text is the name, operands[0] the value. Not an
        // expression of its own.
        FieldInit
    };

    enum class UnaryOp {
        Negate,
        Not,
        // ~x on an int or an unsigned
        BitNot
    };

    enum class BinaryOp {
        Add, Sub, Mul, Div, Mod,
        // string .. string
        Concat,
        Eq, Ne, Lt, Le, Gt, Ge,
        And, Or,
        // int and unsigned: & | ~ (xor). unsigned only: << >>
        BitAnd, BitOr, BitXor, Shl, Shr
    };

    struct Expr {
        ExprKind kind = ExprKind::Int;
        SourceLoc loc;
        uint64_t int_value   = 0;
        double   float_value = 0.0;
        bool     bool_value  = false;
        std::string text;
        // For an Object whose type is a container: the type, written before the brace.
        std::shared_ptr<TypeSpec> type_spec;
        UnaryOp  unary_op  = UnaryOp::Negate;
        BinaryOp binary_op = BinaryOp::Add;
        std::vector<std::unique_ptr<Expr>> operands;
        // The depth of the tree below and including this node. The parser
        // limits it so that the passes that recurse over the tree
        // (and the destructor) cannot overflow the stack.
        uint32_t depth = 1;
    };
    using ExprPtr = std::unique_ptr<Expr>;

    // The limits that the parser enforces on the input.
    // The deepest expression tree, e.g. the number of terms in a long sum.
    constexpr uint32_t kMaxExpressionDepth = 500;
    // How deep parentheses, unary operators and blocks can be nested.
    constexpr uint32_t kMaxNesting = 64;

    enum class StmtKind {
        // type name [= value]
        VarDecl,
        // target = value
        Assign,
        // value (a call)
        Expression,
        // if conditions[0] then blocks[0] elseif conditions[1] then blocks[1] ...
        // [else blocks[conditions.size()]]
        If,
        // while conditions[0] do blocks[0] end
        While,
        // for type name = value, limit [, step] do blocks[0] end
        For,
        // for type name in value do blocks[0] end. The loop goes through the
        // elements of an object that has Count() and Get(index).
        ForIn,
        // type name, type name, _ = value: the call of a native that gives several values (a std::tuple), each one
        // goes to a new variable. The items are in the order of the values, "_" skips a value.
        MultiDecl,
        // return [value]
        Return,
        Break,
        Continue
    };

    struct Stmt;
    using StmtPtr = std::unique_ptr<Stmt>;

    struct Block {
        std::vector<StmtPtr> statements;
    };

    // A variable of a declaration that takes apart the values of a call, or a value that is skipped.
    struct MultiItem {
        SourceLoc loc;
        TypeSpec type;
        std::string name;
        bool skipped = false;
    };

    struct Stmt {
        StmtKind kind = StmtKind::Break;
        SourceLoc loc;
        TypeSpec type;
        std::string name;
        // The second loop variable of a loop that goes through a dict: for K key, V value in dict
        bool has_second = false;
        TypeSpec type2;
        std::string name2;
        ExprPtr target;
        ExprPtr value;
        ExprPtr limit;
        ExprPtr step;
        std::vector<ExprPtr> conditions;
        std::vector<Block> blocks;
        bool has_else = false;
        // StmtKind::MultiDecl
        std::vector<MultiItem> items;
    };

    struct Param {
        SourceLoc loc;
        TypeSpec type;
        std::string name;
    };

    struct Function {
        SourceLoc loc;
        // The script that the function comes from if it was included by
        // the main script, otherwise empty. (Set when the scripts are
        // combined, used for error messages.)
        std::string file;
        std::string name;
        std::vector<Param> params;
        // Void when the function returns nothing.
        TypeSpec ret;
        Block body;
        // `export function`: the other scripts can call it.
        bool exported = false;
    };

    // A field of a struct: type name [= default]
    struct StructField {
        SourceLoc loc;
        TypeSpec type;
        std::string name;
        // the default value, a constant expression, or null
        ExprPtr default_value;
    };

    // struct Name fields end: a type of the script, a number of values that go together.
    struct StructDecl {
        SourceLoc loc;
        // The script that the struct comes from if it was included by the main script,
        // otherwise empty.
        std::string file;
        std::string name;
        std::vector<StructField> fields;
    };

    // import('Class') as Alias: this script calls the exported functions of the
    // script of the class, like Alias.Function(...).
    struct Import {
        SourceLoc loc;
        // What the host knows the script by (an entity class name).
        std::string module;
        // The name that the functions are called through. Empty when it was
        // not written, the module name is the name then.
        std::string alias;
        SourceLoc alias_loc;
    };

    // include('path')
    struct Include {
        SourceLoc loc;
        std::string path;
    };

    // A script. The top level contains includes, functions and variable
    // declarations. The variables are the script's shared state.
    struct Module {
        std::vector<Include> includes;
        std::vector<Import> imports;
        // StmtKind::VarDecl
        std::vector<StmtPtr> variables;
        std::vector<Function> functions;
        std::vector<StructDecl> structs;
    };

    // The operator spelling for error messages and dumps.
    const char* BinaryOpName(BinaryOp op);
    const char* UnaryOpName(UnaryOp op);

    // Write the tree as text. The format is an S-expression, it's meant for
    // tests and debugging.
    std::string Dump(const Module& module);

} // namespace
