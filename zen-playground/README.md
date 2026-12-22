# Zen Playground

[ASCII diagram](architecture.md#ascii-diagram) · [Full architecture diagram](architecture.svg) · [Build, request and actor sequences](architecture.md)

Start the local server from the repository root. You need a [native Zen compiler](../dev/README.md#run-zen-directly-on-an-apple-silicon-mac), Bash, a C11 compiler, pthreads, the libcurl headers and library, and WABT’s `wat2wasm`. Set `WAT2WASM` to the assembler path or put it on `PATH`. The launcher also checks `build/tools/wat2wasm` locally.

```sh
./zen-playground/run
```

Open the [playground](http://127.0.0.1:7331/) and use the example picker next to the Zen logo. Each example has its own URL and locally saved source files. Switching examples opens a fresh page.

| Example | Try it |
| --- | --- |
| [Hello World](http://127.0.0.1:7331/examples/helloworld) | Change the [greeting](examples/helloworld/main.z) and run it in the console. This is the default. |
| [Mini Pi](http://127.0.0.1:7331/examples/mini-pi) | Create actors, choose their permissions and manage a sprint board. See [Mini Pi](examples/mini-pi/README.md) for model setup. Only this example asks for a connection. |
| [WebGPU](http://127.0.0.1:7331/examples/webgpu) | Drag or use the arrow keys to rotate a raymarched trefoil above a lake. Change the [scene settings](examples/webgpu/main.z) or edit the [shader in Zen](examples/webgpu/shader.z). Set `waves` to zero for a mirror. Requires WebGPU. |

## Edit and run

Use **Run** or **⌘ Enter** (**Ctrl Enter** on Linux). Reloading keeps your local draft. **Reset** restores the starter files. Restart the launcher to pick up changes on disk. Use **Show code** if the preview is expanded.

Use **+** to add a sibling module and import it with `{answer} = @pkg.local.helpers`. The download button saves the active file. Click a compiler diagnostic to select the failing source range. Inspect **IR**, **JS**, **C**, **WAT**, **ARM64**, **Backend IR** or **.zh**, then return to **Preview**. ARM64 targets macOS and the other tabs target the web.

### What Run does

The launcher discovers `examples/*/build.z` and builds each project for `web_wasm32` at `-O1`. For example, [WebGPU](examples/webgpu/build.z) uses the page exported by [index.z](examples/webgpu/index.z).

```zen
{Build, Artifact, File, Files, Output, Language} = @pkg.std.build
{html} = @pkg.local.index

build* = (b: Build) Artifact {
    app = b.executable("webgpu", "main.z");
    wasm = app.emit(Output.Wasm());
    bindings = wasm.bindings(Language.JavaScript());
    page = b.text("index.html", html);
    app.files([
        page, wasm, bindings,
        app.emit(Output.Wat()),
        b.file("preview.css"),
        b.file("preview.js")
    ])
}
```

The [web build](../docs/build-design.md#building-a-web-executable) lowers each body once. It generates WAT and the JavaScript binding metadata together. The assembler consumes WAT even when the project requests only the Wasm binary.

| Project | Files selected in its build |
| --- | --- |
| [Hello World](examples/helloworld/build.z) | `index.html`, `main.wasm`, `main.js` |
| [Mini Pi](examples/mini-pi/build.z) | The same three, plus `preview.css`, `preview.js`, `worker.js`, `agent.js` and `board.js` |
| [WebGPU](examples/webgpu/build.z) | The same three, plus `main.wat`, `preview.css` and `preview.js`. WGSL is embedded in the module. |

The [router](server/catalog.z) serves files directly from each public output directory. Hello World and Mini Pi supply HTML fragments. WebGPU supplies a sandboxed frame document. The playground owns the shared browser runtime and compiles Mini Pi’s trusted policy and usage modules separately. Each starter reserves `project.json` for the editor source list. The Mini Pi starter also reserves `policy.js` and `usage.js`.

The editor reuses the initial build until you change the program or optimization level. An edited run posts target sources to `/examples/<name>/compile`. The server runs the project's own build and returns a unique `/previews/<id>` path. The page fetches the matching loader and Wasm bytes and transfers both to the worker or isolated frame. The server keeps the most recent 32 runs until shutdown. The editor requests `target: "inspect"` once per active source revision and optimization level. Subsequent tab changes read `inspect/<view>` under the same root. Each view can return its own diagnostic. A failed inspection leaves the active preview running.

The launcher passes `--inspect` to the host build. The compiler shares each lowered body across compatible emitters and writes inspection files outside the project’s declared products. The JS tab contains standalone JavaScript. The preview uses the generated Wasm loader. The WAT tab works even when the project omits `main.wat` from the public files. ARM64 resolves a macOS program separately when the target can change the input.

The editor shows `build.z` and any `index.z` as read-only tabs. Host imports resolve within a trusted snapshot, separate from submitted source files. Edit these two files on disk and restart the launcher to change the build or page.

The launcher shares one private `ZEN_BUILD_CACHE` across projects and edits for the lifetime of the server. A new project can reuse the standard build modules. An edit to `main.z` reuses the whole host program and runs it again to select the outputs for that revision.

Every bundled example starts with `main* = () void`. [Hello World](examples/helloworld/main.z) writes to standard output, [Mini Pi](examples/mini-pi/main.z) registers Pi with the room, and [WebGPU](examples/webgpu/main.z) creates its canvas. An additional `pixel* = (x: usize, y: usize, frame: usize) usize` export can supply RGB values for a 160 × 96 preview.

### WebGPU

[main.z](examples/webgpu/main.z) creates the canvas with `document.createElement`, sets its DOM properties, mounts it in the preview document and requests its WebGPU context. [dom.z](examples/webgpu/dom.z) declares the browser bindings and the playground's `preview` adapter. The preview runs in a fresh sandboxed frame with its own document. It receives its modules over a private message channel.

[gpu.z](examples/webgpu/gpu.z) configures the canvas, creates the shader module and pipeline, binds the buffer and submits draw commands. [main.z](examples/webgpu/main.z) builds the shader with `@meta(shade).emit(Output.Wgsl, layout)`, computes the camera and uniforms, and submits each frame. The [browser adapter](examples/webgpu/preview.js) awaits GPU setup and delivers input and animation events. The WAT tab shows the Wasm module. The JS tab shows a separate compilation through the JS backend. C and ARM64 report the unsupported browser binding.

[shader.z](examples/webgpu/shader.z) imports all ten functions from [`@pkg.std.math`](../std/math.zh). The emitted artifact determines how a call runs. For example, `sin` becomes the WGSL builtin in the shader, `Math.sin` with an `f32` result in JavaScript, and a call to the [native `sinf` binding](../std/math.z) in a native package.

To inspect the web shader on a Mac, run this from the repository root.

```sh
ZEN_STD="$PWD/std" ./build/mac-arm64/zen-native --target-os=web --emit=wgsl zen-playground/examples/webgpu/shader.z
```

## Actors and promises

[mailbox.js](mailbox.js) adapts the synchronous Zen `receive` method to browser promises. `send(mail)` copies an envelope, schedules delivery in order and resolves on acceptance. `settle(promise, completion)` translates fulfillment or rejection into a Zen message after the active Wasm call has returned. Closing the inbox prevents delivery of late completions.

[Mini Pi](examples/mini-pi/worker.js) uses one inbox per agent. Its worker only handles envelopes. The WebGPU `Display` actor accepts adapter, device and pipeline completions in order. It limits the queue to two outstanding submissions and stops drawing on failure. [runtime.js](runtime.js) handles module loading, console output and calling the shared entry point.

## Build and test

The launcher uses `build/mac-arm64/zen-native` on macOS and `build/zen-relinked` on Linux. Set `ZEN` to choose another compiler. Use `--port 0` for an available port. Restart after changing the playground sources. Stop with **Ctrl C**.

```sh
./zen-playground/check
```

The check needs curl, Bash and Node.js with MessageChannel and fetch support. It starts a private instance and checks all three examples, compiler outputs, permissions, model calls with mocked responses, diagnostics, concurrent builds and HTTP validation. No live model or credential is required.

## Host boundaries

The launcher builds [build.z](build.z). [launcher.z](server/launcher.z) sets resource limits through `sys/resource.h` and prints the bound loopback address through a Zen writer. [workers.z](server/workers.z) dispatches loopback sockets to two actors. [connection.z](server/connection.z) watches two sockets per actor. Each compiler job uses an isolated working directory. Use trusted source only. Working directories and process limits do not sandbox the compiler.

[http_policy.z](server/http_policy.z) and [site.z](server/site.z) enforce request framing, host, origin and size limits. Headers are limited to 8 KiB. A compile accepts 128 KiB, eight files, four seconds and 2 MiB of output.
