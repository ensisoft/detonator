# C4: design notes

C4 (the Detonator scripting language) is a small statically typed scripting
language with a bytecode VM for the engine. This file records design decisions
and open questions. 

## Naming

- The language is called **C4**, or "DETONATOR scripting language, C4". It only
  lives inside this project.
- Code uses generic names, like the rest of the project (`engine`, `gfx`, ...):
  the directory is `script/` and the C++ namespace is `script` (with
  sub-namespaces as needed). The runtime class that plugs into the engine is
  named after the role, not the language.

## Goals

- **Performance first.** When a feature costs speed, the feature loses.
- Clearly faster than Lua (target ~2-5x on arithmetic/vector-heavy code,
  unmeasured), and no GC stalls.
- **Predictable latency.** The variation is what hurts a game, more than a
  slow average: Lua scripts that normally take a few hundred microseconds
  occasionally stall for a millisecond or more (seen in Blast, attributed to
  the garbage collector but not yet proven). C4 calls must cost only what they
  execute: no stop-the-world pauses, no allocation in the VM's hot path, no
  collector. Judge changes by p99.9 and max latency per call and per frame,
  not only by the mean.
- No C++ toolchain needed by the game author: no recompiles, no custom engine
  build, no CMake integration, no compiler on the end user's machine.
- Must run on all platforms including WASM, so no JIT and no native codegen.

Benchmarks to build the case on:
- 2D racing game, vehicle physics written in script, 6 cars (1 human, 5 AI).
- Blast demo: `editor/dist/demos/blast/cpp/enemy.cpp` (C++), the Lua motion
  script `lua/IlR7Jl84BY.lua` and the new language, side by side.

## Settled

### Execution
- Source is compiled to bytecode at resource load time and run in our own VM.
- Typed register VM with untagged value slots and typed opcodes (`ADD_F32`,
  `MUL_V3_F32`, ...). No runtime type checks.
- Bytecode is verified once at load (register indices, jump targets, native
  indices, arg counts) so the dispatch loop does no per-instruction checks.
- Computed-goto dispatch (switch fallback for MSVC). Superinstructions later,
  driven by profiling. Preallocated, fixed-size stack; script-to-script calls
  allocate nothing.

### C++ interop
- Native functions live in an indexed table. A call instruction names the
  index; the compiler resolves `"Entity.GetName"` to an index at load and
  checks the signature against the static types.
- Each native function has a template-generated thunk that unpacks arguments
  straight from the registers and calls the C++ code. No runtime reflection or
  string lookup.
- The binding registry can be dumped to JSON, for the compiler and for editor
  tooling (completion, hover) so there is one source of truth for the API.
- Hot getters/setters may later be fused into dedicated opcodes. Measure first.

### Language
- Lua-like syntax with typed declarations: `int foo = 123`. Types are required
  on declarations, function parameters and return values.
- Types: bool, int, unsigned, float, double, string, vec2/3/4, mat2/3/4 and
  their operations. 
- Host defined types, where the host application exposes its types to the C4 
  type system. This includes classes, methods, free standing functions and enums.
- When a host defined type is bound to C4 runtime the type is marked either has 
  a reference type, a value type or both. Reference types are internally always 
  a pointer where the pointer type expresses the ownership semantics. 
  - borrowed_ptr, the host owns the object and the validity is checked against 
    a predicate in one large sweep in the game update cycle.
  - perma_ptr, the host owns the object but the lifetime is persistent and there's
    no lifetime check. When the host deletes the object the C4 references must be 
    nulled manually.
  - unique_ptr, the host creates and object and the ownership is passed to C4 runtime.
  - shared_ptr, the host and C4 runtime share the ownership of an object.
- Host defined type can have multiple operators, constructors and methods bound. 
- Statements: `break` and `continue` (the next round of the innermost loop: the
  condition of a `while`, the counter step of a `for`, the next element of a
  `for ... in`). The compound assignments `+= -= *= /=` are not a new operation:
  the parser rewrites `a += b` as `a = a + (b)`, so they work on every type that
  has the operator and the compiler and the VM don't know about them. The target
  is written twice, so it can only be a name or a field of a name (`v.x`,
  `e.pos.y`), never anything that has a call in it. No `%=`, `..=`, `++`.
- Typed containers are built-in to the runtime with currently minimal API surface:
  - array&lt;T&gt; fpr fixed number of objects. Typically stored in the arena.
  - vector&lt;T&gt; similar to C++ vector, grows and allocates dynamically.
  - dict&lt;T&gt; similar to C++ unordered_map, uses hashing and linear probing but the 
    iteration order is the insertion order.


### Tooling
- Editor: tree-sitter grammar for highlighting, queries plus a small resolver
  (backed by the binding registry JSON) for completion and hover. Editor
  tooling is advisory.
- Compiler front end is separate and fail-fast: it handles complete programs
  and reports the first error. It needs no error recovery.
- Keep the grammar LL(1)-friendly (the one exception is `Type name = ...` vs
  an expression statement, which needs two tokens of lookahead). A test should
  feed a corpus of scripts through both the tree-sitter grammar and the
  compiler parser and check that they agree on accept/reject.

### Integration with the engine and the other runtimes

- The script runtime is a third implementation of `engine::GameRuntime`
  (`engine/runtime.h`), alongside the Lua and C++ runtimes. It takes part in
  `BeginLoop`, `Update`, `Tick`, `PostUpdate` and `EndLoop` in the same way.
- **Callbacks keep the same signatures as the C++ and Lua APIs**, so behaviour
  is consistent across all three. A game can mix runtimes (as the Blast demo
  already does) and implement different entities in different ones.
- **API surface is bound case by case.** The first binding is a minimal set of
  selected entity methods, to see how it goes. The long-term aim is to keep the
  script API 1:1 with the Lua API wherever possible; deviations are decided
  one at a time.
- **borrowed_ptr management** Pointers to host owned objects with borrow ownership
 semantics need a dead sweep. This will take place once per the game update cycle
 and lives in EndLoop. During game play objects that are to be deleted will be placed 
 into a 'kill list'. Then starting the next iteration of the game update loop they 
 will have a 'Killed' flag on but the object is still alive. After the game logic has 
 run  in EndLoop we walk over all our borrowed_ptr references and check the dead predicate
 (which checks against the kill flag) and null out dead references. 

### Runtime errors

Decided 2026-12-17. The engine and the scripts have different rules:

- **The engine's own mistakes** (a bug in the script integration, in the VM, in
  the compiler's output) are `BUG`/`ASSERT`, offensive programming, as everywhere
  in the engine. The caller of the engine's API is expected to be right.
- **A script is content**, the game programmer's code, and it is expected to be wrong
  sometimes: it uses a nil object, asks for a node that doesn't exist, recurses
  forever, divides by zero, makes strings until the memory is gone, gives a native a
  value that its C++ type can't hold. That is not a mistake of the engine, so it
  must never abort the engine. Nothing that a script can cause is an `ASSERT`.

