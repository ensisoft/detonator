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

    // How scripts can use the objects of a C++ class that has been bound.
    enum class Kind {
        // A pointer to an object that the engine owns and manages. It's valid
        // for the call that the script is running in. The script can't store
        // it anywhere that lives longer (a script variable). It can be nil.
        // Using a nil object is a runtime error.
        Borrowed,
        // An object that the script runtime made (the script constructs it
        // with the name of the class, for example EntityArgs()) and owns. How the
        // memory is allocated is the class's Allocation strategy. The object
        // is destroyed when its memory is released, at the latest when the
        // next call from the host begins, so the script can't keep it. A native
        // that gets such an object must not keep it either, copy what is needed.
        Owned,
        // A safe reference to an object that the engine owns and that can be
        // deleted at any time (EntityRef). The script can keep it in a script
        // variable. The only thing that it can do is Get(), which gives the
        // Borrowed object, or nil when the object is gone. The host tells the
        // VM when to clear the references that have gone stale, see
        // VM::ClearDeadReferences.
        Weak
    };

    // How the memory of the objects of an Owned class is allocated.
    enum class Allocation {
        // In the VM's arena of the call (see Arena). Allocating is cheap and
        // all of it is released at once when the next call begins. The destructors
        // are run then.
        Arena
    };

    // The class that is the type of a weak reference to a C++ class T. It's only
    // a tag for the type, there are no objects of it. The slot of a weak
    // reference holds the T pointer.
    template<typename T>
    struct WeakRefTo {};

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

        // A function that returns an object of a class by value (not a pointer or a
        // reference, and not one of the value types of the language).
        template<typename R>
        constexpr bool IsObjectByValue = std::is_class_v<R> && !IsValueType<R>::value;

        // The class tag of an object type, i.e. what T* and T& refer to.
        // Value types and everything that isn't an object have no class.
        template<typename T>
        const void* ClassOf()
        {
            using U = Plain<T>;
            if constexpr (std::is_pointer_v<U>)
                return ClassTag<std::remove_cv_t<std::remove_pointer_t<U>>>();
            else if constexpr (std::is_class_v<U> && !IsValueType<U>::value)
                return ClassTag<U>();
            else if constexpr (std::is_enum_v<U>)
                return ClassTag<U>();
            else
                return nullptr;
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
        // from a register. Value types are passed by value or by const
        // reference, objects are passed as pointers or references. The
        // object pointers come straight out of the register, they are not
        // checked. Registers only ever hold the object pointers that the
        // compiler guarantees are valid for the callback.
        template<typename P>
        struct Param {
            using V = Plain<P>;
            static constexpr bool kIsValue = IsValueType<V>::value;
            static constexpr bool kIsPointer = std::is_pointer_v<V>;

            static_assert(kIsValue || kIsPointer || std::is_reference_v<P>,
                          "objects must be passed to native functions by pointer or by reference");
            static_assert(!(kIsValue && std::is_lvalue_reference_v<P> && !std::is_const_v<std::remove_reference_t<P>>),
                          "value types cannot be passed by a non-const reference");

            // What is read from the register: the value or a pointer.
            using Holder = std::conditional_t<kIsValue || kIsPointer, V, V*>;

            // The number is the position of the argument (the first is 1) for
            // the error message.
            static Holder Load(const Slot& slot, size_t position)
            {
                if constexpr (kIsValue)
                    return LoadValue<V>(slot);
                else if constexpr (kIsPointer)
                    // a function that takes a pointer accepts nil
                    return static_cast<Holder>(slot.p);
                else
                {
                    // An object that is passed by reference must be there.
                    if (!slot.p)
                        RaiseError("argument " + std::to_string(position) + " is nil");
                    return static_cast<Holder>(slot.p);
                }
            }
            static P Pass(Holder& holder)
            {
                if constexpr (kIsValue || kIsPointer)
                    return holder;
                else
                    return *holder;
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

        template<typename R>
        inline void StoreReturn(Slot& slot, R&& value, Arena* arena)
        {
            using U = Plain<R>;
            if constexpr (std::is_same_v<U, std::string> || std::is_same_v<U, std::string_view>)
                StoreString(slot, std::string_view(value), arena);
            else if constexpr (IsValueType<U>::value)
                StoreValue(slot, value);
            else if constexpr (std::is_pointer_v<U>)
                slot = MakeSlot(static_cast<void*>(const_cast<std::remove_cv_t<std::remove_pointer_t<U>>*>(value)));
            else if constexpr (std::is_lvalue_reference_v<R>)
                slot = MakeSlot(static_cast<void*>(const_cast<U*>(&value)));
            else if constexpr (std::is_class_v<U>)
            {
                // An object that is returned by value is made in the memory of the
                // call (the class must be an Owned class with Allocation::Arena).
                U* object = arena->Create<U>(std::forward<R>(value));
                if (!object)
                    RaiseError("the script made too many objects or used too much memory");
                slot = MakeSlot(static_cast<void*>(object));
            }
            else
                static_assert(AlwaysFalse<U>::value, "unsupported return type in native function");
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
        std::vector<Type> TypesOf(TypeList<S...>)
        { return {TypeOf<S>()...}; }
        template<typename... S>
        std::vector<const void*> ClassesOf(TypeList<S...>)
        { return {ClassOf<S>()...}; }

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
            static Type Return() { return TypeOf<R>(); }
            static bool ReturnsObjectByValue() { return IsObjectByValue<R>; }
            static const void* ReturnClass() { return ClassOf<R>(); }
            static std::vector<Type> Params() { return TypesOf(Script{}); }
            static std::vector<const void*> ParamClasses() { return ClassesOf(Script{}); }
        };

        // member functions. The object is the first argument.
        template<auto Fn, typename Cookie, typename C, typename R, typename... A>
        struct ThunkImpl<Fn, Cookie, R (C::*)(A...)> {
            using Script = typename ScriptParams<Cookie, A...>::Type;
            template<typename... S>
            static void CallScript(TypeList<S...>, Slot* args, Slot* ret, Arena* arena, void* user)
            {
                C* self = static_cast<C*>(args[0].p);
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
            static Type Return() { return TypeOf<R>(); }
            static bool ReturnsObjectByValue() { return IsObjectByValue<R>; }
            static const void* ReturnClass() { return ClassOf<R>(); }
            static std::vector<Type> Params()
            {
                auto params = TypesOf(Script{});
                params.insert(params.begin(), Type::Object);
                return params;
            }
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
                const C* self = static_cast<const C*>(args[0].p);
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
            static Type Return() { return TypeOf<R>(); }
            static bool ReturnsObjectByValue() { return IsObjectByValue<R>; }
            static const void* ReturnClass() { return ClassOf<R>(); }
            static std::vector<Type> Params()
            {
                auto params = TypesOf(Script{});
                params.insert(params.begin(), Type::Object);
                return params;
            }
            static std::vector<const void*> ParamClasses()
            {
                auto classes = ClassesOf(Script{});
                classes.insert(classes.begin(), ClassTag<C>());
                return classes;
            }
        };

        // Make an object of an Owned class with the class's allocation strategy.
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

        // The native that makes the objects of an Owned class: the constructor
        // of T that takes the arguments A... (value types only). The strategy
        // is a template parameter so that the thunk needs no state.
        template<typename T, Allocation Strategy, typename... A>
        struct Constructor {
            static void Call(Slot* args, Slot* ret, Arena* arena, void*)
            {
                Invoke<T*, A...>([arena](A... a) -> T* { return MakeOwned<T>(Strategy, arena, static_cast<A>(a)...); },
                                 args, ret, arena, std::index_sequence_for<A...>{});
            }
            static std::vector<Type> Params() { return {TypeOf<A>()...}; }
            static std::vector<const void*> ParamClasses() { return {ClassOf<A>()...}; }
        };
    } // detail

    // Describes a native function that scripts can call.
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
    };

    // A number of a library, for example math.pi.
    struct ConstantDesc {
        std::string library;
        std::string name;
        double value = 0.0;
    };

    // What the registry knows about a class that is a type in the scripts.
    struct ClassDesc {
        const void* tag = nullptr;
        std::string name;
        Kind kind = Kind::Borrowed;
        // Owned classes
        Allocation allocation = Allocation::Arena;
        // Weak classes: the class that Get() returns.
        const void* target = nullptr;
        // Weak classes: tells if the object that a reference points to is gone
        // and the reference must be cleared.
        bool (*dead)(const void* object) = nullptr;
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
    // example Scene. It is a Borrowed object: read only, valid for the call, not
    // storable, can be nil.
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

        // Give a C++ class the name that scripts use for it, for example
        // as the type of a parameter. The class of a member function that is
        // bound with a name like "Node.GetX" is named automatically ("Node").
        // The objects are the engine's and the scripts borrow them, see Kind.
        template<typename T>
        void BindClass(std::string name)
        {
            ClassDesc desc;
            desc.tag  = ClassTag<T>();
            desc.name = std::move(name);
            desc.kind = Kind::Borrowed;
            AddClass(std::move(desc));
        }

        // A class whose objects the scripts make and own. The allocation is the
        // strategy for the memory of the objects (the only one for now is the
        // arena of the call). Give the class its constructor with BindConstructor.
        //
        // registry.BindOwnedClass<EntityArgs>("EntityArgs", Allocation::Arena);
        // registry.BindConstructor<EntityArgs>();
        template<typename T>
        void BindOwnedClass(std::string name, Allocation allocation)
        {
            ClassDesc desc;
            desc.tag        = ClassTag<T>();
            desc.name       = std::move(name);
            desc.kind       = Kind::Owned;
            desc.allocation = allocation;
            AddClass(std::move(desc));
        }

        // The constructor of an Owned class: scripts make the object by calling
        // the name of the class, for example EntityArgs(). The argument types are
        // the C++ types of the arguments that the constructor takes (value types
        // only). The class must have been bound with BindOwnedClass.
        template<typename T, typename... A>
        uint32_t BindConstructor()
        {
            const auto* cls = GetClass(ClassTag<T>());
            // the class must be bound as an owned class before it gets a constructor.
            ASSERT(cls && cls->kind == Kind::Owned);
            NativeDesc desc;
            desc.name       = cls->name + ".new";
            switch (cls->allocation)
            {
                case Allocation::Arena:
                    desc.fn = &detail::Constructor<T, Allocation::Arena, A...>::Call;
                    break;
            }
            ASSERT(desc.fn);
            desc.ret        = Type::Object;
            desc.ret_class  = ClassTag<T>();
            desc.params     = detail::Constructor<T, Allocation::Arena, A...>::Params();
            desc.param_classes = detail::Constructor<T, Allocation::Arena, A...>::ParamClasses();
            return Add(std::move(desc));
        }

        // A weak reference type to the objects of the class T (for example
        // EntityRef to Entity). The script holds the reference in a variable and
        // the only thing it can do with it is Get(): the object or nil. The
        // reference to an object is made with the name of the reference
        // type: EntityRef(entity). The predicate tells if the object is
        // gone, the VM clears the references to such objects when the host
        // asks it to (VM::ClearDeadReferences). The class T must be bound.
        //
        // registry.BindWeakClass<Entity, &IsKilled>("EntityRef");
        template<typename T, bool (*Dead)(const T*)>
        void BindWeakClass(std::string name)
        {
            const auto* target = GetClass(ClassTag<T>());
            ASSERT(target && target->kind == Kind::Borrowed);
            ClassDesc desc;
            desc.tag    = ClassTag<WeakRefTo<T>>();
            desc.name   = std::move(name);
            desc.kind   = Kind::Weak;
            desc.target = ClassTag<T>();
            desc.dead   = [](const void* object) { return Dead(static_cast<const T*>(object)); };
            AddClass(std::move(desc));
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
            ASSERT(get.params.size() == 1 && get.params[0] == Type::Object && get.param_classes[0] == cls);
            ASSERT(get.ret != Type::Void);
            field.type       = get.ret;
            field.type_class = get.ret_class;
            if constexpr (!std::is_null_pointer_v<decltype(Setter)>)
            {
                field.has_setter = true;
                field.setter = BindMethod<Setter>(name.substr(0, dot) + ".@set:" + field.name);
                const auto& set = Get(field.setter);
                ASSERT(set.params.size() == 2 && set.params[0] == Type::Object && set.param_classes[0] == cls);
                ASSERT(set.ret == Type::Void && set.params[1] == field.type && set.param_classes[1] == field.type_class);
            }
            mFields.push_back(std::move(field));
        }

        // An object that every script can use by the name, for example Scene or
        // Game: `Scene:SpawnEntity(args)`. The class T must be bound with
        // BindClass. The host gives the VMs the objects with VM::SetHostGlobals,
        // the table is indexed by the number that this returns. A global that
        // the host hasn't set is nil.
        template<typename T>
        uint32_t BindGlobal(std::string name)
        {
            const auto* cls = GetClass(ClassTag<T>());
            ASSERT(cls && cls->kind == Kind::Borrowed);
            HostGlobalDesc desc;
            desc.name = std::move(name);
            desc.cls  = ClassTag<T>();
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
        // The weak reference class of the class (EntityRef for Entity), or nullptr.
        const ClassDesc* FindWeakClass(const void* target) const;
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
            if (Fun::ReturnsObjectByValue())
            {
                // the object is made by the binder in the memory of the call so
                // the class must be bound for that already
                const auto* cls = GetClass(desc.ret_class);
                ASSERT(cls && cls->kind == Kind::Owned);
            }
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
            desc.intrinsic  = intrinsic;
            if (Fun::ReturnsObjectByValue())
            {
                const auto* cls = GetClass(desc.ret_class);
                ASSERT(cls && cls->kind == Kind::Owned);
            }
            return AddLibraryFunction(std::move(desc));
        }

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
        std::vector<ConstantDesc> mConstants;
        // the names of the libraries
        std::vector<std::string> mLibraries;
    };

} // namespace
