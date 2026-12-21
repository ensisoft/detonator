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
#include <string>
#include <utility>

#include "script/native.h"

namespace script
{
    // A property of the object that a script runs for, for example a variable of an entity class. The
    // script reads and writes it like a field: object.speed = object.speed + 1.0, object.items[2] = 5.
    //
    // The host describes the properties of the class of its objects (see SelfDesc) with the classes below, one for
    // every kind of property, and derives from them to implement the access to its data:
    //
    //   class Speed : public script::ValueProperty<Entity, float> {
    //   public:
    //       Speed() : ValueProperty("speed") {}
    //       float Read(const Entity* entity) override { ... }
    //       void Write(Entity* entity, const float& value) override { ... }
    //   };
    //
    // The type of the property is the type of the template parameter: one of the types of the language (bool, int32_t,
    // uint32_t, float, double, std::string, glm::vec2 ...) or a class that is bound as a value class (Usage::Value).
    // The compiler knows the type, whether the property is read-only and for an array the number of the elements. The
    // size of an array is fixed: the compiler checks the constant indexes against it and the script can't change it.
    //
    // The host's code gets the mistakes of the data that the compiler can't know: the data of the object has changed
    // after the script was compiled (for example the editor removed or changed the variable of the class that the
    // script is still running for). Then it raises a script error with RaiseError, the script is stopped like with any
    // other mistake of the script. Never a BUG or ASSERT. The classes check the index against the size of the array
    // before they call the host so the host always gets an index that is valid for the size that it told.
    //
    // The properties are shared: the compiler gives them to the program that it makes and they live as long as the
    // program or the description that they are in.
    class Property
    {
    public:
        virtual ~Property() = default;

        const std::string& GetName() const noexcept
        { return mName; }
        // The type of the value, or of an element when the property is an array.
        Type GetType() const noexcept
        { return mType; }
        // The class when the type is an object or an enum, else nullptr.
        const void* GetClass() const noexcept
        { return mClass; }
        // The class of the objects that have the property (see ClassTag).
        const void* GetSelfClass() const noexcept
        { return mSelfClass; }
        bool IsReadOnly() const noexcept
        { return mReadOnly; }
        bool IsArray() const noexcept
        { return mArray; }
        // The number of elements. (1 when the property is not an array.)
        uint32_t GetArraySize() const noexcept
        { return mSize; }

        // What the VM calls. The arguments are in the registers of the call: the object, the index of the element when
        // the property is an array, and for a write the new value (the slots of the value).
        virtual void CallRead(Slot* args, Slot* ret, Arena* arena) = 0;
        virtual void CallWrite(Slot* args, Slot* ret, Arena* arena) = 0;
    protected:
        Property(std::string name, Type type, const void* cls, const void* self_class, bool read_only, bool array, uint32_t size)
          : mName(std::move(name))
          , mType(type)
          , mClass(cls)
          , mSelfClass(self_class)
          , mReadOnly(read_only)
          , mArray(array)
          , mSize(size)
        {}
        Property(const Property&) = delete;
        Property& operator=(const Property&) = delete;

        [[noreturn]]
        void RaiseReadOnly() const
        { RaiseError("the property '" + mName + "' is read-only"); }

        // The object that the script has, and the index of the element.
        template<typename Self>
        static Self* ObjectOf(const Slot& slot)
        {
            if (!slot.p)
                RaiseError("the object is nil");
            return detail::FromSlot<Self>(slot.p);
        }
        uint32_t IndexOf(const Slot& slot) const
        {
            if (slot.u >= mSize)
                RaiseError("the index " + std::to_string(slot.u) + " is out of range, the property '" + mName + "' has " +
                           std::to_string(mSize) + " elements");
            return slot.u;
        }
    private:
        const std::string mName;
        const Type mType;
        const void* const mClass;
        const void* const mSelfClass;
        const bool mReadOnly;
        const bool mArray;
        const uint32_t mSize;
    };

    namespace detail
    {
        template<typename T>
        constexpr void CheckPropertyType()
        {
            static_assert(!std::is_pointer_v<T> && !std::is_reference_v<T> && !std::is_const_v<T>,
                          "the type of a value property is a type of the language or a class, without const, a pointer or a reference");
            static_assert(IsValueType<T>::value || IsObjectByValue<T>,
                          "the type of a value property must be a type of the language (bool, int32_t, float, std::string, glm::vec2 ...) "
                          "or a class that is bound as a value class");
        }
    } // detail

    // A property that has one value. The host's Read gives the value and Write sets it (Write is not
    // called when the property is read-only).
    template<typename Self, typename T>
    class ValueProperty : public Property
    {
    public:
        ValueProperty(std::string name, bool read_only = false)
          : Property(std::move(name), detail::TypeOf<T>(), detail::ParamClassOf<T>(), ClassTag<Self>(), read_only, false, 1)
        { detail::CheckPropertyType<T>(); }

        virtual T Read(const Self* object) = 0;
        virtual void Write(Self* object, const T& value)
        { RaiseReadOnly(); }

        void CallRead(Slot* args, Slot* ret, Arena* arena) override
        {
            const Self* object = ObjectOf<const Self>(args[0]);
            detail::Invoke<T>([&]() -> T { return Read(object); }, args + 1, ret, arena, std::index_sequence<>{});
        }
        void CallWrite(Slot* args, Slot* ret, Arena* arena) override
        {
            Self* object = ObjectOf<Self>(args[0]);
            detail::Invoke<void, const T&>([&](const T& value) { Write(object, value); }, args + 1, ret, arena,
                                           std::index_sequence<0>{});
        }
    };

    // A property that has a fixed number of values. The index that the host gets is smaller than the size.
    template<typename Self, typename T>
    class ValueArrayProperty : public Property
    {
    public:
        ValueArrayProperty(std::string name, uint32_t size, bool read_only = false)
          : Property(std::move(name), detail::TypeOf<T>(), detail::ParamClassOf<T>(), ClassTag<Self>(), read_only, true, size)
        { detail::CheckPropertyType<T>(); }

        virtual T Read(const Self* object, uint32_t index) = 0;
        virtual void Write(Self* object, const T& value, uint32_t index)
        { RaiseReadOnly(); }

        void CallRead(Slot* args, Slot* ret, Arena* arena) override
        {
            const Self* object = ObjectOf<const Self>(args[0]);
            const auto index = IndexOf(args[1]);
            detail::Invoke<T>([&]() -> T { return Read(object, index); }, args + 2, ret, arena, std::index_sequence<>{});
        }
        void CallWrite(Slot* args, Slot* ret, Arena* arena) override
        {
            Self* object = ObjectOf<Self>(args[0]);
            const auto index = IndexOf(args[1]);
            detail::Invoke<void, const T&>([&](const T& value) { Write(object, value, index); }, args + 2, ret, arena,
                                           std::index_sequence<0>{});
        }
    };

} // namespace
