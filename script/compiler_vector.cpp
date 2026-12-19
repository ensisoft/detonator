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

#include "script/compiler_methods.h"

namespace script::detail
{
namespace {

const VectorInfo& InfoOf(const MethodCall& call)
{ return *static_cast<const VectorInfo*>(call.self_type.cls); }

Value Count(EmitContext& context, const MethodCall& call)
{
    const auto dest = context.FinishDest(call.hint, call.mark);
    context.Asm().Emit(Op::VEC_COUNT, dest, call.self);
    return ValueInRegister(TypeRef{Type::Unsigned, nullptr}, dest);
}

Value Clear(EmitContext& context, const MethodCall& call)
{
    context.EmitIntrinsic(Intrinsic::VectorClear, -1, {IArg::R(call.self)});
    context.SetNextReg(call.mark);
    return Value{};
}

// Add(value), and Add() that adds an element that has the starting value.
Value Add(EmitContext& context, const MethodCall& call)
{
    const auto& info = InfoOf(call);
    const auto addr = context.Alloc();
    if (call.num_args == 0)
    {
        if (context.HasDefaults(info.element))
            context.EmitIntrinsic(Intrinsic::VectorAddDefault, addr,
                                  {IArg::R(call.self), IArg::I(static_cast<int32_t>(context.DefaultBlobOf(info.element)))});
        else context.EmitIntrinsic(Intrinsic::VectorAdd, addr, {IArg::R(call.self)});
    }
    else
    {
        // (the value is computed, it can change the vector, and then it is stored in the new element)
        context.EmitIntrinsic(Intrinsic::VectorAdd, addr, {IArg::R(call.self)});
        context.EmitStoreMem(info.element, addr, 0, call.args[0], Owner{call.self, false});
    }
    context.SetNextReg(call.mark);
    return Value{};
}

Value Insert(EmitContext& context, const MethodCall& call)
{
    const auto& info = InfoOf(call);
    const auto addr = context.Alloc();
    context.EmitIntrinsic(Intrinsic::VectorInsert, addr, {IArg::R(call.self), IArg::R(call.args[0])});
    context.EmitStoreMem(info.element, addr, 0, call.args[1], Owner{call.self, false});
    context.SetNextReg(call.mark);
    return Value{};
}

Value Remove(EmitContext& context, const MethodCall& call)
{
    context.EmitIntrinsic(Intrinsic::VectorRemove, -1, {IArg::R(call.self), IArg::R(call.args[0])});
    context.SetNextReg(call.mark);
    return Value{};
}

// Take the last element: the value is the result.
Value Pop(EmitContext& context, const MethodCall& call)
{
    MemPath path;
    path.type = InfoOf(call).element;
    path.reg  = context.Alloc();
    context.EmitIntrinsic(Intrinsic::VectorPop, path.reg, {IArg::R(call.self)});
    return context.LoadElement(path, call.hint, call.mark);
}

const MethodDesc kMethods[] = {
    {"Count",  "Count()",              0, 0, {}, Count},
    {"Add",    "Add(value)",           0, 1, {{ParamKind::Element, "the value that is added"}}, Add},
    {"Insert", "Insert(index, value)", 2, 2, {{ParamKind::Index, "the index of the new element"},
                                              {ParamKind::Element, "the value that is inserted"}}, Insert},
    {"Remove", "Remove(index)",        1, 1, {{ParamKind::Index, "the index of the element"}}, Remove},
    {"Pop",    "Pop()",                0, 0, {}, Pop},
    {"Clear",  "Clear()",              0, 0, {}, Clear},
};

} // namespace

const MethodTable& VectorMethods()
{
    static const MethodTable table {"a vector", kMethods, sizeof(kMethods) / sizeof(kMethods[0]), nullptr};
    return table;
}

} // namespace
