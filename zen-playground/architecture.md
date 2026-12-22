# Zen Playground architecture

The native host runs each project's `build.z`. The browser runs its `main* = () void`. The files selected by the build graph connect the two.

[Open the full-size diagram](architecture.svg)

![The launcher or an edited run triggers the same trusted host build. The local router serves its public outputs to the browser. A worker runs Hello World or Mini Pi, and a sandboxed iframe runs WebGPU.](architecture.svg)

## ASCII diagram

```text
ZEN PLAYGROUND
==============

HOST  (native Zen on loopback)
  |
  +-- zen-playground/run
  |     +-- discover examples/*/build.z, snapshot trusted inputs
  |     +-- compile editor, runtime helpers, Mini Pi policy + usage
  |     +-- build each starter at -O1 --------------------------+
  |     '-- start HTTP server                                  |
  |                                                            |
  +-- listener -> socket handoff -> 2 worker actors -> router  |
  |     |                                                      |
  |     +-- GET /examples + /examples/<name>/project.json       |
  |     +-- POST /examples/<name>/compile  (target "inspect")   |
  |     |     '-- validate sources + flags -> private job ------+
  |     '-- GET files and inspection results                    |
  |                                                            v
  |    zen build <project> --target web_wasm32 -O<n> --inspect <dir>
  |     |
  |     '-- trusted build.z -> build(b) -> app.files([...])
  |           |
  |           +-- index.z + declared files -> HTML, CSS, adapters
  |           |
  |           '-- main.z + imports
  |                 |
  |                 v
  |               parse -> CST -> selected AST -> sema
  |                 |                         |
  |                 |                         '-- checked API -> .zh
  |                 +-- WebGPU @meta(shade) -> WGSL -> constant pool
  |                 |
  |                 v
  |               lower -> verify -> optimize
  |                 |
  |                 +-- each body borrowed by compatible emitters
  |                 |     +-- Text IR, Backend IR, C, JS
  |                 |     +-- ARM64 if selection is portable
  |                 |     '-- WAT --------+--> WAT view
  |                 |                     '--> wat2wasm -> main.wasm
  |                 '-- selected imports + exports -> main.js loader
  |
  |    If target selection can differ, ARM64 reuses the parsed entry
  |    and resolves its own macOS imports, AST and IR.
  |
  '-- publish a revision
        +-- starter   /examples/<name>/
        '-- edited    /previews/<id>/   (latest 32)
              |
              +-- declared files from app.files([...])
              '-- inspect/<view> -> text or a diagnostic for that view

BROWSER
  |
  '-- editor -> local draft + optimization level
        |
        +-- unchanged starter -> use its published revision
        +-- new inputs -> one shared build request for this revision
        '-- switch tab -> GET inspect/<view> from the same revision
              |
              +-- JS | IR | C | WAT | ARM64 | Backend IR | .zh
              |     '-- display result, keep active preview alive
              |
              '-- Preview -> load matching main.js + main.wasm
                    |
                    '-- instantiate(host, imports, wasm) -> main() void
                          |
                          +-- Hello World  [worker]
                          |     '-- println -> console -> worker exits
                          |
                          +-- Mini Pi      [worker + parent page]
                          |     +-- room.start(pi) -> agents
                          |     +-- send -> FIFO mailbox -> receive
                          |     '-- page owns chat, board, key + usage
                          |           '-- model request when authorized
                          |                 +-- Ollama or OpenRouter
                          |                 '-- local Morph relay -> HTTPS
                          |
                          '-- WebGPU       [sandboxed iframe]
                                +-- DOM -> canvas -> Display actor
                                +-- adapter -> device -> pipeline
                                '-- input + frame -> submit -> completion
                                      '-- mailbox -> next frame or stop
```

## What runs where

| Owner | Entry point | Responsibility |
| --- | --- | --- |
| Launcher | [run](run) | Discover `examples/*/build.z`, snapshot trusted inputs, build starters and shared browser modules, then launch the server. |
| Native server | [build.z](build.z) → [workers.z](server/workers.z) | Listen on loopback. Transfer each accepted socket to a Zen worker actor. |
| Project build | [Hello World](examples/helloworld/build.z) · [Mini Pi](examples/mini-pi/build.z) · [WebGPU](examples/webgpu/build.z) | Declare the executable, generated files and assets to publish. |
| Editor page | [browser.js](browser.js) → [app.z](src/app.z) | Load the project, recover local edits, request builds, display diagnostics and manage the active preview. |
| Preview | [runtime.js](runtime.js) → [worker.z](src/worker.z) | Instantiate the downloaded Wasm module with its matching bindings. Check for a zero-argument `main` and invoke it once per launch. |

