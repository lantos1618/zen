// Exercise whole-module JS exports independently of the single-function @meta path.
const assert = require("node:assert/strict");
const { spawnSync } = require("node:child_process");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");

const compiler = process.argv[2];
function emit(input, ...args) {
    const result = spawnSync(compiler, ["--emit=js", ...args], { input, encoding: "utf8" });
    if (result.error) throw result.error;
    return result;
}

function rejects(input, ...args) {
    const result = emit(input, ...args);
    assert.equal(result.status, 1, result.stderr);
    assert.match(result.stderr, /unsupported syntax/);
    assert.equal(result.stdout, "");
}

async function load(result) {
    assert.equal(result.status, 0, result.stderr);
    return import("data:text/javascript;base64," + Buffer.from(result.stdout).toString("base64"));
}

async function testModule() {
    const result = emit(`observe: (value: usize, bytes: Slice<u8>) bool
ffi.bind(observe, c.symbol("probe.h", "host"))
Word = { n: usize }
Choice = | Take: Word | Skip
before* = (p: MutPtr<Word>, value: Word) usize {
    old = p.replace(Word(n: 9));
    value.n
}
pass_choice* = (v: Choice) Choice { v }
pass_option* = (v: Res<Word>) Res<Word> { v }
maybe = (n: usize) Res<usize> { n == 1 ? Res.None()
    Res.Some(n) }
select* = (x: usize) usize {
    y = maybe(x) ? | .Some(k) => k | .None => 42;
    y
}
inc = (n: usize) usize { n + 1 }
add* = (x: usize, y: usize) usize { inc(x) + y }
seen* = (n: usize) bool { observe(n, "test") }
checked* = (n: usize) usize { n }
class* = (n: usize) usize { n }
__proto__* = (n: usize) usize { n }
`);
    const mod = await load(result);
    assert.equal(mod.inc, undefined);
    assert.equal(mod.add(3n, 7n), 11n);
    assert.throws(() => mod.add((1n << 64n) - 1n, 0n), RangeError);
    for (const name of ["class", "checked", "__proto__"]) assert.equal(mod[name](5n), 5n);

    for (const n of [0n, 1n, (1n << 64n) - 1n]) assert.equal(mod.select(n), n === 1n ? 42n : n);
    const word = {0: 5n};
    const chosen = mod.pass_choice({tag: 0, value: word});
    chosen.value[0] = 9n;
    assert.equal(word[0], 5n);
    mod.pass_option(word)[0] = 9n;
    assert.equal(word[0], 5n);
    assert.equal(mod.pass_option(null), null);
    assert.equal(mod.before(word, word), 5n);
    assert.equal(word[0], 9n);

    const first = mod.instantiate({ host: (n, bytes) => n === 1n && bytes[0] === 116 });
    const second = mod.instantiate({ host: n => n === 2n });
    assert.equal(first.seen(1n), true);
    assert.equal(second.seen(1n), false);
    assert.throws(() => mod.seen(1n), TypeError);
    for (const name of ["then", "instantiate"]) rejects(name + "* = (n: usize) usize { n }");

    // A literal can exceed the JS engine's limit on positional arguments.
    const large = await load(emit('count* = () usize { "' + "x".repeat(70000) + '".len() }'));
    assert.equal(large.count(), 70000n);

    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "zen-js-module-"));
    try {
        fs.writeFileSync(path.join(dir, "remote.zh"), "external*: (n: usize) usize\n");
        const client = await load(emit("{external} = @pkg.local.remote\ncall* = (n: usize) usize { external(n) }", "--interfaces", dir));
        assert.throws(() => client.call(1n), /external/);
        assert.throws(() => client.instantiate(Object.create({ external: () => 0n })).call(1n), /external/);
        const a = client.instantiate({ external: n => n + 1n });
        const b = client.instantiate({ external: n => n * 3n });
        assert.equal(a.call(2n), 3n);
        assert.equal(b.call(2n), 6n);
        // The C symbol and the imported Zen function can have the same spelling.
        const both = await load(emit(`{external} = @pkg.local.remote
native: (n: usize, bytes: Slice<u8>) bool
ffi.bind(native, c.symbol("host.h", "external"))
call* = (n: usize) usize { native(n, "ok") ? external(n)
    0 }`, "--interfaces", dir));
        const host = { amount: 2n, external(n) { return n === this.amount; } };
        assert.equal(both.instantiate(host, { external: n => n * 3n }).call(2n), 6n);

        fs.copyFileSync("zen-starter/src/main.zh", path.join(dir, "starter.zh"));
        const lib = await load(emit(null, "zen-starter/src/main.z"));
        const cli = await load(emit(null, "zen-starter/src/cli.z", "--interfaces", dir));
        for (const [blocked, repro, expected] of [[true, true, 2n], [true, false, 2n], [false, true, 1n], [false, false, 0n]])
            assert.equal(lib.triage_ticket(lib.ticket(blocked, repro)), expected);
        for (const ok of [true, false]) {
            const log = [];
            const app = cli.instantiate({ ...lib, zen_host_write_slice(fd, bytes) {
                log.push([fd, Buffer.from(bytes).toString()]);
                return ok;
            } });
            assert.equal(app.main(), ok ? 0n : 1n);
            assert.deepEqual(log, [[1n, "Queue for support\n"]]);
        }
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
}

testModule().catch(error => { console.error(error); process.exitCode = 1; });
