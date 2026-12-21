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
#include <cctype>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_map>

#include "base/assert.h"
#include "script/assembler.h"
#include "script/compiler.h"
#include "script/compiler_methods.h"
#include "script/intrinsic.h"
#include "script/native.h"
#include "script/parser.h"
#include "script/property.h"
#include "script/verify.h"

// The compiler checks the types and generates the bytecode in a single pass
// over the syntax tree. The code that it makes is quite direct: the locals
// live in fixed registers, the temporaries come from the top of the frame and
// the calls build their arguments in a register window at the top of the
// frame, which then becomes the callee's frame. Expressions that are known
// at compile time are folded and conditions turn straight into the fused
// compare-and-branch instructions.
namespace script
{
using namespace detail;

namespace {

// Portable checked 64 bit integer arithmetic. (__builtin_*_overflow is a GCC/Clang extension.)
// Returns true on overflow. The arithmetic is done unsigned to avoid signed overflow UB.
bool AddOverflow(int64_t x, int64_t y, int64_t* out)
{
    *out = static_cast<int64_t>(static_cast<uint64_t>(x) + static_cast<uint64_t>(y));
    return (y >= 0) ? (*out < x) : (*out >= x);
}
bool SubOverflow(int64_t x, int64_t y, int64_t* out)
{
    *out = static_cast<int64_t>(static_cast<uint64_t>(x) - static_cast<uint64_t>(y));
    return (y >= 0) ? (*out > x) : (*out <= x);
}
bool MulOverflow(int64_t x, int64_t y, int64_t* out)
{
    *out = static_cast<int64_t>(static_cast<uint64_t>(x) * static_cast<uint64_t>(y));
    if (x == 0 || y == 0)
        return false;
    if ((x == -1 && y == std::numeric_limits<int64_t>::min()) ||
        (y == -1 && x == std::numeric_limits<int64_t>::min()))
        return true;
    return (*out / y) != x;
}

// Thrown at the first error. It never leaves this file.
struct CompileError {
    Error error;
};

// A struct that the script defines. In registers a struct is one slot for each of its fields, in the order of the
// declaration, and a field that is a struct or a matrix takes as many slots as that is.
struct StructInfo;

// The number of registers that a value of the type takes.
unsigned Slots(const TypeRef& type);

// The most registers that a struct can take when it is used as a value (a variable, a parameter, a result).
constexpr unsigned kMaxStructSlots = 32;

struct FieldInfo {
    std::string name;
    TypeRef type;
    SourceLoc loc;
    // the first slot of the field in the struct
    unsigned slot = 0;
    // where the field is in memory
    unsigned offset = 0;
    // The default value, a constant expression in the source, or nullptr (zero).
    const ast::Expr* default_value = nullptr;
};

struct StructInfo {
    std::string name;
    SourceLoc loc;
    std::string file;
    std::vector<FieldInfo> fields;
    // The slots of all the fields.
    unsigned slots = 0;
    // The size and the alignment in memory.
    unsigned size = 0;
    unsigned alignment = 1;
    // 0 not resolved yet, 1 being resolved (to find a struct that contains itself), 2 resolved
    int state = 0;
    const ast::StructDecl* decl = nullptr;

    const FieldInfo* FindField(const std::string& field) const
    {
        for (const auto& f : fields)
        {
            if (f.name == field)
                return &f;
        }
        return nullptr;
    }
};

unsigned Slots(const TypeRef& type)
{
    if (type.type == Type::Struct)
        return static_cast<const StructInfo*>(type.cls)->slots;
    // (an array is the address of the elements, in one register)
    return SlotCount(type.type);
}

// The largest array: the instructions have 16 bit fields for the count and the size of the elements.
constexpr unsigned kMaxArrayCount  = 0xffff;
constexpr unsigned kMaxArrayStride = 0xffff;

struct Local {
    std::string name;
    TypeRef type;
    uint16_t reg = 0;
    // loop variables cannot be assigned to
    bool read_only = false;
};

struct GlobalVar {
    std::string name;
    TypeRef type;
    uint32_t index = 0;
};

struct FunctionInfo {
    std::string name;
    std::vector<TypeRef> params;
    TypeRef ret;
    uint32_t index = 0;
    bool exported = false;
};

Signature MakeSignature(const std::vector<TypeRef>& params, const TypeRef& ret)
{
    Signature sig;
    for (const auto& param : params)
    {
        sig.params.push_back(param.type);
        sig.param_classes.push_back(param.type == Type::Object || param.type == Type::Enum ? param.cls : nullptr);
    }
    sig.ret       = ret.type;
    sig.ret_class = ret.type == Type::Object || ret.type == Type::Enum ? ret.cls : nullptr;
    return sig;
}

// An exported function of another script that this script can call.
struct ExportInfo {
    std::string name;
    std::vector<TypeRef> params;
    TypeRef ret;
};

// import('Module') as Alias
struct ImportInfo {
    std::string alias;
    std::string module;
    std::vector<ExportInfo> functions;
};

bool IsVector(Type type)
{ return type == Type::Vec2 || type == Type::Vec3 || type == Type::Vec4; }

unsigned VectorSize(Type type)
{
    switch (type)
    {
        case Type::Vec2: return 2;
        case Type::Vec3: return 3;
        case Type::Vec4: return 4;
        default: break;
    }
    return 0;
}

bool IsMatrix(Type type)
{ return IsMatrixType(type); }

// The type of the columns of a matrix.
Type ColumnType(Type type)
{
    switch (type)
    {
        case Type::Mat2: return Type::Vec2;
        case Type::Mat3: return Type::Vec3;
        default: break;
    }
    return Type::Vec4;
}

// The matrix of the columns that are the given vector type.
Type MatrixOfColumns(Type type)
{
    switch (type)
    {
        case Type::Vec2: return Type::Mat2;
        case Type::Vec3: return Type::Mat3;
        default: break;
    }
    return Type::Mat4;
}

// The instructions of the matrices come in blocks for the sizes 2, 3 and 4 with the same
// instructions in the same order. The instruction of the 2x2 matrix is given.
constexpr int kMatrixOps = 12;
static_assert(static_cast<int>(Op::M_ADD_3) - static_cast<int>(Op::M_ADD_2) == kMatrixOps);
static_assert(static_cast<int>(Op::M_ADD_4) - static_cast<int>(Op::M_ADD_3) == kMatrixOps);
static_assert(static_cast<int>(Op::M_COL_2) - static_cast<int>(Op::M_ADD_2) == kMatrixOps - 1);

Op MatrixOp(Op two, Type matrix)
{ return static_cast<Op>(static_cast<int>(two) + kMatrixOps * (static_cast<int>(SlotCount(matrix)) - 2)); }

enum class Fold {
    // the result is in the output
    Done,
    // the operation is a division by zero
    DivideByZero,
    // not an operation on scalars, the VM has to do it
    NotFoldable
};

// Evaluate a binary operation on two constants the way the VM would.
Fold FoldBinary(Op op, const Slot& a, const Slot& b, Slot* out)
{
    const auto ua = static_cast<uint32_t>(a.i);
    const auto ub = static_cast<uint32_t>(b.i);
    switch (op)
    {
        case Op::ADD_I: *out = MakeSlot(static_cast<int32_t>(ua + ub)); return Fold::Done;
        case Op::SUB_I: *out = MakeSlot(static_cast<int32_t>(ua - ub)); return Fold::Done;
        case Op::MUL_I: *out = MakeSlot(static_cast<int32_t>(ua * ub)); return Fold::Done;
        case Op::DIV_I:
            if (b.i == 0)
                return Fold::DivideByZero;
            *out = MakeSlot(b.i == -1 ? static_cast<int32_t>(0u - ua) : a.i / b.i);
            return Fold::Done;
        case Op::MOD_I:
            if (b.i == 0)
                return Fold::DivideByZero;
            *out = MakeSlot(b.i == -1 ? 0 : a.i % b.i);
            return Fold::Done;
        case Op::ADD_U: *out = MakeSlot(a.u + b.u); return Fold::Done;
        case Op::SUB_U: *out = MakeSlot(a.u - b.u); return Fold::Done;
        case Op::MUL_U: *out = MakeSlot(a.u * b.u); return Fold::Done;
        case Op::DIV_U:
            if (b.u == 0)
                return Fold::DivideByZero;
            *out = MakeSlot(a.u / b.u);
            return Fold::Done;
        case Op::MOD_U:
            if (b.u == 0)
                return Fold::DivideByZero;
            *out = MakeSlot(a.u % b.u);
            return Fold::Done;
        case Op::BAND: *out = MakeSlot(static_cast<int32_t>(ua & ub)); return Fold::Done;
        case Op::BOR:  *out = MakeSlot(static_cast<int32_t>(ua | ub)); return Fold::Done;
        case Op::BXOR: *out = MakeSlot(static_cast<int32_t>(ua ^ ub)); return Fold::Done;
        case Op::SHL_U: *out = MakeSlot(b.u >= 32u ? 0u : a.u << b.u); return Fold::Done;
        case Op::SHR_U: *out = MakeSlot(b.u >= 32u ? 0u : a.u >> b.u); return Fold::Done;
        case Op::ADD_D:  *out = MakeSlot(a.d + b.d); return Fold::Done;
        case Op::SUB_D:  *out = MakeSlot(a.d - b.d); return Fold::Done;
        case Op::MUL_D:  *out = MakeSlot(a.d * b.d); return Fold::Done;
        case Op::DIV_D:  *out = MakeSlot(a.d / b.d); return Fold::Done;
        case Op::FMOD_D: *out = MakeSlot(std::fmod(a.d, b.d)); return Fold::Done;
        case Op::EQ_D: *out = MakeSlot(a.d == b.d); return Fold::Done;
        case Op::NE_D: *out = MakeSlot(a.d != b.d); return Fold::Done;
        case Op::LT_D: *out = MakeSlot(a.d <  b.d); return Fold::Done;
        case Op::LE_D: *out = MakeSlot(a.d <= b.d); return Fold::Done;
        case Op::ADD_F:  *out = MakeSlot(a.f + b.f); return Fold::Done;
        case Op::SUB_F:  *out = MakeSlot(a.f - b.f); return Fold::Done;
        case Op::MUL_F:  *out = MakeSlot(a.f * b.f); return Fold::Done;
        case Op::DIV_F:  *out = MakeSlot(a.f / b.f); return Fold::Done;
        case Op::FMOD_F: *out = MakeSlot(std::fmod(a.f, b.f)); return Fold::Done;
        case Op::EQ_I: *out = MakeSlot(a.i == b.i); return Fold::Done;
        case Op::NE_I: *out = MakeSlot(a.i != b.i); return Fold::Done;
        case Op::LT_I: *out = MakeSlot(a.i <  b.i); return Fold::Done;
        case Op::LE_I: *out = MakeSlot(a.i <= b.i); return Fold::Done;
        case Op::LT_U: *out = MakeSlot(a.u <  b.u); return Fold::Done;
        case Op::LE_U: *out = MakeSlot(a.u <= b.u); return Fold::Done;
        case Op::EQ_F: *out = MakeSlot(a.f == b.f); return Fold::Done;
        case Op::NE_F: *out = MakeSlot(a.f != b.f); return Fold::Done;
        case Op::LT_F: *out = MakeSlot(a.f <  b.f); return Fold::Done;
        case Op::LE_F: *out = MakeSlot(a.f <= b.f); return Fold::Done;
        default: break;
    }
    return Fold::NotFoldable;
}

class Compiler
{
public:
    Compiler(const CompileOptions& options, Program& program)
      : mOptions(options)
      , mProgram(program)
      , mAsm(program)
    {
        static const Registry empty;
        mRegistry = options.registry ? options.registry : &empty;
        mSelf = options.self;
        if (mSelf)
        {
            mSelfClass = mRegistry->FindClass(mSelf->type_name);
            // the host must register the class that it describes
            ASSERT(mSelfClass);
        }
    }

    void Run(ast::Module& main)
    {
        // First combine the script with all the scripts it includes. The
        // included scripts come first, so their variables are initialized
        // before the variables of the scripts that use them.
        std::vector<ast::StmtPtr> variables;
        std::vector<std::string> variable_files;
        std::vector<ast::Function> functions;
        std::vector<ast::StructDecl> structs;
        Collect(main, "", variables, variable_files, functions, structs);

        // Then find the script's variables and the signatures of the functions
        // so that the functions can be called before they have been defined.
        DeclareStructs(structs);
        for (size_t i=0; i<variables.size(); ++i)
            DeclareVariable(*variables[i], variable_files[i]);
        for (const auto& fn : functions)
            DeclareFunction(fn);

        // Then the code. The functions are compiled in the order that they
        // were declared in so that the index in the program is known.
        for (const auto& fn : functions)
            CompileFunction(fn);
        CompileInitializer(variables, variable_files);

        mProgram.num_globals = mNumGlobalSlots;
        mProgram.registry    = mRegistry;
        mProgram.name        = mOptions.name;
    }
private:
    // --- errors ---
    [[noreturn]]
    void Fail(SourceLoc loc, std::string message) const
    {
        throw CompileError{Error{std::move(message), loc, mFile}};
    }

    std::string Describe(const TypeRef& type) const
    {
        if (IsSelf(type))
            return "Self";
        if (type.type == Type::Object)
        {
            if (IsNil(type))
                return "nil";
            if (const auto* name = mRegistry->ClassName(type.cls))
                return *name;
            return "object";
        }
        if (type.type == Type::Struct)
            return static_cast<const StructInfo*>(type.cls)->name;
        if (type.type == Type::Array)
        {
            const auto& info = *static_cast<const ArrayInfo*>(type.cls);
            return "array<" + Describe(info.element) + ", " + std::to_string(info.count) + ">";
        }
        if (type.type == Type::Enum)
        {
            const auto* desc = mRegistry->GetEnum(type.cls);
            return desc ? desc->name : "enum";
        }
        if (type.type == Type::Vector)
            return "vector<" + Describe(static_cast<const VectorInfo*>(type.cls)->element) + ">";
        if (type.type == Type::Dict)
        {
            const auto& info = *static_cast<const DictInfo*>(type.cls);
            return "dict<" + Describe(info.key) + ", " + Describe(info.value) + ">";
        }
        return TypeName(type.type);
    }

    static bool IsContainer(const TypeRef& type)
    { return type.type == Type::Array || type.type == Type::Vector || type.type == Type::Dict; }

    // The type of the elements of an array or a vector, or of the values of a dict.
    TypeRef ElementOf(const TypeRef& type) const
    {
        if (type.type == Type::Dict)
            return static_cast<const DictInfo*>(type.cls)->value;
        if (type.type == Type::Vector)
            return static_cast<const VectorInfo*>(type.cls)->element;
        return static_cast<const ArrayInfo*>(type.cls)->element;
    }

    // The type of the elements that a container is made of, from the type that is written.
    TypeRef ResolveElementType(const ast::TypeSpec& spec, const std::string& noun)
    {
        const auto element = ResolveType(*spec.element);
        switch (element.type)
        {
            case Type::Bool: case Type::Int: case Type::Unsigned: case Type::Float: case Type::Double:
            case Type::Vec2: case Type::Vec3: case Type::Vec4: case Type::Mat2: case Type::Mat3: case Type::Mat4:
            case Type::String: case Type::Struct: case Type::Enum:
                break;
            case Type::Array:
                Fail(spec.element->loc, noun + " of arrays is not supported yet");
            case Type::Vector:
                Fail(spec.element->loc, noun + " of vectors is not supported yet");
            case Type::Dict:
                Fail(spec.element->loc, noun + " of dicts is not supported yet");
            default:
                Fail(spec.element->loc, noun + " cannot hold " + Describe(element));
        }
        const auto layout = LayoutOf(element);
        if (layout.size > kMaxArrayStride)
            Fail(spec.element->loc, "the elements are too large, " + Describe(element) + " takes " + std::to_string(layout.size) + " bytes");
        return element;
    }

    // The type of the value nil, an object that isn't there.
    static bool IsNil(const TypeRef& type)
    { return type.type == Type::Object && type.cls == nullptr; }

    // The description of the class of an object type. Null for nil. The
    // type of the script's own object is the host's class.
    // (the class of the type FooRef is Foo)
    const ClassDesc* ClassOfType(const TypeRef& type) const
    {
        if (type.type != Type::Object || IsNil(type))
            return nullptr;
        return mRegistry->GetClass(mRegistry->BaseClass(HostClassOf(type)));
    }

    // Is the type a reference to an object (FooRef)? The script's own object is one that is always there.
    bool IsRefType(const TypeRef& type) const
    {
        if (type.type != Type::Object || IsNil(type))
            return false;
        if (IsSelf(type))
            return true;
        const auto* cls = mRegistry->GetClass(type.cls);
        return cls && cls->kind == Kind::Ref;
    }

    // Is the type the reference to the objects of a scoped class (Usage::Scoped)? They are only valid in the function.
    bool IsScoped(const TypeRef& type) const
    {
        const auto* cls = ClassOfType(type);
        return cls && IsRefType(type) && Has(cls->usage, Usage::Scoped);
    }

    // A method or a field of a reference needs the object to be there. The script's own
    // object is always there.
    bool NeedsNilCheck(const TypeRef& type) const
    {
        return !IsSelf(type) && IsRefType(type);
    }

    // --- the object that the script runs for ---
    const void* SelfTag() const
    { return &mSelfTagStorage; }

    bool IsSelf(const TypeRef& type) const
    { return mSelf && type.type == Type::Object && type.cls == SelfTag(); }

    TypeRef SelfType() const
    { return TypeRef{Type::Object, SelfTag()}; }

    // The type can be used where the other is expected.
    bool Assignable(const TypeRef& from, const TypeRef& to) const
    {
        if (from == to)
            return true;
        // nil is an object that isn't there. The objects that the script makes
        // are always there.
        if (IsNil(from) && to.type == Type::Object && !IsNil(to))
            return IsRefType(to);
        // a reference to a class can be used where a reference to a class above it is wanted (the script's object is a
        // reference to the host's type)
        return to.type == Type::Object && !IsNil(to) && !IsSelf(to) && IsRefType(to) && from.type == Type::Object &&
               !IsNil(from) && IsRefType(from) && mRegistry->IsA(HostClassOf(from), to.cls);
    }

    // The argument can be given to the parameter of a native. In addition to what can be assigned a native
    // that takes a value (a const Foo& or a Foo) can be given a reference to a Foo too. Nothing else is
    // converted: a reference only takes a reference.
    bool ArgFits(const TypeRef& from, const TypeRef& to) const
    {
        if (Assignable(from, to))
            return true;
        if (to.type != Type::Object || IsNil(to) || IsRefType(to) || !IsRefType(from) || IsNil(from))
            return false;
        return mRegistry->BaseClass(HostClassOf(from)) == mRegistry->BaseClass(to.cls);
    }

    // The name of the host's class of the object.
    const std::string* ClassNameOf(const TypeRef& type) const
    {
        if (IsSelf(type))
            return &mSelf->type_name;
        return mRegistry->ClassName(mRegistry->BaseClass(type.cls));
    }

    const void* HostClassOf(const TypeRef& type) const
    { return IsSelf(type) ? mSelfClass : type.cls; }

    // --- combining the scripts ---
    void Collect(ast::Module& module, const std::string& file,
                 std::vector<ast::StmtPtr>& variables, std::vector<std::string>& variable_files,
                 std::vector<ast::Function>& functions, std::vector<ast::StructDecl>& structs)
    {
        mFile = file;
        for (const auto& include : module.includes)
        {
            if (std::find(mIncludeStack.begin(), mIncludeStack.end(), include.path) != mIncludeStack.end())
            {
                mFile = file;
                Fail(include.loc, "circular include of '" + include.path + "'");
            }
            if (mIncluded.count(include.path))
                continue;
            std::string source;
            if (!mOptions.loader || !mOptions.loader(include.path, &source))
            {
                mFile = file;
                Fail(include.loc, "cannot load the script '" + include.path + "'");
            }
            ast::Module included;
            Error error;
            if (!Parse(source, &included, &error))
            {
                error.file = include.path;
                throw CompileError{error};
            }
            mIncluded.insert(include.path);
            mIncludeStack.push_back(include.path);
            Collect(included, include.path, variables, variable_files, functions, structs);
            mIncludeStack.pop_back();
            mFile = file;
        }
        for (const auto& import : module.imports)
            ResolveImport(import, file);
        for (auto& decl : module.structs)
        {
            decl.file = file;
            structs.push_back(std::move(decl));
        }
        for (auto& var : module.variables)
        {
            variables.push_back(std::move(var));
            variable_files.push_back(file);
        }
        for (auto& fn : module.functions)
        {
            fn.file = file;
            functions.push_back(std::move(fn));
        }
    }

    // --- imports ---
    const ImportInfo* FindImport(const std::string& name) const
    {
        for (const auto& import : mImports)
        {
            if (import.alias == name)
                return &import;
        }
        return nullptr;
    }

    static bool IsIdentifier(const std::string& text)
    {
        if (text.empty() || std::isdigit(static_cast<unsigned char>(text[0])))
            return false;
        for (const char c : text)
        {
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
                return false;
        }
        return true;
    }

    // Find out what the exported functions of the other script are. Only the
    // declarations are read, the other script is not compiled, so the scripts
    // can import each other.
    void ResolveImport(const ast::Import& import, const std::string& file)
    {
        mFile = file;
        const auto alias = import.alias.empty() ? import.module : import.alias;
        const auto loc   = import.alias.empty() ? import.loc : import.alias_loc;
        if (!IsIdentifier(alias))
            Fail(import.loc, "the script '" + import.module + "' cannot be called by that name, write import('" +
                 import.module + "') as Name");
        if (mRegistry->IsLibrary(alias))
            Fail(loc, "'" + alias + "' is the name of a library and cannot be used as a name");
        if (mRegistry->FindClass(alias))
            Fail(loc, "'" + alias + "' is the name of a type and cannot be used as a name");
        uint32_t host = 0;
        if (mRegistry->FindGlobal(alias, &host))
            Fail(loc, "'" + alias + "' is the name of an object of the host and cannot be used as a name");
        if (FindImport(alias))
            Fail(loc, "'" + alias + "' is already the name of an imported script");
        for (const auto& other : mImports)
        {
            if (other.module == import.module)
                Fail(import.loc, "the script '" + import.module + "' has already been imported as '" + other.alias + "'");
        }

        std::string source;
        if (!mOptions.import_loader || !mOptions.import_loader(import.module, &source))
            Fail(import.loc, "cannot load the script of '" + import.module + "' to import it");
        ast::Module other;
        Error error;
        if (!Parse(source, &other, &error))
        {
            error.file = import.module;
            throw CompileError{error};
        }

        ImportInfo info;
        info.alias  = alias;
        info.module = import.module;
        // the errors in the declarations are in the other script
        mFile = import.module;
        for (const auto& fn : other.functions)
        {
            if (!fn.exported)
                continue;
            const auto self_check = [&](const ast::TypeSpec& spec) {
                if (!spec.builtin && spec.name == "Self")
                    Fail(spec.loc, "an exported function cannot use Self, use the type of the host");
            };
            ExportInfo exported;
            exported.name = fn.name;
            for (const auto& param : fn.params)
            {
                self_check(param.type);
                exported.params.push_back(ResolveType(param.type));
            }
            self_check(fn.ret);
            exported.ret = ResolveType(fn.ret);
            info.functions.push_back(std::move(exported));
        }
        mFile = file;
        mImports.push_back(std::move(info));
    }

    // The index of the imported function in the program's externals.
    uint32_t ExternalIndex(const ImportInfo& import, const ExportInfo& fn)
    {
        for (size_t i=0; i<mProgram.externals.size(); ++i)
        {
            if (mProgram.externals[i].module == import.module && mProgram.externals[i].function == fn.name)
                return static_cast<uint32_t>(i);
        }
        if (mProgram.externals.size() >= 0xffff)
            Fail(mLoc, "too many imported functions");
        External external;
        external.module    = import.module;
        external.function  = fn.name;
        external.signature = MakeSignature(fn.params, fn.ret);
        mProgram.externals.push_back(std::move(external));
        return static_cast<uint32_t>(mProgram.externals.size() - 1);
    }

    // Alias.Function(...)
    Value EvalImportCall(const ast::Expr& call, const ImportInfo& import, const std::string& name, int hint)
    {
        const ExportInfo* fn = nullptr;
        for (const auto& candidate : import.functions)
        {
            if (candidate.name == name)
                fn = &candidate;
        }
        if (!fn)
            Fail(CallLoc(call), "'" + name + "' is not an exported function of '" + import.module + "'");
        if (mInInitializer)
            Fail(CallLoc(call), "an imported function cannot be called when the variables of the script are initialized");
        const auto qualified = import.alias + "." + name;
        ExpectArgCount(call, qualified, fn->params.size());
        const auto index = ExternalIndex(import, *fn);

        const auto base = mNextReg;
        for (size_t i=0; i<fn->params.size(); ++i)
        {
            mNextReg = static_cast<uint16_t>(base + i);
            const auto got = EvalToValue(*call.operands[i+1], static_cast<uint16_t>(base + i), &fn->params[i]);
            ExpectType(call.operands[i+1]->loc, got, fn->params[i], "argument " + std::to_string(i+1) + " of '" + qualified + "'");
            mNextReg = static_cast<uint16_t>(base + i + 1);
            NoteReg(mNextReg);
        }
        mLoc = call.loc;
        NoteReg(base + std::max<size_t>(fn->params.size(), 1));
        mAsm.Emit(Op::CALL_EXT, base, index);
        return CallResult(fn->ret, base, hint);
    }

    // --- structs ---
    StructInfo* FindStruct(const std::string& name) const
    {
        for (const auto& info : mStructs)
        {
            if (info->name == name)
                return info.get();
        }
        return nullptr;
    }

    // Find the structs first, so that they can use each other in any order, then work out the fields.
    void DeclareStructs(const std::vector<ast::StructDecl>& decls)
    {
        for (const auto& decl : decls)
        {
            mFile = decl.file;
            if (FindStruct(decl.name))
                Fail(decl.loc, "'" + decl.name + "' is already the name of a struct");
            CheckNewName(decl.loc, decl.name);
            auto info = std::make_unique<StructInfo>();
            info->name = decl.name;
            info->loc  = decl.loc;
            info->file = decl.file;
            info->decl = &decl;
            mStructs.push_back(std::move(info));
        }
        for (const auto& info : mStructs)
            ResolveStruct(*info);

        // what the VM and the host can see of them
        for (const auto& info : mStructs)
        {
            StructType type;
            type.name      = info->name;
            type.slots     = info->slots;
            type.size      = info->size;
            type.alignment = info->alignment;
            for (const auto& field : info->fields)
            {
                StructType::Field f;
                f.name   = field.name;
                f.type   = field.type.type;
                f.slot   = field.slot;
                f.offset = field.offset;
                if (field.type.type == Type::Struct)
                {
                    for (size_t i=0; i<mStructs.size(); ++i)
                    {
                        if (mStructs[i].get() == field.type.cls)
                            f.struct_index = static_cast<uint32_t>(i);
                    }
                }
                type.fields.push_back(std::move(f));
            }
            mProgram.structs.push_back(std::move(type));
        }
    }

    void ResolveStruct(StructInfo& info)
    {
        if (info.state == 2)
            return;
        const auto file = mFile;
        mFile = info.file;
        if (info.state == 1)
            Fail(info.loc, "the struct '" + info.name + "' contains itself");
        info.state = 1;
        if (info.decl->fields.empty())
            Fail(info.loc, "the struct '" + info.name + "' has no fields");
        unsigned end = 0;
        for (const auto& field : info.decl->fields)
        {
            mFile = info.file;
            if (info.FindField(field.name))
                Fail(field.loc, "the field '" + field.name + "' is declared twice in '" + info.name + "'");
            FieldInfo f;
            f.name = field.name;
            f.loc  = field.loc;
            f.type = ResolveType(field.type);
            mFile = info.file;
            if (f.type.type == Type::Void)
                Fail(field.type.loc, "a field needs a type");
            if (f.type.type == Type::Object)
                Fail(field.type.loc, "the field '" + field.name + "' cannot hold " + Describe(f.type) +
                     ", a struct holds values (an object belongs to the engine and is only valid for the call)");
            if (f.type.type == Type::Array)
                Fail(field.type.loc, "the field '" + field.name + "' cannot be an array, a struct has values (use a variable of its own)");
            if (f.type.type == Type::Vector)
                Fail(field.type.loc, "the field '" + field.name + "' cannot be a vector, a struct has values (use a variable of its own)");
            if (f.type.type == Type::Dict)
                Fail(field.type.loc, "the field '" + field.name + "' cannot be a dict, a struct has values (use a variable of its own)");
            if (field.default_value && f.type.type == Type::Struct)
                Fail(field.loc, "the field '" + field.name + "' is a struct, it has the defaults of the struct and cannot have a value of its own");
            f.slot = info.slots;
            info.slots += Slots(f.type);
            // the place in memory: the next multiple of the alignment of the field
            MemoryLayout layout;
            if (f.type.type == Type::Struct)
            {
                const auto* inner = static_cast<const StructInfo*>(f.type.cls);
                layout.size = inner->size;
                layout.alignment = inner->alignment;
            }
            else layout = MemoryLayoutOf(f.type.type);
            end = (end + layout.alignment - 1) / layout.alignment * layout.alignment;
            f.offset = end;
            end += layout.size;
            info.alignment = std::max(info.alignment, layout.alignment);
            f.default_value = field.default_value.get();
            info.fields.push_back(std::move(f));
        }
        info.size  = (end + info.alignment - 1) / info.alignment * info.alignment;
        info.state = 2;
        mFile = file;
    }

    // A struct is made of registers and a function has only so many of them.
    void CheckValueType(SourceLoc loc, const TypeRef& type)
    {
        if (type.type == Type::Struct && Slots(type) > kMaxStructSlots)
            Fail(loc, "the struct '" + Describe(type) + "' takes " + std::to_string(Slots(type)) +
                 " slots as a value, the most is " + std::to_string(kMaxStructSlots));
    }

    std::string NoFieldMessage(const StructInfo& info, const std::string& name) const
    {
        std::string message = "the struct '" + info.name + "' has no field '" + name + "'";
        if (!info.fields.empty())
        {
            message += " (the fields are: ";
            for (size_t i=0; i<info.fields.size(); ++i)
                message += (i ? ", " : "") + info.fields[i].name;
            message += ")";
        }
        return message;
    }

    // The value of the default of a field. It is a constant, it is found when it is first needed, in the
    // code of a function.
    const Value& FieldDefault(const StructInfo& info, const FieldInfo& field)
    {
        const auto it = mDefaults.find(&field);
        if (it != mDefaults.end())
            return it->second;
        const auto file = mFile;
        const auto loc  = mLoc;
        mFile = info.file;
        mLoc  = field.default_value->loc;
        auto value = Eval(*field.default_value);
        Adapt(value, field.type, field.default_value->loc);
        if (!value.is_const)
            Fail(field.default_value->loc, "the default value of '" + field.name + "' must be a constant");
        ExpectType(field.default_value->loc, value.type, field.type, "the default value of '" + field.name + "'");
        mFile = file;
        mLoc  = loc;
        return mDefaults.emplace(&field, value).first->second;
    }

    // Find the mistakes in the defaults of all the structs. In the code of a function.
    void CheckStructDefaults()
    {
        if (mDefaultsChecked)
            return;
        mDefaultsChecked = true;
        for (const auto& info : mStructs)
        {
            for (const auto& field : info->fields)
            {
                if (field.default_value)
                    FieldDefault(*info, field);
            }
        }
    }

