DETONATOR 2D 💥💣
===============

Script Library (C4) 🧨
---------------------
C4 is a small, statically typed scripting language with a fast bytecode virtual machine. It is
meant to be embedded in a host application, in our case the DETONATOR engine, and to
eventually replace Lua as the scripting language of the engine. The library has no dependencies on the
engine. Everything that a script can see of the host is bound by the host.

The Lua-like look is intentional but the language is typed: every variable, parameter and
return value has a type, and the mistakes are found when the script is loaded (compiled) and not in the middle of a game.

```
function Update(Entity e, double game_time, double dt)
    EntityNode body = e:GetNode(0)
    vec2 pos = body:GetTranslation()
    pos += e.velocity * float(dt)
    if pos.x > 550.0 then
        pos.x = 550.0
    end
    body:SetTranslation(pos)
end
```

The user guide, with the types, the syntax and the math reference, is in [doc/guide.html](doc/guide.html).
The design decisions and the reasons for them are in [DESIGN.md](DESIGN.md).

The library is divided into the following core components.

* Compiler
  - Lexer, parser and a single pass type checker and code generator that turn the source into a *Program*.
  - Fail-fast: it stops at the first error and reports `line:column: message`.
  - Resolves `include('x')` (copy code) and `import('Name') as Alias` (call another script) at compile time.
* Program
  - The compiled script: typed bytecode, the functions, the strings, the script variables and a line table
    for the stack traces.
  - A program is verified when it is loaded so the VM doesn't need to check anything when it runs.
* VM
  - A typed register machine with untagged 16 byte value slots and computed goto dispatch (a plain switch
    where that is not available).
  - Runs a function of a program, with a fixed size stack and a per call memory arena for the strings
    and for the objects that the script makes. The arena is freed when the next call begins.
* Binder (`native.h`)
  - Describes the host's C++ classes, methods, fields, functions, libraries and constants to the compiler.
  - The thunks that call the C++ code are generated from the C++ signatures by templates, so there is no
    hand written glue and no reflection at run time.
* Built-in libraries
  - `math` (`builtin/math.h`): the number functions, the vector and the matrix functions. The host binds it
    with one call.

Overview of the basic steps for running a script:
1. Create a *Registry* and bind the host's classes and libraries to it (`script::BindMathLibrary` for the math).
2. Call *script::Compile* with the source and the registry. The result is a *Program* or an error.
3. Create a *VM*, *Load* the program and *Initialize* it, which runs the initial values of the script variables.
4. Call a function of the script with *VM::TryCall* (or *VM::Call* when an error is a bug of the host).
5. A script error is returned as text with the script's call stack. The script is halted and the host reports it.

Features ✨
-------------
* Types: `bool`, `int`, `unsigned`, `float`, `double`, `string`, `vec2`, `vec3`, `vec4`, `mat2`, `mat3`, `mat4`.
  - Native types with built-in operators and more support in the math library.
  - Strings are UTF-8 encoded text that cannot be changed.
  - There are no implicit conversions between the number types, a conversion is written: `float(x)`.
  - Indices start at 0.
* Statements: variables, `if`, `while`, `for` (also over the list of an object), `break`, `continue`,
  functions that call each other and themselves, and the compound assignments `+= -= *= /=`.
* Script variables at the top of the script keep their values from one call to the next.
* Types of the host: the host defines its own types, for example `Entity`, and says how the lifetime of
  the objects is managed.
  - *Borrowed*: the host's object, valid for the call only, can be `nil`.
  - *Weak reference*: a safe handle to an object that may go away, `Get()` returns `nil` when it is gone.
  - *Owned*: the script makes the object and it lives until the call ends.
* Libraries: the host can bind free standing functions and constants as a library (`math.max(a, b)`,
  `math.pi`). The same name can be bound for several types and the compiler picks one.
* Entity properties: a script that belongs to an entity class reads and writes the entity's variables with
  `e.velocity`. The names and the types are checked when the script is compiled.
* Sharing code: `include` copies the code of another script, `import` and `export` call the functions of
  another script that keeps its own state.
* Errors: a mistake of the script (using `nil`, an index that is out of bounds, a division by zero) halts the
  script and is reported with the call stack. 

Goals 🎯
-------------
* **Performance first.** When a feature costs speed the feature loses. A script update step is about 18 times
  faster than the same step in Lua, and the math is compiled to instructions instead of calls.
* **Predictable latency.** No garbage collector, no allocation in the VM's hot path and no pauses.
  The time of a call is the time of what it executes.
* **Mistakes are found early.** The static types and the checks at compile time catch the typos, the wrong
  types and the missing methods before the game is running.
* **Linear algebra built in.** The vectors and the matrices are part of the language and not a library of tables.
* **Easy to embed.** The host binds its C++ API with a few lines and the library does not know the engine.
* **Runs everywhere the engine runs**, WASM included. The VM is portable C++ and does not use a JIT.
* **No toolchain for the game author.** No compiler, no build step and no recompiling the engine.

Non-goals 🚫
-------------
* **No JIT and no native code generation.** They are not possible on every platform that the engine runs on.
* **No garbage collector** and no features that need one: closures, lambdas, function references.
* **No dynamic typing.** There is no `any` type and no runtime type checks in the VM.
* **No hot reloading.** Up to the host application to restart/rerun scripts after modifications.
* **Not a general purpose language.** It is for game logic. There is no standard library of files, sockets, threads or IO etc.
* **No script side overloading.** A name is one function. Overloads are only for the functions that the host binds.
* **No promises after a script error.** The VM of a halted script can only be destroyed. Calling it again is undefined.

Status 🚧
-------------
The language and the VM are usable and tested. The first version has the types, the control flow, the host types,
the math library and the cross script calls. The following is still missing or planned:
* User defined (in the script) structs 
* Typed collections such as arrays and dictionaries
* Enums
* Quaternion support
* Bitwise operators on integer types 
* A built-in string library that works with characters

Building and testing 🛠️
-------------
The library is built as `ScriptLib` with the rest of the project. The tests are `unit_test_script` (the VM),
`unit_test_script_parser` and `unit_test_script_compiler` (the language), and they run with `ctest`.
The benchmark is `bench_script`, which compares a compiled script to the same step in Lua (through sol2).
The example scripts are in [examples](examples).
