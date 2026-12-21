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

#include "warnpush.h"
#  include <glm/glm.hpp>
#  include <neargye/magic_enum.hpp>
#include "warnpop.h"

#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "base/assert.h"
#include "script/arena.h"
#include "script/opcode.h"
#include "script/ptr.h"
#include "script/ref.h"
#include "script/value.h"

namespace script
{
    // The mistakes of the scripts and the mistakes of the engine are handled
    // differently. A script is content, the game programmer's code, and it is
    // expected to be wrong sometimes. The script integration (the natives that are
    // bound to the registry) is the engine's code, it is expected to be right: its
    // own mistakes are BUG and ASSERT like everywhere in the engine.
    //
    // So when a native finds out that the script gave it something that it
    // can't work with (an index that is out of range, a value that the C++
    // type can't hold, an object that is nil) it must not assert. It raises a
    // script error: the call of the script is stopped, the VM reports the
    // error with the script's call stack (see VM::Call) and the engine goes on.
    // The native can't continue: the exception unwinds it. It must not have
    // changed anything that it can't leave as it is.
    class RuntimeError : public std::runtime_error
    {
    public:
        explicit RuntimeError(const std::string& message)
          : std::runtime_error(message)
        {}
    };

    [[noreturn]]
    inline void RaiseError(const std::string& message)
    { throw RuntimeError(message); }

    // Signature of the functions that the VM calls to execute a native
    // function. The thunk reads its arguments straight from the registers
    // starting at args and writes the return value (if any) to ret.
    // The ret slot may alias the first argument slot. The arena is the memory
    // for the values that live as long as the call of the script, for example
    // the strings that the native returns. The user is the pointer that the host
    // gave when the native was bound (see Registry::BindMethod), or nullptr.
    using NativeFn = void (*)(Slot* args, Slot* ret, Arena* arena, void* user);

    // An opaque identity for a C++ class. Every class has a unique tag.
    template<typename T>
    const void* ClassTag()
    {
        static const char tag = 0;
        return &tag;
    }

    // How the scripts can use a C++ class that has been bound (Registry::BindClass). The flags can be combined.
    //
    // The scripts have two kinds of types for a class Foobar:
    //   Foobar      a value, in the script's memory. The scripts make it (the class has a constructor) or a native
    //               returns it by value. A native gets it as a const Foobar& or a Foobar. It is valid for the call
    //               that the script is running in, so the script can't store it in a variable.
    //   FoobarRef   a reference to an object that lives somewhere else (the engine, or the VM that holds it for
    //               the script). It is the same type whatever the C++ pointer type is (perma_ptr, borrowed_ptr,
    //               std::shared_ptr, std::unique_ptr). It can be stored in a script variable and it can be nil, so the
    //               script checks that before it uses the object. A nil reference is a script error when the object is used.
    enum class Usage : unsigned {
        // only the reference type exists, the scripts can't make the object or have it as a value (Entity)
        Ref   = 1,
        // only the value type exists (EntityArgs)
        Value = 2,
        // (with Ref) the references are only valid in the function that gets them: an object that the engine gives
        // for the call and that goes away when it likes, and that has no way to tell (TextItem). The scripts can have the
        // reference in a local variable and a parameter, but not in a script variable: that is a compile error. The
        // natives return it as scoped_ptr<T>, and as nothing else. The promise of the host: it does not delete the
        // object while a call of the script is running (it is the same promise that borrowed_ptr needs, only for the
        // duration of the call and not until the host asks the VM to clear the references).
        Scoped = 4
    };
    constexpr Usage operator|(Usage a, Usage b) noexcept
    { return static_cast<Usage>(static_cast<unsigned>(a) | static_cast<unsigned>(b)); }
    constexpr bool Has(Usage usage, Usage flag) noexcept
    { return (static_cast<unsigned>(usage) & static_cast<unsigned>(flag)) != 0; }

    // What a class description describes.
    enum class Kind {
        // the C++ class (the value type and the methods)
        Class,
        // the reference type of a class, FoobarRef
        Ref
    };

    // How the memory of the values of a class is allocated.
    enum class Allocation {
        // In the VM's arena of the call (see Arena). Allocating is cheap and
        // all of it is released at once when the next call begins. The destructors
        // are run then.
        Arena
    };

    // The class that is the type of a reference to a C++ class T. It's only a tag for the type, there are no
    // objects of it.
    template<typename T>
    struct RefTo {};

    // The tag of the reference type of the class T (FoobarRef) for the hosts that describe the types of the
    // parameters of a callback.
    template<typename T>
    const void* RefClassTag()
    { return ClassTag<RefTo<std::remove_cv_t<T>>>(); }

    // The classes that are related by inheritance (Registry::BindDerived) share one kind of pointer in the registers
    // of the VM: the pointer to the root of the hierarchy, the class that all of them derive from (uik::Widget).
    // A cast of a reference then doesn't change it, and two references to the same object are equal. The natives
    // that work on a class of the hierarchy convert the pointer to what they need with a static_cast, so the
    // host says what the root is:
    //
    //   template<> struct script::ClassRoot<uik::PushButton> { using Type = uik::Widget; };
    //
    // A class that is not in a hierarchy needs nothing.
    template<typename T>
    struct ClassRoot { using Type = T; };

    namespace detail
    {
        // The pointer that the registers have for an object of the class T (the pointer to its root class).
        template<typename T>
        inline void* ToSlot(T* object)
        {
            using Root = typename ClassRoot<std::remove_cv_t<T>>::Type;
            return const_cast<void*>(static_cast<const void*>(static_cast<const Root*>(object)));
        }
        // The pointer to the object of the class T from the pointer that the registers have.
        template<typename T>
        inline T* FromSlot(const void* pointer)
        {
            using Root = typename ClassRoot<std::remove_cv_t<T>>::Type;
            return const_cast<T*>(static_cast<const T*>(static_cast<const Root*>(pointer)));
        }
        // The shared pointer of the class E from the shared pointer that a reference holds (to the root class).
        template<typename E>
        inline std::shared_ptr<E> SharedAs(const std::shared_ptr<void>& pointer)
        {
            using Root = typename ClassRoot<std::remove_cv_t<E>>::Type;
            return std::static_pointer_cast<E>(std::static_pointer_cast<Root>(pointer));
        }
        // The shared pointer that a reference holds: the one to the root class.
        template<typename T>
        inline std::shared_ptr<void> SharedHeld(const std::shared_ptr<T>& pointer)
        {
            using Root = typename ClassRoot<std::remove_cv_t<T>>::Type;
            return std::static_pointer_cast<void>(std::shared_ptr<Root>(std::const_pointer_cast<std::remove_cv_t<T>>(pointer)));
        }
    }

    namespace detail
    {
        template<typename T> struct AlwaysFalse : std::false_type {};

        template<typename T>
        using Plain = std::remove_cv_t<std::remove_reference_t<T>>;

        // The language has two integer types, int and unsigned. The C++
        // integer types are mapped to them by their signedness: the signed
        // ones are int and the unsigned ones are unsigned. The script's
        // integers are 32 bits. A wider C++ integer (size_t for example) takes
        // the script's value without loss. A value from C++ that doesn't fit,
        // or a script's value that doesn't fit a narrower C++ integer, is a
        // programming error, see LoadValue and StoreValue.
        // bool and the character types are not integers here.
        template<typename T>
        constexpr bool IsIntegerType =
            std::is_integral_v<T> &&
            !std::is_same_v<T, bool> &&
            !std::is_same_v<T, char> &&
            !std::is_same_v<T, wchar_t> &&
            !std::is_same_v<T, char16_t> &&
            !std::is_same_v<T, char32_t>;

        // The size of a square glm matrix.
        template<typename M>
        constexpr int MatrixSize = std::is_same_v<M, glm::mat2> ? 2 : std::is_same_v<M, glm::mat3> ? 3 : 4;

        // (an enum is a value of the script, the number of the value, see Registry::BindEnum)
        template<typename T> struct IsValueType : std::bool_constant<IsIntegerType<T> || std::is_enum_v<T>> {};
        template<> struct IsValueType<bool>      : std::true_type {};
        template<> struct IsValueType<float>     : std::true_type {};
        template<> struct IsValueType<double>    : std::true_type {};
        template<> struct IsValueType<std::string>      : std::true_type {};
        template<> struct IsValueType<std::string_view> : std::true_type {};
        template<> struct IsValueType<glm::vec2> : std::true_type {};
        template<> struct IsValueType<glm::vec3> : std::true_type {};
        template<> struct IsValueType<glm::vec4> : std::true_type {};
        template<> struct IsValueType<glm::mat2> : std::true_type {};
        template<> struct IsValueType<glm::mat3> : std::true_type {};
        template<> struct IsValueType<glm::mat4> : std::true_type {};

        template<typename T>
        constexpr Type TypeOf()
        {
            using U = Plain<T>;
            if constexpr (std::is_void_v<U>)
                return Type::Void;
            else if constexpr (std::is_same_v<U, bool>)
                return Type::Bool;
            else if constexpr (IsIntegerType<U>)
                return std::is_signed_v<U> ? Type::Int : Type::Unsigned;
            else if constexpr (std::is_same_v<U, float>)
                return Type::Float;
            else if constexpr (std::is_same_v<U, double>)
                return Type::Double;
            else if constexpr (std::is_same_v<U, std::string> || std::is_same_v<U, std::string_view>)
                return Type::String;
            else if constexpr (std::is_same_v<U, glm::vec2>)
                return Type::Vec2;
            else if constexpr (std::is_same_v<U, glm::vec3>)
                return Type::Vec3;
            else if constexpr (std::is_same_v<U, glm::vec4>)
                return Type::Vec4;
            else if constexpr (std::is_same_v<U, glm::mat2>)
                return Type::Mat2;
            else if constexpr (std::is_same_v<U, glm::mat3>)
                return Type::Mat3;
            else if constexpr (std::is_same_v<U, glm::mat4>)
                return Type::Mat4;
            else if constexpr (std::is_enum_v<U>)
                return Type::Enum;
            else if constexpr (std::is_pointer_v<U> || std::is_class_v<U>)
                return Type::Object;
            else
                static_assert(AlwaysFalse<U>::value, "unsupported type in native function signature");
        }

