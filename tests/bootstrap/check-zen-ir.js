const assert = require("node:assert/strict");
const { spawnSync } = require("node:child_process");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { interpretIR } = require("../../dev/ir-interpreter");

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
    assert.match(body, / = bytes\(76, 0\)/);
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
    assert.equal(ir.stdout, "");
}

try {
    let expected;
    for (const compiler of compilers) {
        const ir = emit(compiler, "zen_control_flow.z");
        assertControlFlow(ir);
        if (expected === undefined) expected = ir;
        else assert.equal(ir, expected);
        assertCalls(emit(compiler, "zen_ir_ordered_calls.z"));
        assert.match(emit(compiler, "zen_linear.z"), /^  s\d+: return v\d+$/m);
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
} finally {
    fs.rmSync(work, { recursive: true, force: true });
}
