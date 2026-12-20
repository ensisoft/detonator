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

#include "script/ast.h"

namespace script::ast
{
namespace {

std::string Num(double value)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.9g", value);
    return buffer;
}

std::string TypeText(const TypeSpec& spec)
{
    switch (spec.container)
    {
        case Container::Array:
            return "array<" + TypeText(*spec.element) + ", " + std::to_string(spec.count) + ">";
        case Container::Vector:
            return "vector<" + TypeText(*spec.element) + ">";
        case Container::Dict:
            return "dict<" + TypeText(*spec.key) + ", " + TypeText(*spec.element) + ">";
        case Container::None:
            break;
    }
    if (!spec.builtin)
        return spec.name;
    return TypeName(spec.type);
}

std::string Quote(const std::string& text)
{
    std::string out = "\"";
    for (const char c : text)
    {
        if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else out += c;
    }
    return out + "\"";
}

std::string DumpExpr(const Expr& expr)
{
    switch (expr.kind)
    {
        case ExprKind::Int:      return "(int " + std::to_string(expr.int_value) + ")";
        case ExprKind::Unsigned: return "(uint " + std::to_string(expr.int_value) + ")";
        case ExprKind::Float:    return "(float " + Num(expr.float_value) + ")";
        case ExprKind::Bool:     return expr.bool_value ? "true" : "false";
        case ExprKind::Nil:      return "nil";
        case ExprKind::String:   return "(string " + Quote(expr.text) + ")";
        case ExprKind::Name:     return expr.text;
        case ExprKind::Field:    return "(. " + DumpExpr(*expr.operands[0]) + " " + expr.text + ")";
        case ExprKind::Index:    return "([] " + DumpExpr(*expr.operands[0]) + " " + DumpExpr(*expr.operands[1]) + ")";
        case ExprKind::Unary:    return std::string("(") + UnaryOpName(expr.unary_op) + " " + DumpExpr(*expr.operands[0]) + ")";
        case ExprKind::Cast:     return "(as " + DumpExpr(*expr.operands[0]) + " " + expr.text + ")";
        case ExprKind::Binary:
            return std::string("(") + BinaryOpName(expr.binary_op) + " " + DumpExpr(*expr.operands[0]) + " " +
                   DumpExpr(*expr.operands[1]) + ")";
        case ExprKind::Object: {
            std::string out = "(object";
            if (expr.type_spec)
                out += " " + TypeText(*expr.type_spec);
            else if (!expr.text.empty())
                out += " " + expr.text;
            for (const auto& field : expr.operands)
                out += " " + DumpExpr(*field);
            return out + ")";
        }
        case ExprKind::FieldInit:
        {
            // name = value, or a value alone, or [key] = value
            if (expr.operands.size() == 2)
                return "([" + DumpExpr(*expr.operands[1]) + "] " + DumpExpr(*expr.operands[0]) + ")";
            return "(" + (expr.text.empty() ? std::string("_") : expr.text) + " " + DumpExpr(*expr.operands[0]) + ")";
        }
        case ExprKind::Call:
        case ExprKind::MethodCall: {
            std::string out = expr.kind == ExprKind::Call ? "(call " : "(mcall ";
            out += DumpExpr(*expr.operands[0]);
            if (expr.kind == ExprKind::MethodCall)
                out += " " + expr.text;
            for (size_t i=1; i<expr.operands.size(); ++i)
                out += " " + DumpExpr(*expr.operands[i]);
            return out + ")";
        }
    }
    return "?";
}

class Writer
{
public:
    std::string Result() const
    { return mOut; }

    void Line(const std::string& text)
    {
        mOut.append(mIndent * 2, ' ');
        mOut += text;
        mOut += "\n";
    }
    void Open(const std::string& text)
    {
        Line(text);
        ++mIndent;
    }
    void Close()
    { --mIndent; }

    void Block(const ast::Block& block)
    {
        for (const auto& stmt : block.statements)
            Stmt(*stmt);
    }

