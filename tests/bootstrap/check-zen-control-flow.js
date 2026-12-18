const assert = require("node:assert/strict");
const fs = require("node:fs");
const { pathToFileURL } = require("node:url");
const { interpretIR } = require("../../dev/ir-interpreter");

const [, , dump, results] = process.argv;
const outputHandle = 0n;
let trace;
const imports = new Map([["zen_host_write_slice", (handle, bytes) => {
    assert.equal(handle, outputHandle);
    trace += Buffer.from(bytes).toString("hex");
    return true;
}]]);

async function load() {
    if (!dump.endsWith(".mjs")) return interpretIR(fs.readFileSync(dump, "utf8"), imports);
    const { instantiate } = await import(pathToFileURL(dump));
    const module = instantiate(Object.fromEntries(imports));
    return (name, ...args) => module[name](...args);
}

async function check() {
    const run = await load();
    const cases = fs.readFileSync(results, "utf8").split("\n");
    assert.equal(cases.pop(), "");
    assert.ok(cases.length > 0, "missing native test results");
    for (const line of cases) {
        const [fn, label, first, second, third, expected, expectedTrace] = line.split("\t");
        trace = "";
        const flag = fn === "trace_optional_match" || fn === "trace_record_operands";
        const input = flag ? Boolean(BigInt(first)) : BigInt(first);
        const actual = run(fn, outputHandle, input, BigInt(second), BigInt(third));
        assert.equal(actual, BigInt(expected), label);
        assert.equal(trace, expectedTrace, label);
    }
    console.log(`${cases.length} C vs ${dump.endsWith(".mjs") ? "JS" : "IR"} control-flow traces`);
}

check().catch(error => { console.error(error); process.exitCode = 1; });