        // The smart pointers and the pointer wrappers, see ptr.h
        template<typename T> struct PointerKind { static constexpr bool kIs = false; };
        template<typename T> struct PointerKind<perma_ptr<T>>      { static constexpr bool kIs = true; using Class = T; };
        template<typename T> struct PointerKind<borrowed_ptr<T>>   { static constexpr bool kIs = true; using Class = T; };
        template<typename T> struct PointerKind<scoped_ptr<T>>     { static constexpr bool kIs = true; using Class = T; };
        template<typename T> struct PointerKind<nullable_ptr<T>>   { static constexpr bool kIs = true; using Class = T; };
        template<typename T> struct PointerKind<std::shared_ptr<T>> { static constexpr bool kIs = true; using Class = T; };
        template<typename T, typename D> struct PointerKind<std::unique_ptr<T, D>> { static constexpr bool kIs = true; using Class = T; };

        template<typename T> constexpr bool IsPointerType = PointerKind<Plain<T>>::kIs;
        template<typename T> struct IsNullablePointer : std::false_type {};
        template<typename T> struct IsNullablePointer<nullable_ptr<T>> : std::true_type {};
        template<typename T> struct IsSharedPointer : std::false_type {};
        template<typename T> struct IsSharedPointer<std::shared_ptr<T>> : std::true_type {};
        template<typename T> struct IsPermaPointer : std::false_type {};
        template<typename T> struct IsPermaPointer<perma_ptr<T>> : std::true_type {};
        template<typename T> struct IsBorrowedPointer : std::false_type {};
        template<typename T> struct IsBorrowedPointer<borrowed_ptr<T>> : std::true_type {};
        template<typename T> struct IsScopedPointer : std::false_type {};
        template<typename T> struct IsScopedPointer<scoped_ptr<T>> : std::true_type {};
        template<typename T> struct IsUniquePointer : std::false_type {};
        template<typename T, typename D> struct IsUniquePointer<std::unique_ptr<T, D>> : std::true_type {};

        // std::tuple: the result of a native that gives several values. The script takes them apart
        // with a declaration (bool ok, float mass = f()), a tuple is not a value of the language.
        template<typename T> struct IsTuple : std::false_type {};
        template<typename... T> struct IsTuple<std::tuple<T...>> : std::true_type {};

        // An object of a class that has been bound: a class, not a value type of the language
        // and not a pointer wrapper.
        template<typename T>
        constexpr bool IsObjectClass = std::is_class_v<Plain<T>> && !IsValueType<Plain<T>>::value && !IsPointerType<T> &&
                                       !IsTuple<Plain<T>>::value;

        // A function that returns an object of a class by value (not a pointer or a
        // reference, and not one of the value types of the language).
        template<typename R>
        constexpr bool IsObjectByValue = IsObjectClass<R> && !std::is_reference_v<R>;

        // The tag of the class that a parameter has: the class itself for a value or a reference to the
        // class that the script can pass a value or a reference to (const Foobar&, Foobar), the reference type for
        // a pointer (Foobar*, nullable_ptr<Foobar>, std::shared_ptr<Foobar>): that takes a reference only.
        template<typename T>
        const void* ParamClassOf()
        {
            using U = Plain<T>;
            if constexpr (std::is_pointer_v<U>)
                return RefClassTag<std::remove_pointer_t<U>>();
            else if constexpr (IsPointerType<U>)
                return RefClassTag<typename PointerKind<U>::Class>();
            else if constexpr (std::is_class_v<U> && !IsValueType<U>::value)
                return ClassTag<U>();
            else if constexpr (std::is_enum_v<U>)
                return ClassTag<U>();
            else
                return nullptr;
        }

        // The tag of the class of a result: a pointer is the reference type, an object is the class.
        template<typename T>
        const void* ReturnClassOf()
        {
            using U = Plain<T>;
            if constexpr (IsTuple<U>::value)
                return nullptr;
            else if constexpr (IsPointerType<U>)
                return RefClassTag<typename PointerKind<U>::Class>();
            else if constexpr (std::is_class_v<U> && !IsValueType<U>::value)
                return ClassTag<U>();
            else if constexpr (std::is_enum_v<U>)
                return ClassTag<U>();
            else
                return nullptr;
        }

        // The type of the result in the descriptor: a tuple is not one value, its values are the results.
        template<typename R>
        constexpr Type ReturnTypeOf()
        {
            if constexpr (IsTuple<Plain<R>>::value)
                return Type::Void;
            else
                return TypeOf<R>();
        }

        // The value of a tuple: a value of the language or a class by value (a pointer says how long the object
        // lives and that is a question of its own for every value, so the tuples don't have them).
        template<typename E>
        constexpr bool IsTupleElement = !std::is_reference_v<E> && !std::is_const_v<E> &&
                                        (IsValueType<E>::value || IsObjectByValue<E>);

        template<typename... E>
        std::vector<Type> TupleTypes(std::tuple<E...>*)
        {
            static_assert((IsTupleElement<E> && ...), "the values of a tuple that a native returns are values of the language "
                                                      "or classes by value (no references, no pointers)");
            return {TypeOf<E>()...};
        }
        template<typename... E>
        std::vector<const void*> TupleClasses(std::tuple<E...>*)
        { return {ReturnClassOf<E>()...}; }

        // The types and the classes of the values that the result has, empty when it is not a tuple.
        template<typename R>
        std::vector<Type> ResultTypes()
        {
            if constexpr (IsTuple<Plain<R>>::value)
                return TupleTypes(static_cast<Plain<R>*>(nullptr));
            else
                return {};
        }
        template<typename R>
        std::vector<const void*> ResultClasses()
        {
            if constexpr (IsTuple<Plain<R>>::value)
                return TupleClasses(static_cast<Plain<R>*>(nullptr));
            else
                return {};
        }

        // Value <-> slot conversions.
        // The script's value to a C++ value. The integers that are narrower
        // than the script's must be able to hold the value.
        template<typename T>
        T LoadValue(const Slot& slot)
        {
            if constexpr (std::is_same_v<T, bool>)
                return slot.i != 0;
            else if constexpr (std::is_enum_v<T>)
                return static_cast<T>(LoadValue<std::underlying_type_t<T>>(slot));
            else if constexpr (IsIntegerType<T> && std::is_signed_v<T>)
            {
                if constexpr (sizeof(T) < sizeof(int32_t))
                {
                    if (!(slot.i >= std::numeric_limits<T>::min() && slot.i <= std::numeric_limits<T>::max()))
                        RaiseError("the value " + std::to_string(slot.i) + " is out of range, it must be from " +
                                   std::to_string(static_cast<int64_t>(std::numeric_limits<T>::min())) + " to " +
                                   std::to_string(static_cast<int64_t>(std::numeric_limits<T>::max())));
                }
                return static_cast<T>(slot.i);
            }
            else if constexpr (IsIntegerType<T>)
            {
                if constexpr (sizeof(T) < sizeof(uint32_t))
                {
                    if (!(slot.u <= std::numeric_limits<T>::max()))
                        RaiseError("the value " + std::to_string(slot.u) + " is out of range, it must be at most " +
                                   std::to_string(static_cast<uint64_t>(std::numeric_limits<T>::max())));
                }
                return static_cast<T>(slot.u);
            }
            else if constexpr (std::is_same_v<T, float>)
                return slot.f;
            else if constexpr (std::is_same_v<T, double>)
                return slot.d;
            else if constexpr (std::is_same_v<T, std::string_view>)
                return std::string_view(slot.s.data, slot.s.size);
            else if constexpr (std::is_same_v<T, std::string>)
                return std::string(slot.s.data, slot.s.size);
            else if constexpr (std::is_same_v<T, glm::vec2>)
                return glm::vec2(slot.v[0], slot.v[1]);
            else if constexpr (std::is_same_v<T, glm::vec3>)
                return glm::vec3(slot.v[0], slot.v[1], slot.v[2]);
            else if constexpr (std::is_same_v<T, glm::vec4>)
                return glm::vec4(slot.v[0], slot.v[1], slot.v[2], slot.v[3]);
            else if constexpr (std::is_same_v<T, glm::mat2> || std::is_same_v<T, glm::mat3> || std::is_same_v<T, glm::mat4>)
            {
                // A matrix is in consecutive slots, a column in each. The slot is the first.
                T m;
                constexpr int N = MatrixSize<T>;
                for (int c=0; c<N; ++c)
                    for (int r=0; r<N; ++r)
                        m[c][r] = (&slot)[c].v[r];
                return m;
            }
            else static_assert(AlwaysFalse<T>::value, "unsupported value type");
        }

        // A C++ value to the script's value. The integers that are wider
        // than the script's must fit in it.
        template<typename T, std::enable_if_t<IsIntegerType<T>, int> = 0>
        inline void StoreValue(Slot& slot, T value)
        {
            if constexpr (std::is_signed_v<T>)
            {
                if constexpr (sizeof(T) > sizeof(int32_t))
                    ASSERT(value >= std::numeric_limits<int32_t>::min() && value <= std::numeric_limits<int32_t>::max());
                slot = MakeSlot(static_cast<int32_t>(value));
            }
            else
            {
                if constexpr (sizeof(T) > sizeof(uint32_t))
                    ASSERT(value <= std::numeric_limits<uint32_t>::max());
                slot = MakeSlot(static_cast<uint32_t>(value));
            }
        }
        // An enum is the number of its value (of the integer type that it has, an int or an unsigned in the script).
        template<typename T, std::enable_if_t<std::is_enum_v<T>, int> = 0>
        inline void StoreValue(Slot& slot, T value)
        { StoreValue(slot, static_cast<std::underlying_type_t<T>>(value)); }
        inline void StoreValue(Slot& slot, bool value)      { slot = MakeSlot(value); }
        inline void StoreValue(Slot& slot, float value)     { slot = MakeSlot(value); }
        inline void StoreValue(Slot& slot, double value)    { slot = MakeSlot(value); }
        inline void StoreValue(Slot& slot, const glm::vec2& value) { slot = MakeSlot(value.x, value.y); }
        inline void StoreValue(Slot& slot, const glm::vec3& value) { slot = MakeSlot(value.x, value.y, value.z); }
        inline void StoreValue(Slot& slot, const glm::vec4& value) { slot = MakeSlot(value.x, value.y, value.z, value.w); }
        // A matrix is stored in consecutive slots, a column in each. The slot is the first.
        template<typename M>
        inline void StoreMatrixValue(Slot& slot, const M& value)
        {
            constexpr int N = MatrixSize<M>;
            for (int c=0; c<N; ++c)
            {
                (&slot)[c] = MakeSlot(0);
                for (int r=0; r<N; ++r)
                    (&slot)[c].v[r] = value[c][r];
            }
        }
        inline void StoreValue(Slot& slot, const glm::mat2& value) { StoreMatrixValue(slot, value); }
        inline void StoreValue(Slot& slot, const glm::mat3& value) { StoreMatrixValue(slot, value); }
        inline void StoreValue(Slot& slot, const glm::mat4& value) { StoreMatrixValue(slot, value); }

