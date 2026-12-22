const assert = require("node:assert/strict");
const { spawnSync } = require("node:child_process");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { interpretIR, IRTrap } = require("../../dev/ir/interpreter");

const compilers = process.argv.slice(2);
assert.equal(compilers.length, 2);
const fixture = (name) => path.join(__dirname, name);
const work = fs.mkdtempSync(path.join(os.tmpdir(), "zen-ir-check-"));

function run(compiler, args, input) {
    const result = spawnSync(compiler, args, { encoding: "utf8", input });
    if (result.error) throw result.error;
    return result;
}

function emit(compiler, source, ...args) {
    const result = run(compiler, ["--emit=ir", fixture(source), ...args]);
    assert.equal(result.status, 0, result.stderr);
    assert.equal(result.stderr, "");
    return result.stdout;
}

function functionBody(ir, name) {
    const header = new RegExp(`^fn f[0-9]+ ${name}\\(`, "m");
    const start = ir.search(header);
    assert.notEqual(start, -1, `missing function ${name}`);
    return ir.slice(start).split("\n\n", 1)[0];
}

function loops(body) {
    return Array.from(body.matchAll(/^  (s\d+): loop (v\d+) then (s\d+) else (s\d+)$/gm),
        ([, id, test, bodyStart, exit]) => ({ id, test, bodyStart, exit }));
}

function assertControlFlow(ir) {
    assert.match(ir, /^type t\d+ = variant Choice \{0 A: usize, 1 B, 2 C: usize, 3 D, 4 E\}$/m);
    const nested = functionBody(ir, "trace_nested_loops");
    const nestedLoops = loops(nested);
    assert.equal(nestedLoops.length, 2);
    const [outer, inner] = nestedLoops;
    assert.match(nested, new RegExp(`^  ${outer.bodyStart}: let mut inner@.* next ${inner.id}$`, "m"));
    assert.match(nested, new RegExp(`^  ${inner.bodyStart}: eval v[0-9]+ next s[0-9]+$`, "m"));
    assert.match(nested, new RegExp(`^  ${inner.exit}: eval v[0-9]+ next s[0-9]+$`, "m"));
    assert.match(nested, new RegExp(`^  ${outer.exit}: return v[0-9]+$`, "m"));
    assert.match(nested, new RegExp(`^  s[0-9]+: set inner@.* next ${inner.id}$`, "m"));
    assert.match(nested, new RegExp(`^  s[0-9]+: set outer@.* next ${outer.id}$`, "m"));
    assert.match(nested, /^  s\d+: if v\d+ then return v\d+ else s\d+$/m);
    const emptyLoops = loops(functionBody(ir, "trace_empty_loop"));
    assert.equal(emptyLoops.length, 1);
    assert.equal(emptyLoops[0].bodyStart, emptyLoops[0].id);

    const variant = functionBody(ir, "trace_variant_match");
    assert.match(variant, /^  s\d+: match_variant v\d+\n    case 2 bind payload@\d+: usize -> return v\d+\n    case 0 -> return v\d+\n    case 1, 3, 4 -> return v\d+$/m);
    const optional = functionBody(ir, "trace_optional_match");
    assert.match(optional, / = select present v\d+ bind amount@\d+: usize then v\d+ else v\d+/);
    const boolean = functionBody(ir, "trace_boolean_match");
    assert.match(boolean, /^  s\d+: if v\d+ then return v\d+ else s\d+$/m);

    const fallible = functionBody(ir, "run_fallible_loop");
    const fallibleLoops = loops(fallible);
    assert.equal(fallibleLoops.length, 1);
    const attempt = fallible.match(/^    (v\d+): t\d+ = try v\d+ \[return err as t\d+\]/m);
    assert.ok(attempt, "missing the fallible loop's error edge");
    assert.match(fallible, new RegExp(`^    ${fallibleLoops[0].test}: bool = field ${attempt[1]} slot 0 .*eval first ${attempt[1]}`, "m"));
    const result = functionBody(ir, "trace_fallible_loop");
    assert.match(result, /^  s\d+: match_result v\d+\n    ok bind result@\d+: t\d+ -> return v\d+\n    err bind error@\d+: t\d+ -> return v\d+$/m);
}

