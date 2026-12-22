# Zen development

Run `./zen-playground/run` with a native Zen compiler and a C11 compiler to build the [local playground](../zen-playground/README.md). The Zen server serves the editor and compiles your examples. Run `./zen-playground/check` for the loopback smoke tests.

Start with the [starter program](../zen-starter/README.md). With the Linux VM running, this command checks the manifest with the C++ seed and the self-hosted Zen compiler. The check captures the output. It passes only if both executables print `Queue for support` and exit successfully.

```sh
./dev/vm shell make -j2 check-package-link
```

For a native build see [Apple silicon](#run-zen-directly-on-an-apple-silicon-mac). The [build diagrams](../docs/header-build-states.md) show when headers become visible. See [tested outputs](../docs/target-coverage.md) for supported examples and [compiler review](../docs/bootstrap-review.md) for gaps between the two compilers.

The [text statistics example](examples/zen_example/README.md) selects public names from `@pkg.local`, a specific module from `@pkg.local.ascii`, and a vendored library from `@pkg.remote.chart`. See [how imports resolve](../docs/build-design.md#named-local-imports) in each build mode. Run `make check-package-fetch` with Git installed to test a pinned dependency offline.

[Afterglow](examples/sdl2/README.md) draws an interactive landscape using SDL2. Its `NativeLibrary` target loads headers and a prebuilt library from a sibling directory. Run `make check-native-library` with Clang available to test this path without installing SDL2.

The [compiler cleanup checklist](../docs/reviews/compiler-cleanup.md) records the files reviewed, what changed and how the changes were checked.

The [compiler architecture audit](../docs/reviews/compiler-architecture-audit.md) maps source tokens and repeated work to specific compiler functions, with proposed changes and checks for preserving behavior.

## Project layout

| Path | What lives there |
| --- | --- |
| [`build.z`](../build.z) | Compiler package manifest. Run `zen build . --target macos_arm64` from the repository root. |
| [`src/compiler/`](../src/compiler/) | Zen compiler, CLI and host drivers. |
| [`std/`](../std/) | Memory, OS, socket, actor and utility modules. [System allocation](../std/mem.z) binds directly to C11. |
| [`src/host/`](../src/host/) | Tree-sitter cursor, file I/O, Git fetching, external tools and the Linux SHA-256 adapter. |
| [`src/stage0/`](../src/stage0/) | The C++ bootstrap compiler. |
| [`tests/compiler/`](../tests/compiler/) | The maintained compiler checks and their Zen fixtures. |
| [`dev/examples/`](examples/) | Examples for the bootstrap and the custom backend test. |
| [`dev/bench/`](bench/) | Self-build benchmarks and [C and Zen comparisons](bench/hello/). |
| [`dev/ir/`](ir/) | Standalone IR decoder, interpreter and external backend driver. |
| [`dev/linux/`](linux/) | Lima configuration and provisioning for [`./dev/vm`](vm). |
| [`dev/experiments/`](experiments/) | Video render scripts and local media. |

### From source to a Mac executable

The [Zen entry point](../src/compiler/main.z) selects a command. The [file driver](../src/compiler/file_driver.z) loads a source and its header. The [catalog driver](../src/compiler/catalog_driver.z) follows target-specific imports and checks aliases and cycles. The [batch driver](../src/compiler/batch_driver.z) prepares modules, stages interfaces and passes compiled objects to the [Mac link driver](../src/compiler/mac_link_driver.z). Zen callers can use the [compiler API](../src/compiler/compiler.zh) directly.

For `zen build` and `zen test`, the [package driver](../src/compiler/package_command.z) creates the workspace and runs the [package plan](../src/compiler/package.z). Zen handles [standard library discovery](../src/host/zen_host_std.z), [Git dependencies](../src/host/zen_host_git.z) and [external tools](../src/host/zen_host_tools.z) through the FFI. Native code calls libc directly. Generated C uses [POSIX bindings](../src/host/zen_host_posix.h). The C++ seed uses the corresponding C helpers in `src/host/`.

The [shared module list](../src/compiler/modules) names the Zen sources. Each build adds its SHA-256 provider. The [root manifest](../build.z) also lists the C sources for the parser, [interface cache](../src/compiler/driver.c), [worker threads](../src/compiler/batch_driver.c) and [platform-specific stat layouts](../src/compiler/native_driver.c). [main.h](../src/compiler/main.h) describes the compiler's C ABI.

| Stage | Source |
| --- | --- |
| Parse | [Tree-sitter bridge](../src/host/zen_host_parse.c) → [Zen snapshot tags](../src/compiler/cst_snapshot.z) → [module AST](../src/compiler/ast_module.z) |
| Check | [Target OS and imports](../docs/compiler-reference.md#target-os-and-foreign-calls) → [signatures](../src/compiler/signatures.z) → [expressions](../src/compiler/sema_expr.z) → [ownership](../src/compiler/sema_ownership.z) |
| Lower | [Lowering](../src/compiler/lower.z) → [IR](../src/compiler/ir.z) → [optimization](../src/compiler/ir_optimize.z) |
| Emit | [Mac backend](../src/compiler/emit_mac_arm64.z) → [instruction selection](../src/compiler/emit_arm64_select.z) → [assembly or instruction words](../src/compiler/emit_arm64_code.z) |
| Link | [Mach-O object](../src/compiler/emit_macho_object.z) → [link](../src/compiler/macho_link.z) → [sign](../src/compiler/macho_sign.z) |

The compiler calls `zen_host_snapshot_cst_checked` for source files and interfaces. The [parser fixture](../tests/compiler/zen_parse_file.z) uses the smaller `zen_host_parse_bytes` status API. [Zen catalog helpers](../src/host/zen_host_parse.z) handle module boundaries and map error spans back to the source.

## Where the VM mounts the project

The Lima instance `zen-v3` shares the **whole project root** with the guest via read-write VirtioFS:

| Mac (this checkout) | Lima guest |
| --- | --- |
| `~/Documents/zen-v3` | `/workspace/zen` |
| `~/Documents/zen-v3/dev` | `/workspace/zen/dev` |
| `~/Documents/zen-v3/docs` | `/workspace/zen/docs` |

These are the same files. Guest edits and deletions affect the Mac checkout too. The mount is visible **inside the guest**, not at `/workspace/zen` on the Mac.

From the project root on the Mac:

```sh
./dev/vm status       # Check whether the instance is running
./dev/vm start        # Start the instance if needed
./dev/vm shell        # Open a guest shell in /workspace/zen
./dev/vm shell findmnt --mountpoint /workspace/zen
```

[`vm`](vm) passes the current project root to [`vm.yaml`](linux/vm.yaml) when creating a new instance. [`provision.sh`](linux/provision.sh) installs the base toolchain in the guest. An existing instance reuses its saved Lima config (`~/.lima/zen-v3/lima.yaml` by default), so moving this directory does not automatically update the source of the mount. If the launcher cannot find Lima, set `ZEN_LIMACTL` to the path of your `limactl` executable.

## Build the bootstrap compiler

From the Mac checkout, build and run the compiler inside the shared LinuxArm64 VM.
To regenerate parser sources or editor metadata, run `tree-sitter generate grammar.js` with Tree-sitter 0.27.2. Keep `src/parser.c`, `src/tree_sitter/parser.h` and `src/grammar.json` in the source tree. The editor schema and scanner-only headers can be generated on demand.

A first build needs Make, a C11 compiler, a C++17 compiler and the Tree-sitter development library. GCC and G++ work. The [bootstrap compiler](../src/stage0/) uses the [checked-in C parser](../src/parser.c), so no installed Zen compiler or parser generator is needed. `make build/zen` builds the seed. `make build/zen-relinked` uses it to build the Zen compiler and then runs that compiler on its own sources.

```sh
./dev/vm shell make -j2
./dev/vm shell ./build/zen --emit=ir dev/examples/zen_tag_flags.z
./dev/vm shell ./build/zen --emit=c dev/examples/zen_tag_flags.z -o build/tag_flags.c
./dev/vm shell cc -std=c11 -c build/tag_flags.c -o build/obj/tag_flags.o
```

The bootstrap supports fixed-width integers, pointer-width integers, and `f32` and `f64`. Numeric literals take their type from context when possible. Integer overflow and out-of-range unsigned shift counts call `abort()` in generated C. Run the numeric boundary tests with `./dev/vm shell make check-numbers`. [Numeric rules](../docs/language-reference.md#expressions-and-matching)

[`zen_count_byte.z`](examples/zen_count_byte.z) counts matching bytes in a slice. A Boolean match selects whether to increment the count.

[`zen_slice_bytes.z`](examples/zen_slice_bytes.z) constructs a local `Vec<u8, 2>`, passes a read-only borrow with `bytes.slice()`, and indexes it with a bounds check. A slice can be returned when it borrows from parameters. Sema rejects a return that may borrow a local vector, including through a binding, match, or call.

Omit `-o` to write to stdout. The C backend prefixes names with `zen_`, so the example exports `zen_tag_flags` with signature `uint8_t zen_tag_flags(uint8_t)`. [`std/bytes.z`](../std/bytes.z) provides checked big- and little-endian `u16` reads.

The Zen-built compiler can print the verified IR it uses for C emission.

```sh
./dev/vm shell make -j2 build/zen-compiler
./dev/vm shell ./build/zen-compiler --emit=ir tests/compiler/zen_control_flow.z
```

Start at `entry` and follow the `s` labels for control flow. The `values` section defines typed operands with `v` labels. Each step evaluates the operands it uses, so a loop reevaluates its condition at each visit and a match evaluates the selected arm. The C++ bootstrap prints its own IR format.

The [reference interpreter](ir/interpreter.js) executes the verified dump with 64-bit integers, checked arithmetic, borrows, and byte storage. Run `./dev/vm shell make check-zen-runtime check-zen-control-flow` to compare JS and interpreted results, writes and traps with generated C at `-O0` and `-O2`. The native C harness uses the real host bindings. JS and interpreted runs use test bindings for allocation, file descriptors, and the seed-built mask import.

Run `./dev/vm shell make check-zen-coverage` for GCC line and function counts on the generated fixture C at `-O0`. The target lists missed lines and checks that every reported fixture function ran. It also checks the expression and statement choices in `grammar.js` against parse trees from runtime fixtures. A hit shows an example of that syntax family. It does not guarantee every form or combination works.

## Run the stdout example

[One caller](examples/stdout/main.z) imports `println` from [std.stdout](../std/stdout.z). Its compile-time selector chooses [native descriptor output](../std/stdout_native.z), [Windows stdio](../std/stdout_stdio.z), or the [web console](../std/stdout_web.z). From the project root, run the [comparison](../tests/compiler/check-stdout.sh) with a current Zen-built compiler, a C compiler and Node.

```sh
CC=cc sh tests/compiler/check-stdout.sh ./build/zen-relinked
```

The check runs the native package and web modules, compiles the Windows selection through C, verifies the emitted JS binding, and rejects incompatible host signatures. The native output is `Hello, Zen!` followed by a newline. The web output is one console message.

To try the web output separately, emit the standard-library modules and the caller into an empty directory.

```sh
out=$(mktemp -d)
src=dev/examples/stdout
zen=./build/zen-relinked
export ZEN_STD="$PWD/std"
"$zen" --target-os=web --emit=js --interfaces "$out" std/stdout_web.z -o "$out/stdout_web.mjs"
"$zen" --target-os=web --emit=js --interfaces "$out" std/stdout.z -o "$out/stdout.mjs"
"$zen" --target-os=web --emit=js --interfaces "$out" "$src/main.z" -o "$out/main.mjs"
(cd "$out" && node --input-type=module -e '
  import { instantiate as main } from "./main.mjs";
  import { instantiate as stdout } from "./stdout.mjs";
  import { instantiate as web } from "./stdout_web.mjs";
  const env = { console: { log: console.log } };
  Object.assign(env, web(env), stdout(env, env));
  main(env, env).greet();
')
```

## Run Zen directly on an Apple silicon Mac

The Zen compiler can rebuild itself on macOS through C, ARM64 assembly or direct Mach-O objects. Use a separate build directory so the VM keeps its Linux objects. From the repository root, with Xcode command line tools installed, the following builds the pinned Tree-sitter runtime locally, checks that Zen reproduces its C, assembly and objects, and installs the C build, the two system-linked builds and the Zen-linked build under `build/mac-arm64/`.

```sh
(
    set -eu
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    cp -R Makefile src std tests zen-starter "$work/"
    curl -fsSL https://github.com/tree-sitter/tree-sitter/archive/refs/tags/v0.27.2.tar.gz -o "$work/ts.tgz"
    echo "356528363bf7fbad12a2cfeb5a2678c0118ef886a4d69ad9a379db5fdef0735f  $work/ts.tgz" | shasum -a 256 -c -
    mkdir -p build/mac-arm64
    tar -xzf "$work/ts.tgz" -C build/mac-arm64 tree-sitter-0.27.2/lib
    lib="$PWD/build/mac-arm64/tree-sitter-0.27.2/lib"
    clang -arch arm64 -O2 -I"$lib/include" -I"$lib/src" -c "$lib/src/lib.c" -o "$work/tree-sitter.o"
    make -C "$work" -j6 TREE_SITTER_CFLAGS="-I$lib/include" TREE_SITTER_LIBS="$work/tree-sitter.o" \
        CFLAGS="-O2 -Wno-parentheses-equality" check-zen-self-build check-zen-mac
    cp "$work/tree-sitter.o" build/mac-arm64/tree-sitter.o
    for name in zen-relinked zen-direct zen-object zen-native; do
        dest=build/mac-arm64/$name
        if [ "$name" = zen-relinked ]; then dest=build/mac-arm64/zen; fi
        cp "$work/build/$name" "$dest.$$"
        mv "$dest.$$" "$dest"
    done
)
./build/mac-arm64/zen --emit=ir tests/compiler/zen_usize_arithmetic.z
```

## Native rebuilds from a previous Zen compiler

After bootstrapping, run the [compiler package](../build.z) from the repository root. The command writes a fresh executable and prints its directory.

~~~sh
export PATH="$PWD/build/mac-arm64:$PATH"
out=$(zen build . --target macos_arm64)
"$out/zen" --list-backends
next=$("$out/zen" build . --target macos_arm64)
cmp "$out/zen" "$next/zen"
~~~

The [package planner](../docs/build-design.md#building-zen-on-apple-silicon) runs the in-memory batch and signs its Mach-O output. Use the [direct launcher](zen-native) for a custom Tree-sitter installation or explicit optimization level. Give it a new output path for each build.

```sh
export ZEN_TREE_SITTER="$PWD/build/mac-arm64/tree-sitter-0.27.2/lib"
out=$(mktemp -d)
./dev/zen-native -o "$out/zen"
"$out/zen" --list-backends
ZEN="$out/zen" ./dev/zen-native --rebuild-host -o "$out/next"
cmp "$out/zen" "$out/next"
```

The launcher reads the [module list](../src/compiler/modules) and starts one Zen process without Make. Worker threads share imported ASTs and pass Mach-O buffers to the [Zen linker](../src/compiler/macho_link.z). Generated headers, registry source and Zen objects stay in memory. Zen embeds the ad hoc signature before publishing the executable.

Set [the optimization level](../docs/build-design.md#compiler-optimization-levels) with `./dev/zen-native -O2 -o /tmp/zen-optimized` or `ZEN_OPT=-O2 ./dev/benchmark-mac --direct --runs=12`. The default is `-O1`. Use a seed built with flag support. Building an optimized compiler changes how the compiler itself runs. Its default for the programs it compiles still comes from [build.z](../src/compiler/build.z).

`ZEN` defaults to `build/mac-arm64/zen-native`. Use `TREE_SITTER_OBJECT` to override `build/mac-arm64/tree-sitter.o`. The launcher caches the native support and parser objects under `build/mac-arm64/obj`. It rebuilds missing or stale objects alongside Zen compilation. Use `--rebuild-host` to force that step, for example after changing `CC`. Older host generations stay in the cache so concurrent builds can finish. You can clear the cache when no builds are running.

### Rebuild with Make

In a separate Mac build directory, `make zen-native ZEN_STAGE0=path/to/zen` also starts Zen once. It stages interfaces and registry files on disk and keeps Zen objects in memory.

Use a current seed with `--build-mac`, the SHA-256 binding and support for `aligned_alloc`. The seed also generates the registry, which imports the [emission loop](../src/compiler/emission.zh). If the generated registry requests an obsolete interface or the linker cannot resolve `_CC_SHA256` or `_aligned_alloc`, run the [Mac bootstrap](#run-zen-directly-on-an-apple-silicon-mac) above with the current C++ seed. The resulting `build/mac-arm64/zen-native` can build the next generation directly.

`make zen-native-files ZEN_STAGE0=path/to/zen` writes Zen objects to disk and starts Zen again to link them. Both targets install `build/zen-native`. Supply a relocatable Tree-sitter object as `tree-sitter.o` or set `TREE_SITTER_OBJECT`. `check-zen-mac-link` compares two generations of file-based outputs, checks both forms of `--build-mac` against the reference executable and uses a C compiler for the FFI regression fixtures.

Both Make targets rebuild and sign every time. They keep the installed executable when the complete signed bytes and executable mode match. A changed executable replaces it atomically. Run `make zen-native ZEN_STAGE0=build/zen-native` after the first successful build to reuse the installed compiler across unchanged rebuilds. The direct launcher and fresh-parent benchmark still produce a new file on each run.

### Compile and link in one Zen process

```text
zen --build-mac [--jobs=N] --memory [--registry imports.z outputs.zh registry.z] \
    --interfaces DIR -o NEW_PROGRAM [--wait-for-objects] [--objects HOST.o ...] \
    -- INPUT.z ...

zen --build-mac [--jobs=N] [--registry imports.z outputs.zh registry.z] \
    --interfaces DIR -o NEW_PROGRAM [--wait-for-objects] [--objects HOST.o ...] \
    -- INPUT.z NEW_HEADER.zh|- ...
```

With `--memory`, list sources only. For `lib/foo.z`, Zen uses `lib/foo.zh` if present or generates a private interface. Other inputs import it as `@pkg.local.foo`. Module names must be unique across directories. Zen falls back to `DIR/module.zh` for header-only dependencies.

Without `--memory`, pair each source with a new header path under `DIR` or `-` to skip generation. Both forms require a fresh executable path. Link order matches `--link-mac` with host objects first, then Zen modules in argument order. Omit `--wait-for-objects` when host objects are ready. To overlap host and Zen compilation, pass the flag and send the ASCII byte `1` on standard input when the host build succeeds. Zen waits for this signal before linking.

To link a standalone program directly on Apple silicon, export a zero-argument `main` returning an exit code.

```sh
out=$(mktemp -d)
zen=./build/mac-arm64/zen-native
printf 'main* = () usize { 0 }\n' > "$out/main.z"
"$zen" --build-mac --memory --interfaces "$out" -o "$out/program" -- "$out/main.z"
"$out/program"
```

To keep the object for inspection, use the two separate commands on the same input.

```sh
"$zen" --emit=mac-object "$out/main.z" -o "$out/main.o"
"$zen" --link-mac -o "$out/from-file" "$out/main.o"
```

The linker accepts 64-bit ARM macOS objects with ordinary code, data and literals. It resolves Zen definitions and a limited set of libSystem imports, applies branch, page, GOT and pointer relocations, and writes a signed position-independent executable. It prefers a host `_main` over `_zen_main`. The image must fit within the ARM branch range (under 128 MiB). Use a system linker for archives, custom dylibs, thread-local data, constructors, C++ exceptions or foreign debug information.

### Debug a native Zen program

Pass `-g` to `--emit=mac-object` or `--build-mac`. Zen embeds DWARF v4 function names, source paths and statement lines in the signed executable. LLDB can set breakpoints by source line even after the intermediate objects are gone. Use `-O0` to keep statements that optimization might fold together.

```sh
"$zen" --build-mac --memory -O0 -g --interfaces "$out" -o "$out/debug" -- "$out/main.z"
lldb -o 'breakpoint set -f main.z -l 1' "$out/debug"
```

The [debugging test](../tests/compiler/check-mac-debug.sh) checks line lookups across two modules. Local variable locations, imported template bodies and debug information from C objects remain unsupported. Ordinary builds omit the debug sections and source paths.

The [Zen signer](../src/compiler/macho_sign.z) writes the load command, CodeDirectory, page hashes and empty requirements for the ad hoc identity `zen`. [Provider selection](../src/compiler/sha256.z) happens when building the compiler. [macOS](../src/compiler/sha256_macos.z) binds directly to CommonCrypto's `CC_SHA256`. [Linux](../src/compiler/sha256_linux.z) opens the hash operation, allocates the digest, exchanges bytes and closes the descriptors in Zen. It binds directly to `malloc`, `free` and `close`. The [AF_ALG bindings](../src/host/zen_host_sha256_linux.c) handle Linux constants, socket addresses, raw pointers and freeing the buffer after a failed receive. The [portable provider](../src/compiler/sha256_posix.z) expects `zen_host_sha256` from the embedding host, as in the [JS self-build](../tests/compiler/check-js-compiler.mjs). Apple’s `codesign` verifies test images. Distribution identities and notarization are outside the scope of the local signer.

## Shared interface parsing and ARM64 emission

For a single module, write generated headers to a separate directory so you can repeat the command. When compiling `spans.z`, Zen reads an adjacent `spans.zh` as input unless you select another header with `--header`. Writing the first output beside the source therefore makes it an input on the next run. Zen refuses to overwrite either an automatically discovered header or an explicit one. Changing `-o` leaves the adjacent header active. If its declarations are stale, update them or pass a matching header with `--header`.

```sh
out=$(mktemp -d)
./build/mac-arm64/zen --emit=zh tests/compiler/modules/spans.z -o "$out/spans.zh"
cmp "$out/spans.zh" tests/compiler/modules/spans.expected.zh
```

For one batch the compiler caches parsed headers by file identity. It builds each imported AST once per snapshot and module name, including imports used to generate the registry. Each caller still gets its own import order, visibility checks and diagnostics. See [what the batch shares](../docs/header-build-states.md#what-the-batch-shares) for the two reuse counters. Use stable input files for the duration of the batch. Outputs must be new paths. With `--batch`, files completed before a later failure remain available.

```sh
out=$(mktemp -d)
./build/mac-arm64/zen --batch --emit=ir --interfaces tests/compiler/modules/discovery -- \
    tests/compiler/modules/discovery/client.z "$out/one.ir" \
    tests/compiler/modules/discovery/client.z "$out/two.ir"
cmp "$out/one.ir" "$out/two.ir"
```

For a set of modules built together, `--batch-with-headers` accepts triples of source, output and interface paths. Use `-` as the third path for a module that needs no generated interface. Put generated interfaces under the same directory spelling passed to `--interfaces`. The example lists the caller first.

```sh
out=$(mktemp -d)
./build/mac-arm64/zen-native --batch-with-headers --jobs=2 --emit=c --interfaces "$out" -- \
    tests/compiler/modules/span_caller.z "$out/caller.c" - \
    tests/compiler/modules/spans.z "$out/spans.c" "$out/spans.zh"
cmp "$out/spans.zh" tests/compiler/modules/spans.expected.zh
```

Workers parse the sources and stage declarations privately. The driver shares parsed interfaces across modules. Zen reuses each source AST for body checks and emission. A failed check discards the batch's staged outputs. Standalone `--emit=zh` still checks bodies. The native Make target requests ten workers by default. Larger sources and import catalogs get scheduled first. Diagnostics and publication follow argument order. Set `ZEN_JOBS=1` to run the same passes serially.

The native self-build passes `--registry imports.z outputs.zh registry.z` before `--interfaces`. Zen discovers implementations from the imported interfaces and generates the output types and dispatch. Include the same `registry.z` as an input with an authored `registry.zh`. In file mode use `-` for its header slot. With `--memory`, both generated paths are private to the build. The bootstrap tool and native compiler share the [registry renderer](../src/compiler/registry_template.zh). The [compiler adapter](../src/compiler/registry_writer.z) writes to compiler-owned buffers.

Use `--emit=mac-object` for a relocatable ARM64 object or `--emit=mac-arm64` to inspect the assembly. The object route encodes instructions, constants, symbols and relocations in Zen. Use `--link-mac` or a system linker to combine objects into an executable.

```sh
out=$(mktemp -d)
./build/mac-arm64/zen-object --emit=mac-object tests/compiler/zen_usize_arithmetic.z -o "$out/add.o"
file "$out/add.o"
otool -tv "$out/add.o"
./build/mac-arm64/zen-object --emit=mac-arm64 tests/compiler/zen_usize_arithmetic.z -o "$out/add.s"
```

In a Mac build directory, `make check-zen-mac-object` builds `build/zen-object` and verifies that it reproduces every object. The equivalent assembly target is `make check-zen-mac-arm64`. Running `make check-zen-mac` compares the two system-linked executables, replays acceptance programs against C and runs the separate Zen linker checks. These checks run without Node.

For small programs, [compare C and Zen](bench/hello/README.md) with `./dev/bench/hello/run 9`. It measures compile time, executable size, warm launch through exit and repeated calls inside a running process. The [end-to-end review](../docs/reviews/e2e-review.md) covers self-build timings and the import, ARM64 and generic regressions.

Run the [Mac benchmark](benchmark-mac) from the repository root after bootstrapping. The launcher compiles the [Zen runner](bench/main.z) to Mach-O in a temporary directory. Zen selects the builds, measures each run, verifies the outputs and [reports the timings](bench/samples.z). A [native bridge](bench/os.zh) supplies process launch, the monotonic clock and console I/O. Set `ZEN` or `ZEN_TREE_SITTER` to override the compiler or Tree-sitter library under `build/mac-arm64`.

```sh
./dev/benchmark-mac --package --runs=7
ZEN_REBUILD=1 ./dev/benchmark-mac --package --runs=7
./dev/benchmark-mac --direct --runs=12 --profile
./dev/benchmark-mac --native
./dev/benchmark-mac --install --profile
```

The package path times a fresh process running `zen build . --target macos_arm64` through signed executable publication. The seed and Tree-sitter SDK are staged before timing. Package directory collection and byte comparison happen after each timed build. Profile mode is available on the direct and Make paths.

The package benchmark's same-parent series can reuse Zen parse snapshots and objects after its first build. Promoting a new compiler changes its cache identity. Use `ZEN_REBUILD=1` to force every Zen batch module through parsing, checking, lowering and emission. The direct path always recompiles those modules. For a single build, `ZEN_BUILD_STATS=1 zen build . --target macos_arm64` reports build program and object reuse separately.

For the Make paths use `--native` for `zen-native` or `--native --files` for `zen-native-files`. All four native benchmarks compile Tree-sitter once before timing, regenerate the interfaces and registry on every build and compare each timed executable with its parent. Set `--runs=N` to change the default of three builds per case.

| Scenario | Parent executable | Host objects |
| --- | --- | --- |
| Fresh parent, rebuild host | Promote each child and time its first launch | Rebuilt |
| Fresh parent, host objects cached | Promote each child and time its first launch | Cached |
| Warm parent, host objects cached | Promote each child and run `--list-backends` before timing | Cached |
| Same warm parent, host objects cached (`--package` and `--direct`) | Warm one executable once and start a new process from it for every build | Cached |

Adding `--profile` runs five full builds by phase (including linking and signing together as `link_signed`), measures the time to reach `main` on first and second launches of `--list-backends` and runs five rebuilds with a warm parent and cached host objects.

The default [comparison](bench/compare.z) rotates C, ARM64 assembly and Mach-O builds. This path includes Make startup for the [emission and link recipes](bench/compare.mk). The direct path launches `dev/zen-native` without Make. Use `--install` with the comparison to keep the verified assembly and object builds alongside the C-built compiler. The optional `--profile` times all three compiler binaries producing the same C, assembly and Mach-O files. It checks every output against the reference. These extra timings exclude assembly and linking. Full and cached self-builds include the linker and any required compilation or assembly.

See [measured self-builds](bench/README.md#zen-linked-mac-self-builds) and [execution coverage by target](../docs/target-coverage.md).

### Check the JS compiler

Run `./dev/vm shell make -j2 check-zen-js` to exercise the [starter](../zen-starter/README.md), module linking, record layouts, runtime cases and JS self-build. The [Node test](../tests/compiler/check-js-compiler.mjs) links the generated modules, recompiles each compiler input and compares the bytes. The [native driver](../tests/compiler/check_js_inputs.z) supplies source, interfaces, headers and Tree-sitter snapshots. Use `check-zen-js-modules` for the quick module tests.

### Add a Zen backend

The [compiler reference](../docs/compiler-reference.md#output-variants-and-third-party-backends) shows the generated dispatch. To see which backends your executable includes and try the JS emitter, run

```sh
./build/mac-arm64/zen --list-backends
printf 'add* = (x: usize, y: usize) usize { x + y }\n' | ./build/mac-arm64/zen --emit=js
```

1. In `src/compiler/my_format.z`, export a concrete `MyFormat*` record, a constructor `new_MyFormat* = (scope: EmitScope, table: Ptr<SignatureTable>) MyFormat { ... }` and the starred [`BackendTrait*<B>` methods](../src/compiler/backend.zh) in `MyFormat.impl(BackendTrait, { ... })`. The record owns any working storage. Borrow the lowered body during `emit`. Consume the record in `finish` to return an [`Artifact`](../src/compiler/artifact.z) or in `release` to discard it on failure. The [BodyList example](examples/body_list.z) uses a compiler text buffer to format function names and expression counts.
2. For a new source file, add its path to [the module list](../src/compiler/modules) and its module name to `ZEN_GENERATED_EMITTERS` in the [Makefile](../Makefile). This links the module and generates its `.zh` interface. An emitter can also live in an existing module.
3. Select `{MyFormat, new_MyFormat} = @pkg.local.my_format` in [imports.z](../src/registry/imports.z) and rebuild. The generator uses `@meta(BackendTrait).implementations()` to discover the visible implementations and registers `--emit=my-format` and `Output.MyFormat`. Use PascalCase receiver names. `TextIr` retains the historical flag `--emit=ir`.
4. Run `make check-zen-registry` to [verify generation](../tests/compiler/check-registry.sh) through both compilers and execute the example in a temporary build. Run `make check-zen-targets` for the [coverage matrix](../docs/target-coverage.md). A new target shows — until the harness has an execution adapter for it.

When updating a custom backend, import IDs and argument records from [operands](../src/compiler/operands.z) and operations from [ir](../src/compiler/ir.z). Read `body.expr(id).node` in place of the old checked expression and region pair. Calls carry their plan directly. Use `body.order(node)` for operand evaluation and the constructor's `scope.build` for target options. The [boundary test](../tests/compiler/check-ir-boundary.sh) compiles the emitters and a [builder client](../tests/compiler/compiler-builder.z) without the semantic body or lowering headers.

The registry test builds a temporary compiler with the extra backend and compiles this program.

```zen
add = (x: usize) usize { x + 1 }
twice = (x: usize) usize { add(add(x)) }
artifact* = () Slice<u8> { @meta(twice).emit(Output.BodyList) }
```

The CLI lists all three definitions. The embedded result starts at `twice` and visits `add` once, even though it is called twice.

```text
twice 3
add 3
```

### Write a standalone emitter

The [Backend interface](ir/reader.d.ts) describes the version, target name, accepted operations and `emit(module)` method. The [decoder](ir/reader.js) provides maps keyed by constant, function, type, value and step IDs. Version 2 represents a static byte slice as `slice @s0`. Look up its read-only bytes with `module.constants.get("@s0")`. Each operation has its opcode, operand text and any evaluation annotations. Preserve source order, short-circuit branches, ownership and checked traps. Reject unsupported types and layouts inside the emitter. The driver rejects unknown versions and undeclared operations before calling it.

For example, save this CommonJS module as `exports.cjs` to list exported symbols for a checked addition.

```js
module.exports = {
    version: 2,
    target: "list-exports",
    operations: new Set(["parameter", "integer", "checked_add", "return"]),
    emit(module) {
        return [...module.functions.values()]
            .filter(fn => fn.exported && !fn.external)
            .map(fn => fn.link).join("\n") + "\n";
    }
};
```

```sh
out=$(mktemp -d)
echo 'probe* = (x: usize) usize { x + 2 }' > "$out/probe.z"
node dev/ir/emit.js --backend=./exports.cjs "$out/probe.z"
```

The output is `zen_probe`. Only load trusted modules. The external driver runs them as ordinary Node code. Compiler-registered selectors stay separate from this extension API.


## Time compiler builds and measure C coverage

Run [the benchmark](bench/bootstrap.sh) from the Mac checkout. It copies the sources to a fresh directory on the VM disk and leaves the checkout's `build/` alone. The optional argument selects the number of Make jobs and defaults to two.

```sh
./dev/vm shell sh dev/bench/bootstrap.sh 2
```

Compare the median of three runs on the same VM with the same tools. The clean build includes the C++ bootstrap. The next stages start with the bootstrap-built Zen compiler and existing host objects. The script times generating C (`make zen-self-c`) separately from compiling and linking it (`make build/zen-relinked`). The fixed-point check asks the new compiler to regenerate the compiler modules in one shared batch and compares the output byte for byte.

The benchmark also checks that touching `emit_c.z` regenerates just that module and that the following build runs no compiler. It runs the compiler, IR and interface checks, then reports coverage separately for generated fixture C and the self-built C implementation of `emit_c.z`. The latter uses GCC at `-O0` and counts branch outcomes taken at least once. Both reports measure executed C, so their percentages do not describe language feature completeness.

Baseline from 12 December 2026, Linux ARM64 VM, two jobs, GCC 14.2 at `-O2`, three runs. Each row has its own median.

| Measurement | Median |
| --- | ---: |
| Clean build through `build/zen-compiler` | 18.07 s |
| Time until the C++ bootstrap was ready within that build | 14.42 s |
| No-op rebuild | 21 ms |
| Rebuild after touching `emit_c.z` (32 modules regenerated) | 3.28 s |
| Zen generates its own C | 597 ms |
| GCC compiles and links that C | 2.90 s |
| Sum of generation and native build times per run | 3.71 s |

For Wasm execution, put `wat2wasm` on the guest PATH or pass `env WAT2WASM=/absolute/guest/path/to/wat2wasm` after `shell`.

## Benchmark consecutive self-builds

See [Self-build measurements](bench/README.md) for the baseline, profiles and source comparison.

Run [the self-build benchmark](bench/self.sh) for the time from source to a linked compiler. Set `BATCH=1` to also compare two-worker batch emission.

```sh
./dev/vm shell sh dev/bench/self.sh
./dev/vm shell env BATCH=1 sh dev/bench/self.sh
```

The script prepares a reference compiler once, then measures three generations per row with two jobs. In each same-toolchain row, the new executable builds the next generation. Every run starts without generated compiler C or its object files. The timer stops after linking. The script compares every generated module against the reference and checks that same-toolchain executables match their parents byte for byte.

- **Full** rebuilds the parser, host objects, entry point and interfaces. The existing C++ bootstrap still supplies `--emit=zh`. Zen emits the C for all compiler modules and `std/mem.z`.
- **Cached** reuses the parser, entry point, host objects and interfaces. Only the Zen modules and the final link need rebuilding.

## Bootstrap primitives

[`src/stage0/primitives.cpp`](../src/stage0/primitives.cpp) declares the names built into the C++ bootstrap. Its typed tables feed name lookup and scalar C spellings. Add a Zen smoke test and a relevant boundary case when introducing a primitive.

```sh
./dev/vm shell make check-primitives
```

The check compiles [`zen_primitives.z`](../tests/compiler/zen_primitives.z) through the normal CLI, links the emitted C with the [smoke-test driver](../tests/compiler/check-primitives.c), and runs the result. The [rejection fixtures](../tests/compiler/) are Zen files that exercise incorrect receivers, escaping local slices, and integer limits. The [test runner](../tests/compiler/check-primitives.sh) checks their diagnostics. A passing smoke test establishes the demonstrated bootstrap behavior. To record a feature as implemented in Zen, exercise its actual Zen definition through a caller.

## Comments

Use comments for constraints a reader or future maintainer needs to preserve. State who owns or frees a value, why an order matters, or which other file shares an ABI or data format. Put the contract beside the declaration and the reason for a workaround beside the workaround.

For a cleanup, use `rg` to inventory comments across the source you are reviewing. Read each match in context. Delete paraphrases of the code and use a clearer name when it can carry the same information. Keep tool directives and any comment that explains a concrete obligation, invariant, or workaround.

For Zen syntax and compiler design, start in [the reference docs](../docs/README.md).
