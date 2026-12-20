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

#include <cstdint>
#include <memory>

namespace script
{
    // What a reference (FoobarRef) holds besides the pointer to the object, see ObjectWords. It says what keeps
    // the object valid. A reference to an object that lives for as long as the scripts (perma_ptr) has no control.
    struct RefControl {
        enum class Kind : uint8_t {
            // The engine owns the object and it can go away, see VM::ClearDeadReferences. (There is one of these
            // for all the objects, the class of the reference tells what the object is.)
            Borrowed,
            // The VM holds a reference to the object (a std::shared_ptr).
            Shared,
            // The object belongs to the VM (a std::unique_ptr that a native gave away).
            Unique
        };
        Kind kind = Kind::Borrowed;
    };

    inline const RefControl* BorrowedControl() noexcept
    {
        static const RefControl control {RefControl::Kind::Borrowed};
        return &control;
    }

    // A reference that the VM owns: a shared or a unique pointer that a native returned. The holder is counted: the
    // memory of a call (the registers) has one count of its own and a script variable (that lives longer than
    // a call) another, so the object lives for as long as it is reachable from the script variables and the call.
    class ObjectHolder : public RefControl
    {
    public:
        explicit ObjectHolder(Kind kind) noexcept
        { this->kind = kind; }
        virtual ~ObjectHolder() = default;
        ObjectHolder(const ObjectHolder&) = delete;
        ObjectHolder& operator=(const ObjectHolder&) = delete;
        void AddRef() noexcept
        { ++mCount; }
        void Release() noexcept
        {
            if (--mCount == 0)
                delete this;
        }
    private:
        unsigned mCount = 1;
    };

    class SharedHolder final : public ObjectHolder
    {
    public:
        explicit SharedHolder(std::shared_ptr<void> object) noexcept
          : ObjectHolder(Kind::Shared)
          , ptr(std::move(object))
        {}
        // aliasing: the pointer to the object that the reference has is the pointer of the class of the reference
        std::shared_ptr<void> ptr;
    };

    class UniqueHolder final : public ObjectHolder
    {
    public:
        UniqueHolder(void* object, void (*destroy)(void*)) noexcept
          : ObjectHolder(Kind::Unique)
          , mObject(object)
          , mDestroy(destroy)
        {}
        ~UniqueHolder() override
        { mDestroy(mObject); }
    private:
        void* mObject = nullptr;
        void (*mDestroy)(void*) = nullptr;
    };

    // A control of a reference that is an ObjectHolder, or null.
    inline ObjectHolder* HolderOf(const void* control) noexcept
    {
        if (!control)
            return nullptr;
        const auto* ctrl = static_cast<const RefControl*>(control);
        return ctrl->kind == RefControl::Kind::Borrowed ? nullptr : const_cast<ObjectHolder*>(static_cast<const ObjectHolder*>(ctrl));
    }
} // namespace
