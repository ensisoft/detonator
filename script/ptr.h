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

namespace script
{
    // The types that say what a C++ function that is bound to the scripts means by a pointer. A raw
    // pointer says nothing about who owns the object and how long it lives, so a native cannot return one
    // (see Registry::BindClass). In the scripts all of these are the reference type of the class, FoobarRef
    // for Foobar. A reference can be stored in a script variable and it can be nil.
    //
    //   perma_ptr<T>     the object lives for as long as the scripts can run: the engine itself, the classlib.
    //   borrowed_ptr<T>  the engine owns the object and it can go away (an entity that is killed). The
    //                    host tells the VM when the objects are gone (VM::ClearDeadReferences) and the
    //                    references to them become nil. The class must have the predicate (BindClass).
    //   scoped_ptr<T>    the object is only valid in the function that gets it (a text item of a node, that goes away with no way
    //                    to tell): the reference can't be kept in a script variable. The class must be bound with Usage::Scoped.
    //   nullable_ptr<T>  a parameter of a native that accepts nil. A pointer parameter (T*) and a reference
    //                    parameter (T&) of a native never get a nil, the script's mistake is a script error. A
    //                    function that takes nullptr as a value is bound with a function that takes this
    //                    and gives the C++ function the pointer.
    //
    // The smart pointers are used as they are: std::shared_ptr<T> (the VM keeps a reference to the object),
    // std::unique_ptr<T> (the object belongs to the VM, only a result can have it).
    namespace detail
    {
        template<typename T>
        class PointerBase
        {
        public:
            PointerBase() = default;
            PointerBase(T* ptr) noexcept : mPtr(ptr) {}
            T* get() const noexcept
            { return mPtr; }
            T* operator->() const noexcept
            { return mPtr; }
            T& operator*() const noexcept
            { return *mPtr; }
            explicit operator bool() const noexcept
            { return mPtr != nullptr; }
        private:
            T* mPtr = nullptr;
        };
    } // detail

    template<typename T>
    class perma_ptr : public detail::PointerBase<T>
    {
    public:
        using detail::PointerBase<T>::PointerBase;
    };

    template<typename T>
    class borrowed_ptr : public detail::PointerBase<T>
    {
    public:
        using detail::PointerBase<T>::PointerBase;
    };

    // The object is only valid in the function that gets it, see Usage::Scoped. The class must be a scoped class and it can only
    // be returned as this.
    template<typename T>
    class scoped_ptr : public detail::PointerBase<T>
    {
    public:
        using detail::PointerBase<T>::PointerBase;
    };

    template<typename T>
    class nullable_ptr : public detail::PointerBase<T>
    {
    public:
        using detail::PointerBase<T>::PointerBase;
    };
} // namespace