function assertCalls(ir) {
    const native = ir.match(/^extern fn (f\d+) write_slice\(.* = c\.symbol\("zen_host_file\.h", "zen_host_write_slice"\)$/m);
    const keepRight = ir.match(/^fn (f\d+) keep_right\(/m);
    assert.ok(native && keepRight, "missing call targets");
    const body = functionBody(ir, "write_guarded_in_order");
    const literal = ir.match(/^const (@s\d+): \[2\]u8 = "L\\00"$/m);
    assert.ok(literal);
    assert.ok(body.includes(" = slice " + literal[1] + " "));
    const calls = [...body.matchAll(new RegExp(`^    (v[0-9]+): bool = call ${native[1]}\\(`, "gm"))];
    assert.equal(calls.length, 4);
    assert.match(body, new RegExp(`call ${keepRight[1]}\\(${calls[1][1]} \\[capture bool\\], ${calls[2][1]}\\)`));
}

function assertInterpretedCalls(ir) {
    let trace = "";
    const run = interpretIR(ir, new Map([["zen_host_write_slice", (_, bytes) => {
        trace += Buffer.from(bytes).toString("latin1");
        return true;
    }]]));
    assert.equal(run("write_in_order", 0n), true);
    assert.equal(trace, "L\0R");
    trace = "";
    assert.equal(run("check_result_try", 0n, false, 43n), true);
    assert.equal(trace, "PAT");
    trace = "";
    assert.equal(run("check_result_try", 0n, true, 99n), true);
    assert.equal(trace, "PATBFCS");
    trace = "";
    assert.equal(run("check_try_logical", 0n, false, false, false), true);
    assert.equal(trace, "");
}

function assertRejection(compiler, source, message, input) {
    const fileArgs = input === undefined ? [fixture(source)] : [];
    const generated = run(compiler, ["--emit=c", ...fileArgs], input);
    const ir = run(compiler, ["--emit=ir", ...fileArgs], input);
    assert.equal(generated.status, 1, generated.stderr);
    assert.equal(ir.status, 1, ir.stderr);
    assert.match(ir.stderr, message);
    assert.equal(ir.stderr, generated.stderr);
    assert.equal(generated.stdout, "");
    assert.equal(ir.stdout, "");
}

function assertCompileTimeEmit(compiler) {
    const source = `
add = (x: usize, y: usize) usize { x + y }
artifact* = () Slice<u8> {
    first = @meta(add).emit(Output.TextIr);
    second = @meta(add).emit(Output.TextIr);
    first.len() == second.len() ? second
    ""
}
`;
    const ir = run(compiler, ["--emit=ir"], source);
    assert.equal(ir.status, 0, ir.stderr);
    const bytes = interpretIR(ir.stdout, new Map())("artifact");
    const embedded = Buffer.from(bytes).toString();
    assert.match(embedded, /^fn f\d+ add\(/m);
    assert.doesNotMatch(embedded, /^fn f\d+ artifact\(/m);
    assert.equal(interpretIR(embedded, new Map())("add", 20n, 22n), 42n);

    const generated = run(compiler, ["--emit=c"], source);
    assert.equal(generated.status, 0, generated.stderr);
    const cPath = path.join(work, "meta-artifact.c");
    const executable = path.join(work, "meta-artifact");
    fs.writeFileSync(cPath, generated.stdout + `
#include <stdio.h>
int main(void) {
    struct zen_slice_u8 artifact = zen_artifact();
    return fwrite(artifact.bytes, 1, artifact.len, stdout) != artifact.len;
}
`);
    const built = run(process.env.CC || "cc", ["-std=c11", cPath, "-o", executable]);
    assert.equal(built.status, 0, built.stderr);
    const native = run(executable, []);
    assert.equal(native.status, 0, native.stderr);
    assert.equal(native.stdout, embedded);

    assertRejection(compiler, null, /unknown output backend/, source.replace("Output.TextIr", "Output.Wasm"));
    assertRejection(compiler, null, /expected an Output selector/, source.replace("Output.TextIr", '"ir"'));
    assertRejection(compiler, null, /expected an Output selector/, source.replace("Output.TextIr", "Other.TextIr"));
    assertRejection(compiler, null, /unknown function/, source.replace("@meta(add)", "@meta(missing)"));
    assertRejection(compiler, null, /63-64: emission requires a top-level function with a body/,
        'e: () u8 = ffi(c.symbol("x.h", "e")) a* = () Slice<u8> { @meta(e).emit(Output.C) }');
    assertRejection(compiler, null, /an emitted function cannot contain another emission request/,
        'artifact* = () Slice<u8> { @meta(artifact).emit(Output.TextIr) }');
}

function assertJavaScriptEmit(compiler) {
    const source = `
sum = (x: usize, y: usize) usize { x + y }
quotient = (x: usize, y: usize) usize { x / y }
select = (take: bool, x: usize, y: usize) usize {
    selected = take ?
        | true => sum(x, y)
        | false => 7;
    selected
}
add* = (x: usize, y: usize, mode: usize) usize {
    (mode == 1 || (mode == 2 && sum(x, y) == 0)) ? select(mode == 2, x, y)
    (mode == 3) ? sum(sum(x, y), quotient(x, 0))
    (mode == 4) ? sum(quotient(x, 0), sum(x, y))
    sum(x, y)
}
artifact* = () Slice<u8> { @meta(add).emit(Output.Js) }
`;
    const ir = run(compiler, ["--emit=ir"], source);
    assert.equal(ir.status, 0, ir.stderr);
    const interpret = interpretIR(ir.stdout, new Map());
    const embedded = Buffer.from(interpret("artifact")).toString();

    const generated = run(compiler, ["--emit=c"], source);
    assert.equal(generated.status, 0, generated.stderr);
    const cPath = path.join(work, "meta-js.c");
    const executable = path.join(work, "meta-js");
    fs.writeFileSync(cPath, `
#include <stdio.h>
#include <stdlib.h>
static void report_trap(const char *name) {
    fputs(name, stderr);
    abort();
}
#define abort() report_trap(__func__)
` + generated.stdout + `
int main(int argc, char **argv) {
    if (argc == 1) {
        struct zen_slice_u8 artifact = zen_artifact();
        return fwrite(artifact.bytes, 1, artifact.len, stdout) != artifact.len;
    }
    size_t left = (size_t)strtoull(argv[1], NULL, 10);
    size_t right = (size_t)strtoull(argv[2], NULL, 10);
    size_t mode = (size_t)strtoull(argv[3], NULL, 10);
    printf("%zu", zen_add(left, right, mode));
    return 0;
}
`);
    const built = run(process.env.CC || "cc", ["-std=c11", cPath, "-o", executable]);
    assert.equal(built.status, 0, built.stderr);
    const artifact = run(executable, []);
    assert.equal(artifact.status, 0, artifact.stderr);
    assert.equal(artifact.stdout, embedded);

    const modulePath = path.join(work, "meta-add.mjs");
    const runner = path.join(work, "run-meta-add.mjs");
    fs.writeFileSync(modulePath, artifact.stdout);
    fs.writeFileSync(runner, `import add from "./meta-add.mjs";
process.stdout.write(String(add(...process.argv.slice(2).map(BigInt))));
`);
    const max = (1n << 64n) - 1n;
    for (const [left, right, mode, expected] of [
        [20n, 22n, 0n, 42n],
        [max - 1n, 1n, 0n, max],
        [max, 0n, 0n, max],
        [max, 1n, 1n, 7n],
        [0n, 0n, 2n, 0n],
    ]) {
        const args = [left, right, mode].map(String);
        const native = run(executable, args);
        const js = run(process.execPath, [runner, ...args]);
        assert.equal(native.status, 0, native.stderr);
        assert.equal(js.status, 0, js.stderr);
        assert.equal(native.stdout, String(expected));
        assert.equal(js.stdout, native.stdout);
        assert.equal(interpret("add", left, right, mode), expected);
    }
    for (const [mode, cTrap, irTrap, jsTrap] of [
        [0n, /zenrt_unsigned_add/, /integer out of range for usize/, /Zen usize out of range/],
        [2n, /zenrt_unsigned_add/, /integer out of range for usize/, /Zen usize out of range/],
        [3n, /zenrt_unsigned_add/, /integer out of range for usize/, /Zen usize out of range/],
        [4n, /zenrt_unsigned_div/, /division by zero/, /division by zero/],
    ]) {
        const args = [max, 1n, mode].map(String);
        assert.throws(() => interpret("add", max, 1n, mode), irTrap);
        const native = run("sh", ["-c", 'ulimit -c 0; exec "$@"', "sh", executable, ...args]);
        assert.equal(native.signal, "SIGABRT");
        assert.match(native.stderr, cTrap);
        const js = run(process.execPath, [runner, ...args]);
        assert.equal(js.status, 1);
        assert.match(js.stderr, jsTrap);
    }
    const subtraction = run(compiler, ["--emit=ir"], source.replace("x + y", "x - y"));
    assert.equal(subtraction.status, 0, subtraction.stderr);
}

// The same values and traps are checked by the C harness in check-numbers.c.
function assertNumbers(invoke, trap) {
    const min = -(1n << 63n);
    const max = (1n << 64n) - 1n;
    for (const [type, value] of [["i8", -128n], ["i16", -32768n], ["i32", -2147483648n],
        ["i64", min], ["isize", min]]) assert.equal(invoke("literal_" + type), value);
    assert.equal(BigInt.asUintN(64, invoke("literal_u64")), max);
    assert.equal(invoke("widen_shift", 3n), 0x80000000n);
    assert.equal(BigInt.asUintN(64, invoke("widen_u64", max)), max);
    assert.ok(invoke("signed_order", -1n));
    assert.ok(!invoke("signed_order", -2n));
    assert.equal(invoke("signed_sub", -40n, 2n), -42n);
    assert.equal(invoke("signed_mul", -6n, 7n), -42n);
    assert.equal(invoke("add_u32", 20n, 22n), 42n);
    assert.equal(invoke("sub_u8", 44n, 2n), 42n);
    assert.equal(invoke("mul_u16", 7n, 6n), 42n);
    assert.equal(invoke("divide_i64", -7n, 3n), -2n);
    assert.equal(invoke("remainder_i64", -7n, 3n), -1n);
    assert.equal(invoke("remainder_i64", min, -1n), 0n);
    assert.equal(invoke("divide_u64", max, 2n), max / 2n);
    assert.equal(invoke("negate_i8", -42n), 42n);
    assert.equal(invoke("mul_add_f32", 1 + 2 ** -23, 1 - 2 ** -23, -1), 0);
    assert.equal(invoke("half_f64", 2 ** -1022), 2 ** -1023);
    assert.equal(invoke("negative_zero"), -0);
    assert.equal(invoke("negate_f32", 0), -0);
    assert.ok(invoke("literal_math"));
    assert.equal(invoke("round_up"), 1 + 2 ** -23);
    assert.equal(invoke("half_subnormal"), 0);
    assert.equal(invoke("above_half"), Number.MIN_VALUE);
    assert.ok(invoke("mixed", 0.5, -13n, 0.25));
    assert.equal(invoke("product", -7n, 6n), -42n);
    for (const args of [["add_u32", 0xffffffffn, 1n], ["sub_u8", 0n, 1n], ["mul_u16", 65535n, 65535n],
        ["signed_sub", -32768n, 1n], ["signed_mul", 2147483647n, 2n],
        ["sum", -min - 1n, 1n], ["difference", min, 1n], ["product", min, -1n], ["product", -1n, min],
        ["divide_i64", min, -1n], ["divide_u64", 1n, 0n], ["remainder_i64", 1n, 0n], ["negate_i8", -128n]]) {
        assert.throws(() => invoke(...args), trap, args[0]);
    }
}

async function assertNumericOutputs(compiler) {
    // 2^-1075 is exactly halfway between zero and the smallest binary64 subnormal.
    const half = (5n ** 1075n).toString().padStart(1075, "0");
    const source = fs.readFileSync(fixture("numbers.z"), "utf8") + `
sum* = (x: i64, y: i64) i64 { x + y }
difference* = (x: i64, y: i64) i64 { x - y }
product* = (x: i64, y: i64) i64 { x * y }
Mix = { f: f32, n: i64, g: f64, b: i8 }
read_mix = (bytes: Slice<u8>) Mix { record_at<Mix>(bytes, 0) }
mixed* = (f: f32, n: i64, g: f64) bool {
    value = Mix(f: f, n: n, g: g, b: -41);
    v = read_mix(record_bytes<Mix>(value));
    v.f == f && v.g == g && v.n == n && v.b == -41
}
round_up* = () f32 { 001.000000059604644775390625000000000000001 }
half_subnormal* = () f64 { 0.${half} }
above_half* = () f64 { 0.${half}1 }
`;
    await checkNumericTargets(compiler, source, assertNumbers);
}

async function assertResultBindings(compiler) {
    fs.writeFileSync(path.join(work, "service.zh"), `Fault* = { code*: usize }
write*: (n: usize) Res<void, Fault>
tick*: (n: usize) void
`);
    const source = `{Fault, write, tick} = @pkg.local.service
check* = (n: usize) usize {
    code = write(n) ? | .Err(e) => e.code | .Ok(done) => n;
    code
}
forward* = (n: usize) Res<void, Fault> { write(n).try(); Res.Ok(void) }
call* = (n: usize) void { tick(n) }
`;
    function output(target) {
        const result = run(compiler, ["--emit=" + target, "--interfaces", work], source);
        assert.equal(result.status, 0, result.stderr);
        return result.stdout;
    }
    const mod = await import("data:text/javascript;base64," + Buffer.from(output("js")).toString("base64"));
    for (const js of [false, true]) {
        const success = Object.create({
            get value() { assert.fail("read an absent JS success payload"); },
            get payload() { assert.fail("read an absent IR success payload"); },
        });
        success.tag = js ? 0 : "ok";
        const error = js ? { tag: 1, value: { 0: 17n } } : { tag: "err", payload: new Map([["0", 17n]]) };
        const calls = [];
        const host = { write(n) { calls.push(n); return n ? success : error; }, tick: n => calls.push(n) };
        const api = mod.instantiate(host);
        const invoke = js ? (name, n) => api[name](n) : interpretIR(output("ir"), new Map(Object.entries(host)));
        assert.equal(invoke("check", 42n), 42n);
        assert.equal(invoke("check", 0n), 17n);
        assert.deepEqual(invoke("forward", 1n), { tag: success.tag });
        assert.deepEqual(invoke("forward", 0n), error);
        assert.equal(invoke("call", 2n), undefined);
        assert.deepEqual(calls, [42n, 0n, 1n, 0n, 2n]);
    }
}

async function assertScalarImports(compiler) {
    const source = `
read_signed: () i8 = ffi(c.symbol("observe.h", "read_signed"))
read_unsigned: () u16 = ffi(c.symbol("observe.h", "read_unsigned"))
read_float: () f32 = ffi(c.symbol("observe.h", "read_float"))
signed* = () i8 { read_signed() }
unsigned* = () u16 { read_unsigned() }
rounded* = () f32 { read_float() }
identity* = (n: i8) i8 { n }
`;
    let value;
    const read = () => value;
    const env = { read_signed: read, read_unsigned: read, read_float: () => 1 + 2 ** -24 };
    await checkNumericTargets(compiler, source, (invoke, trap) => {
        value = -128n;
        assert.equal(invoke("signed"), value);
        assert.throws(() => invoke("unsigned"), trap);
        value = 128n;
        assert.throws(() => invoke("signed"), trap);
        assert.equal(invoke("unsigned"), value);
        value = 65536n;
        assert.throws(() => invoke("unsigned"), trap);
        assert.equal(invoke("rounded"), 1);
        assert.equal(invoke("identity", 127n), 127n);
        assert.throws(() => invoke("identity", 128n), trap);
    }, env);
}

async function checkNumericTargets(compiler, source, check, env = {}) {
    function emitNumeric(target) {
        const result = run(compiler, ["--emit=" + target], source);
        assert.equal(result.status, 0, result.stderr);
        return result.stdout;
    }
    check(interpretIR(emitNumeric("ir"), new Map(Object.entries(env))), IRTrap);
    const mod = await import("data:text/javascript;base64," + Buffer.from(emitNumeric("js")).toString("base64"));
    const js = mod.instantiate(env);
    check((name, ...args) => js[name](...args), RangeError);
    const binary = path.join(work, "numbers.wasm");
    const result = spawnSync(process.env.WAT2WASM || "wat2wasm", ["-", "-o", binary],
        { input: emitNumeric("wat"), encoding: "utf8" });
    if (!process.env.WAT2WASM && result.error?.code === "ENOENT") return;
    if (result.error) throw result.error;
    assert.equal(result.status, 0, result.stderr);
    const wasm = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(binary)), { env });
    check((name, ...args) => wasm.exports[name](...args), WebAssembly.RuntimeError);
}

function assertWatEmit(compiler) {
    const source = "add* = (x: usize, y: usize) usize { x + y }\n";
    const wat = run(compiler, ["--emit=wat"], source);
    assert.equal(wat.status, 0, wat.stderr);
    assert.match(wat.stdout, /\(func \$f\d+ \(export "add"\)/);
    assert.match(wat.stdout, /\(func \$checked_add /);
    assert.doesNotMatch(wat.stdout, /\$(?:alloc|top|byte_at|address|clone|put|view|checked_sub|checked_mul)\b/);
    const js = run(compiler, ["--emit=js"], source);
    assert.equal(js.status, 0, js.stderr);
    assert.match(js.stdout, /function checked\(/);
    assert.doesNotMatch(js.stdout, /function (?:divide|at|copy|invoke|snapshot|encode|decode|read|unwrap)\(/);
    const embedded = run(compiler, ["--emit=ir"], source +
        'artifact* = () Slice<u8> { @meta(add).emit(Output.Wat) }');
    assert.equal(embedded.status, 0, embedded.stderr);
    const interpret = interpretIR(embedded.stdout, new Map());
    assert.equal(Buffer.from(interpret("artifact")).toString(), wat.stdout);

    const watFile = path.join(work, "add.wat");
    const wasmFile = path.join(work, "add.wasm");
    assert.equal(run(compiler, ["--emit=wat", "-o", watFile], source).status, 0);
    assert.equal(fs.readFileSync(watFile, "utf8"), wat.stdout);
    const unsupported = run(compiler, ["--emit=wat", "-o", watFile], source +
        "WideTag = | Big: usize | Empty\nbad = () WideTag { WideTag.Big(1) }\n");
    assert.equal(unsupported.status, 1, unsupported.stderr);
    assert.match(unsupported.stderr, /selected output does not support this function/);
    assert.equal(fs.readFileSync(watFile, "utf8"), wat.stdout);

    const withLiteral = source + `
byte_sum* = (x: u8, y: u8) u8 { x + y }
word_bits* = (x: u16) u16 { x << 1 }
load_byte* = (bytes: Slice<u8>, offset: usize) u8 { bytes[offset] }
slice_size* = (bytes: Slice<u8>) usize { bytes.len() }
Sources = { prefix: Slice<u8>, body: Slice<u8> }
sources = (bytes: Slice<u8>) Sources { Sources(prefix: "abc", body: bytes) }
source_sum* = (bytes: Slice<u8>) usize {
    pair = sources(bytes);
    pair.body.len() + pair.prefix[2].as_usize() + pair.body[1].as_usize()
}
max_word* = () usize { 18446744073709551615 }
Packed = { low: u8, high: u16, marked: bool }
Mixed = { n: usize, b: u8 }
Wrapped = { marked: bool, half: u16, item: Mixed }
make_mixed = (n: usize) Wrapped {
    Wrapped(item: Mixed(b: 8, n: n), half: 1234, marked: true)
}
Pair = { a: u8, b: u8, word: u16 }
Large = { a: u8, b: u8, pair: Pair, n: usize }
from_bytes* = (s: Slice<u8>, i: usize) usize {
    v ::= record_at<Large>(s, i);
    old = v.replace(Large(a: 1, b: 2, pair: Pair(a: 3, b: 4, word: 5), n: 10));
    original = record_at<Large>(s, i);
    (original.n != old.n || v.n != 10 || v.pair.word != 5) ? 0
    old.n + old.a.as_usize() + old.b.as_usize() + old.pair.b.as_usize() + old.pair.word.as_usize()
}
make_packed = (low: u8, high: u16, marked: bool) Packed {
    Packed(high: high, marked: marked, low: low)
}
Choice = | Take: u16 | Skip | Later
Heading = | Up | Down
Envelope = { code: u8, item: Choice }
choice_value = (item: Choice) usize {
    item ? | .Take(n) => n.as_usize() | .Skip => 42 | .Later => 7
}
choice_bytes* = (s: Slice<u8>) usize { choice_value(record_at<Choice>(s, 0)) }
heading_bytes* = (s: Slice<u8>, i: usize) usize {
    record_at<Heading>(s, i) ? | .Up => 0 | .Down => 1
}
envelope_bytes* = (s: Slice<u8>) usize {
    v = record_at<Envelope>(s, 0);
    v.code.as_usize() + choice_value(v.item)
}
route = (mode: usize) Choice {
    mode == 1 ? Choice.Take(11)
    mode == 2 ? Choice.Skip()
    Choice.Later()
}
data* = (mode: usize) usize {
    wide = Large(b: 11, a: 4, pair: Pair(word: 1223, b: 17, a: 21), n: mode);
    mode == 5 ? from_bytes(record_bytes<Large>(wide), 0)
    choice = route(1);
    mode == 6 ? choice_bytes(record_bytes<Choice>(choice))
    envelope = Envelope(code: 5, item: choice);
    mode == 7 ? envelope_bytes(record_bytes<Envelope>(envelope))
    heading = Heading.Down();
    mode == 8 ? heading_bytes(record_bytes<Heading>(heading), 0)
    item = make_packed(5, 4660, true);
    wrapped = make_mixed(mode);
    (mode == 4 && wrapped.marked) ? wrapped.item.n + wrapped.item.b.as_usize() + wrapped.half.as_usize()
    route(mode) ?
        | .Take(extra) => item.high.as_usize() + item.low.as_usize() + extra.as_usize()
        | .Skip => item.marked.as_usize()
        | _ => 0
}
calc* = (mode: usize, x: usize, y: usize) usize {
    mode == 1 ? x - y
    mode == 2 ? x * y
    mode == 3 ? x / y
    mode == 4 ? x % y
    mode == 5 ? x & y
    mode == 6 ? x | y
    selected = mode == 7 || (mode == 8 && add(x, y) == 0) ?
        | true => add(17, 0)
        | false => add(0, 0);
    selected != 0 ? selected
    count :: usize = 0;
    total :: usize = 0;
    while(count < y, {
        total = add(total, x);
        count = count + 1;
    });
    total
}
`;
    const module = run(compiler, ["--emit=wat", "-o", watFile], withLiteral);
    assert.equal(module.status, 0, module.stderr);
    assert.match(fs.readFileSync(watFile, "utf8"), /\(i64.const 18446744073709551615\)/);

    const assembler = process.env.WAT2WASM || "wat2wasm";
    const assembled = spawnSync(assembler, [watFile, "-o", wasmFile], { encoding: "utf8" });
    if (!process.env.WAT2WASM && assembled.error?.code === "ENOENT") return;
    if (assembled.error) throw assembled.error;
    assert.equal(assembled.status, 0, assembled.stderr);
    const wasm = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmFile)));
    const native = compileWatReference(compiler, withLiteral);
    const extraIr = run(compiler, ["--emit=ir"], withLiteral);
    assert.equal(extraIr.status, 0, extraIr.stderr);
    const calculate = interpretIR(extraIr.stdout, new Map());
    const max = (1n << 64n) - 1n;
    assert.equal(BigInt.asUintN(64, wasm.exports.max_word()), max);
    const bytes = Uint8Array.from([3, 19, 255]);
    new Uint8Array(wasm.exports["zen.memory"].buffer).set(bytes, 10);
    const slice = (BigInt(bytes.length) << 32n) | 10n;
    assert.equal(wasm.exports.load_byte(slice, 1n), calculate("load_byte", bytes, 1n));
    assert.equal(wasm.exports.slice_size(slice), calculate("slice_size", bytes));
    assert.equal(wasm.exports.source_sum(slice), calculate("source_sum", bytes));
    assert.throws(() => wasm.exports.load_byte(slice, 3n), WebAssembly.RuntimeError);
    assert.throws(() => wasm.exports.load_byte((2n << 32n) | 0xffffffffn, 1n), WebAssembly.RuntimeError);
    assert.equal(wasm.exports.byte_sum(254n, 1n), calculate("byte_sum", 254n, 1n));
    assert.throws(() => wasm.exports.byte_sum(255n, 1n), WebAssembly.RuntimeError);
    assert.equal(wasm.exports.word_bits(0xffffn), calculate("word_bits", 0xffffn));
    // Unaligned slice, second 16-byte C record. An update to the decoded copy must leave the slice intact.
    const records = new Uint8Array(32);
    records.set([4, 11, 21, 17, 199, 4], 16);
    new DataView(records.buffer).setBigUint64(24, 5n, true);
    const memory = new Uint8Array(wasm.exports["zen.memory"].buffer, 7, records.length);
    memory.set(records);
    const packedSlice = (32n << 32n) | 7n;
    assert.equal(wasm.exports.from_bytes(packedSlice, 1n), 1260n);
    assert.deepEqual(memory, records);
    assert.throws(() => wasm.exports.from_bytes(packedSlice, 2n), WebAssembly.RuntimeError);
    // Non-zero union padding must not change the payload. Validate even nested tags.
    memory.set([0, 0, 0, 0, 0x12, 0x34, 255, 255]);
    assert.equal(wasm.exports.choice_bytes(packedSlice), 0x3412n);
    memory[0] = 1;
    assert.equal(wasm.exports.choice_bytes(packedSlice), 42n);
    memory[0] = 3;
    assert.throws(() => wasm.exports.choice_bytes(packedSlice), WebAssembly.RuntimeError);
    memory.set([5, 0, 0, 0, 0, 0, 0, 0, 11, 0, 0, 0]);
    assert.equal(wasm.exports.envelope_bytes(packedSlice), 16n);
    memory[4] = 1;
    assert.equal(wasm.exports.heading_bytes(packedSlice, 1n), 1n);
    memory[7] = 128;
    assert.throws(() => wasm.exports.envelope_bytes(packedSlice), WebAssembly.RuntimeError);
    for (const [mode, expected] of [[1n, 4676n], [2n, 1n], [3n, 0n], [4n, 1246n],
        [5n, 1260n], [6n, 11n], [7n, 16n], [8n, 1n]]) {
        assert.equal(wasm.exports.data(mode), expected);
        assert.equal(calculate("data", mode), expected);
        const c = run(native, [String(mode)]);
        assert.equal(c.status, 0, c.stderr);
        assert.equal(c.stdout, String(expected));
    }

    for (const [left, right] of [[20n, 22n], [max - 1n, 1n], [max, 0n]]) {
        const expected = interpret("add", left, right);
        assert.equal(BigInt.asUintN(64, wasm.exports.add(left, right)), expected);
        const c = run(native, [String(left), String(right)]);
        assert.equal(c.status, 0, c.stderr);
        assert.equal(c.stdout, String(expected));
    }
    for (const [mode, x, y, expected] of [
        [0n, 5n, 4n, 20n], [0n, 5n, 0n, 0n], [1n, 8n, 3n, 5n],
        [2n, 6n, 7n, 42n], [3n, 43n, 7n, 6n], [4n, 43n, 7n, 1n],
        [5n, 6n, 3n, 2n], [6n, 6n, 3n, 7n], [7n, max, 1n, 17n],
        [8n, 0n, 0n, 17n],
    ]) {
        assert.equal(calculate("calc", mode, x, y), expected);
        assert.equal(BigInt.asUintN(64, wasm.exports.calc(mode, x, y)), expected);
        const c = run(native, [mode, x, y].map(String));
        assert.equal(c.status, 0, c.stderr);
        assert.equal(c.stdout, String(expected));
    }
    for (const [mode, x, y] of [[1n, 0n, 1n], [2n, max, 2n],
        [3n, 1n, 0n], [4n, 1n, 0n], [8n, max, 1n]]) {
        assert.throws(() => wasm.exports.calc(mode, x, y), WebAssembly.RuntimeError);
        assert.throws(() => calculate("calc", mode, x, y));
        const c = run("sh", ["-c", 'ulimit -c 0; exec "$@"', "sh", native, ...[mode, x, y].map(String)]);
        assert.equal(c.signal, "SIGABRT");
    }
    assert.throws(() => wasm.exports.add(max, 1n), WebAssembly.RuntimeError);
    assert.throws(() => interpret("add", max, 1n), /integer out of range/);
    const overflow = run("sh", ["-c", 'ulimit -c 0; exec "$@"', "sh", native, String(max), "1"]);
    assert.equal(overflow.signal, "SIGABRT");
    const embeddedCalc = run(compiler, ["--emit=ir"], withLiteral +
        'artifact* = () Slice<u8> { @meta(calc).emit(Output.Wat) }');
    assert.equal(embeddedCalc.status, 0, embeddedCalc.stderr);
    const artifact = interpretIR(embeddedCalc.stdout, new Map())("artifact");
    fs.writeFileSync(watFile, Buffer.from(artifact));
    const assembledArtifact = run(assembler, [watFile, "-o", wasmFile]);
    assert.equal(assembledArtifact.status, 0, assembledArtifact.stderr);
    const artifactModule = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmFile)));
    assert.equal(artifactModule.exports.calc(0n, 5n, 4n), 20n);
    assert.equal(artifactModule.exports.add, undefined);

    assertWatConstants(compiler, assembler, wasmFile);
    assertWatImports(compiler, assembler, watFile, wasmFile);
    assertWatOwnedMemory(compiler, assembler, watFile, wasmFile);
}