    void Stmt(const ast::Stmt& stmt)
    {
        switch (stmt.kind)
        {
            case StmtKind::VarDecl:
                Line("(var " + TypeText(stmt.type) + " " + stmt.name +
                     (stmt.value ? " " + DumpExpr(*stmt.value) : std::string()) + ")");
                break;
            case StmtKind::MultiDecl: {
                std::string text = "(vars";
                for (const auto& item : stmt.items)
                    text += item.skipped ? std::string(" _") : " " + TypeText(item.type) + " " + item.name;
                Line(text + " " + DumpExpr(*stmt.value) + ")");
                break;
            }
            case StmtKind::Assign:
                Line("(= " + DumpExpr(*stmt.target) + " " + DumpExpr(*stmt.value) + ")");
                break;
            case StmtKind::Expression:
                Line("(expr " + DumpExpr(*stmt.value) + ")");
                break;
            case StmtKind::If:
                Open("(if");
                for (size_t i=0; i<stmt.conditions.size(); ++i)
                {
                    Open(std::string(i == 0 ? "(if " : "(elseif ") + DumpExpr(*stmt.conditions[i]));
                    Block(stmt.blocks[i]);
                    Close();
                    Line(")");
                }
                if (stmt.has_else)
                {
                    Open("(else");
                    Block(stmt.blocks.back());
                    Close();
                    Line(")");
                }
                Close();
                Line(")");
                break;
            case StmtKind::While:
                Open("(while " + DumpExpr(*stmt.conditions[0]));
                Block(stmt.blocks[0]);
                Close();
                Line(")");
                break;
            case StmtKind::For:
                Open("(for " + TypeText(stmt.type) + " " + stmt.name + " " + DumpExpr(*stmt.value) + " " +
                     DumpExpr(*stmt.limit) + (stmt.step ? " " + DumpExpr(*stmt.step) : std::string()));
                Block(stmt.blocks[0]);
                Close();
                Line(")");
                break;
            case StmtKind::ForIn:
                Open("(for-in " + TypeText(stmt.type) + " " + stmt.name +
                     (stmt.has_second ? " " + TypeText(stmt.type2) + " " + stmt.name2 : std::string()) + " " + DumpExpr(*stmt.value));
                Block(stmt.blocks[0]);
                Close();
                Line(")");
                break;
            case StmtKind::Return:
                Line("(return" + (stmt.value ? " " + DumpExpr(*stmt.value) : std::string()) + ")");
                break;
            case StmtKind::Break:
                Line("(break)");
                break;
            case StmtKind::Continue:
                Line("(continue)");
                break;
        }
    }
private:
    std::string mOut;
    int mIndent = 0;
};

} // namespace

const char* BinaryOpName(BinaryOp op)
{
    switch (op)
    {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::Mod: return "%";
        case BinaryOp::Concat: return "..";
        case BinaryOp::Eq:  return "==";
        case BinaryOp::Ne:  return "~=";
        case BinaryOp::Lt:  return "<";
        case BinaryOp::Le:  return "<=";
        case BinaryOp::Gt:  return ">";
        case BinaryOp::Ge:  return ">=";
        case BinaryOp::And: return "and";
        case BinaryOp::Or:  return "or";
        case BinaryOp::BitAnd: return "&";
        case BinaryOp::BitOr:  return "|";
        case BinaryOp::BitXor: return "~";
        case BinaryOp::Shl: return "<<";
        case BinaryOp::Shr: return ">>";
    }
    return "?";
}

const char* UnaryOpName(UnaryOp op)
{
    switch (op)
    {
        case UnaryOp::Negate: return "neg";
        case UnaryOp::Not:    return "not";
        case UnaryOp::BitNot: return "bnot";
    }
    return "?";
}

std::string Dump(const Module& module)
{
    Writer writer;
    writer.Open("(module");
    for (const auto& include : module.includes)
        writer.Line("(include " + Quote(include.path) + ")");
    for (const auto& import : module.imports)
        writer.Line("(import " + Quote(import.module) + (import.alias.empty() ? std::string() : " " + import.alias) + ")");
    for (const auto& decl : module.structs)
    {
        std::string fields;
        for (const auto& field : decl.fields)
        {
            fields += " (" + TypeText(field.type) + " " + field.name;
            if (field.default_value)
                fields += " " + DumpExpr(*field.default_value);
            fields += ")";
        }
        writer.Line("(struct " + decl.name + fields + ")");
    }
    for (const auto& var : module.variables)
        writer.Stmt(*var);
    for (const auto& fn : module.functions)
    {
        std::string params;
        for (const auto& param : fn.params)
            params += (params.empty() ? "" : " ") + std::string("(") + TypeText(param.type) + " " + param.name + ")";
        writer.Open(std::string(fn.exported ? "(export-function " : "(function ") + fn.name + " (" + params + ") " + TypeText(fn.ret));
        writer.Block(fn.body);
        writer.Close();
        writer.Line(")");
    }
    writer.Close();
    writer.Line(")");
    return writer.Result();
}

} // namespace
