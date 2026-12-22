# Zen project map

Start with the [native starter](../zen-starter/src/cli.z) if you want to write a program. Start with the [Hello World source](../zen-playground/examples/helloworld/main.z) if you want to edit and run in a browser.

## Which compiler is this?

This guide describes the newer development checkout. The public [zen-v3 snapshot at 2fede0f](https://github.com/lantos1618/zen/tree/2fede0fa063168c41c87c9a4c9e9db29086572cc) has the C and IR self-hosted driver, the C++ bootstrap and its own [starter instructions](https://github.com/lantos1618/zen/blob/2fede0fa063168c41c87c9a4c9e9db29086572cc/zen-starter/README.md). The older `.zen` editor extension expects a different compiler.

## Try one change

From the repository root on Apple silicon, with the [native compiler built](../dev/README.md#run-zen-directly-on-an-apple-silicon-mac), run

```sh
zen=./build/mac-arm64/zen-native
mkdir -p build/packages
out=$("$zen" build zen-starter/Package.z -o build/packages)
"$out/targets/triage/triage"
```

The program prints `Queue for support`. In [cli.z](../zen-starter/src/cli.z), try handling the result of `ticket(true, true)`. The [triage function](../zen-starter/src/main.z) returns 2 for a blocked customer. The current CLI only accepts 1. Make it print `Page on-call` for 2 and keep the existing output for 1. The [header](../zen-starter/src/main.zh) describes all three outcomes.

To check the library without linking an executable, run

```sh
"$zen" --emit=ir zen-starter/src/main.z >/dev/null
```

The compiler returns a nonzero status on errors and reports UTF-8 byte ranges. Use the package build for the CLI because its imports depend on the manifest.

## Editing with Sting

With the updated Sting Release installed, open the starter from the Zen repository root.

```sh
sting zen-starter/src/cli.z
```

1. Put the caret after `triag` in the call to `triage_ticket` and press Control-Space. The completion replaces the whole identifier.
2. Hover over `triage_ticket` to see the signature and action codes. Press F12 to visit its declaration in [main.zh](../zen-starter/src/main.zh). F12 on the declaration opens the implementation in [main.z](../zen-starter/src/main.z).
3. Press F12 on `println` in the caller to visit [stdout.zh](../std/stdout.zh). Try completion after `@pkg.std.` in the import.
4. Replace the final `1` with `false` to see the compiler's type error. Undo the edit to clear it.

The helper reads the `starter` alias from [Package.z](../zen-starter/Package.z). Save edits to other files before using them in the caller. Import lookup reads static paths without executing build code or fetching dependencies.

## From source to program

```text
build.z (host program) or Package.z (manifest)
    |
    +-- select products, packages, libraries and target
    |
    +-- .z implementations and .zh interfaces
            |
            v
        Tree-sitter -> module AST -> signatures and semantic checks
                                              |
                                              v
                                    checked functions -> lowered IR
                                                             |
              +----------------------+-----------------------+----------------+
              |                      |                       |                |
         C / native             TextIr / BackendIr       JS / WAT           WGSL
       link executable          inspect or interpret     browser + host     shader
```

| Area | What you can try | Boundary to watch |
| --- | --- | --- |
| Language | [Records, variants, methods, traits, generics and guards](language-reference.md) | The bootstrap and self-hosted checkers differ on some cases, including [a binding named Res](https://github.com/lantos1618/zen/issues/128). |
| Compiler | [Signature collection](../src/compiler/signatures.z), [lowering](../src/compiler/lower.z) and [backend dispatch](../src/compiler/emission.zh) | The checked examples cover specific programs. See [remaining checker differences](bootstrap-review.md#remaining-differences). |
| Build and packages | [Write a build program](build-design.md#writing-a-build-program), declare dependencies, generate interfaces and link native libraries | A build program executes on the host. Only run projects you trust. |
| Runtime | [Actors](../tests/compiler/actor_client.z), [streams](../tests/compiler/stream_client.z), [allocators](../std/mem.zh) and [sockets](../std/sock.zh) | Native resources and browser adapters have different host requirements. |
| Foreign code | [SDL2](../dev/examples/sdl2/README.md), [browser bindings](../zen-playground/README.md) and [shader source](../zen-playground/examples/webgpu/shader.z) | The SDL2 demo needs a local library. The shader needs WebGPU. |
| Editor | [Playground](../zen-playground/README.md) highlighting and compiler diagnostics, plus [Sting's separate language server](#editing-with-sting) | Sting provides completion, hover and definitions for local, standard and file-backed remote imports. Aggregate and remote imports receive syntax checks only. |

## What the checks measure

The [backend matrix](target-coverage.md) has 76 passing probes each for C, TextIr, BackendIr, WAT, MacArm64, MacObject and JS. WGSL runs seven floating-point cases. The other 69 fall outside the shader ABI. The JS self-build reproduced 95 compiler modules byte for byte on the reviewed checkout.

On this Apple silicon checkout, the [package benchmark](../dev/benchmark-mac) timed seven end-to-end builds per scenario through signed executable publication. With the same warm parent and cached host objects, the median was **115.09 ms** with reuse and **302.58 ms** with `ZEN_REBUILD=1`. Promoting a fresh parent and rebuilding host objects took **741.61 ms** median in the default run. Treat these as local observations. Rerun both commands on the same machine to compare revisions.

```sh
./dev/benchmark-mac --package --runs=7
ZEN_REBUILD=1 ./dev/benchmark-mac --package --runs=7
```