        // Convert a parameter of the native function (as declared in C++)
        // from a register. A value type is passed by value or by const reference. An object
        // of a class is passed by reference or by value (a copy) and takes a value or a reference of the
        // script, or as a pointer or a smart pointer and takes only a reference.
        // Nothing that the native gets is nil unless it says so with nullable_ptr: a nil that the
        // script gives is a script error, so the C++ functions can assume that the caller is right.
        template<typename P>
        struct Param {
            using V = Plain<P>;
            static constexpr bool kIsValue    = IsValueType<V>::value;
            static constexpr bool kIsPointer  = std::is_pointer_v<V>;
            static constexpr bool kIsNullable = IsNullablePointer<V>::value;
            static constexpr bool kIsShared   = IsSharedPointer<V>::value;
            static constexpr bool kIsObject   = IsObjectClass<P>;

            static_assert(kIsValue || kIsPointer || kIsNullable || kIsShared || kIsObject,
                          "unsupported parameter type in native function: use a value, a const reference, a pointer, "
                          "nullable_ptr or std::shared_ptr (a std::unique_ptr cannot be given to C++, the VM owns the object)");
            static_assert(!(kIsValue && std::is_lvalue_reference_v<P> && !std::is_const_v<std::remove_reference_t<P>>),
                          "value types cannot be passed by a non-const reference");
            static_assert(!std::is_rvalue_reference_v<P>, "a parameter cannot be an rvalue reference");
            static_assert(!(kIsObject && !std::is_reference_v<P> && !std::is_copy_constructible_v<V>),
                          "an object that is passed by value must be copyable, take it by const reference");

            // What is read from the register: the value, the pointer or the smart pointer.
            using Holder = std::conditional_t<kIsObject, V*, V>;

            // The number is the position of the argument (the first is 1) for
            // the error message.
            static Holder Load(const Slot& slot, size_t position)
            {
                if constexpr (kIsValue)
                    return LoadValue<V>(slot);
                else if constexpr (kIsNullable)
                    return V(FromSlot<typename PointerKind<V>::Class>(slot.p));
                else if constexpr (kIsShared)
                {
                    if (!slot.p)
                        RaiseError("argument " + std::to_string(position) + " is nil");
                    const auto* holder = slot.r.control ? static_cast<const RefControl*>(slot.r.control) : nullptr;
                    if (!holder || holder->kind != RefControl::Kind::Shared)
                        RaiseError("argument " + std::to_string(position) + " is not a shared object, the function needs one that is shared");
                    return SharedAs<typename V::element_type>(static_cast<const SharedHolder*>(holder)->ptr);
                }
                else
                {
                    // An object that is passed to the function must be there.
                    if (!slot.p)
                        RaiseError("argument " + std::to_string(position) + " is nil");
                    return FromSlot<std::remove_pointer_t<Holder>>(slot.p);
                }
            }
            static P Pass(Holder& holder)
            {
                if constexpr (kIsObject)
                    return *holder;
                else
                    return holder;
            }
        };

        // A string that a native returns is copied to the arena. The native's
        // string can be a temporary, or it can be a string of the engine that
        // changes later, the script gets its own copy that lives for the call.
        inline void StoreString(Slot& slot, std::string_view text, Arena* arena)
        {
            const auto copy = arena->Copy(text);
            // a script that makes too many strings is an error of the script
            if (copy.size != text.size())
                RaiseError("the script used too much memory for strings");
            slot = MakeSlot(copy);
        }

        // A value of a class that a native made in the arena of the call and returns
        // as it is (the constructor of a class).
        template<typename T>
        struct ArenaObject {
            T* object = nullptr;
        };
        template<typename T> struct IsArenaObject : std::false_type {};
        template<typename T> struct IsArenaObject<ArenaObject<T>> : std::true_type {};

        // A reference to an object that the VM keeps for the script: the holder is counted, the memory of the call has
        // one count and gives it back when the call has ended.
        inline Slot MakeHeldRef(void* object, ObjectHolder* holder, Arena* arena)
        {
            if (!arena->RegisterFinalizer(holder, [](void* h) { static_cast<ObjectHolder*>(h)->Release(); }))
            {
                holder->Release();
                RaiseError("the script made too many objects or used too much memory");
            }
            // (the control of a reference is the RefControl part of the holder)
            return MakeRefSlot(object, static_cast<const RefControl*>(holder));
        }

        template<typename R>
        inline void StoreReturn(Slot& slot, R&& value, Arena* arena);

        // The values of a tuple are in the registers one after another (a matrix takes more than one).
        template<typename... E, size_t... I>
        inline void StoreTupleValues(Slot* slots, std::tuple<E...>&& value, Arena* arena, std::index_sequence<I...>)
        {
            constexpr std::array<size_t, sizeof...(E) + 1> offsets = []() {
                std::array<size_t, sizeof...(E) + 1> o {};
                size_t index = 0;
                size_t sum   = 0;
                ((o[index++] = sum, sum += SlotCount(TypeOf<E>())), ...);
                o[sizeof...(E)] = sum;
                return o;
            }();
            (StoreReturn<E>(slots[offsets[I]], std::move(std::get<I>(value)), arena), ...);
        }

        template<typename R>
        inline void StoreReturn(Slot& slot, R&& value, Arena* arena)
        {
            using U = Plain<R>;
            if constexpr (IsTuple<U>::value)
                StoreTupleValues(&slot, std::move(value), arena, std::make_index_sequence<std::tuple_size_v<U>>{});
            else if constexpr (std::is_same_v<U, std::string> || std::is_same_v<U, std::string_view>)
                StoreString(slot, std::string_view(value), arena);
            else if constexpr (IsValueType<U>::value)
                StoreValue(slot, value);
            else if constexpr (std::is_pointer_v<U>)
                static_assert(AlwaysFalse<U>::value, "a native cannot return a raw pointer: it says nothing about how long the object lives. "
                                                    "Return perma_ptr<T>, borrowed_ptr<T>, std::shared_ptr<T> or std::unique_ptr<T>");
            else if constexpr (IsNullablePointer<U>::value)
                static_assert(AlwaysFalse<U>::value, "nullable_ptr is for the parameters of a function");
            else if constexpr (IsSharedPointer<U>::value)
            {
                // the pointer that the script has is the pointer to the root class of the object's class
                if (!value)
                    slot = MakeSlot(0);
                else
                {
                    slot = MakeHeldRef(ToSlot(value.get()), new SharedHolder(SharedHeld(value)), arena);
                }
            }
            else if constexpr (IsUniquePointer<U>::value)
            {
                // std::unique_ptr: the object is the VM's from now on
                using T = std::remove_cv_t<typename PointerKind<U>::Class>;
                static_assert(std::is_same_v<U, std::unique_ptr<typename PointerKind<U>::Class>>,
                              "a std::unique_ptr with a deleter cannot be returned");
                T* object = const_cast<T*>(value.get());
                if (!object)
                    slot = MakeSlot(0);
                else
                {
                    value.release();
                    slot = MakeHeldRef(ToSlot(object), new UniqueHolder(ToSlot(object), [](void* o) { delete FromSlot<T>(o); }), arena);
                }
            }
            else if constexpr (IsPermaPointer<U>::value)
                slot = MakeRefSlot(ToSlot(value.get()), nullptr);
            else if constexpr (IsScopedPointer<U>::value)
                slot = MakeRefSlot(ToSlot(value.get()), nullptr);
            else if constexpr (IsBorrowedPointer<U>::value)
            {
                void* object = ToSlot(value.get());
                slot = object ? MakeRefSlot(object, BorrowedControl()) : MakeSlot(0);
            }
            else if constexpr (std::is_lvalue_reference_v<R> && IsObjectClass<R>)
                static_assert(AlwaysFalse<U>::value, "a native cannot return a reference to an object (T& or const T&): the "
                              "signature does not say what the script gets. Return perma_ptr<T> or borrowed_ptr<T> (the address of "
                              "the object, for as long as the engine keeps it), std::shared_ptr<T>, or a copy (T)");
            else if constexpr (std::is_lvalue_reference_v<R>)
                static_assert(AlwaysFalse<U>::value, "unsupported reference return type in native function");
            else if constexpr (IsArenaObject<U>::value)
                slot = MakeSlot(static_cast<void*>(value.object));
            else if constexpr (std::is_class_v<U>)
            {
                // An object that is returned by value is made in the memory of the
                // call (the class must have the usage Value with Allocation::Arena).
                U* object = arena->Create<U>(std::forward<R>(value));
                if (!object)
                    RaiseError("the script made too many objects or used too much memory");
                slot = MakeSlot(static_cast<void*>(object));
            }
            else
                static_assert(AlwaysFalse<U>::value, "unsupported return type in native function");
        }