## One web build

The executable owns the file collection. In [the build API](../std/build.zh), `wasm = app.emit(Output.Wasm())` selects a module and `wasm.bindings(Language.JavaScript())` describes the loader for that module. Returning `app.files([...])` selects which files to publish. [The graph reader](../src/compiler/build_graph.z) follows the selected root, [the planner](../src/compiler/package.z) schedules the work and [the package driver](../src/compiler/package_command.z) runs it.

```mermaid
flowchart TD
    B["Trusted build.z"] --> E["Executable from main.z and its imports"]
    B --> H["HTML from index.z"]
    B --> A["Declared static files"]
    E --> P["Parse source into a CST, then build the AST"]
    P --> S["Resolve signatures and type-check bodies"]
    S --> R["Resolve compile-time expressions"]
    R -->|"WebGPU only"| G["Emit WGSL for shade"]
    G -->|"Shader text in the constant pool"| I["Lower, verify and optimize IR"]
    R --> I
    S --> Hdr["Header from the validated module"]
    I --> Ins["JS, IR, Backend IR, C"]
    I -->|"Portable selection"| Mac["ARM64"]
    P -->|"Target-dependent selection"| Darwin["macOS imports, AST, sema and IR"]
    Darwin --> Mac
    Hdr --> V["Inspection results and per-view diagnostics"]
    Ins --> V
    Mac --> V
    I --> W["Emit WAT"]
    W --> V
    I --> J["Generate bindings from the same program"]
    W -->|"wat2wasm"| M["main.wasm"]
    W -.->|"When selected"| T["main.wat"]
    J --> L["main.js"]
    H --> X["index.html"]
    X --> F["Public files selected by app.files"]
    A --> F
    M --> F
    T --> F
    L --> F
```

For each target body, [ir_input.z](../src/compiler/ir_input.z) checks types, resolves compile-time requests, lowers the body and applies the selected optimizations. The [WAT emitter](../src/compiler/emit_wat.z) and [binding generator](../src/compiler/emit_web.z) share that traversal. The assembler still consumes WAT when the build omits `main.wat` from the public files.

[The inspection backend](../src/compiler/inspect.z) sends a borrowed view of each verified body to the emitters while the body and constant pool are live. Each emitter retains its own output and diagnostic. A missing `main` still permits library inspection, and a failed C adapter leaves the WebGPU preview running. The JS tab shows the standalone program. The preview's `main.js` loads Wasm and translates calls across its host interface.

[Target selection](../src/compiler/ast_target.z) checks the entry, authored header and discovered imports. ARM64 consumes the shared bodies when selection is portable. A different `target.os` arm, retained runtime metadata or a potentially target-specific embedded output requests macOS specialization. The driver borrows the parsed entry and header for that pass. Host configuration and its trusted modules remain a separate compilation.

The editor keeps one build promise keyed by editable files and optimization level for the current project. Concurrent tab clicks await that same promise. Switching tabs reads an inspection file. If the server evicts a cached edited revision, the editor can rebuild it once.

## From Run to a live preview

```mermaid
sequenceDiagram
    participant Page as Browser editor
    participant HTTP as Zen router
    participant Job as Private build job
    participant Runtime as Worker or frame

    Page->>HTTP: GET /examples and /examples/{name}/project.json
    HTTP-->>Page: Projects and starter sources
    Page->>Page: Restore local draft and select revision
    alt Unchanged starter at -O1
        Page->>Page: Use /examples/{name}/
    else First request for changed sources or optimization level
        Page->>HTTP: POST /examples/{name}/compile
        HTTP->>Job: Validate files and stage target modules
        Job->>Job: Run trusted build.z for web_wasm32 with inspection
        alt Any inspection or runnable output available
            Job->>Job: Publish the completed directory in one rename
            Job-->>HTTP: /previews/{id}/
            HTTP-->>Page: Output path and build time
        else Build fails
            Job-->>HTTP: Diagnostic or failure
            HTTP-->>Page: Show error in the editor
        end
    end
    loop Tab changes on this revision
        Page->>HTTP: GET inspect/{view} under the revision root
        HTTP-->>Page: Output or a diagnostic for this view
    end
    opt Preview selected and runnable
        Page->>HTTP: GET main.js and main.wasm under the same root
        HTTP-->>Page: Matching loader and Wasm bytes
        Page->>Runtime: Transfer program and attach browser adapters
        Runtime->>Runtime: Instantiate, call main, then start registered inboxes
        Runtime-->>Page: Output, progress or error
    end
```

