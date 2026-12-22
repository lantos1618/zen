// Run identical, independently specified examples through every executable target.
// A rejected subset counts as unsupported. A wrong result or a tool error fails.
const fs = require("node:fs");
const path = require("node:path");
const os = require("node:os");
const assert = require("node:assert/strict");
const { spawnSync } = require("node:child_process");
const { interpretIR, IRTrap } = require("../../dev/ir/interpreter");
const { Target, emitModule, readModule } = require("../../dev/ir/reader");
const operations = new Set([
    "parameter", "integer", "decimal", "negate", "slt", "flt", "load", "borrow", "replace", "consume", "unit", "call",
    "slice", "slice_len", "slice_index", "record_at", "record_bytes", "record", "field",
    "memory.view", "memory.copy", "memory.store_byte", "some", "none", "ok", "err", "try",
    "variant", "select", "and_then", "or_else", "not", "eq", "ne", "ult", "widen", "shl",
    "bit_or", "bit_and", "checked_add", "checked_sub", "checked_mul", "checked_div", "checked_rem",
    "let", "set", "eval", "return", "if", "loop", "match_result", "match_variant"
]);
const args = process.argv.slice(2);
const update = args.includes("--update");
const [compiler] = args.filter(arg => arg !== "--update");
if (!compiler || args.length !== (update ? 2 : 1)) {
    throw new Error("usage: node tests/compiler/check-targets.js <compiler> [--update]");
}
const work = fs.mkdtempSync(path.join(os.tmpdir(), "zen-targets-"));
const mac = process.platform === "darwin" && process.arch === "arm64";
const macFormats = new Map([[Target.MacArm64, "s"], [Target.MacObject, "o"]]);
const max = (1n << 64n) - 1n;
const trap = null;
const cases = [];
const shaderBrowser = process.env.WGSL_BROWSER;
const shaders = [];
function probe(label, body, expected, helpers = "", input = 5n) {
    cases.push({ label, input, expected, source: helpers + "\nprobe* = (x: usize) usize { " + body + " }\n" });
}

probe("Checked addition", "x + 2", 7n);
probe("Addition overflow", "x + 1", trap, "", max);
probe("Checked subtraction", "x - 2", 3n);
probe("Subtraction underflow", "x - 6", trap);
probe("Checked multiplication", "x * 3", 15n);
probe("Multiplication overflow", "x * 2", trap, "", max);
probe("Division", "x / 2", 2n);
probe("Division by zero", "x / 0", trap);
probe("Remainder", "x % 3", 2n);
probe("Signed comparison and negation", "negative(7) ? x\n 0", 5n,
    "negative = (n: i32) bool { -n < 0 }");
probe("Signed division overflow", "positive(-9223372036854775808, -1) ? x\n 0", trap,
    "positive = (a: i64, b: i64) bool { 0 < (a / b) }");
probe("Float operations", "below(1.25, 2.0) ? x\n 0", 5n,
    "below = (a: f32, b: f32) bool { a * b < 3.0 }");
probe("Bit operations", "(x & 3) | 8", 9n);
probe("Shift", "x << 3", 40n);
probe("Wide constant and high shift", "(x << 63) | 0x123456789abcdef0", 0x923456789abcdef0n, "", 1n);
probe("Narrow integers", "small(2, 3).as_usize() + x", 10n, "small = (a: u8, b: u8) u8 { a + b }");
probe("Byte overflow", "small(255, 1).as_usize() + x", trap, "small = (a: u8, b: u8) u8 { a + b }");
probe("Word shift and widening", "twice(260).as_usize() + x", 525n, "twice = (a: u16) u16 { a << 1 }");
probe("32-bit shift and widening", "high(3).as_usize() + x", 2147483653n,
    "high = (a: u32) u32 { a << 31 }");
probe("Signed narrow underflow", "negative(-32768) ? x\n 0", trap,
    "negative = (n: i16) bool { n - 1 < 0 }");
probe("Direct calls and locals", "y = inc(x); inc(y)", 7n, "inc = (a: usize) usize { a + 1 }");
probe("Lazy selection", "y = x == 5 ? | true => x | false => x / 0; y", 5n);
probe("Short circuit and guard", "(!(x != 5) || x / 0 == 1) && x < 6 ? 7\n 0", 7n);
probe("Guard block returns", 'forest(x, 3) ? { log("hi"); 0x18132f }\n 0', 0x18132fn, `
forest = (x: usize, y: usize) bool { y < x }
log = (message: Slice<u8>) void {}
`);
probe("Guard block skipped", "x == 0 ? { y = x / 0; y }\n y = x + 1; y", 6n);
probe("Guard block effects", "b ::= Box(n: x); x != 0 ? { old = b.replace(Box(n: 4)); old.n + b.n }\n 0", 9n,
    "Box = { n: usize }");