A script error stops the call of the script (it is a C++ exception inside the VM,
like the Lua runtime's `GameError`, so the script terminates like it does there).
`VM::Call` returns false and the error text: the message and the script's call
stack, one line per frame with the function, the script and the line
(`at Update (enemy.c4:42)`), also across the scripts that called each other with
imports. The VM works after an error and so does everything else. What the script
had done before the error stays done (its variables, the entities it changed);
the objects it made are destroyed like after any call. `C4Runtime` logs the error
like the Lua runtime does (two `ERROR` lines: where, and the message with the
call stack) and then throws it (`std::runtime_error`, the `GameError` of Lua), so
the script halts and the error with its stack trace propagates to the top level (the
editor's play window or the main app) where the game programmer sees it. It is like a
native application that hits a SIGSEGV and is killed by the OS. An error in the initial
values of a script's variables is an error when the script is loaded, like a
compile error. The VM has no variant that aborts on a script error: the tests wrap
`VM::Call` (`CallOrFail` in `unit_test/vm_call.h`) and use `TEST_REQUIRE`.

**The natives raise script errors.** What a script gives to a native is checked in
the native, in the glue, and a mistake is `script::RaiseError("...")` (throws
`script::RuntimeError`), never `ASSERT`. The VM adds the native's name and the call
stack. The binder does the checks that every native needs: a value that doesn't fit
the narrower C++ integer, an object that is passed by reference and is nil
(`const Foo&`; a pointer parameter accepts nil), running out of the memory of the
call. A native must not change anything that it can't leave as it is before it raises.
`ASSERT` stays for the glue's own invariants (for example the accessors of the
properties, whose indices the compiler has already checked).

Legitimate absence (a lookup that finds nothing, a dead ref) is expressed as
`nil` and checked by the program, not as an error.

#### Summary of the error handling strategy

| Class of error | Example | Who is at fault | Mechanism | Result |
|---|---|---|---|---|
| **Engine or glue bug** | A broken binder invariant, an invalid VM state, a property accessor type mismatch in the glue | Engine programmer | `ASSERT()` / `BUG()` (offensive programming) | Abort with a C++ stack trace. Never handled. |
| **Script compile error** | Syntax error, unknown type, type mismatch, constant too large | Content (script author) | `Compile` returns an error with `file:line` | `C4Runtime` throws on load, the editor shows it. |
| **Verifier rejection** | Malformed bytecode | Compiler or assembler bug | `BUG()` | Abort. |
| **Variable initializer error** | `int bad = 1 / zero()` | Content | `VM::TryInitialize` returns the text, `C4Runtime` logs it and throws | Load fails with the trace, e.g. `c4_failing_init2.c4:2`. |
| **Script runtime error in the VM** | Division by zero, nil method call or field access, stack or recursion limit, arena exhausted, too many objects | Content | `VM::Fail` throws an internal `Failure`; `Call` catches it and returns false plus the text | The call stops. The VM stays reusable. The objects the call made are destroyed. |
| **Script error raised by a native** | Index out of range, nil passed by reference, value that doesn't fit the C++ narrow int | Content | The native calls `script::RaiseError(msg)` (`RuntimeError`); `CallNative` turns it into `Fail("<Native>: msg")` | Same as above. |
| **Binder checks** | Narrow-int range, nil for a `const T&` argument, arena exhaustion in `MakeOwned`/`StoreString` | Content | Done once in the binder, so every native gets them. A nil for any pointer or reference argument is a script error too, except for a `nullable_ptr` parameter. | Same as above. |
| **Glue validation** | `GetNode(i)`, `EntityList.Get(i)`, `Scene.GetEntity(i)` out of range | Content | `RaiseError` (these used to be `ASSERT`) | Same as above. |
| **Failed operation (valid request, content missing)** | `FindEntityByInstanceName` finds nothing, `SpawnEntity` of a class that is not in the content | Game content | The native returns `nil` (and the engine logs an `ERROR` where useful) | **Not an error.** The script ran correctly and decides what to do with the `nil`. Like `open()` of a missing file. |
| **Out of bounds** | `GetEntity(i)`, `GetNode(i)`, `EntityList.Get(i)` with a bad index | Content | Any indexed access has the contract that the index is valid, so `RaiseError`. There is nothing sensible to return. | Fault: the script halts with a trace. Never a nil or a clamped value. |
| **Cross-script call error** | A failure in an imported script | Content | `CALL_EXT` runs the target with `Call` and rethrows `Failure` | One trace across all scripts: `at fn (file:line)` per frame. |
| **Link error** | Import of a missing or non-exported function, signature mismatch, self import | Content | `LinkExternal` returns an error, `C4Runtime` fails the load | Load fails with the message. |
| **Fault at the top level** | Any script runtime error in a callback (`BeginPlay`/`Update`/`Tick`/...) | Content | `EntityScript::Call` logs two `ERROR` lines, then throws `std::runtime_error` (the `GameError` equivalent) | The script halts. The error with its trace goes up to the editor's play window or the main app, like a SIGSEGV. |
| **Direct host use** | Tests and benchmarks | Host | `VM::Call` / `Initialize` through a wrapper of the test or the benchmark | The wrapper fails the test (or aborts) on a script error. Not for the engine path. |

Rules behind the table:

1. **Engine and glue bugs** are never handled. They `ASSERT` or `BUG`.
2. **Nothing a script can cause may `ASSERT`.** The glue and binder must validate. This is stricter than the Lua integration.
3. **A script error is a C++ exception** inside the VM and natives. It is caught only at the `Call` boundary.
4. **The trace is built as the error unwinds.** One frame per function with the script name and line, following the call chain across scripts.
5. **The error is not swallowed.** It is logged and rethrown to the top level, where the game programmer sees it. The script halts.
6. **There is no rollback.** What the script did before the fault stays (variables, entity changes).

Known gaps:

- **A VM that has halted on a script error can only be destroyed** (decided 2026-12-17). Calling it
  again is not supported and the result is undefined: nothing stops it and nothing is promised, and
  the engine does not do it (the error goes to the top and the game stops). What must hold is that
  the VM and its state are safe to destroy after the fault, with everything the script allocated:
  the arena and the destructors of the objects it made, the strings, the script variables.

### Script lifecycle and per-instance state

Same model as the Lua runtime today:

- One script per entity class. The script runtime creates **one VM instance
  and one state per class**. During play every entity of that class is
  dispatched to the same script instance, with a different entity passed to
  each callback.
- Script-level variables are therefore **shared by all instances** of the class.
- Per-instance data lives in **entity variables** (`game::ScriptVar`) declared
  on the entity class in the editor: typed (string, int, float, vec2/3/4,
  color, bool, entity/node/material reference, optionally arrays), with
  `ReadOnly` (shared across instances) and `Private` flags. Each instance has
  its own mutable copy of the non-read-only ones.
- The language needs a **property** mechanism and syntax (`e.velocity`) for
  entity variables. Because the script is bound to one class, the compiler
  resolves each property at load time against that class's declared variables:
  unknown names and type mismatches are compile errors, writes to read-only
  variables are compile errors, and access compiles to a typed slot access
  instead of Lua's string-keyed lookup through C++.
- **Own class: static.** The first callback parameter is implicitly typed to
  the script's own entity class, so `e.velocity` is a typed, compile-time
  checked direct slot access.
- **Other entities: dynamic with inline caches.** Lookups return the generic
  `Entity` type. Property access on it, e.g. `float h = other.health`, is
  resolved at runtime; the expected type comes from the use site. The opcode
  carries the property name id and the expected type, plus a one-entry inline
  cache (class pointer + slot). On a hit it is a load, a compare and the slot
  access; on a miss it looks the name up in the class's property table, checks
  the type and refills the cache. A missing property or a type mismatch is a
  runtime error. Editor classes are NOT registered as types in the script type
  system (their names such as `Enemy/Demo` are not identifiers, and it would
  couple the type checker to editor content). Typed casts to specific classes
  may be added later as a purely additive feature.
- Mismatch rule (wrong type, missing property, write to a read-only variable):
  own class is a **compile error**; another entity is a **runtime error**,
  raised on an inline-cache miss only (a hit has already passed the check).
  There is no implicit conversion: `float v = e.count` with an int variable is
  an error. `ScriptVar` types map to script types directly (`Integer`->int, `Float`->float,
  `Boolean`->bool, `String`->string, `Vec2/3/4`->vec2/3/4; `Color` will map to the
  host defined color type).
  Array variables, and the entity/node/material reference types, still need a
  script-side mapping.
- Pointers stay thin (8 bytes). Per-class metadata is reached through the
  entity's class pointer, not carried in the pointer.
- Entity/node reference variables hold ids (not pointers), so they already
  follow the "look it up again" rule: reading one yields a nullable raw
  reference.
- Once dictionaries exist, scripts can also keep per-instance data in a
  `dict<id, ...>` held in script-level state.

### Value and reference semantics (decided 2026-12-17, reworked 2026-12-20)

This is the model that the whole binder is built on, so it comes first. Every C++ class that the host binds
(`Registry::BindClass<T>(name, Usage)`) is a type of the language in one or two forms, and the two forms behave
differently on purpose.

| | `Foo`, a **value** | `FooRef`, a **reference** |
|---|---|---|
| What it is | an object that the script owns: a copy of its own | a pointer to an object that lives somewhere else (the engine, or the VM that holds it for the script) |
| `Usage` | `Value` | `Ref` (a class can be `Ref | Value` and then has both) |
| Made by | `Foo(args)`, `Foo{ field = v }` or a native that returns it by value | never by a script, a native gives it (`Scene:FindEntityByInstanceName`) |
| Assignment, passing | **copied** (`Foo b = a`, `f(a)`): changing one never changes the other | the pointer is copied, both names are the same object |
| nil | never nil | can be nil, using a nil is a script error ("the object is nil") |
| Lives | in the memory of the call (an arena), or on the heap when a script variable keeps it | as long as the host or the VM keeps the object, see below |
| Script variable | yes (the VM keeps a copy that it owns) | yes (the VM keeps the object alive or clears the variable when the object dies) |

**The rule.** `Foo` is a value like an `int`, a `vec2` or a struct of the script: copying it gives an independent
object. `FooRef` is a reference like a pointer: copying it shares the object. Nothing else is needed to know whether a
change is seen by the others: it is when the type ends with `Ref`. (The language values, the structs and the arrays were
always values. The classes of the host got there on 2026-12-20: before that an arena object was shared by an assignment,
which was a mistake of the first implementation, see "Value classes" below.)

#### Value classes (`Usage::Value`)

- **Made by** the constructors that the host bound with `BindConstructor<T, Args...>()`. A class can have many, the
  types of the arguments select the overload exactly like the overloads of a method or a library function (an untyped
  number takes the type that the constructor wants, an ambiguous call is an error). `Foo(args)` calls the one that fits.
  `Foo{ field = value, ... }` and the bare `{ ... }` make an object with the constructor that has **no parameters** and then
  call the setter of each field in the written order, so a class that has only constructors with arguments cannot be
  written with braces (and the error says so).
- **Memory.** `Allocation::Arena`: the object is in the arena of the call, which is released (the destructors run, in
  the reverse order) when the next outermost call begins. A call can make at most 65536 objects that have destructors and
  the byte limit of the arena applies, otherwise it is a script error. A native that returns a class by value gets its object
  moved into the arena (`Scene:ListEntitiesByClassName` returns an `EntityList`).
- **Copying.** Assigning to a variable (`Foo b = a`, `b = a`) and passing to a function of the script (or an imported one)
  copies the object when the source is a variable. What a call, a constructor or an operator gives is a new object already and is
  not copied again. The copy is the C++ copy constructor, bound as the native `copy Foo` (made by `BindConstructor` for a class that can be
  copied, `BindCopy<T>()` for a class that the scripts do not construct, like `EntityList`). A class that cannot be copied
  cannot be assigned or passed, the compiler says "'Foo' cannot be copied". Natives get the object of the caller, by
  `const Foo&` or by value (a copy of the C++ side): the natives that take a non-const `Foo&` change the object of the
  caller, which is what the methods of a class do (`rect:Move(...)`).
- **Returning.** A function returns its own local without a copy (nothing else can see it), and a script variable
  that is returned is copied, so the caller never gets the object that the variable keeps.
- **Script variables.** A variable at the top level can hold a value (`Box saved = Box(1.0, 2.0)`, it needs a value). The object must
  outlive the call, so the VM keeps its own heap copy (the native `hold Foo`), owned by the same holder that
  owns the objects that a native returned as `std::unique_ptr`. The variable keeps the object from call to call, `saved.x = 1.0` and
  `saved:Method()` change that object, and a copy of it (`Box c = saved`, `f(saved)`, `return saved`) is independent. The holder is counted by
  `VM::KeepGlobalReferences` at the end of every outermost call and released when the variable is overwritten or the VM goes.
- **Fields and methods.** `BindField<&Getter, &Setter>("Foo.field")` are natives (`Foo.@get:field`), the compiler calls them, nothing is special in the
  VM. Methods work on the object itself (the variable's own object).
- **Text of an object** (2026-12-21): `BindOperator<&fn>(Operator::ToString)` gives a class its own `tostring(obj)`. The function takes the
  object (`const Foo&`, `Foo`, `const Foo*`; a class with `Usage::Value` or `Usage::Ref`) and returns a string (`std::string`, copied into the arena like any
  native's string). The compiler's `TextOf` looks for the overload that the operand fits (so a function for a base class works for the derived
  references) before it falls back to `Class 0xADDRESS`. For a reference the compiler emits a nil test, so the host function never gets nil and the text of nil
  stays `nil`. It is a compile time choice like every operator, nothing in the VM changed (a `CALL_NATIVE`). The function is the host's code, so
  a script error raised in it is reported as for any native. Not covered: the elements of a container print as the container does (type, address, count), and
  the structs of the script cannot hold host objects, so there is no nesting to handle.
- **Operators** (`BindOperator<&fn>(Operator::Add)`) are for the value classes: the binary `+ - * / % & |` and the unary minus, overloaded by the types of the
  operands (the first does not have to be the class: `float * Pt`). The comparisons are not bindable, the objects have no `==`.
- **Several values.** A method can return a `std::tuple<...>` (the elements are values of the language, enums or classes
  by value) and the script takes it apart in a declaration with the type of every variable: `bool ok, float mass = Physics:FindMass(node)`,
  `_` skips a value. A tuple is not a value of the language, it only exists as the right side of that declaration.

#### References (`Usage::Ref`)

A reference is a pointer to the object and a control that says how the object is kept. The script has one type for all of them,
`FooRef`, whatever C++ pointer the native used, and the binder decides from the C++ type of the result:

| The native returns | Who owns the object | In the script |
|---|---|---|
| `perma_ptr<T>` | the host, for as long as the scripts can run (`Scene`, the class library) | a plain pointer |
| `borrowed_ptr<T>` | the engine, it can die (`Entity`, `EntityNode`). The class has a predicate `bool(const T*)` ("is it gone") given with `BindClass<T, &Dead>` | a pointer that the VM clears **in bulk** (`VM::ClearDeadReferences`, the C4 runtime calls it in `EndLoop`), not at every use. A dead object that was not cleared yet is still a valid object. |
| `std::shared_ptr<T>` | shared, the VM holds a count | the VM keeps the object alive as long as a script variable refers to it |
| `std::unique_ptr<T>` | the VM, from now on | the same as shared, refcounted by the VM, deleted when the last variable lets it go |
| `scoped_ptr<T>` | the host for the call, it gives no way to tell when it is gone (`TextItem`) | a `Usage::Scoped` class: only in locals, parameters and results of functions. A script variable or an exported function result of it is a compile error. |

- A raw `T*` or `T&` result is a compile error of the C++ (a `static_assert`): it says nothing about how long the object lives.
- **Parameters.** `T*`, `nullable_ptr<T>` and `std::shared_ptr<T>` take a reference only, `const T&` and `T` take a value or a reference. A nil is a script
  error for all of them except `nullable_ptr<T>` (used in glue trampolines). A `shared_ptr<T>` parameter given a reference that is not shared is a script
  error. A `unique_ptr<T>` parameter is a `static_assert`, the VM owns the object.
- **Constness.** A class bound as `BindClass<const T>` is immutable: the binder stops (BUG) any native that could change it. A class that is not bound as const cannot be given
  const pointers.
- **Nil.** `nil` is a keyword. `==` and `~=` compare references (a pointer compare, `EQ_P`/`NE_P`), also against `nil`. nil can be assigned to
  a reference variable, never to a value. `NILCHECK` is emitted before a method call or a field access on a reference (not for the script's own object).
- **Ownership by the VM.** The slot of a reference is 16 bytes: the pointer and the control (`RefControl`, null for a perma pointer
  or nil). A control that owns the object is an `ObjectHolder`, counted: the arena of the call holds one count (so a native's result lives for the call),
  and `VM::KeepGlobalReferences` (at the end of every outermost call) adds a count for each script variable that refers to an object and releases the counts of the objects that no variable refers
  to any more. Containers and structs of references are not allowed yet (the sweep and the counts only know the script variables).
- **Host globals** (2026-12-17): `registry.BindGlobal<T>("Scene")` names a read-only reference that every script has by name (the name can be the name of its class:
  `Scene` is both the type and the object). The values are a table that the host owns and gives to the VMs with `VM::SetHostGlobals`; all the VMs of the runtime
  share one table. Reading is the single instruction `LOADH`; a global that the host has not set is `nil`. The C4 glue provides `Scene`, `Tilemap` and `Game`.

#### Class hierarchies (2026-12-20)

References can be related by inheritance: `registry.BindDerived<PushButton, Widget, &IsPushButton>("PushButton")` (the test is the host's: `bool(const Widget*)`).

- The host says what the **root** of the hierarchy is with `script::ClassRoot<PushButton>{ using Type = Widget; }`. The slot of every reference of the hierarchy
  holds the pointer to the root, and the natives convert it to their own class with a `static_cast` (so multiple inheritance works). A cast of a reference
  is a copy of the slot, the control (the ownership) is the same, so references to one object are equal.
- A derived class is used like its base: the same usage, constness and predicate. Its reference converts **implicitly** to the base (a variable, a parameter, `==`),
  and the methods and the fields of the base work on it.
- **Down cast:** `PushButtonRef b = widget as PushButton` (the class is written without `Ref`). The result is nil when the object is not of the class, or when the reference was
  nil. A cast to a class that is not below the class of the reference is a compile error. `as` binds tighter than the unary operators and looser than the
  postfix ones, so the result needs parentheses to be used: `(widget as PushButton):SetText('x')`. The cast is the hidden native `as PushButton`.

#### The kind of a class, in the binder

`BindClass<T>("Name", Usage::Value)`, `BindClass<T>("Name", Usage::Ref)`, `BindClass<T, &Dead>("Name", Usage::Ref)`, `BindClass<T>("Name", Usage::Ref | Usage::Scoped)`,
`BindClass<const T>(...)`. A class must be bound before its methods and fields. Class names are reserved: a function or a variable cannot have the name of a type.
(Enums are bound with `BindEnum<E>("Name")`, a class can have enums, `"Entity.Flags"`.)

- **Loops over objects** `for Entity e in list do ... end` work over any object that has the methods `Count()` (an unsigned) and `Get(index)` (an unsigned index, 0 based).
  The count is asked once, so an empty list has no iterations; the loop variable is read only; `break` works. A nil list is the nil runtime error. `in` is a keyword.
- **The engine's value classes in the glue:** `EntityArgs` (fields `name`, `position`, `scale`, `rotation`, `delay`, `render_layer`, `async_spawn`, `enable_logging`, methods `SetVarInt/Float/Bool/String/Vec2`)
  and `GameEvent` (fields `from`, `to`, `message`, methods `SetInt/Float/Bool/String/Vec2`), the lists (`EntityList`), and the geometry and the color of `engine/c4_base.cpp`
  (`FPoint`, `FSize`, `FRect`, `Color4f`). The real C++ structs are used. `SpawnEntity` and `PostEvent` copy what they need.

### Engine object references: the lifetime of the entities

`Entity` and `EntityNode` are `borrowed_ptr` classes: the engine owns them and they die. This is what the sweep of the dead references relies on. (The older design had a ref table with
`Get()`: it is gone, `EntityRef` is a pointer that the VM clears.)

#### Lifetime (verified against `game/scene.cpp`, `engine/engine.cpp`)

Per iteration the order is:

1. `Scene::BeginLoop`: sets `Killed` on entities in the kill set (propagated
   to children through the render tree).
2. Runtime `BeginLoop`.
3. `Scene::Update`, runtime `Update`: scripts run and can observe `Killed`
   entities (to react to their death).
4. Runtime `EndLoop`, which **clears the references** (`VM::ClearDeadReferences`): every script variable that refers to an entity that
   has `Killed` set is made nil. No user code runs here.
5. `Scene::EndLoop`: deletes `Killed` entities.

An entity dies like this: `Die()` sets `WantsToDie` in iteration N, the scene
moves it to the kill set in `EndLoop(N)`, `Killed` is set in `BeginLoop(N+1)`,
it is visible as killed to scripts during iteration N+1, the clearing makes the variables nil
and the scene deletes it at the end of N+1. A script sees a dying entity for
exactly one iteration and then `nil`.

Consequences:
- A reference to an entity that is `Killed` is still a valid object. Scripts check
  `HasBeenKilled()` if they want to treat it as gone.
- Any pointer obtained during a callback is valid until the end of that
  callback (and in fact the iteration), because deletion only happens in
  `Scene::EndLoop`.

**HARD CONSTRAINT.** The clearing must test exactly the same predicate that
`Scene::EndLoop` uses to decide an entity is deleted (the `Killed` flag, via
`HasBeenKilled()`). If the two ever diverge, a reference dangles and nothing reports
it. The predicate of the class (`BindClass<Entity, &EntityHasBeenKilled>`) is that one: share it and keep both sides in step whenever either changes.

Also: the scripts (and so the references) of the runtime are thrown away when the play ends (`C4Runtime::EndPlay`).

### Cross-script calls (`import` / `export`)

Implemented 2026-12-17. `include('x')` pulls the source of `x` into this script
(static, the state is duplicated per includer). `import('Class') as Alias`
says that this script calls the exported functions of the script of that entity
class, which runs in its own VM with its own state, and
`export function Heal(Entity e, int amount)` marks a function that the other
scripts can call. The call is `Alias.Heal(e, 5)`. The alias can be left out when the
class name is a name that can be written in a script (`import('Bar')` is `Bar`);
a name like `Bullet/Player` needs `as Bullet`. Only the functions of the
script itself are exported (not the ones of an included script) and not
the callbacks of the engine.

- **Compile time** needs only the exported signatures of the other script, got by
  parsing its source (the host gives it with `CompileOptions::import_loader`;
  declarations only, nothing is compiled), so scripts that import each other
  compile fine. The imported function becomes an entry of `Program::externals`
  (one for every function that is called, not for every call) and a call is the
  instruction `CALL_EXT`.
- **Types:** the parameters and the return value are the types of the host,
  never `Self` (the script's own object is only known in the script itself).
  Value objects (arena) can be passed in but not returned, strings are
  copied into the caller's arena on return. The class of the objects is part of
  the signature.
- **Linking** is done by the host after the VMs have been loaded:
  `VM::LinkExternal(index, other_vm, &error)` checks that the function exists, is
  exported, and has the signature that this script was compiled against, so a
  changed script is an error at load and not a corrupt call. A script cannot import
  itself. `C4Runtime` loads the scripts of the imported classes on demand
  and links them; a script is registered before it is linked so scripts that
  import each other work. A failed load drops all the loaded scripts.
- **Initialization:** the variables of a script are initialized after its imports have
  been linked. An initializer cannot call an imported function (compile error);
  of two scripts that import each other the one that was loaded first
  is initialized first.
- **Running:** a call into a VM that is already running (A calls B calls A) is
  a runtime error. The call stack of an error shows the frames of the whole
  chain of scripts. Calling an import that is not linked is a runtime error.
  (The VM could be made re-entrant later: the nested frame would start above the
  current stack top and the arena would be reset only for the outermost call.)

## Settled details (formerly open)

- **Dictionary:** typed `dict<K,V>` with insertion-ordered iteration. It comes
  after arrays and structs. No dynamic `any` values.
- **ScriptVar storage:** the prototype reads through the existing variant. Flat
  per-instance storage is revisited later as an optimisation. Variable types
  with no script equivalent yet (`unsigned`, matrices, anything unmapped) cause
  a compile or runtime error when a script uses them.
- **Numeric strictness:** no implicit int-to-float conversion. `/` follows the
  operand types (integer division on ints); there is no `//`.
- **Syntax:** return type goes after the parameter list
  (`function f(...) : float`). Method calls keep the `obj:Method()` form.
- **Ref table slots:** indices are reused with a generation counter, so a stale
  `EntityRef` resolves to `nil` and short-lived entities (bullets) are safe.
- **Ref naming and scope:** `EntityRef`; entities only for now. Nodes resolve
  through their entity.
- **Slot layout:** 16-byte slots for vec2/3/4. A matrix is N
  consecutive slots, one per column (see "Matrices" below).
- **Known entities:** resolve once through an `EntityRef` per callback and use
  the raw pointer for the rest of it. Id-based lookups are added to the API.

- **Strings and natives:** string arguments are passed to natives as a
  pointer plus length into the interned script string (no copy, no ownership
  transfer). Strings returned by natives are interned on return, which costs a
  hash, so hot natives should avoid returning strings.
- **Sharing code:** `include('common')` is resolved statically at compile time
  (it was `require` until 2026-12-17; `import` now means something else, see
  "Cross-script calls").
  The module is compiled into every script that includes it, so if entity types
  `Foo` and `Bar` both include `common`, the code and its state are duplicated
  into both script environments. Module state is therefore **private to each
  importing environment** and is not shared between them; data that must be
  shared goes through engine state (`State`). Module-level initializers run in
  the importing environment when it loads. Import cycles are not allowed.
- **Engine globals:** `Scene`, `Game`, `Audio`, `State` and flags such as
  `PreviewMode` are predeclared globals with fixed types, bound through the same
  native registry as everything else. They are set once and are immutable:
  they cannot be reassigned or shadowed.
- **Line info:** each instruction maps to a source line through a side table
  next to the bytecode, so there is no per-instruction cost, and stack traces
  can name the script line.

## Open decisions

### Lambdas and higher order functions for the containers (tentative plan, 2026-12-19)

**Status: a plan, nothing is implemented, and the decision to do it is not final.** It reopens the old decision that closures, lambdas and function references are out of scope. The reason is the containers:
sorting and searching a `vector` needs a comparator or a predicate, and a loop written by hand for every sort is poor. The plan keeps what is needed for that and leaves the expensive parts of closures out.

**The idea: non-escaping lambdas.** A comparator or a predicate is passed to one algorithm, used and dropped, it is never stored. So:

```
v:Sort(function(Particle a, Particle b) : bool return a.life < b.life end)
int i = v:FindIf(function(Particle p) : bool return p.id == target end)          -- the index, -1 if there is none
unsigned at = v:PartitionPoint(function(Particle p) : bool return p.key < wanted end)   -- binary search
v:RemoveIf(function(Particle p) : bool return p.life <= 0.0 end)
```

- **Where a lambda can be written:** only as the argument of a method of a container that takes one. It cannot be stored in a variable, returned or passed to a function of the script, so there are no
  function typed values (no `function<bool(int)>` in the language) and no closure objects at run time.
- **A named function** can be given where a lambda can (`v:Sort(ByLife)`), it is a lambda that captures nothing.
- **Captures** are the variables of the enclosing function that the lambda reads, taken **by value** (a copy when the call is made). The lambda cannot assign to a captured variable, that is a compile error
  with a message that says so: a comparator or a predicate has no use for it. A container is a pointer inside, so a captured vector or dict is the same container.
- **Compilation:** the lambda becomes a hidden function that has the captured values as leading parameters. For every lambda the compiler also makes a hidden **adapter** that gets the addresses of the elements,
  loads them with the typed loads and calls the lambda. The intrinsic that runs the algorithm is type erased, it only knows addresses and the adapter.
- **The algorithms are C++ intrinsics** (`intrinsic.cpp`), not bytecode: a sort that moves the bytes of the elements keeps the ownership of the strings in them (a bytecode sort would copy a string at every
  swap). A stable merge sort (the order of equal elements is kept, so the result is the same on every platform), `FindIf`, `PartitionPoint` (the first element for which the predicate is false, the elements
  must be partitioned: this is the binary search), `RemoveIf`, and maybe `Any`, `All` and `CountIf`.
- **The VM calls a function of the script from an intrinsic (re-entrancy).** This is the real work. Before an intrinsic is called the VM keeps the top of the stack and the frame in members, and the intrinsic asks for
  a nested `Run` above them. The arena and the graveyard are not touched, the stack and frame limits are the same, a script error is the exception that it is now and goes out through the intrinsic (which
  must be exception safe: temporary buffers in `std::vector`) to the `Call` of the host.
- **A callback that changes the container** (a captured vector that the lambda adds to) would move the buffer under the algorithm. The intrinsic compares the version stamp of the container after every callback
  and raises a script error: "the vector was changed while it is sorted".
- **What it costs:** the parser (a lambda expression), the compiler (the analysis of the captures, the hidden functions and adapters, the error for the assignment to a captured variable: the largest part),
  the nested call in the VM, the intrinsics, the guide and the tests (also with the sanitizers: the callbacks are the first place where the VM is entered from C++ code that holds containers).

**Not in the plan** (and what would be needed, if it is ever wanted):
- Function typed variables and parameters, so that the script can write its own higher order function (`Apply(v, f)`): named function references, a function index with a signature check, and an indirect call.
- Closures that live longer than the call that made them (stored in a variable, returned): an environment on the heap, and a rule for the arena (a captured string or container must not outlive the call). Capture by
  reference and a lambda that changes what it captured need registers that can be shared, which the register machine does not have.
- Generic functions for the types of the elements: the lambda is typed to the element, and the methods of the containers are known to the compiler.

**Alternative that was considered:** no lambdas, only named functions and an extra argument for the context (`v:FindIf(Matches, target)`). Simpler, but clumsy and it does not scale to more than one captured value.

Open questions: the exact list of the methods (`Sort`, `FindIf`, `PartitionPoint`, `RemoveIf`, `Any`, `All`, `CountIf`), whether `Sort` takes a "less" function or a three way compare, `FindIf` returning
`-1` (an `int`) and not an `unsigned`, and the same methods for the `dict` (`RemoveIf` on the entries, a loop for the rest).


### Removing a key from a dict is O(n) (known, 2026-12-19, for later if needed)

`DictRemove` moves the entries after the removed one down, so that the entries stay dense and in the order of adding, and then makes the hash table again (`DictRemoveAt` in `dict.h`, every key is hashed again).
It costs time proportional to the number of entries, also when the last entry is removed. Lookup, insert and update are O(1). It is not a problem for the small dicts that scripts have, it becomes one
for a big dict that has a lot of removals (removing all of the n keys of a dict is O(n²), about 10^8 hashes for 10 000 entries, and the hash of a string key is the length of the key).

The fix, if it is ever needed, is what the compact dicts do:
- **Tombstones.** A removal marks the entry as dead and puts a "deleted" marker in its slot of the table: O(1). The loop and `DICT_ENTRY` skip the dead entries, the order of the live ones is the same.
- **Count.** The dict needs a live count next to the number of the entries (`Count()` and the version check use the live one, the loop goes through all of the entries).
- **Compaction.** When the dead entries are more than half, or when the buffer has to grow anyway, the entries are written again without them and the table is made again, once. That is O(n) but it is paid by many removals.
- **Strings.** An owning dict retires the strings of a removed entry at the removal (as now), so the dead entries hold nothing.
- A cheaper first step, if only the last entry is a problem: removing the last entry needs no moving, and clearing its own slot of the table (the probe chain has to stay whole, so it needs the marker too).

Not done because nothing needs it yet and the simple version is easy to see to be right.


### The graveyard of the persistent strings has no limit unless the host sets one (found 2026-12-18)

A string that a script stores in a script variable (`STOREG_S`) is copied to a block that the VM owns
(`mGlobalStrings`). When the variable is assigned again the old block is not freed, it is moved to
`mGraveyard`, because a register of the same call can still hold a pointer to it (`string a = s ... s = 'x' ...
use a`). The graveyard is emptied when the next call from the host begins (`Call`, and `Load` and
`TryInitialize`). The blocks stay at their address until then.

The problem: nothing bounds the graveyard. The arena has a limit (4 MB by default) and a script that makes too much
gets "the script used too much memory for strings", but the graveyard blocks are not counted against it. A loop
that stores a string that doesn't come from the arena adds a block to the graveyard on every iteration:

```
for int i = 0, 10000000 do
    name = 'hello'     -- a literal. It uses no arena memory, STOREG_S still copies it
end
```

By reading the code, this keeps 10 million small blocks until the call ends. (`s = s .. 'x'` is bounded because
each concatenation also takes arena space and hits the arena limit first.) This is not measured yet. It is the kind
of mistake that scripts are allowed to make (see "Runtime errors"): the result must be a script error, not the
host running out of memory.

**Status (2026-12-18):** the mechanism is in: the blocks come from the `Allocator` (see "The allocator" at the end) with the tag
`Persistent`, they are counted while they live, and a limit on that tag makes the loop above a script error ("the script used too
much memory for the strings of its variables", tested). The limit is off by default and nothing sets it yet: the host
(the engine) still has to choose a number and call `Allocator::SetLimit(Allocator::Tag::Persistent, bytes)` at the start. Until
then the problem stays as it was. (The graveyard vector itself, 24 bytes for each block, is not counted.)

The other options that were considered:
- Hand the old block to the arena's finalizer list, which has a cap (`kMaxFinalizers`), so the existing limit bounds it.
- Free the old block at once when it can be shown that no register holds it. This is not decidable in general,
  and an approximation (a stored string that was never read since the last store) is complicated.

Related, for the containers (list, dict) that are planned: they would be stored by copying into memory that the VM
owns, the same way. They need the same budget, and the same rule for the replaced copy. (The design of the containers is not written down yet.)

## Prototype status (2026-12-15)

Built: `ScriptLib` (static library, `script/`): 16-byte `Slot`, the X-macro
opcode table (about 100 typed opcodes), program format, bytecode verifier,
assembler, disassembler, the VM (computed goto with a portable switch
fallback) and the template based native binder (`Registry::BindMethod<&Class::Method>`).
Tests: `unit_test_script` (in ctest). It also passes under ASAN+UBSAN with
both dispatch variants, and deliberately broken VMs are caught by the tests
(mutation checked). Benchmark: `bench_script` (build with `make bench_script`).

Compiler (first slice): lexer, syntax tree, parser and a single pass type
checker and code generator (`compiler.h`: `script::Compile`), with tests
(`unit_test_script_parser`, `unit_test_script_compiler`). `script/examples/*.c4`
show the language; the tests compile and run them. The compiler stops at the
first error and reports `line:column: message` (with the script name for
errors in an included script). Every program it makes is verified, so a
compiler bug is a BUG abort and never a bad program in the VM.

How the code is generated: locals live in fixed registers, temporaries come
from the top of the frame, and calls build their arguments in a register
window at the top of the frame, which becomes the callee's frame. Constant
expressions are folded (also vector constructors with constant arguments),
conditions become the fused compare-and-branch instructions (with the right
NaN behaviour for floats) and `and`, `or` and `not` become jumps. Small int
constants use `ADDI_I`.

Supported in this slice: bool, int, unsigned, float, vec2, vec3, vec4;
functions with typed parameters and return values (any order, recursion);
if/elseif/else, while, for (int and float counters, constant step), break,
return; script variables (stored in the VM, initialized by a hidden function
that `VM::Initialize` runs, `include`d scripts first); the `math.*`
functions that are instructions; `v.x` reads and writes; native functions and
methods (`node:GetX()`), class types in parameters and locals; `include`.

(This is the status of the first slice. Arrays, structs, enums, dictionaries and references
were built later, see below. Still not built: a host defined color type as an entity property,
dynamic property access to other entities, editor support.)

### Engine integration (first slice)

The runtime and the glue are in `engine/`, they are built into `EngineLib`
(which links `ScriptLib`):
- `c4_game_runtime.h/.cpp`: `engine::C4Runtime`, a `GameRuntime` for the entity
  class scripts. It compiles the script of an entity class when it is needed,
  one VM per class, and calls `BeginPlay`, `EndPlay`, `Update`, `Tick` and
  `PostUpdate` with the same flags and timing as the Lua runtime. A script is
  a C4 script when its file name ends in `.c4`. Compile errors are thrown as
  `std::runtime_error` with the file and position, like the Lua errors.
- `c4_glue.h/.cpp`: binds the game's API (`Entity`, `EntityNode`, `Scene`,
  `Tilemap`; so far a small set of methods) and describes an entity class to
  the compiler.
- Tests: `unit_test_c4` (a real `Scene`, entity classes with script variables,
  the runtime, and `vehicle.c4` against a C++ reference) and the
  `unit_test_compile_self_properties` group of `unit_test_script_compiler`.

Entity properties (the script variables of the entity class):
- In an entity script the first parameter of a callback is the entity that the
  script runs for. It is declared as `Entity` and its type is the script's own
  class, whose properties the compiler knows (from `SelfDesc`). In the other
  functions of the script the same type is written `Self`. `Self` can be used
  where `Entity` is expected but not the other way around, because the other
  entities have properties that are not known.
- The callbacks must be declared as the engine calls them,
  `Update(Entity e, float game_time, float dt)`, otherwise it's a compile error.
- `e.velocity` reads, `e.velocity = v` writes, `e.velocity.x = 1.0` writes a
  component (the vector is read, changed and written back, also for `+=`), and
  `e.items[2]` / `e.items[i] = v` / `e.points[1].x = 1.0` access the elements of an array. The
  compiler checks the name, the type, read-only, and that a property is used as an array only when it is one.
- The properties are the host's classes (`script/property.h`): `ValueProperty<Self, T>` and
  `ValueArrayProperty<Self, T>` (the reference versions with `borrowed_ptr<T>` and `nullable_ptr<T>` are not built yet).
  The host derives from them and implements `T Read(const Self*[, uint32_t index])` and
  `void Write(Self*, const T&[, uint32_t index])`. `SelfDesc::properties` holds them as `shared_ptr<Property>`.
  The type is the template parameter: a type of the language or a class that is bound as a value class (`Color4f`).
  An array has a fixed size that the host tells in the constructor and that the compiler bakes into the script: a
  constant index is checked at compile time, any other index by the property class before the host's `Read`/`Write`
  is called (the host always gets a valid index). A write to a read-only property is a compile error.
- The code is `CALL_PROP a, property*2+write, c`. The program keeps the properties it uses (`Program::properties`) so
  they outlive the description. `VM::CallProperty` turns a `RaiseError` of the host into a script error that names the
  property.
- The host's `Read`/`Write` have to check that the data is still what the property was made for and raise a script
  error if not (the editor can change the class while a game is previewed). `engine/c4_glue.cpp` does this for every
  access (the variable exists, has the type, the array size, is not read-only). A script variable that has no equivalent
  in the language (entity references, material references) is declared in `SelfDesc::unsupported`: using it is a compile
  error that says what the type is.

Connected to the engine (commit `08e59d31`, "first POC C4 engine integration"):
- `config/config.h` has `ENGINE_ENABLE_C4_SCRIPTING`. With it `engine/engine.cpp` owns an `engine::C4Runtime`
  (`mC4Runtime`, script path `c4`) next to the Lua and C++ runtimes. It gets the same setup calls
  (physics, state store, audio, data loader, editing and preview mode, surface size) and takes part in
  `BeginPlay`/`EndPlay`, `BeginLoop`/`EndLoop`, `Tick`, `Update`, `PostUpdate`, `GetNextAction`,
  the content class updates, `LoadGame`/`StartGame`/`StopGame`/`SaveGame`, the debug draw queue and the audio events.
  `GameRuntime` has a `c4_rt` slot next to `lua_rt` and `cpp_rt`.
- The glue binds the engine API (see `engine/C4_API_NOTES.md`: 248 functions of 28 classes, the overloads, the enums, the
  globals `Scene`, `Tilemap`, `Game`, `Physics`, `Audio`, `State`), and the references follow the model of
  "Value and reference semantics" (borrowed `Entity`/`EntityNode`, cleared in `EndLoop`).

Not done yet, in this order of importance:
- The callbacks for events, input, UI actions and collisions: the engine calls them on `mC4Runtime`
  (`OnKeyDown`, `OnUIAction`, `OnAudioEvent`, ...) but `C4Runtime` only implements the lifecycle callbacks listed above.
- The functions that the Lua API has and that need more than a `BindMethod` (lists of objects, tuples, owned
  objects): listed in `engine/C4_API_NOTES.md`.
- The editor does not know the script type (a `.c4` resource, a script editor, the type check of the
  script's own types) and `LuaRuntime::GetTypeEnv` has not been checked against `.c4` scripts.
  Intentional until the switch from Lua is made in one step (see the migration plan).
- A property access finds the variable by its name (`Entity::FindScriptVarByName`)
  so it's as slow as in Lua. A packaged game never changes its classes, its property classes could keep a
  direct reference and skip the checks that the design mode needs.
- Properties of other entities: the compiler and the binder are done (see "Properties by name"), the glue for
  `game::Entity` is not.
- The engine sets no allocator limits yet.

#### Properties by name: other objects (decided and built 2026-12-22)

The properties of the script's own entity are known when the script is compiled (above). The properties of any other
object, for example the script variables of another entity (`other.health`), are not: the class is only known at the
run time. Their access is by name, the host implements it with two functions, a reader and a writer, for each type that
the properties can have:

```cpp
T    Read (const Self*, std::string_view name, uint32_t index);
void Write(Self*,       std::string_view name, uint32_t index, const T& value);
registry.BindPropertyRead<&Read>();
registry.BindPropertyWrite<&Write>();
```

- `T` is a type of the language or a class that the host has bound (the class must be bound before the accessors that
  use it, the binder asserts). A reference type is returned as `borrowed_ptr<T>` and written as `nullable_ptr<T>`
  (`other.target = nil`), a value type as `T` and `const T&`. The host chooses, because a class can be bound as both.
- A class can have one reader and one writer for each type. The functions are natives (`Class.@read:N`,
  `Class.@write:N`) so there is no new opcode and no new VM code: the compiler emits `CALL_NATIVE` with the object, the
  name (a string constant of the program), the index (0 when the property is not an array) and for a write the value.
- The accessors are found through the class hierarchy (`Registry::FindPropertyRead/Write`, `PropertyList`).
- Script syntax: `float h = other.health`, `other.health = 2.5`, `float v = other.items[i]`, `other.items[i] = v`.
  A name that the class has as a field (`BindField`) is the field. The object can be a local or a script variable; a
  read can be any object expression, `a[i]` element access and writes need a variable.
- The compiler knows neither the names, nor the sizes of arrays, nor the read-only state. The accessor checks all of
  this and raises a script error (`RaiseError`) when the property does not exist, has another type, the index is out of
  range or the property is read-only. (Same as the self properties in the design mode, and as slow: a lookup by name per
  access, which is what Lua does too. The compiler passes the name as a program constant so nothing is allocated.)
- The type of a read has to come from the context, the compiler does not know it:
  - a variable with a type (`float h = other.health`), the type of a function result (`return other.health`) and a
    typed assignment target give it;
  - a class that has only one reader needs no context;
  - otherwise it is a compile error ("the type of the property 'health' is not known here"). This includes
    `other.health += 1.0`, `1.0 + other.health` and an argument of a call.
  - the type of a write is the type of the value. A number without a type is written as `float` or `double`
    (decimal) or `int` or `unsigned` (integer), whichever the class has, and `nil` as the single reference type.
- Not supported: `other.pos.x` (read the vector into a variable), `+=` and the other compound assignments (see above),
  properties of other objects as arrays of unknown size (there is no count).
- Open: the type of a read in operands and arguments. Options are to take the type of the other operand (cheap, does
  not cover arguments) or an explicit form (`other.health:Float()`).
- The glue for `game::Entity` and the scene variables is not written yet; the self properties stay as they are.

The self properties keep their own mechanism (`CALL_PROP`) because the compiler knows their type: the type is checked
at compile time and the host does not need the name.

Decisions made while building it:
- No implicit conversions between variables. (Literals are about to adapt to
  the type that the context wants, see "Numbers" below. Until that is built
  `vec2(1, 2)`, `float x = 1` and `GetNode(0)` for an unsigned parameter need
  `1.0`, `float(1)` or `0u`.)
- A variable without a value is zero (an engine object variable needs a value).
- Redeclaring a name in the same block is an error. A new block, a parameter
  or a local can hide a script variable or an outer local.
- The loop counter of a for loop is the loop variable itself, it cannot be
  assigned to. The last value is evaluated once. The step must be a constant
  (so the direction of the loop is known). A loop does not protect against
  the counter overflowing when the last value is the largest int.
- `%` on floats is `fmod`. `/` on ints truncates. Integer arithmetic wraps
  around. `math.floor` returns a float.
- The names of the libraries that the host has bound (`math`, ...) cannot be used as names.
- A script variable cannot hold an engine object.

Quality of the generated code (see the measurements): the entity update
compiles to exactly as many instructions as the hand assembled version.
In loops it is 12-18% slower because constants are loaded where they are used
instead of once before the loop. Hoisting them (and inverting loops so that a
loop has one branch per iteration) are optimizations for later.

How it was tested: unit tests for every feature and about 100 error messages
with their positions; 1500 random programs (arithmetic, comparisons with NaN,
conditions, loops, calls) run through the compiler and the VM and compared
with a C++ evaluator; ASAN+UBSAN; 200k mutated scripts through the compiler
(no crash, no invalid program); and mutation testing of the code generator
(14 of 15 deliberate bugs caught, the 15th is equivalent).

### Indices

All indices are 0-based, like in C++, so an index maps straight to the engine's
own indexing (`Entity.GetNode(0)` is the first node). This is a deliberate
difference from Lua, which is 1-based. It applies to everything that is indexed
later: arrays, lists, string positions and the `for` loops that walk them. An
index is an `unsigned` (the C++ `size_t`), so the loop over a list is
`for unsigned i = 0, n - 1`, and the count is a separate `unsigned`. (Watch the
empty list: `n - 1` is a huge number when `n` is 0. The containers will get an
iteration form that doesn't have this problem.)

### Numbers

The language has two integer types, `int` and `unsigned`, both 32 bits, and
`float`. Decisions (2026-12-16):
- No other integer types. `bool` is not an integer.
- The C++ API is bound with its own types, they are not turned into int just
  because that is convenient. An index or a count that is `size_t` in C++ is
  an `unsigned` in the script (`Entity.GetNode(unsigned)`).
- The binder maps C++ integers by signedness: the signed ones (int8 ... int64,
  short, long, long long) are `int`, the unsigned ones (uint8 ... uint64,
  size_t, ...) are `unsigned`. The script's 32 bit value goes to a wider C++
  integer without loss. A C++ value that doesn't fit in 32 bits, or a script's
  value that doesn't fit in a narrower C++ integer, is an `ASSERT` (a
  programming error, like the other contract violations of a native).
- `ScriptVar` has no unsigned (and no double) yet, so the entity properties are
  `int` and `float`. Adding the types is a change to the existing game code and
  is postponed.

DONE (2026-12-16):
1. Literals adapt to the type that the context wants. A number that is written
   in the program has no type until it is used: an integer is an `int` or an
   `unsigned` (if it fits), a float is a `float` or a `double`. Variables never
   convert. An integer literal never becomes a float (the error says
   `float(...)`). The adaptation points are: assignment/initializer, argument,
   return, for-loop step, an operand of a binary operator (the other operand
   decides), arguments of the intrinsics and of the vector constructors. When
   nothing decides (`tostring(5)`) an integer is an `int`, or an `unsigned`
   if it's too large for that, and a float is a `float`.
   Constant expressions are exact: they are computed in 64 bit integers and in
   doubles, and the result is converted once, so `2147483647 + 1` is the
   unsigned 2147483648 where an unsigned is wanted, and an error ("does not fit
   in an int") where an int is wanted. Overflow of the exact computation and
   division by zero are compile errors. The literals can be as large as
   4294967295 (`0xFFFFFFFF` too). `math.pi` is an untyped float.
   `int(x)`, `float(x)`, `unsigned(x)` and `double(x)` make a typed value.
2. `double`, a scalar only (the vectors stay float like in the engine). It
   mirrors the float instructions (arithmetic, comparisons, the fused
   compare-and-branch, math functions, `for` loops, conversions `F2D D2F I2D
   U2D D2I`). The time parameters of the callbacks are double like in the
   other runtimes: `Update(Entity, double game_time, double dt)`.
   A float loses the milliseconds after about 10 hours of game time.
3. Strings. `string` is an immutable (data, size) value: not null terminated,
   the empty string is the null string. Literals live in the program
   (`Program::strings`, so a `Program` can't be copied, only moved). `..`
   concatenates (right associative, between the additive operators and the
   comparisons, as in Lua), `==`, `~=`, `<`, `<=`, `>`, `>=` compare the bytes,
   `s:len()` is an `unsigned`, `tostring(x)` for int, unsigned, float, double,
   bool (a real number always has a `.` or an exponent: `5.0`, `0.1`, `1e+20`;
   the shortest text that reads back as the same number). A number is never
   turned into a string implicitly. Constant strings are folded.
   Memory: the VM has a per-call arena (a bump allocator, limit 4 MB, chunked).
   Everything that a script makes during a call (concatenations, `tostring`,
   the strings that the natives return) is in it and the arena is reset when
   the next outermost `VM::Call` begins, so a string must not be kept from one
   call to the next by the C++ side. The strings that are stored in the script's
   variables are copied to memory that stays (`STOREG_S`, the old copy is kept
   until the next call in case it is still read). The entity string properties
   are copied by the `ScriptVar` setter. There is no garbage collector and
   no allocation per string. Natives receive the arena as the 3rd argument and
   the binder copies the returned `std::string`/`std::string_view` to it
   (return a string by value from a binding wrapper, never a reference to
   something that can be a temporary).
   Not done: strings in containers (a store must copy then), `string.format`,
   `sub`, `find` and the other library functions, a script `string` property in
   the editor UI beyond what `ScriptVar` already has.

4. Unsigned completed (2026-12-16): `math.min`/`math.max` (`MIN_U`, `MAX_U`),
   `math.abs` (the identity), fused unsigned compare-and-branch (`JLT_U`,
   `JLE_U`, used by conditions and loops), `for unsigned` (the step is a
   positive constant, there is no negative unsigned). Integer `for` loops no
   longer wrap around at the end of the type's range: before the counter is
   incremented the loop ends if the distance to the limit is smaller than the
   step (`for unsigned i = 0, 4294967295` and `for int i = 1, 2147483647` end).

5. Bitwise operators (2026-12-18), spelled as in Lua: `&`, `|`, `~` (xor between two
   values, not in front of one; `~=` is still not equal), `<<`, `>>`. Decisions:
   - `&`, `|`, `~` work on `int` and `unsigned` (both operands of the same type), the 32 bits
     are the same so the VM has one instruction for both (`BAND`, `BOR`, `BXOR`, `BNOT`).
     The entity variables are ints, so flags in a property need no conversion.
   - The shifts are for the `unsigned` only and so is the count (`SHL_U`, `SHR_U`). That is
     the simplification: no arithmetic versus logical `>>` (they fill with zeros, as Lua's
     do), no negative count (it cannot be written), and no signed shift instructions. An
     `int` that needs a shift is converted with `unsigned(x)`. A count of 32 or more gives 0
     (in C++ it is undefined behaviour, here it is defined). Adding the signed shifts later
     would be purely additive.
   - The precedence is the one of Lua: `or`, `and`, comparisons, `|`, `~`, `&`, shifts, `..`,
     `+ -`, `* / %`, unary, so `flags & 4 ~= 0` means `(flags & 4) ~= 0` (C has this the other
     way around). The parser has a function for each level.
   - Constants are folded. A number without a type is folded exactly; a negative one cannot
     be shifted. `~0` is `-1` (an int), `~0u` is the unsigned with all the bits.
   - Not done: the compound assignments (`&=`, `|=`, `<<=`): `~=` is taken and the others
     were not needed.

### Libraries

Implemented 2026-12-17. A library is a group of functions that a script calls with the
name of the library, `math.max(a, b)`. The libraries are not a part of the compiler: the
host binds them to the `Registry` with the same kind of calls as everything else, and a script
can only use the libraries that the host has bound (without `BindMathLibrary` there is no
`math`, and the script can use the name for its own).

- **Binder:** `registry.BindFunction<&Fn>("physics", "Raycast")` binds a free C++ function (the
  parameter and result types are the C++ types, with the same checks as any native) and
  `registry.BindConstant("physics", "gravity", 9.81)` a number (a number without a type in the
  script, it becomes a float or a double where it's used). The same name can be bound many times
  with different parameter types (overloads) and the host can add to a library that
  someone else made (a function in `math`). The name of a library cannot be the name of a class
  or of a global object, and a script cannot use it as a name for a variable, function, parameter or import.
- **Overloads:** the call is resolved when the script is compiled: the overload that all the
  arguments fit. A number written in the program that has no type yet fits the types it can be
  and fits best the one it is when nothing decides (an integer is an `int`, a float is a `float`), so
  `math.max(1, 2)` is the ints and `math.max(x, 0.0)` is the type of `x`. When nothing fits the error
  names the first argument that has a type and what it expects of the others; when more than one overload
  fits equally (a `nil` for two object types) the call is ambiguous and an error.
- **No overloading in scripts** (decided 2026-12-17): overloads are a feature of the native interface
  only (host libraries and natives). A script cannot declare two functions with the same name, it is
  a compile error, and that stays. The native overloads are enough for what the language needs
  (`math.max` on ints and floats) and the scripts get a simple rule: a name is one function.
- **Overloads of the methods** (2026-12-19): the methods of the host classes can have overloads too, `registry.BindMethod<...>("Class.Name")` more than once with different parameters
  (the same object, other parameter types). The call is resolved when the script is compiled like the functions of a library: the overload that all the arguments fit, the numbers that have no type
  yet become what the overload wants, more than one fit is an error. A method that has one overload is compiled as before. The Lua bindings needed this for the vector or x and y, the optional
  arguments and the values that are a variant (one overload for each type).
- **Instructions:** `BindFunction` takes an optional instruction (`Op`) that does what the function
  does (up to two arguments in registers and the result in a register). The compiler emits the instruction
  and doesn't call the native: a call of a native is about 6 ns and an instruction about 1 ns. The
  function is still bound, it gives the types and it is the definition of what the instruction
  does. `unit_test_math_library_functions_match_instructions` runs every function of the math library
  both ways with the same (random and edge case) arguments and compares them.
- **The math library** (`script/builtin/math.{h,cpp}`, `script::BindMathLibrary(registry)`, called by
  the host's glue, for the engine by `BindC4Game`): `sin cos tan asin acos atan2 exp log pow sqrt floor
  ceil round abs fmod min max` for float and double (`abs`, `min`, `max` also for int and unsigned),
  `math.pi`, `round` (half way cases away from zero), `min`/`max` (`std::min`/`std::max`, the instructions
  too), `dot cross normalize length lerp` for the vectors (`lerp` is `glm::mix`, a native call: a, b, t) and
  `transpose inverse determinant` for the matrices. The vectors and the matrices are the types of the language so a script does not need to know
  that glm is behind them (there is no `glm` library any more). The functions are the ones of glm
  (`length` and `normalize` call glm too).
- **Transforms:** `translate(m, v)`, `scale(m, v)`, `rotate(m, angle, axis)` for a `mat4` and
  `translate(m, v2)`, `scale(m, v2)`, `rotate(m, angle)` for a `mat3` (2D), `ortho(l, r, b, t)` and
  `ortho(l, r, b, t, near, far)`, `perspective(fovy, aspect, near, far)` (a zero aspect is a script error,
  glm would assert). Angles are radians. They are calls of the native (more than two arguments).
- **Decompose:** the language has no values with parts and no multiple results, so `math.decompose(m)`
  gives a `Decomposition`, a class that the math library binds like any host type (a value class in the arena of
  the call, returned by value from the native, read only fields from `BindField`): `translation` (vec3),
  `scaling` (vec3), `rotation` (a mat3, there are no quaternions), `skew` (vec3), `perspective` (vec4) and `ok` (false for
  a matrix that is not a transform, the other fields are then the defaults). This needed nothing in the
  compiler: it is the host type machinery that already existed. A script cannot keep one in a variable or
  make one, and a script that makes more than the arena holds is stopped with the usual error.
- **Errors:** a native of a library that raises a script error or gets a nil or an out of range value
  is reported like any native, with the name that has the library: `math.foo: ...`, `physics.Narrow: the value 300
  is out of range`.
- **Not done:** libraries of the language that are not bound by the host (the math library is the only
  one), a function of a library as a value, the functions of the instructions with more than two arguments (they are
  calls of the native).

### Matrices

Implemented 2026-12-17. `mat2`, `mat3` and `mat4` are float matrices with the
layout of `glm::mat2/3/4`. A matrix is N consecutive registers (slots), one per
column, and a column is a vector of N floats in its slot (the lanes that a
vector doesn't use are zero, as always). It is a value: a local, a parameter,
a return value, a script variable and an argument of a native all take N
registers (N slots for a variable), and an assignment copies the columns.
That keeps one value one place with no pointers and no lifetime, and the
columns map straight to glm for the natives (the binder maps `glm::mat2/3/4`).

- **Calls:** a parameter takes N registers so the arguments are at the sum of
  the widths of the ones before them (`Function::num_params` is the number of
  registers). A matrix is returned in registers 0 ... N-1 of the callee, which
  are the first registers of the caller's window (`Function::num_results`,
  `VM::Call` copies them to the result array that the host gives). The
  binder reads the arguments of a native at their offsets (`SlotOffsets`)
  and the verifier checks the windows of the natives with the widths.
- **Instructions:** the operations of a matrix come as a block for each size
  (`M_ADD_2 ... M_COL_4`, from `SCRIPT_MATRIX_OPCODES`): add, sub, mul
  (matrix * matrix), mulf and divf (by a float), neg, mulv (matrix * vector),
  transpose, inverse, determinant, diag (a float on the diagonal) and col
  (a column by an index). Operands are windows (`Operand::Reg2/3/4`). The
  operations are done with glm, and all the inputs are read before the
  result is written so the result can overlap them (`m = m * m`,
  `m = math.inverse(m)`); the compiler relies on that and gives the result
  window of a variable as the destination.
- **Language:** `mat4()` is the identity, `mat4(2.0)` has 2.0 on the diagonal,
  `mat4(c0, c1, c2, c3)` is made from the columns (vectors of the matrix's size, in
  the order of the columns). Operators: `+ -` on two matrices, `*` on two
  matrices, on a matrix and a float (also `float * matrix`) and on a matrix and
  a vector (`m * v`, the vector has the size of the matrix), `/` by a float and unary
  `-`. `math.transpose`, `math.inverse` and `math.determinant`. `m:Column(i)` is a
  column, 0 based: a constant index that is not in the matrix is a compile error,
  one that is only known when the script runs is a script error ("the column index 4
  is out of range, the matrix has 4 columns"); a constant index is the register of the
  column and costs nothing. An uninitialized matrix is zero. The inverse of a
  matrix that has none is what glm gives (inf/nan), like a float division by zero.
- **Not done:** `==` on matrices (vectors don't have it either), `vec * matrix`,
  element access by row, setting a column or an element, conversions between sizes, constant matrices (the compiler
  doesn't fold them), exported functions that take or return a matrix (the
  calls between scripts pass one register per argument), matrices as properties
  or in containers.

## Plan

1. DONE: Prototype in `script/`: VM, typed opcodes, native thunk binder, a hand
   assembled bytecode benchmark compared to sol2 calling the same functions.
2. DONE (first slice): Lexer, parser, type checker and bytecode compiler for
   the value types plus math intrinsics. Tree-shitter grammar alongside: TODO.
3. DONE (first slice): entity properties, the `C4Runtime` and the glue in
   `engine/`, connected to `engine.cpp` behind `ENGINE_ENABLE_C4_SCRIPTING`. Strings, matrices, arrays, structs, enums,
   dictionaries and references are done too. Next: the event, input and collision callbacks, the rest of the
   game's API, the editor side.
4. Port the benchmark scripts and measure against Lua and C++.

### Object literals

Implemented 2026-12-18. `{ name = value, ... }` and `Type{ name = value, ... }` make an object of a
value class and set its fields. It is what a Lua table is used for in a call (`SpawnEntity({ x = 1 })`) with
the types known at compile time: there are no tables in the language.

- **Syntax:** an expression, `Name{ field = expr, field = expr }` when the type is written and a bare `{ ... }`
  when it isn't. A comma after the last field is fine and new lines are not significant. There were no braces in the
  language, so a `{` after a name is always an object. The AST has `Object` (`text` is the type or empty) and
  `FieldInit` (`text` is the field name, `operands[0]` the value).
- **Which type:** the written one, or the type that the place wants: `EvalTo` is given the wanted type by every
  call argument (natives and scripts), declaration, assignment and field value, and the bare `{ ... }` takes the
  class from it. With nothing to tell the type it is an error that says to write it. A value type that is wanted (a float)
  or a class that is only a reference (`Usage::Ref`) is an error.
- **What it compiles to:** the constructor `Type.new` (with no arguments: a class that needs arguments cannot be made
  with braces), then for each field the setter that `BindField` gave it, in the written order, with the value evaluated
  into the setter's argument window with the type of the field as the wanted type (so a number takes the type of the
  field, and an object in a field can be a literal too). Nothing in the VM or the registry changed except
  `Registry::FieldNames`, for the error message. The object is built in a temporary when the destination is
  a variable that the values may read (`args = { name = args.name .. 'x' }`), and moved at the end.
- **Errors (all at compile time):** unknown field (lists the fields of the type), read only field, a field
  given twice, a value of the wrong type, an unknown type name, a type that a script cannot make.
- **Not done:** fields that are not bound (`EntityArgs.vars` and `GameEvent.values` are set with the `SetVar*` /
  `Set*` methods, there is no key = value form for names that are not known), constructors with arguments
  (`Type{ ... }` for `Pair(a, b, c)`), script defined types (structs), and the tree-sitter grammar.

### The allocator

Implemented 2026-12-18 (`script/allocator.h`, `allocator.cpp`). All the memory that the scripts take from the system goes through
`script::Allocator`, one allocator that every VM shares. (Not called a heap: that is the C word, C++ says free store.)

- **Tags, counters and limits.** Every kind of memory has a tag (`Arena`, `Persistent`; adding one is a line in the enum,
  in `kNumTags` and in `TagName`). Every tag has its own counters (bytes in use, high water mark, number of blocks) and its own
  limit, so the memory can be tuned by what it is for: "4 MiB for the arena of each VM, X MiB for everything that the scripts
  keep". The most that the scripts can take from the system is the sum of the limits that are set. A limit of 0 is none and is the default.
- **Two limits for the arena.** The arena keeps its own limit for each VM (the bytes that one call allocates, 4 MiB, `VM`'s third
  constructor argument). The limit of the tag `Arena` is for the chunks of all the VMs together. A chunk that the tag refuses is the same
  as the arena's own limit being reached: the allocation returns nullptr and the script gets the "too much memory" error.
- **A thin layer.** The default backend is `malloc` and `free` (the aligned `operator new` for an alignment above that of `malloc`).
  `Allocator::SetBackend` swaps it, before anything is allocated, for jemalloc, mimalloc or the system calls. The memory is
  given back with its size and its alignment, so the allocator keeps no header and the counters are exact.
  `MemoryBlock` is a move only owner of one block.
- **Failure is not an exception.** `Allocate` returns nullptr when the limit is reached or the system has no memory. The caller makes it
  a script error (the persistent strings do; `STOREG_S` fails with "the script used too much memory for the strings of its variables").
- **Threads.** The counters are atomic (relaxed). The limit is checked after the bytes are counted and taken back if over,
  so two threads cannot both slip under it.
- **What uses it now:** the chunks of the arenas and the strings that the script variables keep (and the graveyard of the replaced
  ones). The buffers of the containers (the part that spills out of the arena, and the persistent ones) will be the next users, with the
  tags that they need (see the plan for the containers). Chunks of the arena are no longer zero filled, they were before.
- **Not done:** the engine doesn't set any limit yet, and `emscripten/CMakeLists.txt` lists `allocator.cpp` but the WASM build has not been run.

### User defined types and containers

**Design, 2026-12-18. The structs, the arrays, the vectors and the dicts are implemented (see "Structs: what is implemented", "Arrays: what is implemented", "Vectors: what is implemented" and "Dicts: what is implemented" below)** (the object literals and the allocator, which they build on, are).
It is the language's answer to what Lua does with tables: the types are known when the script is compiled, so there are no
dynamic tables, but the same convenience of grouping values and passing them to the API (`{ name = 'x', position = p }`)
and of keeping many of them (vectors, dictionaries).

#### What is decided and what is open

| Decided | Open (see the end) |
|---|---|
| `struct`: value types in registers, same braces for making them as the object literals. At most 32 slots as a value, no arrays or containers as fields | |
| Three containers: `array<T, N>`, `vector<T>`, `dict<K, V>`, all typed | Whether a fixed array is a value or a container inside a call |
| Container memory: arena first, spill to the allocator past a size, deep copy when stored in a script variable | The name of the tag of the spilled buffers, and the threshold |
| Nesting is allowed (a container owns its contents like a smart pointer) | List as a vector or a deque |
| Allocation failure and limits are script errors, the budgets are separate (arena per VM, allocator per tag) | Struct and array in the parameters of imported functions |
| Memory form: the buffers hold the natural, C++ compatible layout of the elements. Slots are only the register form | |
| The dictionary keeps insertion order, a missing key is a script error, `ValueOr` gives a fallback | Mutating a container while a loop walks it |

#### Structs

```
struct Particle
    vec2 position
    vec2 velocity
    float life = 1.0
end

Particle p = Particle{ position = vec2(0.0, 0.0), life = 2.0 }
Particle q = { position = p.position }          -- the type that the declaration wants
```

- **A value type.** In registers (the *register form*) the fields are stored in consecutive slots, one per field and N for a nested struct or a matrix,
  exactly as a matrix is (`SlotCount`). In a container's buffer a struct has the *memory form* (see "Memory form" below). A struct is a local, a parameter, a return value and a script variable, and it is copied when it is assigned and when it is
  passed. Reading or writing a field is a register, there is no instruction for it. `p.position.x = 1.0` is the lane of a field.
- **Fields:** bool, int, unsigned, float, double, vec2/3/4, mat2/3/4, string, and other structs. Not arrays or containers (decided 2026-12-18: a field that is
  an array would be one slot per element in registers. Use a `vector` or a variable of its own). Host objects
  (`Entity`, ...) are not allowed in the first version: they are only valid for a call and could not be kept in a script variable.
- **Size (decided 2026-12-18):** a struct that is used as a value (a local, a parameter, a result, a script variable) can have at most **32 slots** (512 bytes of registers), counted
  with the nested structs flattened and a matrix as its columns. A larger struct is a compile error where it is used as a value, and the message has the count. A
  struct of any size can be an element of a container: in memory it is bytes, and its fields are read and written one by one (`levels[i].width`).
- **Making one:** `Name{ field = value, ... }` and the bare `{ ... }` where the declaration, the parameter or the assignment wants the
  type, the same syntax and the same rules as the object literals (any order, a field given twice is an error, an unknown field lists the
  real ones). The fields that are not listed are zero (`0`, `0.0`, `false`, the empty string, the identity of a matrix is *not* assumed, it is
  zero like a matrix variable) or the default that the declaration gave (`float life = 1.0`, a constant expression).
  **The defaults apply wherever a value of the type is made** (decided 2026-12-18): a declaration without an initializer (`Particle q`), `Particle{}`, a script variable of the type, and
  every element of a new `array<Particle, N>`. Each struct type has a prototype with the defaults (a few constant loads in the register form, a block of bytes in the memory form), and making a value is copying it. The compiler lowers the
  literal to writes of the fields' registers, where the host objects get the constructor and the setters: the syntax does not depend
  on how the type is allocated.
- **Strings in a struct** follow the rule of the strings: in a register a string is a view valid for the call, and storing the struct in a
  script variable copies each string field into the allocator's memory (`STOREG_S` for every string slot).
- **Not in the first version:** a struct as a property of an entity (the entity's variables are the engine's `ScriptVar`
  types), host objects as fields, a struct in the parameters or the result of `import`/`export` functions (matrices have the same limit),
  methods on structs.
- **Compiler:** `TypeRef` gets a struct case with an index into a table of struct types (name, fields, offsets, size). `SlotCount`,
  the verifier's call windows and the moves already work with widths because of the matrices.

#### The containers

```
array<float, 16> weights                        -- a fixed number, known when compiled
vector<Particle> particles                        -- grows
dict<string, int> scores                        -- key, value
```

`array`, `vector` and `dict` are reserved type words (like `vec2`), so `a < b` is not confused with `array<float, 4>`. The `>>` of
`dict<string, vector<int>>` is one token (the shift), so the parser splits it when a type is waiting for `>`. The size of an array is an
integer literal or a constant expression. The elements, the keys and the values are any flat type, and also containers (see the nesting).

**Memory form (decided 2026-12-18).** A slot is 16 bytes and is how a value sits in a *register*. The buffers of the containers (and the arrays that
are script variables) don't store slots, they store the elements in their natural layout, the one of the equivalent C++ types:

| Element | In memory |
|---|---|
| `bool` | 1 byte (0 or 1) |
| `int`, `unsigned`, `float` | 4 bytes |
| `double` | 8 bytes |
| `vec2`, `vec3`, `vec4` | 8, 12, 16 bytes (a `glm::vec`, 4 byte alignment) |
| `mat2`, `mat3`, `mat4` | 16, 36, 64 bytes (a `glm::mat`, column by column) |
| `string` | a `StringRef` (pointer and length: 16 bytes on a 64 bit build, 8 on a 32 bit build) |
| an object | a pointer |
| a struct | the fields in the order of the declaration, each at its own alignment, padded to the largest one (at most 16): the layout of a C++ struct with the same members |
| a fixed array | its elements one after the other |

- The compiler works out a layout for every type (size, alignment, the offset of each field) when it compiles. The sizes are those of the machine that
  compiles, which is the machine that runs the script.
- **Registers and memory meet in loads and stores.** There is one load and one store for each kind of element. `items[i].life` is a single typed load at
  `i * stride + offset`, nothing else of the element is touched. A whole struct (`Particle p = items[i]`, `items[i] = p`) is one instruction that goes through the
  type's descriptor and converts the fields between the slots and the memory.
- **Copying a whole buffer needs no conversion:** it is a `memcpy`, with the fix-up of the strings and the nested containers that the descriptor knows.
- A struct that is a script variable is in the register form (the variable slots). The containers that are script variables are in the memory form.
- The limit of a struct's size (open, below) is for the register form (its slots). In memory it is just bytes.
- **Host compatibility, not done but the reason for the choice:** a buffer of numbers (`vector<float>`, `array<vec3, N>`) or of structs that match a C++ struct is a
  contiguous C++ array. A native could be given a view of it with no copy, for example the positions that go to the renderer.
- **Considered and rejected for now:** a second, unconverted layout for a struct in memory (the slot form, like `unpacked struct S ... end`), where a load is a plain
  `memcpy`. It would double the layouts that the compiler, the descriptors and the tests handle, to save a short loop inside an instruction that exists anyway,
  and it costs four times the memory for numbers. The layout is a per type decision in the compiler, so it can be added later if a measurement asks for it.
- **The word "packed"** is used for the memory form in the sense of *dense, not expressed in slots*. It still has the padding that alignment needs. It does
  not mean what `#pragma pack(1)` or `__attribute__((packed))` mean in C and C++ (no padding): such a struct is not compatible with it.
- **The layout rule** is ours and is one sentence: the fields in the order of the declaration, each at the next multiple of its own alignment, and the size padded to the
  largest alignment of the fields, which is at most 16. The standards guarantee the order of the members but not the padding (it is up to the ABI), and in
  practice all the ABIs of the platforms that the engine runs on use this rule. So the compatibility with a C++ struct is a fact about the ABI and
  it has to be checked, not assumed: when a host gives a C++ struct to the binder (for a view of a buffer, later), it also gives `sizeof` and the `offsetof` of every field, and the binder compares them with the layout
  that the compiler worked out. A mismatch (other order, a packed struct, a bit-field, a base class, a type that isn't standard layout) is an error when the type is bound, and
  never a wrong view. The engine defines none of the `GLM_FORCE_*` options, so the `glm` vectors have their default layout (`vec3` 12 bytes, `vec4` 16, both aligned to 4).

**Where they live:**

| | As a local, a parameter, a result | As a script variable |
|---|---|---|
| `array<T, N>` | In the arena of the call (N times the size of T in the memory form, no header: the size is in the type) | In a block of bytes of the VM's variable storage, in the memory form (not in slots) |
| `vector<T>` | The header (count, capacity, pointer to the buffer) is in the arena. The buffer is in the arena until it is larger than a threshold, then it is moved to the allocator | The header is in the variable's slots, the buffer is in the allocator (always) |
| `dict<K, V>` | Like the vector, two buffers: the entries (dense, in insertion order) and the index (the hash table) | Like the vector |

- **An empty container costs nothing,** as the empty string does: a script variable that was never used holds a null buffer. The first insert makes it.
- **The spill.** A buffer that grows past a threshold (in bytes, not elements, **4 KiB**, decided 2026-12-18, one constant) is copied once to the
  allocator and goes on growing there by doubling. The arena memory that it leaves is wasted until the reset, at most the threshold. The finalizer
  that frees the allocator's buffer is registered with the arena at the moment of the spill (a new call, `Arena::RegisterFinalizer`),
  so a container that never spills needs no finalizer and the arena's cap on them (`kMaxFinalizers`) is only for the ones that did.
  Nothing in the language can point into a buffer (elements are read and written by index every time), so the move is invisible.
- **A container knows its allocator** (arena or persistent) and every operation uses it: a string that is added to a persistent vector is copied
  to the allocator at that moment, and one that is added to an arena vector stays an arena string. Adding to a container in a script variable
  therefore doesn't copy the whole container.
- **Stored in a script variable = a deep copy.** The copy goes to the allocator (header in the slots), the elements are copied through a
  descriptor of the element type (a plain copy for the numbers, the bytes of a string, a recursive copy of a nested container). The container that
  the variable held is not freed at once: a register of the call can still point into it, so it goes to the graveyard as the strings do and is
  freed when the next call begins. That makes the graveyard's limit (see "Open decisions") more important.
- **The budgets are separate.** The arena keeps its limit for each VM (4 MiB, `VM`'s argument). The allocator has a counter and a limit for
  each tag (`Arena` and `Persistent`: the spilled buffers of temporaries use `Persistent` too, decided 2026-12-18, a tag of their own can be added later if the numbers need it), one for all the VMs. "4 MiB for the arena of each VM and X MiB
  for what the scripts keep" is two numbers, and the sum of the limits is the most that the scripts can take. The limits are the host's to set.
  A growth that fails (the arena's limit, the tag's limit or no memory) is a script error with the call stack, like the strings today.
- **The pointers of a container are owned by it** (one owner, like a `unique_ptr`: the arena for a temporary, the variable or the parent
  for a stored one), so nesting works and a cycle cannot be made, there is no sharing. The copy and the destruction of a container recurse through
  the type descriptors of the elements. A temporary that contains another is an arena object that points at an arena object.
  What a script does not get is a reference count, and neither does the VM: registers are plain pointers.

**Semantics a script sees:**
- *Assignment and storing copy* (`b = a` is a copy of the elements, deep for the nested ones). *Passing to a function and calling a method are by reference:*
  the callee changes the caller's container, as with a C++ reference. A container that is returned is the arena object of the call.
- *A fixed array is a container too* (decided 2026-12-18), so the three behave the same: assignment copies the elements, passing to a function or calling a method is by reference. A function that gets a
  container gets a pointer to it and its changes are visible to the caller. **Assigning to a container parameter writes through** (it copies into the caller's container, like `v = other` on a C++ reference), it does not
  rebind the parameter. The header of a container stays where it is when the buffer grows or spills, so a pointer to the container stays valid. There is no read only parameter (the language has no `const`).
  **Across `import`/`export`** (decided 2026-12-18): a container argument is passed as the pointer, nothing is converted. The caller's arena is not reset during the nested call
  (`CallExternal` runs the other script with `Call`, which resets the callee's own arena), so the callee can read and change the container, and what it adds to it
  goes to the container's own allocator, which can be the caller's arena. A container that is *returned* lives in the callee's arena, which is reset at the callee's next call, so
  it is deep copied into the caller's arena when the call returns, as a returned string is today. `LinkExternal` compares the structs and the containers
  of the signatures structurally (the types of the fields in order, the types of the elements and the keys), since each script has a type table of its own.
- *Indexing* is new syntax: `a[i]` reads and `a[i] = v` and `a[i].field = v` write (the language has no `[` yet, only in comments). The index is an
  `unsigned`, 0 based. An index that is out of range is a script error with the index and the count in the message. Nothing of the elements
  is a reference, `Particle p = items[i]` is a copy and `items[i].life = 0.0` writes in place.
- *Loops:* `for Particle p in items do ... end` with the existing protocol (`Count()` and `Get(index)`). The loop variable is a copy (decided 2026-12-18: the same as `Particle p = items[i]` and as passing a struct to a function; an alias, `for ref Particle p in ...`, could be added later without changing anything that exists). A dictionary loop
  gives the keys and the values in insertion order. Adding or removing while a loop walks a container is a script error; changing a value is fine
  (decided 2026-12-18). The header of a container has a version that every structural change (`Add`, `Insert`, `RemoveAt`, `Pop`, `Clear`, a dict insert or remove) increments. The loop notes it when it starts and compares
  it each time it takes the next element ("the vector was changed while the loop was walking it"). Nothing is registered, so `break`, `return` and errors need no cleanup. A script that removes while walking uses a loop with an index.
- *Methods (proposal).* `array`: `Count()`. `vector`: `Count()`, `Add(v)`, `Insert(i, v)`, `RemoveAt(i)`, `Pop()`, `Clear()`, `Reserve(n)`.
  `dict`: `Count()`, `Has(k)`, `ValueOr(k, fallback)`, `Remove(k)`, `Clear()`. `d[k]` reads (a missing key is a script error) and `d[k] = v` writes
  (adds the key if it is new). There are no nullable values, so `ValueOr` and `Has` are how a lookup that may fail is written.
- *The dictionary is deterministic:* insertion order, and the hash does not depend on addresses. A replay or a test gives the same order everywhere.
  Keys: int, unsigned, bool, string (not floats). A removal keeps the order of the others.
- *The vector is contiguous* (decided 2026-12-18, a growable array like `std::vector`, named so because `list` suggests a linked list: contiguous, push and pop at the back are O(1), at the front O(n)), not a deque. The contiguous buffer is also what lets a native
  read a `vector<float>` or `vector<vec3>` in place later. A `queue<T>` could be a separate type if scripts need one.

**Literals** extend the braces of the object literals (the type is the wanted one, or written before the brace):
```
array<int, 3>{ 1, 2, 3 }
vector<float>{ 0.5, 1.5 }
dict<string, int>{ a = 1, b = 2 }               -- a name is the key (a string)
dict<int, string>{ [1] = 'one', [2] = 'two' }   -- [expr] is any key
```
A name followed by `=` is a key, `[` starts a keyed entry, anything else is a value in the order.

**The host.** The lists that the engine gives the scripts (`EntityList`, ...) are host classes with `Count()` and `Get()` and stay as they are.
(*A reference* is about who owns the memory: a host object (`EntityRef` and so on) is a pointer value, passed by value like a number, to an object that the engine owns and that the VM
only borrows, so it is valid until the references are cleared. *By reference* is about what a call shares: a container is a pointer to an object that the VM owns, and the callee works on the same one.)
A container of borrowed objects (`vector<Entity>`) is only valid for the call, so it could be made in the arena but could not be stored in a script
variable (the compiler checks the type). `EntityRef` in a container needs the sweep of the dead references to know about containers (not done,
see "Value and reference semantics"). Binding a script struct to a C++ struct by its fields, to pass it to a native, is for later.

**Lua's use cases:** `SpawnEntity({ x = 1 })` is an object literal. `EntityArgs.vars` and `GameEvent.values` (names that the type doesn't know)
could take a `dict<string, ...>` of one value type, or stay with the `Set*` methods. A `Command('EmitParticles', { count = 80 })` is a host type
with a field. A growable sequence of things is a `vector<T>` and a lookup table is a `dict<K, V>`. Arbitrary mixed tables are not possible and are not planned.

#### Plan

1. **Structs** (the type table, layout, the literals, the stores of the string fields, the tests of the register windows).
2. **`array<T, N>`** and the index syntax (bounds checks, locals in the arena, script variables inline), the type syntax with `<` `>` and the `>>` split.
3. **`vector<T>`**, first only in the arena (no spill), then the spill and the persistent copy, with the allocator's tags and the finalizer call of the arena.
4. **`dict<K, V>`**.
5. Each step also needs: the user guide, the tree-sitter grammar and its queries (the grammar has not been regenerated since the bitwise
   operators and the object literals), the editor's `(type_name)` check for the script's own types, and the set of limits in the engine.

#### Structs: what is implemented (2026-12-18)

- **Syntax:** `struct Name  Type field [= default] ... end` at the top level (also in an included script), the keyword `struct`, any order of the declarations, nested structs.
  The compiler's `Type::Struct` and a `StructInfo` for each struct (`TypeRef::cls` points at it, so two uses of a struct are the same type).
- **Register form:** a value is `Slots(type)` consecutive registers (the width helper replaced `SlotCount` for the places that have the whole type, the matrices keep working
  as before). Reading a field is the register of the field with no instruction (`p.life -= dt` is one `SUB_F`), writing is the same, a component of a vector field is `SET_LANE`
  on the field's register, and a field of a script variable loads or stores only its own slots (`STOREG_S` for the strings).
- **Where a value can be:** a local, a parameter, a result, a script variable, a field of another struct. Assignment copies the registers. A struct as a value takes at most 32 slots
  (`kMaxStructSlots`), checked where it is used. A struct needs a field, and cannot contain itself.
- **Defaults** are constants, found when they are first needed in a function (so the mistakes are reported with a function that is being compiled): a variable without a value,
  `Name{}`, an unlisted field of a literal and a script variable start with them. A script variable with defaults makes the initializer function exist.
- **Literals:** `Name{ ... }` and the target-typed `{ ... }` lower to writes of the fields' registers (the object literal code handles the types of the host), in a temporary when
  the destination is a variable that the values may read.
- **Memory form:** worked out for every struct (size, alignment, the offset of each field: `MemoryLayoutOf` and `StructInfo`) and published in `Program::structs`, with the number of
  registers and the offset of every field. Nothing uses it yet: it is for the containers (the loads, the stores and the descriptors are not written).
- **Not done:** structs in `export`ed functions and across `import` (an error that says so), a struct as a property of an entity, the tree-sitter grammar and
  its queries (the grammar still has no `struct`, the bitwise operators or the object literals), and the editor's type check for the script's own types.

#### Arrays: what is implemented (2026-12-18)

- **Syntax:** the types `array<T, N>` (the words `array`, `vector` and `dict` are reserved; the parser splits a `>>` in a type), `a[i]` for a read and a write (`a[i] += 1`,
  `a[i].field = v`, `a[i].v.x = f`), `{ a, b, c }` and `array<T, N>{ ... }` (the values that are not written are zero or the defaults, more values than elements is an error),
  `a:Count()` (a compile time constant), `for T x in a do ... end`.
- **Where the elements are:** in the memory form (header of 16 bytes: count and stride, then the elements). A local array is made by `ARR_NEW` in the arena (zero, `ARR_FILL` with a block of
  bytes `Program::blobs` when the struct has defaults), and a register holds the address. A script variable is in `VM::mGlobalBytes` (`Program::global_bytes`, `global_arrays` give the
  header of each), `ARR_GADDR` loads its address. The block is cleared (and the headers set) when the VM is loaded and initialized.
- **Reading and writing an element** is one address (`ARR_IDX`: the bounds check, a script error "the index 4 is out of range, the array has 4 elements") and typed loads and stores
  at the offset of the field (`LD8 LD32 LD64 LDV2/3/4 LDM2/3/4`, `ST*`). `a[i].life` is a single `LD32`. A constant index is checked by the compiler and needs no `ARR_IDX`
  when it fits in the 16 bits of the offset. A component of a vector is a float at `4 * lane`.
- **Semantics:** assigning copies (`ARR_COPY`: `b = a`, `array<T, N> b = a`, `numbers = a` for a script variable), passing is the address (by reference), a literal makes a new array.
  The type is the element and the number: `ArrayInfo` is interned so two uses are the same type. The loop variable is a copy.
- **Elements that work:** bool, int, unsigned, float, double, the vectors, the matrices and the structs without strings. The count and the size of an element are at most 65535
  (the 16 bit fields of `ARR_NEW`).
- **Not done:** an array of arrays or of containers, an array as a field of a struct (an error), as a parameter or a result of an exported function, a keyed literal
  `{ [i] = v }`, an array as an entity property, the memory limit of the arena is the only one (a script that makes too many arrays gets "the script used too much memory for the arrays").
  Then the `vector` and the `dict`.

#### Vectors: what is implemented (2026-12-18)

- **Syntax:** `vector<T>`, `{ a, b }` and `vector<T>{ ... }`, `v[i]` (read and write, the same code as the array: `ElementPath`), `for T x in v do`, and the methods
  `Count() Add(x) Add() Insert(i, x) Remove(i) Pop() Clear()`. `Add()` adds the starting value of the element (the defaults of a struct, through `VEC_ADD_D` and a blob).
- **Memory:** the header (`VectorHeader`, 32 bytes: count, stride, capacity, version, the pointer to the buffer, flags) never moves. The buffer is in the arena until
  it passes 4 KiB (`kVectorSpillThreshold`), then in the allocator with the `Persistent` tag, and the arena has a finalizer that gives it back (`Arena::RegisterFinalizer`, the
  buffer is released when the next call starts). The buffer of a script variable is always in the allocator. It is released when the VM is initialized again and in the destructor
  (`VM::ReleaseGlobalVectors`). The headers of the script variables are in the byte block of the arrays (`Program::global_vectors`, `ARR_GADDR` gives the address).
  The growth doubles (at least 4 elements). An allocation that fails is a script error ("the script used too much memory for the vectors").
- **Instructions:** `VEC_NEW VEC_IDX VEC_ADD VEC_ADD_D VEC_INSERT VEC_REMOVE VEC_POP VEC_CLEAR VEC_COUNT VEC_VERSION VEC_CHECK VEC_COPY`. The elements are loaded and stored
  with the same `LD*`/`ST*` as the arrays.
- **The address of an element is worked out late.** `v[i] = f()` where `f` adds to `v` moves the buffer, so the address of `v[i]` is computed after the value (`MemPath::pending`,
  `ResolvePath`). A loaded element and a field of it are read in the same instruction as the address, so that there is no window.
- **The loop** keeps the version of the vector and checks it at the top of every round, also before the end test, so a change in the last round is found. A change of the
  number of the elements (also by a function that the loop calls, and by the assignment of the vector) is a script error, a change of a value is fine.
- **Copying:** `b = a` and `vector<T> b = a` copy the elements (`VEC_COPY`, which reserves room in the destination, arena or allocator as the destination is),
  passing is the address. The literal builds the vector straight in the destination.
- **Not done:** arrays and vectors as the elements, a vector as a field of a
  struct, in the signature of an exported function, `Reserve`/`Resize`, the sort, the tree-sitter grammar.

#### Dicts: what is implemented (2026-12-18)

- **Syntax:** `dict<K, V>`, `{ [key] = value, ... }` and `dict<K, V>{ ... }` (a key that is written twice has the last value), `d[key]` for a read and a write, `d:Count() Has(k) ValueOr(k, v) Remove(k) Clear()`,
  `for K k in d do` and `for K k, V v in d do` (the parser has a second loop variable, `Stmt::has_second`). Keys: `int` and `unsigned`. Values: what an array can hold.
- **Layout:** `DictHeader` (64 bytes) starts with the header of the vector (the count, the version, the buffer, the flags: the finalizer, the spill and the limits are the same code, `ContainerAllocate`/`ContainerAdopt`
  in `vector.h`), and the buffer is the entries (key at 0, value at `value_offset`, natural alignment) in the order of adding, then the hash table (`dict.h`: open addressing, linear probing, the table has at least twice
  the places of the entries, FNV-like multiplicative hash of the 4 byte key). The loop goes through the entries in order. `VEC_COUNT`, `VEC_VERSION` and `VEC_CHECK` work on a dict too.
- **Instructions:** `DICT_NEW` (the size of the entry and the kind of the key are in one field, so an entry is at most 16 KiB) `DICT_GET DICT_SET DICT_HAS DICT_REMOVE DICT_CLEAR DICT_COPY DICT_ENTRY`.
- **Reading and writing:** `d[k]` is `DICT_GET`, an error when the key is missing (the kind of the key tells whether the number is printed as an int or an unsigned). A store of a whole value is `DICT_SET`: it finds the entry or makes one.
  A store to a field of a value, and `d[k] += 1` (the read), need the key to be there. The address of the value is worked out after the value to store (the same `MemPath::pending` as the vector), because the value can change the dict.
- **Removing** moves the entries after it down and makes the table again: O(n). A change of the value of a key is not a change of the version, adding and removing are.
- **Script variables:** the header is in the byte block (`Program::global_dicts`), the buffer is always in the allocator and is released with the vector buffers.
- **Not done:** values that are containers,
  a dict as a field of a struct or in an exported function, `Keys()`/`Values()`, a removal that is not O(n) (tombstones), and the tree-sitter grammar.

#### Intrinsics and strings in containers (2026-12-19)

- **No `==` on structs and containers, on purpose** (decided 2026-12-19): equality depends on the fields (exact floats, the text of strings, the order of a dict, nested user types) and any answer would surprise someone. The script compares the fields that matter.

- **Intrinsics.** The operations of the containers that don't work on a typed value in a register (copy, fill, insert, remove, pop, clear, add, `Has`, `Remove` of a dict, the string stores) are not opcodes: they
  are the cases of one instruction, `CALL_INTRINSIC a, id, window` (the arguments in the registers from the window, the result in `a`), and the functions are in `script/intrinsic.cpp` (`Intrinsic` in `intrinsic.h`).
  An intrinsic gets the arena, the program and the graveyard (`IntrinsicContext`), and a mistake of the script is a `RuntimeError` like the one of a native. Adding an operation is a line in the table, the
  instruction set doesn't grow. What stays an opcode is what is hot or typed: `ARR_IDX VEC_IDX DICT_GET DICT_SET DICT_ENTRY`, `VEC_COUNT/VERSION/CHECK`, the `*_NEW`, `ARR_GADDR`, and the loads and stores (`LD_S` for a string).
  The verifier checks the number of the intrinsic and the registers of the window; the number of a block of bytes is a value in a register now, so an intrinsic that is given a block that doesn't exist raises a script error.
- **Who owns a string.** A container that is a script variable (`kVectorPersistent` in its flags) **owns** its strings: it has its own copy of each of them in the allocator (`Persistent`, the size of the string is the size
  of the memory, so there is no table of them). The other containers (the ones that a call makes, in the arena) only **refer** to strings that live as long as the call: constants, strings of the call, the strings of the
  variables. That is safe because nothing that a running call can see is freed before the call ends: a string that an owning container replaces, removes, pops or clears is moved to the graveyard (the one that
  the strings of the variables use), which is emptied when the next call begins.
- **The layout.** The operations that don't know the type of the elements get the offsets of the strings in an element from `Program::string_layouts`, the number (one more than the index, in the high bits of the
  header's `flags`, `ContainerLayout`) is set by the intrinsics `ArraySetStrings`/`VectorSetStrings` when the container is made, or by the VM for the script variables (`Program::GlobalArray::layout` and the others).
  A dict has the key at offset 0 in it when the key is a string. `vector<float>` has no layout and keeps the plain `memcpy`/`memmove`.
- **Copying is made in two steps** (`AssignElements`): the copies of the strings are allocated first, so when the allocator says no the script error leaves the container as it was, then the old strings are retired and the
  bytes and the new strings are written. The same for `VectorAddDefault` and `DictSetString`.
- **Giving it back.** The VM keeps a copy of the layout of each container of the script variables that owns memory (`GlobalContainer`), and `ReleaseGlobalContainers` frees the strings and the buffers when the VM
  is initialized again and in the destructor.
- **Dict keys that are strings** (`kDictKeyString`): the key is a `StringRef` at the start of the entry, the hash is FNV-1a, the compare is the bytes. The lookup (`DICT_GET`, `Has`, `Remove`) is the same code with the kind of
  the key; making an entry is the intrinsic `DictSetString` (it keeps a copy of the key in an owning dict). The message of a missing key has the key (at most 40 characters).
- **Checked with** the sanitizers (address and undefined behaviour, with the leak check) over the whole compiler test suite, and the allocator counters in the tests (everything is given back when the VM is destroyed).

#### Universal `tostring` (2026-12-19)

`tostring(value)` has a text for every type (`TextOf` in the compiler): the numbers and the bools with the `TOSTR_*` instructions (`std::to_chars`, the shortest text that gives the number back, a whole float has
`.0`; `script/text.h` has the functions, the intrinsics use them too), a string is itself, an enum is the name of the value, a vector is `vec3(1.0, 2.0, 3.0)` (intrinsic `VectorToString`), a matrix is the constant
`matrix3x3` (there is no readable text of it), an object of the host is `Class 0xADDRESS` or `nil` (`ObjectToString`), an array, a vector and a dict are `type: 0xADDRESS (N elements)` (`ContainerToString`, the
count is the first member of the three headers), and a struct is made by the compiler from the text of its fields (`Particle{position=vec2(1.0, 2.0), name='p'}`: a string is in quotes, a struct in a struct is
written the same way), because a struct is a value in registers and has no address. The address changes from run to run, a script must not compare the text of an object or a container.
`base/format` is not used: its `ToString` of a float goes through the streams (locale, longer text), and the VM already has the formatting without allocations.

#### `format` (2026-12-21)

`format(text, values...)` is the formatting of the language. A function that takes any number of arguments of any type cannot be bound (the binder has fixed
parameters), but the compiler knows the type of every value, so it does the work and there is no runtime parsing. The placeholders are `%1`, `%2` ... (`%12` is the
twelfth, all the digits are the number), `%%` is a `%`, and a `%` that is not followed by a digit stays a `%` (`50%`). Each placeholder is replaced by `TextOf` of the value, so it
is what `tostring` gives for the type, including the `tostring` that the host bound to its classes. So `format("hello %1, it's %2pm", "world", 2)` is `hello world, it's 2pm`.

- **The text is a constant.** It is cut to pieces when the script is compiled and checked against the values: a placeholder with no value (`%3` with two values, `%0`), a text that is not
  a constant, a first argument that is not a string and a call with no arguments are compile errors. The result is made with `CONCAT` of the pieces and the texts of the values. When every
  value that the text uses is a constant, the result is a constant (`format('%1', 5)` is `"5"`).
- **The values** are evaluated once, in the order that they are written, also the ones that the text uses twice or not at all (an unused value is not an error). The text of a value is
  not read for placeholders again (`format('%1 %2', '%2', 7)` is `%2 7`), which is the difference to Lua's `FormatString`, that replaced one index after the other.
- `format` is a name of the language like `tostring`, a function or a script variable of that name is a compile error.
- **Not done:** a text that is only known when the script runs (a text from the content, for translations). It would need an intrinsic that takes the text and the texts of the values
  (the compiler makes the texts of the values, the parsing moves to the run time and the checks become script errors).

#### Enums of the host (2026-12-19)

- **Binding:** `registry.BindEnum<E>("Name")`. The names and the numbers of the values come from `magic_enum` (the vendored one, `third_party/neargye`: `enum_entries`; this version has no
  `enum_type_name`, so the name is always given). The name is the whole name in the scripts: `"Fruits"` for an enum in a namespace (the namespace is not part of it, there are no packages),
  `"Entity.Flags"` for an enum of a class (the class is bound with `BindClass` too, nothing checks that). The values must be found by magic_enum (range -128 ... 128 by default) and fit 32 bits,
  an enum that has none is an `ASSERT` at the binding (a mistake of the host).
- **The type:** `Type::Enum`, `TypeRef::cls` is the tag (`ClassTag<E>()`, like a class), `EnumDesc` in the registry has the name, the values (name and number) and an index. A value is one slot with the
  number (the bits of the underlying integer type, an int or an unsigned of 32 bits), so the equality is `EQ_I` and the loads, the stores and the dict keys are the ones of the int (`LD32`/`ST32`).
  The memory form is 4 bytes, the same as an int.
- **Natives:** `TypeOf`/`ClassOf`/`LoadValue`/`StoreValue` of the binder know the enums: a parameter, a result or a field of the host can be an enum (the integer underlying type is range checked when
  it is narrower than 32 bits, like the integers). A signature has the enum tag in its classes, so it is compared when scripts are linked.
- **In the scripts:** a dotted type name (`Entity.Flags f`, the parser takes `A.B.C` as a type when it is followed by a name), the value `Fruits.Banana` / `Entity.Flags.Visible` (a constant: `TryEnumValue` makes
  the dotted name from the field chain and looks up the enum), `==` and `~=` with the same enum, `tostring` (a constant for a constant value, otherwise the intrinsic `EnumToString`, `Name(7)` for a number
  that is not a value), `int(e)` and `unsigned(e)`. The name of an enum is checked like the name of a class (no variable, function or struct has it).
- **A new enum value is 0** (as in C++), also when no value has that number. **Not done:** making an enum from a number (`Fruits(3)`, would need a check that it is one of the values), the ordering `<`,
  flag enums (`|` and `&` on the bits, and `tostring` of a combination: magic_enum has `enum_flags_name`), an enum as an entity property of the editor, and the enums that the engine has (nothing in
  `c4_glue.cpp` binds one yet).

#### Settled in the discussion of 2026-12-18

Everything that was open is decided (the details are in the sections above):

- A struct used as a value has at most 32 slots, and a larger one can be a container element (accessed by field). No arrays or containers as fields.
- A fixed array is a container like `vector` and `dict`: assignment copies, passing is by reference, assigning to a container parameter writes through.
- Containers are passed through `import`/`export` as pointers, results are copied into the caller's arena, `LinkExternal` compares the types structurally.
- A temporary container spills from the arena to the allocator at 4 KiB, and the spilled buffer is counted with the tag `Persistent`.
- Adding or removing while a loop walks the same container is a script error (a version stamp in the header). The loop variable is a copy.
- A struct always starts with its declared defaults, wherever a value is made.
- The growable container is called `vector` (not `list`, which suggests a linked list), and is contiguous.
- **Containers nest at most 4 levels** (a compile error with the type in the message otherwise). The copy and the destruction recurse once per level, so the depth of the data cannot
  overflow the stack. There are no recursive types (a struct cannot hold a container, and a container's element type is finite), so a tree is a `vector` of nodes that hold the indices of
  their children.
- There is no positional constructor (`Particle(p, v, 1.0)`), the braces do it.

What is left is the implementation: the exact names and signatures of the methods, the instructions for the element loads and stores, the messages of the errors, and the order of the plan.