    // Does a new value of the type start with something else than zero?
    bool HasDefaults(const TypeRef& type) const
    {
        if (type.type == Type::Array)
            return HasDefaults(static_cast<const ArrayInfo*>(type.cls)->element);
        if (type.type != Type::Struct)
            return false;
        for (const auto& field : static_cast<const StructInfo*>(type.cls)->fields)
        {
            if (field.default_value || HasDefaults(field.type))
                return true;
        }
        return false;
    }

    // Put the starting value of the type in the registers: zero, and the defaults of the structs.
    void EmitDefaultValue(const TypeRef& type, uint16_t reg)
    {
        if (IsContainer(type))
        {
            EmitNewContainer(reg, type, true);
            return;
        }
        if (type.type == Type::Struct)
        {
            const auto* info = static_cast<const StructInfo*>(type.cls);
            NoteReg(reg + info->slots);
            for (const auto& field : info->fields)
            {
                if (field.default_value)
                    LoadConst(static_cast<uint16_t>(reg + field.slot), FieldDefault(*info, field));
                else EmitDefaultValue(field.type, static_cast<uint16_t>(reg + field.slot));
            }
            return;
        }
        // all the lanes are zero so the same constant works for every type
        Slot zero;
        ZeroSlot(zero);
        NoteReg(reg + Slots(type));
        for (unsigned i=0; i<Slots(type); ++i)
            mAsm.Emit(Op::LOADK, reg + i, Constant(zero));
    }

    // --- arrays ---
    // The bytes of a value of the type in the memory form, the starting value: the defaults of the fields.
    void WriteDefaultBytes(const StructInfo& info, char* dst)
    {
        for (const auto& field : info.fields)
        {
            if (field.default_value)
            {
                const auto& value = FieldDefault(info, field);
                const auto& slot = value.constant;
                char* at = dst + field.offset;
                switch (field.type.type)
                {
                    case Type::Bool:     *at = slot.i != 0 ? 1 : 0; break;
                    case Type::Int:
                    case Type::Unsigned:
                    case Type::Enum:
                    case Type::Float:    std::memcpy(at, &slot.u, 4); break;
                    case Type::Double:   std::memcpy(at, &slot.d, 8); break;
                    case Type::Vec2:     std::memcpy(at, slot.v, 8);  break;
                    case Type::Vec3:     std::memcpy(at, slot.v, 12); break;
                    case Type::Vec4:     std::memcpy(at, slot.v, 16); break;
                    case Type::String:   std::memcpy(at, &slot.s, sizeof(StringRef)); break;
                    default: break;
                }
            }
            else if (field.type.type == Type::Struct)
                WriteDefaultBytes(*static_cast<const StructInfo*>(field.type.cls), dst + field.offset);
        }
    }

    // The block of bytes with the starting value of an element (a struct that has defaults).
    uint32_t DefaultBlob(const StructInfo& info)
    {
        const auto it = mBlobs.find(&info);
        if (it != mBlobs.end())
            return it->second;
        std::vector<char> bytes(info.size, 0);
        WriteDefaultBytes(info, bytes.data());
        mProgram.blobs.push_back(std::move(bytes));
        const auto index = static_cast<uint32_t>(mProgram.blobs.size() - 1);
        if (index > 0xffff)
            Fail(mLoc, "too many structs with default values in arrays");
        mBlobs.emplace(&info, index);
        return index;
    }

    // Call an intrinsic (see intrinsic.h). The arguments are put in registers that are not in use, one after the
    // other, and the result is in the register dest (-1: the intrinsic has no result). The registers that are
    // in use are not changed.
    void EmitIntrinsic(Intrinsic id, int dest, std::initializer_list<IArg> args)
    {
        unsigned top = mNextReg;
        for (const auto& arg : args)
        {
            if (!arg.imm)
                top = std::max<unsigned>(top, static_cast<unsigned>(arg.value) + 1u);
        }
        if (dest >= 0)
            top = std::max<unsigned>(top, static_cast<unsigned>(dest) + 1u);
        const auto window = static_cast<uint16_t>(top);
        NoteReg(window + kMaxIntrinsicArgs + 1u);
        unsigned i = 0;
        for (const auto& arg : args)
        {
            const auto reg = static_cast<uint16_t>(window + i++);
            if (arg.imm)
                mAsm.EmitImm(Op::LOADI, reg, arg.value);
            else mAsm.Emit(Op::MOV, reg, static_cast<uint16_t>(arg.value));
        }
        mAsm.Emit(Op::CALL_INTRINSIC, dest >= 0 ? static_cast<unsigned>(dest) : window, static_cast<unsigned>(id), window);
    }

    // The elements start with the defaults of the struct, when they have any (the rest is zero).
    void EmitFillArray(uint16_t array, const ArrayInfo& info)
    {
        if (!HasDefaults(info.element))
            return;
        EmitIntrinsic(Intrinsic::ArrayFill, -1, {IArg::R(array), IArg::I(DefaultBlob(*static_cast<const StructInfo*>(info.element.cls)))});
    }

    // Where the strings are in a value of the type in memory (the offsets from its start).
    void CollectStrings(const TypeRef& type, unsigned base, std::vector<uint32_t>& offsets) const
    {
        if (type.type == Type::String)
            offsets.push_back(base);
        else if (type.type == Type::Struct)
        {
            for (const auto& field : static_cast<const StructInfo*>(type.cls)->fields)
                CollectStrings(field.type, base + field.offset, offsets);
        }
    }

    // The number of the layout of the strings in the elements of a container (0: there are none).
    uint32_t StringLayout(const TypeRef& container)
    {
        std::vector<uint32_t> offsets;
        if (container.type == Type::Dict)
        {
            const auto& info = *static_cast<const DictInfo*>(container.cls);
            CollectStrings(info.key, 0, offsets);
            CollectStrings(info.value, info.value_offset, offsets);
        }
        else CollectStrings(ElementOf(container), 0, offsets);
        if (offsets.empty())
            return 0;
        for (size_t i=0; i<mProgram.string_layouts.size(); ++i)
        {
            if (mProgram.string_layouts[i] == offsets)
                return static_cast<uint32_t>(i + 1);
        }
        mProgram.string_layouts.push_back(std::move(offsets));
        return static_cast<uint32_t>(mProgram.string_layouts.size());
    }

    // The container that was just made has strings in its elements: it has to know where.
    void EmitSetStrings(uint16_t reg, const TypeRef& container)
    {
        const auto layout = StringLayout(container);
        if (layout)
            EmitIntrinsic(container.type == Type::Array ? Intrinsic::ArraySetStrings : Intrinsic::VectorSetStrings,
                          -1, {IArg::R(reg), IArg::I(static_cast<int32_t>(layout))});
    }

    // A new array, in memory of the call, in the register.
    void EmitNewArray(uint16_t reg, const ArrayInfo& info, bool defaults)
    {
        NoteReg(reg + 1u);
        mAsm.Emit(Op::ARR_NEW, reg, info.count, info.stride);
        EmitSetStrings(reg, TypeRef{Type::Array, &info});
        if (defaults)
            EmitFillArray(reg, info);
    }

    // A new array or vector, in memory of the call, in the register.
    void EmitNewContainer(uint16_t reg, const TypeRef& type, bool defaults)
    {
        if (type.type == Type::Array)
        {
            EmitNewArray(reg, *static_cast<const ArrayInfo*>(type.cls), defaults);
            return;
        }
        NoteReg(reg + 1u);
        if (type.type == Type::Dict)
        {
            const auto& info = *static_cast<const DictInfo*>(type.cls);
            mAsm.Emit(Op::DICT_NEW, reg, info.stride | (info.key_kind << kDictStrideBits), info.value_offset);
        }
        else mAsm.Emit(Op::VEC_NEW, reg, static_cast<const VectorInfo*>(type.cls)->stride, 0);
        EmitSetStrings(reg, type);
    }

    // The value of a type from the memory form, the address is in a register.
    void EmitLoadMem(const TypeRef& type, uint16_t dest, uint16_t addr, unsigned offset)
    {
        if (offset > 0xffff)
            Fail(mLoc, "the array element is too large");
        NoteReg(dest + Slots(type));
        switch (type.type)
        {
            case Type::Bool:     mAsm.Emit(Op::LD8,  dest, addr, offset); return;
            case Type::Int:
            case Type::Unsigned:
            case Type::Enum:
            case Type::Float:    mAsm.Emit(Op::LD32, dest, addr, offset); return;
            case Type::Double:   mAsm.Emit(Op::LD64, dest, addr, offset); return;
            case Type::String:   mAsm.Emit(Op::LD_S, dest, addr, offset); return;
            case Type::Vec2:     mAsm.Emit(Op::LDV2, dest, addr, offset); return;
            case Type::Vec3:     mAsm.Emit(Op::LDV3, dest, addr, offset); return;
            case Type::Vec4:     mAsm.Emit(Op::LDV4, dest, addr, offset); return;
            case Type::Mat2:     mAsm.Emit(Op::LDM2, dest, addr, offset); return;
            case Type::Mat3:     mAsm.Emit(Op::LDM3, dest, addr, offset); return;
            case Type::Mat4:     mAsm.Emit(Op::LDM4, dest, addr, offset); return;
            case Type::Struct:
                for (const auto& field : static_cast<const StructInfo*>(type.cls)->fields)
                    EmitLoadMem(field.type, static_cast<uint16_t>(dest + field.slot), addr, offset + field.offset);
                return;
            default:
                break;
        }
        BUG("A value of this type is not in an array.");
    }

    void EmitStoreMem(const TypeRef& type, uint16_t addr, unsigned offset, uint16_t src, const Owner& owner)
    {
        if (offset > 0xffff)
            Fail(mLoc, "the array element is too large");
        switch (type.type)
        {
            case Type::Bool:     mAsm.Emit(Op::ST8,  addr, src, offset); return;
            case Type::Int:
            case Type::Unsigned:
            case Type::Enum:
            case Type::Float:    mAsm.Emit(Op::ST32, addr, src, offset); return;
            case Type::Double:   mAsm.Emit(Op::ST64, addr, src, offset); return;
            case Type::Vec2:     mAsm.Emit(Op::STV2, addr, src, offset); return;
            case Type::Vec3:     mAsm.Emit(Op::STV3, addr, src, offset); return;
            case Type::Vec4:     mAsm.Emit(Op::STV4, addr, src, offset); return;
            case Type::Mat2:     mAsm.Emit(Op::STM2, addr, src, offset); return;
            case Type::Mat3:     mAsm.Emit(Op::STM3, addr, src, offset); return;
            case Type::Mat4:     mAsm.Emit(Op::STM4, addr, src, offset); return;
            case Type::String:
                ASSERT(owner.reg >= 0);
                EmitIntrinsic(owner.array ? Intrinsic::ArrayStoreString : Intrinsic::VectorStoreString, -1,
                              {IArg::R(addr), IArg::R(static_cast<uint16_t>(owner.reg)), IArg::I(static_cast<int32_t>(offset)), IArg::R(src)});
                return;
            case Type::Struct:
                for (const auto& field : static_cast<const StructInfo*>(type.cls)->fields)
                    EmitStoreMem(field.type, addr, offset + field.offset, static_cast<uint16_t>(src + field.slot), owner);
                return;
            default:
                break;
        }
        BUG("A value of this type is not in an array.");
    }

    // The address of the value of the key, the entry is made if it is not there. A string key is stored by an
    // intrinsic (a dict that is a script variable keeps a copy of the text).
    void EmitDictSet(uint16_t dest, uint16_t dict, uint16_t key, bool string_key)
    {
        if (string_key)
            EmitIntrinsic(Intrinsic::DictSetString, dest, {IArg::R(dict), IArg::R(key)});
        else mAsm.Emit(Op::DICT_SET, dest, dict, key);
    }

    // The address of the element. A store of a whole value to a dict makes the entry if it is not there, otherwise
    // the key must be there.
    void ResolvePath(MemPath& path, bool store = false)
    {
        if (!path.pending)
            return;
        path.reg = Alloc();
        if (path.dict && store && path.whole)
            EmitDictSet(path.reg, path.vec, path.index, path.string_key);
        else if (path.dict)
            mAsm.Emit(Op::DICT_GET, path.reg, path.vec, path.index);
        else mAsm.Emit(Op::VEC_IDX, path.reg, path.vec, path.index);
        path.pending = false;
    }

    // The place of the element i of an array in a register, when i is known.
    MemPath ElementAt(uint16_t array, const ArrayInfo& info, unsigned i)
    {
        MemPath path;
        path.type  = info.element;
        path.owner = Owner{array, true};
        // the element is at a fixed distance from the header, if the distance fits in the instruction
        if (kArrayHeaderSize + (static_cast<uint64_t>(i) + 1) * info.stride <= 0xffff)
        {
            path.reg    = array;
            path.offset = kArrayHeaderSize + i * info.stride;
            return path;
        }
        const auto index = Alloc();
        mAsm.EmitImm(Op::LOADI, index, static_cast<int32_t>(i));
        path.reg = Alloc();
        mAsm.Emit(Op::ARR_IDX, path.reg, array, index);
        return path;
    }

    // Is the expression an element of an array, or something in it: a[i], a[i].field, a[i].v.x ?
    static bool IsElementPath(const ast::Expr& expr)
    {
        if (expr.kind == ast::ExprKind::Index)
            return true;
        return expr.kind == ast::ExprKind::Field && IsElementPath(*expr.operands[0]);
    }

    // The place of an element of an array, or of a field in it, the address is worked out. Nothing is
    // loaded: the same place is used to read and to write.
    MemPath ElementPath(const ast::Expr& expr)
    {
        mLoc = expr.loc;
        if (expr.kind == ast::ExprKind::Field)
        {
            auto path = ElementPath(*expr.operands[0]);
            mLoc = expr.loc;
            path.whole = false;
            if (path.type.type == Type::Struct)
            {
                const auto* info = static_cast<const StructInfo*>(path.type.cls);
                const auto* field = info->FindField(expr.text);
                if (!field)
                    Fail(expr.loc, NoFieldMessage(*info, expr.text));
                path.offset += field->offset;
                path.type    = field->type;
                return path;
            }
            if (IsVector(path.type.type))
            {
                // a component of a vector is a float, the components are one after the other in memory
                path.offset += 4 * Lane(expr.loc, path.type.type, expr.text);
                path.type    = TypeRef{Type::Float, nullptr};
                return path;
            }
            Fail(expr.loc, "the type '" + Describe(path.type) + "' has no field '" + expr.text + "'");
        }
        ASSERT(expr.kind == ast::ExprKind::Index);
        auto array = Eval(*expr.operands[0]);
        if (!IsContainer(array.type))
            Fail(expr.loc, "only an array, a vector or a dict can be indexed, not " + Describe(array.type));
        const bool is_vector = array.type.type == Type::Vector;
        const bool is_dict   = array.type.type == Type::Dict;
        const auto array_reg = Reg(array);
        // the index is a number, the key of a dict is what the dict has for keys
        const TypeRef index_type = is_dict ? static_cast<const DictInfo*>(array.type.cls)->key : TypeRef{Type::Unsigned, nullptr};
        auto index = Eval(*expr.operands[1]);
        Adapt(index, index_type, expr.operands[1]->loc);
        ExpectType(expr.operands[1]->loc, index.type, index_type,
                   is_dict ? "the key of the dict" : is_vector ? "the index of the vector" : "the index of the array");
        mLoc = expr.loc;
        if (is_dict)
        {
            MemPath path;
            path.type    = ElementOf(array.type);
            path.pending = true;
            path.dict    = true;
            path.string_key = static_cast<const DictInfo*>(array.type.cls)->key.type == Type::String;
            path.vec     = array_reg;
            path.index   = Reg(index);
            path.owner   = Owner{array_reg, false};
            return path;
        }
        if (is_vector)
        {
            MemPath path;
            path.type    = ElementOf(array.type);
            path.pending = true;
            path.vec     = array_reg;
            path.index   = Reg(index);
            path.owner   = Owner{array_reg, false};
            return path;
        }
        const auto& info = *static_cast<const ArrayInfo*>(array.type.cls);
        if (index.is_const)
        {
            const auto i = index.constant.u;
            if (i >= info.count)
                Fail(expr.operands[1]->loc, "the index " + std::to_string(i) + " is out of range, the array has " +
                     std::to_string(info.count) + " elements");
            return ElementAt(array_reg, info, i);
        }
        MemPath path;
        path.type  = info.element;
        path.owner = Owner{array_reg, true};
        path.reg   = Alloc();
        mAsm.Emit(Op::ARR_IDX, path.reg, array_reg, Reg(index));
        return path;
    }

    // a[i], a[i].field : the value is loaded from the memory of the array.
    Value EvalElement(const ast::Expr& expr, int hint, const TypeRef* wanted = nullptr)
    {
        PropertyElement element;
        if (MatchPropertyElement(expr, &element))
            return EvalPropertyElement(expr, element, hint);
        ObjectElement object_element;
        if (MatchObjectElement(expr, &object_element))
        {
            const auto mark = mNextReg;
            auto object = Eval(*object_element.object);
            return EvalObjectProperty(expr.loc, object, object_element.field->text, object_element.index, wanted, hint, mark);
        }
        const auto mark = mNextReg;
        auto path = ElementPath(expr);
        ResolvePath(path);
        return LoadElement(path, hint, mark);
    }

    // The value at the place, in registers. The registers of a value that has several are not the ones
    // of the address: it is loaded above them and moved.
    Value LoadElement(const MemPath& path, int hint, uint16_t mark)
    {
        const auto width = Slots(path.type);
        if (width == 1)
        {
            const auto dest = FinishDest(hint, mark);
            EmitLoadMem(path.type, dest, path.reg, path.offset);
            return InReg(path.type, dest);
        }
        const auto window = static_cast<uint16_t>(std::max<unsigned>(mNextReg, path.reg + 1u));
        NoteReg(window + width);
        EmitLoadMem(path.type, window, path.reg, path.offset);
        const auto dest = FinishDestN(hint, mark, width);
        EmitMoveN(dest, window, width);
        return InReg(path.type, dest);
    }

    // a[i] = value, a[i].field = value
    void CompileAssignElement(const ast::Stmt& stmt)
    {
        auto path = ElementPath(*stmt.target);
        const auto reg = mNextReg;
        const auto got = EvalTo(*stmt.value, reg, &path.type);
        ExpectType(stmt.value->loc, got, path.type, "the value assigned to the element");
        mNextReg = static_cast<uint16_t>(reg + Slots(path.type));
        NoteReg(mNextReg);
        mLoc = stmt.loc;
        ResolvePath(path, true);
        EmitStoreMem(path.type, path.reg, path.offset, reg, path.owner);
    }

    // The array or the vector in the register is replaced by the contents of the other: the copy of the values.
    void EmitCopyContainer(const TypeRef& type, uint16_t dest, uint16_t src)
    {
        EmitIntrinsic(type.type == Type::Dict ? Intrinsic::DictCopy : type.type == Type::Vector ? Intrinsic::VectorCopy : Intrinsic::ArrayCopy,
                      -1, {IArg::R(dest), IArg::R(src)});
    }

    // { a, b, c } where the type is an array
    Value EvalArrayLiteral(const ast::Expr& expr, const TypeRef& type, int hint)
    {
        const auto& info = *static_cast<const ArrayInfo*>(type.cls);
        mLoc = expr.loc;
        if (expr.operands.size() > info.count)
            Fail(expr.loc, "there are " + std::to_string(expr.operands.size()) + " values for an array of " +
                 std::to_string(info.count) + " elements");
        const auto mark = mNextReg;
        const bool direct = hint >= 0 && hint >= mark;
        const auto array = direct ? static_cast<uint16_t>(hint) : Alloc();
        NoteReg(array + 1u);
        EmitNewArray(array, info, true);
        if (mNextReg <= array)
            mNextReg = static_cast<uint16_t>(array + 1);
        const auto top = mNextReg;
        for (size_t i=0; i<expr.operands.size(); ++i)
        {
            const auto& init = *expr.operands[i];
            if (!init.text.empty())
                Fail(init.loc, "the values of an array have no names, but '" + init.text + "' is written");
            if (init.operands.size() == 2)
                Fail(init.loc, "[key] = value is for a dict, the values of an array have only the values");
            const auto reg = mNextReg;
            const auto got = EvalTo(*init.operands[0], reg, &info.element);
            ExpectType(init.operands[0]->loc, got, info.element, "the value of the element " + std::to_string(i));
            mLoc = init.loc;
            const auto path = ElementAt(array, info, static_cast<unsigned>(i));
            EmitStoreMem(info.element, path.reg, path.offset, reg, path.owner);
            mNextReg = top;
        }
        mLoc = expr.loc;
        if (hint >= 0)
        {
            if (!direct)
                mAsm.Emit(Op::MOV, static_cast<uint16_t>(hint), array);
            mNextReg = mark;
            return InReg(type, static_cast<uint16_t>(hint));
        }
        mNextReg = static_cast<uint16_t>(mark + 1);
        return InReg(type, array);
    }

    Value EvalContainerLiteral(const ast::Expr& expr, const TypeRef& type, int hint)
    {
        if (type.type == Type::Dict)
            return EvalDictLiteral(expr, type, hint);
        if (type.type == Type::Vector)
            return EvalVectorLiteral(expr, type, hint);
        return EvalArrayLiteral(expr, type, hint);
    }

    // { [key] = value, ... } where the type is a dict. A key that is written again has the last value.
    Value EvalDictLiteral(const ast::Expr& expr, const TypeRef& type, int hint)
    {
        const auto& info = *static_cast<const DictInfo*>(type.cls);
        mLoc = expr.loc;
        const auto mark = mNextReg;
        const bool direct = hint >= 0 && hint >= mark;
        const auto dict = direct ? static_cast<uint16_t>(hint) : Alloc();
        NoteReg(dict + 1u);
        EmitNewContainer(dict, type, false);
        if (mNextReg <= dict)
            mNextReg = static_cast<uint16_t>(dict + 1);
        const auto top = mNextReg;
        for (size_t i=0; i<expr.operands.size(); ++i)
        {
            const auto& init = *expr.operands[i];
            if (init.operands.size() != 2)
                Fail(init.loc, "the values of a dict have a key, write [key] = value");
            auto key = Eval(*init.operands[1]);
            Adapt(key, info.key, init.operands[1]->loc);
            ExpectType(init.operands[1]->loc, key.type, info.key, "the key of the dict");
            const auto key_reg = Reg(key);
            mNextReg = std::max<uint16_t>(mNextReg, static_cast<uint16_t>(key_reg + 1));
            const auto reg = mNextReg;
            const auto got = EvalTo(*init.operands[0], reg, &info.value);
            ExpectType(init.operands[0]->loc, got, info.value, "the value of the key " + std::to_string(i));
            mNextReg = static_cast<uint16_t>(reg + Slots(info.value));
            mLoc = init.loc;
            const auto addr = Alloc();
            EmitDictSet(addr, dict, key_reg, info.key.type == Type::String);
            EmitStoreMem(info.value, addr, 0, reg, Owner{dict, false});
            mNextReg = top;
        }
        mLoc = expr.loc;
        if (hint >= 0)
        {
            if (!direct)
                mAsm.Emit(Op::MOV, static_cast<uint16_t>(hint), dict);
            mNextReg = mark;
            return InReg(type, static_cast<uint16_t>(hint));
        }
        mNextReg = static_cast<uint16_t>(mark + 1);
        return InReg(type, dict);
    }

    // { a, b, c } where the type is a vector
    Value EvalVectorLiteral(const ast::Expr& expr, const TypeRef& type, int hint)
    {
        const auto& info = *static_cast<const VectorInfo*>(type.cls);
        mLoc = expr.loc;
        const auto mark = mNextReg;
        const bool direct = hint >= 0 && hint >= mark;
        const auto vec = direct ? static_cast<uint16_t>(hint) : Alloc();
        NoteReg(vec + 1u);
        mAsm.Emit(Op::VEC_NEW, vec, info.stride, std::min<size_t>(expr.operands.size(), 0xffff));
        EmitSetStrings(vec, type);
        if (mNextReg <= vec)
            mNextReg = static_cast<uint16_t>(vec + 1);
        const auto top = mNextReg;
        for (size_t i=0; i<expr.operands.size(); ++i)
        {
            const auto& init = *expr.operands[i];
            if (!init.text.empty())
                Fail(init.loc, "the values of a vector have no names, but '" + init.text + "' is written");
            if (init.operands.size() == 2)
                Fail(init.loc, "[key] = value is for a dict, the values of a vector have only the values");
            const auto reg = mNextReg;
            const auto got = EvalTo(*init.operands[0], reg, &info.element);
            ExpectType(init.operands[0]->loc, got, info.element, "the value of the element " + std::to_string(i));
            mNextReg = static_cast<uint16_t>(reg + Slots(info.element));
            mLoc = init.loc;
            const auto addr = Alloc();
            EmitIntrinsic(Intrinsic::VectorAdd, addr, {IArg::R(vec)});
            EmitStoreMem(info.element, addr, 0, reg, Owner{vec, false});
            mNextReg = top;
        }
        mLoc = expr.loc;
        if (hint >= 0)
        {
            if (!direct)
                mAsm.Emit(Op::MOV, static_cast<uint16_t>(hint), vec);
            mNextReg = mark;
            return InReg(type, static_cast<uint16_t>(hint));
        }
        mNextReg = static_cast<uint16_t>(mark + 1);
        return InReg(type, vec);
    }

    // object:Method(...) of an array, a vector or a dict. The table of the type (compiler_array.cpp, compiler_vector.cpp
    // and compiler_dict.cpp) says which methods there are and what their arguments are. This checks and evaluates
    // the arguments, the code of the method gets them in registers.
    Value EvalContainerMethod(const ast::Expr& call, Value& self, int hint, uint16_t mark)
    {
        const MethodTable& table = self.type.type == Type::Array  ? ArrayMethods() :
                                   self.type.type == Type::Vector ? VectorMethods() : DictMethods();
        const auto self_reg = Reg(self);
        mNextReg = std::max<uint16_t>(mNextReg, static_cast<uint16_t>(self_reg + 1));
        mLoc = call.loc;

        const MethodDesc* method = nullptr;
        for (size_t i=0; i<table.count; ++i)
        {
            if (call.text == table.methods[i].name)
                method = &table.methods[i];
        }
        if (!method)
        {
            if (table.hint)
            {
                if (const auto* message = table.hint(call.text))
                    Fail(call.loc, message);
            }
            std::string names;
            for (size_t i=0; i<table.count; ++i)
            {
                if (i)
                    names += i + 1 == table.count ? " and " : ", ";
                names += table.methods[i].usage;
            }
            Fail(call.loc, std::string(table.noun) + " has no method '" + call.text + "', it has " + names);
        }

        const size_t given = call.operands.size() - 1;
        if (given < method->min_args)
            ExpectArgCount(call, call.text, method->min_args);
        if (given > method->max_args)
            ExpectArgCount(call, call.text, method->max_args);

        MethodCall method_call;
        method_call.self_type = self.type;
        method_call.self      = self_reg;
        method_call.num_args  = static_cast<unsigned>(given);
        method_call.hint      = hint;
        method_call.mark      = mark;
        method_call.loc       = call.loc;
        for (size_t i=0; i<given; ++i)
        {
            const auto& param = method->params[i];
            const auto& expr = *call.operands[i + 1];
            if (param.kind == ParamKind::Element)
            {
                // The value is in registers of its own, above the ones that are in use. It is stored after it is
                // computed (it can change the container).
                const auto wanted = ElementOf(self.type);
                const auto reg = mNextReg;
                const auto got = EvalTo(expr, reg, &wanted);
                ExpectType(expr.loc, got, wanted, param.what);
                mNextReg = static_cast<uint16_t>(reg + Slots(wanted));
                NoteReg(mNextReg);
                method_call.args[i] = reg;
                continue;
            }
            const TypeRef wanted = param.kind == ParamKind::Key ? static_cast<const DictInfo*>(self.type.cls)->key
                                                                : TypeRef{Type::Unsigned, nullptr};
            auto value = Eval(expr);
            Adapt(value, wanted, expr.loc);
            ExpectType(expr.loc, value.type, wanted, param.what);
            const auto reg = Reg(value);
            mNextReg = std::max<uint16_t>(mNextReg, static_cast<uint16_t>(reg + 1));
            method_call.args[i] = reg;
        }
        mLoc = call.loc;
        return method->emit(mContext, method_call);
    }

    // --- declarations ---
    // The memory form of a type: the size and the alignment.
    MemoryLayout LayoutOf(const TypeRef& type) const
    {
        MemoryLayout layout;
        if (type.type == Type::Struct)
        {
            const auto* info = static_cast<const StructInfo*>(type.cls);
            layout.size = info->size;
            layout.alignment = info->alignment;
            return layout;
        }
        return MemoryLayoutOf(type.type);
    }

    bool ContainsString(const TypeRef& type) const
    {
        if (type.type == Type::String)
            return true;
        if (type.type != Type::Struct)
            return false;
        for (const auto& field : static_cast<const StructInfo*>(type.cls)->fields)
        {
            if (ContainsString(field.type))
                return true;
        }
        return false;
    }

    // array<element, count>
    TypeRef ResolveArrayType(const ast::TypeSpec& spec)
    {
        const auto element = ResolveElementType(spec, "an array");
        if (spec.count == 0)
            Fail(spec.loc, "an array needs at least one element");
        if (spec.count > kMaxArrayCount)
            Fail(spec.loc, "the array is too large, it can have " + std::to_string(kMaxArrayCount) + " elements at most");
        const auto layout = LayoutOf(element);
        for (const auto& info : mArrays)
        {
            if (info->element == element && info->count == spec.count)
                return TypeRef{Type::Array, info.get()};
        }
        auto info = std::make_unique<ArrayInfo>();
        info->element = element;
        info->count   = static_cast<unsigned>(spec.count);
        info->stride  = layout.size;
        mArrays.push_back(std::move(info));
        return TypeRef{Type::Array, mArrays.back().get()};
    }

    // vector<element>
    TypeRef ResolveVectorType(const ast::TypeSpec& spec)
    {
        const auto element = ResolveElementType(spec, "a vector");
        for (const auto& info : mVectors)
        {
            if (info->element == element)
                return TypeRef{Type::Vector, info.get()};
        }
        auto info = std::make_unique<VectorInfo>();
        info->element = element;
        info->stride  = LayoutOf(element).size;
        mVectors.push_back(std::move(info));
        return TypeRef{Type::Vector, mVectors.back().get()};
    }

    // dict<key, value>
    TypeRef ResolveDictType(const ast::TypeSpec& spec)
    {
        const auto key = ResolveType(*spec.key);
        if (key.type != Type::Int && key.type != Type::Unsigned && key.type != Type::String && key.type != Type::Enum)
            Fail(spec.key->loc, "a dict cannot have the keys of the type " + Describe(key) + ", the keys are int, unsigned, string or an enum");
        const auto value = ResolveElementType(spec, "a dict");
        for (const auto& info : mDicts)
        {
            if (info->key == key && info->value == value)
                return TypeRef{Type::Dict, info.get()};
        }
        // the entry is the key (4 bytes) and the value after it, the value is where its alignment wants it
        const auto layout = LayoutOf(value);
        const auto key_layout = LayoutOf(key);
        const unsigned alignment = std::max(key_layout.alignment, layout.alignment);
        const unsigned value_offset = (key_layout.size + layout.alignment - 1) / layout.alignment * layout.alignment;
        const unsigned stride = (value_offset + layout.size + alignment - 1) / alignment * alignment;
        if (stride > kDictMaxStride)
            Fail(spec.element->loc, "the values are too large, an entry of the dict takes " + std::to_string(stride) +
                 " bytes and the most is " + std::to_string(kDictMaxStride));
        auto info = std::make_unique<DictInfo>();
        info->key          = key;
        info->value        = value;
        info->stride       = stride;
        info->value_offset = value_offset;
        info->key_kind     = key.type == Type::String ? kDictKeyString : key.type == Type::Unsigned ? kDictKeyUnsigned : kDictKeyInt;
        mDicts.push_back(std::move(info));
        return TypeRef{Type::Dict, mDicts.back().get()};
    }

