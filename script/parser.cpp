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
#include <utility>

#include "script/parser.h"

namespace script
{
namespace {

using namespace ast;

// Thrown by the parser on the first syntax error. It never leaves this file,
// Parse() turns it into the error result.
struct SyntaxError {
    Error error;
};

class Parser
{
public:
    explicit Parser(std::vector<Token> tokens)
      : mTokens(std::move(tokens))
    {}

    void ParseModule(Module& module)
    {
        for (;;)
        {
            while (Match(Tok::Semicolon)) {}
            if (Check(Tok::Eof))
                break;

            if (Check(Tok::Include))
            {
                module.includes.push_back(ParseInclude());
            }
            else if (Check(Tok::Import))
            {
                module.imports.push_back(ParseImport());
            }
            else if (Check(Tok::Export))
            {
                Advance();
                if (!Check(Tok::Function))
                    Fail(Cur(), "expected 'function' after 'export' but found " + Describe(Cur()));
                auto fn = ParseFunction();
                fn.exported = true;
                module.functions.push_back(std::move(fn));
            }
            else if (Check(Tok::Function))
            {
                module.functions.push_back(ParseFunction());
            }
            else if (Check(Tok::Struct))
            {
                module.structs.push_back(ParseStruct());
            }
            else if (IsDeclarationStart())
            {
                module.variables.push_back(ParseVarDecl());
            }
            else
            {
                Fail(Cur(), "expected a function, a struct, an include('...'), an import('...') or a variable declaration at the top level but found " + Describe(Cur()));
            }
        }
    }
private:
    // Limits the recursion of the parser. The parser is a recursive descent
    // parser so the input decides how deep the call stack gets. Parentheses,
    // unary operators and blocks can be nested only so deep.
    class Nesting
    {
    public:
        Nesting(Parser& parser, SourceLoc loc)
          : mParser(parser)
        {
            if (++mParser.mNesting > kMaxNesting)
                Fail(loc, "the code is nested too deeply");
        }
        ~Nesting()
        { --mParser.mNesting; }
        Nesting(const Nesting&) = delete;
        Nesting& operator=(const Nesting&) = delete;
    private:
        Parser& mParser;
    };

    // Set the depth of the expression from its operands and make sure that
    // the tree doesn't get too deep. A long chain like a + b + c + ... is
    // parsed with a loop but it still produces a tree that is as deep as
    // the chain is long.
    static void SetDepth(Expr& expr)
    {
        uint32_t depth = 0;
        for (const auto& operand : expr.operands)
            depth = std::max(depth, operand->depth);
        expr.depth = depth + 1;
        if (expr.depth > kMaxExpressionDepth)
            Fail(expr.loc, "the expression is too long or too complex");
    }

    // --- tokens ---
    const Token& Cur() const
    { return mTokens[mPos]; }

    const Token& Peek(size_t offset) const
    { return mTokens[std::min(mPos + offset, mTokens.size() - 1)]; }

    bool Check(Tok kind) const
    { return Cur().kind == kind; }

    const Token& Advance()
    {
        const auto& token = mTokens[mPos];
        if (mPos + 1 < mTokens.size())
            ++mPos;
        return token;
    }

    bool Match(Tok kind)
    {
        if (!Check(kind))
            return false;
        Advance();
        return true;
    }

    const Token& Expect(Tok kind, const char* context = nullptr)
    {
        if (!Check(kind))
        {
            std::string message = std::string("expected ") + TokenName(kind);
            if (context)
                message += std::string(" ") + context;
            message += " but found " + Describe(Cur());
            Fail(Cur(), std::move(message));
        }
        return Advance();
    }

    static std::string Describe(const Token& token)
    {
        if (token.kind == Tok::Identifier)
            return "the name '" + token.text + "'";
        if (token.kind == Tok::TypeName)
            return "the type name '" + token.text + "'";
        return TokenName(token.kind);
    }

    [[noreturn]]
    static void Fail(const Token& at, std::string message)
    {
        throw SyntaxError{Error{std::move(message), at.loc}};
    }

    [[noreturn]]
    static void Fail(SourceLoc loc, std::string message)
    {
        throw SyntaxError{Error{std::move(message), loc}};
    }

