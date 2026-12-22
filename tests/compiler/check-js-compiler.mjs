// Replay the native driver's exact source and parser inputs through the compiler running in Node.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { readdirSync, readFileSync } from "node:fs";
import { join, resolve } from "node:path";
import { pathToFileURL } from "node:url";

const directory = resolve(process.argv[2]);
const modules = readdirSync(directory).filter(file => file.endsWith(".mjs"));
const live = new Set();
const chunks = [];
const env = {
    aligned_alloc(alignment, size) {
        assert.equal(size % alignment, 0n);
        const bytes = new Uint8Array(Number(size));
        live.add(bytes);
        return bytes;
    },
    free(bytes) { assert.ok(live.delete(bytes), "unknown allocation"); },
    zen_host_sha256(bytes, offset, length) {
        assert.ok(offset + length <= BigInt(bytes.length) && length <= 0xffffffffn);
        const input = bytes.subarray(Number(offset), Number(offset + length));
        const digest = createHash("sha256").update(input).digest();
        live.add(digest);
        return digest;
    },
    write(fd, bytes, offset, length) {
        assert.equal(fd, 1n);
        assert.equal(offset + length, BigInt(bytes.length));
        // Exercise short writes while replaying real compiler output.
        const count = length < 8192n ? length : 8192n;
        chunks.push(Buffer.from(bytes.subarray(Number(offset), Number(offset + count))));
        return count;
    },
};

// All modules see the same set of symbols, including mutually recursive imports.
for (const file of modules) {
    const { instantiate } = await import(pathToFileURL(join(directory, file)));
    const exports = instantiate(env);
    for (const name of Object.keys(exports)) assert.ok(!Object.hasOwn(env, name), "duplicate export " + name);
    Object.assign(env, exports);
}

const output = env.mach_bytes(env.system_allocator());
assert.equal(env.sha256(output, Buffer.from("_abc_"), 1n, 3n), true);
assert.equal(env.sha256(output, Buffer.from("x"), 1n, 1n), false);
assert.equal(env.sha256(output, Buffer.from("x"), 0xffffffffffffffffn, 2n), false);
assert.equal(env.mach_bytes_len(output), 32n);
const { 0: storage, 1: allocator } = env.mach_bytes_into_bytes(output)[0];
assert.equal(Buffer.from(storage[0]).toString("hex", 0, 32),
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
env.system_allocator_free(allocator, storage);
assert.equal(live.size, 0);

function check(file, mode, expected) {
    const data = readFileSync(join(directory, file));
    let offset = 0;
    const inputs = Array.from({length: 6}, () => {
        const length = data.readUInt32LE(offset);
        offset += 4;
        return data.subarray(offset, offset += length);
    });
    assert.equal(offset, data.length);
    const token = Buffer.from("--emit=" + mode);
    const choice = env.output_mode(token, {0: 0n, 1: BigInt(token.length)});
    assert.equal(choice[0], true);
    chunks.length = 0;
    assert.equal(env.compile_module_with_headers(1n, choice[1], ...inputs), null, file);
    assert.equal(live.size, 0, "leaked allocation in " + file);
    assert.ok(Buffer.concat(chunks).equals(expected), file + " differs for " + mode);
}

for (const file of modules) check(file.slice(0, -4) + ".inputs", "js", readFileSync(join(directory, file)));
console.log(modules.length + " JS compiler modules reproduced byte for byte");
for (const mode of ["c", "mac-arm64", "mac-object"]) {
    check("zen-std-mem.inputs", mode, execFileSync("./build/zen-relinked", ["--emit=" + mode, "std/mem.z"]));
}
console.log("JS compiler matches native C, ARM64 assembly and Mach-O output for std/mem.z");
