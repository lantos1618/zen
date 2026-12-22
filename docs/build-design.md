# Zen packages and builds

## Building from Zen

The [compiler builder](../src/compiler/compiler.zh) selects the output and optimisation level for one module. The [example client](../tests/compiler/compiler-builder.z) compiles against the generated compiler interfaces.

```zen
{compiler, CompilerBuilder, CompilerInput} = @pkg.local.compiler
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

The [driver](../src/compiler/compiler.z) fixes the order of [compilation stages](compiler-reference.md#current-implementation). `BuildOptions.ir_options()` configures the shared IR pass. Only the two Apple outputs request `BuildOptions.arm64_options()`. Batch builds reuse prepared ASTs and apply the same options.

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
./build/mac-arm64/zen-native -O0 --emit=ir dev/bench/hello/hello.z
./build/mac-arm64/zen-native -O2 --emit=mac-arm64 dev/bench/hello/hello.z
./dev/zen-native -O2 -o /tmp/zen-optimized
```

The [native launcher](../dev/zen-native) and the Make native self-build targets also accept `ZEN_OPT=-O2`. Put the command name first for `--batch`, `--batch-with-headers` and `--build-mac`, and put the level before the input list or `--objects`. The compiler options module and the compiler's [package manifest](../build.z) have separate roles. The options module defines the settings an emission receives. The manifest names the inputs for the self-build.

## Writing a build program

A project can start with a single `build.z`. The self-hosted compiler compiles and runs this file on the **host**. The returned [artifact](../std/build.zh) selects which part of the build graph to execute. Paths in the graph are relative to the project. Only run build programs you trust.

```zen
{Build, Artifact} = @pkg.std.build

build* = (b: Build) Artifact {
    b.executable("hello", "src/main.z")
}
```

Run `zen build .` and read the output directory from stdout. The native program above is at `targets/hello/hello` inside that directory. Returning a product schedules a build. Nothing is installed automatically. Code can combine products with `.also(other)`, declare library edges with `.depends_on(lib)`, and attach packages with `.use([...])`. Unreachable targets are skipped.

The build context is an immutable value. `b.host` describes the machine running the build program. `b.target` describes the requested output. Each contains `os` and `arch`. `b.optimization` reflects `-O0`, `-O1` or `-O2`. Branches in the build program can choose target-specific inputs. The compiler checks helper functions and method calls like any other Zen module.

```zen
{Build, Artifact, Os} = @pkg.std.build

build* = (b: Build) Artifact {
    b.target.os ?
        | .Web => b.executable("demo", "src/web.z")
        | _ => b.executable("demo", "src/native.z")
}

install* = (b: Build) Artifact {
    build(b).copy("my-demo")
}
```

`zen build . --step install` invokes the project's exported `install` function. In the project directory, `zen build install` also works if the name is unambiguous. A step has the same signature as `build`. The example copies a native executable to a project-relative path. A script can export `test` for `zen test`, returning `b.test("check", "tests/check.z", "tests/harness.c")`. The [regression test](../tests/compiler/check-build-program.sh) exercises named steps, cache invalidation and cycle detection.

Zen runs the host program on every invocation and reads a fresh graph on a separate descriptor. On Apple silicon the host program normally uses Zen's Mach-O backend. Other hosts use the C backend. Set `ZEN_HOST_CC` to choose a C compiler for the build program independently of the application's `CC`.

Zen resolves imports before looking up each host module. When the compiler, host settings, expanded source, authored header and imported interfaces match, Zen reuses the emitted object or C source and any generated interface. Editing a helper's implementation can rebuild just that module and the runner. Changing a public constant also invalidates importers. The requested step, target and optimization are inputs to the generated entry module.

By default, `zen build` prints a new directory under `build/packages/` and keeps reusable files under `build/cache/`. Both live beside the manifest. With `-o directory`, Zen puts both the new package directory and its cache entries under the supplied directory. To share the compiler cache across trusted projects, point `ZEN_BUILD_CACHE` at the same private directory on the same filesystem. Set `ZEN_BUILD_STATS=1` to print module counts on stderr.

## Building Zen on Apple silicon

