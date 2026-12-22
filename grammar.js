/// <reference types="tree-sitter-cli/dsl" />
// @ts-check

const PREC = {
  match: 0,
  consume: 1,
  union: 2,
  or: 3,
  and: 4,
  equality: 5,
  comparison: 6,
  bitwise_or: 7,
  bitwise: 8,
  additive: 9,
  multiplicative: 10,
  unary: 11,
  call: 12,
  member: 13,
};

/** @param {RuleOrLiteral} rule */
const comma_sep1 = (rule) => seq(rule, repeat(seq(',', rule)));

/** @param {RuleOrLiteral} rule */
const comma_list = (rule) => optional(seq(comma_sep1(rule), optional(',')));

module.exports = grammar({
  name: 'zen',

  word: ($) => $.identifier,

  reserved: { global: () => ['void'] },

  extras: ($) => [/\s/, $.line_comment, $.block_comment],

  conflicts: ($) => [
    [$.enum_variant, $._callee],
    [$.enum_variant, $._expression],
    [$.generic_type, $._expression, $._callee],
    [$.generic_type, $._single_type],
    [$._single_type, $._expression],
    [$.declaration_name, $._binding_target],
    [$.declaration_name, $._expression],
    [$.declaration_name, $._expression, $._callee],
    [$.parameter, $._expression],
    [$._expression, $._callee],
    [$._binding_target, $.deferred_statement],
    [$.function, $.function_signature],
    [$.declaration_name, $.braced_variant],
    [$.match_expression, $.match_arm],
  ],

  rules: {
    source_file: ($) => repeat($._module_item),

    _module_item: ($) =>
      choice($.declaration, $.impl_declaration, $.import_declaration),

    declaration_name: ($) =>
      seq(
        field('name', $.identifier),
        optional(field('exported', $.export_marker)),
        optional(field('type_parameters', $.type_parameters)),
      ),

    export_marker: (_) => '*',

    declaration: ($) =>
      seq(
        field('name', $.declaration_name),
        choice(
          prec(1, seq(
            field('operator', ':'),
            field('value', choice($.function_signature, $.struct_body)),
            optional(seq('=', field('initializer', $._expression))),
          )),
          seq(
            optional(seq(':', field('type', $._type))),
            field('operator', choice('=', '::=')),
            field('value', $._declaration_value),
          ),
        ),
      ),

    _declaration_value: ($) =>
      choice(
        $.struct_body,
        $.braced_enum_body,
        $.enum_body,
        $.inline_function,
        $.generic_type,
        $._expression,
      ),

    ffi_expression: ($) =>
      seq(
        'ffi', '(',
        optional(seq('.', field('host', $.identifier), ',')),
        field('adapter', choice($.c_symbol, $.js_import, $.gpu_intrinsic)), optional(','), ')',
      ),

    c_symbol: ($) =>
      seq('c', '.', 'symbol', '(', optional(seq(field('header', $.string_literal), ',')),
          field('symbol', $.string_literal), ')'),

    gpu_intrinsic: ($) =>
      seq('gpu', '.', 'intrinsic', '(', field('symbol', $.string_literal), ')'),

    js_import: ($) =>
      seq('js', '.', 'import', '(', field('module', $.string_literal),
          optional(seq(',', field('symbol', $.string_literal))), ')'),

    import_declaration: ($) =>
      seq(
        '{',
        comma_sep1(field('name', $.import_name)),
        optional(','),
        '}',
        '=',
        field('module', choice($.builtin_path, $.local_path, $.local_root,
                              $.remote_path, $.std_path, $.match_expression, $.call_expression)),
      ),

    import_name: ($) =>
      seq(
        field('name', $.identifier),
        optional(field('exported', $.export_marker)),
      ),

    builtin_path: (_) => '@pkg.builtin',

    local_path: ($) => seq('@pkg', '.', 'local', '.', $.identifier),
    local_root: ($) => seq('@pkg', '.', alias('local', $.identifier)),
    remote_path: ($) => seq('@pkg', '.', 'remote', '.', $.identifier),
    std_path: ($) => seq('@pkg', '.', 'std', '.', $.identifier),

    // Allow other names here so the AST reader can report ExpectedImpl.
    impl_declaration: ($) =>
      seq(
        field('target', $.identifier),
        '.',
        field('method', $.identifier),
        '(',
        optional(seq(field('trait', $._type), ',')),
        field('body', $.impl_body),
        optional(','),
        ')',
      ),

    impl_body: ($) =>
      seq('{', repeat(seq(choice($.record_field, $.impl_signature), optional(','))), '}'),

    impl_signature: ($) =>
      seq(field('name', $.declaration_name), ':', field('value', $.function_signature)),

    struct_body: ($) =>
      seq('{', repeat(seq($.member_declaration, optional(','))), '}'),

    // : introduces an immutable member; :: introduces a mutable member.
    // A signature after = is also used when binding a foreign symbol.
    member_declaration: ($) =>
      seq(
        field('name', $.declaration_name),
        choice(
          seq(
            field('mutability', choice(':', '::')),
            field('type', $._single_type),
            optional(seq('=', field('value', $._expression))),
          ),
          seq(
            field('operator', choice('=', '::=')),
            field('value', choice($.function_signature, $.function)),
          ),
        ),
      ),

    // A single variant needs a leading | to distinguish it from an expression.
    enum_body: ($) =>
      prec.dynamic(1, choice(
        seq('|', $.enum_variant, repeat(seq('|', $.enum_variant))),
        seq($.enum_variant, repeat1(seq('|', $.enum_variant))),
      )),

    enum_variant: ($) =>
      prec.right(
        seq(
          field('name', $.identifier),
          optional(field('payload', $.variant_payload)),
          optional(seq('=', field('discriminant', $._discriminant))),
        ),
      ),

    variant_payload: ($) =>
      choice(seq(':', field('type', $._single_type)), seq('(', field('type', $._type), ')')),

    // Parenthesize bitwise | inside an enum discriminant.
    _discriminant: ($) => prec.left(PREC.bitwise_or, $._expression),

    braced_enum_body: ($) =>
      seq(
        '{',
        choice(
          seq('|', $.braced_variant, repeat(seq('|', $.braced_variant))),
          seq($.braced_variant, repeat1(seq('|', $.braced_variant))),
        ),
        optional(seq(',', repeat(seq($.member_declaration, optional(','))))),
        '}',
      ),

    braced_variant: ($) =>
      seq(
        field('name', $.identifier),
        optional(seq(':', field('payload', $._single_type))),
        optional(seq('=', field('discriminant', $._discriminant))),
      ),

    block: ($) =>
      seq(
        '{',
        repeat($._statement),
        optional(field('value', $._expression)),
        '}',
      ),

    _statement: ($) =>
      choice(
        $.declaration_statement,
        $.let_statement,
        $.deferred_statement,
        $.expression_statement,
        $.return_guard_statement,
        $.while_statement,
        $.block,
      ),

    while_statement: ($) =>
      seq('while', '(', field('condition', $._expression), ',', field('body', $.block), optional(','), ')', ';'),

    declaration_statement: ($) =>
      seq(
        field('name', $.declaration_name),
        field('operator', choice('=', '::=')),
        field('value', choice($.struct_body, $.braced_enum_body, $.enum_body, $.function, $.function_signature)),
      ),

    let_statement: ($) =>
      seq(
        field('target', $._binding_target),
        choice(
          seq(
            optional(seq(':', field('type', $._type))),
            field('operator', choice('=', '::=')),
          ),
          seq('::', optional(field('type', $._type)), field('operator', '=')),
        ),
        field('value', $._expression),
        ';',
      ),

    deferred_statement: ($) =>
      seq(
        field('name', $.identifier),
        field('marker', choice(':', '::')),
        field('type', $._type),
        ';',
      ),

    _binding_target: ($) =>
      choice($.identifier, $.member_expression, $.index_expression),

    expression_statement: ($) => seq($._expression, ';'),

    return_guard_statement: ($) =>
      prec.right(PREC.match, seq(
        field('condition', $._expression), '?',
        optional(seq(field('pattern', $.guard_pattern), '=>')),
        field('value', choice($.block, $._expression)), $._guard_end,
      )),

    guard_pattern: ($) =>
      seq('.', field('name', $.identifier), '(', field('binder', $.identifier), ')'),

    // End the guard at the newline so the next line's '(' cannot turn its value into a callee.
    _guard_end: (_) => token(prec(1, /\r?\n/)),

    function: ($) =>
      prec.dynamic(
        1,
        prec.right(
          seq(
            optional(field('type_parameters', $.type_parameters)),
            field('parameters', $.parameters),
            optional(field('return_type', $._type)),
            field('body', $.block),
          ),
        ),
      ),

    inline_function: ($) => prec(2, seq('inline', $.function)),

    function_signature: ($) =>
      seq(
        optional(field('type_parameters', $.type_parameters)),
        field('parameters', $.parameters),
        field('return_type', $._type),
      ),

    parameters: ($) => seq('(', comma_list($.parameter), ')'),

    parameter: ($) =>
      seq(
        field('name', $.identifier),
        optional(
          seq(
            field('mutability', choice(':', '::')),
            field('type', $._type),
          ),
        ),
      ),

    type_parameters: ($) => seq('<', comma_sep1($.type_parameter), '>'),

    type_parameter: ($) =>
      seq(
        field('name', $.identifier),
        optional(seq(':', field('bound', $.type_bound))),
      ),

    type_bound: ($) => seq($._type, repeat(seq('+', $._type))),

    _type: ($) => choice($._single_type, $.union_type),

    _single_type: ($) =>
      choice(
        $.identifier,
        $.generic_type,
        $.array_type,
        $.function_signature,
        $.unit,
        $.inferred_type,
        $.variadic_type,
      ),

    generic_type: ($) =>
      seq(field('name', $.identifier), field('arguments', $.type_arguments)),

    type_arguments: ($) => seq('<', comma_sep1(choice($._type, $.number_literal)), '>'),

    // A fixed length needs a compile-time value.
    array_type: ($) =>
      seq(
        '[',
        field('element', $._type),
        ',',
        field('length', $._expression),
        ']',
      ),

    union_type: ($) =>
      prec.left(
        PREC.union,
        seq(field('left', $._type), '|', field('right', $._type)),
      ),

    inferred_type: (_) => '_',

    variadic_type: (_) => '...',

    _expression: ($) =>
      choice(
        $.identifier,
        $.local_path,
        $.remote_path,
        $.std_path,
        $.number_literal,
        $.string_literal,
        $.char_literal,
        $.boolean_literal,
        $.unit,
        $.ffi_expression,
        $.scope_expression,
        $.meta_expression,
        $.parenthesized_expression,
        $.array_literal,
        $.fixed_array_expression,
        $.function,
        $.try_expression,
        $.call_expression,
        $.member_expression,
        $.index_expression,
        $.unary_expression,
        $.binary_expression,
        $.comptime_expression,
        $.consume_expression,
        $.match_expression,
      ),

    parenthesized_expression: ($) => seq('(', $._expression, ')'),

    unit: (_) => 'void',

    scope_expression: (_) => '@scope',

    meta_expression: ($) =>
      seq('@meta', '(', field('argument', $._meta_argument), ')'),

    _meta_argument: ($) => choice($.typed_meta_argument, $._expression),

    typed_meta_argument: ($) =>
      seq(field('name', $.identifier), ':', field('type', $._type)),

    array_literal: ($) => seq('[', comma_list($._expression), ']'),

    fixed_array_expression: ($) =>
      prec.dynamic(
        1,
        seq(field('type', $.array_type), field('arguments', $.arguments)),
      ),

    try_expression: ($) =>
      prec.dynamic(
        2,
        prec(
          PREC.call,
          seq(
            field('operand', $._expression),
            '.',
            field('operator', alias('try', $.identifier)),
            '(',
            optional(field('error', $._expression)),
            ')',
          ),
        ),
      ),

    // Calls use static precedence. Dynamic call scores would accumulate across
    // A(T) | B(U) and override the enum alternative's dynamic precedence.
    call_expression: ($) =>
      prec(
        PREC.call,
        seq(
          field('function', $._callee),
          optional(field('type_arguments', $.type_arguments)),
          field('arguments', $.arguments),
        ),
      ),

    _callee: ($) =>
      choice(
        $.identifier,
        $.member_expression,
        $.call_expression,
        $.index_expression,
        $.parenthesized_expression,
        $.ffi_expression,
        $.scope_expression,
        $.meta_expression,
      ),

    arguments: ($) =>
      seq(
        '(',
        comma_list(
          choice($.named_argument, $.record, $.match_block, $._expression),
        ),
        ')',
      ),

    named_argument: ($) =>
      seq(field('name', $.identifier), ':', field('value', $._expression)),

    record: ($) => seq('{', repeat(seq($.record_field, optional(','))), '}'),

    record_field: ($) =>
      seq(
        field('name', $.declaration_name),
        choice(
          seq(':', field('value', $._expression)),
          seq(
            field('operator', choice('=', '::=')),
            field('value', choice($.function_signature, $._expression)),
          ),
        ),
      ),

    match_block: ($) =>
      seq('{', repeat1(seq($.match_arm, optional(','))), '}'),

    match_expression: ($) =>
      prec.right(
        PREC.match,
        seq(field('subject', $._expression), '?', repeat1(field('arm', $.match_branch))),
      ),

    // A bare wildcard explicitly does nothing for the remaining cases.
    match_branch: ($) =>
      seq($._match_bar, choice($.match_arm, field('pattern', $.wildcard_pattern))),

    // At an arm boundary, a single bar separates arms. Parentheses permit bitwise OR.
    _match_bar: (_) => token(prec(1, '|')),

    match_arm: ($) =>
      seq(
        field('pattern', $._pattern),
        '=>',
        field('value', choice($.block, $._expression)),
      ),

    _pattern: ($) =>
      choice(
        $.wildcard_pattern,
        $.destructure_pattern,
        $.path_pattern,
        $.number_literal,
        $.string_literal,
        $.char_literal,
        $.boolean_literal,
      ),

    wildcard_pattern: (_) => '_',

    destructure_pattern: ($) =>
      seq(field('name', $.path_pattern), '(', field('binder', $._pattern), ')'),

    path_pattern: ($) => seq(optional('.'), $.identifier, repeat(seq('.', $.identifier))),

    member_expression: ($) =>
      prec.left(
        PREC.member,
        seq(
          field('object', $._expression),
          '.',
          field('property', $.identifier),
        ),
      ),

    index_expression: ($) =>
      prec.left(
        PREC.call,
        seq(
          field('array', $._expression),
          '[',
          field('index', $._expression),
          ']',
        ),
      ),

    unary_expression: ($) =>
      prec.right(
        PREC.unary,
        seq(
          field('operator', choice('!', '-', '&', '~')),
          field('operand', $._expression),
        ),
      ),

    consume_expression: ($) =>
      prec.right(PREC.consume, seq('consume', field('value', $._expression))),

    comptime_expression: ($) =>
      prec.right(PREC.consume, seq('comptime', field('value', $._expression))),

    binary_expression: ($) => {
      const table = [
        [PREC.or, '||'],
        [PREC.and, '&&'],
        [PREC.equality, '=='],
        [PREC.equality, '!='],
        [PREC.comparison, '<'],
        [PREC.comparison, '>'],
        [PREC.comparison, '<='],
        [PREC.comparison, '>='],
        [PREC.bitwise, '&'],
        [PREC.bitwise_or, '|'],
        [PREC.bitwise, '^'],
        [PREC.bitwise, '<<'],
        [PREC.bitwise, '>>'],
        [PREC.additive, '+'],
        [PREC.additive, '-'],
        [PREC.additive, '+%'],
        [PREC.additive, '-%'],
        [PREC.multiplicative, '*'],
        [PREC.multiplicative, '/'],
        [PREC.multiplicative, '%'],
        [PREC.multiplicative, '*%'],
      ];

      return choice(
        ...table.map(([precedence, operator]) =>
          prec.left(
            /** @type {number} */ (precedence),
            seq(
              field('left', $._expression),
              field('operator', operator === '||'
                ? alias(token(prec(1, '||')), '||')
                : /** @type {string} */ (operator)),
              field('right', $._expression),
            ),
          ),
        ),
      );
    },

    identifier: (_) => /[A-Za-z_][A-Za-z0-9_]*/,

    number_literal: (_) =>
      token(
        choice(
          /0[xX][0-9a-fA-F]+/,
          seq(/[0-9]+/, optional(seq('.', /[0-9]+/))),
        ),
      ),

    boolean_literal: (_) => choice('true', 'false'),

    // Keep each string inside one token so extras cannot consume its contents.
    string_literal: (_) =>
      token(choice(
        seq('"', repeat(choice(seq('\\', /[^\n]/), /[^"\\\n]/)), '"'),
        seq('"""', /([^"\\]|\\[^\n]|"(\\[^\n]|[^"\\])|""(\\[^\n]|[^"\\]))*/, '"""'),
      )),

    // Byte width and escape validity require semantic checking.
    char_literal: (_) =>
      token(seq("'", choice(seq('\\', /[^\n]/), /[^'\\\n]/), "'")),

    line_comment: (_) => token(seq('//', /[^\n]*/)),

    // Block comments do not nest.
    block_comment: (_) => token(seq('/*', /[^*]*\*+([^/*][^*]*\*+)*/, '/')),
  },
});