    TypeRef ResolveType(const ast::TypeSpec& spec)
    {
        TypeRef ret;
        if (spec.container == ast::Container::Array)
            return ResolveArrayType(spec);
        if (spec.container == ast::Container::Vector)
            return ResolveVectorType(spec);
        if (spec.container == ast::Container::Dict)
            return ResolveDictType(spec);
        if (spec.builtin)
        {
            switch (spec.type)
            {
                case Type::Void:
                case Type::Bool:
                case Type::Int:
                case Type::Unsigned:
                case Type::Float:
                case Type::Double:
                case Type::String:
                case Type::Vec2:
                case Type::Vec3:
                case Type::Vec4:
                case Type::Mat2:
                case Type::Mat3:
                case Type::Mat4:
                    ret.type = spec.type;
                    return ret;
                default:
                    break;
            }
            Fail(spec.loc, std::string("the type '") + TypeName(spec.type) + "' is not supported yet");
        }
        if (mSelf && spec.name == "Self")
            return SelfType();
        if (auto* decl = FindStruct(spec.name))
        {
            ResolveStruct(*decl);
            ret.type = Type::Struct;
            ret.cls  = decl;
            return ret;
        }
        if (const auto* en = mRegistry->FindEnum(spec.name))
        {
            ret.type = Type::Enum;
            ret.cls  = en->tag;
            return ret;
        }
        const auto* tag = mRegistry->FindClass(spec.name);
        if (!tag)
            Fail(spec.loc, "unknown type '" + spec.name + "'");
        const auto* cls = mRegistry->GetClass(tag);
        ASSERT(cls);
        if (cls->kind == Kind::Class && !Has(cls->usage, Usage::Value))
            Fail(spec.loc, "'" + spec.name + "' objects belong to the engine and are not values, use " + spec.name + "Ref");
        ret.type = Type::Object;
        ret.cls  = tag;
        return ret;
    }

    void CheckNewName(SourceLoc loc, const std::string& name)
    {
        if (name == "format")
            Fail(loc, "'format' is a built-in function and cannot be used as a name");
        if (mRegistry->IsLibrary(name))
            Fail(loc, "'" + name + "' is the name of a library and cannot be used as a name");
        if (mRegistry->FindClass(name))
            Fail(loc, "'" + name + "' is the name of a type and cannot be used as a name");
        if (mRegistry->FindEnum(name))
            Fail(loc, "'" + name + "' is the name of an enum and cannot be used as a name");
        uint32_t host = 0;
        if (mRegistry->FindGlobal(name, &host))
            Fail(loc, "'" + name + "' is the name of an object of the host and cannot be used as a name");
        if (FindImport(name))
            Fail(loc, "'" + name + "' is the name of an imported script and cannot be used as a name");
        if (FindStruct(name))
            Fail(loc, "'" + name + "' is the name of a struct and cannot be used as a name");
        for (const auto& var : mGlobals)
        {
            if (var.name == name)
                Fail(loc, "'" + name + "' is already the name of a script variable");
        }
        for (const auto& fn : mFunctions)
        {
            if (fn.name == name)
                Fail(loc, "'" + name + "' is already the name of a function");
        }
    }

    void DeclareVariable(const ast::Stmt& stmt, const std::string& file)
    {
        mFile = file;
        CheckNewName(stmt.loc, stmt.name);
        GlobalVar var;
        var.name = stmt.name;
        var.type = ResolveType(stmt.type);
        if (var.type.type == Type::Void)
            Fail(stmt.type.loc, "a variable needs a type");
        CheckValueType(stmt.type.loc, var.type);
        const ClassDesc* ref = nullptr;
        const ClassDesc* value_class = nullptr;
        if (var.type.type == Type::Object)
        {
            const auto* cls = mRegistry->GetClass(var.type.cls);
            if (cls && cls->kind == Kind::Ref && IsScoped(var.type))
                Fail(stmt.type.loc, "a script variable cannot hold a " + cls->name + ", the object is only valid in the function that gets it");
            else if (cls && cls->kind == Kind::Ref)
                ref = cls;
            else if (cls)
            {
                // the object of a value class is kept by the VM, the class needs the natives that make it
                uint32_t hold = 0;
                if (cls->kind == Kind::Class && Has(cls->usage, Usage::Value) && mRegistry->FindHold(cls->tag, &hold))
                {
                    if (!stmt.value)
                        Fail(stmt.loc, "a script variable of the type '" + cls->name + "' needs a value");
                    value_class = cls;
                }
                else
                {
                    std::string hint;
                    if (const auto* ref_class = mRegistry->FindRefClass(cls->tag))
                        hint = ", hold a " + ref_class->name + " instead";
                    else if (cls->kind == Kind::Class && Has(cls->usage, Usage::Value))
                        hint = ", the class cannot be copied";
                    Fail(stmt.type.loc, "a script variable cannot hold a " + cls->name + ", the value lives only for the call" + hint);
                }
            }
        }
        if (var.type.type == Type::Array)
        {
            // the elements are in the byte storage of the VM, the index is where the array starts
            const auto& info = *static_cast<const ArrayInfo*>(var.type.cls);
            const uint64_t size = (kArrayHeaderSize + static_cast<uint64_t>(info.count) * info.stride + 15) / 16 * 16;
            if (static_cast<uint64_t>(mProgram.global_bytes) + size > 0x10000000)
                Fail(stmt.loc, "the script variables take too much memory");
            var.index = mProgram.global_bytes;
            mProgram.global_arrays.push_back(Program::GlobalArray {mProgram.global_bytes, info.count, info.stride, StringLayout(var.type)});
            mProgram.global_bytes += static_cast<uint32_t>(size);
            mGlobals.push_back(std::move(var));
            return;
        }
        if (var.type.type == Type::Dict)
        {
            const auto& info = *static_cast<const DictInfo*>(var.type.cls);
            if (static_cast<uint64_t>(mProgram.global_bytes) + kDictHeaderSize > 0x10000000)
                Fail(stmt.loc, "the script variables take too much memory");
            var.index = mProgram.global_bytes;
            mProgram.global_dicts.push_back(Program::GlobalDict {mProgram.global_bytes, info.stride, info.value_offset, info.key_kind, StringLayout(var.type)});
            mProgram.global_bytes += kDictHeaderSize;
            mGlobals.push_back(std::move(var));
            return;
        }
        if (var.type.type == Type::Vector)
        {
            // the header is in the byte storage of the VM, the elements are in memory that the VM gives
            if (static_cast<uint64_t>(mProgram.global_bytes) + kVectorHeaderSize > 0x10000000)
                Fail(stmt.loc, "the script variables take too much memory");
            var.index = mProgram.global_bytes;
            mProgram.global_vectors.push_back(Program::GlobalVector {mProgram.global_bytes, static_cast<const VectorInfo*>(var.type.cls)->stride, StringLayout(var.type)});
            mProgram.global_bytes += kVectorHeaderSize;
            mGlobals.push_back(std::move(var));
            return;
        }
        // (the index is the first of the slots of the variable, a matrix has several)
        var.index = mNumGlobalSlots;
        mNumGlobalSlots += Slots(var.type);
        if (mNumGlobalSlots > 0xffff)
            Fail(stmt.loc, "too many script variables");
        if (ref)
            mProgram.ref_globals.push_back(Program::RefGlobal {var.index, ref->target});
        // (the object of a value class is held like the objects that the VM owns for the references)
        if (value_class)
            mProgram.ref_globals.push_back(Program::RefGlobal {var.index, value_class->tag});
        mGlobals.push_back(std::move(var));
    }

    void DeclareFunction(const ast::Function& fn)
    {
        mFile = fn.file;
        CheckNewName(fn.loc, fn.name);
        if (fn.params.size() > 0xff)
            Fail(fn.loc, "the function has too many parameters");
        if (mFunctions.size() >= 0xffff)
            Fail(fn.loc, "too many functions");
        FunctionInfo info;
        info.name  = fn.name;
        info.index = static_cast<uint32_t>(mFunctions.size());
        info.ret   = ResolveType(fn.ret);
        CheckValueType(fn.ret.loc, info.ret);

        // The functions that the host calls have fixed parameters, and the
        // first one is the object that the script runs for.
        const auto* callback = FindCallback(fn.name);
        if (callback)
            CheckCallback(fn, *callback);

        for (size_t i=0; i<fn.params.size(); ++i)
        {
            const auto& param = fn.params[i];
            auto type = callback && i == 0 ? SelfType() : ResolveType(param.type);
            if (type.type == Type::Void)
                Fail(param.loc, "a parameter needs a type");
            CheckValueType(param.loc, type);
            info.params.push_back(type);
        }
        if (fn.exported)
        {
            // The other scripts call it with the types of the host. The own object of
            // the script (Self) is only known in the script itself.
            if (!fn.file.empty())
                Fail(fn.loc, "only the functions of the script itself can be exported, not the functions of an included script");
            if (callback)
                Fail(fn.loc, "'" + fn.name + "' is called by the engine and cannot be exported");
            for (size_t i=0; i<info.params.size(); ++i)
            {
                if (IsSelf(info.params[i]))
                    Fail(fn.params[i].loc, "an exported function cannot use Self, use " + mSelf->type_name + "Ref");
                if (IsMatrix(info.params[i].type))
                    Fail(fn.params[i].loc, "an exported function cannot take a matrix yet");
                if (info.params[i].type == Type::Struct)
                    Fail(fn.params[i].loc, "an exported function cannot take a struct yet");
                if (info.params[i].type == Type::Array)
                    Fail(fn.params[i].loc, "an exported function cannot take an array yet");
                if (info.params[i].type == Type::Vector)
                    Fail(fn.params[i].loc, "an exported function cannot take a vector yet");
                if (info.params[i].type == Type::Dict)
                    Fail(fn.params[i].loc, "an exported function cannot take a dict yet");
            }
            if (IsMatrix(info.ret.type))
                Fail(fn.ret.loc, "an exported function cannot return a matrix yet");
            if (info.ret.type == Type::Struct)
                Fail(fn.ret.loc, "an exported function cannot return a struct yet");
            if (info.ret.type == Type::Array)
                Fail(fn.ret.loc, "an exported function cannot return an array yet");
            if (info.ret.type == Type::Vector)
                Fail(fn.ret.loc, "an exported function cannot return a vector yet");
            if (info.ret.type == Type::Dict)
                Fail(fn.ret.loc, "an exported function cannot return a dict yet");
            if (IsSelf(info.ret))
                Fail(fn.ret.loc, "an exported function cannot use Self, use " + mSelf->type_name + "Ref");
            if (IsScoped(info.ret))
                Fail(fn.ret.loc, "an exported function cannot return a " + Describe(info.ret) + ", the object is only valid in the function that gets it");
            if (const auto* cls = ClassOfType(info.ret); cls && !IsRefType(info.ret))
                Fail(fn.ret.loc, "an exported function cannot return a " + cls->name + ", the value lives only for the call");
            info.exported = true;
        }
        mFunctions.push_back(std::move(info));
    }

    const CallbackDesc* FindCallback(const std::string& name) const
    {
        if (!mSelf)
            return nullptr;
        for (const auto& callback : mSelf->callbacks)
        {
            if (callback.name == name)
                return &callback;
        }
        return nullptr;
    }

    TypeRef TypeFromDesc(const TypeDesc& desc) const
    {
        TypeRef type;
        type.type = desc.type;
        if (desc.type == Type::Object)
        {
            type.cls = mRegistry->FindClass(desc.class_name);
            // the host describes a class that it hasn't registered
            ASSERT(type.cls);
        }
        return type;
    }

    // Check that a function that the host calls is declared the way the host
    // expects it: Update(Entity e, float game_time, float dt)
    void CheckCallback(const ast::Function& fn, const CallbackDesc& callback)
    {
        std::string signature = callback.name + "(";
        for (size_t i=0; i<callback.params.size(); ++i)
        {
            const auto& param = callback.params[i];
            signature += i ? ", " : "";
            if (i == 0)
                signature += mSelf->type_name + "Ref";
            else if (param.type == Type::Object)
                signature += param.class_name;
            else signature += TypeName(param.type);
        }
        signature += ")";
        const std::string message = "'" + fn.name + "' is called by the engine so it must be declared as " + signature;

        if (fn.params.size() != callback.params.size() || !fn.ret.IsVoid())
            Fail(fn.loc, message);
        for (size_t i=0; i<fn.params.size(); ++i)
        {
            const auto& spec = fn.params[i].type;
            if (i == 0)
            {
                // The object is written with the reference type of the host's class (EntityRef), or as Self.
                if (spec.builtin || (spec.name != mSelf->type_name + "Ref" && spec.name != "Self"))
                    Fail(fn.params[i].loc, message);
                continue;
            }
            if (ResolveType(spec) != TypeFromDesc(callback.params[i]))
                Fail(fn.params[i].loc, message);
        }
    }

    const FunctionInfo* FindFunction(const std::string& name) const
    {
        for (const auto& fn : mFunctions)
        {
            if (fn.name == name)
                return &fn;
        }
        return nullptr;
    }

    const GlobalVar* FindGlobal(const std::string& name) const
    {
        for (const auto& var : mGlobals)
        {
            if (var.name == name)
                return &var;
        }
        return nullptr;
    }

    // --- functions ---
    void EndFunction(SourceLoc loc)
    {
        // The end of a function. Needed for the functions that don't end in a
        // return. If they do, this is unreachable code. It also makes sure that
        // the last instruction is always a terminator.
        mAsm.Emit(Op::RET0);
        mAsm.SetNumRegs(mMaxReg);
        std::string error;
        if (!mAsm.TryEndFunction(&error))
            Fail(loc, error);
    }

    void CompileFunction(const ast::Function& fn)
    {
        mFile = fn.file;
        const auto* found = FindFunction(fn.name);
        ASSERT(found);
        const auto& info = *found;
        // (a matrix parameter takes several registers)
        unsigned param_slots = 0;
        for (const auto& param : info.params)
            param_slots += Slots(param);
        const auto index = mAsm.BeginFunction(fn.name, static_cast<uint16_t>(param_slots), 1);
        // the functions are compiled in the order that they were declared.
        ASSERT(index == info.index);
        mProgram.functions[index].file = fn.file;
        mProgram.functions[index].num_results = static_cast<uint16_t>(Slots(info.ret));
        if (info.exported)
        {
            mProgram.functions[index].exported  = true;
            mProgram.functions[index].signature = MakeSignature(info.params, info.ret);
        }

        mLocals.clear();
        mScopeStart = 0;
        mLoops.clear();
        mReturnType = info.ret;
        mNextReg    = 0;
        mMaxReg     = std::max<size_t>(param_slots, 1);
        CheckStructDefaults();

        unsigned next_param = 0;
        for (size_t i=0; i<fn.params.size(); ++i)
        {
            for (const auto& other : mLocals)
            {
                if (other.name == fn.params[i].name)
                    Fail(fn.params[i].loc, "the parameter '" + other.name + "' is declared twice");
            }
            CheckLocalName(fn.params[i].loc, fn.params[i].name);
            Local local;
            local.name = fn.params[i].name;
            local.type = info.params[i];
            local.reg  = static_cast<uint16_t>(next_param);
            next_param += Slots(local.type);
            mLocals.push_back(std::move(local));
        }
        mNextReg   = static_cast<uint16_t>(param_slots);
        mLocalsTop = mNextReg;

        CompileBlock(fn.body, false);

        if (info.ret.type != Type::Void && !AlwaysReturns(fn.body))
            Fail(fn.loc, "the function '" + fn.name + "' does not return a value on all paths");

        EndFunction(fn.loc);
    }

    // The initial values of the script variables.
    void CompileInitializer(const std::vector<ast::StmtPtr>& variables, const std::vector<std::string>& files)
    {
        bool any = false;
        for (size_t i=0; i<variables.size(); ++i)
            any = any || variables[i]->value || HasDefaults(mGlobals[i].type);
        if (!any)
            return;

        mFile = "";
        mInInitializer = true;
        const auto index = mAsm.BeginFunction("__init__", 0, 1);
        ASSERT(index == mFunctions.size());
        mLocals.clear();
        mScopeStart = 0;
        mLoops.clear();
        mReturnType = TypeRef{};
        mNextReg    = 0;
        mLocalsTop  = 0;
        mMaxReg     = 1;
        CheckStructDefaults();

        for (size_t i=0; i<variables.size(); ++i)
        {
            const auto& stmt = *variables[i];
            if (!stmt.value)
            {
                // a struct that has defaults starts with them
                if (HasDefaults(mGlobals[i].type))
                {
                    mFile = files[i];
                    const auto reg = mNextReg;
                    if (mGlobals[i].type.type == Type::Array)
                    {
                        // the array is where it is, only the defaults are written in the elements
                        NoteReg(reg + 1u);
                        mAsm.Emit(Op::ARR_GADDR, reg, mGlobals[i].index);
                        EmitFillArray(reg, *static_cast<const ArrayInfo*>(mGlobals[i].type.cls));
                    }
                    else
                    {
                        EmitDefaultValue(mGlobals[i].type, reg);
                        EmitStoreGlobal(mGlobals[i], reg);
                    }
                    mNextReg = mLocalsTop;
                }
                continue;
            }
            mFile = files[i];
            const auto& var = mGlobals[i];
            const auto reg = mNextReg;
            const auto type = EvalTo(*stmt.value, reg, &var.type);
            ExpectType(stmt.value->loc, type, var.type, "the initial value of '" + var.name + "'");
            EmitStoreGlobal(var, reg);
            mNextReg = mLocalsTop;
        }
        mFile = "";
        EndFunction(SourceLoc{});
        mProgram.has_init      = true;
        mProgram.init_function = index;
    }

    // --- registers ---
    void NoteReg(unsigned count)
    {
        if (count > 0xff00)
            Fail(mLoc, "the function is too complex, it needs too many registers");
        mMaxReg = std::max(mMaxReg, count);
    }

    // The store of a script variable, a column at a time for a matrix.
    void EmitStoreGlobal(const GlobalVar& var, uint16_t reg)
    {
        if (IsContainer(var.type))
        {
            // the array of the variable gets the values of the other
            const auto addr = static_cast<uint16_t>(std::max<unsigned>(mNextReg, reg + 1u));
            NoteReg(addr + 1u);
            mAsm.Emit(Op::ARR_GADDR, addr, var.index);
            EmitCopyContainer(var.type, addr, reg);
            return;
        }
        if (const auto* cls = ClassOfType(var.type); cls && var.type.type == Type::Object && !IsRefType(var.type) &&
                                                       Has(cls->usage, Usage::Value))
        {
            // the variable keeps its own object, a copy that the VM owns
            uint32_t hold = 0;
            const auto found = mRegistry->FindHold(cls->tag, &hold);
            ASSERT(found);
            mAsm.Emit(Op::CALL_NATIVE, reg, hold, reg);
            mAsm.Emit(Op::STOREG, var.index, reg);
            return;
        }
        EmitStoreSlots(var.index, var.type, reg);
    }

    // The slots of a value, one by one: the strings are copied to memory that stays (STOREG_S).
    void EmitStoreSlots(uint32_t first, const TypeRef& type, uint16_t reg)
    {
        if (type.type == Type::Struct)
        {
            for (const auto& field : static_cast<const StructInfo*>(type.cls)->fields)
                EmitStoreSlots(first + field.slot, field.type, static_cast<uint16_t>(reg + field.slot));
            return;
        }
        if (type.type == Type::String)
        {
            mAsm.Emit(Op::STOREG_S, first, reg);
            return;
        }
        for (unsigned i=0; i<Slots(type); ++i)
            mAsm.Emit(Op::STOREG, first + i, reg + i);
    }

    // Move a window of registers. The destination is below the source or the
    // other way around, the order makes sure that the source isn't written before it's read.
    void EmitMoveN(uint16_t dest, uint16_t src, unsigned count)
    {
        if (dest == src)
            return;
        if (dest < src)
        {
            for (unsigned i=0; i<count; ++i)
                mAsm.Emit(Op::MOV, dest + i, src + i);
        }
        else
        {
            for (unsigned i=count; i>0; --i)
                mAsm.Emit(Op::MOV, dest + i - 1, src + i - 1);
        }
    }

    // The destination of an operation that makes a value of the given number of
    // registers (a matrix). See FinishDest. The operations of the matrices read all of their
    // inputs before they write the result so the result can be where an input was.
    uint16_t FinishDestN(int hint, uint16_t mark, unsigned width)
    {
        if (width <= 1)
            return FinishDest(hint, mark);
        if (hint >= 0)
        {
            NoteReg(hint + width);
            mNextReg = mark;
            return static_cast<uint16_t>(hint);
        }
        mNextReg = static_cast<uint16_t>(mark + width);
        NoteReg(mNextReg);
        return mark;
    }

    uint16_t Alloc()
    {
        const auto reg = mNextReg++;
        NoteReg(mNextReg);
        return reg;
    }

    // The destination of an operation that has used the registers from the
    // mark upwards. If the caller wanted the result in a specific register that's
    // where it goes, otherwise the result takes the first free register.
    uint16_t FinishDest(int hint, uint16_t mark)
    {
        if (hint >= 0)
        {
            NoteReg(hint + 1u);
            mNextReg = mark;
            return static_cast<uint16_t>(hint);
        }
        mNextReg = static_cast<uint16_t>(mark + 1);
        NoteReg(mNextReg);
        return mark;
    }

    uint32_t Constant(const Slot& slot)
    {
        std::array<uint32_t, 4> key;
        std::memcpy(key.data(), slot.v, sizeof(key));
        const auto it = mConstants.find(key);
        if (it != mConstants.end())
            return it->second;
        if (mProgram.constants.size() >= 0xffff)
            Fail(mLoc, "too many constants");
        const auto index = mAsm.AddConstant(slot);
        mConstants[key] = index;
        return index;
    }

    void LoadConst(uint16_t dest, const Value& value)
    {
        switch (value.type.type)
        {
            case Type::Bool:
            case Type::Int:
            case Type::Enum:
                mAsm.EmitImm(Op::LOADI, dest, value.constant.i);
                break;
            case Type::Unsigned:
                mAsm.EmitImm(Op::LOADI, dest, static_cast<int32_t>(value.constant.u));
                break;
            default:
                mAsm.Emit(Op::LOADK, dest, Constant(value.constant));
                break;
        }
    }

    static Value MakeConst(Type type, const Slot& slot)
    {
        Value value;
        value.type.type  = type;
        value.is_const   = true;
        value.constant   = slot;
        return value;
    }

