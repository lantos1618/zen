# Zen packages and builds

## Building from Zen

The [compiler builder](../src/compiler/main.zh) selects the output and optimisation level for one module. The [example client](../tests/bootstrap/compiler-builder.z) compiles against the generated compiler interfaces.

```zen
{compiler, CompilerBuilder, CompilerInput} = @pkg.local.main
{Optimization, TargetOs} = @pkg.local.build
{CompileOutput} = @pkg.local.outputs
{Artifact} = @pkg.local.artifact
{CompileError} = @pkg.local.diagnostic

compile_js* = (input: CompilerInput) Res<Artifact, CompileError> {
    compiler()
        .target(CompileOutput.Js())
        .target_os(TargetOs.Linux())
        .optimization(Optimization.Standard())
        .build(input)
}
```

`compiler()` defaults to C and `-O1`. Use `compiler_with_allocator(mem)` to supply the host allocator. Each setter returns a new configuration. Only `build` starts compilation. The caller supplies a `CompilerInput` containing the source, header and imported interfaces as pairs of text and matching checked parser snapshots. Use empty slices for absent inputs. The caller retains these buffers through the call and owns the returned artifact. Call `release()`, `flush(fd)` or `into_bytes()` once on success.

The [driver](../src/compiler/main.z) fixes the order of [compilation stages](compiler-reference.md#current-implementation). `BuildOptions.ir_options()` configures the shared IR pass. Only the two Apple outputs request `BuildOptions.arm64_options()`. Batch builds reuse prepared ASTs and apply the same options.

## Compiler optimization levels

The self-hosted compiler defines its defaults and the spelling of each optimization flag in [`src/compiler/build.z`](../src/compiler/build.z). `compiler_build()` returns a typed [`BuildOptions`](../src/compiler/build.zh) value. Changing that default takes effect in the rebuilt compiler. A flag on the command line overrides it for one invocation. When multiple levels are supplied, the last one wins.

| Flag | Optimization | Behavior |
| --- | --- | --- |
| `-O0` | `Optimization.Off()` | Skip constant folding and optional ARM64 register allocation. |
| `-O1` (default) | `Optimization.Standard()` | Fold safe scalar expressions and allocate ARM64 register homes. |
| `-O2` | `Optimization.Native()` | Also use checked arithmetic instructions, zero and bit tests, conditional selects, fewer argument copies and frameless ARM64 leaf functions where possible. |

Every level checks types, ownership and overflow. Both ARM64 emitters share the native optimizations. C, JS, WAT and IR use the same folding policy at `-O1` and `-O2`. The choice follows each compilation through batch workers and nested `@meta(f).emit(...)` output. It does not change the flags used by a host C compiler.

At `-O2`, consecutive `x = f(x)` updates on the same `usize` can pass the result directly to the next call in `x0`. Zen restores the binding before a different statement or a loop backedge. For a guard returning either `x + a` or `x + b` with simple operands, Zen can select the operand first and check just one addition. This also works for subtraction. Calls and other expressions in an untaken arm stay unevaluated.

```sh
./build/mac-arm64/zen-native -O0 --emit=ir dev/hello/hello.z
./build/mac-arm64/zen-native -O2 --emit=mac-arm64 dev/hello/hello.z
./dev/zen-native -O2 -o /tmp/zen-optimized
```

The [native launcher](../dev/zen-native) and the Make native self-build targets also accept `ZEN_OPT=-O2`. Put the command name first for `--batch`, `--batch-with-headers` and `--build-mac`, and put the level before the input list or `--objects`. The compiler options module and the compiler's [package manifest](../zen/build.z) have separate roles. The options module defines the settings an emission receives. The manifest names the inputs for the self-build.

## Building Zen on Apple silicon

After the [Mac bootstrap](../dev/README.md#native-rebuilds-from-a-previous-zen-compiler), run the self-hosted compiler from the repository root.

~~~sh
export PATH="$PWD/build/mac-arm64:$PATH"
out=$(zen build ./zen --target macos_arm64)
"$out/zen" --list-backends
next=$("$out/zen" build ./zen --target macos_arm64)
cmp "$out/zen" "$next/zen"
~~~

The driver resolves the directory to [zen/build.z](../zen/build.z) and validates the target against the host. The [Zen package planner](../src/compiler/package.z) checks the native executable declaration. Its module list is shared with the bootstrap. Zen parses modules and shares interface ASTs, constructs the backend registry in memory, checks and lowers bodies, emits ARM64 objects, links the Mach-O and signs it. The output directory printed on stdout is unique to each successful invocation.

A single `NativeExecutable` declaration uses the Mac object backend. Paths resolve beside the manifest except module-list entries, which resolve under `root`. Host C and assembly inputs compile concurrently with the Zen modules. The cache in `zen/build/host-*` checks compiler arguments and timestamps of local dependencies recorded by the C compiler. Rebuild with a fresh `-o` directory after replacing the system toolchain or SDK in place. The compiler manifest uses the Tree-sitter 0.27.2 headers and object from the Mac bootstrap. Other native packages can supply relocatable objects. Dynamic library discovery belongs to ordinary executable and library targets.

## Project imports

`zen build` and `zen test` read `build.z` in the working directory, falling back to `Package.z`. A directory argument searches that directory using the same order. An explicit manifest path takes precedence. The default package target is the native host. Both compilers accept `--target macos_arm64`, `linux_arm64` or `linux_x86_64` on the matching host. An incompatible target fails before any package build starts. The selected OS reaches dependency discovery and compilation, including imports made through `target.os`. Standalone emission retains its independent `--target-os` flag. The project manifest is separate from the compiler's own options module. It describes targets using Zen call syntax. Arbitrary build scripts and named custom steps are still planned.

Try the [text statistics example](../dev/examples/zen_example/README.md). Its [build.z](../dev/examples/zen_example/build.z) exposes the source tree once.

```zen
stats = Executable(
    source: "src/main.z",
    local: "src",
    packages: packages.fetch(),
)
```

In [src/main.z](../dev/examples/zen_example/src/main.z), the origin is visible on each import.

```zen
{count_lines, count_words} = @pkg.local
{draw_bar} = @pkg.remote.chart
```

| Import | Resolution |
| --- | --- |
| `{count_lines, count_words} = @pkg.local` | Find each public name recursively under `local`. The functions can live in different files. |
| `{is_space} = @pkg.local.ascii` | Select a directly declared library called `ascii`, otherwise find a unique local file named `ascii.z`. |
| `{listen_local} = @pkg.std.sock` | Use the installed [socket interface](../std/sock.zh). A local `sock.z` cannot shadow it. |
| `{draw_bar} = @pkg.remote.chart` | Select the `chart` binding supplied by `packages.fetch()` from the adjacent `packages.z`. |

An `Executable` or `Test` can set `local` and `packages` independently. Local files use identifier basenames. The entry file is excluded. The compiler uses the adjacent `.zh` for public names when present and otherwise indexes starred declarations in the `.z`. Missing or ambiguous selections fail. Qualify an ambiguous public name with its module. A target cannot load two providers under the same module name. Only reachable local modules are compiled. They can import other local modules, and cycles fail the build.

The [Zen resolver](../src/compiler/package_bindings.z) groups selections by provider before type checking. The compiler supplies `@pkg.builtin` directly, so `{target, Module} = @pkg.builtin` needs no file or package declaration. All named imports require a prefix, even when a file with the same name exists next to the caller.

### Standard library imports

```zen
{AddressFamily, SocketKind, open_socket} = @pkg.std.sock

main* = () u8 {
    channel = open_socket(AddressFamily.IPv4(), SocketKind.Datagram());
    channel.fd < 0 ? 1
    channel.close();
    0
}
```

For `zen build` and `zen test`, a standard import selects `std/<name>.zh` and brings in the matching `.z` and native providers named `std/native/<name>.c` or `std/native/<name>.S` when present. An interface can also describe bindings supplied by another module. Standard modules import other standard modules through the same namespace. The compiler searches for `std/Package.z` relative to the executable. For a compiler installed elsewhere, set `ZEN_STD` to the absolute path of the repository's `std` directory.

For a single source, use `--interfaces DIR` to load standard interfaces alongside local headers. This command only emits the requested module. Use a package build to compile and link its providers. [Playground manifest](../zen-playground/build.z) · [Standalone clients](../tests/bootstrap/check-stdlib.sh)

### Descriptor I/O and kernel calls

[std.os](../std/os.zh) exposes `read_into`, `write_all` and `close_fd`. A read returns the allocation to the caller on both success and failure. A write retries interruptions and advances past short writes. The [provider selection](../std/os.z) happens at compile time. On macOS the provider calls the POSIX APIs. Linux ARM64 and x86-64 select [std.syscall](../std/syscall.zh) and [architecture-specific assembly](../std/native/syscall.S). The assembler reads syscall numbers from the target's kernel headers.

Linux applications can also import `open`, `read`, `write`, `close`, `mmap` and `munmap` from `@pkg.std.syscall`. These are direct kernel calls using typed Zen functions and small assembly entry points. No compiler syscall opcode or general-purpose raw syscall syntax is required to use them. See the [Linux regression](../tests/bootstrap/syscall_client.z).

### Named local imports

The import `{Span, make_span} = @pkg.local.spans` always selects two exports from one module. The build mode determines where Zen looks for that module.

| Mode | How Zen resolves `spans` |
| --- | --- |
| Standalone source | Read the sibling `spans.z`. Direct sibling imports support one level of standalone sources. Use interfaces for paired files or nested dependencies. |
| `--interfaces DIR` | Load `DIR/spans.zh` and follow the imports in that interface. |
| `--build-mac --memory` | Find the input named `spans.z` by basename. Use its adjacent `.zh` or generate a private interface in memory. For a header-only dependency, use `--interfaces DIR`. |
| `zen build` or `zen test` | Use the target's direct dependency named `spans` or a unique `spans.z` under its declared `local` root. |

Only a project build supplies the recursive export lookup `@pkg.local` and the external namespace `@pkg.remote.name`. Adding an interface directory does not grant access to either. [Module tests](../tests/bootstrap/check-module-imports.sh) · [Package tests](../tests/bootstrap/check-package.sh)

### External sources

The example's [packages.z](../dev/examples/zen_example/packages.z) uses a vendored source, so the build works offline.

```zen
chart = StaticLibrary(source: "vendor/bar.z")
```

A Git entry instead takes `url`, `commit` and `source`. Replace the example URL and commit with a repository and its full 40-digit commit ID.

```zen
chart = Git(
    url: "https://example.org/chart.git",
    commit: "0123456789abcdef0123456789abcdef01234567",
    source: "src/bar.z",
)
```

The explicit fetch step reads `packages.z` once per build. All Git entries are fetched even if a target only uses some of them. Only targets that request the step can import those names. Git must be installed. The [host operation](../src/host/zen_host_git.c) accepts HTTPS and absolute `file://` URLs. It reads one pinned `.z` file from the repository without checking out a working tree. Each external binding supplies one module and can import from `@pkg.std`. Branches, tags, transitive external dependencies and persistent caching are unsupported. `make check-package-fetch` tests pinning against a temporary local repository.

## First runnable build

The C++ bootstrap and [self-hosted compiler](../src/compiler/package.z) read ordinary Zen call syntax in [`Package.z`](../tests/bootstrap/Package.z). Both support standalone libraries, executables, and Zen tests with a C harness. Libraries, executables and tests declare direct library dependencies using `dependencies: [mem, bytes]`. The linker includes each reachable library once, with consumers before providers. Indirect interfaces can supply types for a public signature. A direct `@pkg.local.name` import still requires that dependency or a module under the local root. Paths are relative to the manifest. The compiler checks the explicit target graph before running tools and discovers source imports as it builds each target.

~~~sh
./dev/vm shell ./build/zen build tests/bootstrap/Package.z -o build
./dev/vm shell ./build/zen test tests/bootstrap/Package.z
~~~

Both commands compile and link the graph. `zen test` also runs the linked test binaries. `zen build` keeps its artifacts under a fresh directory and prints its path. The default root is `build/` beside the manifest. `zen test` uses temporary storage by default and keeps artifacts when given `-o DIR`. The driver uses `CC`, `CXX`, and `AR` for tool executable paths. The optional argument groups after `--` supply C compiler flags, linker flags, and C++ compiler flags in that order.

### Package outputs and headers

Each package build puts intermediate object files in `obj/` and each target's C source, interface, archive, or executable in `targets/<name>/`.

An authored `.zh` can own a library's public types, function signatures, and method bindings. The `.z` file supplies each public body with its full signature. The compiler checks the parameter names, order, types, and result type against the header. Private helpers declare their types in `.z`. The compiler uses the adjacent `.zh` by default, and `--header FILE` or `StaticLibrary(header: ...)` can select a different header. Package builds copy the authored interface and its comments. Implementations with starred exports compare those exports against the authored header. [Standard library manifest](../std/Package.z) · [Memory interface](../std/mem.zh) · [Memory implementation](../std/mem.z)

### Standalone executables

`Executable` takes a Zen source file and accepts `local`, `packages`, `dependencies`, `header`, `native_sources`, `libraries`, and `include_dirs` as optional arguments. The source must define a local exported `main*: () u8`. An authored `.zh` can declare that signature. The bootstrap emits a C `main` that returns the Zen result as the process exit status.

~~~sh
package=$(./dev/vm shell ./build/zen build zen-starter/Package.z -o build)
./dev/vm shell "$package/targets/triage/triage"
~~~

The starter executable imports `{ticket, triage_ticket} = @pkg.local.starter` through `dependencies: [starter]` and writes its answer through a POSIX C binding. [Manifest](../zen-starter/Package.z) · [Zen entry point](../zen-starter/src/cli.z)

### Native libraries

Use `NativeLibrary` in the self-hosted compiler to name an SDK shipped beside a project. The [SDL2 example](../dev/examples/sdl2/README.md) builds with `zen build .` on macOS and Linux.

~~~zen
sdl = NativeLibrary(
    root: "../SDL2",
    include_dirs: ["include"],
    library_dirs: ["lib"],
    libraries: ["SDL2"],
    headers: ["SDL.h"]
)
game = Executable(source: "src/main.z", dependencies: [sdl])
~~~

A direct dependency exposes the selected functions under the target name.

~~~zen
{SDL_Init, SDL_GetTicks, SDL_Quit} = @pkg.local.sdl
~~~

All five fields are required. Zen resolves `root` relative to `build.z` and the two directory lists relative to that root. Each header must exist under a declared include directory. Clang looks up only the functions selected by Zen imports. They follow the [C importer's signature and lifetime rules](../dev/import-c.md#supported-prototypes). Zen writes generated bindings and interfaces under `targets/sdl/` in the build output. Direct consumers can also include the SDK headers from `native_sources`.

Each name in `libraries` selects a file from the declared library directories in order. In each directory Zen tries `libNAME.dylib` on macOS or `libNAME.so` on Linux, then `libNAME.a`. A missing file fails the build. Zen passes the selected files to the linker, including dependencies reached through a Zen static library. For shared libraries it adds the absolute directory to the executable's runtime search path. A static SDK must supply any additional link dependencies. Run `make check-native-library` with Clang available to test both kinds of libraries.

### Native sources

Use `libraries` on a static library, executable or test to declare installed packages by their pkg-config names. For example, an SDL2 application can declare its dependency once.

~~~zen
demo = Executable(source: "src/main.z", local: "src", libraries: ["sdl2"])
~~~

The driver passes the target's libraries and those of its transitive static dependencies to pkg-config in consumer-first order. Each target gets its own compiler and linker flags. Standard library sources keep their own include paths. Use `--pkg=name` to supply one additional package across targets. The [C import guide](../dev/import-c.md) shows how to generate typed bindings and how to supply explicit flags when a library ships without a pkg-config file.

Use `native_sources` to list C, C++ or preprocessed assembly (`.S`) translation units and `include_dirs` to give generated C and native sources access to their headers. Paths are relative to the manifest. A library archives the Zen and native objects. An executable links its objects and the declared library archives. Tests compile their harness as C. Both link with the C++ driver when linking C++ objects.

The [standard library manifest](../std/Package.z) builds the standard modules as libraries. Run `make check-stdlib` for socket, mailbox, actor, HTTP, process and dependency checks with both compilers. Its [test client](../tests/bootstrap/mem_client.z) selects names from `@pkg.std.mem` and `@pkg.std.bytes`, checks a recovered allocation with an endian reader and releases it. Run the check with `make check-host-buffer`.

~~~sh
./dev/vm shell ./build/zen build std/Package.z -o build
./dev/vm shell ./build/zen test std/Package.z
~~~

~~~text
spans.z ──→ spans.zh ────┐
    │                    ├──→ caller.o ──┐
    │          caller.z ──┘              ├──→ link and run
    └──→ spans.o ──────→ libspans.a ─────┘
~~~

`make check-package-link` runs `zen test` and confirms that the consumer object leaves `zen_make_span` unresolved for the archive to supply.

Separate product names, transitive static library targets, version selection and lockfiles remain future work.