function assertWatConstants(compiler, assembler, wasmFile) {
    const page = 64 * 1024;
    const expected = Buffer.from('Z\0"\n\\é');
    const literals = String.raw`
greeting = "Z\0\"\n\\é"
named* = () Slice<u8> { greeting }
inline_text* = () Slice<u8> { "Z\0\"\n\\é" }
as_bytes* = () Slice<u8> { [${[...expected]}] }
empty* = () Slice<u8> { "" }
`;
    // Fill the entire scratch page with one 8-byte record per iteration at -O0.
    const large = "x".repeat(page + 1);
    const mixed = literals + `
large* = () Slice<u8> { "${large}" }
Cell = { value: usize }
scratch* = (count: usize) usize {
    i :: usize = 0;
    while(i < count, {
        cell = Cell(value: i);
        i = cell.value + 1;
    });
    i
}
`;
    for (const target of [[], ["--target-os=web"]]) {
        const args = ["--emit=wat", "-O0", ...target];
        const plain = run(compiler, args, literals);
        assert.equal(plain.status, 0, plain.stderr);
        assert.doesNotMatch(plain.stdout, /\$(?:alloc|top|view)\b|i32\.store8/);
        const wat = run(compiler, args, mixed);
        assert.equal(wat.status, 0, wat.stderr);
        assert.equal(wat.stdout.match(/\(data /g)?.length, 1);
        const assembled = run(assembler, ["-", "-o", wasmFile], wat.stdout);
        assert.equal(assembled.status, 0, assembled.stderr);
        const { exports } = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmFile)));
        const memory = Buffer.from(exports["zen.memory"].buffer);
        assert.equal(memory.length, 4 * page);
        memory.fill(0xcc, 0, page);
        const read = slice => {
            const offset = Number(slice & 0xffffffffn);
            assert.ok(offset >= 2 * page);
            return memory.subarray(offset, offset + Number(slice >> 32n));
        };
        const text = exports.named(), shader = exports.large();
        assert.equal(exports.inline_text(), text);
        assert.equal(exports.as_bytes(), text);
        assert.equal(exports.empty() >> 32n, 0n);
        const cells = BigInt(page / 8);
        assert.equal(exports.scratch(cells), cells);
        assert.throws(() => exports.scratch(cells + 1n), WebAssembly.RuntimeError);
        assert.equal(exports.named(), text);
        assert.deepEqual(read(text), expected);
        assert.equal(read(shader).toString(), large);
        assert.deepEqual(memory.subarray(0, page), Buffer.alloc(page, 0xcc));
    }
}