    // --- declarations ---
    Include ParseInclude()
    {
        Include include;
        // include('path') as in Lua. Unlike in Lua it is resolved when the
        // script is compiled, the included script becomes part of this one.
        include.loc = Advance().loc;
        Expect(Tok::LParen, "after 'include'");
        include.path = Expect(Tok::String, "(the path of the script to include)").text;
        Expect(Tok::RParen, "to close 'include'");
        return include;
    }

    // import('Class') as Alias
    Import ParseImport()
    {
        Import import;
        import.loc = Advance().loc;
        Expect(Tok::LParen, "after 'import'");
        import.module = Expect(Tok::String, "(the name of the class whose script to import)").text;
        Expect(Tok::RParen, "to close 'import'");
        if (Match(Tok::As))
        {
            import.alias_loc = Cur().loc;
            import.alias = Expect(Tok::Identifier, "(the name to call the script's functions with)").text;
        }
        return import;
    }

    bool IsContainerStart() const
    {
        return Check(Tok::Array) || Check(Tok::Vector) || Check(Tok::Dict);
    }

    // The > that closes a type. A >> (the shift) is the end of two types, as in dict<string, vector<int>>:
    // the first > is taken and the other is left for the type that is waiting for it.
    void ExpectCloseAngle()
    {
        if (Check(Tok::Gt))
        {
            Advance();
            return;
        }
        if (Check(Tok::Shr))
        {
            mTokens[mPos].kind = Tok::Gt;
            mTokens[mPos].loc.column += 1;
            return;
        }
        Fail(Cur(), "expected '>' to close the type but found " + Describe(Cur()));
    }

    bool IsDeclarationStart() const
    {
        // A declaration starts with a type, either a built-in type name
        // or the name of a host class. A class name is an identifier
        // so the only way to tell it from an expression is that it is
        // followed by the name of the thing that's being declared.
        if (Check(Tok::TypeName) || IsContainerStart())
            return true;
        // (the name of a type that is in a class has dots: Entity.Flags f)
        size_t n = 0;
        while (Peek(n).kind == Tok::Identifier && Peek(n + 1).kind == Tok::Dot)
            n += 2;
        return Peek(n).kind == Tok::Identifier && Peek(n + 1).kind == Tok::Identifier;
    }

    TypeSpec ParseTypeSpec()
    {
        TypeSpec spec;
        spec.loc = Cur().loc;
        if (IsContainerStart())
        {
            // array<Element, Count>, vector<Element>, dict<Key, Value>
            Nesting nesting(*this, spec.loc);
            const auto kind = Advance().kind;
            spec.builtin = false;
            spec.name    = kind == Tok::Array ? "array" : kind == Tok::Vector ? "vector" : "dict";
            Expect(Tok::Lt, "after the name of the container (the types come in <>)");
            if (kind == Tok::Dict)
            {
                spec.container = Container::Dict;
                spec.key = std::make_shared<TypeSpec>(ParseTypeSpec());
                Expect(Tok::Comma, "between the type of the keys and the type of the values");
                spec.element = std::make_shared<TypeSpec>(ParseTypeSpec());
            }
            else if (kind == Tok::Vector)
            {
                spec.container = Container::Vector;
                spec.element = std::make_shared<TypeSpec>(ParseTypeSpec());
            }
            else
            {
                spec.container = Container::Array;
                spec.element = std::make_shared<TypeSpec>(ParseTypeSpec());
                Expect(Tok::Comma, "between the type of the elements and their number");
                if (!Check(Tok::Int) && !Check(Tok::Unsigned))
                    Fail(Cur(), "expected the number of the elements of the array but found " + Describe(Cur()));
                spec.count = Advance().int_value;
            }
            ExpectCloseAngle();
            return spec;
        }
        if (Check(Tok::TypeName))
        {
            spec.builtin = true;
            spec.type    = Advance().type;
        }
        else if (Check(Tok::Identifier))
        {
            spec.builtin = false;
            spec.name    = Advance().text;
            // Entity.Flags: the type of a class that has types in it
            while (Check(Tok::Dot) && Peek(1).kind == Tok::Identifier)
            {
                Advance();
                spec.name += "." + Advance().text;
            }
        }
        else Fail(Cur(), "expected a type but found " + Describe(Cur()));
        return spec;
    }

