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

// The number of the elements is known when the script is compiled.
Value Count(EmitContext& context, const MethodCall& call)
{
    const auto& info = *static_cast<const ArrayInfo*>(call.self_type.cls);
    context.SetNextReg(call.mark);
    return ConstantValue(Type::Unsigned, MakeSlot(static_cast<uint32_t>(info.count)));
}

const MethodDesc kMethods[] = {
    {"Count", "Count()", 0, 0, {}, Count},
};

} // namespace

const MethodTable& ArrayMethods()
{
    static const MethodTable table {"an array", kMethods, sizeof(kMethods) / sizeof(kMethods[0]), nullptr};
    return table;
}

} // namespace