function assertWatImports(compiler, assembler, watFile, wasmFile) {
    const source = `
observe: (value: usize, bytes: Slice<u8>) bool = ffi(c.symbol("observe.h", "observe"))
ordered* = (first: usize, second: usize, bytes: Slice<u8>) bool {
    observe(first, bytes) && observe(second, bytes)
}
`;
    const wat = run(compiler, ["--emit=wat", "-o", watFile], source);
    assert.equal(wat.status, 0, wat.stderr);
    const assembled = run(assembler, [watFile, "-o", wasmFile]);
    assert.equal(assembled.status, 0, assembled.stderr);
    const seen = [];
    function observe(value) { seen.push(value); return value !== 0n; }
    const wasm = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmFile)), { env: { observe } });
    const ir = run(compiler, ["--emit=ir"], source);
    assert.equal(ir.status, 0, ir.stderr);
    const interpreted = interpretIR(ir.stdout, new Map([["observe", observe]]));
    assert.equal(wasm.exports.ordered(5n, 8n, 0n), 1);
    assert.deepEqual(seen.splice(0), [5n, 8n]);
    assert.equal(interpreted("ordered", 5n, 8n, new Uint8Array()), true);
    assert.deepEqual(seen.splice(0), [5n, 8n]);
    assert.equal(wasm.exports.ordered(0n, 8n, 0n), 0);
    assert.deepEqual(seen, [0n]);
    const embedded = run(compiler, ["--emit=ir"], source +
        'artifact* = () Slice<u8> { @meta(ordered).emit(Output.Wat) }');
    assert.equal(embedded.status, 0, embedded.stderr);
    assert.equal(Buffer.from(interpretIR(embedded.stdout, new Map())("artifact")).toString(),
        fs.readFileSync(watFile, "utf8"));
}

