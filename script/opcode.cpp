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

#include <algorithm>

#include "base/assert.h"
#include "script/native.h"
#include "script/opcode.h"
#include "script/property.h"
#include "script/program.h"

namespace script
{

const OpInfo& GetOpInfo(Op op)
{
    static const OpInfo table[] = {
        #define SCRIPT_OP_INFO(name, a, b, c) { #name, Operand::a, Operand::b, Operand::c },
        SCRIPT_OPCODES(SCRIPT_OP_INFO)
        #undef SCRIPT_OP_INFO
    };
    static_assert(sizeof(table) / sizeof(table[0]) == static_cast<size_t>(Op::NUM_OPS));

    const auto index = static_cast<size_t>(op);
    ASSERT(index < static_cast<size_t>(Op::NUM_OPS));
    return table[index];
}

bool Registry::Find(const std::string& name, uint32_t* index) const
{
    for (size_t i=0; i<mNatives.size(); ++i)
    {
        if (mNatives[i].name == name)
        {
            *index = static_cast<uint32_t>(i);
            return true;
        }
    }
    return false;
}

std::vector<uint32_t> Registry::FindAll(const std::string& name) const
{
    std::vector<uint32_t> found;
    for (size_t i=0; i<mNatives.size(); ++i)
    {
        if (mNatives[i].name == name)
            found.push_back(static_cast<uint32_t>(i));
    }
    return found;
}

const char* OperatorName(Operator op)
{
    switch (op)
    {
        case Operator::None:   return "none";
        case Operator::Add:    return "+";
        case Operator::Sub:    return "-";
        case Operator::Mul:    return "*";
        case Operator::Div:    return "/";
        case Operator::Mod:    return "%";
        case Operator::BitAnd: return "&";
        case Operator::BitOr:  return "|";
        case Operator::Negate: return "unary -";
        case Operator::ToString: return "tostring";
    }
    return "?";
}

std::vector<uint32_t> Registry::FindOperators(Operator op) const
{
    std::vector<uint32_t> found;
    for (size_t i=0; i<mNatives.size(); ++i)
    {
        if (mNatives[i].op == op)
            found.push_back(static_cast<uint32_t>(i));
    }
    return found;
}

uint32_t Registry::Add(NativeDesc desc)
{
    // Binding the same name twice is a programmer error. The exception is the methods of
    // a class: a method can have overloads, the same name with other parameter types. A method
    // is a member function or a function that takes the object as its first parameter.
    if (desc.op != Operator::None)
    {
        // an operator: one or two parameters, one of them is a value class, and it has a result
        if (!desc.results.empty())
            BUG("an operator gives one value, a tuple is for the methods");
        const bool unary = desc.op == Operator::Negate || desc.op == Operator::ToString;
        const auto count = unary ? 1u : 2u;
        if (desc.params.size() != count || desc.ret == Type::Void)
        {
            BUG("a bad operator: the unary takes one parameter, the others two, and it returns a value");
        }
        if (desc.op == Operator::ToString)
        {
            // the object can be a value or a reference of any class, the result is the text
            const auto* cls = desc.params[0] == Type::Object ? GetClass(BaseClass(desc.param_classes[0])) : nullptr;
            if (!cls || cls->kind != Kind::Class)
                BUG("the tostring operator needs a class of the host as its parameter");
            if (desc.ret != Type::String)
                BUG("the tostring operator must return a string");
        }
        bool has_class = desc.op == Operator::ToString;
        for (size_t i=0; i<desc.params.size(); ++i)
        {
            const auto* cls = desc.params[i] == Type::Object ? GetClass(BaseClass(desc.param_classes[i])) : nullptr;
            has_class = has_class || (cls && Has(cls->usage, Usage::Value));
        }
        if (!has_class)
            BUG("an operator needs a value class as one of its operands");
        for (const auto index : FindAll(desc.name))
        {
            if (mNatives[index].params == desc.params && mNatives[index].param_classes == desc.param_classes)
            {
                BUG("an operator is bound twice with the same parameters");
            }
        }
        mNatives.push_back(std::move(desc));
        mTable.push_back(mNatives.back().fn);
        mUserTable.push_back(mNatives.back().user);
        return static_cast<uint32_t>(mNatives.size() - 1);
    }
    if (desc.constructor)
    {
        // the constructors of a class differ in the types of the parameters
        for (const auto index : FindAll(desc.name))
        {
            if (!mNatives[index].constructor)
            {
                BUG("a constructor has the name of something else");
            }
            if (mNatives[index].params == desc.params && mNatives[index].param_classes == desc.param_classes)
            {
                BUG("a constructor is bound twice with the same parameters");
            }
        }
        mNatives.push_back(std::move(desc));
        mTable.push_back(mNatives.back().fn);
        mUserTable.push_back(mNatives.back().user);
        return static_cast<uint32_t>(mNatives.size() - 1);
    }
    for (const auto index : FindAll(desc.name))
    {
        const auto& other = mNatives[index];
        const bool method = !desc.params.empty() && desc.params[0] == Type::Object && desc.param_classes[0] &&
                            !other.params.empty() && BaseClass(other.param_classes[0]) == BaseClass(desc.param_classes[0]);
        if (!method)
        {
            BUG("a native is bound twice and it is not an overload of a method");
        }
        if (other.params == desc.params && other.param_classes == desc.param_classes)
        {
            BUG("a native is bound twice with the same parameters");
        }
    }

    // the class of a method must have been bound (BindClass), it says how the scripts use the class
    ASSERT(!desc.self_class || GetClass(desc.self_class));

    mNatives.push_back(std::move(desc));
    mTable.push_back(mNatives.back().fn);
    mUserTable.push_back(mNatives.back().user);
    return static_cast<uint32_t>(mNatives.size() - 1);
}

uint32_t Registry::AddLibraryFunction(NativeDesc desc)
{
    ASSERT(!desc.library.empty() && !desc.function.empty());
    // (a function that gives several values has no instruction, the script takes the values apart in a declaration)
    ASSERT(desc.results.empty() || desc.intrinsic == Op::NOP);
    // the function of a library is not a method of an object
    ASSERT(!desc.self_class);
    // a library has a name that is not the name of anything else
    ASSERT(!FindClass(desc.library));
    uint32_t global = 0;
    ASSERT(!FindGlobal(desc.library, &global));
    // the overloads differ in the types of the parameters
    for (const auto& other : mNatives)
    {
        if (other.library == desc.library && other.function == desc.function)
        {
            ASSERT(other.params != desc.params || other.param_classes != desc.param_classes);
        }
    }
    ASSERT(!FindConstant(desc.library, desc.function));
    if (desc.intrinsic != Op::NOP)
    {
        // the instruction has its arguments and its result in registers
        ASSERT(desc.params.size() >= 1 && desc.params.size() <= 2);
        for (const auto type : desc.params)
            ASSERT(type != Type::Object && type != Type::String && type != Type::Void);
        ASSERT(desc.ret != Type::Object && desc.ret != Type::String);
    }
    if (std::find(mLibraries.begin(), mLibraries.end(), desc.library) == mLibraries.end())
        mLibraries.push_back(desc.library);
    mNatives.push_back(std::move(desc));
    mTable.push_back(mNatives.back().fn);
    mUserTable.push_back(mNatives.back().user);
    return static_cast<uint32_t>(mNatives.size() - 1);
}

void Registry::BindConstant(std::string library, std::string name, double value)
{
    ASSERT(!library.empty() && !name.empty());
    ASSERT(!FindClass(library));
    uint32_t global = 0;
    ASSERT(!FindGlobal(library, &global));
    ASSERT(!FindConstant(library, name));
    ASSERT(FindFunctions(library, name).empty());
    if (std::find(mLibraries.begin(), mLibraries.end(), library) == mLibraries.end())
        mLibraries.push_back(library);
    ConstantDesc desc;
    desc.library = std::move(library);
    desc.name    = std::move(name);
    desc.value   = value;
    mConstants.push_back(std::move(desc));
}

bool Registry::IsLibrary(const std::string& name) const
{ return std::find(mLibraries.begin(), mLibraries.end(), name) != mLibraries.end(); }

std::vector<uint32_t> Registry::FindFunctions(const std::string& library, const std::string& name) const
{
    std::vector<uint32_t> found;
    for (size_t i=0; i<mNatives.size(); ++i)
    {
        if (mNatives[i].library == library && mNatives[i].function == name)
            found.push_back(static_cast<uint32_t>(i));
    }
    return found;
}

const ConstantDesc* Registry::FindConstant(const std::string& library, const std::string& name) const
{
    for (const auto& constant : mConstants)
    {
        if (constant.library == library && constant.name == name)
            return &constant;
    }
    return nullptr;
}

void Registry::AddClass(ClassDesc desc)
{
    ASSERT(desc.tag);
    if (const auto* known = GetClass(desc.tag))
    {
        // a class has one name, binding it twice is a mistake of the host
        BUG("This class type has already been bound.");
    }
    // and a name is one class.
    ASSERT(!FindClass(desc.name));
    mClasses.push_back(std::move(desc));
}

void Registry::AddEnum(EnumDesc desc)
{
    ASSERT(desc.tag);
    if (const auto* known = GetEnum(desc.tag))
    {
        // binding an enum again as the same is fine
        ASSERT(known->name == desc.name);
        return;
    }
    // a name is one thing
    ASSERT(!FindEnum(desc.name));
    ASSERT(!FindClass(desc.name));
    desc.index = static_cast<uint32_t>(mEnums.size());
    mEnums.push_back(std::move(desc));
}

const EnumDesc* Registry::FindEnum(const std::string& name) const
{
    for (const auto& info : mEnums)
    {
        if (info.name == name)
            return &info;
    }
    return nullptr;
}

const EnumDesc* Registry::GetEnum(const void* tag) const
{
    for (const auto& info : mEnums)
    {
        if (info.tag == tag)
            return &info;
    }
    return nullptr;
}

const EnumDesc* Registry::EnumAt(uint32_t index) const
{
    return index < mEnums.size() ? &mEnums[index] : nullptr;
}

const EnumValueDesc* Registry::FindEnumValue(const EnumDesc& desc, const std::string& name)
{
    for (const auto& value : desc.values)
    {
        if (value.name == name)
            return &value;
    }
    return nullptr;
}

uint32_t Registry::AddGlobal(HostGlobalDesc desc)
{
    uint32_t existing = 0;
    // a name is one thing. (The global can have the name of its own class:
    // Scene is the type of the objects and the name of the one that the host gives.)
    ASSERT(!FindGlobal(desc.name, &existing));
    const auto* same_name = FindClass(desc.name);
    ASSERT(!same_name || same_name == BaseClass(desc.cls));
    mGlobals.push_back(std::move(desc));
    return static_cast<uint32_t>(mGlobals.size() - 1);
}

bool Registry::FindGlobal(const std::string& name, uint32_t* index) const
{
    for (size_t i=0; i<mGlobals.size(); ++i)
    {
        if (mGlobals[i].name == name)
        {
            *index = static_cast<uint32_t>(i);
            return true;
        }
    }
    return false;
}

const ClassDesc* Registry::GetClass(const void* tag) const
{
    for (const auto& info : mClasses)
    {
        if (info.tag == tag)
            return &info;
    }
    return nullptr;
}

const ClassDesc* Registry::FindRefClass(const void* target) const
{
    for (const auto& info : mClasses)
    {
        if (info.kind == Kind::Ref && info.target == target)
            return &info;
    }
    return nullptr;
}

const void* Registry::BaseClass(const void* tag) const
{
    const auto* cls = GetClass(tag);
    return cls && cls->kind == Kind::Ref ? cls->target : tag;
}

void Registry::SetParent(const void* cls, const void* parent)
{
    for (auto& info : mClasses)
    {
        if (info.tag == cls)
            info.parent = parent;
    }
}

const void* Registry::ParentClass(const void* tag) const
{
    const auto* cls = GetClass(BaseClass(tag));
    return cls ? cls->parent : nullptr;
}

bool Registry::IsA(const void* tag, const void* ancestor) const
{
    const void* current = BaseClass(tag);
    const void* wanted  = BaseClass(ancestor);
    while (current)
    {
        if (current == wanted)
            return true;
        current = ParentClass(current);
    }
    return false;
}

std::vector<uint32_t> Registry::FindMethods(const void* cls, const std::string& name) const
{
    const void* current = BaseClass(cls);
    while (current)
    {
        if (const auto* desc = GetClass(current))
        {
            auto found = FindAll(desc->name + "." + name);
            if (!found.empty())
                return found;
        }
        current = ParentClass(current);
    }
    return {};
}

bool Registry::FindCopy(const void* cls, uint32_t* index) const
{
    const auto* desc = GetClass(cls);
    return desc && desc->kind == Kind::Class && Has(desc->usage, Usage::Value) && Find("copy " + desc->name, index);
}

bool Registry::FindHold(const void* cls, uint32_t* index) const
{
    const auto* desc = GetClass(cls);
    return desc && desc->kind == Kind::Class && Has(desc->usage, Usage::Value) && Find("hold " + desc->name, index);
}

bool Registry::FindCast(const void* cls, uint32_t* index) const
{
    const auto* desc = GetClass(BaseClass(cls));
    return desc && desc->parent && Find("as " + desc->name, index);
}

// (a field of the class above is a field of the class)
const FieldDesc* Registry::FindField(const void* cls, const std::string& name) const
{
    for (const void* current = BaseClass(cls); current; current = ParentClass(current))
    {
        for (const auto& field : mFields)
        {
            if (field.cls == current && field.name == name)
                return &field;
        }
    }
    return nullptr;
}

static const PropertyAccessDesc* FindAccess(const Registry& registry, const std::vector<PropertyAccessDesc>& list,
                                            const void* cls, Type type, const void* type_class)
{
    for (const void* current = registry.BaseClass(cls); current; current = registry.ParentClass(current))
    {
        for (const auto& desc : list)
        {
            if (desc.cls == current && desc.type == type && desc.type_class == type_class)
                return &desc;
        }
    }
    return nullptr;
}

const PropertyAccessDesc* Registry::FindPropertyRead(const void* cls, Type type, const void* type_class) const
{ return FindAccess(*this, mPropertyReads, cls, type, type_class); }

const PropertyAccessDesc* Registry::FindPropertyWrite(const void* cls, Type type, const void* type_class) const
{ return FindAccess(*this, mPropertyWrites, cls, type, type_class); }

std::vector<const PropertyAccessDesc*> Registry::PropertyList(const void* cls, bool write) const
{
    std::vector<const PropertyAccessDesc*> list;
    for (const void* current = BaseClass(cls); current; current = ParentClass(current))
    {
        for (const auto& desc : (write ? mPropertyWrites : mPropertyReads))
        {
            if (desc.cls == current)
                list.push_back(&desc);
        }
    }
    return list;
}

std::vector<std::string> Registry::FieldNames(const void* cls) const
{
    std::vector<std::string> names;
    for (const auto& field : mFields)
    {
        if (field.cls == cls)
            names.push_back(field.name);
    }
    return names;
}

const void* Registry::FindClass(const std::string& name) const
{
    for (const auto& info : mClasses)
    {
        if (info.name == name)
            return info.tag;
    }
    return nullptr;
}

const std::string* Registry::ClassName(const void* tag) const
{
    for (const auto& info : mClasses)
    {
        if (info.tag == tag)
            return &info.name;
    }
    return nullptr;
}

namespace {
void AppendOperand(std::string& out, const Program& program, Operand kind, const Instr& instr, uint16_t value)
{
    char buffer[128];
    switch (kind)
    {
        case Operand::None:
            return;
        case Operand::Reg:
        case Operand::ArgBase:
            std::snprintf(buffer, sizeof(buffer), " r%u", value);
            break;
        case Operand::Reg2:
            std::snprintf(buffer, sizeof(buffer), " r%u..r%u", value, value + 1u);
            break;
        case Operand::Reg3:
            std::snprintf(buffer, sizeof(buffer), " r%u..r%u", value, value + 2u);
            break;
        case Operand::Reg4:
            std::snprintf(buffer, sizeof(buffer), " r%u..r%u", value, value + 3u);
            break;
        case Operand::Const:
            if (value < program.constants.size())
            {
                const auto& k = program.constants[value];
                std::snprintf(buffer, sizeof(buffer), " k%u(%g,%g,%g,%g)", value, k.v[0], k.v[1], k.v[2], k.v[3]);
            }
            else std::snprintf(buffer, sizeof(buffer), " k%u(?)", value);
            break;
        case Operand::Imm16:
            std::snprintf(buffer, sizeof(buffer), " #%d", static_cast<int>(static_cast<int16_t>(value)));
            break;
        case Operand::Imm32:
            std::snprintf(buffer, sizeof(buffer), " #%d", instr.GetImm32());
            break;
        case Operand::Lane:
            std::snprintf(buffer, sizeof(buffer), " lane%u", value);
            break;
        case Operand::Func:
            if (value < program.functions.size())
                std::snprintf(buffer, sizeof(buffer), " fn%u(%s)", value, program.functions[value].name.c_str());
            else std::snprintf(buffer, sizeof(buffer), " fn%u(?)", value);
            break;
        case Operand::Global:
            std::snprintf(buffer, sizeof(buffer), " g%u", value);
            break;
        case Operand::Blob:
            std::snprintf(buffer, sizeof(buffer), " blob%u", value);
            break;
        case Operand::External:
            if (value < program.externals.size())
                std::snprintf(buffer, sizeof(buffer), " ext%u(%s.%s)", value, program.externals[value].module.c_str(),
                              program.externals[value].function.c_str());
            else std::snprintf(buffer, sizeof(buffer), " ext%u(?)", value);
            break;
        case Operand::HostGlobal:
            if (program.registry && value < program.registry->GlobalCount())
                std::snprintf(buffer, sizeof(buffer), " host%u(%s)", value, program.registry->GetGlobal(value).name.c_str());
            else std::snprintf(buffer, sizeof(buffer), " host%u(?)", value);
            break;
        case Operand::Native:
            if (program.registry && value < program.registry->Count())
                std::snprintf(buffer, sizeof(buffer), " native%u(%s)", value, program.registry->Get(value).name.c_str());
            else std::snprintf(buffer, sizeof(buffer), " native%u(?)", value);
            break;
        case Operand::Property:
            if ((value >> 1) < program.properties.size())
                std::snprintf(buffer, sizeof(buffer), " %s%u(%s)", (value & 1u) ? "set" : "get", value >> 1,
                              program.properties[value >> 1]->GetName().c_str());
            else std::snprintf(buffer, sizeof(buffer), " prop%u(?)", value >> 1);
            break;
        case Operand::Jump16:
            std::snprintf(buffer, sizeof(buffer), " %+d", static_cast<int>(static_cast<int16_t>(value)));
            break;
        case Operand::Jump32:
            std::snprintf(buffer, sizeof(buffer), " %+d", instr.GetImm32());
            break;
    }
    out += buffer;
}

} // namespace

std::string Disassemble(const Program& program)
{
    std::string out;
    char buffer[64];
    for (size_t f=0; f<program.functions.size(); ++f)
    {
        const auto& fn = program.functions[f];
        std::snprintf(buffer, sizeof(buffer), "fn%zu ", f);
        out += buffer;
        out += fn.name;
        std::snprintf(buffer, sizeof(buffer), " (params=%u regs=%u)\n", fn.num_params, fn.num_regs);
        out += buffer;
        for (size_t i=0; i<fn.code.size(); ++i)
        {
            const auto& instr = fn.code[i];
            std::snprintf(buffer, sizeof(buffer), "  %4zu  ", i);
            out += buffer;
            if (!IsValidOp(instr.op))
            {
                out += "<invalid>\n";
                continue;
            }
            const auto& info = GetOpInfo(instr.GetOp());
            out += info.name;
            AppendOperand(out, program, info.a, instr, instr.a);
            AppendOperand(out, program, info.b, instr, instr.b);
            // Imm32/Jump32 consume the c field too.
            if (info.b != Operand::Imm32 && info.b != Operand::Jump32)
                AppendOperand(out, program, info.c, instr, instr.c);
            out += "\n";
        }
    }
    return out;
}

} // namespace
