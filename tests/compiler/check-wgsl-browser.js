// Optional WebGPU runtime for check-targets. One dispatch per emitted module,
// one readback for the whole batch.
const assert = require("node:assert/strict");
const { spawn } = require("node:child_process");
const { once } = require("node:events");
const fs = require("node:fs");
const path = require("node:path");
const { createInterface } = require("node:readline");
const { pathToFileURL } = require("node:url");

// This function runs inside the temporary page. Only the compute entry point
// is supplied by the harness. The function it invokes comes straight from Zen.
async function dispatch(shaders) {
    const adapter = await navigator.gpu.requestAdapter();
    if (!adapter) throw new Error("no WebGPU adapter");
    const device = await adapter.requestDevice();
    device.pushErrorScope("validation");
    const size = shaders.length * Float32Array.BYTES_PER_ELEMENT;
    const storage = device.createBuffer({ size, usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_SRC });
    const read = device.createBuffer({ size, usage: GPUBufferUsage.MAP_READ | GPUBufferUsage.COPY_DST });
    const encoder = device.createCommandEncoder();
    const pass = encoder.beginComputePass();
    for (const [i, code] of shaders.entries()) {
        const module = device.createShaderModule({ code });
        const pipeline = device.createComputePipeline({ layout: "auto", compute: { module } });
        pass.setPipeline(pipeline);
        pass.setBindGroup(0, device.createBindGroup({
            layout: pipeline.getBindGroupLayout(0), entries: [{ binding: 0, resource: { buffer: storage } }]
        }));
        pass.dispatchWorkgroups(1);
    }
    pass.end();
    encoder.copyBufferToBuffer(storage, 0, read, 0, size);
    device.queue.submit([encoder.finish()]);
    const error = await device.popErrorScope();
    if (error) throw new Error(error.message);
    await read.mapAsync(GPUMapMode.READ);
    return [...new Float32Array(read.getMappedRange())];
}

module.exports = async function check(browser, work, probes) {
    assert(probes.length, "no WGSL probes");
    const shaders = probes.map(({ code, input }, i) => code + `
@group(0) @binding(0) var<storage, read_write> results: array<f32>;
@compute @workgroup_size(1) fn run() { results[${i}] = zen_probe(${input}f); }`);
    const page = path.join(work, "check.html");
    fs.writeFileSync(page, `<script>
(${dispatch})(${JSON.stringify(shaders)}).then(
    values => console.log("ZEN-WGSL=" + JSON.stringify(values)),
    error => console.error("ZEN-WGSL=" + error.message)
);
</script>`);
    const child = spawn(browser, ["--headless", "--disable-background-networking", "--no-first-run",
        "--no-default-browser-check", "--user-data-dir=" + path.join(work, "profile"),
        "--enable-logging=stderr", pathToFileURL(page).href], { timeout: 30000 });
    let result;
    const lines = createInterface({ input: child.stderr });
    lines.on("line", line => {
        const match = line.match(/ZEN-WGSL=(.*)"/);
        if (!match) return;
        result = match[1];
        child.kill();
    });
    await once(child, "close");
    assert(result, "browser did not report a WebGPU result within 30 seconds");
    assert.match(result, /^\[.*\]$/, result);
    const values = JSON.parse(result);
    for (const [i, { label, expected }] of probes.entries()) assert.equal(values[i], expected, label);
};