function assertWatOwnedMemory(compiler, assembler, watFile, wasmFile) {
    const source = `
allocate: (size: usize, align: usize, minimum: usize) Res<OwnedPtr<u8>> = ffi(c.symbol("wat_memory.h", "wat_allocate"))
release: (address: OwnedPtr<u8>) void = ffi(c.symbol("wat_memory.h", "wat_release"))

finish = (address: OwnedPtr<u8>, value: usize) usize {
    release(address);
    value
}
wrap = (pointer: OwnedPtr<u8>) Res<OwnedPtr<u8>> { Res.Some(pointer) }
write_and_release = (pointer: OwnedPtr<u8>, source: Slice<u8>) usize {
    address = wrap(pointer);
    copied = address.copy_from_unchecked(0, source, 0, 1);
    updated = copied.store_byte_unchecked(1, 23);
    updated ? .Some(next) => finish(next, 23)
    0
}
round_trip* = (size: usize, source: Slice<u8>) usize {
    address = allocate(size, 1, 1);
    address ? .Some(pointer) => write_and_release(pointer, source)
    0
}
`;
    const ir = run(compiler, ["--emit=ir"], source +
        'artifact* = () Slice<u8> { @meta(round_trip).emit(Output.Wat) }');
    assert.equal(ir.status, 0, ir.stderr);
    const live = new Set();
    const interpreted = interpretIR(ir.stdout, new Map([
        ["wat_allocate", size => {
            if (size === 0n) return { tag: "none" };
            const bytes = new Uint8Array(Number(size));
            live.add(bytes);
            return { tag: "some", payload: bytes };
        }],
        ["wat_release", bytes => {
            assert.deepEqual([...bytes], [11, 23]);
            assert.ok(live.delete(bytes));
        }],
    ]));
    fs.writeFileSync(watFile, Buffer.from(interpreted("artifact")));
    const assembled = run(assembler, [watFile, "-o", wasmFile]);
    assert.equal(assembled.status, 0, assembled.stderr);
    let allocated = false;
    const wasm = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmFile)), {
        env: {
            wat_allocate(size) {
                if (size === 0n) return 0n;
                assert.equal(allocated, false);
                allocated = true;
                return 32n;
            },
            wat_release(address) {
                assert.equal(address, 32n);
                assert.equal(allocated, true);
                const bytes = new Uint8Array(wasm.exports["zen.memory"].buffer);
                assert.deepEqual([...bytes.slice(32, 34)], [11, 23]);
                allocated = false;
            },
        },
    });

    const generated = run(compiler, ["--emit=c"], source);
    assert.equal(generated.status, 0, generated.stderr);
    fs.writeFileSync(path.join(work, "wat_memory.h"), `
#include <stdint.h>
#include <stdlib.h>
static uint8_t *wat_allocate(size_t size, size_t align, size_t minimum) {
    (void)align;
    (void)minimum;
    return size == 0 ? NULL : malloc(size);
}
static void wat_release(uint8_t *address) {
    if (address[0] != 11 || address[1] != 23) abort();
    free(address);
}
`);
    const cFile = path.join(work, "wat-owned.c");
    const executable = path.join(work, "wat-owned");
    fs.writeFileSync(cFile, generated.stdout + `
#include <stdio.h>
int main(void) {
    const uint8_t bytes[] = {11};
    struct zen_slice_u8 source = {bytes, sizeof(bytes)};
    size_t ready = zen_round_trip(2, source);
    size_t refused = zen_round_trip(0, source);
    printf("%zu %zu", ready, refused);
    return 0;
}
`);
    const built = run(process.env.CC || "cc", ["-std=c11", cFile, "-o", executable]);
    assert.equal(built.status, 0, built.stderr);
    const native = run(executable, []);
    assert.equal(native.status, 0, native.stderr);
    assert.equal(native.stdout, "23 0");
    const input = Uint8Array.of(11);
    new Uint8Array(wasm.exports["zen.memory"].buffer).set(input, 64);
    const sourceSlice = (1n << 32n) | 64n;
    for (const [size, expected] of [[2n, 23n], [0n, 0n]]) {
        assert.equal(wasm.exports.round_trip(size, sourceSlice), expected);
        assert.equal(interpreted("round_trip", size, input), expected);
        assert.equal(allocated, false);
        assert.equal(live.size, 0);
    }
}