    StmtPtr ParseVarDecl()
    {
        auto stmt = std::make_unique<Stmt>();
        stmt->kind = StmtKind::VarDecl;
        stmt->loc  = Cur().loc;
        stmt->type = ParseTypeSpec();
        stmt->name = Expect(Tok::Identifier, "(the name of the variable)").text;
        // type name, type name = call: the values of a call that gives several
        if (Check(Tok::Comma))
            return ParseMultiDecl(std::move(stmt));
        if (Match(Tok::Assign))
            stmt->value = ParseExpr();
        return stmt;
    }

    // The declaration of the variables that take the values of a call apart. The first item is
    // already read when the statement is given (a declaration), or it is the "_" that is the first token.
    StmtPtr ParseMultiDecl(StmtPtr first)
    {
        auto stmt = std::make_unique<Stmt>();
        stmt->kind = StmtKind::MultiDecl;
        stmt->loc  = first ? first->loc : Cur().loc;
        if (first)
        {
            MultiItem item;
            item.loc  = first->loc;
            item.type = first->type;
            item.name = first->name;
            stmt->items.push_back(std::move(item));
        }
        else
        {
            MultiItem item;
            item.loc     = Advance().loc;
            item.skipped = true;
            stmt->items.push_back(std::move(item));
        }
        while (Match(Tok::Comma))
        {
            MultiItem item;
            item.loc = Cur().loc;
            if (Check(Tok::Identifier) && Cur().text == "_")
            {
                Advance();
                item.skipped = true;
            }
            else
            {
                item.type = ParseTypeSpec();
                item.name = Expect(Tok::Identifier, "(the name of the variable)").text;
            }
            stmt->items.push_back(std::move(item));
        }
        Expect(Tok::Assign, "after the variables, they get the values of a call");
        stmt->value = ParseExpr();
        if (stmt->value->kind != ExprKind::Call && stmt->value->kind != ExprKind::MethodCall)
            Fail(stmt->value->loc, "the variables get the values of a call of a function that gives several values");
        return stmt;
    }

    // struct Name
    //     Type name [= constant]
    //     ...
    // end
    StructDecl ParseStruct()
    {
        StructDecl decl;
        decl.loc  = Advance().loc;
        decl.name = Expect(Tok::Identifier, "(the name of the struct)").text;
        while (!Check(Tok::End))
        {
            if (Check(Tok::Eof))
                Fail(Cur(), "expected 'end' to close the struct '" + decl.name + "' but found " + Describe(Cur()));
            StructField field;
            field.loc  = Cur().loc;
            field.type = ParseTypeSpec();
            field.name = Expect(Tok::Identifier, "(the name of the field)").text;
            if (Match(Tok::Assign))
                field.default_value = ParseExpr();
            decl.fields.push_back(std::move(field));
        }
        Advance();
        return decl;
    }

    Function ParseFunction()
    {
        Function fn;
        fn.loc  = Advance().loc;
        fn.name = Expect(Tok::Identifier, "(the name of the function)").text;
        Expect(Tok::LParen, "after the function name");
        if (!Check(Tok::RParen))
        {
            do
            {
                Param param;
                param.loc  = Cur().loc;
                param.type = ParseTypeSpec();
                param.name = Expect(Tok::Identifier, "(the name of the parameter)").text;
                fn.params.push_back(std::move(param));
            }
            while (Match(Tok::Comma));
        }
        Expect(Tok::RParen, "to close the parameter list");
        if (Match(Tok::Colon))
            fn.ret = ParseTypeSpec();
        fn.body = ParseBlock();
        Expect(Tok::End, "to close the function");
        return fn;
    }

    // --- statements ---
    static bool IsBlockEnd(Tok kind)
    { return kind == Tok::End || kind == Tok::Else || kind == Tok::Elseif || kind == Tok::Eof; }

    Block ParseBlock()
    {
        Nesting nesting(*this, Cur().loc);
        Block block;
        for (;;)
        {
            while (Match(Tok::Semicolon)) {}
            if (IsBlockEnd(Cur().kind))
                break;
            const bool is_return = Check(Tok::Return);
            block.statements.push_back(ParseStatement());
            if (is_return)
            {
                while (Match(Tok::Semicolon)) {}
                if (!IsBlockEnd(Cur().kind))
                    Fail(Cur(), "'return' must be the last statement in a block");
                break;
            }
        }
        return block;
    }

