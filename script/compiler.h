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

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "script/lexer.h"
#include "script/program.h"

namespace script
{
    class Registry;

    // A type as the host describes it.
    struct TypeDesc {
        Type type = Type::Void;
        // The name of the class when the type is Object.
        std::string class_name;
    };

    // A function of the script that the host calls, for example an entity's
    // Update. The compiler checks that the script declares it with the right
    // parameters.
    struct CallbackDesc {
        std::string name;
        // The first parameter is the object that the script runs for. Its
        // class_name is the SelfDesc's type_name. (The script writes it as the reference type
        // of the class, EntityRef, or as Self.) The class_name of the other parameters that are objects is
        // the name of their type in the scripts: Foo for a value, FooRef for a reference.
        std::vector<TypeDesc> params;
    };

    // A property of the object that the script runs for. For an entity these
    // are the variables that the entity class has.
    struct PropertyDesc {
        std::string name;
        // The type of the value. Void if the type has no equivalent in the language
        // (yet), the property can then be declared but using it is an error.
        Type type = Type::Void;
        // The host's name of the type, for the error message of such a property.
        std::string type_name;
        bool read_only = false;
    };

    // The scripts that run for one object (an entity), where every script
    // belongs to one class of objects and has its own properties.
    //
    // Inside the script the type of the object that a callback is called for
    // is the class that the script belongs to. Its properties are known to
    // the compiler. The same type is also written as 'Self' in the other
    // functions of the script. It can be used where the plain host type is
    // expected, but not the other way around: other objects of the host type
    // have properties that are not known.
    //
    // The registry must have these natives for reading and writing the
    // properties, one for each type of value, with the object and the index of
    // the property in 'properties' as the first parameters:
    //   <type_name>.GetProperty_<type>(object, unsigned index) : type
    //   <type_name>.SetProperty_<type>(object, unsigned index, type value)
    // for example Entity.GetProperty_float.
    struct SelfDesc {
        // The type that the host uses for the objects, for example 'Entity'.
        // The registry must know it as a class.
        std::string type_name;
        std::vector<CallbackDesc> callbacks;
        std::vector<PropertyDesc> properties;
    };

    struct CompileOptions {
        // The native functions and the host classes that the script can use.
        // The program refers to the natives by their index so the registry
        // must outlive the program. Without a registry the script can only
        // use the built-in functionality.
        const Registry* registry = nullptr;

        // Used to load the scripts that the script includes. Gets the path
        // that was written in include('path') and returns the source text
        // or false when there is no such script. Without a loader
        // include is an error.
        std::function<bool(const std::string& path, std::string* source)> loader;

        // The name of the script in the call stack of a runtime error, for example
        // the file name. Optional.
        std::string name;

        // Used to find the script that an import('Name') names. Gets the name that
        // was written and returns the source text of the script, or false when there
        // is no such script. Only the signatures of the script's exported functions
        // are used, so scripts can import each other. Without it import is an error.
        std::function<bool(const std::string& module, std::string* source)> import_loader;

        // Describes the object that the script runs for. Optional.
        const SelfDesc* self = nullptr;
    };

    // Compile a script into a program that the VM can run.
    //
    // The compiler checks the types of everything: the operators, the calls
    // to the script's functions and to the native functions, the return
    // values. It stops at the first error and returns it with its position.
    // The program is verified (see Verify) so it can be loaded into the VM.
    //
    // The program's functions are the script's functions (and the functions
    // of the scripts that it includes) in the order that they appear. The
    // script's variables are stored in the VM. Their initial values are
    // set by a hidden function that VM::Initialize runs.
    bool Compile(std::string_view source, const CompileOptions& options, Program* program, Error* error);

} // namespace
