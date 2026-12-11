const assert = require('node:assert/strict');
const fs = require('node:fs');

const host = fs.readFileSync('src/host/zen_host_parse.cpp', 'utf8');
const header = fs.readFileSync('src/host/zen_host_parse.h', 'utf8');
const compiler = fs.readFileSync('src/compiler/syntax.zh', 'utf8');
const byteCompiler = fs.readFileSync('experiments/ir-to-c/compile_u8_binary.z', 'utf8');

function zenConstants(source, group) {
  const body = source.match(new RegExp('^' + group + '\\*? = \\{([\\s\\S]*?)^\\}', 'm'))[1];
  return Object.fromEntries(Array.from(body.matchAll(/\|\s+(\w+):\s+\w+\s*=\s*(\d+)/g),
    ([, name, value]) => [name, Number(value)]));
}

function hostTags(table) {
  const body = host.split('WireTag ' + table + '[] = {')[1].split('};')[0];
  return Object.fromEntries(Array.from(body.matchAll(/\{(\d+),\s*(?:"([^"]+)"|(\w+))\}/g),
    ([, value, spelling, constant]) => [spelling ?? constant, Number(value)]));
}

function hostConstant(name) {
  return Number(header.match(new RegExp(name + ' = (\\d+)'))[1]);
}

const kindSpellings = {
  binary: 'binary_expression', parenthesized: 'parenthesized_expression', number: 'number_literal',
  bit_and: '&', assignment: '=', immutable_parameter: ':', return_guard: 'return_guard_statement',
  boolean: 'boolean_literal', call: 'call_expression', equality: '==', member: 'member_expression',
  bit_or: '|', shift_left: '<<', mutable_assignment: '::=', less: '<', signature: 'function_signature',
  record: 'struct_body', ffi: 'ffi_binding', string: 'string_literal', record_member: 'member_declaration',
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
  source_offset_width: offsetWidth,
  span_width: offsetWidth * 2,
};

function checkTags(group, expected, spellings) {
  const values = zenConstants(compiler, group);
  const bySpelling = Object.fromEntries(Object.entries(values).map(([name, value]) => [spellings[name] ?? name, value]));
  assert.deepEqual(bySpelling, expected, group);
}

assert.deepEqual(zenConstants(compiler, 'CstLayout'), layout);
checkTags('CstKind', { ...hostTags('kinds'), interface_boundary: hostConstant('ZEN_CST_INTERFACE_BOUNDARY') }, kindSpellings);
checkTags('CstField', { ...hostTags('fields'), any: 0 }, fieldSpellings);

for (const group of ['CstKind', 'CstField', 'CstLayout']) {
  const values = zenConstants(compiler, group);
  for (const [name, value] of Object.entries(zenConstants(byteCompiler, group))) {
    assert.equal(value, values[name], 'byte compiler ' + group + '.' + name);
  }
}

console.log('Host, compiler, and byte probe agree on CST row encodings.');
