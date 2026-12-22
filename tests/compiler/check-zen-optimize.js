const assert = require("node:assert/strict");
const { execFileSync } = require("node:child_process");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { interpretIR, IRTrap } = require("../../dev/ir/interpreter");

const source = `
fold* = () usize { n = 2 * 7; n * 3 }
shift* = () u16 { 32769 << 1 }
boundary* = () usize { (1 << 63) + 0x7fffffffffffffff }
zero_product* = () usize { 0xffffffffffffffff * 0 }
select* = () usize { (2 < 3) ? | true => 42 | false => 1 }
lazy* = () bool { (1 == 2) && (1 / 0 == 0) }
mutable* = () usize { n :: usize = 7; n = 42; n }
artifact* = () Slice<u8> { @meta(fold).emit(Output.TextIr) }
overflow* = () usize { 0xffffffffffffffff + 1 }
underflow* = () usize { 1 - 2 }
narrow* = () u8 { 255 + 1 }
multiply* = () usize { 0x8000000000000000 * 2 }
divide* = () usize { 1 / 0 }
remainder* = () usize { 1 % 0 }

inc = (x: usize) usize { x + 1 }
chain* = (x: usize) usize {
    a = inc(x);
    b = inc(a + a + a);
    c = inc(b + b + b);
    d = inc(c + c + c);
    d + d + d
}

overwritten* = (x: usize) usize {
    old ::= inc(x);
    next = inc(old + old + old);
    old = 100;
    next + next + next
}

backedge* = (x: usize) usize {
    bound = inc(x);
    i :: usize = 0;
    sum :: usize = 0;
    while(i < bound, {
        a = bound + bound;
        b = inc(i);
        sum = sum + a + b + b + b;
        i = i + 1;
    });
    sum
}
`;

function emit(target) {
    return execFileSync(process.argv[2], ["--emit=" + target], {
        input: source, encoding: target === "mac-object" ? undefined : "utf8"
    });
}

const ir = emit("ir");
const run = interpretIR(ir);
const constants = ir.split(/\nfn f\d+ lazy\(/)[0];
assert.doesNotMatch(constants, / = (checked_|select |load |shl )/);
assert.match(constants, /: usize = 42$/m);
assert.equal(run("fold"), 42n);
assert.equal(run("shift"), 2n);
assert.equal(run("boundary"), 0xffffffffffffffffn);
assert.equal(run("zero_product"), 0n);
assert.equal(run("mutable"), 42n);
const embedded = Buffer.from(run("artifact")).toString();
assert.doesNotMatch(embedded, / = (checked_|load )/);
assert.equal(interpretIR(embedded)("fold"), 42n);
assert.equal(run("select"), 42n);
assert.equal(run("lazy"), false);
for (const name of ["overflow", "underflow", "narrow", "multiply", "divide", "remainder"]) {
    assert.throws(() => run(name), IRTrap, name);
}
assert.equal(run("chain", 2n), 282n);
assert.equal(run("overwritten", 2n), 30n);
assert.equal(run("backedge", 2n), 36n);

const assembly = emit("mac-arm64");
const chain = assembly.split("_zen_chain:\n")[1].split(".p2align")[0];
assert.equal(chain.match(/^str x19,/gm)?.length, 1);
assert.equal(chain.match(/^mov x19, x0$/gm)?.length, 4);
assert.doesNotMatch(chain, /\bx20\b/);

const work = fs.mkdtempSync(path.join(os.tmpdir(), "zen-optimize-"));
try {
    const driver = path.join(work, "driver.c");
    fs.writeFileSync(driver, `
#include <stddef.h>
size_t zen_chain(size_t), zen_overwritten(size_t), zen_backedge(size_t);
int main(void) {
    return zen_chain(2) != 282 || zen_overwritten(2) != 30 || zen_backedge(2) != 36;
}`);
    function verify(code, suffix) {
        const file = path.join(work, "probe." + suffix);
        const exe = path.join(work, "probe");
        fs.writeFileSync(file, code);
        execFileSync(process.env.CC || "cc", [driver, file, "-o", exe]);
        execFileSync(exe, [], { timeout: 5000 });
    }
    verify(emit("c"), "c");
    if (process.platform === "darwin" && process.arch === "arm64") {
        verify(assembly, "s");
        verify(emit("mac-object"), "o");
    }
} finally {
    fs.rmSync(work, { recursive: true, force: true });
}