    // --- numbers that have no type yet ---
    Value MakeUntypedInt(SourceLoc loc, int64_t number)
    {
        Value value;
        value.is_const = true;
        value.untyped  = true;
        value.ival     = number;
        if (number >= std::numeric_limits<int32_t>::min() && number <= std::numeric_limits<int32_t>::max())
        {
            value.type.type = Type::Int;
            value.constant  = MakeSlot(static_cast<int32_t>(number));
        }
        else if (number >= 0 && number <= static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
        {
            value.type.type = Type::Unsigned;
            value.constant  = MakeSlot(static_cast<uint32_t>(number));
        }
        else Fail(loc, "the constant " + std::to_string(number) + " is out of the range of the integers");
        return value;
    }

    static Value MakeUntypedFloat(double number)
    {
        Value value;
        value.is_const      = true;
        value.untyped       = true;
        value.untyped_float = true;
        value.dval          = number;
        // a float if the number is in its range
        if (std::fabs(number) <= static_cast<double>(std::numeric_limits<float>::max()) || std::isnan(number))
        {
            value.type.type = Type::Float;
            value.constant  = MakeSlot(static_cast<float>(number));
        }
        else
        {
            value.type.type = Type::Double;
            value.constant  = MakeSlot(number);
        }
        return value;
    }

    // A number without a type takes the type that the context wants if it
    // can. Nothing else is converted. An integer never becomes a float.
    void Adapt(Value& value, const TypeRef& wanted, SourceLoc loc)
    {
        if (!value.is_const || !value.untyped)
            return;
        if (value.untyped_float)
        {
            if (wanted.type == Type::Float)
            {
                const auto number = static_cast<float>(value.dval);
                if (std::isinf(number) && !std::isinf(value.dval))
                    Fail(loc, "the number is too large for a float");
                value = MakeConst(Type::Float, MakeSlot(number));
            }
            else if (wanted.type == Type::Double)
                value = MakeConst(Type::Double, MakeSlot(value.dval));
            return;
        }
        if (wanted.type == Type::Int)
        {
            if (value.ival < std::numeric_limits<int32_t>::min() || value.ival > std::numeric_limits<int32_t>::max())
                Fail(loc, "the value " + std::to_string(value.ival) + " does not fit in an int");
            value = MakeConst(Type::Int, MakeSlot(static_cast<int32_t>(value.ival)));
        }
        else if (wanted.type == Type::Unsigned)
        {
            if (value.ival < 0 || value.ival > static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
                Fail(loc, "the value " + std::to_string(value.ival) + " cannot be an unsigned");
            value = MakeConst(Type::Unsigned, MakeSlot(static_cast<uint32_t>(value.ival)));
        }
    }

    static Value InReg(TypeRef type, uint16_t reg)
    {
        Value value;
        value.type = type;
        value.reg  = reg;
        return value;
    }

    // Make sure the value is in a register.
    uint16_t Reg(Value& value)
    {
        if (value.is_const)
        {
            const auto reg = Alloc();
            LoadConst(reg, value);
            value.is_const = false;
            value.reg      = reg;
        }
        return value.reg;
    }

    void MoveTo(Value& value, uint16_t dest)
    {
        if (value.is_const)
            LoadConst(dest, value);
        else
        {
            const auto width = Slots(value.type);
            NoteReg(dest + width);
            EmitMoveN(dest, value.reg, width);
        }
    }

    // Compile the expression so that the result is in the given register.
    // Returns the type of the expression.
    //
    // If the type that the result must have is known it's given. A number that
    // has no type yet takes that type.
    TypeRef EvalTo(const ast::Expr& expr, uint16_t dest, const TypeRef* wanted = nullptr)
    {
        // the destination is a register of the frame whether the
        // value ends up there with a move or by being computed there.
        NoteReg(dest + 1u);
        // a '{ ... }' without a type is the type that is needed here
        // (a property that is read by its name has the type that is wanted)
        mWantedRead = (wanted && (expr.kind == ast::ExprKind::Field || expr.kind == ast::ExprKind::Index)) ? wanted : nullptr;
        auto value = (expr.kind == ast::ExprKind::Object && expr.text.empty()) ? EvalObject(expr, wanted, dest)
                                                                              : Eval(expr, dest);
        mWantedRead = nullptr;
        if (wanted)
            Adapt(value, *wanted, expr.loc);
        MoveTo(value, dest);
        return value.type;
    }

    // Like EvalTo for a value that a variable or a parameter takes. The objects of a value class are values: when
    // the source is another variable the object is copied, so that changing one does not change the other.
    // (What a call or a constructor gives is a new object already.)
    TypeRef EvalToValue(const ast::Expr& expr, uint16_t dest, const TypeRef* wanted = nullptr)
    {
        const auto type = EvalTo(expr, dest, wanted);
        if (expr.kind != ast::ExprKind::Name || type.type != Type::Object || IsNil(type) || IsRefType(type))
            return type;
        // (a value of the wrong type is a mistake that the caller reports)
        if (wanted && !Assignable(type, *wanted))
            return type;
        const auto* cls = ClassOfType(type);
        if (!cls || !Has(cls->usage, Usage::Value))
            return type;
        CopyValueObject(expr.loc, type, dest);
        return type;
    }

    // The object of a value class that is in the register is replaced by a copy of it (in the same register). The
    // register is the result.
    uint16_t CopyValueObject(SourceLoc loc, const TypeRef& type, uint16_t reg)
    {
        const auto* cls = ClassOfType(type);
        if (!cls || type.type != Type::Object || IsRefType(type) || !Has(cls->usage, Usage::Value))
            return reg;
        uint32_t copy = 0;
        if (!mRegistry->FindCopy(cls->tag, &copy))
            Fail(loc, "'" + cls->name + "' cannot be copied, the objects of the class cannot be assigned or passed to a function");
        mLoc = loc;
        mAsm.Emit(Op::CALL_NATIVE, reg, copy, reg);
        return reg;
    }

    void ExpectType(SourceLoc loc, const TypeRef& got, const TypeRef& expected, const std::string& what)
    {
        if (!Assignable(got, expected))
            Fail(loc, what + " must be " + Describe(expected) + " but it is " + Describe(got) +
                 ConversionHint(got, expected));
    }

    // the argument of a native
    void ExpectArg(SourceLoc loc, const TypeRef& got, const TypeRef& expected, const std::string& what)
    {
        if (!ArgFits(got, expected))
            Fail(loc, what + " must be " + Describe(expected) + " but it is " + Describe(got) +
                 ConversionHint(got, expected));
    }

    static std::string ConversionHint(const TypeRef& from, const TypeRef& to)
    {
        if ((from.type == Type::Int || from.type == Type::Unsigned || from.type == Type::Double) && to.type == Type::Float)
            return " (convert it with float(...))";
        if (from.type == Type::Float && to.type == Type::Int)
            return " (convert it with int(...))";
        if ((from.type == Type::Int || from.type == Type::Unsigned || from.type == Type::Float) && to.type == Type::Double)
            return " (convert it with double(...))";
        if (from.type == Type::Double && to.type == Type::Float)
            return " (convert it with float(...))";
        if (from.type == Type::Double && to.type == Type::Int)
            return " (convert it with int(...))";
        if (to.type == Type::String && (from.type == Type::Int || from.type == Type::Unsigned || from.type == Type::Float ||
                                        from.type == Type::Double || from.type == Type::Bool))
            return " (convert it with tostring(...))";
        if (from.type == Type::Float && to.type == Type::Unsigned)
            return " (convert it with unsigned(int(...)))";
        if (from.type == Type::Int && to.type == Type::Unsigned)
            return " (convert it with unsigned(...))";
        if (from.type == Type::Unsigned && to.type == Type::Int)
            return " (convert it with int(...))";
        return "";
    }

    // --- scopes and locals ---
    void CheckLocalName(SourceLoc loc, const std::string& name)
    {
        if (name == "_")
            Fail(loc, "'_' is not a name, it skips a value in the declaration of the values of a call");
        if (mRegistry->IsLibrary(name))
            Fail(loc, "'" + name + "' is the name of a library and cannot be used as a name");
        if (mRegistry->FindEnum(name))
            Fail(loc, "'" + name + "' is the name of an enum and cannot be used as a name");
        if (FindFunction(name))
            Fail(loc, "'" + name + "' is already the name of a function");
        if (FindImport(name))
            Fail(loc, "'" + name + "' is the name of an imported script and cannot be used as a name");
        if (FindStruct(name))
            Fail(loc, "'" + name + "' is the name of a struct and cannot be used as a name");
    }

    Local* FindLocal(const std::string& name)
    {
        for (size_t i=mLocals.size(); i>0; --i)
        {
            if (mLocals[i-1].name == name)
                return &mLocals[i-1];
        }
        return nullptr;
    }

    struct Scope {
        size_t locals;
        size_t start;
        uint16_t top;
    };

    Scope PushScope()
    {
        Scope scope {mLocals.size(), mScopeStart, mLocalsTop};
        mScopeStart = mLocals.size();
        return scope;
    }

    void PopScope(const Scope& scope)
    {
        mLocals.resize(scope.locals);
        mScopeStart = scope.start;
        mLocalsTop  = scope.top;
        mNextReg    = scope.top;
    }

    // Declare a local variable that lives in the given register.
    void AddLocal(SourceLoc loc, const std::string& name, TypeRef type, uint16_t reg, bool read_only)
    {
        CheckLocalName(loc, name);
        for (size_t i=mScopeStart; i<mLocals.size(); ++i)
        {
            if (mLocals[i].name == name)
                Fail(loc, "'" + name + "' is already declared in this block");
        }
        Local local;
        local.name      = name;
        local.type      = type;
        local.reg       = reg;
        local.read_only = read_only;
        mLocals.push_back(std::move(local));
        mLocalsTop = static_cast<uint16_t>(std::max<unsigned>(mLocalsTop, reg + Slots(type)));
        mNextReg   = mLocalsTop;
        NoteReg(mNextReg);
    }

    // --- statements ---
    // Does every path through the block end in a return?
    static bool AlwaysReturns(const ast::Block& block)
    {
        if (block.statements.empty())
            return false;
        const auto& last = *block.statements.back();
        if (last.kind == ast::StmtKind::Return)
            return true;
        if (last.kind == ast::StmtKind::If && last.has_else)
        {
            for (const auto& body : last.blocks)
            {
                if (!AlwaysReturns(body))
                    return false;
            }
            return true;
        }
        return false;
    }

    void CompileBlock(const ast::Block& block, bool new_scope = true)
    {
        Scope scope {0, 0, 0};
        if (new_scope)
            scope = PushScope();
        for (const auto& stmt : block.statements)
        {
            mLoc = stmt->loc;
            CompileStatement(*stmt);
            // the temporaries of the statement are dead
            mNextReg = mLocalsTop;
        }
        if (new_scope)
            PopScope(scope);
    }

    void CompileStatement(const ast::Stmt& stmt)
    {
        switch (stmt.kind)
        {
            case ast::StmtKind::VarDecl:    return CompileVarDecl(stmt);
            case ast::StmtKind::MultiDecl:  return CompileMultiDecl(stmt);
            case ast::StmtKind::Assign:     return CompileAssign(stmt);
            case ast::StmtKind::Expression: return CompileExpressionStatement(stmt);
            case ast::StmtKind::If:         return CompileIf(stmt);
            case ast::StmtKind::While:      return CompileWhile(stmt);
            case ast::StmtKind::For:        return CompileFor(stmt);
            case ast::StmtKind::ForIn:      return CompileForIn(stmt);
            case ast::StmtKind::Return:     return CompileReturn(stmt);
            case ast::StmtKind::Break:      return CompileBreak(stmt);
            case ast::StmtKind::Continue:   return CompileContinue(stmt);
        }
    }

    void CompileVarDecl(const ast::Stmt& stmt)
    {
        const auto type = ResolveType(stmt.type);
        if (type.type == Type::Void)
            Fail(stmt.type.loc, "a variable needs a type");
        CheckValueType(stmt.type.loc, type);

        // The variable gets the next free register. The value is
        // computed there too so that for example a call can build its result
        // straight into the variable. The variable isn't visible in its own
        // initializer.
        const auto reg = mNextReg;
        if (stmt.value && IsContainer(type) && stmt.value->kind != ast::ExprKind::Object)
        {
            // an array is copied, the variable is not another name for the array that the value is
            EmitNewContainer(reg, type, false);
            mNextReg = static_cast<uint16_t>(reg + 1);
            const auto source = mNextReg;
            const auto got = EvalTo(*stmt.value, source, &type);
            ExpectType(stmt.value->loc, got, type, "the value of '" + stmt.name + "'");
            EmitCopyContainer(type, reg, source);
        }
        else if (stmt.value)
        {
            const auto got = EvalToValue(*stmt.value, reg, &type);
            ExpectType(stmt.value->loc, got, type, "the value of '" + stmt.name + "'");
        }
        else
        {
            if (type.type == Type::Object)
                Fail(stmt.loc, "a variable of the type '" + Describe(type) + "' needs a value");
            // zero, and the defaults of a struct
            EmitDefaultValue(type, reg);
        }
        AddLocal(stmt.loc, stmt.name, type, reg, false);
    }

    // type name, type name, _ = call: the call is a native that gives several values (it returns a
    // std::tuple). They are in the registers from the first free one, the variables are those registers.
    void CompileMultiDecl(const ast::Stmt& stmt)
    {
        const auto reg = mNextReg;
        mTupleCall = stmt.value.get();
        mTupleBase = reg;
        mTupleDesc = nullptr;
        Eval(*stmt.value, reg, true);
        const auto* desc = mTupleDesc;
        mTupleCall = nullptr;
        mTupleDesc = nullptr;
        if (!desc)
            Fail(stmt.value->loc, "this call does not give several values, only a function of the host can");
        const auto& results = desc->results;
        if (results.size() != stmt.items.size())
            Fail(stmt.loc, "'" + desc->name + "' gives " + std::to_string(results.size()) + " values (" + ResultList(*desc) +
                 ") but " + std::to_string(stmt.items.size()) + (stmt.items.size() == 1 ? " variable is" : " variables are") + " given");
        unsigned offset = 0;
        unsigned top = 0;
        for (size_t i=0; i<results.size(); ++i)
        {
            const TypeRef got {results[i], desc->result_classes[i]};
            const auto& item = stmt.items[i];
            const auto where = static_cast<uint16_t>(reg + offset);
            offset += Slots(got);
            top = offset;
            if (item.skipped)
                continue;
            const auto type = ResolveType(item.type);
            if (type.type == Type::Void)
                Fail(item.type.loc, "a variable needs a type");
            CheckValueType(item.type.loc, type);
            ExpectType(item.loc, got, type, "value " + std::to_string(i+1) + " of '" + desc->name + "' ('" + item.name + "')");
            AddLocal(item.loc, item.name, type, where, false);
        }
        // (the registers of the values that are skipped belong to the declaration too)
        mLocalsTop = static_cast<uint16_t>(std::max<unsigned>(mLocalsTop, reg + top));
        mNextReg   = mLocalsTop;
        NoteReg(mNextReg);
    }

    // "bool, float": the types of the values of a native that gives several
    std::string ResultList(const NativeDesc& desc) const
    {
        std::string text;
        for (size_t i=0; i<desc.results.size(); ++i)
            text += (i ? ", " : "") + Describe(TypeRef {desc.results[i], desc.result_classes[i]});
        return text;
    }

    // The call of a native that gives several values. It is only allowed as the value of a declaration of
    // the variables that take them (see CompileMultiDecl), the values are written where the variables are.
    Value FinishTupleCall(const ast::Expr& call, uint32_t native, uint16_t window)
    {
        const auto& desc = mRegistry->Get(native);
        if (mTupleCall != &call)
            Fail(CallLoc(call), "'" + desc.name + "' gives several values (" + ResultList(desc) + "), take them apart in a "
                 "declaration of variables: " + Describe(TypeRef {desc.results[0], desc.result_classes[0]}) + " a, ... = ...");
        mLoc = call.loc;
        unsigned slots = 0;
        for (const auto type : desc.results)
            slots += SlotCount(type);
        NoteReg(mTupleBase + slots);
        mAsm.Emit(Op::CALL_NATIVE, mTupleBase, native, window);
        mTupleDesc = &desc;
        mNextReg = window;
        return InReg(TypeRef {Type::Void, nullptr}, mTupleBase);
    }

    void CompileAssign(const ast::Stmt& stmt)
    {
        const auto& target = *stmt.target;
        if (target.kind == ast::ExprKind::Name)
        {
            if (auto* local = FindLocal(target.text))
            {
                if (local->read_only)
                    Fail(target.loc, "cannot assign to the loop variable '" + local->name + "'");
                if (IsContainer(local->type))
                {
                    // the values are copied to the array that the variable is
                    const auto array = local->reg;
                    const auto type  = local->type;
                    const auto source = mNextReg;
                    const auto got = EvalTo(*stmt.value, source, &type);
                    ExpectType(stmt.value->loc, got, type, "the value assigned to '" + target.text + "'");
                    EmitCopyContainer(type, array, source);
                    return;
                }
                const auto got = EvalToValue(*stmt.value, local->reg, &local->type);
                ExpectType(stmt.value->loc, got, local->type, "the value assigned to '" + local->name + "'");
                return;
            }
            if (const auto* global = FindGlobal(target.text))
            {
                const auto reg = mNextReg;
                const auto got = EvalTo(*stmt.value, reg, &global->type);
                ExpectType(stmt.value->loc, got, global->type, "the value assigned to '" + global->name + "'");
                EmitStoreGlobal(*global, reg);
                return;
            }
            uint32_t host = 0;
            if (mRegistry->FindGlobal(target.text, &host))
                Fail(target.loc, "'" + target.text + "' is an object of the host and cannot be assigned to");
            Fail(target.loc, "unknown name '" + target.text + "'");
        }

        // an element of a property that is an array: object.property[i] = value
        {
            PropertyElement element;
            if (MatchPropertyElement(target, &element))
            {
                CompileSetPropertyElement(stmt, element);
                return;
            }
        }

        // an element of a property that the host writes by its name: object.property[i] = value
        {
            ObjectElement element;
            if (MatchObjectElement(target, &element))
            {
                CompileSetObjectElement(stmt, element);
                return;
            }
        }

        // an element of an array, or a field of one: a[i] = value, a[i].field = value
        if (IsElementPath(target))
        {
            CompileAssignElement(stmt);
            return;
        }

        // a field of a struct (and a component of a vector in it): s.field = value, s.field.x = value
        if (TryCompileAssignStructPath(stmt))
            return;

        // object.property = value
        const auto& object = *target.operands[0];
        // object.property.x = value
        if (object.kind == ast::ExprKind::Field && object.operands[0]->kind == ast::ExprKind::Name)
        {
            if (auto* local = FindLocal(object.operands[0]->text))
            {
                if (IsSelf(local->type))
                {
                    CompileSetPropertyLane(stmt, *local);
                    return;
                }
            }
        }
        if (object.kind == ast::ExprKind::Name)
        {
            if (auto* local = FindLocal(object.text))
            {
                if (local->type.type == Type::Object)
                {
                    if (!IsSelf(local->type))
                        CompileSetObjectField(stmt, local->type, local->reg, nullptr);
                    else
                        CompileSetProperty(stmt, *local);
                    return;
                }
            }
        }
        // vector.x = value
        if (object.kind != ast::ExprKind::Name)
            Fail(target.loc, "only a component of a variable can be assigned, for example v.x = 1.0");
        auto* local = FindLocal(object.text);
        const auto* global = local ? nullptr : FindGlobal(object.text);
        if (!local && !global)
            Fail(object.loc, "unknown name '" + object.text + "'");
        const auto type = local ? local->type : global->type;
        if (!IsVector(type.type))
        {
            if (type.type == Type::Object && global && !IsSelf(type))
            {
                // global.field = value
                CompileSetObjectField(stmt, type, 0, global);
                return;
            }
            if (type.type == Type::Object)
                Fail(target.loc, "properties of objects are not supported yet");
            Fail(target.loc, "the type '" + Describe(type) + "' has no field '" + target.text + "'");
        }
        const auto lane = Lane(target.loc, type.type, target.text);
        if (local && local->read_only)
            Fail(target.loc, "cannot assign to the loop variable '" + local->name + "'");

        const auto value_reg = mNextReg;
        const TypeRef lane_type = TypeRef{Type::Float, nullptr};
        const auto got = EvalTo(*stmt.value, value_reg, &lane_type);
        ExpectType(stmt.value->loc, got, lane_type, "the value assigned to '" + target.text + "'");
        // keep the value safe from the temporaries that are used from here on
        mNextReg = static_cast<uint16_t>(value_reg + 1);
        if (local)
        {
            mAsm.Emit(Op::SET_LANE, local->reg, value_reg, lane);
        }
        else
        {
            const auto vec_reg = Alloc();
            mAsm.Emit(Op::LOADG, vec_reg, global->index);
            mAsm.Emit(Op::SET_LANE, vec_reg, value_reg, lane);
            mAsm.Emit(Op::STOREG, global->index, vec_reg);
        }
    }

    // target = value where the target is a field of a struct that is a local or a script variable, at any depth,
    // and maybe the component of a vector at the end. Returns false when the target is not that.
    bool TryCompileAssignStructPath(const ast::Stmt& stmt)
    {
        const auto& target = *stmt.target;
        std::vector<const ast::Expr*> chain;
        const ast::Expr* root_expr = &target;
        while (root_expr->kind == ast::ExprKind::Field)
        {
            chain.push_back(root_expr);
            root_expr = root_expr->operands[0].get();
        }
        if (root_expr->kind != ast::ExprKind::Name)
            return false;
        auto* local = FindLocal(root_expr->text);
        const auto* global = local ? nullptr : FindGlobal(root_expr->text);
        const auto root_type = local ? local->type : (global ? global->type : TypeRef{});
        if (root_type.type != Type::Struct)
            return false;
        if (local && local->read_only)
            Fail(target.loc, "cannot assign to the loop variable '" + local->name + "'");

        // from the variable to the field that is assigned
        TypeRef type = root_type;
        unsigned offset = 0;
        bool lane = false;
        unsigned lane_index = 0;
        for (size_t i=chain.size(); i>0; --i)
        {
            const auto& step = *chain[i-1];
            if (type.type == Type::Struct)
            {
                const auto* info = static_cast<const StructInfo*>(type.cls);
                const auto* field = info->FindField(step.text);
                if (!field)
                    Fail(step.loc, NoFieldMessage(*info, step.text));
                offset += field->slot;
                type = field->type;
            }
            else if (IsVector(type.type) && i == 1)
            {
                lane_index = Lane(step.loc, type.type, step.text);
                lane = true;
                type = TypeRef{Type::Float, nullptr};
            }
            else Fail(step.loc, "the type '" + Describe(type) + "' has no field '" + step.text + "'");
        }

        if (local && !lane)
        {
            // the value is made where the field is
            const auto dest = static_cast<uint16_t>(local->reg + offset);
            const auto got = EvalTo(*stmt.value, dest, &type);
            ExpectType(stmt.value->loc, got, type, "the value assigned to '" + target.text + "'");
            return true;
        }
        const auto value_reg = mNextReg;
        const auto got = EvalTo(*stmt.value, value_reg, &type);
        ExpectType(stmt.value->loc, got, type, "the value assigned to '" + target.text + "'");
        // keep the value safe from the temporaries that are used from here on
        mNextReg = static_cast<uint16_t>(value_reg + Slots(type));
        NoteReg(mNextReg);
        if (local)
        {
            mAsm.Emit(Op::SET_LANE, local->reg + offset, value_reg, lane_index);
            return true;
        }
        const auto slot = global->index + offset;
        if (lane)
        {
            const auto vec_reg = Alloc();
            mAsm.Emit(Op::LOADG, vec_reg, slot);
            mAsm.Emit(Op::SET_LANE, vec_reg, value_reg, lane_index);
            mAsm.Emit(Op::STOREG, slot, vec_reg);
        }
        else EmitStoreSlots(slot, type, value_reg);
        return true;
    }

    void CompileExpressionStatement(const ast::Stmt& stmt)
    {
        // the result of the call, if any, is not used
        Eval(*stmt.value, -1, true);
    }

    void CompileIf(const ast::Stmt& stmt)
    {
        auto done = mAsm.NewLabel();
        for (size_t i=0; i<stmt.conditions.size(); ++i)
        {
            mLoc = stmt.conditions[i]->loc;
            auto next = mAsm.NewLabel();
            JumpIf(*stmt.conditions[i], false, next);
            mNextReg = mLocalsTop;
            CompileBlock(stmt.blocks[i]);
            const bool last = i + 1 == stmt.conditions.size() && !stmt.has_else;
            // after the block skip the other branches, unless the
            // block ends in a return.
            if (!last && !AlwaysReturns(stmt.blocks[i]))
                mAsm.Jump(done);
            mAsm.Bind(next);
        }
        if (stmt.has_else)
            CompileBlock(stmt.blocks.back());
        mAsm.Bind(done);
    }

    struct Loop {
        // where break goes
        Assembler::Label end;
        // where continue goes: the start of the next round
        Assembler::Label next;
    };

    void CompileWhile(const ast::Stmt& stmt)
    {
        auto top = mAsm.NewLabel();
        auto end = mAsm.NewLabel();
        mAsm.Bind(top);
        mLoc = stmt.conditions[0]->loc;
        JumpIf(*stmt.conditions[0], false, end);
        mNextReg = mLocalsTop;
        mLoops.push_back(Loop{end, top});
        CompileBlock(stmt.blocks[0]);
        mLoops.pop_back();
        mAsm.Jump(top);
        mAsm.Bind(end);
    }

    void CompileFor(const ast::Stmt& stmt)
    {
        const auto type = ResolveType(stmt.type);
        if (type.type != Type::Int && type.type != Type::Unsigned && type.type != Type::Float && type.type != Type::Double)
            Fail(stmt.type.loc, "a for loop counts with an int, an unsigned, a float or a double, not with '" + Describe(type) + "'");

        // The step is a constant so the direction of the loop is known.
        bool negative = false;
        const bool integer = type.type == Type::Int || type.type == Type::Unsigned;
        Value step = MakeConst(type.type, type.type == Type::Int ? MakeSlot(1) : type.type == Type::Unsigned ? MakeSlot(1u) :
                                          type.type == Type::Float ? MakeSlot(1.0f) : MakeSlot(1.0));
        if (stmt.step)
        {
            step = Eval(*stmt.step);
            Adapt(step, type, stmt.step->loc);
            if (!step.is_const)
                Fail(stmt.step->loc, "the step of a for loop must be a constant");
            ExpectType(stmt.step->loc, step.type, type, "the step of the loop");
            const bool zero = integer ? step.constant.i == 0 :
                              type.type == Type::Float ? (step.constant.f == 0.0f || std::isnan(step.constant.f)) :
                                                         (step.constant.d == 0.0 || std::isnan(step.constant.d));
            if (zero)
                Fail(stmt.step->loc, "the step of a for loop cannot be zero");
            negative = type.type == Type::Int ? step.constant.i < 0 : type.type == Type::Unsigned ? false :
                       type.type == Type::Float ? step.constant.f < 0.0f : step.constant.d < 0.0;
        }

        const auto scope = PushScope();
        // The counter is the loop variable itself. The limit is evaluated once
        // and kept in a hidden register.
        const auto counter = mNextReg;
        auto got = EvalTo(*stmt.value, counter, &type);
        ExpectType(stmt.value->loc, got, type, "the first value of the loop");
        mNextReg = static_cast<uint16_t>(counter + 1);
        NoteReg(mNextReg);
        const auto limit = mNextReg;
        got = EvalTo(*stmt.limit, limit, &type);
        ExpectType(stmt.limit->loc, got, type, "the last value of the loop");
        mNextReg = static_cast<uint16_t>(limit + 1);
        NoteReg(mNextReg);
        AddLocal(stmt.loc, stmt.name, type, counter, true);
        mLocalsTop = mNextReg = static_cast<uint16_t>(limit + 1);

        auto top = mAsm.NewLabel();
        auto end = mAsm.NewLabel();
        mAsm.Bind(top);
        if (integer)
            mAsm.Branch(type.type == Type::Int ? Op::JLT_I : Op::JLT_U, negative ? counter : limit, negative ? limit : counter, end);
        else
            mAsm.Branch(type.type == Type::Float ? Op::JNLE_F : Op::JNLE_D,
                        negative ? limit : counter, negative ? counter : limit, end);

        auto next = mAsm.NewLabel();
        mLoops.push_back(Loop{end, next});
        CompileBlock(stmt.blocks[0]);
        mLoops.pop_back();
        mAsm.Bind(next);

        // The counter is incremented in place.
        mLoc = stmt.loc;
        mNextReg = mLocalsTop;
        if (integer)
        {
            // The next value can be beyond the range of the type (the limit is
            // 4294967295 for example) and the counter would wrap around and go on
            // forever. So the loop ends when the distance to the limit is less
            // than the step. The counter is not beyond the limit here, the test at the
            // top of the loop has just seen to it.
            const uint32_t magnitude = negative ? 0u - step.constant.u : step.constant.u;
            if (magnitude == 1)
            {
                mAsm.Branch(Op::JEQ_I, counter, limit, end);
            }
            else
            {
                const auto distance = Alloc();
                const auto amount = Alloc();
                mAsm.Emit(Op::SUB_U, distance, negative ? counter : limit, negative ? limit : counter);
                LoadConst(amount, MakeConst(Type::Unsigned, MakeSlot(magnitude)));
                mAsm.Branch(Op::JLT_U, distance, amount, end);
                mNextReg = mLocalsTop;
            }
        }
        if (integer && step.constant.i >= -32768 && step.constant.i <= 32767 && !(type.type == Type::Unsigned && step.constant.u > 32767))
        {
            mAsm.Emit(Op::ADDI_I, counter, counter, static_cast<uint16_t>(static_cast<int16_t>(step.constant.i)));
        }
        else
        {
            const auto tmp = Alloc();
            LoadConst(tmp, step);
            mAsm.Emit(integer ? (type.type == Type::Int ? Op::ADD_I : Op::ADD_U) : type.type == Type::Float ? Op::ADD_F : Op::ADD_D, counter, counter, tmp);
        }
        mAsm.Jump(top);
        mAsm.Bind(end);
        PopScope(scope);
    }

    // for Type name in object do ... end
    //
    // The object is any object that has the methods Count() (an unsigned)
    // and Get(index) (index is an unsigned and the first one is 0). The loop
    // asks the count once and then gets the elements one by one, so a loop over
    // an empty object has no iterations and there is no need to calculate
    // "count - 1".
    // for Type name in array ... end: the variable is a copy of the element
    void CompileForInArray(const ast::Stmt& stmt, const TypeRef& type, uint16_t list, const TypeRef& list_type)
    {
        const auto& info = *static_cast<const ArrayInfo*>(list_type.cls);
        ExpectType(stmt.type.loc, info.element, type, "the elements of the loop");
        const auto count = mNextReg;
        const auto index = static_cast<uint16_t>(count + 1);
        const auto var   = static_cast<uint16_t>(count + 2);
        mNextReg = static_cast<uint16_t>(var + Slots(type));
        NoteReg(mNextReg);
        AddLocal(stmt.loc, stmt.name, type, var, true);
        mLocalsTop = mNextReg;
        const auto addr = mNextReg;
        NoteReg(addr + 1u);

        mLoc = stmt.value->loc;
        mAsm.EmitImm(Op::LOADI, count, static_cast<int32_t>(info.count));
        mAsm.EmitImm(Op::LOADI, index, 0);
        auto top = mAsm.NewLabel();
        auto end = mAsm.NewLabel();
        mAsm.Bind(top);
        mAsm.Branch(Op::JLE_U, count, index, end);
        mAsm.Emit(Op::ARR_IDX, addr, list, index);
        EmitLoadMem(info.element, var, addr, 0);

        auto next = mAsm.NewLabel();
        mLoops.push_back(Loop{end, next});
        CompileBlock(stmt.blocks[0]);
        mLoops.pop_back();
        mAsm.Bind(next);

        mLoc = stmt.loc;
        mNextReg = mLocalsTop;
        mAsm.Emit(Op::ADDI_I, index, index, 1);
        mAsm.Jump(top);
        mAsm.Bind(end);
    }

    // for Type name in vector ... end: the variable is a copy of the element. A change of the number of
    // elements in the loop is an error of the script.
    void CompileForInVector(const ast::Stmt& stmt, const TypeRef& type, uint16_t list, const TypeRef& list_type)
    {
        const auto& info = *static_cast<const VectorInfo*>(list_type.cls);
        ExpectType(stmt.type.loc, info.element, type, "the elements of the loop");
        const auto version = mNextReg;
        const auto count   = static_cast<uint16_t>(version + 1);
        const auto index   = static_cast<uint16_t>(version + 2);
        const auto var     = static_cast<uint16_t>(version + 3);
        mNextReg = static_cast<uint16_t>(var + Slots(type));
        NoteReg(mNextReg);
        AddLocal(stmt.loc, stmt.name, type, var, true);
        mLocalsTop = mNextReg;
        const auto addr = mNextReg;
        NoteReg(addr + 1u);

        mLoc = stmt.value->loc;
        mAsm.Emit(Op::VEC_VERSION, version, list);
        mAsm.Emit(Op::VEC_COUNT, count, list);
        mAsm.EmitImm(Op::LOADI, index, 0);
        auto top = mAsm.NewLabel();
        auto end = mAsm.NewLabel();
        mAsm.Bind(top);
        // the check is before the test of the end: a change in the last round is found too
        mAsm.Emit(Op::VEC_CHECK, list, version);
        mAsm.Branch(Op::JLE_U, count, index, end);
        mAsm.Emit(Op::VEC_IDX, addr, list, index);
        EmitLoadMem(info.element, var, addr, 0);

        auto next = mAsm.NewLabel();
        mLoops.push_back(Loop{end, next});
        CompileBlock(stmt.blocks[0]);
        mLoops.pop_back();
        mAsm.Bind(next);

        mLoc = stmt.loc;
        mNextReg = mLocalsTop;
        mAsm.Emit(Op::ADDI_I, index, index, 1);
        mAsm.Jump(top);
        mAsm.Bind(end);
    }

    // for K key, V value in dict ... end (or only the key): in the order that the keys were added. A change of the
    // number of entries in the loop is an error of the script, a change of a value is fine.
    void CompileForInDict(const ast::Stmt& stmt, const TypeRef& type, uint16_t list, const TypeRef& list_type)
    {
        const auto& info = *static_cast<const DictInfo*>(list_type.cls);
        ExpectType(stmt.type.loc, info.key, type, "the keys of the loop");
        TypeRef value_type;
        if (stmt.has_second)
        {
            value_type = ResolveType(stmt.type2);
            ExpectType(stmt.type2.loc, info.value, value_type, "the values of the loop");
        }
        const auto version = mNextReg;
        const auto count   = static_cast<uint16_t>(version + 1);
        const auto index   = static_cast<uint16_t>(version + 2);
        const auto key_var = static_cast<uint16_t>(version + 3);
        const auto value_var = static_cast<uint16_t>(key_var + 1);
        mNextReg = static_cast<uint16_t>(value_var + (stmt.has_second ? Slots(value_type) : 0u));
        NoteReg(mNextReg);
        AddLocal(stmt.loc, stmt.name, type, key_var, true);
        if (stmt.has_second)
            AddLocal(stmt.loc, stmt.name2, value_type, value_var, true);
        mLocalsTop = mNextReg;
        const auto addr = mNextReg;
        NoteReg(addr + 1u);

        mLoc = stmt.value->loc;
        mAsm.Emit(Op::VEC_VERSION, version, list);
        mAsm.Emit(Op::VEC_COUNT, count, list);
        mAsm.EmitImm(Op::LOADI, index, 0);
        auto top = mAsm.NewLabel();
        auto end = mAsm.NewLabel();
        mAsm.Bind(top);
        mAsm.Emit(Op::VEC_CHECK, list, version);
        mAsm.Branch(Op::JLE_U, count, index, end);
        mAsm.Emit(Op::DICT_ENTRY, addr, list, index);
        EmitLoadMem(info.key, key_var, addr, 0);
        if (stmt.has_second)
            EmitLoadMem(info.value, value_var, addr, info.value_offset);

        auto next = mAsm.NewLabel();
        mLoops.push_back(Loop{end, next});
        CompileBlock(stmt.blocks[0]);
        mLoops.pop_back();
        mAsm.Bind(next);

        mLoc = stmt.loc;
        mNextReg = mLocalsTop;
        mAsm.Emit(Op::ADDI_I, index, index, 1);
        mAsm.Jump(top);
        mAsm.Bind(end);
    }

    void CompileForIn(const ast::Stmt& stmt)
    {
        const auto type = ResolveType(stmt.type);
        if (type.type == Type::Void)
            Fail(stmt.type.loc, "a loop variable needs a type");

        const auto scope = PushScope();
        // The hidden variables are the object, the count and the next index.
        // The loop variable is the next one.
        const auto list = mNextReg;
        const auto list_type = EvalTo(*stmt.value, list);
        mNextReg = static_cast<uint16_t>(list + 1);
        NoteReg(mNextReg);
        if (list_type.type == Type::Array)
        {
            CompileForInArray(stmt, type, list, list_type);
            PopScope(scope);
            return;
        }
        if (list_type.type == Type::Vector)
        {
            if (stmt.has_second)
                Fail(stmt.loc, "a loop with two variables goes through a dict, a vector has one");
            CompileForInVector(stmt, type, list, list_type);
            PopScope(scope);
            return;
        }
        if (list_type.type == Type::Dict)
        {
            CompileForInDict(stmt, type, list, list_type);
            PopScope(scope);
            return;
        }
        if (stmt.has_second)
            Fail(stmt.loc, "a loop with two variables goes through a dict");
        if (list_type.type != Type::Object || IsNil(list_type))
            Fail(stmt.value->loc, "a loop goes through an object that has Count() and Get(index), not " + Describe(list_type));
        const auto* cls = ClassOfType(list_type);
        ASSERT(cls);

        const auto find = [&](const char* method) {
            uint32_t native = 0;
            const auto found = mRegistry->FindMethods(cls->tag, method);
            if (!found.empty())
                native = found[0];
            if (found.empty() || mRegistry->Get(native).params.empty() ||
                !mRegistry->IsA(cls->tag, mRegistry->Get(native).param_classes[0]))
                Fail(stmt.value->loc, "a loop goes through an object that has Count() and Get(index), but '" + Describe(list_type) +
                     "' has no " + method + "()");
            return native;
        };
        const auto count_native = find("Count");
        const auto get_native   = find("Get");
        const auto& count_desc = mRegistry->Get(count_native);
        const auto& get_desc   = mRegistry->Get(get_native);
        if (count_desc.params.size() != 1 || count_desc.ret != Type::Unsigned)
            Fail(stmt.value->loc, "'" + count_desc.name + "' must take no arguments and return an unsigned to be used in a loop");
        if (get_desc.params.size() != 2 || get_desc.params[1] != Type::Unsigned || get_desc.ret == Type::Void)
            Fail(stmt.value->loc, "'" + get_desc.name + "' must take an unsigned index and return the element to be used in a loop");
        const TypeRef element {get_desc.ret, get_desc.ret_class};
        ExpectType(stmt.type.loc, element, type, "the elements of the loop");

        const auto count = mNextReg;
        const auto index = static_cast<uint16_t>(count + 1);
        const auto var   = static_cast<uint16_t>(count + 2);
        mNextReg = static_cast<uint16_t>(var + 1);
        NoteReg(mNextReg);
        AddLocal(stmt.loc, stmt.name, type, var, true);
        mLocalsTop = mNextReg;

        mLoc = stmt.value->loc;
        if (NeedsNilCheck(list_type))
            mAsm.Emit(Op::NILCHECK, list);
        // count = object:Count()
        const auto window = mNextReg;
        NoteReg(window + 2u);
        mAsm.Emit(Op::MOV, window, list);
        mAsm.Emit(Op::CALL_NATIVE, count, count_native, window);
        mAsm.EmitImm(Op::LOADI, index, 0);

        auto top = mAsm.NewLabel();
        auto end = mAsm.NewLabel();
        mAsm.Bind(top);
        // the loop ends when count <= index
        mAsm.Branch(Op::JLE_U, count, index, end);
        // name = object:Get(index)
        mAsm.Emit(Op::MOV, window, list);
        mAsm.Emit(Op::MOV, window + 1u, index);
        mAsm.Emit(Op::CALL_NATIVE, var, get_native, window);

        auto next = mAsm.NewLabel();
        mLoops.push_back(Loop{end, next});
        CompileBlock(stmt.blocks[0]);
        mLoops.pop_back();
        mAsm.Bind(next);

        mLoc = stmt.loc;
        mNextReg = mLocalsTop;
        // index < count here so the index can't wrap around
        mAsm.Emit(Op::ADDI_I, index, index, 1);
        mAsm.Jump(top);
        mAsm.Bind(end);
        PopScope(scope);
    }

    void CompileReturn(const ast::Stmt& stmt)
    {
        if (mReturnType.type == Type::Void)
        {
            if (stmt.value)
                Fail(stmt.loc, "this function doesn't return a value");
            mAsm.Emit(Op::RET0);
            return;
        }
        if (!stmt.value)
            Fail(stmt.loc, "this function must return a " + Describe(mReturnType));
        mWantedRead = (stmt.value->kind == ast::ExprKind::Field || stmt.value->kind == ast::ExprKind::Index) ? &mReturnType : nullptr;
        auto value = Eval(*stmt.value);
        mWantedRead = nullptr;
        Adapt(value, mReturnType, stmt.value->loc);
        ExpectType(stmt.value->loc, value.type, mReturnType, "the returned value");
        auto reg = Reg(value);
        // the object that a script variable keeps is not given away: the caller gets a copy
        if (stmt.value->kind == ast::ExprKind::Name && !FindLocal(stmt.value->text) && FindGlobal(stmt.value->text))
        {
            reg = CopyValueObject(stmt.value->loc, value.type, reg);
        }
        const auto width = Slots(value.type);
        if (width > 1)
        {
            // the matrix is returned in the first registers of the frame
            EmitMoveN(0, reg, width);
            mAsm.Emit(Op::RET, 0);
            return;
        }
        mAsm.Emit(Op::RET, reg);
    }

    void CompileBreak(const ast::Stmt& stmt)
    {
        if (mLoops.empty())
            Fail(stmt.loc, "'break' is not inside a loop");
        mAsm.Jump(mLoops.back().end);
    }

    void CompileContinue(const ast::Stmt& stmt)
    {
        if (mLoops.empty())
            Fail(stmt.loc, "'continue' is not inside a loop");
        mAsm.Jump(mLoops.back().next);
    }

    // --- conditions ---
    static bool IsComparison(ast::BinaryOp op)
    {
        switch (op)
        {
            case ast::BinaryOp::Eq: case ast::BinaryOp::Ne: case ast::BinaryOp::Lt:
            case ast::BinaryOp::Le: case ast::BinaryOp::Gt: case ast::BinaryOp::Ge:
                return true;
            default:
                return false;
        }
    }

    // Generate a jump to the target if the condition is the given value,
    // otherwise execution continues.
    void JumpIf(const ast::Expr& expr, bool when, Assembler::Label target)
    {
        const auto mark = mNextReg;
        if (expr.kind == ast::ExprKind::Unary && expr.unary_op == ast::UnaryOp::Not)
        {
            JumpIf(*expr.operands[0], !when, target);
            mNextReg = mark;
            return;
        }
        if (expr.kind == ast::ExprKind::Binary && expr.binary_op == ast::BinaryOp::And)
        {
            if (!when)
            {
                JumpIf(*expr.operands[0], false, target);
                JumpIf(*expr.operands[1], false, target);
            }
            else
            {
                auto skip = mAsm.NewLabel();
                JumpIf(*expr.operands[0], false, skip);
                JumpIf(*expr.operands[1], true, target);
                mAsm.Bind(skip);
            }
            mNextReg = mark;
            return;
        }
        if (expr.kind == ast::ExprKind::Binary && expr.binary_op == ast::BinaryOp::Or)
        {
            if (when)
            {
                JumpIf(*expr.operands[0], true, target);
                JumpIf(*expr.operands[1], true, target);
            }
            else
            {
                auto skip = mAsm.NewLabel();
                JumpIf(*expr.operands[0], true, skip);
                JumpIf(*expr.operands[1], false, target);
                mAsm.Bind(skip);
            }
            mNextReg = mark;
            return;
        }
        if (expr.kind == ast::ExprKind::Binary && IsComparison(expr.binary_op))
        {
            JumpIfCompare(expr, when, target);
            mNextReg = mark;
            return;
        }

        auto value = Eval(expr);
        if (value.type.type != Type::Bool)
            Fail(expr.loc, "the condition must be a bool but it is " + Describe(value.type));
        if (value.is_const)
        {
            if ((value.constant.i != 0) == when)
                mAsm.Jump(target);
        }
        else mAsm.Branch(when ? Op::JT : Op::JF, value.reg, target);
        mNextReg = mark;
    }

    // Comparisons of ints and floats become a single compare and branch.
    // The other comparisons produce a bool that is then tested.
    void JumpIfCompare(const ast::Expr& expr, bool when, Assembler::Label target)
    {
        const auto mark = mNextReg;
        auto lhs = Eval(*expr.operands[0]);
        auto rhs = Eval(*expr.operands[1]);

        // numbers without a type, and the constants that are computed here
        Value folded;
        if (PrepareOperands(expr, lhs, rhs, &folded))
        {
            if ((folded.constant.i != 0) == when)
                mAsm.Jump(target);
            mNextReg = mark;
            return;
        }

        const bool scalar = lhs.type == rhs.type &&
                            (lhs.type.type == Type::Int || lhs.type.type == Type::Unsigned || lhs.type.type == Type::Float || lhs.type.type == Type::Double) &&
                            !(lhs.is_const && rhs.is_const);
        if (!scalar)
        {
            auto value = BinaryFromValues(expr, lhs, rhs, -1, mark);
            if (value.is_const)
            {
                if ((value.constant.i != 0) == when)
                    mAsm.Jump(target);
            }
            else mAsm.Branch(when ? Op::JT : Op::JF, value.reg, target);
            mNextReg = mark;
            return;
        }

        const auto a = Reg(lhs);
        const auto b = Reg(rhs);
        const bool is_int = lhs.type.type == Type::Int || lhs.type.type == Type::Unsigned;
        const bool is_unsigned = lhs.type.type == Type::Unsigned;
        using B = ast::BinaryOp;
        Op op = Op::NOP;
        bool swap = false;
        if (is_int)
        {
            // The equality is the same for both, the order has its own instructions.
            const Op lt = is_unsigned ? Op::JLT_U : Op::JLT_I;
            const Op le = is_unsigned ? Op::JLE_U : Op::JLE_I;
            switch (expr.binary_op)
            {
                case B::Eq: op = when ? Op::JEQ_I : Op::JNE_I; break;
                case B::Ne: op = when ? Op::JNE_I : Op::JEQ_I; break;
                // a < b is false when b <= a and so on
                case B::Lt: op = when ? lt : le; swap = !when; break;
                case B::Le: op = when ? le : lt; swap = !when; break;
                case B::Gt: op = when ? lt : le; swap = when;  break;
                case B::Ge: op = when ? le : lt; swap = when;  break;
                default: break;
            }
        }
        else if (lhs.type.type == Type::Double)
        {
            switch (expr.binary_op)
            {
                case B::Eq: op = when ? Op::JEQ_D : Op::JNE_D; break;
                case B::Ne: op = when ? Op::JNE_D : Op::JEQ_D; break;
                case B::Lt: op = when ? Op::JLT_D : Op::JNLT_D; break;
                case B::Le: op = when ? Op::JLE_D : Op::JNLE_D; break;
                case B::Gt: op = when ? Op::JLT_D : Op::JNLT_D; swap = true; break;
                case B::Ge: op = when ? Op::JLE_D : Op::JNLE_D; swap = true; break;
                default: break;
            }
        }
        else
        {
            // With floats "not less" is not the same as "greater or equal" because
            // of NaN so the instruction set has the negated branches.
            switch (expr.binary_op)
            {
                case B::Eq: op = when ? Op::JEQ_F : Op::JNE_F; break;
                case B::Ne: op = when ? Op::JNE_F : Op::JEQ_F; break;
                case B::Lt: op = when ? Op::JLT_F : Op::JNLT_F; break;
                case B::Le: op = when ? Op::JLE_F : Op::JNLE_F; break;
                case B::Gt: op = when ? Op::JLT_F : Op::JNLT_F; swap = true; break;
                case B::Ge: op = when ? Op::JLE_F : Op::JNLE_F; swap = true; break;
                default: break;
            }
        }
        mAsm.Branch(op, swap ? b : a, swap ? a : b, target);
        mNextReg = mark;
    }

    // Where to report a problem with a call. The call expression itself is
    // at its opening parenthesis, the name of the function is where people look.
    static SourceLoc CallLoc(const ast::Expr& call)
    {
        if (call.kind == ast::ExprKind::Call)
        {
            const auto& callee = *call.operands[0];
            if (callee.kind == ast::ExprKind::Name)
                return callee.loc;
            if (callee.kind == ast::ExprKind::Field)
                return callee.operands[0]->loc;
        }
        return call.loc;
    }

    // --- expressions ---
    Value Eval(const ast::Expr& expr, int hint = -1, bool allow_void = false)
    {
        mLoc = expr.loc;
        Value value;
        switch (expr.kind)
        {
            case ast::ExprKind::Int:
                value = MakeUntypedInt(expr.loc, static_cast<int64_t>(expr.int_value));
                break;
            case ast::ExprKind::Unsigned:
                value = MakeConst(Type::Unsigned, MakeSlot(static_cast<uint32_t>(expr.int_value)));
                break;
            case ast::ExprKind::Float:
                value = MakeUntypedFloat(expr.float_value);
                break;
            case ast::ExprKind::Bool:
                value = MakeConst(Type::Bool, MakeSlot(expr.bool_value));
                break;
            case ast::ExprKind::String:
                value = MakeConst(Type::String, MakeSlot(InternString(expr.text)));
                break;
            case ast::ExprKind::Nil:
                value = MakeConst(Type::Object, MakeSlot(0));
                break;
            case ast::ExprKind::Name:
                value = EvalName(expr, hint);
                break;
            case ast::ExprKind::Field:
                value = EvalField(expr, hint);
                break;
            case ast::ExprKind::Index:
                value = EvalElement(expr, hint, std::exchange(mWantedRead, nullptr));
                break;
            case ast::ExprKind::Call:
                value = EvalCall(expr, hint);
                break;
            case ast::ExprKind::MethodCall:
                value = EvalMethodCall(expr, hint);
                break;
            case ast::ExprKind::Unary:
                value = EvalUnary(expr, hint);
                break;
            case ast::ExprKind::Binary:
                value = EvalBinary(expr, hint);
                break;
            case ast::ExprKind::Cast:
                value = EvalCast(expr, hint);
                break;
            case ast::ExprKind::Object:
                value = EvalObject(expr, nullptr, hint);
                break;
            case ast::ExprKind::FieldInit:
                BUG("A field initializer is only a part of '{ ... }'.");
        }
        if (value.type.type == Type::Void && !allow_void)
            Fail(CallLoc(expr), "this call doesn't return a value");
        return value;
    }

    Value EvalName(const ast::Expr& expr, int hint)
    {
        if (const auto* local = FindLocal(expr.text))
            return InReg(local->type, local->reg);
        if (const auto* global = FindGlobal(expr.text))
        {
            const auto mark = mNextReg;
            if (IsContainer(global->type))
            {
                // the address of the array in the storage of the script variables
                const auto where = FinishDest(hint, mark);
                mAsm.Emit(Op::ARR_GADDR, where, global->index);
                return InReg(global->type, where);
            }
            const auto dest = FinishDestN(hint, mark, Slots(global->type));
            for (unsigned i=0; i<Slots(global->type); ++i)
                mAsm.Emit(Op::LOADG, dest + i, global->index + i);
            return InReg(global->type, dest);
        }
        uint32_t host = 0;
        if (mRegistry->FindGlobal(expr.text, &host))
        {
            const auto mark = mNextReg;
            const auto dest = FinishDest(hint, mark);
            mAsm.Emit(Op::LOADH, dest, host);
            return InReg(TypeRef{Type::Object, mRegistry->GetGlobal(host).cls}, dest);
        }
        if (const auto* en = mRegistry->FindEnum(expr.text))
            Fail(expr.loc, "'" + expr.text + "' is an enum, use one of its values like " + expr.text + "." + en->values.front().name);
        if (FindImport(expr.text))
            Fail(expr.loc, "'" + expr.text + "' is an imported script, call its functions like " + expr.text + ".Name(...)");
        if (FindFunction(expr.text))
            Fail(expr.loc, "'" + expr.text + "' is a function, call it with parentheses");
        if (mRegistry->IsLibrary(expr.text))
            Fail(expr.loc, "'" + expr.text + "' is a library, use it like " + expr.text + ".name");
        Fail(expr.loc, "unknown name '" + expr.text + "'");
    }

    // Is the expression a script variable that is a struct, or a field of one (and so on)? Then
    // the variable and the number of the first slot of the field in it.
    bool GlobalStructPath(const ast::Expr& expr, const GlobalVar** root, unsigned* offset, TypeRef* type)
    {
        if (expr.kind == ast::ExprKind::Name)
        {
            if (FindLocal(expr.text))
                return false;
            const auto* var = FindGlobal(expr.text);
            if (!var || var->type.type != Type::Struct)
                return false;
            *root   = var;
            *offset = 0;
            *type   = var->type;
            return true;
        }
        if (expr.kind != ast::ExprKind::Field)
            return false;
        if (!GlobalStructPath(*expr.operands[0], root, offset, type) || type->type != Type::Struct)
            return false;
        const auto* field = static_cast<const StructInfo*>(type->cls)->FindField(expr.text);
        if (!field)
            return false;
        *offset += field->slot;
        *type    = field->type;
        return true;
    }

    // The lane of a vector that a field name refers to.
    unsigned Lane(SourceLoc loc, Type type, const std::string& name)
    {
        unsigned lane = 99;
        if (name == "x") lane = 0;
        else if (name == "y") lane = 1;
        else if (name == "z") lane = 2;
        else if (name == "w") lane = 3;
        if (lane >= VectorSize(type))
            Fail(loc, std::string("the type '") + TypeName(type) + "' has no field '" + name + "'");
        return lane;
    }

    // A.B.C where all the parts are names: the text with the dots.
    static bool DottedName(const ast::Expr& expr, std::string* name)
    {
        if (expr.kind == ast::ExprKind::Name)
        {
            *name = expr.text;
            return true;
        }
        if (expr.kind != ast::ExprKind::Field || !DottedName(*expr.operands[0], name))
            return false;
        *name += "." + expr.text;
        return true;
    }

    // Fruits.Banana, Entity.Flags.Visible : a value of an enum of the host. It is a constant.
    bool TryEnumValue(const ast::Expr& expr, Value* value)
    {
        std::string prefix;
        if (!DottedName(*expr.operands[0], &prefix))
            return false;
        const auto* desc = mRegistry->FindEnum(prefix);
        if (!desc)
            return false;
        const auto* item = Registry::FindEnumValue(*desc, expr.text);
        if (!item)
        {
            std::string names;
            for (size_t i=0; i<desc->values.size(); ++i)
                names += (i ? ", " : "") + desc->values[i].name;
            Fail(expr.loc, "the enum '" + desc->name + "' has no value '" + expr.text + "' (the values are: " + names + ")");
        }
        *value = MakeConst(Type::Enum, MakeSlot(static_cast<int32_t>(static_cast<uint32_t>(item->value))));
        value->type.cls = desc->tag;
        return true;
    }

    Value EvalField(const ast::Expr& expr, int hint)
    {
        const TypeRef* wanted = std::exchange(mWantedRead, nullptr);
        if (IsElementPath(expr))
            return EvalElement(expr, hint, wanted);
        {
            Value enum_value;
            if (TryEnumValue(expr, &enum_value))
                return enum_value;
        }
        const auto& object = *expr.operands[0];
        if (object.kind == ast::ExprKind::Name && mRegistry->IsLibrary(object.text) && !FindLocal(object.text))
        {
            if (const auto* constant = mRegistry->FindConstant(object.text, expr.text))
                return MakeUntypedFloat(constant->value);
            if (!mRegistry->FindFunctions(object.text, expr.text).empty())
                Fail(expr.loc, "'" + object.text + "." + expr.text + "' is a function, call it with parentheses");
            Fail(expr.loc, "unknown member '" + object.text + "." + expr.text + "'");
        }
        if (object.kind == ast::ExprKind::Name && FindImport(object.text))
            Fail(expr.loc, "'" + object.text + "' is an imported script, call its functions like " + object.text + "." + expr.text + "(...)");
        // a field of a struct that is a script variable: only the slots of the field are loaded
        {
            const GlobalVar* root = nullptr;
            unsigned offset = 0;
            TypeRef field_type;
            if (GlobalStructPath(expr, &root, &offset, &field_type))
            {
                const auto mark = mNextReg;
                const auto dest = FinishDestN(hint, mark, Slots(field_type));
                for (unsigned i=0; i<Slots(field_type); ++i)
                    mAsm.Emit(Op::LOADG, dest + i, root->index + offset + i);
                return InReg(field_type, dest);
            }
        }
        const auto mark = mNextReg;
        auto value = Eval(object);
        if (value.type.type == Type::Struct)
        {
            // the registers of the field are some of the registers of the struct
            const auto* info = static_cast<const StructInfo*>(value.type.cls);
            const auto* field = info->FindField(expr.text);
            if (!field)
                Fail(expr.loc, NoFieldMessage(*info, expr.text));
            return InReg(field->type, static_cast<uint16_t>(value.reg + field->slot));
        }
        if (value.type.type == Type::Object)
        {
            if (!IsSelf(value.type))
                return EvalObjectField(expr, value, hint, mark, wanted);
            return EvalProperty(expr, value, hint, mark);
        }
        if (!IsVector(value.type.type))
            Fail(expr.loc, "the type '" + Describe(value.type) + "' has no field '" + expr.text + "'");
        const auto lane = Lane(expr.loc, value.type.type, expr.text);
        const auto src  = Reg(value);
        const auto dest = FinishDest(hint, mark);
        mAsm.Emit(Op::GET_LANE, dest, src, lane);
        return InReg(TypeRef{Type::Float, nullptr}, dest);
    }

    // --- properties of the object that the script runs for ---
    // The property of the host's description, and the number that the program has for it.
    struct PropertyRef {
        Property* property = nullptr;
        uint32_t number = 0;
        TypeRef type;
    };

    PropertyRef FindProperty(SourceLoc loc, const std::string& name)
    {
        for (size_t i=0; i<mSelf->properties.size(); ++i)
        {
            if (mSelf->properties[i]->GetName() != name)
                continue;
            auto* property = mSelf->properties[i].get();
            // the host describes its own class, the mistakes here are the host's
            ASSERT(property->GetSelfClass() == mSelfClass);
            if (property->GetType() == Type::Object)
            {
                const auto* cls = mRegistry->GetClass(property->GetClass());
                ASSERT(cls && Has(cls->usage, Usage::Value));
            }
            PropertyRef ref;
            ref.property = property;
            ref.type     = TypeRef {property->GetType(), property->GetClass()};
            const auto it = mUsedProperties.find(i);
            if (it != mUsedProperties.end())
                ref.number = it->second;
            else
            {
                if (mProgram.properties.size() >= 0x7fff)
                    Fail(loc, "the script uses too many properties");
                ref.number = static_cast<uint32_t>(mProgram.properties.size());
                mProgram.properties.push_back(mSelf->properties[i]);
                mUsedProperties[i] = ref.number;
            }
            return ref;
        }
        for (const auto& property : mSelf->unsupported)
        {
            if (property.name == name)
                Fail(loc, "the property '" + name + "' has the type '" + property.type_name + "' which is not supported yet");
        }
        Fail(loc, "there is no property '" + name + "'");
    }

    // A property that is used as a whole value must not be an array, and one that is used with an index must be.
    void CheckPropertyShape(SourceLoc loc, const PropertyRef& ref, bool element) const
    {
        const auto& property = *ref.property;
        if (property.IsArray() && !element)
            Fail(loc, "the property '" + property.GetName() + "' is an array of " + std::to_string(property.GetArraySize()) +
                 " elements, use an index: " + property.GetName() + "[0]");
        if (!property.IsArray() && element)
            Fail(loc, "the property '" + property.GetName() + "' is not an array");
    }

    // Read (or write) the property. The object, the index of the element for an array and then
    // the new value are in the registers from base on. The result is in dest.
    void EmitPropertyCall(const PropertyRef& ref, bool write, uint16_t dest, uint16_t base)
    {
        mAsm.Emit(Op::CALL_PROP, dest, static_cast<uint16_t>((ref.number << 1) | (write ? 1u : 0u)), base);
    }

    // The index of an element: it must be an unsigned number and inside the array when the compiler knows it.
    uint16_t EvalPropertyIndex(const ast::Expr& expr, const PropertyRef& ref)
    {
        auto index = Eval(expr);
        const TypeRef index_type {Type::Unsigned, nullptr};
        Adapt(index, index_type, expr.loc);
        ExpectType(expr.loc, index.type, index_type, "the index of the property '" + ref.property->GetName() + "'");
        if (index.is_const && index.constant.u >= ref.property->GetArraySize())
            Fail(expr.loc, "the index " + std::to_string(index.constant.u) + " is out of range, the property '" +
                 ref.property->GetName() + "' has " + std::to_string(ref.property->GetArraySize()) + " elements");
        return Reg(index);
    }

    // The expressions of object.property[index] and object.property[index].x
    struct PropertyElement {
        const ast::Expr* object = nullptr;
        const ast::Expr* field  = nullptr;
        const ast::Expr* index  = nullptr;
        // the component of a vector or null
        const ast::Expr* lane   = nullptr;
    };

    bool MatchPropertyElement(const ast::Expr& expr, PropertyElement* match)
    {
        if (!mSelf)
            return false;
        const ast::Expr* index = &expr;
        match->lane = nullptr;
        if (index->kind == ast::ExprKind::Field && index->operands[0]->kind == ast::ExprKind::Index)
        {
            match->lane = index;
            index = index->operands[0].get();
        }
        if (index->kind != ast::ExprKind::Index)
            return false;
        const auto& field = *index->operands[0];
        if (field.kind != ast::ExprKind::Field || field.operands[0]->kind != ast::ExprKind::Name)
            return false;
        const auto* local = FindLocal(field.operands[0]->text);
        if (!local || !IsSelf(local->type))
            return false;
        match->object = field.operands[0].get();
        match->field  = &field;
        match->index  = index->operands[1].get();
        return true;
    }

    // object.property
    Value EvalProperty(const ast::Expr& expr, Value& object, int hint, uint16_t mark)
    {
        const auto ref = FindProperty(expr.loc, expr.text);
        CheckPropertyShape(expr.loc, ref, false);

        const auto obj  = Reg(object);
        const auto base = mNextReg;
        NoteReg(base + 1u);
        mAsm.Emit(Op::MOV, base, obj);
        const auto dest = FinishDestN(hint, mark, Slots(ref.type));
        mLoc = expr.loc;
        EmitPropertyCall(ref, false, dest, base);
        return InReg(ref.type, dest);
    }

    // object.property[index], object.property[index].x
    Value EvalPropertyElement(const ast::Expr& expr, const PropertyElement& match, int hint)
    {
        const auto mark = mNextReg;
        const auto ref = FindProperty(match.field->loc, match.field->text);
        CheckPropertyShape(match.field->loc, ref, true);
        auto object = Eval(*match.object);
        const auto obj = Reg(object);
        const auto idx = EvalPropertyIndex(*match.index, ref);

        const auto base = mNextReg;
        NoteReg(base + 2u);
        mAsm.Emit(Op::MOV, base, obj);
        mAsm.Emit(Op::MOV, base + 1u, idx);
        mLoc = expr.loc;
        if (!match.lane)
        {
            const auto dest = FinishDestN(hint, mark, Slots(ref.type));
            EmitPropertyCall(ref, false, dest, base);
            return InReg(ref.type, dest);
        }
        if (!IsVector(ref.type.type))
            Fail(match.lane->loc, "the type '" + Describe(ref.type) + "' has no field '" + match.lane->text + "'");
        const auto lane = Lane(match.lane->loc, ref.type.type, match.lane->text);
        // the vector is the result of the call
        EmitPropertyCall(ref, false, base, base);
        const auto dest = FinishDest(hint, mark);
        mAsm.Emit(Op::GET_LANE, dest, base, lane);
        return InReg(TypeRef {Type::Float, nullptr}, dest);
    }

    // local.property = value
    void CompileSetProperty(const ast::Stmt& stmt, const Local& local)
    {
        const auto& target = *stmt.target;
        const auto ref = FindProperty(target.loc, target.text);
        CheckPropertyShape(target.loc, ref, false);
        if (ref.property->IsReadOnly())
            Fail(target.loc, "the property '" + ref.property->GetName() + "' is read-only");

        const auto base = mNextReg;
        const auto slots = Slots(ref.type);
        NoteReg(base + 1u + slots);
        mAsm.Emit(Op::MOV, base, local.reg);
        // the value is computed straight into the argument
        mNextReg = static_cast<uint16_t>(base + 1);
        const auto got = EvalTo(*stmt.value, static_cast<uint16_t>(base + 1), &ref.type);
        ExpectType(stmt.value->loc, got, ref.type, "the value assigned to '" + ref.property->GetName() + "'");
        mNextReg = static_cast<uint16_t>(base + 1 + slots);
        mLoc = target.loc;
        EmitPropertyCall(ref, true, base, base);
    }

    // local.property.x = value: the component of a vector property. The
    // vector is read, the component is changed and the vector is written back.
    void CompileSetPropertyLane(const ast::Stmt& stmt, const Local& local)
    {
        const auto& target = *stmt.target;
        const auto& property_expr = *target.operands[0];
        const auto ref = FindProperty(property_expr.loc, property_expr.text);
        CheckPropertyShape(property_expr.loc, ref, false);
        if (!IsVector(ref.type.type))
            Fail(target.loc, "the type '" + Describe(ref.type) + "' has no field '" + target.text + "'");
        if (ref.property->IsReadOnly())
            Fail(property_expr.loc, "the property '" + ref.property->GetName() + "' is read-only");
        const auto lane = Lane(target.loc, ref.type.type, target.text);
        EmitSetPropertyLane(stmt, ref, local.reg, 0, false, lane);
    }

    // object.property[index] = value, object.property[index].x = value
    void CompileSetPropertyElement(const ast::Stmt& stmt, const PropertyElement& match)
    {
        const auto ref = FindProperty(match.field->loc, match.field->text);
        CheckPropertyShape(match.field->loc, ref, true);
        const auto& name = ref.property->GetName();
        if (match.lane && !IsVector(ref.type.type))
            Fail(match.lane->loc, "the type '" + Describe(ref.type) + "' has no field '" + match.lane->text + "'");
        if (ref.property->IsReadOnly())
            Fail(match.field->loc, "the property '" + name + "' is read-only");
        auto object = Eval(*match.object);
        const auto obj = Reg(object);
        const auto idx = EvalPropertyIndex(*match.index, ref);
        if (match.lane)
        {
            EmitSetPropertyLane(stmt, ref, obj, idx, true, Lane(match.lane->loc, ref.type.type, match.lane->text));
            return;
        }
        const auto base = mNextReg;
        const auto slots = Slots(ref.type);
        NoteReg(base + 2u + slots);
        mAsm.Emit(Op::MOV, base, obj);
        mAsm.Emit(Op::MOV, base + 1u, idx);
        mNextReg = static_cast<uint16_t>(base + 2);
        const auto got = EvalTo(*stmt.value, static_cast<uint16_t>(base + 2), &ref.type);
        ExpectType(stmt.value->loc, got, ref.type, "the value assigned to '" + name + "'");
        mNextReg = static_cast<uint16_t>(base + 2 + slots);
        mLoc = stmt.loc;
        EmitPropertyCall(ref, true, base, base);
    }

    // Read the vector of the property, change one component and write it back. The registers hold the
    // object and the index of the element (when the property is an array).
    void EmitSetPropertyLane(const ast::Stmt& stmt, const PropertyRef& ref, uint16_t obj, uint16_t idx, bool element, unsigned lane)
    {
        const unsigned args = element ? 2u : 1u;
        // the vector is the result of the read
        const auto vec = mNextReg;
        NoteReg(vec + args);
        mAsm.Emit(Op::MOV, vec, obj);
        if (element)
            mAsm.Emit(Op::MOV, vec + 1u, idx);
        mLoc = stmt.loc;
        EmitPropertyCall(ref, false, vec, vec);

        mNextReg = static_cast<uint16_t>(vec + 1);
        const auto value = static_cast<uint16_t>(vec + 1);
        const TypeRef lane_type = TypeRef{Type::Float, nullptr};
        const auto got = EvalTo(*stmt.value, value, &lane_type);
        ExpectType(stmt.value->loc, got, lane_type, "the value assigned to '" + stmt.target->text + "'");
        mNextReg = static_cast<uint16_t>(value + 1);
        mAsm.Emit(Op::SET_LANE, vec, value, lane);

        // the arguments of the write
        const auto base = mNextReg;
        NoteReg(base + args + 1u);
        mAsm.Emit(Op::MOV, base, obj);
        if (element)
            mAsm.Emit(Op::MOV, base + 1u, idx);
        mAsm.Emit(Op::MOV, base + args, vec);
        EmitPropertyCall(ref, true, base, base);
    }

    // --- operators ---
    // reference as Class: the reference to the object as the class that derives from the class of the reference.
    // It is nil when the object is not of the class. (The result is a reference to the same object and it is
    // nil when the reference is.)
    Value EvalCast(const ast::Expr& expr, int hint)
    {
        const auto mark = mNextReg;
        auto value = Eval(*expr.operands[0]);
        if (!IsRefType(value.type))
            Fail(expr.loc, "'as' needs a reference to an object (a type that ends with Ref), not " + Describe(value.type));
        const auto* target = mRegistry->FindClass(expr.text) ? mRegistry->GetClass(mRegistry->FindClass(expr.text)) : nullptr;
        if (!target || target->kind != Kind::Class || !Has(target->usage, Usage::Ref))
        {
            if (target && target->kind == Kind::Ref)
                Fail(expr.loc, "the class of the cast is written without Ref: as " + mRegistry->GetClass(target->target)->name);
            Fail(expr.loc, "'" + expr.text + "' is not a class that references to objects can be cast to");
        }
        const auto* ref = mRegistry->FindRefClass(target->tag);
        ASSERT(ref);
        const TypeRef result {Type::Object, ref->tag};
        const auto source = mRegistry->BaseClass(HostClassOf(value.type));
        // a cast to the class itself or to a class above it changes nothing
        if (mRegistry->IsA(source, target->tag))
        {
            value.type = result;
            return value;
        }
        if (!mRegistry->IsA(target->tag, source))
            Fail(expr.loc, "cannot cast " + Describe(value.type) + " to " + ref->name + ", " + target->name + " does not derive from " +
                 *mRegistry->ClassName(source));
        uint32_t native = 0;
        if (!mRegistry->FindCast(target->tag, &native))
            Fail(expr.loc, "'" + target->name + "' cannot be cast to");
        const auto obj  = Reg(value);
        const auto base = mNextReg;
        NoteReg(base + 1u);
        mLoc = expr.loc;
        mAsm.Emit(Op::MOV, base, obj);
        const auto dest = FinishDest(hint, mark);
        mAsm.Emit(Op::CALL_NATIVE, dest, native, base);
        return InReg(result, dest);
    }

    Value EvalUnary(const ast::Expr& expr, int hint)
    {
        const auto& operand_expr = *expr.operands[0];
        const auto mark = mNextReg;

        if (expr.unary_op == ast::UnaryOp::Negate)
        {
            auto value = Eval(operand_expr);
            // the negative of a number that has no type has no type either
            if (value.is_const && value.untyped)
                return value.untyped_float ? MakeUntypedFloat(-value.dval) : MakeUntypedInt(expr.loc, -value.ival);
            switch (value.type.type)
            {
                case Type::Int:
                    if (value.is_const)
                        return MakeConst(Type::Int, MakeSlot(static_cast<int32_t>(0u - static_cast<uint32_t>(value.constant.i))));
                    return Unary(Op::NEG_I, value, hint, mark);
                case Type::Float:
                    if (value.is_const)
                        return MakeConst(Type::Float, MakeSlot(-value.constant.f));
                    return Unary(Op::NEG_F, value, hint, mark);
                case Type::Double:
                    if (value.is_const)
                        return MakeConst(Type::Double, MakeSlot(-value.constant.d));
                    return Unary(Op::NEG_D, value, hint, mark);
                case Type::Vec2: case Type::Vec3: case Type::Vec4:
                    return Unary(Op::NEG_V, value, hint, mark);
                case Type::Mat2: case Type::Mat3: case Type::Mat4:
                    return Unary(MatrixOp(Op::M_NEG_2, value.type.type), value, hint, mark);
                case Type::Object:
                {
                    std::vector<Value> operands {value};
                    return EvalOperator(expr, Operator::Negate, operands, hint, mark);
                }
                default:
                    Fail(expr.loc, "cannot negate " + Describe(value.type));
            }
        }

        if (expr.unary_op == ast::UnaryOp::BitNot)
        {
            auto value = Eval(operand_expr);
            // the complement of a number that has no type has no type either
            if (value.is_const && value.untyped && !value.untyped_float)
                return MakeUntypedInt(expr.loc, ~value.ival);
            if (value.type.type != Type::Int && value.type.type != Type::Unsigned)
                Fail(expr.loc, "'~' needs an int or an unsigned but the value is " + Describe(value.type));
            if (value.is_const)
                return MakeConst(value.type.type, MakeSlot(static_cast<int32_t>(~static_cast<uint32_t>(value.constant.i))));
            return Unary(Op::BNOT, value, hint, mark);
        }

        auto value = Eval(operand_expr);
        if (value.type.type != Type::Bool)
            Fail(expr.loc, "'not' needs a bool but the value is " + Describe(value.type));
        if (value.is_const)
            return MakeConst(Type::Bool, MakeSlot(value.constant.i == 0));
        return Unary(Op::NOT, value, hint, mark);
    }

    Value Unary(Op op, Value& value, int hint, uint16_t mark)
    {
        const auto src  = Reg(value);
        const auto dest = FinishDestN(hint, mark, Slots(value.type));
        mAsm.Emit(op, dest, src);
        return InReg(value.type, dest);
    }

    struct BinaryOpInfo {
        Op op = Op::NOP;
        TypeRef result;
        // the operands are in the opposite order in the instruction
        bool swap = false;
    };

    [[noreturn]]
    void BadOperands(const ast::Expr& expr, const TypeRef& lhs, const TypeRef& rhs)
    {
        std::string message = std::string("the operator '") + ast::BinaryOpName(expr.binary_op) +
                              "' cannot be used with " + Describe(lhs) + " and " + Describe(rhs);
        const auto is_number = [](Type type) {
            return type == Type::Int || type == Type::Unsigned || type == Type::Float || type == Type::Double;
        };
        if (expr.binary_op == ast::BinaryOp::Concat && (lhs.type == Type::String || rhs.type == Type::String) &&
            lhs != rhs && (is_number(lhs.type) || is_number(rhs.type) || lhs.type == Type::Bool || rhs.type == Type::Bool))
            message += ", convert the other one with tostring(...)";
        else if ((expr.binary_op == ast::BinaryOp::Shl || expr.binary_op == ast::BinaryOp::Shr) &&
                 (lhs.type == Type::Int || rhs.type == Type::Int))
            message += ", the shifts are for unsigned values only and the count is an unsigned too, convert with unsigned(...)";
        else if (is_number(lhs.type) && is_number(rhs.type) && lhs != rhs)
            message += ", convert one of them first, for example with float(...) or int(...)";
        Fail(expr.loc, message);
    }

    BinaryOpInfo PickBinaryOp(const ast::Expr& expr, const TypeRef& l, const TypeRef& r)
    {
        using B = ast::BinaryOp;
        BinaryOpInfo info;
        const auto t = l.type;
        const bool same = l == r;
        const TypeRef boolean {Type::Bool, nullptr};

        const auto arithmetic = [&](Op i, Op u, Op f, Op d) {
            if (!same)
                BadOperands(expr, l, r);
            info.result = l;
            if (t == Type::Int) info.op = i;
            else if (t == Type::Unsigned) info.op = u;
            else if (t == Type::Float) info.op = f;
            else if (t == Type::Double) info.op = d;
            else BadOperands(expr, l, r);
        };

        switch (expr.binary_op)
        {
            case B::Add:
            case B::Sub: {
                const bool add = expr.binary_op == B::Add;
                if (IsMatrix(t) && same)
                {
                    info.op = MatrixOp(add ? Op::M_ADD_2 : Op::M_SUB_2, t);
                    info.result = l;
                    break;
                }
                if (IsVector(t) && same)
                {
                    info.op = add ? Op::ADD_V : Op::SUB_V;
                    info.result = l;
                    break;
                }
                arithmetic(add ? Op::ADD_I : Op::SUB_I, add ? Op::ADD_U : Op::SUB_U, add ? Op::ADD_F : Op::SUB_F,
                           add ? Op::ADD_D : Op::SUB_D);
                break;
            }
            case B::Mul:
                if (IsMatrix(t) && r.type == Type::Float)
                {
                    info.op = MatrixOp(Op::M_MULF_2, t);
                    info.result = l;
                    break;
                }
                if (t == Type::Float && IsMatrix(r.type))
                {
                    info.op = MatrixOp(Op::M_MULF_2, r.type);
                    info.result = r;
                    info.swap = true;
                    break;
                }
                if (IsMatrix(t) && same)
                {
                    info.op = MatrixOp(Op::M_MUL_2, t);
                    info.result = l;
                    break;
                }
                // the matrix times a vector that is a column of it
                if (IsMatrix(t) && r.type == ColumnType(t))
                {
                    info.op = MatrixOp(Op::M_MULV_2, t);
                    info.result = r;
                    break;
                }
                if (IsVector(t) && r.type == Type::Float)
                {
                    info.op = Op::MUL_VF;
                    info.result = l;
                    break;
                }
                if (t == Type::Float && IsVector(r.type))
                {
                    info.op = Op::MUL_VF;
                    info.result = r;
                    info.swap = true;
                    break;
                }
                if (IsVector(t) && same)
                {
                    info.op = Op::MUL_V;
                    info.result = l;
                    break;
                }
                arithmetic(Op::MUL_I, Op::MUL_U, Op::MUL_F, Op::MUL_D);
                break;
            case B::Div:
                if (IsMatrix(t) && r.type == Type::Float)
                {
                    info.op = MatrixOp(Op::M_DIVF_2, t);
                    info.result = l;
                    break;
                }
                if (IsVector(t) && r.type == Type::Float)
                {
                    info.op = Op::DIV_VF;
                    info.result = l;
                    break;
                }
                if (IsVector(t) && same)
                {
                    info.op = Op::DIV_V;
                    info.result = l;
                    break;
                }
                arithmetic(Op::DIV_I, Op::DIV_U, Op::DIV_F, Op::DIV_D);
                break;
            case B::Mod:
                arithmetic(Op::MOD_I, Op::MOD_U, Op::FMOD_F, Op::FMOD_D);
                break;
            case B::BitAnd:
            case B::BitOr:
            case B::BitXor:
                // the same instruction for both types, the bits are the same
                if (!same || (t != Type::Int && t != Type::Unsigned))
                    BadOperands(expr, l, r);
                info.op = expr.binary_op == B::BitAnd ? Op::BAND : expr.binary_op == B::BitOr ? Op::BOR : Op::BXOR;
                info.result = l;
                break;
            case B::Shl:
            case B::Shr:
                // only for the unsigned, the count has the type of the value that is shifted
                if (!same || t != Type::Unsigned)
                    BadOperands(expr, l, r);
                info.op = expr.binary_op == B::Shl ? Op::SHL_U : Op::SHR_U;
                info.result = l;
                break;
            case B::Concat:
                if (l.type != Type::String || !same)
                    BadOperands(expr, l, r);
                info.op     = Op::CONCAT;
                info.result = l;
                break;
            case B::Eq:
            case B::Ne: {
                const bool eq = expr.binary_op == B::Eq;
                if (l.type == Type::Object && r.type == Type::Object)
                {
                    // objects are equal when they are the same object, nil is an
                    // object too.
                    if (!(same || Assignable(l, r) || Assignable(r, l)))
                        BadOperands(expr, l, r);
                    info.result = boolean;
                    info.op = eq ? Op::EQ_P : Op::NE_P;
                    break;
                }
                if (!same)
                    BadOperands(expr, l, r);
                info.result = boolean;
                if (t == Type::Int || t == Type::Unsigned || t == Type::Bool || t == Type::Enum)
                    info.op = eq ? Op::EQ_I : Op::NE_I;
                else if (t == Type::Float)
                    info.op = eq ? Op::EQ_F : Op::NE_F;
                else if (t == Type::Double)
                    info.op = eq ? Op::EQ_D : Op::NE_D;
                else if (t == Type::String)
                    info.op = eq ? Op::EQ_S : Op::NE_S;
                else BadOperands(expr, l, r);
                break;
            }
            case B::Lt:
            case B::Le:
            case B::Gt:
            case B::Ge: {
                if (!same)
                    BadOperands(expr, l, r);
                const bool less = expr.binary_op == B::Lt || expr.binary_op == B::Gt;
                info.result = boolean;
                // a > b is b < a
                info.swap = expr.binary_op == B::Gt || expr.binary_op == B::Ge;
                if (t == Type::Int)
                    info.op = less ? Op::LT_I : Op::LE_I;
                else if (t == Type::Unsigned)
                    info.op = less ? Op::LT_U : Op::LE_U;
                else if (t == Type::Float)
                    info.op = less ? Op::LT_F : Op::LE_F;
                else if (t == Type::Double)
                    info.op = less ? Op::LT_D : Op::LE_D;
                else if (t == Type::String)
                    info.op = less ? Op::LT_S : Op::LE_S;
                else BadOperands(expr, l, r);
                break;
            }
            default:
                BadOperands(expr, l, r);
        }
        return info;
    }

    Value EvalBinary(const ast::Expr& expr, int hint)
    {
        if (expr.binary_op == ast::BinaryOp::And || expr.binary_op == ast::BinaryOp::Or)
            return EvalLogical(expr, hint);

        const auto mark = mNextReg;
        auto lhs = Eval(*expr.operands[0]);
        auto rhs = Eval(*expr.operands[1]);
        return BinaryFromValues(expr, lhs, rhs, hint, mark);
    }

    // Numbers without a type take the type of the other operand. Two of them are
    // computed exactly at compile time, the result has no type either. Returns true
    // in that case and the result is in the folded.
    bool PrepareOperands(const ast::Expr& expr, Value& lhs, Value& rhs, Value* folded)
    {
        const bool lhs_open = lhs.is_const && lhs.untyped;
        const bool rhs_open = rhs.is_const && rhs.untyped;
        if (lhs_open && rhs_open && lhs.untyped_float == rhs.untyped_float)
        {
            if (FoldUntyped(expr, lhs, rhs, folded))
                return true;
        }
        else if (lhs_open && !rhs_open)
            Adapt(lhs, rhs.type, expr.operands[0]->loc);
        else if (rhs_open && !lhs_open)
            Adapt(rhs, lhs.type, expr.operands[1]->loc);
        return false;
    }

    bool FoldUntyped(const ast::Expr& expr, const Value& a, const Value& b, Value* out)
    {
        using B = ast::BinaryOp;
        const auto op = expr.binary_op;
        const auto overflow = [&]() { Fail(expr.loc, "the constant expression overflows"); };
        if (!a.untyped_float)
        {
            const int64_t x = a.ival;
            const int64_t y = b.ival;
            int64_t result = 0;
            switch (op)
            {
                case B::Add: if (AddOverflow(x, y, &result)) overflow(); *out = MakeUntypedInt(expr.loc, result); return true;
                case B::Sub: if (SubOverflow(x, y, &result)) overflow(); *out = MakeUntypedInt(expr.loc, result); return true;
                case B::Mul: if (MulOverflow(x, y, &result)) overflow(); *out = MakeUntypedInt(expr.loc, result); return true;
                case B::Div:
                    if (y == 0) Fail(expr.loc, "division by zero");
                    *out = MakeUntypedInt(expr.loc, x / y);
                    return true;
                case B::Mod:
                    if (y == 0) Fail(expr.loc, "division by zero");
                    *out = MakeUntypedInt(expr.loc, x % y);
                    return true;
                case B::Eq: *out = MakeConst(Type::Bool, MakeSlot(x == y)); return true;
                case B::Ne: *out = MakeConst(Type::Bool, MakeSlot(x != y)); return true;
                case B::Lt: *out = MakeConst(Type::Bool, MakeSlot(x <  y)); return true;
                case B::Le: *out = MakeConst(Type::Bool, MakeSlot(x <= y)); return true;
                case B::Gt: *out = MakeConst(Type::Bool, MakeSlot(x >  y)); return true;
                case B::Ge: *out = MakeConst(Type::Bool, MakeSlot(x >= y)); return true;
                case B::BitAnd: *out = MakeUntypedInt(expr.loc, x & y); return true;
                case B::BitOr:  *out = MakeUntypedInt(expr.loc, x | y); return true;
                case B::BitXor: *out = MakeUntypedInt(expr.loc, x ^ y); return true;
                case B::Shl:
                case B::Shr: {
                    // the shifts are for the unsigned: the number and the count must be
                    // numbers that an unsigned can be, and the bits that go away are lost
                    if (x < 0 || y < 0 || x > static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
                        Fail(expr.loc, "the shifts are for unsigned values, a constant that is negative or does not fit "
                                       "an unsigned cannot be shifted or be a count");
                    const auto value = static_cast<uint32_t>(x);
                    const uint32_t shifted = y >= 32 ? 0u : (op == B::Shl ? value << y : value >> y);
                    *out = MakeUntypedInt(expr.loc, shifted);
                    return true;
                }
                default: return false;
            }
        }
        const double x = a.dval;
        const double y = b.dval;
        switch (op)
        {
            case B::Add: *out = MakeUntypedFloat(x + y); return true;
            case B::Sub: *out = MakeUntypedFloat(x - y); return true;
            case B::Mul: *out = MakeUntypedFloat(x * y); return true;
            case B::Div:
                if (y == 0.0) Fail(expr.loc, "division by zero");
                *out = MakeUntypedFloat(x / y);
                return true;
            case B::Mod:
                if (y == 0.0) Fail(expr.loc, "division by zero");
                *out = MakeUntypedFloat(std::fmod(x, y));
                return true;
            case B::Eq: *out = MakeConst(Type::Bool, MakeSlot(x == y)); return true;
            case B::Ne: *out = MakeConst(Type::Bool, MakeSlot(x != y)); return true;
            case B::Lt: *out = MakeConst(Type::Bool, MakeSlot(x <  y)); return true;
            case B::Le: *out = MakeConst(Type::Bool, MakeSlot(x <= y)); return true;
            case B::Gt: *out = MakeConst(Type::Bool, MakeSlot(x >  y)); return true;
            case B::Ge: *out = MakeConst(Type::Bool, MakeSlot(x >= y)); return true;
            default: return false;
        }
    }

    // --- strings ---
    // The bytes of a string constant are in the program. The same text is
    // stored once.
    StringRef InternString(std::string_view text)
    {
        const auto it = mStrings.find(std::string(text));
        if (it != mStrings.end())
            return it->second;
        const auto ref = mProgram.AddString(text);
        mStrings[std::string(text)] = ref;
        return ref;
    }

    static std::string_view View(const Slot& slot)
    { return std::string_view(slot.s.data, slot.s.size); }

    // Operations on two string constants.
    Value FoldStrings(const ast::Expr& expr, const Value& lhs, const Value& rhs)
    {
        using B = ast::BinaryOp;
        const auto a = View(lhs.constant);
        const auto b = View(rhs.constant);
        switch (expr.binary_op)
        {
            case B::Concat: return MakeConst(Type::String, MakeSlot(InternString(std::string(a) + std::string(b))));
            case B::Eq: return MakeConst(Type::Bool, MakeSlot(a == b));
            case B::Ne: return MakeConst(Type::Bool, MakeSlot(a != b));
            case B::Lt: return MakeConst(Type::Bool, MakeSlot(a <  b));
            case B::Le: return MakeConst(Type::Bool, MakeSlot(a <= b));
            case B::Gt: return MakeConst(Type::Bool, MakeSlot(a >  b));
            case B::Ge: return MakeConst(Type::Bool, MakeSlot(a >= b));
            default: break;
        }
        BadOperands(expr, lhs.type, rhs.type);
    }

    // The operation of a binary operator on the operands that have been
    // compiled. The mark is the first free register from before the operands.
    Value BinaryFromValues(const ast::Expr& expr, Value& lhs, Value& rhs, int hint, uint16_t mark)
    {
        // (the operands can be on other lines)
        mLoc = expr.loc;
        // the operators of the value classes that the host bound
        if ((lhs.type.type == Type::Object || rhs.type.type == Type::Object) && OperatorOf(expr.binary_op) != Operator::None)
        {
            std::vector<Value> operands {lhs, rhs};
            return EvalOperator(expr, OperatorOf(expr.binary_op), operands, hint, mark);
        }
        Value folded_value;
        if (PrepareOperands(expr, lhs, rhs, &folded_value))
            return folded_value;

        const auto info = PickBinaryOp(expr, lhs.type, rhs.type);

        if (lhs.is_const && rhs.is_const && lhs.type.type == Type::String)
            return FoldStrings(expr, lhs, rhs);

        if (lhs.is_const && rhs.is_const)
        {
            Slot folded;
            const auto& a = info.swap ? rhs.constant : lhs.constant;
            const auto& b = info.swap ? lhs.constant : rhs.constant;
            const auto result = FoldBinary(info.op, a, b, &folded);
            if (result == Fold::DivideByZero)
                Fail(expr.loc, "division by zero");
            if (result == Fold::Done)
                return MakeConst(info.result.type, folded);
            // the VM computes it. (a constant vector, for example)
        }

        // adding a small constant to an int
        if ((info.op == Op::ADD_I || info.op == Op::SUB_I) && rhs.is_const && !lhs.is_const)
        {
            const int64_t imm = info.op == Op::ADD_I ? rhs.constant.i : -static_cast<int64_t>(rhs.constant.i);
            if (imm >= -32768 && imm <= 32767)
            {
                const auto src  = Reg(lhs);
                const auto dest = FinishDest(hint, mark);
                mAsm.Emit(Op::ADDI_I, dest, src, static_cast<uint16_t>(static_cast<int16_t>(imm)));
                return InReg(info.result, dest);
            }
        }

        auto& first  = info.swap ? rhs : lhs;
        auto& second = info.swap ? lhs : rhs;
        const auto a = Reg(first);
        const auto b = Reg(second);
        const auto dest = FinishDestN(hint, mark, Slots(info.result));
        mAsm.Emit(info.op, dest, a, b);
        return InReg(info.result, dest);
    }

    // and, or as values. They don't evaluate the right side when the left
    // side decides the result.
    Value EvalLogical(const ast::Expr& expr, int hint)
    {
        const bool is_and = expr.binary_op == ast::BinaryOp::And;
        const auto mark = mNextReg;
        // The result is built in a temporary since the left side must not
        // be written over a variable that the right side reads.
        const auto result = Alloc();
        auto end = mAsm.NewLabel();

        auto got = EvalTo(*expr.operands[0], result);
        if (got.type != Type::Bool)
            Fail(expr.operands[0]->loc, std::string("'") + ast::BinaryOpName(expr.binary_op) + "' needs bools but the value is " + Describe(got));
        mAsm.Branch(is_and ? Op::JF : Op::JT, result, end);
        mNextReg = static_cast<uint16_t>(result + 1);
        got = EvalTo(*expr.operands[1], result);
        if (got.type != Type::Bool)
            Fail(expr.operands[1]->loc, std::string("'") + ast::BinaryOpName(expr.binary_op) + "' needs bools but the value is " + Describe(got));
        mAsm.Bind(end);

        const TypeRef boolean {Type::Bool, nullptr};
        if (hint >= 0)
        {
            mAsm.Emit(Op::MOV, hint, result);
            mNextReg = mark;
            return InReg(boolean, static_cast<uint16_t>(hint));
        }
        mNextReg = static_cast<uint16_t>(mark + 1);
        return InReg(boolean, result);
    }

    // --- calls ---
    Value EvalCall(const ast::Expr& expr, int hint)
    {
        const auto& callee = *expr.operands[0];
        if (callee.kind == ast::ExprKind::Name)
        {
            const auto& name = callee.text;
            if (name == "vec2" || name == "vec3" || name == "vec4")
                return EvalConstruct(expr, name, hint);
            if (name == "float" || name == "double" || name == "int" || name == "unsigned")
                return EvalConversion(expr, name, hint);
            if (name == "string")
                Fail(callee.loc, "'string(...)' doesn't exist, use tostring(...) for the text of a number");
            if (name == "mat2" || name == "mat3" || name == "mat4")
                return EvalConstructMatrix(expr, name, hint);
            if (name == "bool")
                Fail(callee.loc, "'" + name + "(...)' is not supported yet");
            if (name == "tostring")
                return EvalToString(expr, hint);
            if (name == "format")
                return EvalFormat(expr, hint);

            if (const auto* cls = mRegistry->GetClass(mRegistry->FindClass(name)))
                return EvalClassCall(expr, *cls, hint);
            if (const auto* fn = FindFunction(name))
                return EvalScriptCall(expr, *fn, hint);
            uint32_t native = 0;
            if (mRegistry->Find(name, &native))
                return EvalNativeCall(expr, native, hint);
            Fail(callee.loc, "unknown function '" + name + "'");
        }
        if (callee.kind == ast::ExprKind::Field && callee.operands[0]->kind == ast::ExprKind::Name)
        {
            if (const auto* import = FindImport(callee.operands[0]->text))
                return EvalImportCall(expr, *import, callee.text, hint);
        }
        if (callee.kind == ast::ExprKind::Field && callee.operands[0]->kind == ast::ExprKind::Name &&
            mRegistry->IsLibrary(callee.operands[0]->text))
            return EvalLibraryCall(expr, callee.operands[0]->text, callee.text, hint);

        Fail(expr.loc, "this expression cannot be called");
    }

    // { name = value, ... } or Struct{ name = value, ... }: a value of a struct of the script. The fields that
    // are written are set, in the order that they are written, and the others have the defaults of the struct.
    // The registers are the same ones that the variable has, so there is no object and nothing to call.
    Value EvalStructLiteral(const ast::Expr& expr, const StructInfo& info, int hint)
    {
        const TypeRef type {Type::Struct, &info};
        CheckValueType(expr.loc, type);
        mLoc = expr.loc;

        std::vector<const FieldInfo*> given;
        for (const auto& init : expr.operands)
        {
            const auto* field = info.FindField(init->text);
            if (!field)
                Fail(init->loc, NoFieldMessage(info, init->text));
            if (std::find(given.begin(), given.end(), field) != given.end())
                Fail(init->loc, "the field '" + init->text + "' is given twice");
            given.push_back(field);
        }

        // A destination that is in use (a variable that the values can read) must not be written before the
        // values are done, so the struct is made in temporary registers and moved at the end.
        const auto mark = mNextReg;
        const bool direct = hint >= 0 && hint >= mark;
        const auto base = direct ? static_cast<uint16_t>(hint) : mark;
        NoteReg(base + info.slots);
        mNextReg = static_cast<uint16_t>(std::max<unsigned>(mNextReg, base + info.slots));
        const auto top = mNextReg;

        for (const auto& field : info.fields)
        {
            if (std::find(given.begin(), given.end(), &field) == given.end())
            {
                if (field.default_value)
                    LoadConst(static_cast<uint16_t>(base + field.slot), FieldDefault(info, field));
                else EmitDefaultValue(field.type, static_cast<uint16_t>(base + field.slot));
            }
        }
        for (size_t i=0; i<expr.operands.size(); ++i)
        {
            const auto& init = *expr.operands[i];
            const auto& field = *given[i];
            const auto got = EvalTo(*init.operands[0], static_cast<uint16_t>(base + field.slot), &field.type);
            ExpectType(init.operands[0]->loc, got, field.type, "the value of the field '" + init.text + "'");
            mNextReg = top;
        }

        mLoc = expr.loc;
        if (hint >= 0)
        {
            if (!direct)
                EmitMoveN(static_cast<uint16_t>(hint), base, info.slots);
            mNextReg = mark;
            return InReg(type, static_cast<uint16_t>(hint));
        }
        mNextReg = static_cast<uint16_t>(mark + info.slots);
        return InReg(type, base);
    }

    // { name = value, ... } or Type{ name = value, ... }: make an object of an Owned class
    // of the host and set its fields, in the order that they are written. The fields that are
    // not given have what the constructor gave them. The type is written before the brace, or
    // it is the type that is needed where the object is used (the wanted type: the parameter of
    // the call, the variable that is initialized ...).
    //
    // It is the same as the script making the object with Type() and then assigning the fields.
    Value EvalObject(const ast::Expr& expr, const TypeRef* wanted, int hint)
    {
        mLoc = expr.loc;
        // array<float, 3>{ ... }
        if (expr.type_spec)
        {
            const auto type = ResolveType(*expr.type_spec);
            if (!IsContainer(type))
                Fail(expr.loc, "this '{ ... }' cannot make " + Describe(type));
            if (wanted && IsContainer(*wanted) && *wanted != type)
                Fail(expr.loc, "this '{ ... }' makes " + Describe(type) + " but " + Describe(*wanted) + " is needed here");
            return EvalContainerLiteral(expr, type, hint);
        }
        if (wanted && IsContainer(*wanted) && expr.text.empty())
            return EvalContainerLiteral(expr, *wanted, hint);
        // the values that have no name are for an array
        for (const auto& init : expr.operands)
        {
            if (init->operands.size() == 2)
                Fail(init->loc, "[key] = value is for a dict, the fields of a struct and an object are written name = value");
            if (init->text.empty())
                Fail(init->loc, "a value without a name is for an array, the fields of a struct and an object are written name = value");
        }
        // a struct of the script
        if (!expr.text.empty())
        {
            if (const auto* info = FindStruct(expr.text))
                return EvalStructLiteral(expr, *info, hint);
        }
        else if (wanted && wanted->type == Type::Struct)
            return EvalStructLiteral(expr, *static_cast<const StructInfo*>(wanted->cls), hint);
        const ClassDesc* cls = nullptr;
        if (!expr.text.empty())
        {
            cls = mRegistry->GetClass(mRegistry->FindClass(expr.text));
            if (!cls)
                Fail(expr.loc, "unknown type '" + expr.text + "'");
        }
        else
        {
            if (!wanted)
                Fail(expr.loc, "cannot tell the type of this '{ ... }', write the type before the brace, "
                               "for example EntityArgs{ ... }");
            if (wanted->type != Type::Object)
                Fail(expr.loc, "this '{ ... }' makes an object but " + Describe(*wanted) + " is needed here");
            cls = mRegistry->GetClass(wanted->cls);
            if (!cls)
                Fail(expr.loc, "cannot tell the type of this '{ ... }', write the type before the brace, "
                               "for example EntityArgs{ ... }");
            if (cls->kind == Kind::Ref)
                Fail(expr.loc, "this '{ ... }' makes a value but " + Describe(*wanted) + " is needed here, a reference "
                               "refers to an object that is somewhere else");
        }
        if (cls->kind != Kind::Class || !Has(cls->usage, Usage::Value))
            Fail(expr.loc, "'" + cls->name + "' objects cannot be made by a script, so '{ ... }' cannot make one");

        // the object is made by the constructor that has no parameters
        const auto constructors = mRegistry->FindAll(cls->name + ".new");
        if (constructors.empty())
            Fail(expr.loc, "the host has not given '" + cls->name + "' a constructor");
        uint32_t constructor = 0;
        bool has_default = false;
        for (const auto index : constructors)
        {
            if (mRegistry->Get(index).params.empty())
            {
                constructor = index;
                has_default = true;
            }
        }
        if (!has_default)
            Fail(expr.loc, "'" + cls->name + "' is made with arguments, '{ ... }' cannot make it");

        // The object stays in its register until the end, the values of the fields are
        // computed above it. A destination that is in use (a variable that the values
        // can read, as in args = { name = args.name .. 'x' }) must not be written before
        // the values are done, so the object is made in a temporary and moved at the end.
        const auto mark = mNextReg;
        const bool direct = hint >= 0 && hint >= mark;
        const auto object = direct ? static_cast<uint16_t>(hint) : Alloc();
        NoteReg(object + 1u);
        mAsm.Emit(Op::CALL_NATIVE, object, constructor, object);
        if (mNextReg <= object)
            mNextReg = static_cast<uint16_t>(object + 1);

        std::vector<const std::string*> given;
        for (const auto& init : expr.operands)
        {
            for (const auto* name : given)
            {
                if (*name == init->text)
                    Fail(init->loc, "the field '" + init->text + "' is given twice");
            }
            given.push_back(&init->text);

            const auto* field = mRegistry->FindField(cls->tag, init->text);
            if (!field)
            {
                std::string message = "the type '" + cls->name + "' has no field '" + init->text + "'";
                const auto names = mRegistry->FieldNames(cls->tag);
                if (!names.empty())
                {
                    message += " (the fields are: ";
                    for (size_t i=0; i<names.size(); ++i)
                        message += (i ? ", " : "") + names[i];
                    message += ")";
                }
                Fail(init->loc, message);
            }
            if (!field->has_setter)
                Fail(init->loc, "the field '" + init->text + "' of '" + cls->name + "' is read-only");

            // the arguments of the setter: the object and the value
            const auto base = mNextReg;
            NoteReg(base + 2u);
            mAsm.Emit(Op::MOV, base, object);
            mNextReg = static_cast<uint16_t>(base + 1);
            const TypeRef want {field->type, field->type_class};
            const auto got = EvalTo(*init->operands[0], static_cast<uint16_t>(base + 1), &want);
            ExpectType(init->operands[0]->loc, got, want, "the value of the field '" + init->text + "'");
            mNextReg = static_cast<uint16_t>(base + 2);
            mLoc = init->loc;
            mAsm.Emit(Op::CALL_NATIVE, base, field->setter, base);
            mNextReg = base;
        }

        mLoc = expr.loc;
        const TypeRef type {Type::Object, cls->tag};
        if (hint >= 0)
        {
            if (!direct)
                mAsm.Emit(Op::MOV, static_cast<uint16_t>(hint), object);
            mNextReg = mark;
            return InReg(type, static_cast<uint16_t>(hint));
        }
        mNextReg = static_cast<uint16_t>(mark + 1);
        return InReg(type, object);
    }

    // Name(...) where the name is a class of the host: make a value of the class.
    Value EvalClassCall(const ast::Expr& call, const ClassDesc& cls, int hint)
    {
        if (cls.kind == Kind::Ref)
            Fail(CallLoc(call), "'" + cls.name + "' cannot be made by a script, a reference refers to an object that is "
                                "somewhere else (the engine gives it to the script)");
        if (!Has(cls.usage, Usage::Value))
            Fail(CallLoc(call), "'" + cls.name + "' objects belong to the engine, a script cannot make one");
        const auto constructors = mRegistry->FindAll(cls.name + ".new");
        if (constructors.empty())
            Fail(CallLoc(call), "the host has not given '" + cls.name + "' a constructor");
        if (constructors.size() == 1)
            return EvalNativeCall(call, constructors[0], hint);
        return EvalConstructorOverload(call, cls, constructors, hint);
    }

    // A class that has several constructors: the types of the arguments select the one, like the functions
    // of a library (the numbers that have no type yet become what the constructor wants).
    Value EvalConstructorOverload(const ast::Expr& call, const ClassDesc& cls, const std::vector<uint32_t>& all, int hint)
    {
        const auto full = cls.name;
        const auto given = call.operands.size() - 1;
        std::vector<uint32_t> candidates;
        for (const auto index : all)
        {
            if (mRegistry->Get(index).params.size() == given)
                candidates.push_back(index);
        }
        if (candidates.empty())
        {
            std::string counts;
            for (const auto index : all)
            {
                const auto n = std::to_string(mRegistry->Get(index).params.size());
                if (counts.find(n) == std::string::npos)
                    counts += (counts.empty() ? "" : " or ") + n;
            }
            Fail(CallLoc(call), "'" + full + "' takes " + counts + " arguments but " + std::to_string(given) +
                 (given == 1 ? " is" : " are") + " given");
        }
        const auto mark = mNextReg;
        std::vector<Value> args;
        for (size_t i=1; i<call.operands.size(); ++i)
            args.push_back(Eval(*call.operands[i]));
        uint32_t picked_index = 0;
        bool ambiguous = false;
        const NativeDesc* picked = PickOverload(candidates, args, 0, &picked_index, &ambiguous);
        if (ambiguous)
            Fail(CallLoc(call), "the call of '" + full + "' is ambiguous, more than one constructor fits the arguments");
        if (!picked)
        {
            const auto& desc = mRegistry->Get(candidates[0]);
            for (size_t i=0; i<args.size(); ++i)
            {
                if (FitRank(args[i], TypeRef {desc.params[i], desc.param_classes[i]}) < 0)
                    Fail(call.operands[i+1]->loc, "argument " + std::to_string(i+1) + " of '" + full + "' cannot be " +
                         Describe(args[i].type) + ", the constructors take: " + OverloadList(candidates, 0));
            }
            Fail(CallLoc(call), "no constructor of '" + full + "' fits the arguments");
        }
        const auto& desc = *picked;
        for (size_t i=0; i<args.size(); ++i)
        {
            const TypeRef param {desc.params[i], desc.param_classes[i]};
            Adapt(args[i], param, call.operands[i+1]->loc);
            ExpectArg(call.operands[i+1]->loc, args[i].type, param, "argument " + std::to_string(i+1) + " of '" + full + "'");
        }
        const TypeRef ret {desc.ret, desc.ret_class};
        mLoc = call.loc;
        const auto base = mNextReg;
        unsigned offset = 0;
        for (size_t i=0; i<args.size(); ++i)
        {
            MoveTo(args[i], static_cast<uint16_t>(base + offset));
            offset += SlotCount(desc.params[i]);
        }
        NoteReg(base + std::max<unsigned>(offset, 1));
        mNextReg = mark;
        const auto dest = FinishDestN(hint, mark, Slots(ret));
        mAsm.Emit(Op::CALL_NATIVE, dest, picked_index, base);
        return InReg(ret, dest);
    }

    void ExpectArgCount(const ast::Expr& call, const std::string& name, size_t expected)
    {
        const auto got = call.operands.size() - 1;
        if (got != expected)
            Fail(CallLoc(call), "'" + name + "' takes " + std::to_string(expected) +
                 (expected == 1 ? " argument" : " arguments") + " but " + std::to_string(got) +
                 (got == 1 ? " is" : " are") + " given");
    }

    // How well the value fits the parameter of a function of a library: -1 if it doesn't, 0 is
    // the best. A number that has no type yet fits the types that it can be. It fits best the type
    // that it has when nothing decides (an integer is an int, a float is a float).
    int FitRank(const Value& arg, const TypeRef& param) const
    {
        if (arg.is_const && arg.untyped)
        {
            if (arg.untyped_float)
            {
                if (param.type == Type::Double)
                    return arg.type.type == Type::Double ? 0 : 1;
                if (param.type == Type::Float)
                {
                    const auto fits = std::isnan(arg.dval) || std::isinf(arg.dval) ||
                                      std::fabs(arg.dval) <= static_cast<double>(std::numeric_limits<float>::max());
                    return !fits ? -1 : arg.type.type == Type::Float ? 0 : 1;
                }
                return -1;
            }
            if (param.type == Type::Int)
            {
                if (arg.ival < std::numeric_limits<int32_t>::min() || arg.ival > std::numeric_limits<int32_t>::max())
                    return -1;
                return arg.type.type == Type::Int ? 0 : 1;
            }
            if (param.type == Type::Unsigned)
            {
                if (arg.ival < 0 || arg.ival > static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
                    return -1;
                return arg.type.type == Type::Unsigned ? 0 : 1;
            }
            return -1;
        }
        if (Assignable(arg.type, param))
            return 0;
        // a reference given where a value is taken is the worse fit
        return ArgFits(arg.type, param) ? 1 : -1;
    }

    // The overload that all the arguments fit. The parameters start after skip of them (the object of a
    // method). When more than one fits, the one that needs the least from the numbers that have no type
    // is picked, and ambiguous is set when more than one is as good. Null when none fits.
    const NativeDesc* PickOverload(const std::vector<uint32_t>& candidates, const std::vector<Value>& args, size_t skip,
                                   uint32_t* picked_index, bool* ambiguous) const
    {
        const NativeDesc* picked = nullptr;
        std::vector<int> best;
        *ambiguous = false;
        for (const auto index : candidates)
        {
            const auto& desc = mRegistry->Get(index);
            std::vector<int> ranks;
            bool fits = true;
            for (size_t i=0; i<args.size() && fits; ++i)
            {
                const auto rank = FitRank(args[i], TypeRef {desc.params[i+skip], desc.param_classes[i+skip]});
                fits = rank >= 0;
                ranks.push_back(rank);
            }
            if (!fits)
                continue;
            if (!picked || ranks < best)
            {
                picked = &desc;
                *picked_index = index;
                best = ranks;
                *ambiguous = false;
            }
            else if (ranks == best)
                *ambiguous = true;
        }
        return picked;
    }

    // library.function(...): a function that the host bound to a library. The overload is
    // picked by the types of the arguments. The numbers that don't have a type yet become the
    // type that the overload wants. A function that has an instruction is the instruction,
    // otherwise it's a call of the native.
    Value EvalLibraryCall(const ast::Expr& call, const std::string& lib, const std::string& name, int hint)
    {
        const auto full = lib + "." + name;
        const auto all = mRegistry->FindFunctions(lib, name);
        if (all.empty())
        {
            if (mRegistry->FindConstant(lib, name))
                Fail(CallLoc(call), "'" + full + "' is a constant, not a function");
            Fail(CallLoc(call), "unknown function '" + full + "'");
        }
        const auto given = call.operands.size() - 1;
        std::vector<uint32_t> candidates;
        for (const auto index : all)
        {
            if (mRegistry->Get(index).params.size() == given)
                candidates.push_back(index);
        }
        if (candidates.empty())
            ExpectArgCount(call, full, mRegistry->Get(all[0]).params.size());

        const auto mark = mNextReg;
        std::vector<Value> args;
        for (size_t i=1; i<call.operands.size(); ++i)
            args.push_back(Eval(*call.operands[i]));

        const auto param_of = [&](const NativeDesc& desc, size_t i) {
            return TypeRef {desc.params[i], desc.param_classes[i]};
        };

        // The overload that all the arguments fit. When more than one fits the one that
        // needs the least from the numbers without a type is picked.
        uint32_t picked_index = 0;
        bool ambiguous = false;
        const NativeDesc* picked = PickOverload(candidates, args, 0, &picked_index, &ambiguous);
        if (ambiguous)
            Fail(CallLoc(call), "the call of '" + full + "' is ambiguous, more than one overload fits the arguments");

        if (!picked)
        {
            // Nothing fits. The overload of the first argument that has a type is the one that
            // the error is about: what it wants of the other arguments.
            size_t typed = 0;
            for (size_t i=0; i<args.size(); ++i)
            {
                if (!(args[i].is_const && args[i].untyped))
                {
                    typed = i;
                    break;
                }
            }
            for (const auto index : candidates)
            {
                const auto& desc = mRegistry->Get(index);
                // (a function that has one overload says what is wrong with the argument)
                if (candidates.size() == 1 || param_of(desc, typed) == args[typed].type ||
                    FitRank(args[typed], param_of(desc, typed)) >= 0)
                {
                    picked = &desc;
                    picked_index = index;
                    break;
                }
            }
            if (!picked)
                Fail(call.operands[1]->loc, "'" + full + "' cannot be used with " + Describe(args[typed].type));
        }

        const auto& desc = *picked;
        for (size_t i=0; i<args.size(); ++i)
        {
            const auto param = param_of(desc, i);
            Adapt(args[i], param, call.operands[i+1]->loc);
            ExpectArg(call.operands[i+1]->loc, args[i].type, param, "argument " + std::to_string(i+1) + " of '" + full + "'");
        }

        const TypeRef ret {desc.ret, desc.ret_class};
        mLoc = call.loc;
        if (desc.intrinsic != Op::NOP)
        {
            const auto a = Reg(args[0]);
            const auto b = args.size() > 1 ? Reg(args[1]) : 0;
            const auto dest = FinishDestN(hint, mark, Slots(ret));
            mAsm.Emit(desc.intrinsic, dest, a, b);
            return InReg(ret, dest);
        }

        // the arguments are moved to the window of the call
        const auto base = mNextReg;
        unsigned offset = 0;
        for (size_t i=0; i<args.size(); ++i)
        {
            MoveTo(args[i], static_cast<uint16_t>(base + offset));
            offset += SlotCount(desc.params[i]);
        }
        NoteReg(base + std::max<unsigned>(offset, 1));
        if (!desc.results.empty())
            return FinishTupleCall(call, picked_index, base);
        if (ret.type == Type::Void)
        {
            mAsm.Emit(Op::CALL_NATIVE, base, picked_index, base);
            mNextReg = mark;
            return InReg(ret, base);
        }
        mNextReg = mark;
        const auto dest = FinishDestN(hint, mark, Slots(ret));
        mAsm.Emit(Op::CALL_NATIVE, dest, picked_index, base);
        return InReg(ret, dest);
    }

    // An operator that the host bound for its value classes (Registry::BindOperator). The operands are
    // compiled. The overload that all of them fit is called, like the functions of a library.
    Value EvalOperator(const ast::Expr& expr, Operator op, std::vector<Value>& args, int hint, uint16_t mark)
    {
        const auto all = mRegistry->FindOperators(op);
        std::vector<uint32_t> candidates;
        for (const auto index : all)
        {
            if (mRegistry->Get(index).params.size() == args.size())
                candidates.push_back(index);
        }
        const auto param_of = [&](const NativeDesc& desc, size_t i) {
            return TypeRef {desc.params[i], desc.param_classes[i]};
        };
        uint32_t picked_index = 0;
        bool ambiguous = false;
        const NativeDesc* picked = PickOverload(candidates, args, 0, &picked_index, &ambiguous);
        std::string operands = Describe(args[0].type);
        if (args.size() > 1)
            operands += " and " + Describe(args[1].type);
        if (ambiguous)
            Fail(expr.loc, std::string("the operator '") + OperatorName(op) + "' is ambiguous with " + operands +
                 ", more than one overload fits");
        if (!picked)
            Fail(expr.loc, std::string("the operator '") + OperatorName(op) + "' cannot be used with " + operands +
                 (candidates.empty() ? "" : ", the overloads take: " + OverloadList(candidates, 0)));

        const auto& desc = *picked;
        for (size_t i=0; i<args.size(); ++i)
        {
            const auto param = param_of(desc, i);
            Adapt(args[i], param, expr.operands[i]->loc);
            ExpectArg(expr.operands[i]->loc, args[i].type, param, std::string("operand ") + std::to_string(i+1) + " of '" + OperatorName(op) + "'");
        }

        const TypeRef ret {desc.ret, desc.ret_class};
        mLoc = expr.loc;
        const auto base = mNextReg;
        unsigned offset = 0;
        for (size_t i=0; i<args.size(); ++i)
        {
            MoveTo(args[i], static_cast<uint16_t>(base + offset));
            offset += SlotCount(desc.params[i]);
        }
        NoteReg(base + std::max<unsigned>(offset, 1));
        mNextReg = mark;
        const auto dest = FinishDestN(hint, mark, Slots(ret));
        mAsm.Emit(Op::CALL_NATIVE, dest, picked_index, base);
        return InReg(ret, dest);
    }

    static Operator OperatorOf(ast::BinaryOp op)
    {
        switch (op)
        {
            case ast::BinaryOp::Add: return Operator::Add;
            case ast::BinaryOp::Sub: return Operator::Sub;
            case ast::BinaryOp::Mul: return Operator::Mul;
            case ast::BinaryOp::Div: return Operator::Div;
            case ast::BinaryOp::Mod: return Operator::Mod;
            case ast::BinaryOp::BitAnd: return Operator::BitAnd;
            case ast::BinaryOp::BitOr:  return Operator::BitOr;
            default: return Operator::None;
        }
    }

    Value EvalConstruct(const ast::Expr& call, const std::string& name, int hint)
    {
        const auto type = name == "vec2" ? Type::Vec2 : name == "vec3" ? Type::Vec3 : Type::Vec4;
        const auto count = VectorSize(type);
        ExpectArgCount(call, name, count);

        const auto mark = mNextReg;
        const TypeRef flt {Type::Float, nullptr};
        const TypeRef result_type {type, nullptr};

        if (count == 2)
        {
            auto x = Eval(*call.operands[1]);
            auto y = Eval(*call.operands[2]);
            Adapt(x, flt, call.operands[1]->loc);
            Adapt(y, flt, call.operands[2]->loc);
            ExpectType(call.operands[1]->loc, x.type, flt, "argument 1 of '" + name + "'");
            ExpectType(call.operands[2]->loc, y.type, flt, "argument 2 of '" + name + "'");
            if (x.is_const && y.is_const)
                return MakeConst(type, MakeSlot(x.constant.f, y.constant.f));
            const auto a = Reg(x);
            const auto b = Reg(y);
            const auto dest = FinishDest(hint, mark);
            mAsm.Emit(Op::MAKE_V2, dest, a, b);
            return InReg(result_type, dest);
        }

        // vec3 and vec4 are made from consecutive registers. Every argument
        // is evaluated straight into its place in the window. A constant doesn't
        // emit anything so if all of them are constants the result is a
        // constant too.
        const auto base = mNextReg;
        std::vector<Value> args;
        bool all_const = true;
        for (size_t i=0; i<count; ++i)
        {
            mNextReg = static_cast<uint16_t>(base + i);
            args.push_back(Eval(*call.operands[i+1], base + static_cast<int>(i)));
            Adapt(args.back(), flt, call.operands[i+1]->loc);
            ExpectType(call.operands[i+1]->loc, args.back().type, flt, "argument " + std::to_string(i+1) + " of '" + name + "'");
            all_const = all_const && args.back().is_const;
            // protect the argument that was just placed
            mNextReg = static_cast<uint16_t>(base + i + 1);
            NoteReg(mNextReg);
        }
        if (all_const)
        {
            mNextReg = mark;
            return MakeConst(type, MakeSlot(args[0].constant.f, args[1].constant.f, args[2].constant.f,
                                            count > 3 ? args[3].constant.f : 0.0f));
        }
        for (size_t i=0; i<count; ++i)
            MoveTo(args[i], static_cast<uint16_t>(base + i));
        const auto dest = FinishDest(hint, mark);
        mAsm.Emit(count == 3 ? Op::MAKE_V3 : Op::MAKE_V4, dest, base);
        return InReg(result_type, dest);
    }

    // mat4(): the identity. mat4(2.0): 2.0 on the diagonal. mat4(c0, c1, c2, c3): from the
    // columns, vectors of the same size as the matrix.
    Value EvalConstructMatrix(const ast::Expr& call, const std::string& name, int hint)
    {
        const auto type = name == "mat2" ? Type::Mat2 : name == "mat3" ? Type::Mat3 : Type::Mat4;
        const auto count = SlotCount(type);
        const auto given = call.operands.size() - 1;
        const TypeRef result_type {type, nullptr};
        const TypeRef flt {Type::Float, nullptr};
        const TypeRef column {ColumnType(type), nullptr};
        if (given != 0 && given != 1 && given != count)
            Fail(CallLoc(call), "'" + name + "' takes no arguments (the identity), a float (the diagonal) or " +
                 std::to_string(count) + " columns of the type " + TypeName(column.type) + " but " +
                 std::to_string(given) + (given == 1 ? " is" : " are") + " given");
        const auto mark = mNextReg;

        if (given <= 1)
        {
            Value diagonal;
            if (given == 0)
                diagonal = MakeConst(Type::Float, MakeSlot(1.0f));
            else
            {
                diagonal = Eval(*call.operands[1]);
                Adapt(diagonal, flt, call.operands[1]->loc);
                ExpectType(call.operands[1]->loc, diagonal.type, flt, "argument 1 of '" + name + "'");
            }
            const auto src  = Reg(diagonal);
            const auto dest = FinishDestN(hint, mark, count);
            mAsm.Emit(MatrixOp(Op::M_DIAG_2, type), dest, src);
            return InReg(result_type, dest);
        }

        // the columns are evaluated straight into the window of the matrix
        const auto base = mNextReg;
        for (unsigned i=0; i<count; ++i)
        {
            mNextReg = static_cast<uint16_t>(base + i);
            auto value = Eval(*call.operands[i+1], base + static_cast<int>(i));
            ExpectType(call.operands[i+1]->loc, value.type, column, "argument " + std::to_string(i+1) + " of '" + name + "'");
            MoveTo(value, static_cast<uint16_t>(base + i));
            // protect the column that was just placed
            mNextReg = static_cast<uint16_t>(base + i + 1);
            NoteReg(mNextReg);
        }
        mNextReg = static_cast<uint16_t>(base + count);
        return InReg(result_type, base);
    }

    Value EvalConversion(const ast::Expr& call, const std::string& name, int hint)
    {
        ExpectArgCount(call, name, 1);
        const auto mark = mNextReg;
        auto value = Eval(*call.operands[1]);
        // the result of a conversion has the type that was asked for
        value.untyped = false;
        const auto from = value.type.type;
        const auto to = name == "float" ? Type::Float : name == "double" ? Type::Double :
                        name == "int" ? Type::Int : Type::Unsigned;

        if (from == to)
            return value;
        if (to == Type::Double)
        {
            if (from == Type::Float)
            {
                if (value.is_const)
                    return MakeConst(Type::Double, MakeSlot(static_cast<double>(value.constant.f)));
                return Convert(Op::F2D, value, Type::Double, hint, mark);
            }
            if (from == Type::Int || from == Type::Unsigned)
            {
                if (value.is_const)
                    return MakeConst(Type::Double, MakeSlot(from == Type::Int ? static_cast<double>(value.constant.i)
                                                                              : static_cast<double>(value.constant.u)));
                return Convert(from == Type::Int ? Op::I2D : Op::U2D, value, Type::Double, hint, mark);
            }
        }
        if (to == Type::Float && from == Type::Double)
        {
            if (value.is_const)
                return MakeConst(Type::Float, MakeSlot(static_cast<float>(value.constant.d)));
            return Convert(Op::D2F, value, Type::Float, hint, mark);
        }
        if (to == Type::Int && from == Type::Double)
        {
            if (value.is_const)
            {
                const double d = value.constant.d;
                if (!(d >= -2147483648.0 && d < 2147483648.0))
                    Fail(call.operands[1]->loc, "the value is out of the range of int");
                return MakeConst(Type::Int, MakeSlot(static_cast<int32_t>(d)));
            }
            return Convert(Op::D2I, value, Type::Int, hint, mark);
        }
        if (to == Type::Float && (from == Type::Int || from == Type::Unsigned))
        {
            if (value.is_const)
                return MakeConst(Type::Float, MakeSlot(from == Type::Int ? static_cast<float>(value.constant.i)
                                                                         : static_cast<float>(value.constant.u)));
            return Convert(from == Type::Int ? Op::I2F : Op::U2F, value, Type::Float, hint, mark);
        }
        if (to == Type::Int && from == Type::Float)
        {
            if (value.is_const)
            {
                const float f = value.constant.f;
                if (!(f >= -2147483648.0f && f < 2147483648.0f))
                    Fail(call.operands[1]->loc, "the value is out of the range of int");
                return MakeConst(Type::Int, MakeSlot(static_cast<int32_t>(f)));
            }
            return Convert(Op::F2I, value, Type::Int, hint, mark);
        }
        // int and unsigned have the same bits, only the type changes. An enum is the number of its value.
        if ((to == Type::Int && (from == Type::Unsigned || from == Type::Enum)) ||
            (to == Type::Unsigned && (from == Type::Int || from == Type::Enum)))
        {
            value.type.type = to;
            value.type.cls  = nullptr;
            return value;
        }
        Fail(call.operands[1]->loc, "cannot convert " + Describe(value.type) + " to " + name +
             (to == Type::Unsigned && (from == Type::Float || from == Type::Double) ? ", convert to int first" : ""));
    }

    // tostring(value): the text of any value. The text is made in the memory of the call.
    //   numbers and bools: the value (1.5, 2.0, true), an enum: the name of its value
    //   a string: itself
    //   a vector: vec3(1.0, 2.0, 3.0), a matrix: matrix3x3 (it cannot be read as text)
    //   an object of the application: its class and the address, or nil: Entity 0x55d0c0a0
    //   an array, a vector, a dict: the type, the address and the number of the elements
    //   a struct: its name and its fields: Particle{life=2.0, name='p'}
    Value EvalToString(const ast::Expr& call, int hint)
    {
        ExpectArgCount(call, "tostring", 1);
        const auto mark = mNextReg;
        auto value = Eval(*call.operands[1]);
        return TextOf(value, call.operands[1]->loc, hint, mark);
    }

    // format(text, values...): the text with the placeholders %1, %2 ... replaced by the text of the values (what
    // tostring makes of them, so the types and the tostring of the host are the same). %% is a %, and a % that is not
    // followed by a digit is a % (50%). The compiler does the work: the text must be a constant, the placeholders are
    // checked against the number of the values and the text is cut to pieces when the script is compiled, so the result
    // is made by joining the pieces and the texts of the values. When every value that is used is a constant the result is
    // a constant too. The values are all evaluated once, in the order that they are written, also the ones that the text
    // doesn't use or uses twice.
    //   format("hello %1, it's %2pm", "world", 2)  is  "hello world, it's 2pm"
    Value EvalFormat(const ast::Expr& call, int hint)
    {
        if (call.operands.size() < 2)
            Fail(CallLoc(call), "'format' needs the text and the values, format(text, value, ...)");
        const auto mark = mNextReg;
        auto text = Eval(*call.operands[1]);
        if (text.type.type != Type::String)
            Fail(call.operands[1]->loc, "the first argument of 'format' must be the text, a string, but it is " + Describe(text.type));
        if (!text.is_const)
            Fail(call.operands[1]->loc, "the text of 'format' must be a constant (a string in quotes), so that the compiler can check "
                 "the placeholders against the values");
        const std::string format_text(text.constant.s.data, text.constant.s.size);
        const size_t count = call.operands.size() - 2;

        // the pieces: some text, or the number of a value
        struct Piece {
            bool value = false;
            std::string text;
            size_t index = 0;
        };
        std::vector<Piece> pieces;
        std::vector<bool> used(count, false);
        const auto add_text = [&](char c) {
            if (pieces.empty() || pieces.back().value)
                pieces.push_back(Piece {});
            pieces.back().text.push_back(c);
        };
        for (size_t i=0; i<format_text.size(); ++i)
        {
            const char c = format_text[i];
            if (c != '%')
            {
                add_text(c);
                continue;
            }
            if (i + 1 < format_text.size() && format_text[i + 1] == '%')
            {
                add_text('%');
                ++i;
                continue;
            }
            if (i + 1 >= format_text.size() || !std::isdigit(static_cast<unsigned char>(format_text[i + 1])))
            {
                add_text('%');
                continue;
            }
            // %12 is the twelfth value: all the digits are the number
            size_t index = 0;
            size_t end = i + 1;
            while (end < format_text.size() && std::isdigit(static_cast<unsigned char>(format_text[end])))
            {
                index = index * 10 + static_cast<size_t>(format_text[end] - '0');
                if (index > 100000)
                    Fail(call.operands[1]->loc, "the number of the placeholder in the text of 'format' is too large");
                ++end;
            }
            if (index == 0)
                Fail(call.operands[1]->loc, "the placeholders of 'format' start from %1");
            if (index > count)
                Fail(call.operands[1]->loc, "the text of 'format' has the placeholder %" + std::to_string(index) + " but " +
                     (count == 0 ? std::string("no values are") : count == 1 ? std::string("only 1 value is") :
                                   "only " + std::to_string(count) + " values are") + " given");
            used[index - 1] = true;
            Piece piece;
            piece.value = true;
            piece.index = index - 1;
            pieces.push_back(piece);
            i = end - 1;
        }

        // the values, evaluated in the order that they are written and made to text
        std::vector<Value> texts;
        for (size_t i=0; i<count; ++i)
        {
            const auto value_mark = mNextReg;
            auto value = Eval(*call.operands[i + 2]);
            auto value_text = TextOf(value, call.operands[i + 2]->loc, -1, value_mark);
            if (!value_text.is_const)
                mNextReg = std::max<uint16_t>(mNextReg, static_cast<uint16_t>(value_text.reg + 1));
            texts.push_back(value_text);
        }

        // when every value that the text uses is a constant, so is the result
        bool all_constant = true;
        for (const auto& piece : pieces)
            all_constant = all_constant && (!piece.value || texts[piece.index].is_const);
        if (all_constant)
        {
            std::string result;
            for (const auto& piece : pieces)
            {
                if (!piece.value)
                    result += piece.text;
                else
                {
                    const auto& constant = texts[piece.index].constant.s;
                    result.append(constant.data, constant.size);
                }
            }
            mNextReg = mark;
            // (the values that were evaluated and that nothing used have made their code, it is run)
            return MakeConst(Type::String, MakeSlot(InternString(result)));
        }

        // the joining: the first piece is the start, the others are added to it
        const TypeRef text_type {Type::String, nullptr};
        const auto acc = Alloc();
        bool first = true;
        for (const auto& piece : pieces)
        {
            Value part = piece.value ? texts[piece.index] : MakeConst(Type::String, MakeSlot(InternString(piece.text)));
            if (first)
            {
                if (part.is_const)
                    LoadConst(acc, part);
                else
                    mAsm.Emit(Op::MOV, acc, Reg(part));
                first = false;
                continue;
            }
            const auto reg = Reg(part);
            mAsm.Emit(Op::CONCAT, acc, acc, reg);
            mNextReg = static_cast<uint16_t>(acc + 1);
        }
        if (first)
            LoadConst(acc, MakeConst(Type::String, MakeSlot(InternString(""))));
        const auto dest = FinishDest(hint, mark);
        if (dest != acc)
            mAsm.Emit(Op::MOV, dest, acc);
        return InReg(text_type, dest);
    }

    Value TextOf(Value& value, SourceLoc loc, int hint, uint16_t mark)
    {
        const TypeRef text_type {Type::String, nullptr};
        const auto constant = [&](const std::string& text) {
            mNextReg = mark;
            return MakeConst(Type::String, MakeSlot(InternString(text)));
        };
        Op op = Op::NOP;
        switch (value.type.type)
        {
            case Type::Int:      op = Op::TOSTR_I; break;
            case Type::Unsigned: op = Op::TOSTR_U; break;
            case Type::Float:    op = Op::TOSTR_F; break;
            case Type::Double:   op = Op::TOSTR_D; break;
            case Type::Bool:     op = Op::TOSTR_B; break;
            case Type::String:   return value;
            case Type::Enum: {
                // the name of the value
                const auto* desc = mRegistry->GetEnum(value.type.cls);
                ASSERT(desc);
                if (value.is_const)
                {
                    std::string text = desc->name + "(" + std::to_string(value.constant.i) + ")";
                    for (const auto& item : desc->values)
                    {
                        if (static_cast<uint32_t>(item.value) == value.constant.u)
                            text = item.name;
                    }
                    return constant(text);
                }
                const auto src  = Reg(value);
                const auto dest = FinishDest(hint, mark);
                EmitIntrinsic(Intrinsic::EnumToString, dest, {IArg::R(src), IArg::I(static_cast<int32_t>(desc->index))});
                return InReg(text_type, dest);
            }
            case Type::Vec2:
            case Type::Vec3:
            case Type::Vec4: {
                const auto src  = Reg(value);
                const auto dest = FinishDest(hint, mark);
                const int lanes = value.type.type == Type::Vec2 ? 2 : value.type.type == Type::Vec3 ? 3 : 4;
                EmitIntrinsic(Intrinsic::VectorToString, dest, {IArg::R(src), IArg::I(lanes)});
                return InReg(text_type, dest);
            }
            case Type::Mat2: return constant("matrix2x2");
            case Type::Mat3: return constant("matrix3x3");
            case Type::Mat4: return constant("matrix4x4");
            case Type::Object: {
                if (IsNil(value.type))
                    return constant("nil");
                if (const auto index = FindToString(value))
                    return TextOfNative(value, *index, hint, mark);
                const auto* class_name = ClassNameOf(value.type);
                const std::string name = class_name ? *class_name : Describe(value.type);
                return TextOfPointer(Intrinsic::ObjectToString, value, name, hint, mark);
            }
            case Type::Array:
            case Type::Vector:
            case Type::Dict:
                return TextOfPointer(Intrinsic::ContainerToString, value, Describe(value.type), hint, mark);
            case Type::Struct:
                return StructText(value, loc, hint, mark);
            default:
                Fail(loc, "cannot make the text of " + Describe(value.type));
        }
        return Convert(op, value, Type::String, hint, mark);
    }

    // The tostring operator that the host bound for the class of the object (Registry::BindOperator with
    // Operator::ToString), or null when it has none and the default text is used.
    std::optional<uint32_t> FindToString(const Value& value)
    {
        const auto candidates = mRegistry->FindOperators(Operator::ToString);
        if (candidates.empty())
            return std::nullopt;
        std::vector<Value> args {value};
        uint32_t index = 0;
        bool ambiguous = false;
        const auto* picked = PickOverload(candidates, args, 0, &index, &ambiguous);
        if (!picked)
            return std::nullopt;
        if (ambiguous)
            Fail(mLoc, "tostring of " + Describe(value.type) + " is ambiguous, more than one text function fits");
        return index;
    }

    // The text that the function of the host makes. A reference can be nil, which is the text 'nil' and the
    // function is not called.
    Value TextOfNative(Value& value, uint32_t index, int hint, uint16_t mark)
    {
        const bool can_be_nil = IsRefType(value.type) && !IsSelf(value.type);
        const auto src = Reg(value);
        const auto acc = Alloc();
        auto end = mAsm.NewLabel();
        if (can_be_nil)
        {
            LoadConst(acc, MakeConst(Type::String, MakeSlot(InternString("nil"))));
            auto nil = MakeConst(Type::Object, MakeSlot(0));
            const auto nil_reg = Reg(nil);
            const auto is_nil  = Alloc();
            mAsm.Emit(Op::EQ_P, is_nil, src, nil_reg);
            mAsm.Branch(Op::JT, is_nil, end);
            mNextReg = static_cast<uint16_t>(acc + 1);
        }
        const auto base = mNextReg;
        MoveTo(value, base);
        NoteReg(base + std::max<unsigned>(SlotCount(mRegistry->Get(index).params[0]), 1));
        mAsm.Emit(Op::CALL_NATIVE, acc, index, base);
        mAsm.Bind(end);
        const auto dest = FinishDest(hint, mark);
        if (dest != acc)
            mAsm.Emit(Op::MOV, dest, acc);
        return InReg(TypeRef{Type::String, nullptr}, dest);
    }

    // The text of a value that is a pointer: the intrinsic gets it and the text of the type.
    Value TextOfPointer(Intrinsic id, Value& value, const std::string& name, int hint, uint16_t mark)
    {
        const auto src = Reg(value);
        auto name_value = MakeConst(Type::String, MakeSlot(InternString(name)));
        const auto name_reg = Reg(name_value);
        const auto dest = FinishDest(hint, mark);
        EmitIntrinsic(id, dest, {IArg::R(src), IArg::R(name_reg)});
        return InReg(TypeRef{Type::String, nullptr}, dest);
    }

    // Name{field=value, ...}, made from the text of the fields. The text of a string is in quotes.
    Value StructText(Value& value, SourceLoc loc, int hint, uint16_t mark)
    {
        const auto& info = *static_cast<const StructInfo*>(value.type.cls);
        const auto base = value.reg;
        const auto acc = Alloc();
        const auto append = [&](const std::string& text) {
            auto piece = MakeConst(Type::String, MakeSlot(InternString(text)));
            const auto reg = Reg(piece);
            mAsm.Emit(Op::CONCAT, acc, acc, reg);
            mNextReg = static_cast<uint16_t>(acc + 1);
        };
        LoadConst(acc, MakeConst(Type::String, MakeSlot(InternString(info.name + "{"))));
        for (size_t i=0; i<info.fields.size(); ++i)
        {
            const auto& field = info.fields[i];
            const bool quote = field.type.type == Type::String;
            append((i ? ", " : "") + field.name + (quote ? "='" : "="));
            Value field_value = InReg(field.type, static_cast<uint16_t>(base + field.slot));
            auto text = TextOf(field_value, loc, -1, mNextReg);
            const auto reg = Reg(text);
            mAsm.Emit(Op::CONCAT, acc, acc, reg);
            mNextReg = static_cast<uint16_t>(acc + 1);
            if (quote)
                append("'");
        }
        append("}");
        const auto dest = FinishDest(hint, mark);
        if (dest != acc)
            mAsm.Emit(Op::MOV, dest, acc);
        return InReg(TypeRef{Type::String, nullptr}, dest);
    }

    Value Convert(Op op, Value& value, Type to, int hint, uint16_t mark)
    {
        const auto src  = Reg(value);
        const auto dest = FinishDest(hint, mark);
        mAsm.Emit(op, dest, src);
        return InReg(TypeRef{to, nullptr}, dest);
    }

    // The arguments of a call are built in a window of registers at the top
    // of the frame. For a script function that window becomes the frame of the
    // callee so the arguments are passed without copying them.
    Value EvalScriptCall(const ast::Expr& call, const FunctionInfo& fn, int hint)
    {
        ExpectArgCount(call, fn.name, fn.params.size());
        const auto base = mNextReg;
        // (an argument that is a matrix takes several registers)
        unsigned offset = 0;
        for (size_t i=0; i<fn.params.size(); ++i)
        {
            const auto reg = static_cast<uint16_t>(base + offset);
            mNextReg = reg;
            const auto got = EvalToValue(*call.operands[i+1], reg, &fn.params[i]);
            ExpectType(call.operands[i+1]->loc, got, fn.params[i],
                       "argument " + std::to_string(i+1) + " of '" + fn.name + "'");
            offset += Slots(fn.params[i]);
            mNextReg = static_cast<uint16_t>(base + offset);
            NoteReg(mNextReg);
        }
        mLoc = call.loc;
        NoteReg(base + std::max<unsigned>(offset, 1));
        mAsm.Emit(Op::CALL, base, fn.index);
        return CallResult(fn.ret, base, hint);
    }

    // The result of a call is in the first register of the window.
    Value CallResult(const TypeRef& type, uint16_t base, int hint)
    {
        if (type.type == Type::Void)
        {
            mNextReg = base;
            return InReg(type, base);
        }
        const auto width = Slots(type);
        if (hint >= 0)
        {
            NoteReg(hint + width);
            EmitMoveN(static_cast<uint16_t>(hint), base, width);
            mNextReg = base;
            return InReg(type, static_cast<uint16_t>(hint));
        }
        mNextReg = static_cast<uint16_t>(base + width);
        NoteReg(mNextReg);
        return InReg(type, base);
    }

    // Call a native function. The object of a method is already in the first
    // register of the window.
    Value EmitNativeCall(const ast::Expr& call, uint32_t native, size_t first_arg, uint16_t base, bool has_self, int hint)
    {
        if (native > 0xffff)
            Fail(call.loc, "too many native functions");
        const auto& desc = mRegistry->Get(native);
        const size_t slot = has_self ? 1 : 0;
        const size_t given = call.operands.size() - first_arg;
        const size_t expected = desc.params.size() - slot;
        if (given != expected)
            Fail(CallLoc(call), "'" + desc.name + "' takes " + std::to_string(expected) +
                 (expected == 1 ? " argument" : " arguments") + " but " + std::to_string(given) +
                 (given == 1 ? " is" : " are") + " given");

        // (an argument that is a matrix takes several registers)
        unsigned offset = static_cast<unsigned>(slot);
        for (size_t i=0; i<given; ++i)
        {
            const auto reg = static_cast<uint16_t>(base + offset);
            mNextReg = reg;
            const TypeRef want {desc.params[slot + i], desc.param_classes[slot + i]};
            const auto got = EvalTo(*call.operands[first_arg + i], reg, &want);
            ExpectArg(call.operands[first_arg + i]->loc, got, want,
                      "argument " + std::to_string(i+1) + " of '" + desc.name + "'");
            offset += Slots(want);
            mNextReg = static_cast<uint16_t>(base + offset);
            NoteReg(mNextReg);
        }
        mLoc = call.loc;
        NoteReg(base + std::max<unsigned>(offset, 1));

        if (!desc.results.empty())
            return FinishTupleCall(call, native, base);
        const TypeRef ret {desc.ret, desc.ret_class};
        if (ret.type == Type::Void)
        {
            mAsm.Emit(Op::CALL_NATIVE, base, native, base);
            mNextReg = base;
            return InReg(ret, base);
        }
        mNextReg = base;
        const auto dest = FinishDestN(hint, base, Slots(ret));
        mAsm.Emit(Op::CALL_NATIVE, dest, native, base);
        return InReg(ret, dest);
    }

    // a free function of the host
    Value EvalNativeCall(const ast::Expr& call, uint32_t native, int hint)
    {
        return EmitNativeCall(call, native, 1, mNextReg, false, hint);
    }

    // matrix:Column(index): a column of the matrix. The index is 0 based, as everywhere.
    Value EvalMatrixMethod(const ast::Expr& call, Value& matrix, int hint, uint16_t mark)
    {
        const auto type = matrix.type.type;
        if (call.text != "Column")
            Fail(call.loc, std::string("the type '") + TypeName(type) + "' has no method '" + call.text + "'");
        ExpectArgCount(call, "Column", 1);
        const auto count = SlotCount(type);
        const TypeRef unsigned_type {Type::Unsigned, nullptr};
        const TypeRef column_type {ColumnType(type), nullptr};
        const auto window = Reg(matrix);

        auto index = Eval(*call.operands[1]);
        Adapt(index, unsigned_type, call.operands[1]->loc);
        ExpectType(call.operands[1]->loc, index.type, unsigned_type, "the column of '" + std::string(TypeName(type)) + "'");
        if (index.is_const)
        {
            if (index.constant.u >= count)
                Fail(call.operands[1]->loc, "the matrix has " + std::to_string(count) + " columns, there is no column " +
                     std::to_string(index.constant.u) + " (the columns are 0 ... " + std::to_string(count - 1) + ")");
            // the column is a register of the window, nothing to compute
            return InReg(column_type, static_cast<uint16_t>(window + index.constant.u));
        }
        const auto column = Reg(index);
        mLoc = call.loc;
        const auto dest = FinishDest(hint, mark);
        mAsm.Emit(MatrixOp(Op::M_COL_2, type), dest, window, column);
        return InReg(column_type, dest);
    }

    // object:Method(...), a function of the object's class.
    Value EvalMethodCall(const ast::Expr& call, int hint)
    {
        const auto base = mNextReg;
        mNextReg = base;
        NoteReg(base + 1u);
        auto self_value = Eval(*call.operands[0], base);
        if (IsContainer(self_value.type))
            return EvalContainerMethod(call, self_value, hint, base);
        if (IsMatrix(self_value.type.type))
            return EvalMatrixMethod(call, self_value, hint, base);
        MoveTo(self_value, base);
        const auto self = self_value.type;
        mNextReg = static_cast<uint16_t>(base + 1);
        NoteReg(mNextReg);
        if (self.type == Type::String)
        {
            // the methods of the strings: s:len()
            if (call.text != "len")
                Fail(call.loc, "the type 'string' has no method '" + call.text + "'");
            ExpectArgCount(call, "len", 0);
            const auto dest = FinishDest(hint, base);
            mAsm.Emit(Op::LEN_S, dest, base);
            return InReg(TypeRef{Type::Unsigned, nullptr}, dest);
        }
        if (self.type != Type::Object)
            Fail(call.loc, "the type '" + Describe(self) + "' has no methods");
        if (IsNil(self))
            Fail(call.loc, "nil has no methods");
        const auto* cls = ClassNameOf(self);
        ASSERT(cls);
        // (the methods of the classes above the class are its methods)
        const auto overloads = mRegistry->FindMethods(HostClassOf(self), call.text);
        if (overloads.empty())
            Fail(call.loc, "the type '" + Describe(self) + "' has no method '" + call.text + "'");
        const auto native = overloads[0];
        // the class that has the method
        const auto* owner = mRegistry->Get(native).params.empty() ? nullptr :
                            mRegistry->ClassName(mRegistry->BaseClass(mRegistry->Get(native).param_classes[0]));
        if (!owner)
            Fail(call.loc, "'" + *cls + "." + call.text + "' is not a method of the type '" + Describe(self) + "'");
        // a method that has overloads: the types of the arguments select the one
        if (overloads.size() > 1)
        {
            mLoc = call.loc;
            if (NeedsNilCheck(self))
                mAsm.Emit(Op::NILCHECK, base);
            return EvalMethodOverload(call, *owner, overloads, base, hint);
        }
        // the object must be what the method works on
        if (!mRegistry->IsA(HostClassOf(self), mRegistry->Get(native).param_classes[0]))
            Fail(call.loc, "'" + *owner + "." + call.text + "' is not a method of the type '" + Describe(self) + "'");
        // using a nil object is a runtime error
        mLoc = call.loc;
        if (NeedsNilCheck(self))
            mAsm.Emit(Op::NILCHECK, base);
        return EmitNativeCall(call, native, 1, base, true, hint);
    }

    // A method that has overloads. The object is in the register base. The arguments are
    // evaluated and the overload that all of them fit is called, like the functions of a
    // library (the numbers that have no type yet become what the overload wants).
    Value EvalMethodOverload(const ast::Expr& call, const std::string& cls, const std::vector<uint32_t>& all,
                             uint16_t base, int hint)
    {
        const auto full = cls + "." + call.text;
        const auto given = call.operands.size() - 1;
        std::vector<uint32_t> candidates;
        for (const auto index : all)
        {
            const auto& desc = mRegistry->Get(index);
            if (desc.params.size() == given + 1 &&
                mRegistry->BaseClass(desc.param_classes[0]) == mRegistry->BaseClass(mRegistry->Get(all[0]).param_classes[0]))
                candidates.push_back(index);
        }
        if (candidates.empty())
        {
            std::string counts;
            for (const auto index : all)
            {
                const auto n = std::to_string(mRegistry->Get(index).params.size() - 1);
                if (counts.find(n) == std::string::npos)
                    counts += (counts.empty() ? "" : " or ") + n;
            }
            Fail(CallLoc(call), "'" + full + "' takes " + counts + " arguments but " + std::to_string(given) +
                 (given == 1 ? " is" : " are") + " given");
        }

        std::vector<Value> args;
        for (size_t i=1; i<call.operands.size(); ++i)
            args.push_back(Eval(*call.operands[i]));
        const auto param_of = [&](const NativeDesc& desc, size_t i) {
            return TypeRef {desc.params[i+1], desc.param_classes[i+1]};
        };

        uint32_t picked_index = 0;
        bool ambiguous = false;
        const NativeDesc* picked = PickOverload(candidates, args, 1, &picked_index, &ambiguous);
        if (ambiguous)
            Fail(CallLoc(call), "the call of '" + full + "' is ambiguous, more than one overload fits the arguments");
        if (!picked)
        {
            // the first overload with the right number of arguments says what is wrong
            const auto& desc = mRegistry->Get(candidates[0]);
            for (size_t i=0; i<args.size(); ++i)
            {
                if (FitRank(args[i], param_of(desc, i)) < 0)
                    Fail(call.operands[i+1]->loc, "argument " + std::to_string(i+1) + " of '" + full + "' cannot be " +
                         Describe(args[i].type) + ", the overloads take: " + OverloadList(candidates, 1));
            }
            Fail(CallLoc(call), "no overload of '" + full + "' fits the arguments");
        }

        const auto& desc = *picked;
        for (size_t i=0; i<args.size(); ++i)
        {
            const auto param = param_of(desc, i);
            Adapt(args[i], param, call.operands[i+1]->loc);
            ExpectArg(call.operands[i+1]->loc, args[i].type, param, "argument " + std::to_string(i+1) + " of '" + full + "'");
        }

        // the window of the call: the object and the arguments
        const auto window = mNextReg;
        NoteReg(window + 1u);
        EmitMoveN(window, base, 1);
        unsigned offset = 1;
        for (size_t i=0; i<args.size(); ++i)
        {
            MoveTo(args[i], static_cast<uint16_t>(window + offset));
            offset += SlotCount(desc.params[i+1]);
        }
        NoteReg(window + offset);
        mLoc = call.loc;
        if (!desc.results.empty())
            return FinishTupleCall(call, picked_index, static_cast<uint16_t>(window));
        const TypeRef ret {desc.ret, desc.ret_class};
        mNextReg = base;
        if (ret.type == Type::Void)
        {
            mAsm.Emit(Op::CALL_NATIVE, window, picked_index, window);
            return InReg(ret, window);
        }
        const auto dest = FinishDestN(hint, base, Slots(ret));
        mAsm.Emit(Op::CALL_NATIVE, dest, picked_index, window);
        return InReg(ret, dest);
    }

    // "(vec2), (float, float)": what the overloads take, for the error messages
    std::string OverloadList(const std::vector<uint32_t>& candidates, size_t skip) const
    {
        std::string text;
        for (const auto index : candidates)
        {
            const auto& desc = mRegistry->Get(index);
            std::string one = "(";
            for (size_t i=skip; i<desc.params.size(); ++i)
                one += (i > skip ? ", " : "") + Describe(TypeRef {desc.params[i], desc.param_classes[i]});
            text += (text.empty() ? "" : ", ") + one + ")";
        }
        return text;
    }

    // object.field of an object that isn't the script's own. The field is read by
    // calling the getter that the host bound.
    Value EvalObjectField(const ast::Expr& expr, Value& object, int hint, uint16_t mark, const TypeRef* wanted)
    {
        const auto* cls = ClassOfType(object.type);
        if (!cls)
            Fail(expr.loc, "nil has no fields");
        const auto* field = mRegistry->FindField(cls->tag, expr.text);
        // a property that the host reads by its name
        if (!field && !mRegistry->PropertyList(cls->tag, false).empty())
            return EvalObjectProperty(expr.loc, object, expr.text, nullptr, wanted, hint, mark);
        if (!field)
            Fail(expr.loc, "the type '" + Describe(object.type) + "' has no field '" + expr.text + "'");
        const auto obj  = Reg(object);
        const auto base = mNextReg;
        NoteReg(base + 1u);
        mLoc = expr.loc;
        mAsm.Emit(Op::MOV, base, obj);
        if (NeedsNilCheck(object.type))
            mAsm.Emit(Op::NILCHECK, base);
        const auto dest = FinishDest(hint, mark);
        mAsm.Emit(Op::CALL_NATIVE, dest, field->getter, base);
        return InReg(TypeRef{field->type, field->type_class}, dest);
    }

    // --- the properties of an object that the host reads and writes by their name ---
    // (see Registry::BindPropertyRead). The compiler does not know the properties, the type of the value is what
    // the script wants (a variable with a type, a parameter) or what it gives.

    // The expressions of object.property[index]
    struct ObjectElement {
        const ast::Expr* object = nullptr;
        const ast::Expr* field  = nullptr;
        const ast::Expr* index  = nullptr;
    };

    // Is the expression name.property[index], where the name is a variable that is an object of the host
    // (that is not the script's own) that has no field of that name but has properties by name.
    bool MatchObjectElement(const ast::Expr& expr, ObjectElement* match)
    {
        if (expr.kind != ast::ExprKind::Index || expr.operands[0]->kind != ast::ExprKind::Field)
            return false;
        const auto& field = *expr.operands[0];
        if (field.operands[0]->kind != ast::ExprKind::Name)
            return false;
        const auto& name = field.operands[0]->text;
        const auto* local = FindLocal(name);
        const auto* global = local ? nullptr : FindGlobal(name);
        if (!local && !global)
            return false;
        const auto& type = local ? local->type : global->type;
        if (type.type != Type::Object || IsSelf(type))
            return false;
        const auto* cls = ClassOfType(type);
        if (!cls || mRegistry->FindField(cls->tag, field.text))
            return false;
        if (mRegistry->PropertyList(cls->tag, false).empty() && mRegistry->PropertyList(cls->tag, true).empty())
            return false;
        match->object = field.operands[0].get();
        match->field  = &field;
        match->index  = expr.operands[1].get();
        return true;
    }

    // The register of the index of a property by name: an unsigned number.
    uint16_t EvalObjectPropertyIndex(const ast::Expr& expr, const std::string& name)
    {
        auto index = Eval(expr);
        const TypeRef index_type {Type::Unsigned, nullptr};
        Adapt(index, index_type, expr.loc);
        ExpectType(expr.loc, index.type, index_type, "the index of the property '" + name + "'");
        return Reg(index);
    }

    // The function that reads the type. Without a type that is wanted the class must have a single reader.
    const PropertyAccessDesc* PickPropertyRead(SourceLoc loc, const TypeRef& object_type, const std::string& name,
                                               const TypeRef* wanted)
    {
        const auto readers = mRegistry->PropertyList(ClassOfType(object_type)->tag, false);
        ASSERT(!readers.empty());
        if (wanted)
        {
            for (const auto* reader : readers)
            {
                if (Assignable(TypeRef {reader->type, reader->type_class}, *wanted))
                    return reader;
            }
            Fail(loc, "the property '" + name + "' of '" + Describe(object_type) + "' cannot be read as " + Describe(*wanted));
        }
        if (readers.size() > 1)
            Fail(loc, "the type of the property '" + name + "' is not known here, give it to a variable that has a type, for example: float value = object." + name);
        return readers[0];
    }

    // The function that writes the value. The numbers that have no type yet are written as a type that the class has.
    const PropertyAccessDesc* PickPropertyWrite(SourceLoc loc, const TypeRef& object_type, const std::string& name,
                                                const Value& value)
    {
        const auto* cls = ClassOfType(object_type);
        const auto writers = mRegistry->PropertyList(cls->tag, true);
        if (writers.empty())
            Fail(loc, "the properties of '" + Describe(object_type) + "' cannot be written");
        if (value.is_const && value.untyped)
        {
            std::vector<Type> order;
            if (value.untyped_float)
                order = {Type::Float, Type::Double};
            else if (value.ival < 0 || value.ival <= std::numeric_limits<int32_t>::max())
                order = {Type::Int, Type::Unsigned};
            else order = {Type::Unsigned, Type::Int};
            for (const auto type : order)
            {
                if (const auto* writer = mRegistry->FindPropertyWrite(cls->tag, type, nullptr))
                    return writer;
            }
        }
        else
        {
            if (const auto* writer = mRegistry->FindPropertyWrite(cls->tag, value.type.type, value.type.cls))
                return writer;
            const PropertyAccessDesc* found = nullptr;
            for (const auto* writer : writers)
            {
                if (!Assignable(value.type, TypeRef {writer->type, writer->type_class}))
                    continue;
                if (found)
                    Fail(loc, "the type of the value is not clear for the property '" + name + "', there are several types that it can be written as");
                found = writer;
            }
            if (found)
                return found;
        }
        Fail(loc, "the property '" + name + "' of '" + Describe(object_type) + "' cannot be written as " + Describe(value.type));
    }

    // object.property or object.property[index] of an object that is not the script's own. The object has
    // been evaluated. The host reads the property by its name when it's run.
    Value EvalObjectProperty(SourceLoc loc, Value& object, const std::string& name, const ast::Expr* index_expr,
                             const TypeRef* wanted, int hint, uint16_t mark)
    {
        if (!ClassOfType(object.type))
            Fail(loc, "nil has no properties");
        const auto* reader = PickPropertyRead(loc, object.type, name, wanted);
        const auto obj = Reg(object);
        const auto idx = index_expr ? EvalObjectPropertyIndex(*index_expr, name) : uint16_t(0);
        const TypeRef type {reader->type, reader->type_class};
        const auto width = Slots(type);
        const auto base = mNextReg;
        NoteReg(base + std::max(3u, width));
        mLoc = loc;
        mAsm.Emit(Op::MOV, base, obj);
        if (NeedsNilCheck(object.type))
            mAsm.Emit(Op::NILCHECK, base);
        LoadConst(static_cast<uint16_t>(base + 1), MakeConst(Type::String, MakeSlot(InternString(name))));
        if (index_expr)
            mAsm.Emit(Op::MOV, base + 2, idx);
        else LoadConst(static_cast<uint16_t>(base + 2), MakeConst(Type::Unsigned, MakeSlot(uint32_t(0))));
        const auto dest = FinishDestN(hint, mark, width);
        mAsm.Emit(Op::CALL_NATIVE, dest, reader->native, base);
        return InReg(type, dest);
    }

    // object.property = value, object.property[index] = value. The object is a local (the register) or a script
    // variable (the global).
    void CompileSetObjectProperty(const ast::Stmt& stmt, const TypeRef& type, uint16_t object_reg, const GlobalVar* global,
                                  const std::string& name, SourceLoc name_loc, const ast::Expr* index_expr)
    {
        const auto idx = index_expr ? EvalObjectPropertyIndex(*index_expr, name) : uint16_t(0);
        const auto base = mNextReg;
        NoteReg(base + 4u);
        mLoc = name_loc;
        if (global)
            mAsm.Emit(Op::LOADG, base, global->index);
        else
            mAsm.Emit(Op::MOV, base, object_reg);
        if (NeedsNilCheck(type))
            mAsm.Emit(Op::NILCHECK, base);
        LoadConst(static_cast<uint16_t>(base + 1), MakeConst(Type::String, MakeSlot(InternString(name))));
        if (index_expr)
            mAsm.Emit(Op::MOV, base + 2, idx);
        else LoadConst(static_cast<uint16_t>(base + 2), MakeConst(Type::Unsigned, MakeSlot(uint32_t(0))));
        mNextReg = static_cast<uint16_t>(base + 3);
        auto value = Eval(*stmt.value, base + 3);
        const auto* writer = PickPropertyWrite(stmt.value->loc, type, name, value);
        const TypeRef want {writer->type, writer->type_class};
        Adapt(value, want, stmt.value->loc);
        ExpectType(stmt.value->loc, value.type, want, "the value assigned to '" + name + "'");
        NoteReg(base + 3u + Slots(want));
        MoveTo(value, static_cast<uint16_t>(base + 3));
        mNextReg = static_cast<uint16_t>(base + 3 + Slots(want));
        mLoc = name_loc;
        mAsm.Emit(Op::CALL_NATIVE, base, writer->native, base);
    }

    // name.property[index] = value
    void CompileSetObjectElement(const ast::Stmt& stmt, const ObjectElement& match)
    {
        const auto& name = match.object->text;
        const auto* local = FindLocal(name);
        const auto* global = local ? nullptr : FindGlobal(name);
        ASSERT(local || global);
        CompileSetObjectProperty(stmt, local ? local->type : global->type, local ? local->reg : uint16_t(0), global,
                                 match.field->text, match.field->loc, match.index);
    }

    // local.field = value
    // object.field = value. The object is a local (in the register) or a script variable (the global).
    void CompileSetObjectField(const ast::Stmt& stmt, const TypeRef& type, uint16_t object_reg, const GlobalVar* global)
    {
        const auto& target = *stmt.target;
        const auto* cls = ClassOfType(type);
        ASSERT(cls);
        const auto* field = mRegistry->FindField(cls->tag, target.text);
        if (!field && (!mRegistry->PropertyList(cls->tag, true).empty() || !mRegistry->PropertyList(cls->tag, false).empty()))
        {
            CompileSetObjectProperty(stmt, type, object_reg, global, target.text, target.loc, nullptr);
            return;
        }
        if (!field)
            Fail(target.loc, "the type '" + Describe(type) + "' has no field '" + target.text + "'");
        if (!field->has_setter)
            Fail(target.loc, "the field '" + target.text + "' of '" + Describe(type) + "' is read-only");
        const auto base = mNextReg;
        NoteReg(base + 2u);
        if (global)
            mAsm.Emit(Op::LOADG, base, global->index);
        else
            mAsm.Emit(Op::MOV, base, object_reg);
        if (NeedsNilCheck(type))
            mAsm.Emit(Op::NILCHECK, base);
        mNextReg = static_cast<uint16_t>(base + 1);
        const TypeRef want {field->type, field->type_class};
        const auto got = EvalTo(*stmt.value, static_cast<uint16_t>(base + 1), &want);
        ExpectType(stmt.value->loc, got, want, "the value assigned to '" + target.text + "'");
        mNextReg = static_cast<uint16_t>(base + 2);
        mAsm.Emit(Op::CALL_NATIVE, base, field->setter, base);
    }

private:
    const CompileOptions& mOptions;
    const Registry* mRegistry = nullptr;
    // the object that the script runs for, if any. The type of this
    // object (in the callbacks) has its own tag so that it can be told
    // from the other objects of the host's type.
    const SelfDesc* mSelf = nullptr;
    // the properties that the code uses: the index in the description and the number in the program
    std::unordered_map<size_t, uint32_t> mUsedProperties;
    // the type that the expression that is being evaluated must have, for a property that is read by its name
    const TypeRef* mWantedRead = nullptr;
    const void* mSelfClass = nullptr;
    char mSelfTagStorage = 0;
    Program& mProgram;
    // What the code of the methods of the containers can use of the compiler (see compiler_methods.h).
    class Context final : public EmitContext
    {
    public:
        explicit Context(Compiler& compiler) : mCompiler(compiler) {}
        Assembler& Asm() override
        { return mCompiler.mAsm; }
        uint16_t Alloc() override
        { return mCompiler.Alloc(); }
        void NoteReg(unsigned count) override
        { mCompiler.NoteReg(count); }
        uint16_t NextReg() const override
        { return mCompiler.mNextReg; }
        void SetNextReg(uint16_t reg) override
        { mCompiler.mNextReg = reg; }
        uint16_t FinishDest(int hint, uint16_t mark) override
        { return mCompiler.FinishDest(hint, mark); }
        uint16_t FinishDestN(int hint, uint16_t mark, unsigned width) override
        { return mCompiler.FinishDestN(hint, mark, width); }
        unsigned Slots(const TypeRef& type) const override
        { return script::Slots(type); }
        bool HasDefaults(const TypeRef& type) const override
        { return mCompiler.HasDefaults(type); }
        uint32_t DefaultBlobOf(const TypeRef& element) override
        {
            ASSERT(element.type == Type::Struct);
            return mCompiler.DefaultBlob(*static_cast<const StructInfo*>(element.cls));
        }
        void EmitIntrinsic(Intrinsic id, int dest, std::initializer_list<IArg> args) override
        { mCompiler.EmitIntrinsic(id, dest, args); }
        void EmitLoadMem(const TypeRef& type, uint16_t dest, uint16_t addr, unsigned offset) override
        { mCompiler.EmitLoadMem(type, dest, addr, offset); }
        void EmitStoreMem(const TypeRef& type, uint16_t addr, unsigned offset, uint16_t src, const Owner& owner) override
        { mCompiler.EmitStoreMem(type, addr, offset, src, owner); }
        void EmitMoveN(uint16_t dest, uint16_t src, unsigned count) override
        { mCompiler.EmitMoveN(dest, src, count); }
        Value LoadElement(const MemPath& path, int hint, uint16_t mark) override
        { return mCompiler.LoadElement(path, hint, mark); }
        void SetLocation(SourceLoc loc) override
        { mCompiler.mLoc = loc; }
        [[noreturn]]
        void Fail(SourceLoc loc, const std::string& message) override
        { mCompiler.Fail(loc, message); }
    private:
        Compiler& mCompiler;
    };
    Context mContext {*this};

    Assembler mAsm;
    // the script that is being compiled when it's not the main script
    std::string mFile;
    // Where the compiler is in the source. Setting it also tells the assembler
    // the line that the instructions come from.
    struct Location {
        explicit Location(Assembler* assembler) : as(assembler) {}
        Location& operator=(const SourceLoc& value)
        {
            loc = value;
            as->SetLine(static_cast<unsigned>(value.line));
            return *this;
        }
        operator const SourceLoc&() const
        { return loc; }
        Assembler* as = nullptr;
        SourceLoc loc;
    };
    Location mLoc {&mAsm};
    std::set<std::string> mIncluded;
    std::vector<std::string> mIncludeStack;
    std::vector<ImportInfo> mImports;
    bool mInInitializer = false;
    std::vector<GlobalVar> mGlobals;
    // the structs of the script (the ones that it includes too)
    std::vector<std::unique_ptr<StructInfo>> mStructs;
    std::vector<std::unique_ptr<ArrayInfo>> mArrays;
    std::vector<std::unique_ptr<VectorInfo>> mVectors;
    std::vector<std::unique_ptr<DictInfo>> mDicts;
    // the blocks of bytes with the starting value of the elements of the arrays, for each struct
    std::map<const StructInfo*, uint32_t> mBlobs;
    bool mDefaultsChecked = false;
    // the values of the defaults of the fields, worked out when they are first needed
    std::map<const FieldInfo*, Value> mDefaults;
    // the number of slots that the script variables take
    uint32_t mNumGlobalSlots = 0;
    std::vector<FunctionInfo> mFunctions;
    std::map<std::array<uint32_t, 4>, uint32_t> mConstants;
    std::map<std::string, StringRef> mStrings;
    // the function that is being compiled
    std::vector<Local> mLocals;
    std::vector<Loop> mLoops;
    TypeRef mReturnType;
    size_t mScopeStart = 0;
    uint16_t mNextReg   = 0;
    uint16_t mLocalsTop = 0;
    unsigned mMaxReg    = 1;
    // The call that may give several values (the value of the declaration that is being compiled), the register of
    // the first value and the native that did (see CompileMultiDecl).
    const ast::Expr* mTupleCall = nullptr;
    uint16_t mTupleBase = 0;
    const NativeDesc* mTupleDesc = nullptr;
};

} // namespace

bool Compile(std::string_view source, const CompileOptions& options, Program* program, Error* error)
{
    *program = Program();
    Error local_error;
    Error* err = error ? error : &local_error;

    ast::Module module;
    if (!Parse(source, &module, err))
        return false;

    try
    {
        Compiler compiler(options, *program);
        compiler.Run(module);
    }
    catch (const CompileError& compile_error)
    {
        *err = compile_error.error;
        *program = Program();
        return false;
    }

    // The compiler must always produce a program that verifies. If it
    // doesn't it's a bug in the compiler and not an error in the script.
    std::string verify_error;
    if (!Verify(*program, &verify_error))
    {
        const auto message = "The compiler made an invalid program: " + verify_error + "\n" + Disassemble(*program);
        BUG(message.c_str());
    }
    return true;
}

} // namespace