        // Can the function change the object that the parameter is about? A pointer or a reference that is not
        // const can (T*, T&, std::shared_ptr<T>). A value, a copy and everything that is const cannot.
        template<typename P>
        constexpr bool IsMutableParam()
        {
            using V = Plain<P>;
            if constexpr (std::is_pointer_v<V>)
                return !std::is_const_v<std::remove_pointer_t<V>>;
            else if constexpr (IsPointerType<V>)
                return !std::is_const_v<typename PointerKind<V>::Class>;
            else if constexpr (IsObjectClass<P>)
                return std::is_lvalue_reference_v<P> && !std::is_const_v<std::remove_reference_t<P>>;
            else
                return false;
        }

        // Is the result a pointer or a reference to an object that is const?
        template<typename R>
        constexpr bool ReturnsConstObject()
        {
            using U = Plain<R>;
            if constexpr (IsPointerType<U>)
                return std::is_const_v<typename PointerKind<U>::Class>;
            else
                return false;
        }

        // Where the arguments are: the offset of the slot of every one of them.
        template<typename... A>
        constexpr std::array<size_t, sizeof...(A) + 1> SlotOffsets()
        {
            std::array<size_t, sizeof...(A) + 1> offsets {};
            size_t index = 0;
            size_t sum   = 0;
            ((offsets[index++] = sum, sum += SlotCount(TypeOf<A>())), ...);
            offsets[sizeof...(A)] = sum;
            return offsets;
        }

        template<typename R, typename... A, typename F, size_t... I>
        inline void Invoke(F&& call, Slot* args, Slot* ret, Arena* arena, std::index_sequence<I...>)
        {
            // all the arguments are read out of the registers before the
            // function is called so the return value may alias the arguments.
            // (a matrix takes more than one slot so the arguments are not at their index)
            constexpr auto offsets = SlotOffsets<A...>();
            std::tuple<typename Param<A>::Holder...> holders{Param<A>::Load(args[offsets[I]], I + 1)...};
            (void)holders;
            if constexpr (std::is_void_v<R>)
                call(Param<A>::Pass(std::get<I>(holders))...);
            else
                StoreReturn<R>(*ret, call(Param<A>::Pass(std::get<I>(holders))...), arena);
        }

        // The host can give a native a pointer (the cookie) when it is bound. The pointer is
        // the last argument of the C++ function and the script doesn't see it: it's not one
        // of the parameters of the native in the script. NoCookie is for the natives that
        // have none.
        struct NoCookie {};

        template<typename... T>
        struct TypeList {};

        // A list of the types without the last one.
        template<typename List, typename Sequence>
        struct WithoutLast;
        template<typename... T, size_t... I>
        struct WithoutLast<TypeList<T...>, std::index_sequence<I...>> {
            using Type = TypeList<std::tuple_element_t<I, std::tuple<T...>>...>;
        };

        // The parameters of a C++ function that the script gives: all of them except for the
        // cookie when the native has one.
        template<typename Cookie, typename... A>
        struct ScriptParams {
            static constexpr bool HasCookie = !std::is_same_v<Cookie, NoCookie>;
            static_assert(!HasCookie || sizeof...(A) > 0, "a function that has a cookie must take it as the last parameter");
            static constexpr size_t Count = HasCookie ? sizeof...(A) - 1 : sizeof...(A);
            using Type = typename WithoutLast<TypeList<A...>, std::make_index_sequence<Count>>::Type;
        };

        // The cookie that the host gave must be what the function takes as its last parameter.
        template<typename Cookie, typename... A>
        constexpr void CheckCookie()
        {
            if constexpr (!std::is_same_v<Cookie, NoCookie>)
            {
                using Last = std::tuple_element_t<sizeof...(A) - 1, std::tuple<A...>>;
                static_assert(std::is_pointer_v<Cookie>, "the cookie is a pointer");
                static_assert(std::is_convertible_v<Cookie, Last>,
                              "the last parameter of the function must be the type of the pointer that the host gave");
            }
        }

        template<typename... S>
        std::vector<bool> MutablesOf(TypeList<S...>)
        { return {IsMutableParam<S>()...}; }

        template<typename... S>
        std::vector<Type> TypesOf(TypeList<S...>)
        { return {TypeOf<S>()...}; }
        template<typename... S>
        std::vector<const void*> ClassesOf(TypeList<S...>)
        { return {ParamClassOf<S>()...}; }

        // Describes a native function binding. The cookie is the type of the pointer
        // that the host gave or NoCookie.
        template<auto Fn, typename Cookie, typename Sig> struct ThunkImpl;

        // noexcept is a part of the type of a function. The engine's functions have it
        // and it doesn't matter here. Strip it so that the specializations below only
        // need to deal with the plain signatures. (MSVC can't deduce noexcept(N).)
        template<typename T> struct StripNoexcept { using Type = T; };
        template<typename R, typename... A>
        struct StripNoexcept<R (*)(A...) noexcept> { using Type = R (*)(A...); };
        template<typename C, typename R, typename... A>
        struct StripNoexcept<R (C::*)(A...) noexcept> { using Type = R (C::*)(A...); };
        template<typename C, typename R, typename... A>
        struct StripNoexcept<R (C::*)(A...) const noexcept> { using Type = R (C::*)(A...) const; };

        template<auto Fn, typename Cookie>
        struct Thunk : ThunkImpl<Fn, Cookie, typename StripNoexcept<decltype(Fn)>::Type> {};

        // free functions.
        template<auto Fn, typename Cookie, typename R, typename... A>
        struct ThunkImpl<Fn, Cookie, R (*)(A...)> {
            using Script = typename ScriptParams<Cookie, A...>::Type;
            template<typename... S>
            static void CallScript(TypeList<S...>, Slot* args, Slot* ret, Arena* arena, void* user)
            {
                Invoke<R, S...>([user](S... s) -> R {
                                    if constexpr (std::is_same_v<Cookie, NoCookie>)
                                        return Fn(static_cast<S>(s)...);
                                    else
                                        return Fn(static_cast<S>(s)..., static_cast<Cookie>(user));
                                },
                                args, ret, arena, std::index_sequence_for<S...>{});
            }
            static void Call(Slot* args, Slot* ret, Arena* arena, void* user)
            {
                CheckCookie<Cookie, A...>();
                CallScript(Script{}, args, ret, arena, user);
            }
            static const void* Class() { return nullptr; }
            static Type Return() { return ReturnTypeOf<R>(); }
            static std::vector<Type> Results() { return ResultTypes<R>(); }
            static std::vector<const void*> ResultClasses() { return detail::ResultClasses<R>(); }
            static bool ReturnsObjectByValue() { return IsObjectByValue<R>; }
            static bool ReturnsBorrowed() { return IsBorrowedPointer<Plain<R>>::value; }
            static bool ReturnsScoped() { return IsScopedPointer<Plain<R>>::value; }
            static bool ReturnsKeptPointer() { return IsPermaPointer<Plain<R>>::value || IsBorrowedPointer<Plain<R>>::value || IsSharedPointer<Plain<R>>::value || IsUniquePointer<Plain<R>>::value; }
            static const void* ReturnClass() { return ReturnClassOf<R>(); }
            static std::vector<Type> Params() { return TypesOf(Script{}); }
            static std::vector<bool> ParamMutable() { return MutablesOf(Script{}); }
            static bool ReturnConst() { return ReturnsConstObject<R>(); }
            static std::vector<const void*> ParamClasses() { return ClassesOf(Script{}); }
        };

        // member functions. The object is the first argument.
        template<auto Fn, typename Cookie, typename C, typename R, typename... A>
        struct ThunkImpl<Fn, Cookie, R (C::*)(A...)> {
            using Script = typename ScriptParams<Cookie, A...>::Type;
            template<typename... S>
            static void CallScript(TypeList<S...>, Slot* args, Slot* ret, Arena* arena, void* user)
            {
                C* self = FromSlot<C>(args[0].p);
                Invoke<R, S...>([self, user](S... s) -> R {
                                    if constexpr (std::is_same_v<Cookie, NoCookie>)
                                        return (self->*Fn)(static_cast<S>(s)...);
                                    else
                                        return (self->*Fn)(static_cast<S>(s)..., static_cast<Cookie>(user));
                                },
                                args + 1, ret, arena, std::index_sequence_for<S...>{});
            }
            static void Call(Slot* args, Slot* ret, Arena* arena, void* user)
            {
                CheckCookie<Cookie, A...>();
                CallScript(Script{}, args, ret, arena, user);
            }
            static const void* Class() { return ClassTag<C>(); }
            static Type Return() { return ReturnTypeOf<R>(); }
            static std::vector<Type> Results() { return ResultTypes<R>(); }
            static std::vector<const void*> ResultClasses() { return detail::ResultClasses<R>(); }
            static bool ReturnsObjectByValue() { return IsObjectByValue<R>; }
            static bool ReturnsBorrowed() { return IsBorrowedPointer<Plain<R>>::value; }
            static bool ReturnsScoped() { return IsScopedPointer<Plain<R>>::value; }
            static bool ReturnsKeptPointer() { return IsPermaPointer<Plain<R>>::value || IsBorrowedPointer<Plain<R>>::value || IsSharedPointer<Plain<R>>::value || IsUniquePointer<Plain<R>>::value; }
            static const void* ReturnClass() { return ReturnClassOf<R>(); }
            static std::vector<Type> Params()
            {
                auto params = TypesOf(Script{});
                params.insert(params.begin(), Type::Object);
                return params;
            }
            static std::vector<bool> ParamMutable()
            {
                auto mutables = MutablesOf(Script{});
                mutables.insert(mutables.begin(), true);
                return mutables;
            }
            static bool ReturnConst() { return ReturnsConstObject<R>(); }
            static std::vector<const void*> ParamClasses()
            {
                auto classes = ClassesOf(Script{});
                classes.insert(classes.begin(), ClassTag<C>());
                return classes;
            }
        };

