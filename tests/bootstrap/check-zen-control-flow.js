const assert = require("node:assert/strict");
const fs = require("node:fs");
const { interpretIR } = require("../../dev/ir-interpreter");

const [, , dump, results] = process.argv;
const outputHandle = 0n;
let trace;
const imports = new Map([["zen_host_write_slice", (handle, bytes) => {
    assert.equal(handle, outputHandle);
    trace += Buffer.from(bytes).toString("hex");
    return true;
}]]);

const run = interpretIR(fs.readFileSync(dump, "utf8"), imports);
const cases = fs.readFileSync(results, "utf8").split("\n");
assert.equal(cases.pop(), "");
assert.ok(cases.length > 0, "missing native test results");
for (const line of cases) {
    const [fn, label, first, second, third, expected, expectedTrace] = line.split("\t");
    trace = "";
    const actual = run(fn, outputHandle, BigInt(first), BigInt(second), BigInt(third));
    assert.equal(actual, BigInt(expected), label);
    assert.equal(trace, expectedTrace, label);
}
