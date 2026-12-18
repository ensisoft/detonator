; Highlighting for C4.
;
; A name in a type position is a (type_name). The grammar can't know if the type exists:
; the tool that uses these queries should check the text of the (type_name) nodes against
; the types that the host has registered (and mark the unknown ones).

; Comments
(comment) @comment

; Keywords
[
  "function"
  "end"
  "export"
  "include"
  "import"
  "as"
  "return"
  "struct"
] @keyword

(skipped_value) @variable.builtin
(break_statement) @keyword
(continue_statement) @keyword

[
  "if"
  "elseif"
  "else"
  "then"
] @conditional

[
  "while"
  "for"
  "in"
  "do"
] @repeat

[
  "and"
  "or"
  "not"
] @keyword.operator

; Types. The container types are made of a keyword and the types that they hold: array<int, 4>,
; vector<float>, dict<string, int>. A type of a class that has types in it is a dotted (type_name),
; Entity.Flags, and the names in it are types too.
(builtin_type) @type.builtin
[
  "array"
  "vector"
  "dict"
] @type.builtin
(type_name) @type

; Literals
(nil) @constant.builtin
[
  (true)
  (false)
] @boolean
(number) @number
(string) @string
(escape_sequence) @string.escape

; Operators
[
  "="
  "+="
  "-="
  "*="
  "/="
  "+"
  "-"
  "*"
  "/"
  "%"
  ".."
  "=="
  "~="
  "<"
  "<="
  ">"
  ">="
  "&"
  "|"
  "~"
  "<<"
  ">>"
] @operator

; Punctuation
[
  ";"
  ":"
  ","
  "."
] @punctuation.delimiter

[
  "("
  ")"
  "["
  "]"
  "{"
  "}"
] @punctuation.bracket

; Names
(identifier) @variable

(dot_index_expression
  field: (identifier) @field)

; The names in a struct and in the literals: struct Particle  float life = 2.0  end, { life = 1.0 }
(struct_declaration
  name: (identifier) @type)

(struct_field
  name: (identifier) @field)

(field_initializer
  name: (identifier) @field)

(parameter
  name: (identifier) @parameter)

(function_declaration
  name: (identifier) @function)

; function_call also covers the conversions and constructors, float(x) and vec2(1.0, 2.0),
; where the name is a (builtin_type).
(function_call
  name: [
    (identifier) @function.call
    (dot_index_expression
      field: (identifier) @function.call)
    (method_index_expression
      method: (identifier) @method.call)
  ])

(import_statement
  alias: (identifier) @module)

; The names of a dotted type, Entity.Flags, are identifiers inside the (type_name): this comes after the
; rule for the identifiers so that it wins.
(type_name
  (identifier) @type)