probe("Mutable loop", "i :: usize = 0; while(i < x, { i = i + 1; }); i", 5n);
probe("Packed record", "Pair(a: 3, b: 7).b.as_usize() + x", 12n, "Pair = { a: u8, b: u16 }");
probe("Large record return", "large(x).c", 7n,
    "Big = { a: usize, b: usize, c: usize }\nlarge = (n: usize) Big { Big(a: n, b: n + 1, c: n + 2) }");
probe("Forwarded record return", "p ::= forward(x); p = swap(p); p.a * 10 + p.e", 95n, `
Big = { a: usize, b: usize, c: usize, d: usize, e: usize }
make = (x: usize) Big { Big(a: x, b: x + 1, c: x + 2, d: x + 3, e: x + 4) }
forward = (x: usize) Big { make(x) }
swap = (v: Big) Big { Big(a: v.e, b: v.d, c: v.c, d: v.b, e: v.a) }
`);
probe("Left operand before mutation", "p ::= Box(a: x); y = p.a + bump(p); y * 10 + p.a", 106n, `
Box = { a: usize }
bump = (p: MutPtr<Box>) usize { k = p.a; old = p.replace(Box(a: k + 1)); old.a }
`);
const counterMethods = "Trait method exports";
probe(counterMethods, "a = FirstCounter(n: x); b = SecondCounter(n: x + 1); a.read() + b.read()", 17n, `
ReadTrait*<T> = { read: (item: Ptr<T>) usize }
FirstCounter* = { n*: usize }
SecondCounter* = { n*: usize }
FirstCounter.impl(ReadTrait, { read* = (first: Ptr<FirstCounter>) usize { first.n } })
SecondCounter.impl(ReadTrait, { read* = (second: Ptr<SecondCounter>) usize { second.n * 2 } })
`);
probe("Variant match", "pick(x) ? | .Take(n) => n.as_usize() | _ => 0", 11n,
    "Choice = | Take: u16 | Skip | Other\npick = (n: usize) Choice { n == 5 ? Choice.Take(11)\n Choice.Skip() }");
for (const n of [5n, 0n]) probe(n ? "Optional binding" : "Absent optional", "maybe(x) ? .Some(k) => k\n 42", n || 42n,
    "maybe = (n: usize) Res<usize> { n == 0 ? Res.None()\n Res.Some(n) }", n);
probe("Void return", "noop(); x", 5n, "noop = () void {}");
probe("Record bytes", "p = Word(n: x); record_at<Word>(record_bytes<Word>(p), 0).n", 5n, "Word = { n: usize }");
probe("Mixed-width record bytes", "p = Sample(a: 7, n: x, b: -42); read(record_bytes<Sample>(p))", 12n, `
Sample = { a: u8, n: usize, b: i16 }
read = (s: Slice<u8>) usize {
    v = record_at<Sample>(s, 0);
    (v.b == -42) ? v.n + v.a.as_usize()
    0
}`);
probe("Tag-only variant bytes", "h = Heading.Down(); read(record_bytes<Heading>(h)) + x", 6n, `
Heading = | Up | Down
read = (s: Slice<u8>) usize { record_at<Heading>(s, 0) ? | .Up => 0 | .Down => 1 }`);
probe("Borrow and replace", "p ::= Word(n: x); old = change(p); old + p.n", 14n,
    "Word = { n: usize }\nchange = (p: MutPtr<Word>) usize { old = p.replace(Word(n: 9)); old.n }");
probe("Literal and slice", 's = "abc"; s[1].as_usize() + s.len() + x', 106n);
probe("Distinct literal addresses", 'second("AZ") + second("By") + second([0, 255]) + x', 471n,
    "second = (s: Slice<u8>) usize { s[1].as_usize() }");
probe("Slice bounds", 's = "abc"; s[x].as_usize()', trap);
probe("Stack arguments", "sum(x, 1, 2, 3, 4, 5, 6, 7, 8, 9)", 22n,
    "sum = (a: usize, b: usize, c: usize, d: usize, e: usize, f: usize, g: usize, h: usize, i: usize, j: usize) usize { a + i + j }");
