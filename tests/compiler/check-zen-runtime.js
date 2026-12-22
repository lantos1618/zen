const assert = require("node:assert/strict");
const { execFileSync } = require("node:child_process");
const fs = require("node:fs");
const path = require("node:path");
const { pathToFileURL } = require("node:url");
const { interpretIR, IRTrap, Reference } = require("../../dev/ir/interpreter");

const js = process.argv[2] === "--js";
const [harness, ...fixtures] = process.argv.slice(js ? 3 : 2);
const backend = js ? "JS" : "IR";
const Trap = js ? RangeError : IRTrap;
const directory = path.dirname(harness);
const max = (1n << 64n) - 1n;
const live = new Set();
// The interpreter uses tagged optionals, maps and explicit references.
const none = js ? null : { tag: "none" };
const some = payload => js ? payload : { tag: "some", payload };
const optionTag = value => js ? (value === null ? "none" : "some") : value.tag;
const resultTag = value => js ? ["ok", "err"][value.tag] : value.tag;
const resultValue = value => js ? value.value : value.payload;
const record = (...fields) => js ? { ...fields } : new Map(fields.map((value, slot) => [String(slot), value]));
const read = (value, slot) => js ? value[slot] : value.get(String(slot));
const reference = (get, set) => js ? get() : new Reference(get, set);

function unwrap(value) {
    assert.equal(optionTag(value), "some");
    return js ? value : value.payload;
}

const hex = bytes => Buffer.from(bytes).toString("hex");
let trace = "";
let descriptor;

function goodAlignment(value) {
    return value > 0n && (value & (value - 1n)) === 0n;
}

const imports = new Map([
    ["zen_host_write_slice", (fd, bytes) => {
        if (fd === max) return false;
        assert.equal(fd, descriptor);
        trace += hex(bytes);
        return true;
    }],
    ["aligned_alloc", (align, size) => {
        if (size === 0n || size > max / 2n || !goodAlignment(align) || size % align !== 0n) return none;
        const bytes = new Uint8Array(Number(size));
        live.add(bytes);
        return some(bytes);
    }],
    ["free", bytes => assert.ok(live.delete(bytes), "released an unknown allocation")]
]);

const memoryMethods = {
    "SystemAllocator.allocate": "system_allocator_allocate",
    "SystemAllocator.free": "system_allocator_free",
    "Allocation.capacity": "allocation_capacity",
    "Allocation.write": "allocation_write",
};
const jsMethods = { ...memoryMethods, "Block.size_with": "block_size_with" };

async function load(fixture) {
    const file = path.join(directory, `zen-${fixture}.${js ? "mjs" : "ir"}`);
    if (!js) return interpretIR(fs.readFileSync(file, "utf8"), imports);
    const { instantiate } = await import(pathToFileURL(file));
    const module = instantiate(Object.fromEntries(imports));
    return (name, ...args) => module[jsMethods[name] ?? name](...args);
}

function allocation(mem) {
    let allocator = mem("system_allocator");
    const address = reference(() => allocator, value => { allocator = value; });
    const allocate = (size, align) => mem("SystemAllocator.allocate", address, record(size, align));
    let storage = unwrap(allocate(128n, 64n));
    const ref = reference(() => storage, value => { storage = value; });
    assert.equal(mem("Allocation.capacity", ref), 128n);
    const pair = Uint8Array.of(1, 2);
    assert.equal(mem("Allocation.write", ref, 126n, pair), true);
    assert.equal(mem("Allocation.write", ref, 127n, pair), false);
    assert.equal(mem("Allocation.write", ref, max, pair), false);
    assert.deepEqual(unwrap(read(storage, 0)).subarray(126), pair);
    mem("SystemAllocator.free", address, storage);

    const empty = unwrap(allocate(0n, 64n));
    assert.deepEqual(empty, record(none, 0n));
    mem("SystemAllocator.free", address, empty);
    for (const layout of [[0n, 0n], [0n, 3n], [128n, 3n], [max, 1n]]) {
        assert.deepEqual(allocate(...layout), none);
    }
    return 1;
}

function ownedRoundTrip(run) {
    const bytes = Uint8Array.of(0xff);
    const block = record(some(bytes), 1n);
    assert.deepEqual(run("empty_block", 0n), record(none, 0n));
    assert.deepEqual(run("try_empty_block", 64n), some(record(none, 0n)));
    for (const align of [0n, 3n]) assert.deepEqual(run("try_empty_block", align), none);
    assert.equal(run("Block.size_with", reference(() => block), 1n), 2n);
    const wrapped = run("wrap_block", run("reassign_block", run("round_trip_block", block, 2n), 4n));
    const fit = run("choose_block", unwrap(wrapped), 1n);
    assert.equal(resultTag(fit), "ok");
    const fail = run("choose_block", run("take_block", fit), 8n);
    assert.equal(resultTag(fail), "err");
    assert.equal(read(resultValue(fail), 1), 8n);
    const recovered = run("take_block", fail);
    assert.equal(read(recovered, 1), 1n);
    assert.equal(unwrap(read(recovered, 0)), bytes);
    assert.equal(hex(bytes), "ff");
    return 1;
}