function compileWatReference(compiler, source) {
    const generated = run(compiler, ["--emit=c"], source);
    assert.equal(generated.status, 0, generated.stderr);
    const cFile = path.join(work, "wat-reference.c");
    const executable = path.join(work, "wat-reference");
    fs.writeFileSync(cFile, generated.stdout + `
#include <stdio.h>
int main(int argc, char **argv) {
    if (argc == 2) {
        printf("%zu", zen_data((size_t)strtoull(argv[1], NULL, 10)));
        return 0;
    }
    if (argc == 4) {
        printf("%zu", zen_calc((size_t)strtoull(argv[1], NULL, 10),
            (size_t)strtoull(argv[2], NULL, 10), (size_t)strtoull(argv[3], NULL, 10)));
        return 0;
    }
    if (argc != 3) return 1;
    size_t left = (size_t)strtoull(argv[1], NULL, 10);
    size_t right = (size_t)strtoull(argv[2], NULL, 10);
    printf("%zu", zen_add(left, right));
    return 0;
}
`);
    const built = run(process.env.CC || "cc", ["-std=c11", cFile, "-o", executable]);
    assert.equal(built.status, 0, built.stderr);
    return executable;
}

async function checkCompilers() {
    let expected;
    for (const compiler of compilers) {
        const ir = emit(compiler, "zen_control_flow.z");
        assertControlFlow(ir);
        assertCompileTimeEmit(compiler);
        assertJavaScriptEmit(compiler);
        await assertNumericOutputs(compiler);
        await assertScalarImports(compiler);
        await assertResultBindings(compiler);
        assertWatEmit(compiler);
        if (expected === undefined) expected = ir;
        else assert.equal(ir, expected);
        assertCalls(emit(compiler, "zen_ir_ordered_calls.z"));
        const linear = emit(compiler, "zen_linear.z");
        assert.match(linear, /^  s\d+: return v\d+$/m);
        assert.equal(interpretIR(linear, new Map())("literal_scope", 4n), 189n);
        for (const [body, error] of [
            ["x: u8; x", /before initialization/],
            ["x: u8; x = 1; x = 2; x", /immutable binding/],
            ["x: u8; while(false, { x = 1; }); x", /before initialization/],
            ["{ x = 1; } x", /unknown name/],
            ["{ local = () u8 { 1 } } local()", /unknown function/],
            ["x = 1; f = () u8 { x } f()", /unknown name/],
            ["consume 1", /owning value/],
            ["a = [u8, 2](1); a[0]", /array length/],
            ["a = [256]; a[0]", /invalid u8 literal/],
            ["a = [u16, 1](1); a[0]", /expected u8/],
            ["'é'", /invalid u8 literal/],
            ["x: u8; x: u8; 0", /already bound/],
            ["x = 1; x()", /22-25: value is not callable/],
            ["f = () u8 { 1 } f(1)", /wrong number of arguments/],
            ["x = @meta(nope).field_count; 0", /expected this record/],
        ]) assertRejection(compiler, null, error, `bad* = () u8 { ${body} }`);
        assertRejection(compiler, null, /ownership was moved/,
            "Box = { data: Res<OwnedPtr<u8>> } bad* = (b: Box) Box { moved = consume b; b }");
        assertRejection(compiler, null, /40-44: owned storage must be returned or released/,
            "Box = { data: Res<OwnedPtr<u8>> } a* = (left: Box, right: Box) void {}");
        const ffi = emit(compiler, "zen_ffi_write.z");
        assert.match(ffi, /\[eval v\d+ when false eval v\d+\]/);
        assertInterpretedCalls(ffi);
        assert.match(emit(compiler, "zen_imported_allocator.z", "--interfaces", "std"),
            /^fn f\d+ dyn_vec\(.* \[specialization t\d+\]$/m);

        const output = path.join(work, "control.ir");
        const file = run(compiler, ["--emit=ir", fixture("zen_control_flow.z"), "-o", output]);
        assert.equal(file.status, 0, file.stderr);
        assert.equal(file.stdout, "");
        assert.equal(fs.readFileSync(output, "utf8"), ir);

        const valid = fs.readFileSync(fixture("zen_linear.z"), "utf8");
        const invalid = fs.readFileSync(fixture("reject_loop_owner_move.z"), "utf8");
        assertRejection(compiler, null, /ownership cannot change across this control-flow path/, `${valid}\n${invalid}`);
        assertRejection(compiler, "reject_variant_missing_arm.z", /match must cover every variant case/);
        const rejected = run(compiler, ["--emit=ir", fixture("reject_loop_owner_move.z"), "-o", output]);
        assert.equal(rejected.status, 1, rejected.stderr);
        assert.equal(rejected.stdout, "");
        assert.equal(fs.readFileSync(output, "utf8"), ir);
    }
}

checkCompilers().finally(() => {
    fs.rmSync(work, { recursive: true, force: true });
});