// Keep more scalars alive across a mutating call than fit in the callee-saved registers.
// Each scalar has three reads after the call. Both frames need to preserve their values.
const live = Array.from({ length: 12 }, (_, i) => "v" + i);
const weighted = live.map((v, i) => `${v} * ${v} + ${v} * ${i + 1}`).join(" + ");
probe("Live scalars across a mutating call", `
    box ::= Box(n: x);
    ${live.map((v, i) => v + " = x + " + i + ";").join(" ")}
    total = change(box, ${[...live].reverse().join(", ")});
    total + box.n + ${weighted}`, 4596n, `
Box = { n: usize }
swap = (p: MutPtr<Box>, n: usize) usize { old = p.replace(Box(n: n)); old.n }
change = (p: MutPtr<Box>, ${live.map(v => v + ": usize").join(", ")}) usize {
    prior = swap(p, v0 + v11);
    prior + ${weighted}
}`);
const memory = `allocate: (size: usize, align: usize, minimum: usize) Res<OwnedPtr<u8>> = ffi(c.symbol("probe.h", "probe_allocate"))
release: (address: OwnedPtr<u8>) void = ffi(c.symbol("probe.h", "probe_release"))
finish = (p: OwnedPtr<u8>, n: usize) usize { release(p); n }
wrap = (p: OwnedPtr<u8>) Res<OwnedPtr<u8>> { Res.Some(p) }
`;
const allocate = "p = allocate(x, 1, 1); p ? .Some(ptr) => write(ptr)\n 0";
const stores = memory + `write = (p: OwnedPtr<u8>) usize {
    a = wrap(p);
    b = a.store_byte_unchecked(0, 23);
    copied = b.store_byte_unchecked(1, 23);
    copied ? .Some(next) => finish(next, 23)
    0
}`;
probe("Owned storage and host calls", allocate, 23n, stores, 2n);
probe("Guard block consumes payload", "allocate(x, 1, 1) ? .Some(ptr) => { value = write(ptr); value + 1 }\n 0", 24n, stores, 2n);
probe("Allocation failure", allocate, 0n, stores, 0n);
probe("Move, copy and borrowed view", allocate, 23n, memory + `
Block = { address: Res<OwnedPtr<u8>> }
read = (b: Ptr<Block>) usize { b.address.slice_unchecked(2)[1].as_usize() }
write = (p: OwnedPtr<u8>) usize {
    a = wrap(consume p);
    b = Block(address: a.copy_from_unchecked(0, [23, 23], 0, 2));
    n = read(b);
    b.address ? .Some(next) => finish(next, n)
    0
}`, 2n);
const voidCounter = `Box = { n: usize }
inc = (b: MutPtr<Box>) void { b.replace(Box(n: b.n + 1)); }
`;
probe("Void guards and selection", `
    b ::= Box(n: x);
    step(b, 0); step(b, 1); step(b, 2); step(b, 3);
    b.n`, 8n, voidCounter + `
step = (b: MutPtr<Box>, n: usize) void {
    n == 0 ? void
    n == 1 ? {}
    moved: void = n == 2 ? | true => inc(b) | false => void;
    moved;
    inc(b);
}`);
probe("Optional void", `
    b ::= Box(n: x);
    maybe(b, false) ? .Some(unexpected) => 99
    maybe(b, true) ? | .Some(_) => b.n | .None => 0`, 6n, voidCounter + `
maybe = (b: MutPtr<Box>, present: bool) Res<void> {
    !present ? Res.None()
    result = Res.Some(inc(b));
    result
}`);
probe("Void selection with payload", `
    b ::= Box(n: x);
    action: void = amount(x) ? | .Some(n) => add(b, n) | .None => void;
    action;
    b.n`, 10n, `
Box = { n: usize }
add = (b: MutPtr<Box>, n: usize) void { b.replace(Box(n: b.n + n)); }
amount = (n: usize) Res<usize> { Res.Some(n) }`);
// Each iteration discards a boxed optional and the replaced record.
probe("Void temporary lifetime", `
    b ::= Box(n: x);
    i :: usize = 0;
    while(i < 3200, {
        i = i + 1;
        done: void = read(b) ? | .Some(n) => inc(b) | .None => void;
        done;
    });
    b.n`, 3205n, voidCounter + `
read = (b: MutPtr<Box>) Res<usize> { Res.Some(b.n) }`);
const voidResult = voidCounter + `
Fault = { code: u16 }
apply = (b: MutPtr<Box>) Res<void, Fault> {
    b.n == 0 ? Res.Err(Fault(code: 42))
    Res.Ok(inc(b))
}
forward = (b: MutPtr<Box>) Res<void, Fault> { apply(b).try(); Res.Ok(void) }`;
for (const x of [5n, 0n]) probe(x ? "Void result effects" : "Void error propagation",
    "b ::= Box(n: x); forward(b) ? | .Ok(_) => b.n | .Err(e) => e.code.as_usize() + b.n",
    x ? 6n : 42n, voidResult, x);