let vec;
let allocatorFrees = 0;
const vectorRef = () => reference(() => vec, value => { vec = value; });

function vectorAddress() {
    const block = read(vec, 0);
    const storage = read(block, 0);
    return read(storage, 0);
}

function releaseVector(run) {
    if (!vec) return;
    // The limited allocator delegates each live allocation to its backing allocator.
    const expected = optionTag(vectorAddress()) === "some" ? 1 : 0;
    const before = allocatorFrees;
    run("limited_vec_release", vec);
    assert.equal(allocatorFrees - before, expected);
    assert.equal(live.size, 0);
}

function setLength(length) {
    if (js) vec[1] = length;
    else vec.set("1", length);
}

function vectorStep(run, name, inputs, mem) {
    const args = argumentsOf(inputs);
    let tag = "new";
    if (name === "make_limited_vec") {
        releaseVector(run);
        vec = run(name, ...args, mem("system_allocator"));
    } else if (name === "reject_overflow") {
        setLength(max);
        assert.deepEqual(run("limited_vec_append", vectorRef(), ...args), some(record(true)));
        const result = run("limited_vec_append_range_reserving", vec, ...args, 0n, 2n, 1n);
        tag = resultTag(result);
        vec = run("limited_vec_recover", result);
        assert.equal(read(vec, 1), max);
        setLength(0n);
    } else if (name === "limited_vec_append") {
        tag = optionTag(run(name, vectorRef(), ...args));
    } else {
        const result = run(name, vec, ...args);
        vec = run("limited_vec_recover", result);
        tag = resultTag(result);
    }
    const capacity = run("limited_vec_capacity", vectorRef());
    const len = Number(read(vec, 1));
    assert.ok(len <= capacity);
    const content = len ? hex(unwrap(vectorAddress()).subarray(0, len)) : "";
    return `${capacity}:${tag}:${content}`;
}

function argumentsOf(inputs) {
    const tokens = inputs ? inputs.split(",") : [];
    return tokens.map(token => token.startsWith("bytes:")
        ? Buffer.from(token.slice("bytes:".length), "hex") : BigInt(token));
}

// The native observations print both integers and booleans as decimal numbers.
const booleans = {
    check_result_try: [1], check_try_logical: [1, 2, 3], check_try_match: [1, 2],
    bool_as_usize: [0], bool_initializer: [0], bool_reassignment: [0],
};

function scalar(run, name, inputs) {
    const writes = inputs.startsWith("fd:");
    if (writes) inputs = inputs.slice("fd:".length);
    const args = argumentsOf(inputs);
    for (const index of booleans[name] ?? []) args[index] = Boolean(args[index]);
    descriptor = writes ? args[0] : undefined;
    trace = "";
    try {
        const result = run(name, ...args);
        if (["literal_word", "read_u16_be", "read_u16_le"].includes(name)) {
            return optionTag(result) === "none" ? "none" : `some:${unwrap(result)}`;
        }
        return String(typeof result === "boolean" ? Number(result) : result) + (writes ? `:${trace}` : "");
    } catch (error) {
        if (error instanceof Trap) return "trap";
        throw error;
    }
}

async function check() {
    const mem = await load("std-mem");
    for (const [name, symbol] of Object.entries(memoryMethods)) {
        imports.set(js ? symbol : name, (...args) => {
            if (name === "SystemAllocator.free") ++allocatorFrees;
            return mem(name, ...args);
        });
    }
    // The import-call fixture links the C++ seed's mask module.
    imports.set("mask", value => value & 0x0fn);
    const modules = new Map();
    for (const fixture of fixtures) modules.set(fixture, fixture === "std-mem" ? mem : await load(fixture));

    const cases = execFileSync(harness, ["--runtime"], { encoding: "utf8" }).trimEnd().split("\n");
    const seen = new Set();
    for (const line of cases) {
        const [fixture, name, expected, inputs = ""] = line.split("\t");
        const run = modules.get(fixture);
        assert.ok(run, `unknown acceptance fixture ${fixture}`);
        seen.add(fixture);
        let actual;
        if (fixture === "imported-allocator") {
            actual = vectorStep(run, name, inputs, mem);
        } else if (name === "system_allocation") actual = String(allocation(mem));
        else if (name === "owned_round_trip") actual = String(ownedRoundTrip(run));
        else if (name === "span_begin") actual = String(run(name, record(257n, max)));
        else actual = scalar(run, name, inputs);
        assert.equal(actual, expected, `${fixture} / ${name}(${inputs})`);
    }
    releaseVector(modules.get("imported-allocator"));
    assert.deepEqual(seen, new Set(fixtures), "acceptance fixtures missing a runtime comparison");
    assert.equal(live.size, 0, `acceptance fixtures leaked ${backend} allocations`);
    console.log(`${cases.length} C vs ${backend} runtime comparisons across ${seen.size} acceptance fixtures`);
}

check().catch(error => { console.error(error); process.exitCode = 1; });
