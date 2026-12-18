/**
 * @file Tree-sitter grammar for C4, the Detonator scripting language.
 *
 * Written from the lexer and the parser in script/lexer.cpp and script/parser.cpp.
 * The grammar describes the syntax only. Whether a name in a type position is a type that
 * the host has registered is not known here: such a name is a `type_name` node and the tool that
 * uses the tree checks it against the type registry.
 */

/// <reference types="tree-sitter-cli/dsl" />
// @ts-check

// The bitwise operators are in the order of Lua: | binds the loosest, then ~ (xor), then &, then the shifts,
// and all of them bind tighter than the comparisons (unlike in C) and looser than the concatenation.
const PREC = {
  OR: 1,
  AND: 2,
  COMPARE: 3,
  BIT_OR: 4,
  BIT_XOR: 5,
  BIT_AND: 6,
  SHIFT: 7,
  CONCAT: 8,
  ADD: 9,
  MULTIPLY: 10,
  UNARY: 11,
  CAST: 12,
  POSTFIX: 13,
};

const BUILTIN_TYPES = [
  'bool', 'int', 'unsigned', 'float', 'double', 'string',
  'vec2', 'vec3', 'vec4', 'mat2', 'mat3', 'mat4',
];

/** @param {RuleOrLiteral} rule */
const commaSep1 = (rule) => seq(rule, repeat(seq(',', rule)));

const KEYWORDS = [
  'and', 'as', 'break', 'continue', 'do', 'else', 'elseif', 'end', 'export', 'false', 'for',
  'function', 'if', 'import', 'in', 'include', 'nil', 'not', 'or', 'return', 'struct', 'then',
  'true', 'while',
];

// array<T, 4>, vector<T> and dict<K, V>. They are reserved words like the built-in types.
const CONTAINER_TYPES = ['array', 'vector', 'dict'];