const recoverVoid = voidResult + `
recover = (b: MutPtr<Box>, e: Fault) void { b.replace(Box(n: b.n + e.code.as_usize())); }`;
for (const x of [5n, 0n]) probe(x ? "Void result binding" : "Void error recovery", `
    b ::= Box(n: x);
    outcome: void = apply(b) ? | .Err(e) => recover(b, e) | .Ok(done) => done;
    outcome;
    b.n`, x ? 6n : 42n, recoverVoid, x);

const resultTypes = `Good = { n: usize }
Bad = { code: usize }
choose = (n: usize) Res<Good, Bad> {
    n == 0 ? Res.Err(Bad(code: 42))
    Res.Ok(Good(n: n))
}
forward = (n: usize) Res<Good, Bad> { g = choose(n).try(); Res.Ok(g) }`;
for (const input of [5n, 0n]) probe(input ? "Result success" : "Error propagation",
    "forward(x) ? | .Ok(g) => g.n | .Err(b) => b.code", input || 42n, resultTypes, input);

probe("Result selection with payload", "n: usize = choose(x) ? | .Ok(g) => g.n | .Err(e) => e.code; n + 1", 6n, resultTypes);
probe("Repeated result extraction", "repeat(x) ? | .Ok(g) => g.n | .Err(b) => b.code", 19n, resultTypes + `
repeat = (n: usize) Res<Good, Bad> {
    result = choose(n);
    first ::= result.try();
    old = first.replace(Good(n: 9));
    second = result.try();
    Res.Ok(Good(n: first.n + old.n + second.n))
}`);

for (const n of [0n, max]) probe(n ? "Optional full width" : "Optional zero", "maybe(x) ? .Some(k) => k\n 42", n,
    "maybe = (n: usize) Res<usize> { Res.Some(n) }", n);
probe("Copy before mutation", "p ::= Word(n: x); before = p; old = change(p); before.n + old + p.n", 19n,
    "Word = { n: usize }\nchange = (p: MutPtr<Word>) usize { old = p.replace(Word(n: 9)); old.n }");
probe("Local replacement", "p ::= Word(n: x); old = p.replace(Word(n: 9)); old.n + p.n", 14n, "Word = { n: usize }");
probe("Nested record copy", `
    p ::= Box(head: 1, leaf: Leaf(n: x, m: 2), tail: 4);
    saved = p;
    leaf = p.leaf;
    old = p.leaf.replace(Leaf(n: 9, m: 7));
    saved.leaf.n + leaf.n + old.n + p.leaf.n + old.m + p.leaf.m + p.head + p.tail`, 38n,
    "Leaf = { n: usize, m: usize }\nBox = { head: usize, leaf:: Leaf, tail: usize }");
probe("Record index bounds", "p = Word(n: x); record_at<Word>(record_bytes<Word>(p), 1).n", trap, "Word = { n: usize }");
probe("Full-width result", "forward(x) ? | .Ok(g) => g.n | .Err(b) => b.code", max, resultTypes, max);

// Each next call advances the same cursor. The digits must be 567 in source order.
probe("Collection literal", "digits(x).value + total([Digit(n: 1), Digit(n: 2)]) + total([]) + Digits.empty().value", 579n, `
Digit = { n: usize }
Digits = {
    value: usize,
    empty = () Digits { Digits(value: 0) },
    append = (self: Digits, item: Digit) Digits { Digits(value: self.value * 10 + item.n) }
}
next = (cursor: MutPtr<Digit>) Digit { cursor.replace(Digit(n: cursor.n + 1)) }
digits = (n: usize) Digits {
    cursor ::= Digit(n: n);
    [next(cursor), next(cursor), next(cursor)]
}
total = (d: Digits) usize { d.value }
`);

// The same f32 -> f32 ABI works on all eight backends. Put the root before
// its helpers so CLI and single-function emission have the same declaration order.
function shader(label, body, expected, fragment, helpers = "") {
    const source = "probe* = (x: f32) f32 { " + body + " }\n" + helpers + "\n";
    cases.push({ label, source, input: 5, expected, fragment });
}
shader("Float arithmetic", "((x + 1.0) * -1.5 - 3.0) / 2.0", -6, "* (-1.5f)");
shader("Float guard and logic", "enabled = x != 0.0 && !(x < 0.0); enabled || x == 0.0 ? 8.0\n 3.0", 8,
    "if (v_enabled || (p0 == 0.0f))");