    StmtPtr ParseStatement()
    {
        switch (Cur().kind)
        {
            case Tok::If:     return ParseIf();
            case Tok::While:  return ParseWhile();
            case Tok::For:    return ParseFor();
            case Tok::Return: return ParseReturn();
            case Tok::Break: {
                auto stmt = std::make_unique<Stmt>();
                stmt->kind = StmtKind::Break;
                stmt->loc  = Advance().loc;
                return stmt;
            }
            case Tok::Continue: {
                auto stmt = std::make_unique<Stmt>();
                stmt->kind = StmtKind::Continue;
                stmt->loc  = Advance().loc;
                return stmt;
            }
            case Tok::Function:
                Fail(Cur(), "functions can only be declared at the top level");
            case Tok::Struct:
                Fail(Cur(), "structs can only be declared at the top level");
            case Tok::Include:
                Fail(Cur(), "'include' can only be written at the top level");
            case Tok::Import:
                Fail(Cur(), "'import' can only be written at the top level");
            case Tok::Export:
                Fail(Cur(), "'export' can only be written in front of a function at the top level");
            default:
                break;
        }
        // _, type name = call: the first value is skipped
        if (Check(Tok::Identifier) && Cur().text == "_" && Peek(1).kind == Tok::Comma)
            return ParseMultiDecl(nullptr);
        if (IsDeclarationStart())
            return ParseVarDecl();
        return ParseAssignOrCall();
    }

    // A name, or a field of a plain target: v, v.x, e.velocity.x
    static bool IsPlainTarget(const Expr& expr)
    {
        if (expr.kind == ExprKind::Name)
            return true;
        if (expr.kind == ExprKind::Field)
            return IsPlainTarget(*expr.operands[0]);
        // a[i]: the index can be any expression that doesn't call anything
        return expr.kind == ExprKind::Index && IsPlainTarget(*expr.operands[0]) && IsPureExpr(*expr.operands[1]);
    }

    // An expression that can be evaluated twice: no calls, no objects.
    static bool IsPureExpr(const Expr& expr)
    {
        switch (expr.kind)
        {
            case ExprKind::Int: case ExprKind::Unsigned: case ExprKind::Float: case ExprKind::Bool:
            case ExprKind::String: case ExprKind::Nil: case ExprKind::Name:
                return true;
            case ExprKind::Field: case ExprKind::Unary: case ExprKind::Binary: case ExprKind::Index: case ExprKind::Cast:
                for (const auto& operand : expr.operands)
                {
                    if (!IsPureExpr(*operand))
                        return false;
                }
                return true;
            default:
                return false;
        }
    }

    // A copy of a target, and of the expressions in it (see IsPureExpr).
    static ExprPtr CloneTarget(const Expr& expr)
    {
        auto copy = std::make_unique<Expr>();
        copy->kind        = expr.kind;
        copy->loc         = expr.loc;
        copy->text        = expr.text;
        copy->depth       = expr.depth;
        copy->int_value   = expr.int_value;
        copy->float_value = expr.float_value;
        copy->bool_value  = expr.bool_value;
        copy->unary_op    = expr.unary_op;
        copy->binary_op   = expr.binary_op;
        for (const auto& operand : expr.operands)
            copy->operands.push_back(CloneTarget(*operand));
        return copy;
    }

    StmtPtr ParseAssignOrCall()
    {
        auto stmt = std::make_unique<Stmt>();
        stmt->loc = Cur().loc;
        auto expr = ParsePostfix();
        if (Match(Tok::Assign))
        {
            if (expr->kind != ExprKind::Name && expr->kind != ExprKind::Field && expr->kind != ExprKind::Index)
                Fail(stmt->loc, "cannot assign to this expression, only variables, fields and elements can be assigned");
            stmt->kind   = StmtKind::Assign;
            stmt->target = std::move(expr);
            stmt->value  = ParseExpr();
            return stmt;
        }
        if (Check(Tok::PlusAssign) || Check(Tok::MinusAssign) || Check(Tok::StarAssign) || Check(Tok::SlashAssign))
        {
            // a += b is the same as a = a + (b). The target is written twice
            // so it can only be a name or a field of a name: nothing that is
            // called, so that it is evaluated only once.
            const auto kind = Cur().kind;
            const auto op = kind == Tok::PlusAssign  ? BinaryOp::Add :
                            kind == Tok::MinusAssign ? BinaryOp::Sub :
                            kind == Tok::StarAssign  ? BinaryOp::Mul : BinaryOp::Div;
            const auto op_loc = Advance().loc;
            if (!IsPlainTarget(*expr))
                Fail(stmt->loc, std::string("the target of ") + TokenName(kind) +
                     " must be a variable, a field or an element, it cannot be a call or have one inside");
            auto target = CloneTarget(*expr);
            stmt->kind   = StmtKind::Assign;
            stmt->target = std::move(expr);
            stmt->value  = MakeBinary(op, op_loc, std::move(target), ParseExpr());
            return stmt;
        }
        if (expr->kind != ExprKind::Call && expr->kind != ExprKind::MethodCall)
            Fail(stmt->loc, "this expression is not a statement, only function calls and assignments are");
        stmt->kind  = StmtKind::Expression;
        stmt->value = std::move(expr);
        return stmt;
    }

