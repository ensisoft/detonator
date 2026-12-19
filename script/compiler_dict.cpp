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

const DictInfo& InfoOf(const MethodCall& call)
{ return *static_cast<const DictInfo*>(call.self_type.cls); }

Value Count(EmitContext& context, const MethodCall& call)
{
    const auto dest = context.FinishDest(call.hint, call.mark);
    context.Asm().Emit(Op::VEC_COUNT, dest, call.self);
    return ValueInRegister(TypeRef{Type::Unsigned, nullptr}, dest);
}

Value Clear(EmitContext& context, const MethodCall& call)
{
    context.EmitIntrinsic(Intrinsic::DictClear, -1, {IArg::R(call.self)});
    context.SetNextReg(call.mark);
    return Value{};
}

Value Has(EmitContext& context, const MethodCall& call)
{
    const auto dest = context.FinishDest(call.hint, call.mark);
    context.EmitIntrinsic(Intrinsic::DictHas, dest, {IArg::R(call.self), IArg::R(call.args[0])});
    return ValueInRegister(TypeRef{Type::Bool, nullptr}, dest);
}

// The result is true when the key was there.
Value Remove(EmitContext& context, const MethodCall& call)
{
    const auto dest = context.FinishDest(call.hint, call.mark);
    context.EmitIntrinsic(Intrinsic::DictRemove, dest, {IArg::R(call.self), IArg::R(call.args[0])});
    return ValueInRegister(TypeRef{Type::Bool, nullptr}, dest);
}

// The value of the key, or the second argument when the key is not in the dict. The second argument is always computed.
Value ValueOr(EmitContext& context, const MethodCall& call)
{
    const auto& info = InfoOf(call);
    const auto dict   = call.self;
    const auto key    = call.args[0];
    const auto result = call.args[1];
    const auto width  = context.Slots(info.value);
    auto& assembler = context.Asm();

    const auto has = context.Alloc();
    context.EmitIntrinsic(Intrinsic::DictHas, has, {IArg::R(dict), IArg::R(key)});
    auto end = assembler.NewLabel();
    assembler.Branch(Op::JF, has, end);
    const auto addr = context.Alloc();
    assembler.Emit(Op::DICT_GET, addr, dict, key);
    context.EmitLoadMem(info.value, result, addr, 0);
    assembler.Bind(end);
    const auto dest = context.FinishDestN(call.hint, call.mark, width);
    context.EmitMoveN(dest, result, width);
    return ValueInRegister(info.value, dest);
}

const char* Hint(const std::string& name)
{
    if (name == "Get")
        return "a dict has no method 'Get', read a value with d[key]";
    return nullptr;
}

const MethodDesc kMethods[] = {
    {"Count",   "Count()",              0, 0, {}, Count},
    {"Has",     "Has(key)",             1, 1, {{ParamKind::Key, "the key of the dict"}}, Has},
    {"ValueOr", "ValueOr(key, value)",  2, 2, {{ParamKind::Key, "the key of the dict"},
                                               {ParamKind::Element, "the value to use when the key is not there"}}, ValueOr},
    {"Remove",  "Remove(key)",          1, 1, {{ParamKind::Key, "the key of the dict"}}, Remove},
    {"Clear",   "Clear()",              0, 0, {}, Clear},
};

} // namespace

const MethodTable& DictMethods()
{
    static const MethodTable table {"a dict", kMethods, sizeof(kMethods) / sizeof(kMethods[0]), Hint};
    return table;
}

} // namespace