shader("Float guard fallthrough", "x < 1.0 ? -1.0\n x / 2.0", 2.5, "return (p0 / 2.0f);");
shader("Boolean call and guard block", "!allowed(false, x) ? { y = x - 1.0; y * y }\n x", 16,
    "if (!zen_allowed(false, p0))", "allowed = (on: bool, a: f32) bool { on && 0.0 < a }");
shader("Float loop and assignment", "i :: f32 = 1.0; while(i < x, { i = i + 2.0; }); i * 2.0", 10,
    "while (v_i < p0)");
shader("Reordered float fields", "p = Pair(second: 2.0, first: x); p.first - p.second", 3,
    "zen_Pair(p0, 2.0f)", "Pair = { first: f32, second: f32 }");
shader("Nested float records", "wrap(x).pair.second", 7, "zen_wrap(p0).m0.m1", `
Pair = { first: f32, second: f32 }
Outer = { pair: Pair }
wrap = (a: f32) Outer { Outer(pair: Pair(first: a, second: a + 2.0)) }`);

function run(program, args, input, { allowFailure = false, binary = false } = {}) {
    const result = spawnSync(program, args, { input, encoding: binary ? null : "utf8" });
    if (result.error) throw result.error;
    if (binary) result.stderr = result.stderr.toString();
    if (!allowFailure) assert.equal(result.status, 0, result.stderr);
    return result;
}

// Validate the on-disk format even when this host cannot link an Apple object.
function checkObject(bytes) {
    assert.equal(bytes.readUInt32LE(0), 0xfeedfacf, "expected a 64-bit Mach-O");
    assert.equal(bytes.readUInt32LE(4), 0x0100000c, "expected ARM64");
    assert.equal(bytes.readUInt32LE(12), 1, "expected a relocatable object");
    const commands = bytes.readUInt32LE(16);
    const size = bytes.readUInt32LE(20);
    assert(commands > 0 && commands * 8 <= size && 32 + size <= bytes.length, "invalid load commands");
    return bytes;
}

function generate(source, output, subset = false) {
    const binary = output === Target.MacObject;
    const result = run(compiler, ["--emit=" + output], source, { allowFailure: subset, binary });
    if (result.status === 0) return binary ? checkObject(result.stdout) : result.stdout;
    assert.equal(result.status, 1, result.stderr);
    assert.match(result.stderr, /selected output does not support this function/);
    return null;
}

function checked(fn, expected, trapClass) {
    if (expected === trap) assert.throws(fn, trapClass);
    else if (typeof expected === "number") assert.equal(fn(), expected);
    else assert.equal(BigInt.asUintN(64, fn()), expected);
}

function native(source, ext, input, expected) {
    const file = path.join(work, "probe." + ext);
    const exe = path.join(work, "probe");
    const main = path.join(work, typeof input === "number" ? "float.o" : "main.o");
    fs.writeFileSync(file, source);
    run(process.env.CC || "cc", [file, main, "-o", exe]);
    checkExecutable(exe, input, expected);
    if (ext === "o") {
        const linked = path.join(work, "zen-linked");
        run(compiler, ["--link-mac", "-o", linked, file, main]);
        checkExecutable(linked, input, expected);
    }
}

function checkExecutable(exe, input, expected) {
    const result = run(exe, [String(input)], undefined, { allowFailure: true });
    if (expected === trap) assert.equal(result.signal, "SIGABRT", result.stderr);
    else {
        assert.equal(result.status, 0, result.stderr);
        assert.equal(typeof expected === "number" ? Number(result.stdout) : BigInt(result.stdout), expected);
    }
}

function checkIR(ir, { input, expected }) {
    const invoke = interpretIR(ir, new Map([
        ["probe_allocate", n => n ? { tag: "some", payload: new Uint8Array(Number(n)) } : { tag: "none" }],
        ["probe_release", bytes => assert.deepEqual([...bytes], [23, 23])]
    ]));
    checked(() => invoke("probe", input), expected, IRTrap);
}

function embedded(source, name) {
    const client = source + "\nartifact* = () Slice<u8> { @meta(probe).emit(Output." + name + ") }";
    const ir = generate(client, Target.TextIr, true);
    if (ir === null) return null;
    const bytes = Buffer.from(interpretIR(ir)("artifact"));
    return Target[name] === Target.MacObject ? checkObject(bytes) : bytes.toString();
}