    StmtPtr ParseIf()
    {
        auto stmt = std::make_unique<Stmt>();
        stmt->kind = StmtKind::If;
        stmt->loc  = Advance().loc;
        stmt->conditions.push_back(ParseExpr());
        Expect(Tok::Then, "after the condition");
        stmt->blocks.push_back(ParseBlock());
        while (Check(Tok::Elseif))
        {
            Advance();
            stmt->conditions.push_back(ParseExpr());
            Expect(Tok::Then, "after the condition");
            stmt->blocks.push_back(ParseBlock());
        }
        if (Match(Tok::Else))
        {
            stmt->has_else = true;
            stmt->blocks.push_back(ParseBlock());
        }
        Expect(Tok::End, "to close the 'if'");
        return stmt;
    }

    StmtPtr ParseWhile()
    {
        auto stmt = std::make_unique<Stmt>();
        stmt->kind = StmtKind::While;
        stmt->loc  = Advance().loc;
        stmt->conditions.push_back(ParseExpr());
        Expect(Tok::Do, "after the condition");
        stmt->blocks.push_back(ParseBlock());
        Expect(Tok::End, "to close the 'while'");
        return stmt;
    }

    StmtPtr ParseFor()
    {
        auto stmt = std::make_unique<Stmt>();
        stmt->kind = StmtKind::For;
        stmt->loc  = Advance().loc;
        stmt->type = ParseTypeSpec();
        stmt->name = Expect(Tok::Identifier, "(the name of the loop variable)").text;
        if (Match(Tok::Comma))
        {
            // for K key, V value in dict do ... end
            stmt->has_second = true;
            stmt->type2 = ParseTypeSpec();
            stmt->name2 = Expect(Tok::Identifier, "(the name of the second loop variable)").text;
            if (!Check(Tok::In))
                Fail(Cur(), "expected 'in' after the two loop variables but found " + Describe(Cur()));
        }
        if (Match(Tok::In))
        {
            // for Entity e in list do ... end
            stmt->kind  = StmtKind::ForIn;
            stmt->value = ParseExpr();
            Expect(Tok::Do, "after the object that the loop goes through");
            stmt->blocks.push_back(ParseBlock());
            Expect(Tok::End, "to close the 'for'");
            return stmt;
        }
        Expect(Tok::Assign, "after the loop variable (or 'in' to go through an object)");
        stmt->value = ParseExpr();
        Expect(Tok::Comma, "after the start value of the loop");
        stmt->limit = ParseExpr();
        if (Match(Tok::Comma))
            stmt->step = ParseExpr();
        Expect(Tok::Do, "after the loop range");
        stmt->blocks.push_back(ParseBlock());
        Expect(Tok::End, "to close the 'for'");
        return stmt;
    }

    StmtPtr ParseReturn()
    {
        auto stmt = std::make_unique<Stmt>();
        stmt->kind = StmtKind::Return;
        stmt->loc  = Advance().loc;
        if (!IsBlockEnd(Cur().kind) && !Check(Tok::Semicolon))
            stmt->value = ParseExpr();
        return stmt;
    }

    // --- expressions ---
    static ExprPtr MakeBinary(BinaryOp op, SourceLoc loc, ExprPtr lhs, ExprPtr rhs)
    {
        auto expr = std::make_unique<Expr>();
        expr->kind      = ExprKind::Binary;
        expr->loc       = loc;
        expr->binary_op = op;
        expr->operands.push_back(std::move(lhs));
        expr->operands.push_back(std::move(rhs));
        SetDepth(*expr);
        return expr;
    }

    ExprPtr ParseExpr()
    {
        Nesting nesting(*this, Cur().loc);
        return ParseOr();
    }