        template<auto Fn, typename Cookie, typename C, typename R, typename... A>
        struct ThunkImpl<Fn, Cookie, R (C::*)(A...) const> {
            using Script = typename ScriptParams<Cookie, A...>::Type;
            template<typename... S>
            static void CallScript(TypeList<S...>, Slot* args, Slot* ret, Arena* arena, void* user)
            {
                const C* self = FromSlot<const C>(args[0].p);
                Invoke<R, S...>([self, user](S... s) -> R {
                                    if constexpr (std::is_same_v<Cookie, NoCookie>)
                                        return (self->*Fn)(static_cast<S>(s)...);
                                    else
                                        return (self->*Fn)(static_cast<S>(s)..., static_cast<Cookie>(user));
                                },
                                args + 1, ret, arena, std::index_sequence_for<S...>{});
            }
            static void Call(Slot* args, Slot* ret, Arena* arena, void* user)
            {
                CheckCookie<Cookie, A...>();
                CallScript(Script{}, args, ret, arena, user);
            }
            static const void* Class() { return ClassTag<C>(); }
            static Type Return() { return ReturnTypeOf<R>(); }
            static std::vector<Type> Results() { return ResultTypes<R>(); }
            static std::vector<const void*> ResultClasses() { return detail::ResultClasses<R>(); }
            static bool ReturnsObjectByValue() { return IsObjectByValue<R>; }
            static bool ReturnsBorrowed() { return IsBorrowedPointer<Plain<R>>::value; }
            static bool ReturnsScoped() { return IsScopedPointer<Plain<R>>::value; }
            static bool ReturnsKeptPointer() { return IsPermaPointer<Plain<R>>::value || IsBorrowedPointer<Plain<R>>::value || IsSharedPointer<Plain<R>>::value || IsUniquePointer<Plain<R>>::value; }
            static const void* ReturnClass() { return ReturnClassOf<R>(); }
            static std::vector<Type> Params()
            {
                auto params = TypesOf(Script{});
                params.insert(params.begin(), Type::Object);
                return params;
            }
            static std::vector<bool> ParamMutable()
            {
                auto mutables = MutablesOf(Script{});
                mutables.insert(mutables.begin(), false);
                return mutables;
            }
            static bool ReturnConst() { return ReturnsConstObject<R>(); }
            static std::vector<const void*> ParamClasses()
            {
                auto classes = ClassesOf(Script{});
                classes.insert(classes.begin(), ClassTag<C>());
                return classes;
            }
        };

        // Make a value of a class with the class's allocation strategy.
        // The memory is released by the strategy, the script never frees an object.
        template<typename T, typename... P>
        T* MakeOwned(Allocation allocation, Arena* arena, P&&... params)
        {
            switch (allocation)
            {
                case Allocation::Arena: {
                    T* object = arena->Create<T>(std::forward<P>(params)...);
                    // A script that makes too many objects is an error of the script.
                    if (!object)
                        RaiseError("the script made too many objects or used too much memory");
                    return object;
                }
            }
            BUG("Unknown allocation strategy.");
            return nullptr;
        }

        // The native that makes the values of a class: the constructor
        // of T that takes the arguments A... (value types only). The strategy
        // is a template parameter so that the thunk needs no state.
        template<typename T, Allocation Strategy, typename... A>
        struct Constructor {
            static void Call(Slot* args, Slot* ret, Arena* arena, void*)
            {
                Invoke<ArenaObject<T>, A...>([arena](A... a) -> ArenaObject<T> { return ArenaObject<T> {MakeOwned<T>(Strategy, arena, static_cast<A>(a)...)}; },
                                 args, ret, arena, std::index_sequence_for<A...>{});
            }
            static std::vector<Type> Params() { return {TypeOf<A>()...}; }
            static std::vector<const void*> ParamClasses() { return {ParamClassOf<A>()...}; }
        };

        // The native that copies an object of a value class (the C++ copy constructor) into the memory of the call. The
        // scripts assign and pass the objects of a value class by value: the compiler copies the object when a
        // variable of the script is the source, see Registry::FindCopy.
        template<typename T>
        struct CopyObject {
            static void Call(Slot* args, Slot* ret, Arena* arena, void*)
            {
                const T* source = static_cast<const T*>(args[0].p);
                *ret = MakeSlot(static_cast<void*>(MakeOwned<T>(Allocation::Arena, arena, *source)));
            }
        };

        // The native that makes a copy of an object of a value class that a script variable keeps: the copy is on the heap and
        // the VM owns it, like the objects that the natives give as std::unique_ptr (the result is a reference that holds
        // the object). The memory of a call is released when the next one begins, a variable has to live longer.
        template<typename T>
        struct HoldObject {
            static void Call(Slot* args, Slot* ret, Arena* arena, void*)
            {
                const T* source = static_cast<const T*>(args[0].p);
                T* object = new T(*source);
                *ret = MakeHeldRef(object, new UniqueHolder(object, [](void* o) { delete static_cast<T*>(o); }), arena);
            }
        };

        // The cast of a reference to a class that derives from the class of the reference (widget as PushButton): the
        // result is the same reference when the object is of the class, and nil when it is not or when it was nil.
        // The pointers in the registers are the same for all the classes of the hierarchy, nothing is converted.
        template<typename Base, auto Test>
        struct DerivedCast {
            static void Call(Slot* args, Slot* ret, Arena*, void*)
            {
                const Slot self = args[0];
                *ret = (self.p && Test(FromSlot<const Base>(self.p))) ? self : MakeSlot(0);
            }
        };
    } // detail

    // Describes a native function that scripts can call.
    // The operators that the host can bind for its value classes (Registry::BindOperator). A script then
    // writes a + b, a & b or -a with the objects. The comparisons are not here on purpose: the objects have no ==.
    enum class Operator {
        None,
        Add, Sub, Mul, Div, Mod,
        // the bitwise operators a & b and a | b of the classes (the sets of flags and keys). The ints have their own.
        BitAnd, BitOr,
        // the unary minus: -a
        Negate,
        // The text of an object, for tostring(a) (one parameter, the result is a string). Unlike the others this one
        // is also for the classes that have only Usage::Ref, and the operand can be a reference of the class or of
        // a class that derives from it.
        ToString
    };
    const char* OperatorName(Operator op);

    struct NativeDesc {
        // The name used in scripts, for example "Entity.GetName".
        std::string name;
        // The function to call.
        NativeFn fn = nullptr;
        // The pointer that the host gave when the native was bound. The function is
        // called with it.
        void* user = nullptr;
        Type ret = Type::Void;
        // The parameter types. For member functions the first parameter
        // is the object.
        std::vector<Type> params;
        // The class tag of the object for member functions, or nullptr.
        const void* self_class = nullptr;
        // The class of the object that is returned if ret is Object.
        const void* ret_class = nullptr;
        // The class of the parameters that are objects, or nullptr for the
        // others. This has an entry for every parameter.
        std::vector<const void*> param_classes;
        // The functions of a library (see Registry::BindFunction) have the name
        // of the library and the name of the function. The name above is both:
        // "math.sin".
        std::string library;
        std::string function;
        // An instruction of the VM that does the same as the function. The compiler
        // uses it instead of calling the native, it is much faster. It takes at most
        // two arguments that are in registers and it has the result in a register:
        // Emit(op, result, first argument, second argument).
        Op intrinsic = Op::NOP;
        // The operator that the function implements, or None. The overloads of an operator have
        // different parameter types, and the parameters don't have to start with the same class.
        Operator op = Operator::None;
        // A constructor of a value class (Registry::BindConstructor, the name is "Class.new"). A class can have
        // several, they differ in the types of the parameters.
        bool constructor = false;
        // A native that gives several values (it returns a std::tuple) has their types here and its result
        // type is void. The values are in the registers from the result register on, one after another. The
        // script takes them apart with a declaration: bool ok, float mass = f()
        std::vector<Type> results;
        std::vector<const void*> result_classes;
    };

    // A number of a library, for example math.pi.
    struct ConstantDesc {
        std::string library;
        std::string name;
        double value = 0.0;
    };

    // What the registry knows about a class that is a type in the scripts. A class that has been bound
    // with Usage::Ref has two of these: the class and its reference type.
    struct ClassDesc {
        const void* tag = nullptr;
        std::string name;
        Kind kind = Kind::Class;
        // Class: how the scripts use it
        Usage usage = Usage::Value;
        // Class with Usage::Value: how the values are allocated
        Allocation allocation = Allocation::Arena;
        // Class with Usage::Ref: the class was bound as BindClass<const T>. The scripts only get references to
        // objects that are const, so nothing that can change the object can be bound to it.
        bool immutable = false;
        // Class with Usage::Ref: tells if the object that a borrowed reference points to is gone and the
        // reference must be cleared. Null when the class has no such objects.
        bool (*dead)(const void* object) = nullptr;
        // Ref: the class that the reference is a reference to
        const void* target = nullptr;
        // Class with Usage::Ref bound with Registry::BindDerived: the class that it derives from. A reference to the class
        // can be used where a reference to the parent is wanted, the methods and the fields of the parent work with it,
        // and a reference to the parent can be cast to it (widget as PushButton).
        const void* parent = nullptr;
    };

    // An enum of C++ that the host bound with Registry::BindEnum. The script uses it by the name
    // and its values by the names of the values: Fruits.Banana. A value is a number, the one that the C++ value has.
    struct EnumValueDesc {
        std::string name;
        int64_t value = 0;
    };
    struct EnumDesc {
        const void* tag = nullptr;
        // The name in the scripts. It has a dot when the enum is in a class: "Entity.Flags".
        std::string name;
        std::vector<EnumValueDesc> values;
        // the number of the enum in the registry, the instructions that need an enum use it
        uint32_t index = 0;
    };

    // An object that the host provides to every script under a name, for
    // example Scene. It is a reference to the object (SceneRef) that is nil when the host hasn't set it. The
    // host's object lives for as long as the scripts can run (perma).
    struct HostGlobalDesc {
        std::string name;
        const void* cls = nullptr;
    };

    // A field of an object, for example args.position. Reading and writing it
    // are natives.
    struct FieldDesc {
        const void* cls = nullptr;
        std::string name;
        Type type = Type::Void;
        const void* type_class = nullptr;
        uint32_t getter = 0;
        bool has_setter = false;
        uint32_t setter = 0;
    };