// A private root must be callable from the resulting artifact. Include its helper
// exactly once and leave unrelated functions and native headers behind.
async function checkEmbeddedTargets() {
    const source = `
unrelated: (fd: usize, bytes: Slice<u8>) bool = ffi(c.symbol("unused.h", "unrelated"))

helper = (x: usize) usize { x + 1 }
probe = (x: usize) usize { helper(helper(x)) }
unused* = (x: usize) usize { x }
`;
    const c = embedded(source, "C");
    assert.doesNotMatch(c, /unused|unrelated|zen_artifact/);
    native(c, "c", 40n, 42n);
    const asm = embedded(source, "MacArm64");
    assert.match(asm, /\.globl _zen_probe/);
    assert.doesNotMatch(asm, /_zen_unused|_zen_artifact|\.globl _zen_helper/);
    if (mac) native(asm, "s", 40n, 42n);
    const object = embedded(source, "MacObject");
    assert(object.includes("_zen_probe\0"));
    assert(!object.includes("_zen_unused\0") && !object.includes("_zen_artifact\0"));
    if (mac) native(object, "o", 40n, 42n);
    checkWat(embedded(source, "Wat"), { input: 40n, expected: 42n });
    const stream = embedded("probe = (x: usize) usize { x + 2 }", "BackendIr");
    assert.match(stream, /^backend-ir 2$/m);
    checkIR(stream, { input: 40n, expected: 42n });

    // An imported declaration has no body to walk. Keep it as a link or host dependency.
    fs.writeFileSync(path.join(work, "remote.zh"), "external*: (x: usize) usize\n");
    for (const [target, ext] of [["Js", "mjs"], ["C", "c"], ["MacArm64", "s"], ["MacObject", "o"]]) {
        const client = `{external} = @pkg.local.remote
probe = (x: usize) usize { external(x) }
artifact* = () Slice<u8> { @meta(probe).emit(Output.${target}) }`;
        const ir = run(compiler, ["--emit=ir", "--interfaces", work], client).stdout;
        const bytes = Buffer.from(interpretIR(ir)("artifact"));
        if (target === "Js") {
            const { instantiate } = await import("data:text/javascript;base64," + bytes.toString("base64"));
            assert.equal(instantiate({ external: n => n + 2n })(40n), 42n);
        } else if (mac || target === "C") native(bytes, ext, 40n, 42n);
    }
}

function checkCounterMethods(exports, receiver, input) {
    assert.equal(exports.first_counter_read(receiver), input);
    assert.equal(exports.second_counter_read(receiver), input * 2n);
}

const loadJS = code => import("data:text/javascript;base64," + Buffer.from(code).toString("base64"));

async function checkJSConstants() {
    const source = String.raw`
send: (payload: Slice<u8>) void = ffi(c.symbol("host.h", "send"))
message = "é\0"
Inner* = { s*: Slice<u8> }
Outer* = { inner*: Inner }
probe* = () Slice<u8> { message }
other* = () Slice<u8> { [195, 169, 0] }
relay* = (s: Slice<u8>) Slice<u8> { s }
nested* = () Outer { Outer(inner: Inner(s: message)) }
report* = () u8 { send(probe()); message[0] }
`;
    const code = generate(source, Target.Js);
    assert.equal(code.match(/new Uint8Array\(\[/g)?.length, 1, "duplicate static bytes");
    const module = await loadJS(code);
    const expected = Uint8Array.of(195, 169, 0);
    const app = module.instantiate({ send(bytes) {
        assert.deepEqual(bytes, expected);
        bytes.fill(0);
    } });
    const bytes = app.probe();
    assert.deepEqual(bytes, expected);
    assert.equal(app.other(), bytes);
    assert.equal(app.nested()[0][0], bytes);
    assert.equal(app.relay(expected), expected, "borrowed inputs retain identity");
    assert.notEqual(module.probe(), bytes);
    bytes.fill(0);
    assert.equal(app.report(), 195n);
    assert.deepEqual(app.probe(), expected);
    assert.equal(app.probe(), bytes);
    structuredClone(bytes.buffer, { transfer: [bytes.buffer] });
    assert.deepEqual(app.probe(), expected);
    const root = await loadJS(embedded(source, "Js"));
    assert.deepEqual(root.default(), expected);
    assert.equal(root.default(), root.default());
}

async function checkJS(code, { source, input, expected, label }) {
    const artifact = embedded(source, "Js");
    if (artifact === null) return false;
    const host = {
        probe_allocate: n => n ? new Uint8Array(Number(n)) : null,
        probe_release: p => assert.deepEqual([...p], [23, 23])
    };
    const module = await loadJS(code);
    const selected = await loadJS(artifact);
    const instance = module.instantiate(host);
    const fn = selected.instantiate(host);
    checked(() => instance.probe(input), expected, RangeError);
    checked(() => fn(input), expected, RangeError);
    if (label === counterMethods) {
        checkCounterMethods(module, { 0: input }, input);
        checkCounterMethods(instance, { 0: input }, input);
    }
}

function checkWat(wat, { input, expected, label }) {
    const out = path.join(work, "probe.wasm");
    run(process.env.WAT2WASM || "wat2wasm", ["-", "-o", out], wat);
    const instance = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(out)), { env: {
        probe_allocate: n => n ? 32n : 0n,
        probe_release: addr => {
            assert.equal(addr, 32n);
            assert.deepEqual([...new Uint8Array(instance.exports["zen.memory"].buffer, 32, 2)], [23, 23]);
        }
    } });
    checked(() => instance.exports.probe(input), expected, WebAssembly.RuntimeError);
    if (label === counterMethods) {
        const address = 32;
        new DataView(instance.exports["zen.memory"].buffer).setBigUint64(address, input, true);
        checkCounterMethods(instance.exports, BigInt(address), input);
    }
    if (label === "Copy before mutation") {
        for (let i = 0; i < 4096; ++i) assert.equal(instance.exports.probe(input), expected);
    }
}