- [connection.z](server/connection.z) gives each server actor two connection slots. The reactor watches the inbox, socket readiness and deadlines. Each slot reads, writes, drains and closes before advertising that it can accept another socket.
- [site.z](server/site.z) dispatches requests. [catalog.z](server/catalog.z) serves the published files. The editor source list comes from a separate `project.json` endpoint.
- [request.z](server/request.z) validates submitted modules. The browser treats `build.z` and `index.z` as read-only. [web-build](server/web-build) resolves host imports against trusted inputs and publishes each successful run at its own URL. A private working directory and process limits do not sandbox the compiler. Use trusted projects.
- The editor ignores stale compile replies and messages from replaced previews. [editor.z](src/editor.z) maps source diagnostics back to the relevant tab and selection.

## Three runtime paths

### Hello World

[main.z](examples/helloworld/main.z) calls `println`. The web implementation of [standard output](../std/stdout_web.z) writes through the worker's console adapter. The page displays the line in the live region from [index.z](examples/helloworld/index.z). When `main` finishes, the editor stops the worker.

### Mini Pi

[main.z](examples/mini-pi/main.z) registers Pi through `room.start`. Once `main` returns, [worker.js](examples/mini-pi/worker.js) attaches a FIFO inbox to each Zen agent. [The parent page](examples/mini-pi/preview.js) owns the chat, board and connection. The launcher compiles trusted copies of [the policy](examples/mini-pi/agent.z) and [usage accounting](examples/mini-pi/usage.z) for that page.

```mermaid
sequenceDiagram
    participant Page as Mini Pi page
    participant Worker as Worker adapter
    participant Agent as Zen Agent
    participant Inbox as Recipient mailbox
    participant Model as Selected provider

    Page->>Worker: Send command with addresses and message ID
    Worker->>Agent: submit from UI or send from an agent
    Agent-->>Worker: Mail with sender, recipient and message ID
    Worker->>Inbox: Queue a copy of the envelope
    Inbox->>Agent: Deliver to receive after the export returns
    Agent-->>Inbox: Accept or reject
    Inbox-->>Worker: Delivery result
    Worker-->>Page: Acknowledgment or error
    opt Connected model and authorized inference
        Page->>Model: Request completion with conversation context
        Model-->>Page: Response, tool calls and usage
        Page->>Page: Check permissions and account for usage
    end
```

The worker handles envelopes. Message text and credentials stay outside that worker. The page keeps the key in memory while connected. [The model adapter](examples/mini-pi/agent.js) contacts Ollama or OpenRouter directly. For Morph, the page sends the bearer token and request to the [local relay](server/morph.z), which forwards them over HTTPS to the configured provider endpoint.

### WebGPU

The parent loads the document from [index.z](examples/webgpu/index.z) in a sandboxed iframe and transfers the program over a private `MessageChannel`. [main.z](examples/webgpu/main.z) creates the canvas, gets the WebGPU context and supplies the embedded shader. At compile time, `@meta(shade).emit(Output.Wgsl, layout)` generated that shader from [shader.z](examples/webgpu/shader.z).

```mermaid
stateDiagram-v2
    [*] --> Adapter: Start Display actor
    Adapter --> Device: Adapter accepted
    Device --> Pipeline: Device accepted
    Pipeline --> Drawing: Pipeline accepted
    Drawing --> Drawing: Submit while fewer than two frames are pending
    Drawing --> Drawing: Completion frees a slot
    Adapter --> Stopped: Setup failure
    Device --> Stopped: Setup failure
    Pipeline --> Stopped: Setup failure
    Drawing --> Stopped: Submission failure or device loss
    Stopped --> [*]
```

[The browser adapter](examples/webgpu/preview.js) translates promise outcomes into messages for the Zen `Display` actor. [mailbox.js](mailbox.js) delivers them after the active Wasm call returns. The actor checks the expected stage before advancing. Closing the inbox suppresses late deliveries. Input and animation events drive the camera and [GPU commands](examples/webgpu/gpu.z).

[Run the playground and its integration checks](README.md#build-and-test)