    // A way to read or write the properties of an object by their name, for the objects that
    // have properties that are not known when the script is compiled (for example the script
    // variables of another entity). The property is a native: (object, name, index[, value]).
    struct PropertyAccessDesc {
        const void* cls = nullptr;
        Type type = Type::Void;
        const void* type_class = nullptr;
        uint32_t native = 0;
    };

    // Select one overload of a member function to bind. The signature is the
    // function's type (with the const and the noexcept that it has).
    //
    // registry.BindMethod<Overload<void(const glm::vec2&) noexcept>(&Node::SetTranslation)>("Node.SetTranslation");
    template<typename Signature, typename C>
    constexpr Signature C::* Overload(Signature C::* function) noexcept
    { return function; }

    // The registry of native functions that are available to scripts. A native
    // function is called by its index so that no lookup is needed at run time.
    // The compiler resolves the names to indices when the script is compiled.
    class Registry
    {
    public:
        // Bind a C++ member function (a method of a class) or a function to the given name. The
        // wrapper that unpacks the arguments from the registers is generated
        // at compile time from the C++ signature.
        //
        // Registry registry;
        // registry.BindMethod<&Entity::GetName>("Entity.GetName");
        template<auto Fn>
        uint32_t BindMethod(std::string name)
        {
            return BindNative<Fn, detail::NoCookie>(std::move(name), nullptr);
        }

        // Bind a method that is given a pointer of the host (the cookie) when it is called. The
        // pointer is the last parameter of the C++ function. It is not a parameter in the script: it
        // is the same pointer in every call. The type of the pointer must be what the function takes.
        // The host must keep the object alive for as long as the registry is used.
        //
        // Entity* SpawnEntity(Scene* scene, const EntityArgs& args, const std::string& klass, const ClassLibrary* lib);
        // registry.BindMethod<&SpawnEntity>("Scene.SpawnEntity", classlib);
        template<auto Fn, typename U>
        uint32_t BindMethod(std::string name, U* user)
        {
            return BindNative<Fn, U*>(std::move(name), const_cast<void*>(static_cast<const void*>(user)));
        }

        // Bind a function as an operator of the value classes: a + b, a - b, a * b, a / b, a % b (two parameters)
        // and -a (one). The function is a free function or a member function, the types are the C++ types like
        // in BindMethod. At least one parameter must be a class that has Usage::Value, the result can not be void.
        // An operator can have many overloads: the types of the operands select the one, like the overloads of a
        // method (a number that has no type yet takes the type that the overload wants).
        //
        // Operator::ToString makes the text that tostring(object) gives for the objects of a class of the host, instead
        // of the default 'Class 0xADDRESS'. The function takes the object (a class with Usage::Value or Usage::Ref) and
        // returns a string. A nil reference never gets to the function, the text of it is 'nil'.
        //
        // std::string FormatPoint(const FPoint& p);
        // registry.BindOperator<&FormatPoint>(Operator::ToString);
        //
        // FSize operator*(const FSize& size, float scale);
        // registry.BindOperator<static_cast<FSize(*)(const FSize&, float)>(&operator*)>(Operator::Mul);
        template<auto Fn>
        uint32_t BindOperator(Operator op)
        {
            return BindOperatorNative<Fn>(op);
        }

        // The overloads of an operator: the indices of the natives.
        std::vector<uint32_t> FindOperators(Operator op) const;

        // Bind a function to a library: a group of functions that scripts call with the name
        // of the library, math.max(a, b). The host can have any number of libraries and
        // the libraries don't have to be bound at all (a script cannot use a library that the
        // host hasn't bound). The function is a function of C++ (not a member function)
        // and the types of the parameters and of the result are the C++ types, like in
        // BindMethod. A function can have many overloads, the same name with
        // different parameter types: the one that the types of the arguments of the call
        // select is called. A number in the program that has no type yet takes the type
        // that the overload wants.
        //
        // The optional intrinsic is an instruction of the VM that does what the function does.
        // The compiler then emits the instruction and doesn't call the function, which is
        // much faster. The function is still needed (it gives the types, and it is the
        // definition of what the instruction does).
        //
        // registry.BindFunction<&Raycast>("physics", "Raycast");
        // registry.BindFunction<&MaxFloat>("math", "max", Op::MAX_F);
        template<auto Fn>
        uint32_t BindFunction(std::string library, std::string name, Op intrinsic = Op::NOP)
        {
            return BindLibraryNative<Fn, detail::NoCookie>(std::move(library), std::move(name), intrinsic, nullptr);
        }
        // The function is given a pointer of the host as its last parameter, see BindMethod.
        template<auto Fn, typename U>
        uint32_t BindFunction(std::string library, std::string name, U* user)
        {
            return BindLibraryNative<Fn, U*>(std::move(library), std::move(name), Op::NOP,
                                             const_cast<void*>(static_cast<const void*>(user)));
        }

        // A number of a library, for example math.pi. In the script it is a number that has
        // no type yet: it becomes a float or a double where it is used.
        void BindConstant(std::string library, std::string name, double value);

        // Is the name the name of a library that has something bound?
        bool IsLibrary(const std::string& name) const;
        // The overloads of a function of a library: the indices of the natives.
        std::vector<uint32_t> FindFunctions(const std::string& library, const std::string& name) const;
        // The constant of a library or nullptr.
        const ConstantDesc* FindConstant(const std::string& library, const std::string& name) const;

        // Give a C++ class the name that scripts use for it, for example as the type of a
        // parameter. The usage says what the scripts can do with it, see Usage: the scripts have a value type
        // (the name) and/or a reference type (the name and "Ref"). The methods and the fields are bound with the
        // name of the class and are available to both. The class must be bound before the natives that use it.
        //
        // registry.BindClass<Entity>("Entity", Usage::Ref);         // EntityRef
        // registry.BindClass<EntityArgs>("EntityArgs", Usage::Value);  // EntityArgs
        //
        // A class that is bound as const (BindClass<const EntityClass>) is immutable in the scripts: the references
        // that natives return for it must be to const objects (std::shared_ptr<const T>, const T&, ...) and nothing
        // that can change the object can be bound for it (a member function that is not const, a parameter that is
        // T*, T& or std::shared_ptr<T>). The scripts have no other way to change it, the binding is the constness. A
        // class that is not bound as const can't be given as a reference to a const object.
        template<typename T>
        void BindClass(std::string name, Usage usage, Allocation allocation = Allocation::Arena)
        {
            AddClassWithUsage<T>(std::move(name), usage, allocation, nullptr);
        }

        // Bind a class that has objects that the engine owns and that can go away (the entities that are killed).
        // The natives return the references to them with borrowed_ptr<T>. The predicate tells if the object is gone.
        // The VM clears the script variables that hold a reference to such an object when the host asks
        // for it (VM::ClearDeadReferences), the references are nil from then on. An object that is dead but has not
        // been cleared is a valid object: the host must not delete it before it has asked.
        //
        // registry.BindClass<Entity, &EntityHasBeenKilled>("Entity", Usage::Ref);
        template<typename T, bool (*Dead)(const T*)>
        void BindClass(std::string name, Usage usage, Allocation allocation = Allocation::Arena)
        {
            AddClassWithUsage<T>(std::move(name), usage, allocation,
                                 [](const void* object) { return Dead(static_cast<const T*>(object)); });
        }

        // A class that derives from another class that has been bound with Usage::Ref (the base). The scripts get
        //   * the methods and the fields of the base on the reference to the class,
        //   * the reference to the class where the reference to the base is wanted,
        //   * the cast of the reference to the base: PushButtonRef button = widget as PushButton. It is nil when
        //     the object is not a PushButton, so the test says if the object is. It tells that for the
        //     object of the base class, and no other class: the cast works from every class that is above this one.
        // The class is used like the base (the usage, the constness and the check for a dead borrowed object are the same)
        // and the pointers that the references have are the pointers to the root of the hierarchy, so the host says
        // what it is with a specialization of ClassRoot. The ownership of the references stays what it was: the cast
        // keeps the control of the reference, so a reference that the VM owns (std::unique_ptr) is still owned by the VM.
        //
        // template<> struct script::ClassRoot<uik::PushButton> { using Type = uik::Widget; };
        // registry.BindClass<uik::Widget, &WidgetIsGone>("Widget", Usage::Ref);
        // registry.BindDerived<uik::PushButton, uik::Widget, &IsPushButton>("PushButton");
        template<typename Derived, typename Base, auto Test>
        void BindDerived(std::string name)
        {
            using D = std::remove_cv_t<Derived>;
            using B = std::remove_cv_t<Base>;
            static_assert(std::is_base_of_v<B, D> && !std::is_same_v<B, D>, "the class must derive from the base class");
            static_assert(std::is_const_v<Derived> == std::is_const_v<Base>, "the class is const when the base class is, and only then");
            static_assert(!std::is_same_v<typename ClassRoot<D>::Type, D> &&
                          std::is_same_v<typename ClassRoot<D>::Type, typename ClassRoot<B>::Type>,
                          "specialize script::ClassRoot for the class: the root is the one that the base class has");
            const auto* base = GetClass(ClassTag<B>());
            if (!base || base->kind != Kind::Class || !Has(base->usage, Usage::Ref) || Has(base->usage, Usage::Value))
                BUG("the base class of a derived class must have been bound with Usage::Ref (and not Usage::Value)");
            const auto usage      = base->usage;
            const auto allocation = base->allocation;
            const auto dead       = base->dead;
            AddClassWithUsage<Derived>(name, usage, allocation, dead);
            SetParent(ClassTag<D>(), ClassTag<B>());

            // the cast to the class
            NativeDesc cast;
            cast.name          = "as " + name;
            cast.fn            = &detail::DerivedCast<B, Test>::Call;
            cast.ret           = Type::Object;
            cast.params        = {Type::Object};
            cast.ret_class     = RefClassTag<D>();
            cast.param_classes = {RefClassTag<B>()};
            Add(std::move(cast));
        }