function checkWgsl(code, { label, source, input, expected, fragment }) {
    assert.equal(code, embedded(source, "Wgsl"), "WGSL module differs from embedded shader");
    assert.match(code, /fn zen_probe\(p0: f32\) -> f32/);
    assert(code.includes(fragment), "missing WGSL fragment " + fragment);
    shaders.push({ label, code, input, expected });
}

// The compiler owns the inventory. This harness supplies independent execution adapters.
const runners = new Map([
    [Target.C, (code, item) => native(code, "c", item.input, item.expected)],
    [Target.TextIr, checkIR],
    [Target.BackendIr, checkIR],
    [Target.Js, checkJS],
    [Target.Wgsl, checkWgsl],
    [Target.Wat, checkWat]
]);
for (const [target, ext] of macFormats) {
    runners.set(target, (code, item) => native(code, ext, item.input, item.expected));
}

function inventory() {
    const text = run(compiler, ["--list-backends"]).stdout;
    const names = new Set();
    const targets = new Map();
    for (const line of text.trimEnd().split("\n")) {
        assert.match(line, /^[a-zA-Z_]\w* [a-zA-Z0-9_-]+$/);
        const [name, flag] = line.split(" ");
        assert(!names.has(name), "duplicate backend " + name);
        assert(!targets.has(flag), "duplicate selector --emit=" + flag);
        names.add(name);
        targets.set(flag, { name, flag, passed: 0, rejected: [], excluded: 0, ops: new Set() });
    }
    for (const [name, flag] of Object.entries(Target)) {
        assert.equal(targets.get(flag)?.name, name, "missing or renamed --emit=" + flag);
    }
    return [...targets.values()];
}

async function test(item, targets, observed) {
    const ir = generate(item.source, Target.BackendIr);
    const covered = new Set();
    for (const fn of readModule(ir).functions.values()) {
        for (const node of [...fn.steps.values(), ...fn.values.values()]) covered.add(node.opcode);
    }
    for (const op of covered) observed.add(op);
    const cells = [];
    for (const target of targets) {
        const execute = runners.get(target.flag);
        if (!execute) {
            cells.push("—");
            continue;
        }
        const code = target.flag === Target.BackendIr ? ir : generate(item.source, target.flag, true);
        if (target.flag === Target.Wgsl && !item.fragment) {
            // Every general-purpose probe exposes usize, which has no WGSL representation.
            assert.equal(code, null, "WGSL accepted a usize entry point");
            target.excluded++;
            cells.push("n/a");
            continue;
        }
        if (code !== null && macFormats.has(target.flag) && !mac) {
            cells.push("—");
            continue;
        }
        if (code === null || await execute(code, item) === false) {
            target.rejected.push(item);
            cells.push("✗");
            continue;
        }
        target.passed++;
        for (const op of covered) target.ops.add(op);
        cells.push(target.flag === Target.Wgsl && !shaderBrowser ? "emit" : "✓");
    }
    return row(item.label, cells);
}

function row(label, cells) {
    return "| " + [label, ...cells].join(" | ") + " |";
}

