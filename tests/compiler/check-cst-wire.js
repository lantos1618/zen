const assert = require('node:assert/strict');
const fs = require('node:fs');

const host = fs.readFileSync('src/host/zen_host_parse.c', 'utf8');
const header = fs.readFileSync('src/host/zen_host_parse.h', 'utf8');
const compiler = fs.readFileSync('src/compiler/cst_snapshot.z', 'utf8');

// The loader handles the wire protocol before and after compilation. Inside
// the compiler, only the AST builders may depend on the snapshot interface.
const readers = new Set(['cst_snapshot.z', 'ast_module.z', 'ast_body.z', 'ast_target.z']);
for (const file of fs.readdirSync('src/compiler')) {
  if (readers.has(file) || !/\.zh?$/.test(file)) continue;
  const source = fs.readFileSync('src/compiler/' + file, 'utf8').replace(/\/\/.*$/gm, '');
  assert.doesNotMatch(source, /}\s*=\s*@pkg\.local\.cst_snapshot\b|\bCst\w*\b|\.cst\b/,
    file + ' must consume the AST through the public readers');
}

function constantGroup(group) {
  return compiler.match(new RegExp('^' + group + '\\*? = \\{([^}]*)\\}', 'm'))[1];
}

function zenConstants(group) {
  const body = constantGroup(group);
  return Object.fromEntries(Array.from(body.matchAll(/\|\s+(\w+):\s+\w+\s*=\s*(\d+)/g),
    ([, name, value]) => [name, Number(value)]));
}

function hostConstant(name) {
  return Number(header.match(new RegExp(name + ' = (\\d+)'))[1]);
}

const grammarNames = new Map(Array.from(constantGroup('GrammarName').matchAll(/\|\s+(\w+)\s*=\s*"([^"]+)"/g),
  ([, name, spelling]) => [name, spelling]));
const kindSpellings = {
  binary: 'binary_expression', parenthesized: 'parenthesized_expression', number: 'number_literal',
  mutable_marker: '::', bit_and: '&', assignment: '=', immutable_parameter: ':', return_guard: 'return_guard_statement',
  boolean: 'boolean_literal', call: 'call_expression', equality: '==', member: 'member_expression',
  bit_or: '|', shift_left: '<<', mutable_assignment: '::=', less: '<', signature: 'function_signature',
  record: 'struct_body', ffi: 'ffi_expression', string: 'string_literal', record_member: 'member_declaration',
  index: 'index_expression', add: '+', subtract: '-', logical_and: '&&', logical_or: '||',
  unary: 'unary_expression', logical_not: '!', impl: 'impl_declaration', impl_member: 'record_field',
  not_equal: '!=', constant_group: 'braced_enum_body', constant_member: 'braced_variant',
  multiply: '*', remainder: '%', variant: 'enum_body', variant_case: 'enum_variant', divide: '/',
};
const fieldSpellings = { result: 'return_type', export_marker: 'exported', callee: 'function' };
const begin = hostConstant('ZEN_CST_BEGIN_OFFSET');
const end = hostConstant('ZEN_CST_END_OFFSET');
const offsetWidth = end - begin;
const layout = {
  row_width: hostConstant('ZEN_CST_ROW_BYTES'),
  row_field_offset: hostConstant('ZEN_CST_FIELD_OFFSET'),
  row_parent_offset: hostConstant('ZEN_CST_PARENT_OFFSET'),
  row_span_offset: begin,
  row_descendants_offset: hostConstant('ZEN_CST_DESCENDANTS_OFFSET'),
  source_offset_width: offsetWidth,
  span_width: offsetWidth * 2,
};

function checkTags(group, spellings, special) {
  const values = zenConstants(group);
  const names = Object.keys(values);
  assert.equal(new Set(Object.values(values)).size, names.length, group + ' repeated code');
  for (const [name, code] of Object.entries(special)) {
    assert.equal(values[name], code, name);
    delete values[name];
  }
  const expected = Object.fromEntries(Object.keys(values).map(name => [spellings[name] ?? name, name]));
  const rule = new RegExp('spelling\\(name, GrammarName\\.(\\w+)\\) \\? ' + group + '\\.(\\w+)', 'g');
  const rows = Array.from(compiler.matchAll(rule), ([, key, name]) => [grammarNames.get(key), name]);
  assert.equal(rows.length, Object.keys(values).length, group + ' coverage');
  assert.deepEqual(Object.fromEntries(rows), expected, group);
  for (const code of Object.values(values)) assert.ok(0 < code && code < 255, group + ' reserved tag');
}

assert.deepEqual(zenConstants('CstLayout'), layout);
assert.equal(zenConstants('CstTag').unknown, 255);
assert.doesNotMatch(host, /\bWireTag\b/);
assert.match(host, /ts_language_symbol_name, zen_cst_kind_tag/);
assert.match(host, /ts_language_field_name_for_id, zen_cst_field_tag/);
checkTags('CstKind', kindSpellings, { interface_boundary: hostConstant('ZEN_CST_INTERFACE_BOUNDARY') });
checkTags('CstField', fieldSpellings, { any: 0, source_boundary: hostConstant('ZEN_CST_SOURCE_BOUNDARY_FIELD') });

console.log('Zen covers all CST spellings and matches the host row layout.');