After the [Mac bootstrap](../dev/README.md#native-rebuilds-from-a-previous-zen-compiler), run the self-hosted compiler from the repository root.

~~~sh
export PATH="$PWD/build/mac-arm64:$PATH"
out=$(zen build . --target macos_arm64)
"$out/zen" --list-backends
next=$("$out/zen" build . --target macos_arm64)
cmp "$out/zen" "$next/zen"
~~~

The [package driver](../src/compiler/package_command.z) resolves `.` to the repository's [build.z](../build.z) and validates the target against the host. The [build program runner](../src/compiler/package_builder.z) executes the manifest. The [package planner](../src/compiler/package.z) schedules the returned batch using the same [module list](../src/compiler/modules) as the bootstrap. Zen shares interface ASTs, constructs the backend registry in memory, checks and lowers bodies, emits ARM64 objects, links the Mach-O and signs it. The output directory printed on stdout is unique to each successful invocation.

`b.batch(...)` uses the Mac object backend. Paths resolve beside the manifest except module-list entries, which resolve under `root`. The [native driver](../src/compiler/native_driver.z) compiles host C and assembly inputs concurrently with the Zen modules. The cache in `build/cache/host-*` checks compiler arguments and timestamps of local dependencies recorded by the C compiler. Rebuild with a fresh `-o` directory and a fresh compiler cache after replacing the system toolchain or SDK in place. The compiler manifest uses the Tree-sitter 0.27.2 headers and object from the Mac bootstrap. Other native packages can supply relocatable objects. Dynamic library discovery belongs to ordinary executable and library targets.

The [native batch cache](../src/compiler/object_cache.z) stores parse snapshots and relocatable objects in `build/cache/objects/`. Zen checks source bytes and compiler identity before reusing a snapshot. Object reuse also requires matching build settings, source path, module interface and ordered imported interfaces. Every build repeats import discovery and links and signs a new executable. Setting `ZEN_REBUILD=1` bypasses both kinds of native batch reuse while leaving the build program and C host caches enabled.

## Building a web executable

The self-hosted compiler accepts `--target web_wasm32` on any supported host. In `build.z`, declare the entry module.

```zen
{Build, Artifact} = @pkg.std.build

build* = (b: Build) Artifact {
    b.executable("app", "main.z")
}
```

Export a zero-argument `main*` from that module. Put `wat2wasm` on the executable search path or set `WAT2WASM` to its path.

```sh
out=$(zen build . --target web_wasm32 -O2)
ls "$out/targets/app"
```

Zen selects `target.os` as `.Web`, compiles the entry module and its siblings to `main.wat`, and generates an ES module loader in `main.js`. The assembler produces `main.wasm`. Serve the JS and Wasm files together. From a module script, `import main from "./main.js"` and call `await main()`. The named export `instantiate` lets a host provide imports and call individual exports.

### Selecting typed outputs

A plain executable keeps the three web outputs for compatibility. To choose a set, import `File` and `Files` along with the build types so Zen can resolve the receiver and collection methods. For example, [the playground’s WebGPU build](../zen-playground/examples/webgpu/build.z) selects these files.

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

- `app.emit(...)` describes a product. The executable’s `files` list selects which products the driver builds. Use one collection per executable and `.also(...)` for additional executables.
- `wasm.bindings(Language.JavaScript())` depends on the Wasm binary. Selecting the bindings also selects the binary. Selecting only `Output.Wat()` skips assembly and the loader.
- One traversal selects imports and exports, emits WAT and collects the ABI for the optional loader. The assembler’s intermediate WAT is removed unless selected. The JS backend for a standalone JavaScript program is separate.
- `b.file("preview.css")` copies an ordinary file beside `build.z` byte for byte. `b.text(name, contents)` writes generated text without NUL bytes. Both take direct filenames containing ASCII letters, digits, underscores, dashes and dots. A leading dot, path separator, symlink, missing asset or output collision fails the build.
- Native projects can select `app.emit(Output.Native())` together with static files or generated text. Existing `.output(name, text)` calls still attach text to an executable with its default products.

For a single web executable, `zen build <project> --target web_wasm32 --inspect <new-directory>` also saves compiler views. The directory must be fresh and its parent must exist. It holds `js`, `ir`, `backend-ir`, `c`, `wat`, `mac-arm64` and `zh`. Each failed view gets a `.error` file. A failed preview can still leave usable views. A shared parse or type error can prevent all views.

Inspection shares a verified body and constant pool across compatible emitters during the build. The header comes from the checked module. When the macOS program can select different inputs, ARM64 uses a separate target pass. The project’s declared output files stay the same.

[Playground architecture](../zen-playground/architecture.md) describes which files the host publishes and where `main() void` runs.

Local modules default to the entry file’s directory. Call `.local("src")` to select another directory relative to the manifest. Web packages support executable targets, optional entry headers, named siblings and single-source dependencies supplied by `.use(...)`. Native libraries, native toolchain flags and `zen test` require a native build.

## Project imports

`zen build` and `zen test` read `build.z` in the working directory, falling back to `Package.z`. A directory argument searches that directory using the same order. An explicit manifest path takes precedence. The default package target is the native host. Both compilers accept `--target macos_arm64`, `linux_arm64` or `linux_x86_64` on the matching host. An incompatible target fails before any package build starts. The selected OS reaches dependency discovery and compilation, including imports made through `target.os`. Standalone emission retains its independent `--target-os` flag. Use the self-hosted compiler for executable build programs. The C++ bootstrap continues to support the earlier declaration format used by the standard library and bootstrap fixtures.

The [text statistics example](../dev/examples/zen_example/README.md) can put its only dependency directly in `build.z`.

```zen
{Build, Artifact} = @pkg.std.build
{Packages, local} = @pkg.std.dependency

build* = (b: Build) Artifact {
    b.executable("stats", "src/main.z")
        .local("src")
        .use([local("chart", "vendor/bar.z")])
}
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
| `{draw_bar} = @pkg.remote.chart` | Select the `chart` binding passed to this target with `.use(...)`. |

A target can set `.local(...)` and `.use(...)` independently. Local files use identifier basenames. The entry file is excluded. The compiler uses the adjacent `.zh` for public names when present and otherwise indexes starred declarations in the `.z`. Missing or ambiguous selections fail. Qualify an ambiguous public name with its module. A target cannot load two providers under the same module name. Only reachable local modules are compiled. They can import other local modules, and cycles fail the build.

The [Zen resolver](../src/compiler/package_bindings.z) groups selections by provider before type checking. The compiler supplies `@pkg.builtin` directly, so `{target, Module} = @pkg.builtin` needs no file or package declaration. All named imports require a prefix, even when a file with the same name exists next to the caller.

### Standard library imports

```zen
{FileDescriptor} = @pkg.std.os
{AddressFamily, Socket, SocketKind, open_socket} = @pkg.std.sock

main* = () u8 {
    channel = open_socket(AddressFamily.IPv4(), SocketKind.Datagram());
    !channel.fd.valid() ? 1
    channel.close();
    0
}
```

For `zen build` and `zen test`, a standard import selects `std/<name>.zh` and brings in the matching `.z` and native providers named `std/native/<name>.c` or `std/native/<name>.S` when present. An interface can also describe bindings supplied by another module. Standard modules import other standard modules through the same namespace. The compiler searches for `std/Package.z` relative to the executable. For a compiler installed elsewhere, set `ZEN_STD` to the absolute path of the repository's `std` directory.

For a single source, use `--interfaces DIR` to load standard interfaces alongside local headers. This command only emits the requested module. Use a package build to compile and link its providers. [Playground manifest](../zen-playground/build.z) · [Standalone clients](../tests/compiler/check-stdlib.sh)

### Descriptor I/O and kernel calls

[std.os](../std/os.zh) defines `FileDescriptor`. Use `standard_descriptor(StandardDescriptor.Stdout())` for standard output. `Socket.fd` has the same type. Import `FileDescriptor` to call `fd.valid()`, `fd.read_into(storage)` and `fd.close()`. The raw `read_into`, `write_all` and `close_fd` functions remain available for callers with integer handles.

For actor handoff, [`OwnedDescriptor`](../std/os.zh) carries the close responsibility. `Address.send_descriptor(owner)` consumes it and returns `Res<void, OwnedDescriptor>`. The receiver calls `Mailbox.receive_descriptor()`. A failed send returns the owner in `.Err`. The [reactor](../std/reactor.zh) watches the mailbox and nonblocking sockets together. The [playground](../zen-playground/server/connection.z) demonstrates partial reads and writes across readiness events.

Import `write_all` from [std.io](../std/io.zh) for `fd.write_all(bytes)`. It advances past short writes and reports accepted bytes on failure. [Stream copying](runtime-design.md#copying-one-chunk) returns the allocation on every path.

The [provider selection](../std/os.z) happens at compile time. On macOS the provider calls the POSIX APIs. Linux ARM64 and x86-64 select [std.syscall](../std/syscall.zh) and [architecture-specific assembly](../std/native/syscall.S). The assembler reads syscall numbers from the target's kernel headers.

Linux applications can also import `open`, `read`, `write`, `close`, `mmap` and `munmap` from `@pkg.std.syscall`. These are direct kernel calls using typed Zen functions and small assembly entry points. No compiler syscall opcode or general-purpose raw syscall syntax is required to use them. See the [Linux regression](../tests/compiler/syscall_client.z).

### Named local imports

The import `{Span, make_span} = @pkg.local.spans` always selects two exports from one module. The build mode determines where Zen looks for that module.

| Mode | How Zen resolves `spans` |
| --- | --- |
| Standalone source | Read the sibling `spans.z`. Each sibling can select its own standard library interfaces. Use interfaces for paired files and nested local or remote dependencies. |
| `--interfaces DIR` | Load `DIR/spans.zh` and follow the imports in that interface. |
| `--build-mac --memory` | Find the input named `spans.z` by basename. Use its adjacent `.zh` or generate a private interface in memory. For a header-only dependency, use `--interfaces DIR`. |
| `zen build` or `zen test` | Use the target's direct dependency named `spans` or a unique `spans.z` under its declared `local` root. |

Only a project build supplies the recursive export lookup `@pkg.local` and the external namespace `@pkg.remote.name`. Adding an interface directory does not grant access to either. [Module tests](../tests/compiler/check-module-imports.sh) · [Package tests](../tests/compiler/check-package.sh)

### External sources

For a longer list, export a function from a sibling module such as [packages.z](../dev/examples/zen_example/packages.z). The module name is your choice. Each call constructs a fresh owned collection and `.use()` consumes it.

```zen
{Packages, local} = @pkg.std.dependency

packages* = () Packages {
    [local("chart", "vendor/bar.z")]
}
```

Import the helper in [build.z](../dev/examples/zen_example/build.z).

```zen
{Build, Artifact} = @pkg.std.build
{packages} = @pkg.local.packages

build* = (b: Build) Artifact {
    b.executable("stats", "src/main.z").local("src").use(packages())
}
```

For Git sources import `git` and `Packages` from `@pkg.std.dependency`. Each entry names the import, repository, version requirement and source file.

```zen
packages* = () Packages {
    [git("chart", "https://example.org/chart.git", "1.2.0", "src/bar.z")]
}
```

The [resolver](../src/compiler/package_resolver.z) accepts a full 40-hex-character commit or a stable three-part minimum version. A minimum of `1.2.0` allows releases from `1.2.0` up to, but excluding, `2.0.0`. It understands annotated and lightweight tags with an optional `v` prefix. It resolves all reachable targets together, tries compatible locked versions first, and backtracks when another dependency conflicts. Each target sees only its own direct imports. Local sources do not need Git or a lockfile.

Commit the generated `packages.lock` for reproducible Git builds. `zen build . --update` asks for fresh compatible versions. The [host Git operations](../src/host/zen_host_git.z) read individual source blobs and cache them under the chosen build output root. With the same cache and lockfile a build can run offline. HTTPS and absolute `file://` repositories are supported. A remote package publishes its direct Git requirements in its committed `packages.lock`. The resolver reads this as data and leaves the consumer free to select compatible versions. It never runs the dependency's build script. Each Git product exposes one source module, which can use standard modules and declared transitive Git dependencies. Registries, branches, prerelease ranges and automatic multi-file checkout are outside this implementation.

Run `make check-package-resolver` for isolated local Git tests covering shared dependencies, backtracking, offline reuse, conflict handling and scoped visibility. Declaration-only bootstrap manifests retain the pinned `packages.fetch()` path.

## First runnable build

The C++ bootstrap and [self-hosted compiler](../src/compiler/package.z) read ordinary Zen call syntax in [`Package.z`](../tests/compiler/Package.z). Both support standalone libraries, executables, and Zen tests with a C harness. Libraries, executables and tests declare direct library dependencies using `dependencies: [mem, bytes]`. The linker includes each reachable library once, with consumers before providers. Indirect interfaces can supply types for a public signature. A direct `@pkg.local.name` import still requires that dependency or a module under the local root. Paths are relative to the manifest. The compiler checks the explicit target graph before running tools and discovers source imports as it builds each target.

~~~sh
./dev/vm shell ./build/zen build tests/compiler/Package.z -o build
./dev/vm shell ./build/zen test tests/compiler/Package.z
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

The starter executable imports `{ticket, triage_ticket} = @pkg.local.starter` through `dependencies: [starter]` and prints its answer with `println` from `@pkg.std.stdout`. [Manifest](../zen-starter/Package.z) · [Zen entry point](../zen-starter/src/cli.z)

### Native libraries

Use `b.native_library` to name an SDK shipped beside a native project. The [SDL2 example](../dev/examples/sdl2/README.md) builds with `zen build .` on macOS and Linux.

~~~zen
{Build, Artifact} = @pkg.std.build

build* = (b: Build) Artifact {
    sdl = b.native_library("sdl", "../SDL2")
        .include_dir("include")
        .library_dir("lib")
        .link("SDL2")
        .header("SDL.h");

    b.executable("game", "src/main.z").depends_on(sdl)
}
~~~

A direct dependency exposes the selected functions under the target name.

~~~zen
{SDL_Init, SDL_GetTicks, SDL_Quit} = @pkg.local.sdl
~~~

All five fields are required. Zen resolves `root` relative to `build.z` and the two directory lists relative to that root. Each header must exist under a declared include directory. Clang looks up only the functions selected by Zen imports. They follow the [C importer's signature and lifetime rules](import-c.md#supported-prototypes). Zen writes generated bindings and interfaces under `targets/sdl/` in the build output. Direct consumers can also include the SDK headers from `native_sources`.

Each name in `libraries` selects a file from the declared library directories in order. In each directory Zen tries `libNAME.dylib` on macOS or `libNAME.so` on Linux, then `libNAME.a`. A missing file fails the build. Zen passes the selected files to the linker, including dependencies reached through a Zen static library. For shared libraries it adds the absolute directory to the executable's runtime search path. A static SDK must supply any additional link dependencies. Run `make check-native-library` with Clang available to test both kinds of libraries.

### Native sources

Use `libraries` on a static library, executable or test to declare installed packages by their pkg-config names. For example, an SDL2 application can declare its dependency once.

~~~zen
demo = Executable(source: "src/main.z", local: "src", libraries: ["sdl2"])
~~~

The driver passes the target's libraries and those of its transitive static dependencies to pkg-config in consumer-first order. Each target gets its own compiler and linker flags. Standard library sources keep their own include paths. Use `--pkg=name` to supply one additional package across targets. The [C import guide](import-c.md) shows how to generate typed bindings and how to supply explicit flags when a library ships without a pkg-config file.

Use `native_sources` to list C, C++ or preprocessed assembly (`.S`) translation units and `include_dirs` to give generated C and native sources access to their headers. Paths are relative to the manifest. A library archives the Zen and native objects. An executable links its objects and the declared library archives. Tests compile their harness as C. Both link with the C++ driver when linking C++ objects.

The [standard library manifest](../std/Package.z) builds the standard modules as libraries. Run `make check-stdlib` for socket, mailbox, actor, HTTP, process and dependency checks with both compilers. Its [test client](../tests/compiler/mem_client.z) selects names from `@pkg.std.mem` and `@pkg.std.bytes`, checks a recovered allocation with an endian reader and releases it. Run the check with `make check-host-buffer`.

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

The declaration-only format remains available to bootstrap clients. New projects can use the typed [build program](#writing-a-build-program) and [package resolver](#external-sources).
