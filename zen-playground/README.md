# Zen Playground

Start the local server from the repository root. You need a [native Zen compiler](../dev/README.md#run-zen-directly-on-an-apple-silicon-mac), a POSIX shell and a C11 compiler with pthreads.

```sh
./zen-playground/run
```

Open [127.0.0.1:7331](http://127.0.0.1:7331/). In **Alpine sunset**, change `Sun.x` to `60` and press **Run** or **⌘ Enter** (**Ctrl Enter** on Linux). The sun and its reflection move together. Select **IR**, **JS**, **C**, **WAT**, **ARM64**, **Backend IR** or **.zh** to inspect what the compiler emits. Change the optimization level in the bottom right.

Use **+** to add `helpers` or `helpers.z`. Import its starter function in `main.z` with `{answer} = @pkg.local.helpers`. Module names must be unique ignoring case. Each example keeps its edits in the tab until you reload. **Reset** restores the selected example, and the download button saves the active file.

**Tab** inserts four spaces. **Escape** leaves expanded output. The console shows the offending line and a caret at the start of the compiler diagnostic. Click the file and line to select the source range in the editor.

## Entry points

- A zero-argument `main*` prints its return value in the console. [Hello, Zen!](examples/hello/main.z) shows the browser log binding.
- `pixel* = (x: usize, y: usize, frame: usize) usize` supplies one `0xRRGGBB` color per pixel for the 160 × 96 preview. It takes precedence over `main*`. See [Plasma waves](examples/plasma/main.z).

## Build and test

The launcher uses `build/mac-arm64/zen-native` on macOS and `build/zen-relinked` on Linux. Set `ZEN` to the path of another compiler or `CC` to select the C compiler. Use `--port 0` for an available port. Stop with **Ctrl C**. Each launch rebuilds into a temporary directory, so restart after changing the playground sources.

```sh
./zen-playground/check
```

The check starts a private instance and sends requests with curl. It compares each generated browser module with direct compiler output and exercises concurrent builds, diagnostics and rejected requests.

## Where the code runs

| Source | Responsibility |
| --- | --- |
| [app.z](src/app.z), [editor.z](src/editor.z), [worker.z](src/worker.z) | Zen emits JavaScript with `--target-os=web --emit=js -O2`. Zen handles editing shortcuts, file actions, build state, highlighting, diagnostic locations, playback, timeouts and pixel rendering. [preview.zh](src/preview.zh) defines the messages exchanged with the worker. |
| [project.z](src/project.z) | Both the browser and server compile this module for source filename and duplicate checks. |
| [browser.js](browser.js), [runtime.js](runtime.js) | Browser adapters for DOM events, fetch, file storage in the tab, Web Workers, module loading and canvas buffers. Their Zen interfaces are [browser.zh](src/browser.zh) and [runtime.zh](src/runtime.zh). |
| [workers.z](server/workers.z) | Starts the loopback listener, sets the pool size and hands each connection to a worker. |
| [http_policy.z](server/http_policy.z), [site.z](server/site.z), [request.z](server/request.z), [reply.z](server/reply.z) | Check the origin, request limits and JSON, select assets, assemble compiler arguments and send responses. |
| [sock](../std/sock.zh), [actor](../std/actor.zh), [mailbox](../std/mailbox.zh), [io](../std/io.zh), [http](../std/http.zh), [json](../std/json.zh), [process](../std/process.zh) | Reusable Zen APIs for socket I/O, detached actors, message passing, buffers, HTTP parsing and status codes, JSON strings and child processes. |
| [Native adapters](../std/native/), [launcher.c](server/launcher.c) | Platform socket structures and constants, thread startup, pipes, file mappings and child execution. The playground adapter sets signal handling and resource limits and prints the startup result. |

The launcher runs `zen build` on [build.z](build.z). The launcher supplies the port and compiler path through the environment. The native entry point lives in [workers.z](server/workers.z). The package builder resolves `@pkg.std` imports and compiles the required native adapters. Each idle worker posts its mailbox address to the listener. The listener takes one address before accepting a connection, then transfers the socket descriptor to that worker. Each worker reserves its own `DynVec<SystemAllocator>`, serves one request, finishes the socket and resets the buffer length for reuse. When both workers are busy, further connections wait in the OS backlog.

## Local development limits

The server listens on IPv4 loopback. It accepts GET for the bundled assets and POST with a JSON body and one `Content-Length` for `/compile`. Limits are 8 KiB of headers, 128 KiB of body, eight source files, four seconds per compiler process and 2 MiB of compiler output. Each request closes its connection. There is no TLS, keep-alive or chunked transfer support.

The native compiler reads the editor files in a fresh temporary directory using standalone sibling imports. This mode has no package fetch step. The browser executes emitted JavaScript in a worker with a three-second limit per call to `main` or per frame. The other targets are for inspection. ARM64 selects macOS and the other tabs select the web target. Use trusted source only. A separate working directory and process limits do not sandbox the compiler.