    ExprPtr ParseOr()
    {
        auto lhs = ParseAnd();
        while (Check(Tok::Or))
        {
            const auto loc = Advance().loc;
            lhs = MakeBinary(BinaryOp::Or, loc, std::move(lhs), ParseAnd());
        }
        return lhs;
    }

    ExprPtr ParseAnd()
    {
        auto lhs = ParseComparison();
        while (Check(Tok::And))
        {
            const auto loc = Advance().loc;
            lhs = MakeBinary(BinaryOp::And, loc, std::move(lhs), ParseComparison());
        }
        return lhs;
    }

    ExprPtr ParseComparison()
    {
        auto lhs = ParseBitOr();
        for (;;)
        {
            BinaryOp op;
            switch (Cur().kind)
            {
                case Tok::Eq: op = BinaryOp::Eq; break;
                case Tok::Ne: op = BinaryOp::Ne; break;
                case Tok::Lt: op = BinaryOp::Lt; break;
                case Tok::Le: op = BinaryOp::Le; break;
                case Tok::Gt: op = BinaryOp::Gt; break;
                case Tok::Ge: op = BinaryOp::Ge; break;
                default: return lhs;
            }
            const auto loc = Advance().loc;
            lhs = MakeBinary(op, loc, std::move(lhs), ParseBitOr());
        }
    }

    // The bitwise operators are in the order of Lua: | binds the loosest, then ~ (xor),
    // then &, then the shifts, and all of them bind tighter than the comparisons (unlike
    // in C) and looser than the concatenation and the arithmetic.
    ExprPtr ParseBitOr()
    {
        auto lhs = ParseBitXor();
        while (Check(Tok::Pipe))
        {
            const auto loc = Advance().loc;
            lhs = MakeBinary(BinaryOp::BitOr, loc, std::move(lhs), ParseBitXor());
        }
        return lhs;
    }

    ExprPtr ParseBitXor()
    {
        auto lhs = ParseBitAnd();
        while (Check(Tok::Tilde))
        {
            const auto loc = Advance().loc;
            lhs = MakeBinary(BinaryOp::BitXor, loc, std::move(lhs), ParseBitAnd());
        }
        return lhs;
    }

    ExprPtr ParseBitAnd()
    {
        auto lhs = ParseShift();
        while (Check(Tok::Amp))
        {
            const auto loc = Advance().loc;
            lhs = MakeBinary(BinaryOp::BitAnd, loc, std::move(lhs), ParseShift());
        }
        return lhs;
    }

    ExprPtr ParseShift()
    {
        auto lhs = ParseConcat();
        while (Check(Tok::Shl) || Check(Tok::Shr))
        {
            const auto op  = Check(Tok::Shl) ? BinaryOp::Shl : BinaryOp::Shr;
            const auto loc = Advance().loc;
            lhs = MakeBinary(op, loc, std::move(lhs), ParseConcat());
        }
        return lhs;
    }

    // The concatenation is right associative, and binds looser than the
    // arithmetic like in Lua. The chain is parsed with a loop and the tree is
    // made from the end so that a long chain doesn't need a deep recursion.
    ExprPtr ParseConcat()
    {
        auto first = ParseAdditive();
        if (!Check(Tok::Concat))
            return first;
        std::vector<ExprPtr> operands;
        std::vector<SourceLoc> locs;
        operands.push_back(std::move(first));
        while (Check(Tok::Concat))
        {
            locs.push_back(Advance().loc);
            operands.push_back(ParseAdditive());
        }
        auto rhs = std::move(operands.back());
        operands.pop_back();
        while (!operands.empty())
        {
            rhs = MakeBinary(BinaryOp::Concat, locs.back(), std::move(operands.back()), std::move(rhs));
            operands.pop_back();
            locs.pop_back();
        }
        return rhs;
    }

    ExprPtr ParseAdditive()
    {
        auto lhs = ParseMultiplicative();
        while (Check(Tok::Plus) || Check(Tok::Minus))
        {
            const auto op  = Check(Tok::Plus) ? BinaryOp::Add : BinaryOp::Sub;
            const auto loc = Advance().loc;
            lhs = MakeBinary(op, loc, std::move(lhs), ParseMultiplicative());
        }
        return lhs;
    }