        // The copy of a class that has Usage::Value (the C++ copy constructor). The objects of such a class are values:
        // a script that assigns one to a variable or passes it to a function of the script gets a copy, so changing one
        // does not change the other. BindConstructor binds the copy of a class that can be copied. This is for a class that
        // the scripts don't make but get from the natives (a list of entities). A class that is not copyable can't be
        // assigned or passed, the compiler says so. Binding it twice is fine.
        template<typename T>
        void BindCopy()
        {
            using C = std::remove_cv_t<T>;
            static_assert(std::is_copy_constructible_v<C>, "the class cannot be copied");
            const auto* cls = GetClass(ClassTag<C>());
            ASSERT(cls && Has(cls->usage, Usage::Value));
            uint32_t existing = 0;
            if (FindCopy(ClassTag<C>(), &existing))
                return;
            NativeDesc copy;
            copy.name          = "copy " + cls->name;
            copy.fn            = &detail::CopyObject<C>::Call;
            copy.ret           = Type::Object;
            copy.params        = {Type::Object};
            copy.ret_class     = ClassTag<C>();
            copy.param_classes = {ClassTag<C>()};
            Add(std::move(copy));

            // the objects that the script variables keep
            NativeDesc hold;
            hold.name          = "hold " + cls->name;
            hold.fn            = &detail::HoldObject<C>::Call;
            hold.ret           = Type::Object;
            hold.params        = {Type::Object};
            hold.ret_class     = ClassTag<C>();
            hold.param_classes = {ClassTag<C>()};
            Add(std::move(hold));
        }

        // The constructor of a class that has Usage::Value: scripts make the value by calling
        // the name of the class, for example EntityArgs(). The argument types are
        // the C++ types of the arguments that the constructor takes (value types
        // only).
        template<typename T, typename... A>
        uint32_t BindConstructor()
        {
            const auto* cls = GetClass(ClassTag<std::remove_cv_t<T>>());
            // the class must have been bound with Usage::Value before it gets a constructor.
            ASSERT(cls && Has(cls->usage, Usage::Value));
            // (the objects of the class are copied when the scripts assign them, a class that can be copied has that)
            if constexpr (std::is_copy_constructible_v<std::remove_cv_t<T>>)
                BindCopy<T>();
            NativeDesc desc;
            desc.name       = cls->name + ".new";
            switch (cls->allocation)
            {
                case Allocation::Arena:
                    desc.fn = &detail::Constructor<T, Allocation::Arena, A...>::Call;
                    break;
            }
            ASSERT(desc.fn);
            desc.constructor = true;
            desc.ret        = Type::Object;
            desc.ret_class  = ClassTag<std::remove_cv_t<T>>();
            desc.params     = detail::Constructor<T, Allocation::Arena, A...>::Params();
            desc.param_classes = detail::Constructor<T, Allocation::Arena, A...>::ParamClasses();
            return Add(std::move(desc));
        }

        // A field of the objects of a class, for example args.position. The
        // name is "Class.field". The getter is a member function (const) or
        // a function that takes the object, the optional setter is a member
        // function or a function that takes the object and the value. Without
        // a setter the field is read only. The types are the C++ types of the
        // field.
        //
        // registry.BindField<&EntityArgs::GetName, &EntityArgs::SetName>("EntityArgs.name");
        template<auto Getter, auto Setter = nullptr>
        void BindField(const std::string& name)
        {
            const auto dot = name.find('.');
            ASSERT(dot != std::string::npos);
            const auto* cls = FindClass(name.substr(0, dot));
            ASSERT(cls);
            FieldDesc field;
            field.cls  = cls;
            field.name = name.substr(dot + 1);
            ASSERT(!FindField(cls, field.name));
            // The names of the accessors cannot be written in a script
            field.getter = BindMethod<Getter>(name.substr(0, dot) + ".@get:" + field.name);
            const auto& get = Get(field.getter);
            // a getter is a function of the object and returns the value
            ASSERT(get.params.size() == 1 && get.params[0] == Type::Object && BaseClass(get.param_classes[0]) == cls);
            ASSERT(get.ret != Type::Void);
            field.type       = get.ret;
            field.type_class = get.ret_class;
            if constexpr (!std::is_null_pointer_v<decltype(Setter)>)
            {
                field.has_setter = true;
                field.setter = BindMethod<Setter>(name.substr(0, dot) + ".@set:" + field.name);
                const auto& set = Get(field.setter);
                ASSERT(set.params.size() == 2 && set.params[0] == Type::Object && BaseClass(set.param_classes[0]) == cls);
                ASSERT(set.ret == Type::Void && set.params[1] == field.type && set.param_classes[1] == field.type_class);
            }
            mFields.push_back(std::move(field));
        }

        // Read the properties of the objects of a class by their name: `other.health`. The type of the property
        // is the return type of the function, a class can have a reader for every type that its properties can have.
        // The type is a primitive or a class that the host has bound (a reference type or a value type, the
        // function returns borrowed_ptr<T> for a reference type). The properties are not known to the
        // compiler, the name is checked by the function. The index is 0 for a property that is not an array. The function
        // raises a script error (RaiseError) when the property does not exist or has another type.
        //
        // Value Read(const Entity* entity, std::string_view name, uint32_t index);
        // registry.BindPropertyRead<&Read>();
        template<auto Fn>
        void BindPropertyRead()
        {
            using Fun = detail::Thunk<Fn, detail::NoCookie>;
            const auto params  = Fun::Params();
            const auto classes = Fun::ParamClasses();
            ASSERT(params.size() == 3 && params[0] == Type::Object && params[1] == Type::String && params[2] == Type::Unsigned);
            ASSERT(Fun::Return() != Type::Void);
            const auto* cls = BaseClass(classes[0]);
            ASSERT(GetClass(cls));
            // (a reference type must be bound as one, the host decides which type it gives)
            if (Fun::Return() == Type::Object)
                ASSERT(GetClass(BaseClass(Fun::ReturnClass())));
            PropertyAccessDesc desc;
            desc.cls        = cls;
            desc.type       = Fun::Return();
            desc.type_class = Fun::ReturnClass();
            ASSERT(!FindPropertyRead(cls, desc.type, desc.type_class));
            desc.native = BindNative<Fn, detail::NoCookie>(GetClass(cls)->name + ".@read:" + std::to_string(mPropertyReads.size()), nullptr);
            mPropertyReads.push_back(desc);
        }

        // Write the properties of the objects by their name: `other.health = 1.0`. The value is the last parameter of
        // the function. The function is for a type like BindPropertyRead, a reference type is given
        // as nullable_ptr<T>.
        //
        // void Write(Entity* entity, std::string_view name, uint32_t index, const Value& value);
        // registry.BindPropertyWrite<&Write>();
        template<auto Fn>
        void BindPropertyWrite()
        {
            using Fun = detail::Thunk<Fn, detail::NoCookie>;
            const auto params  = Fun::Params();
            const auto classes = Fun::ParamClasses();
            ASSERT(params.size() == 4 && params[0] == Type::Object && params[1] == Type::String && params[2] == Type::Unsigned);
            ASSERT(Fun::Return() == Type::Void);
            const auto* cls = BaseClass(classes[0]);
            ASSERT(GetClass(cls));
            if (params[3] == Type::Object)
                ASSERT(GetClass(BaseClass(classes[3])));
            PropertyAccessDesc desc;
            desc.cls        = cls;
            desc.type       = params[3];
            desc.type_class = classes[3];
            ASSERT(!FindPropertyWrite(cls, desc.type, desc.type_class));
            desc.native = BindNative<Fn, detail::NoCookie>(GetClass(cls)->name + ".@write:" + std::to_string(mPropertyWrites.size()), nullptr);
            mPropertyWrites.push_back(desc);
        }

        // The reader or the writer of the class (or of the class above) for the type or nullptr.
        const PropertyAccessDesc* FindPropertyRead(const void* cls, Type type, const void* type_class) const;
        const PropertyAccessDesc* FindPropertyWrite(const void* cls, Type type, const void* type_class) const;
        // All the readers (or the writers) of the class and the class above.
        std::vector<const PropertyAccessDesc*> PropertyList(const void* cls, bool write) const;

        // An object that every script can use by the name, for example Scene or
        // Game: `Scene:SpawnEntity(args)`. Its type in the scripts is the reference type, SceneRef. The class T must be
        // bound with BindClass and Usage::Ref. The host gives the VMs the objects with VM::SetHostGlobals,
        // the table is indexed by the number that this returns. A global that
        // the host hasn't set is nil.
        template<typename T>
        uint32_t BindGlobal(std::string name)
        {
            const auto* cls = GetClass(ClassTag<std::remove_cv_t<T>>());
            ASSERT(cls && Has(cls->usage, Usage::Ref));
            HostGlobalDesc desc;
            desc.name = std::move(name);
            desc.cls  = RefClassTag<T>();
            return AddGlobal(std::move(desc));
        }
        bool FindGlobal(const std::string& name, uint32_t* index) const;
        const HostGlobalDesc& GetGlobal(uint32_t index) const
        {
            ASSERT(index < mGlobals.size());
            return mGlobals[index];
        }
        size_t GlobalCount() const
        { return mGlobals.size(); }

        // Make a C++ enum (enum class or enum) a type of the scripts. The names and the values of the C++ values
        // are found with magic_enum, so only the name is given:
        //
        //   registry.BindEnum<Fruits>("Fruits");                  // in the scripts: Fruits f = Fruits.Banana
        //   registry.BindEnum<Entity::Flags>("Entity.Flags");     // an enum of a class, the class is bound too
        //
        // The name can have a dot, it is the whole name in the scripts: there are no packages, the namespace of the C++
        // enum is not part of it. magic_enum finds the values from MAGIC_ENUM_RANGE_MIN to MAGIC_ENUM_RANGE_MAX (-128 ... 128
        // unless the project defines the macros), an enum that has others needs magic_enum::customize::enum_range<E> (see
        // magic_enum.hpp). The underlying type must be an integer and the values must fit in 32 bits.
        template<typename E>
        void BindEnum(std::string name)
        {
            static_assert(std::is_enum_v<E>, "BindEnum is for enums");
            static_assert(detail::IsIntegerType<std::underlying_type_t<E>>, "the type of the enum is not an integer");
            EnumDesc desc;
            desc.tag  = ClassTag<E>();
            desc.name = std::move(name);
            ASSERT(!desc.name.empty());
            for (const auto& [value, text] : magic_enum::enum_entries<E>())
            {
                const auto number = static_cast<int64_t>(static_cast<std::underlying_type_t<E>>(value));
                ASSERT(number >= std::numeric_limits<int32_t>::min() && number <= std::numeric_limits<uint32_t>::max());
                desc.values.push_back(EnumValueDesc {std::string(text), number});
            }
            // (a flags enum or an enum with values out of the range of magic_enum has no names)
            ASSERT(!desc.values.empty());
            AddEnum(std::move(desc));
        }
        // The enum with the name, or nullptr.
        const EnumDesc* FindEnum(const std::string& name) const;
        // The enum with the tag (the class of a parameter or a result), or nullptr.
        const EnumDesc* GetEnum(const void* tag) const;
        const EnumDesc* EnumAt(uint32_t index) const;
        // The value of the enum that has the name, or nullptr.
        static const EnumValueDesc* FindEnumValue(const EnumDesc& desc, const std::string& name);

