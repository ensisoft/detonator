tree-sitter-c4
==============

A [tree-sitter](https://tree-sitter.github.io) grammar for C4, the Detonator scripting language,
for the editor's syntax highlighting and (later) completion. The language is described in
[../README.md](../README.md) and [../doc/guide.html](../doc/guide.html). The grammar is written from the
compiler's lexer and parser ([../lexer.cpp](../lexer.cpp), [../parser.cpp](../parser.cpp)), the Lua
grammar (tree-sitter-grammars/tree-sitter-lua) was only the model for the layout. Node names such as
`function_call`, `dot_index_expression`, `method_index_expression`, `arguments`, `identifier` are
the same as in the Lua grammar where the thing is the same.

| File | What it is |
|---|---|
| `grammar.js` | The grammar. This is the source, everything in `src/` is generated from it. |
| `src/` | The generated parser (`parser.c`, `grammar.json`, `node-types.json`) is checked in so that the build needs no tool. |
| `queries/highlights.scm` | The highlighting queries. |
| `test/corpus/*.txt` | The tests of the grammar (tree-sitter's corpus format). `errors.txt` has the scripts that must be rejected. |
| `test/agree.cpp` | A development tool that checks the grammar against the compiler's parser, see below. |

The type names
--------------
A type that is written in a script is either one of the built-in types, a `(builtin_type)` node, or the
name of a type that the host defines, `Entity`, `EntityRef` and so on, a `(type_name)` node. The grammar can't know which
names the host has registered so `Foobar f = 1` is a valid `(variable_declaration type: (type_name) ...)`. The tool
that uses the tree must check the text of the `(type_name)` nodes against the type registry, for example
with a query `(type_name) @type` and a lookup of the captured text, and mark the names that are not known. The compiler
reports the same mistake as a type error and not as a syntax error.

Types and generics
------------------
A type is a `(builtin_type)`, a container type, `(array_type)`, `(vector_type)` or `(dict_type)` (made of a keyword and the types that
they hold: `array<int, 4>`, `dict<string, vector<int>>`), or a `(type_name)`. A `(type_name)` can have dots, `Entity.Flags` is the type of an
enum that is in a class of the host, and then it has one `(identifier)` child for each name. The text of the whole node is the name to look up in the registry.
`a.b = 1` and `Entity.Flags f = 1` both start with a name, a dot and a name: the grammar has a declared conflict between the dotted type name and an expression, and
the next token decides.
The `>>` that closes two types (`vector<vector<int>>`) is not a problem: tree-sitter only lexes the tokens that are valid in the
state of the parser, and after a type only `>` is valid, so the shift operator `>>` is two `>` there.

The rest of the syntax that was added to the compiler's parser: `struct_declaration` (with `struct_field`s), `bracket_index_expression` (`a[i]`, also as the target of an
assignment), `object_literal` (`{ name = value }`, `Type{ ... }`, `{ 1, 2, 3 }`, `array<int, 3>{ ... }`, `{ [key] = value }`, with `field_initializer` and `key_initializer`
items), the second variable of `for_in_statement` (`value_type` and `value_name`, for a dict) `multi_declaration` (`bool ok, float mass = f()`: the values of a function that gives several values, each one a `declared_variable` or a `skipped_value`, `_`), `cast_expression` (`widget as PushButton`, binds tighter than the unary operators and looser than the postfix ones) and the bitwise operators `& | ~ << >>` and the unary `~`, with the precedence of Lua (above the
comparisons, below the concatenation).

Changing the grammar
--------------------
The generator is the tree-sitter command line tool. It is **not** a part of this repository and it is not needed to
build the project: only the generated `src/parser.c` is. Use the version that matches the library in
`third_party/tree-sitter` (currently 0.27.x, the language ABI is 15). The tool needs Node.js to run `grammar.js` and a Rust
toolchain to be built (or use a release from https://github.com/tree-sitter/tree-sitter/releases, which has the binary).

Building the tool, in a directory outside of the repository:

```
git clone --depth 1 --branch v0.27.3 https://github.com/tree-sitter/tree-sitter
cd tree-sitter
cargo build --release -p tree-sitter-cli        # needs rustup/cargo and about a minute
# the binary is target/release/tree-sitter, put node (>= 18) in the PATH as well
```

Then in this directory:

```
tree-sitter generate          # grammar.js -> src/parser.c, src/grammar.json, src/node-types.json
tree-sitter test              # run test/corpus. 'tree-sitter test -u' rewrites the expected trees: read them before committing
tree-sitter parse ../examples/entity_update.c4     # print the tree of a script
tree-sitter query queries/highlights.scm ../examples/entity_update.c4
```

`generate` reports conflicts and the unused rules, and it must be quiet. Commit the changes in `src/` together with the
change of `grammar.js`.

Checking the grammar against the compiler
-----------------------------------------
There are two parsers of C4, the one of the compiler and this grammar, and they must accept the same scripts.
`test/agree.cpp` parses scripts with both and reports the ones that one accepts and the other rejects. With
`--mutations N` each script is also changed N times (a token is deleted, repeated, replaced or inserted) which finds the odd cases quickly.
It needs `libScriptLib.a` from the build directory (`make ScriptLib`):

```
R=/path/to/detonator
gcc -O1 -I$R/third_party/tree-sitter/include -I$R/third_party/tree-sitter/src -c $R/third_party/tree-sitter/src/lib.c -o /tmp/lib.o
gcc -O1 -I$R/script/tree-sitter-c4/src -c $R/script/tree-sitter-c4/src/parser.c -o /tmp/c4parser.o
g++ -std=c++17 -I$R -I$R/third_party/tree-sitter/include $R/script/tree-sitter-c4/test/agree.cpp \
    /tmp/lib.o /tmp/c4parser.o $R/build/libScriptLib.a -o /tmp/agree
/tmp/agree --mutations 300 $R/script/examples/*.c4 $R/build/c4_*.c4
```

The scripts of the unit tests are written to the build directory (`build/c4_*.c4`) when the tests run, they
make a good corpus together with the examples.

Known differences
-----------------
The grammar accepts a few scripts that the compiler rejects and the other way around. A syntax tree is for the editor,
the compiler is the judge and it gives the better message. The cases that the mutation check finds are all of these:

* **A number that is next to a name**, `1.5end`, `0xFFufloat`, `1e`: the compiler's lexer says "malformed number". Tree-sitter
  has no lookahead in a token so the grammar sees a number and a name.
* **A number that ends with a dot**, `1..x`, `1.x`: the compiler reads `1` and then `..` or `.`, the grammar reads the
  number `1.` (the compiler accepts `1.` as a float as well, so `float x = 2.` is fine in both).
* **A cast that is followed by `.`, `:`, `[` or `(`**, `w as B:M()`: the compiler wants parentheses, `(w as B):M()`, the grammar takes
  the cast as the object of the postfix.
* **A statement that starts with a built-in type**, `vec2(1.0, 2.0)` on its own line: the compiler takes it for a declaration
  and fails, the grammar accepts it as a call (that has no effect).
* **A parenthesized call as a statement**, `(f())`: the compiler accepts it because it drops the parentheses, the grammar doesn't.
* **The target of `+=`, `-=`, `*=`, `/=`**: the compiler allows only a variable, a field of a variable or an element (`a.b.c`, `a[i + 1]`, the index must
  not call anything), the grammar allows the same targets as for `=` (`a:b().c`, `a[f()]`).
* **The limits of the compiler**: a very deeply nested expression, and the range of the numbers
  (`99999999999` is "integer literal is too large" in the compiler, the grammar sees a number).