function report(targets, rows) {
    function total({ flag, passed, rejected, excluded }) {
        const applicable = cases.length - excluded;
        if (passed + rejected.length !== applicable) return "—";
        if (flag === Target.Wgsl) return passed + "/" + applicable + (shaderBrowser ? " executed" : " emitted");
        return passed + "/" + applicable + " (" + Math.round(100 * passed / applicable) + "%)";
    }
    const table = [
        row("Probe", targets.map(t => t.name)),
        row("---", targets.map(() => "---:")),
        row("CLI", targets.map(t => "`--emit=" + t.flag + "`")),
        ...rows,
        row("Passed", targets.map(total)),
        row("Outside the target ABI", targets.map(t => t.excluded || "—")),
        row("Distinct IR operations in passing probes", targets.map(({ ops }) =>
            ops.size ? ops.size + "/" + operations.size : "—"))
    ].join("\n");
    console.log(table);
    for (const target of targets) {
        assert.deepEqual(target.rejected.map(item => item.label), [], target.name + " lost probe coverage");
    }
    if (!update) return;
    const file = path.resolve(__dirname, "../../docs/target-coverage.md");
    const content = fs.readFileSync(file, "utf8");
    const block = /<!-- coverage:start -->[\s\S]*?<!-- coverage:end -->/;
    assert.match(content, block);
    const host = "Measured on `" + process.platform + "-" + process.arch + "`.";
    const replacement = ["<!-- coverage:start -->", host, "", table, "<!-- coverage:end -->"].join("\n");
    fs.writeFileSync(file, content.replace(block, replacement));
}

async function main() {
    const targets = inventory();
    const observed = new Set();
    const rows = [];
    const sample = generate(cases[0].source, Target.BackendIr);
    const plugin = {
        target: "list-exports", version: 2,
        operations: new Set(["integer", "parameter", "checked_add", "return"]),
        emit: m => [...m.functions.values()].filter(f => f.exported).map(f => f.link).join("\n")
    };
    assert.equal(emitModule(sample, plugin), "zen_probe");
    assert.throws(() => emitModule(sample, { ...plugin, version: 1 }), /version/);
    assert.throws(() => emitModule(generate(cases[0].source, Target.TextIr), plugin), /version/);
    assert.throws(() => emitModule(sample, { ...plugin, operations: new Set() }), /does not support/);
    fs.writeFileSync(path.join(work, "probe.h"), `#include <stddef.h>
#include <stdint.h>
uint8_t *probe_allocate(size_t, size_t, size_t);
void probe_release(uint8_t *);
`);
    fs.writeFileSync(path.join(work, "main.c"), `#include <stdio.h>
#include <stdlib.h>
extern size_t zen_probe(size_t);
size_t zen_external(size_t x) { return x + 2; }
#include "probe.h"
uint8_t *probe_allocate(size_t n, size_t a, size_t m) { return n ? malloc(n) : NULL; }
void probe_release(uint8_t *p) {
    if (p[0] != 23 || p[1] != 23) abort();
    free(p);
}
int main(int argc, char **argv) {
    printf("%zu\\n", zen_probe(strtoull(argv[1], NULL, 10)));
    return 0;
}\n`);
    fs.writeFileSync(path.join(work, "float.c"), `#include <stdio.h>
#include <stdlib.h>
extern float zen_probe(float);
int main(int argc, char **argv) {
    printf("%.9g\\n", zen_probe((float)strtoull(argv[1], NULL, 10)));
    return 0;
}\n`);
    for (const name of ["main", "float"]) {
        const driver = path.join(work, name);
        run(process.env.CC || "cc", ["-c", driver + ".c", "-o", driver + ".o"]);
    }
    await checkEmbeddedTargets();
    await checkJSConstants();
    for (const item of cases) {
        try { rows.push(await test(item, targets, observed)); }
        catch (error) { throw new Error(item.label + ": " + error.message, { cause: error }); }
    }
    assert.deepEqual(observed, operations, "add a probe when the backend instruction inventory changes");
    if (shaderBrowser) await require("./check-wgsl-browser")(shaderBrowser, work, shaders);
    if (mac) {
        const source = fs.readFileSync(path.join(__dirname, "zen_control_flow.z"), "utf8");
        const exe = path.join(work, "control");
        const instructions = [];
        fs.writeFileSync(path.join(work, "control.ir"), generate(source, Target.BackendIr));
        for (const [target, ext] of macFormats) {
            const file = path.join(work, "control." + ext);
            fs.writeFileSync(file, generate(source, target));
            run(process.env.CC || "cc", [file, path.join(__dirname, "check-zen-control-flow.c"),
                "src/host/zen_host_file.c", "-o", exe]);
            // Compare machine code once the linker has resolved calls and literal addresses.
            instructions.push(run("otool", ["-s", "__TEXT", "__text", exe]).stdout);
            fs.writeFileSync(path.join(work, "trace"), run(exe, []).stdout);
            run(process.execPath, [path.join(__dirname, "check-zen-control-flow.js"),
                path.join(work, "control.ir"), path.join(work, "trace")]);
        }
        assert.equal(instructions[0], instructions[1], "linked control-flow code differs from Clang assembly");
    }
    report(targets, rows);
}
main().finally(() => fs.rmSync(work, { recursive: true, force: true }));