    ExprPtr ParseMultiplicative()
    {
        auto lhs = ParseUnary();
        while (Check(Tok::Star) || Check(Tok::Slash) || Check(Tok::Percent))
        {
            const auto op = Check(Tok::Star)  ? BinaryOp::Mul :
                            Check(Tok::Slash) ? BinaryOp::Div : BinaryOp::Mod;
            const auto loc = Advance().loc;
            lhs = MakeBinary(op, loc, std::move(lhs), ParseUnary());
        }
        return lhs;
    }

    ExprPtr ParseUnary()
    {
        if (Check(Tok::Minus) || Check(Tok::Not) || Check(Tok::Tilde))
        {
            auto expr = std::make_unique<Expr>();
            expr->kind     = ExprKind::Unary;
            expr->unary_op = Check(Tok::Minus) ? UnaryOp::Negate :
                             Check(Tok::Not)   ? UnaryOp::Not : UnaryOp::BitNot;
            expr->loc      = Advance().loc;
            {
                Nesting nesting(*this, expr->loc);
                expr->operands.push_back(ParseUnary());
            }
            SetDepth(*expr);
            return expr;
        }
        return ParseCast();
    }

    // expression as Class. The result can't be used with . : [ or ( without parentheses.
    ExprPtr ParseCast()
    {
        auto expr = ParsePostfix();
        while (Check(Tok::As))
        {
            const auto loc = Advance().loc;
            auto cast = std::make_unique<Expr>();
            cast->kind = ExprKind::Cast;
            cast->loc  = loc;
            cast->text = Expect(Tok::Identifier, "after 'as' (the name of the class)").text;
            cast->operands.push_back(std::move(expr));
            SetDepth(*cast);
            expr = std::move(cast);
            if (Check(Tok::Dot) || Check(Tok::Colon) || Check(Tok::LBracket) || Check(Tok::LParen))
                Fail(Cur(), "put the cast in parentheses to use its result: (x as Class):Method()");
        }
        return expr;
    }

    ExprPtr ParsePostfix()
    {
        auto expr = ParsePrimary();
        for (;;)
        {
            if (Check(Tok::Dot))
            {
                const auto loc = Advance().loc;
                auto field = std::make_unique<Expr>();
                field->kind = ExprKind::Field;
                field->loc  = loc;
                field->text = Expect(Tok::Identifier, "after '.' (the name of the field)").text;
                field->operands.push_back(std::move(expr));
                SetDepth(*field);
                expr = std::move(field);
            }
            else if (Check(Tok::Colon))
            {
                const auto loc = Advance().loc;
                auto call = std::make_unique<Expr>();
                call->kind = ExprKind::MethodCall;
                call->loc  = loc;
                call->text = Expect(Tok::Identifier, "after ':' (the name of the method)").text;
                call->operands.push_back(std::move(expr));
                Expect(Tok::LParen, "after the method name");
                ParseArguments(*call);
                SetDepth(*call);
                expr = std::move(call);
            }
            else if (Check(Tok::LBracket))
            {
                const auto loc = Advance().loc;
                auto index = std::make_unique<Expr>();
                index->kind = ExprKind::Index;
                index->loc  = loc;
                index->operands.push_back(std::move(expr));
                index->operands.push_back(ParseExpr());
                Expect(Tok::RBracket, "to close the index");
                SetDepth(*index);
                expr = std::move(index);
            }
            else if (Check(Tok::LParen))
            {
                const auto loc = Advance().loc;
                auto call = std::make_unique<Expr>();
                call->kind = ExprKind::Call;
                call->loc  = loc;
                call->operands.push_back(std::move(expr));
                ParseArguments(*call);
                SetDepth(*call);
                expr = std::move(call);
            }
            else return expr;
        }
    }

    // The opening parenthesis has been consumed.
    void ParseArguments(Expr& call)
    {
        if (!Check(Tok::RParen))
        {
            do
            {
                call.operands.push_back(ParseExpr());
            }
            while (Match(Tok::Comma));
        }
        Expect(Tok::RParen, "to close the argument list");
    }

    // Can the current token begin an expression? For the values in { ... } that don't have a name.
    bool StartsExpression() const
    {
        switch (Cur().kind)
        {
            case Tok::Int: case Tok::Unsigned: case Tok::Float: case Tok::String: case Tok::Nil: case Tok::True:
            case Tok::False: case Tok::Identifier: case Tok::TypeName: case Tok::LParen: case Tok::LBrace:
            case Tok::Minus: case Tok::Not: case Tok::Tilde: case Tok::Array: case Tok::Vector: case Tok::Dict:
                return true;
            default:
                return false;
        }
    }