module.exports = grammar({
  name: 'c4',

  extras: ($) => [/\s/, $.comment],

  word: ($) => $.identifier,

  // The keywords and the names of the built-in types can't be used as names anywhere, the
  // same as in the compiler's lexer. (Without this a keyword that is not valid in the
  // current position is taken as an identifier.)
  reserved: {
    global: (_) => [...KEYWORDS, ...BUILTIN_TYPES, ...CONTAINER_TYPES],
  },

  // `Entity.Flags f = ...` is a declaration and `a.b = 1` is an assignment: both start with a name, a dot
  // and a name, the next token tells which one it is.
  conflicts: ($) => [[$.dotted_type_name, $._expression]],

  rules: {
    // A script is a list of declarations. A ';' is allowed anywhere that a declaration can be.
    source_file: ($) =>
      repeat(
        choice(
          $.include_statement,
          $.import_statement,
          $.function_declaration,
          $.struct_declaration,
          $.variable_declaration,
          ';',
        ),
      ),

    // --- declarations ---

    // include('common')
    include_statement: ($) =>
      seq('include', '(', field('path', $.string), ')'),

    // import('Class') as Alias
    import_statement: ($) =>
      seq(
        'import',
        '(',
        field('module', $.string),
        ')',
        optional(seq('as', field('alias', $.identifier))),
      ),

    // export function Name(Type a, Type b) : Type ... end
    function_declaration: ($) =>
      seq(
        optional(field('export', 'export')),
        'function',
        field('name', $.identifier),
        field('parameters', $.parameters),
        optional(seq(':', field('return_type', $._type))),
        optional(field('body', $.block)),
        'end',
      ),

    parameters: ($) =>
      seq('(', optional(commaSep1($.parameter)), ')'),

    parameter: ($) =>
      seq(field('type', $._type), field('name', $.identifier)),

    // struct Name  Type field  Type field = default  end
    struct_declaration: ($) =>
      seq('struct', field('name', $.identifier), repeat($.struct_field), 'end'),

    struct_field: ($) =>
      seq(
        field('type', $._type),
        field('name', $.identifier),
        optional(seq('=', field('default', $._expression))),
      ),

    // Type name [= expression]
    variable_declaration: ($) =>
      seq(
        field('type', $._type),
        field('name', $.identifier),
        optional(seq('=', field('value', $._expression))),
      ),

    // A type is one of the built-in types, a container, a struct of the script or the name of a type that the
    // host defines, for example Entity or Entity.Flags (an enum of a class). The grammar can't tell whether
    // such a name exists, that is up to the user of the syntax tree: look at the `type_name` nodes.
    _type: ($) =>
      choice(
        $.builtin_type,
        $.array_type,
        $.vector_type,
        $.dict_type,
        alias($.identifier, $.type_name),
        alias($.dotted_type_name, $.type_name),
      ),

    // Entity.Flags
    dotted_type_name: ($) => seq($.identifier, repeat1(seq('.', $.identifier))),

    // array<Type, 4>. (The tokens > and >> are told apart by the parser: only a > is valid after a type.)
    array_type: ($) =>
      seq('array', '<', field('element', $._type), ',', field('size', $.number), '>'),

    // vector<Type>
    vector_type: ($) => seq('vector', '<', field('element', $._type), '>'),

    // dict<Key, Type>
    dict_type: ($) =>
      seq('dict', '<', field('key', $._type), ',', field('value', $._type), '>'),

    builtin_type: (_) => choice(...BUILTIN_TYPES),

    // --- statements ---

    // The statements, and a return statement that can only be the last one.
    // A block is never empty: where a block can be empty it is optional.
    block: ($) =>
      choice(
        seq(repeat1($._statement), optional($.return_statement)),
        $.return_statement,
      ),

    _statement: ($) =>
      choice(
        ';',
        $.variable_declaration,
        $.multi_declaration,
        $.assignment_statement,
        // `f()` followed by `(g)(x)` is a call of the result of f (like in Lua), not two statements.
        prec(-1, $.function_call),
        $.if_statement,
        $.while_statement,
        $.for_statement,
        $.for_in_statement,
        $.break_statement,
        $.continue_statement,
      ),

    // The values of a function of the host that gives several values: bool ok, float mass = Physics:FindMass(node)
    // A value that is not wanted is skipped with _ : _, float mass = f()
    multi_declaration: ($) =>
      seq(
        $._declared_value,
        repeat1(seq(',', $._declared_value)),
        '=',
        field('value', $._expression),
      ),

    _declared_value: ($) => choice($.declared_variable, $.skipped_value),

    declared_variable: ($) =>
      seq(field('type', $._type), field('name', $.identifier)),

    skipped_value: (_) => '_',

    // target = value, target += value ...
    // The compiler only accepts a variable or a field of a variable as the target of
    // the compound assignments, the grammar doesn't make the difference.
    assignment_statement: ($) =>
      seq(
        field('target', choice($.identifier, $.dot_index_expression, $.bracket_index_expression)),
        field('operator', choice('=', '+=', '-=', '*=', '/=')),
        field('value', $._expression),
      ),

    break_statement: (_) => 'break',

    continue_statement: (_) => 'continue',

    return_statement: ($) =>
      seq('return', optional(field('value', $._expression)), repeat(';')),

    if_statement: ($) =>
      seq(
        'if',
        field('condition', $._expression),
        'then',
        optional(field('consequence', $.block)),
        repeat(field('alternative', $.elseif_statement)),
        optional(field('alternative', $.else_statement)),
        'end',
      ),

    elseif_statement: ($) =>
      seq(
        'elseif',
        field('condition', $._expression),
        'then',
        optional(field('consequence', $.block)),
      ),

    else_statement: ($) => seq('else', optional(field('body', $.block))),

    while_statement: ($) =>
      seq(
        'while',
        field('condition', $._expression),
        'do',
        optional(field('body', $.block)),
        'end',
      ),

    // for int i = start, last [, step] do ... end
    for_statement: ($) =>
      seq(
        'for',
        field('type', $._type),
        field('name', $.identifier),
        '=',
        field('start', $._expression),
        ',',
        field('end', $._expression),
        optional(seq(',', field('step', $._expression))),
        'do',
        optional(field('body', $.block)),
        'end',
      ),

    // for Entity e in list do ... end, and for K key, V value in dict do ... end
    for_in_statement: ($) =>
      seq(
        'for',
        field('type', $._type),
        field('name', $.identifier),
        optional(seq(',', field('value_type', $._type), field('value_name', $.identifier))),
        'in',
        field('iterable', $._expression),
        'do',
        optional(field('body', $.block)),
        'end',
      ),

    // --- expressions ---

    _expression: ($) =>
      choice(
        $.nil,
        $.true,
        $.false,
        $.number,
        $.string,
        $.identifier,
        $.parenthesized_expression,
        $.object_literal,
        $.dot_index_expression,
        $.bracket_index_expression,
        $.function_call,
        $.binary_expression,
        $.unary_expression,
        $.cast_expression,
      ),

    nil: (_) => 'nil',
    true: (_) => 'true',
    false: (_) => 'false',

    parenthesized_expression: ($) =>
      seq('(', field('expression', $._expression), ')'),

    // table.field
    dot_index_expression: ($) =>
      prec.left(
        PREC.POSTFIX,
        seq(
          field('table', $._expression),
          '.',
          field('field', $.identifier),
        ),
      ),

    // table[index], also the key of a dict
    bracket_index_expression: ($) =>
      prec.left(
        PREC.POSTFIX,
        seq(
          field('table', $._expression),
          '[',
          field('index', $._expression),
          ']',
        ),
      ),

    // { name = value, ... }, Type{ name = value }, { 1, 2, 3 }, array<int, 2>{ 1, 2 } and { [key] = value }.
    // The type that is written before the brace is a name or a container type.
    //
    // A name that is followed by a brace is the type of the literal (the compiler reads it the same way): that
    // wins over the end of an expression.
    object_literal: ($) =>
      prec(
        1,
        seq(
          optional(
            field(
              'type',
              choice(alias($.identifier, $.type_name), $.array_type, $.vector_type, $.dict_type),
            ),
          ),
          '{',
          optional(seq(commaSep1($._object_item), optional(','))),
          '}',
        ),
      ),

    _object_item: ($) => choice($.field_initializer, $.key_initializer, $._expression),

    // name = value
    field_initializer: ($) =>
      seq(field('name', $.identifier), '=', field('value', $._expression)),

    // [key] = value
    key_initializer: ($) =>
      seq('[', field('key', $._expression), ']', '=', field('value', $._expression)),

    // widget as PushButton: the reference as a reference to a class that derives from the class of the
    // reference. It binds tighter than the unary operators and looser than the postfix ones: the compiler
    // doesn't take a . : [ or ( after it, the cast is put in parentheses first.
    cast_expression: ($) =>
      prec.left(
        PREC.CAST,
        seq(
          field('value', $._expression),
          'as',
          field('type', alias($.identifier, $.type_name)),
        ),
      ),

    // object:Method
    method_index_expression: ($) =>
      prec.left(
        PREC.POSTFIX,
        seq(
          field('table', $._expression),
          ':',
          field('method', $.identifier),
        ),
      ),

    // f(a), object:Method(a), table.f(a), and vec2(1.0, 2.0), float(i) where the name of a
    // built-in type makes or converts a value.
    function_call: ($) =>
      prec.left(
        PREC.POSTFIX,
        seq(
          field(
            'name',
            choice($._expression, $.method_index_expression, $.builtin_type),
          ),
          field('arguments', $.arguments),
        ),
      ),

    arguments: ($) => seq('(', optional(commaSep1($._expression)), ')'),

    unary_expression: ($) =>
      prec(
        PREC.UNARY,
        seq(field('operator', choice('-', 'not', '~')), field('operand', $._expression)),
      ),

    binary_expression: ($) => {
      /** @type {Array<[number, RuleOrLiteral]>} */
      const left = [
        [PREC.OR, 'or'],
        [PREC.AND, 'and'],
        [PREC.COMPARE, choice('<', '<=', '==', '~=', '>=', '>')],
        [PREC.BIT_OR, '|'],
        [PREC.BIT_XOR, '~'],
        [PREC.BIT_AND, '&'],
        [PREC.SHIFT, choice('<<', '>>')],
        [PREC.ADD, choice('+', '-')],
        [PREC.MULTIPLY, choice('*', '/', '%')],
      ];
      return choice(
        ...left.map(([precedence, operator]) =>
          prec.left(
            precedence,
            seq(
              field('left', $._expression),
              field('operator', operator),
              field('right', $._expression),
            ),
          ),
        ),
        // The concatenation is right associative.
        prec.right(
          PREC.CONCAT,
          seq(
            field('left', $._expression),
            field('operator', '..'),
            field('right', $._expression),
          ),
        ),
      );
    },

    // --- tokens ---

    identifier: (_) => /[a-zA-Z_][a-zA-Z0-9_]*/,

    // 12  12u  0xFF  0xFFu  1.5  1.  .5  1e3  2.5e-3
    number: (_) =>
      token(
        choice(
          /0[xX][0-9a-fA-F]+[uU]?/,
          /[0-9]+[uU]?/,
          /([0-9]+\.[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?/,
          /[0-9]+[eE][+-]?[0-9]+/,
        ),
      ),

    // 'text' or "text", on one line, with the escapes \n \t \r \0 \\ \' \"
    string: ($) =>
      choice(
        seq("'", repeat(choice(alias(/[^'\\\n]+/, $.string_content), $.escape_sequence)), "'"),
        seq('"', repeat(choice(alias(/[^"\\\n]+/, $.string_content), $.escape_sequence)), '"'),
      ),

    escape_sequence: (_) => token.immediate(/\\[ntr0\\'"]/),

    // -- one line   and   --[[ many lines ]]
    // A line comment can't start with [[ since that is a block comment.
    comment: (_) =>
      token(
        choice(
          /--(\[?[^\[\n][^\n]*)?\[?/,
          /--\[\[([^\]]|\][^\]])*\]\]/,
        ),
      ),
  },
});