        // Find the tag of the class with the given name, or nullptr.
        const void* FindClass(const std::string& name) const;
        // The name of the class or nullptr when the class isn't known.
        const std::string* ClassName(const void* tag) const;
        // The description of the class or nullptr when the class isn't known.
        const ClassDesc* GetClass(const void* tag) const;
        // The reference type of the class (EntityRef for Entity), or nullptr when the class has none.
        const ClassDesc* FindRefClass(const void* target) const;
        // The class that the tag is about: the class itself, or the class that the reference type refers to.
        // Null when the class isn't known.
        const void* BaseClass(const void* tag) const;
        // The class that the class derives from (BindDerived), or nullptr. The tag is of the class or its reference type.
        const void* ParentClass(const void* tag) const;
        // Is the class the ancestor or the same class? The tags are of the classes or the reference types.
        bool IsA(const void* tag, const void* ancestor) const;
        // The natives that have the name of a method of the class or of the closest class above it that has such a method.
        std::vector<uint32_t> FindMethods(const void* cls, const std::string& name) const;
        // The native that copies an object of the value class. False when the class has no copy constructor, the scripts
        // cannot assign its objects then.
        bool FindCopy(const void* cls, uint32_t* index) const;
        // The native that makes the object that a script variable keeps (the VM owns it). The same classes have it.
        bool FindHold(const void* cls, uint32_t* index) const;
        // The native that casts a reference to the class (the class has been bound with BindDerived).
        bool FindCast(const void* cls, uint32_t* index) const;
        // The field of the class or nullptr.
        const FieldDesc* FindField(const void* cls, const std::string& name) const;
        // The names of the fields of the class, in the order that they were bound.
        std::vector<std::string> FieldNames(const void* cls) const;

        // Find a native by name. Returns false if no such native.
        bool Find(const std::string& name, uint32_t* index) const;
        // All the natives that have the name: the overloads of a method.
        std::vector<uint32_t> FindAll(const std::string& name) const;

        const NativeDesc& Get(uint32_t index) const
        {
            ASSERT(index < mNatives.size());
            return mNatives[index];
        }
        size_t Count() const
        { return mNatives.size(); }

        // The functions by index for the VM. Valid until the next BindMethod.
        const NativeFn* GetTable() const
        { return mTable.data(); }
        // The pointers that the host gave to the natives, by index like the functions.
        void* const* GetUserTable() const
        { return mUserTable.data(); }
    private:
        template<auto Fn>
        uint32_t BindOperatorNative(Operator op)
        {
            using Fun = detail::Thunk<Fn, detail::NoCookie>;
            NativeDesc desc;
            desc.name       = std::string("operator ") + OperatorName(op);
            desc.fn         = &Fun::Call;
            desc.ret        = Fun::Return();
            desc.params     = Fun::Params();
            desc.ret_class  = Fun::ReturnClass();
            desc.param_classes = Fun::ParamClasses();
            desc.op         = op;
            CheckReturn<Fun>(desc);
            CheckConstness<Fun>(desc);
            return Add(std::move(desc));
        }

        template<auto Fn, typename Cookie>
        uint32_t BindNative(std::string name, void* user)
        {
            using Fun = detail::Thunk<Fn, Cookie>;
            NativeDesc desc;
            desc.name       = std::move(name);
            desc.fn         = &Fun::Call;
            desc.user       = user;
            desc.ret        = Fun::Return();
            desc.params     = Fun::Params();
            desc.self_class = Fun::Class();
            desc.ret_class  = Fun::ReturnClass();
            desc.param_classes = Fun::ParamClasses();
            desc.results    = Fun::Results();
            desc.result_classes = Fun::ResultClasses();
            CheckReturn<Fun>(desc);
            CheckConstness<Fun>(desc);
            return Add(std::move(desc));
        }

        template<auto Fn, typename Cookie>
        uint32_t BindLibraryNative(std::string library, std::string name, Op intrinsic, void* user)
        {
            using Fun = detail::Thunk<Fn, Cookie>;
            NativeDesc desc;
            desc.library    = std::move(library);
            desc.function   = std::move(name);
            desc.name       = desc.library + "." + desc.function;
            desc.fn         = &Fun::Call;
            desc.user       = user;
            desc.ret        = Fun::Return();
            desc.params     = Fun::Params();
            desc.self_class = Fun::Class();
            desc.ret_class  = Fun::ReturnClass();
            desc.param_classes = Fun::ParamClasses();
            desc.results    = Fun::Results();
            desc.result_classes = Fun::ResultClasses();
            desc.intrinsic  = intrinsic;
            CheckReturn<Fun>(desc);
            CheckConstness<Fun>(desc);
            return AddLibraryFunction(std::move(desc));
        }

        // An object that is returned by value is made by the binder in the memory of the call so the class
        // must have been bound for that. A borrowed reference needs the predicate of its class.
        template<typename Fun>
        void CheckReturn(const NativeDesc& desc) const
        {
            if (Fun::ReturnsObjectByValue())
            {
                const auto* cls = GetClass(desc.ret_class);
                ASSERT(cls && cls->kind == Kind::Class && Has(cls->usage, Usage::Value));
            }
            if (Fun::ReturnsBorrowed())
            {
                const auto* cls = GetClass(BaseClass(desc.ret_class));
                ASSERT(cls && Has(cls->usage, Usage::Ref) && cls->dead);
            }
            // The objects of a scoped class are only valid in the function, so they are only given as scoped_ptr, and
            // scoped_ptr is only for such classes: anything else would let the script keep a reference that dangles.
            if (Fun::ReturnsScoped() || Fun::ReturnsKeptPointer())
            {
                const auto* cls = GetClass(BaseClass(desc.ret_class));
                const bool scoped = cls && Has(cls->usage, Usage::Scoped);
                if (scoped != Fun::ReturnsScoped())
                {
                    BUG("the pointer type doesn't match the scope of the class: scoped_ptr is for scoped classes only and they are only returned as scoped_ptr");
                }
            }
        }

        // A class that is immutable is not changed by a native, and the references that a class that is not
        // immutable gets are not to const objects. (Natives are the engine's code: a mistake is a BUG.)
        template<typename Fun>
        void CheckConstness(const NativeDesc& desc) const
        {
            const auto mutables = Fun::ParamMutable();
            ASSERT(mutables.size() == desc.params.size());
            for (size_t i=0; i<mutables.size(); ++i)
            {
                if (desc.params[i] != Type::Object || !mutables[i])
                    continue;
                const auto* cls = GetClass(BaseClass(desc.param_classes[i]));
                if (cls && cls->immutable)
                {
                    BUG("a native changes an immutable class (a parameter is not const), the class is bound as const");
                }
            }
            if (desc.ret == Type::Object && Fun::ReturnConst())
            {
                const auto* cls = GetClass(BaseClass(desc.ret_class));
                if (cls && Has(cls->usage, Usage::Ref) && !cls->immutable)
                {
                    BUG("a const object is returned for a class that is not bound as const, use BindClass<const T>");
                }
            }
        }

        template<typename T>
        void AddClassWithUsage(std::string name, Usage usage, Allocation allocation, bool (*dead)(const void*))
        {
            ASSERT(Has(usage, Usage::Ref) || Has(usage, Usage::Value));
            // a scoped class is a reference type that has no predicate (nothing can be kept, so nothing is cleared)
            ASSERT(!Has(usage, Usage::Scoped) || (Has(usage, Usage::Ref) && !Has(usage, Usage::Value) && !dead));
            ClassDesc desc;
            desc.tag        = ClassTag<std::remove_cv_t<T>>();
            desc.name       = name;
            desc.kind       = Kind::Class;
            desc.usage      = usage;
            desc.allocation = allocation;
            desc.dead       = dead;
            desc.immutable  = std::is_const_v<T>;
            AddClass(std::move(desc));
            if (Has(usage, Usage::Ref))
            {
                ClassDesc ref;
                ref.tag    = RefClassTag<T>();
                ref.name   = name + "Ref";
                ref.kind   = Kind::Ref;
                ref.target = ClassTag<std::remove_cv_t<T>>();
                AddClass(std::move(ref));
            }
        }

        void SetParent(const void* cls, const void* parent);
        uint32_t Add(NativeDesc desc);
        uint32_t AddLibraryFunction(NativeDesc desc);
        void AddClass(ClassDesc desc);
        void AddEnum(EnumDesc desc);
        uint32_t AddGlobal(HostGlobalDesc desc);
    private:
        std::vector<EnumDesc> mEnums;
        std::vector<HostGlobalDesc> mGlobals;
        std::vector<NativeDesc> mNatives;
        std::vector<NativeFn> mTable;
        std::vector<void*> mUserTable;
        std::vector<ClassDesc> mClasses;
        std::vector<FieldDesc> mFields;
        std::vector<PropertyAccessDesc> mPropertyReads;
        std::vector<PropertyAccessDesc> mPropertyWrites;
        std::vector<ConstantDesc> mConstants;
        // the names of the libraries
        std::vector<std::string> mLibraries;
    };

} // namespace