    // { name = value, name = value } when the current token is the brace. The names are
    // the fields of an object of the host's. A comma after the last one is fine.
    void ParseObject(Expr& object)
    {
        const auto open = Advance().loc;
        object.kind = ExprKind::Object;
        Nesting nesting(*this, open);
        while (!Check(Tok::RBrace))
        {
            auto field = std::make_unique<Expr>();
            field->kind = ExprKind::FieldInit;
            field->loc  = Cur().loc;
            ExprPtr key;
            if (Check(Tok::LBracket))
            {
                // [key] = value, for a dict
                Advance();
                key = ParseExpr();
                Expect(Tok::RBracket, "to close the key");
                Expect(Tok::Assign, "after the key");
            }
            else if (Check(Tok::Identifier) && Peek(1).kind == Tok::Assign)
            {
                // name = value
                field->text = Advance().text;
                Advance();
            }
            else if (!StartsExpression())
            {
                Fail(Cur(), "expected a name in '{ ... }' (the name of a field) but found " + Describe(Cur()));
            }
            // (otherwise it is a value without a name, for the elements of an array)
            field->operands.push_back(ParseExpr());
            if (key)
                field->operands.push_back(std::move(key));
            SetDepth(*field);
            object.operands.push_back(std::move(field));
            if (!Match(Tok::Comma))
                break;
        }
        Expect(Tok::RBrace, "to close the '{'");
        SetDepth(object);
    }

    ExprPtr ParsePrimary()
    {
        auto expr = std::make_unique<Expr>();
        expr->loc = Cur().loc;
        switch (Cur().kind)
        {
            case Tok::Int:
                expr->kind = ExprKind::Int;
                expr->int_value = Advance().int_value;
                return expr;
            case Tok::Unsigned:
                expr->kind = ExprKind::Unsigned;
                expr->int_value = Advance().int_value;
                return expr;
            case Tok::Float:
                expr->kind = ExprKind::Float;
                expr->float_value = Advance().float_value;
                return expr;
            case Tok::String:
                expr->kind = ExprKind::String;
                expr->text = Advance().text;
                return expr;
            case Tok::Nil:
                Advance();
                expr->kind = ExprKind::Nil;
                return expr;
            case Tok::True:
            case Tok::False:
                expr->kind = ExprKind::Bool;
                expr->bool_value = Advance().kind == Tok::True;
                return expr;
            case Tok::Identifier:
                expr->kind = ExprKind::Name;
                expr->text = Advance().text;
                // Type{ ... }. A name is never followed by a brace otherwise.
                if (Check(Tok::LBrace))
                    ParseObject(*expr);
                return expr;
            case Tok::LBrace:
                ParseObject(*expr);
                return expr;
            case Tok::Array:
            case Tok::Vector:
            case Tok::Dict: {
                // array<float, 3>{ 1.0, 2.0, 3.0 }
                expr->type_spec = std::make_shared<TypeSpec>(ParseTypeSpec());
                if (!Check(Tok::LBrace))
                    Fail(Cur(), "expected '{' with the values after the type but found " + Describe(Cur()));
                ParseObject(*expr);
                return expr;
            }
            case Tok::TypeName:
                // A type name in an expression is a constructor or a
                // conversion, for example vec2(1.0, 2.0) or float(i).
                if (Peek(1).kind != Tok::LParen)
                    Fail(Cur(), "expected '(' after the type name '" + Cur().text + "' in an expression");
                expr->kind = ExprKind::Name;
                expr->text = Advance().text;
                return expr;
            case Tok::LParen: {
                Advance();
                auto inner = ParseExpr();
                Expect(Tok::RParen, "to close the parenthesis");
                return inner;
            }
            default:
                break;
        }
        Fail(Cur(), "expected an expression but found " + Describe(Cur()));
    }
private:
    std::vector<Token> mTokens;
    size_t mPos = 0;
    uint32_t mNesting = 0;
};

} // namespace

bool Parse(std::string_view source, ast::Module* module, Error* error)
{
    std::vector<Token> tokens;
    if (!Tokenize(source, &tokens, error))
        return false;

    Parser parser(std::move(tokens));
    try
    {
        parser.ParseModule(*module);
    }
    catch (const SyntaxError& err)
    {
        if (error)
            *error = err.error;
        return false;
    }
    return true;
}

} // namespace
