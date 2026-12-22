// Compare JS with the byte layout used by the C fixture, including unaligned views.
const assert = require("node:assert/strict");
const { execFileSync } = require("node:child_process");

function load(...args) {
    const js = execFileSync(process.argv[2], ["--emit=js", ...args]);
    return import("data:text/javascript;base64," + js.toString("base64"));
}

async function check() {
    const { read_storage, storage_round_trip } = await load(__dirname + "/zen_record_layout.z");
    for (const n of [0n, 1n, (1n << 64n) - 1n]) assert.equal(storage_round_trip(n), n);

    const bytes = new Uint8Array(67).subarray(3);
    for (const offset of [0, 32]) {
        bytes[offset] = 7;
        bytes.set([0xcd, 0xab], offset + 24);
    }
    assert.equal(read_storage(bytes, 0n), 1n);
    bytes[8] = 2;
    bytes.set([0x42, 0xff, 0x34, 0x12], 16);
    bytes[40] = 1;
    bytes.set([0xfe, 0, 0xbc], 48);
    assert.equal(read_storage(bytes, 0n), 0x1276n);
    assert.equal(read_storage(bytes, 1n), 0xbc00fen);
    assert.throws(() => read_storage(bytes, 2n), RangeError);
    assert.throws(() => read_storage(bytes.subarray(0, 63), 1n), RangeError);
    bytes[11] = 1;
    assert.throws(() => read_storage(bytes, 0n), RangeError);
}

check().catch(error => { console.error(error); process.exitCode = 1; });
