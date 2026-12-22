const assert = require("node:assert/strict");
const { execFileSync } = require("node:child_process");
const { readFileSync } = require("node:fs");

const [report, ...fixtures] = process.argv.slice(2);
const files = readFileSync(report, "utf8").trim().split("\n").flatMap(line => JSON.parse(line).files);
const programs = files.filter(f => fixtures.includes(f.file));
assert.deepEqual(programs.map(f => f.file).sort(), fixtures.sort());
const lines = programs.flatMap(f => f.lines);
const functions = programs.flatMap(f => f.functions);
for (const file of programs) {
    const missed = file.lines.filter(line => !line.count);
    if (missed.length) console.log(file.file, "missed lines", missed.map(line => line.line_number).join(", "));
}
console.log("Generated C lines", lines.filter(line => line.count).length, "/", lines.length);
console.log("Generated C functions", functions.filter(f => f.execution_count).length, "/", functions.length);
assert.ok(functions.length && functions.every(f => f.execution_count), "unexecuted C function");

// Exclude top-level functions, function bodies and unit return annotations.
const grammar = readFileSync("grammar.js", "utf8");
const trees = execFileSync("tree-sitter", ["parse", "tests/compiler/zen_linear.z",
    "tests/compiler/comptime.z", "tests/compiler/zen_ffi_write.z", "tests/compiler/zen_control_flow.z",
    "tests/compiler/zen_owned_block.z", "tests/compiler/modules/project_main.z",
    "tests/compiler/sock_client.z", "tests/compiler/actor_client.z", "std/mem.z",
    "zen-playground/examples/webgpu/main.z"], { encoding: "utf8" });
const position = { function: /^ +\(function /m, block: /^ +\(block /m, unit: /value: \(unit / };
for (const rule of ["_expression", "_statement"]) {
    const choices = grammar.split(`    ${rule}:`)[1].split("),")[0];
    const kinds = Array.from(choices.matchAll(/\$\.(\w+)/g), match => match[1]);
    const missing = kinds.filter(k => position[k] ? !position[k].test(trees) : !trees.includes(`(${k} `));
    console.log(rule, kinds.length - missing.length, "/", kinds.length);
    assert.ok(kinds.length);
    assert.deepEqual(missing, []);
}
