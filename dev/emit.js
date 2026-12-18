#!/usr/bin/env node
// Standalone backends receive only the compiler's versioned lowered module.
const fs = require("node:fs");
const path = require("node:path");
const { execFileSync } = require("node:child_process");
const { Target, emitModule } = require("../src/backends/module");

function main([selector, ...args]) {
    const builtin = [Target.MacArm64, Target.MacObject].find(target => selector === "--emit=" + target);
    const backend = selector?.startsWith("--backend=") ? require(path.resolve(selector.slice("--backend=".length))) : null;
    if ((!builtin && !backend) || !args.length || args.some(a => a.startsWith("--emit=") || a === "--batch")) {
        throw new Error("usage: node dev/emit.js --emit=mac-arm64|--emit=mac-object|--backend=plugin.js input.z [--interfaces dir] [-o output]");
    }
    const dest = args.indexOf("-o");
    let output;
    if (dest >= 0) {
        [, output] = args.splice(dest, 2);
        if (!output || args.includes("-o")) throw new Error("expected one output path");
    }
    const compiler = process.env.ZEN || (process.platform === "darwin" ? "./build/mac-arm64/zen" : "./build/zen-relinked");
    const mode = builtin || Target.BackendIr;
    const bytes = execFileSync(compiler, ["--emit=" + mode, ...args], {
        maxBuffer: 64 * 1024 * 1024, stdio: ["inherit", "pipe", "inherit"]
    });
    const result = builtin ? bytes : emitModule(bytes.toString("utf8"), backend);
    if (output) fs.writeFileSync(output, result, { flag: "wx" });
    else process.stdout.write(result);
}

try { main(process.argv.slice(2)); }
catch (error) { console.error(error.message); process.exitCode = 1; }
