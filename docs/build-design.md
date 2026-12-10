# Zen packages and builds

## Package model

`Package.z` describes a package's targets, products, and dependencies. A target owns sources and declares the modules or dependency products it can import. A product makes one or more targets available as a library or executable. Test targets feed the test step. The bootstrap uses a library target's name as both the module and the product name. The full package, target, and product split follows SwiftPM. [Swift Package Manager](https://docs.swift.org/latest/documentation/packagemanagerdocs/introducingpackages/)

The planned `build.z` defines named steps for compile, link, test, install, and code generation. Steps declare their inputs, outputs, and dependencies. The runner can execute independent steps in parallel and reuse outputs when the compiler, inputs, target, and options match. The build program describes the graph using `std.build`. This follows Zig's step model. [Zig build system](https://ziglang.org/intro/build-system/)

## First runnable build

The bootstrap reads ordinary Zen call syntax in [`Package.z`](../tests/bootstrap/Package.z). It supports standalone libraries, executables, and Zen tests with a C harness. Executables and tests declare direct local static library dependencies using `dependencies: [mem, bytes]`. Each import selects public declarations from its named dependency. Paths are relative to the manifest. The compiler resolves dependencies and rejects unknown names and cycles before running tools.

~~~sh
./dev/vm shell ./build/zen build tests/bootstrap/Package.z -o build
./dev/vm shell ./build/zen test tests/bootstrap/Package.z
~~~

Both commands compile and link the graph. `zen test` also runs the linked test binaries. `zen build` keeps its artifacts under a fresh directory and prints its path. The default root is `build/` beside the manifest. `zen test` uses temporary storage by default and keeps artifacts when given `-o DIR`. The driver uses `CC`, `CXX`, and `AR` for tool executable paths. The optional argument groups after `--` supply C compiler flags, linker flags, and C++ compiler flags in that order.

Each package build puts intermediate object files in `obj/` and each target's C source, interface, archive, or executable in `targets/<name>/`.

An authored `.zh` can own a library's public types, function signatures, and method bindings. The `.z` file supplies each public body with its full signature. The compiler checks the parameter names, order, types, and result type against the header. Private helpers declare their types in `.z`. The compiler uses the adjacent `.zh` by default, and `--header FILE` or `StaticLibrary(header: ...)` can select a different header. Package builds copy the authored interface and its comments. Implementations with starred exports compare those exports against the authored header. [Standard library manifest](../std/Package.z) · [Memory interface](../std/mem.zh) · [Memory implementation](../std/mem.z)

### Standalone executables

`Executable` takes a Zen source file and accepts `dependencies`, `header`, `native_sources`, and `include_dirs` as optional arguments. The source must define a local exported `main*: () u8`. An authored `.zh` can declare that signature. The bootstrap emits a C `main` that returns the Zen result as the process exit status.

~~~sh
package=$(./dev/vm shell ./build/zen build zen-starter/Package.z -o build)
./dev/vm shell "$package/targets/triage/triage"
~~~

The starter executable calls its Zen library and writes its answer through a POSIX C binding. [Manifest](../zen-starter/Package.z) · [Zen entry point](../zen-starter/src/cli.z)

### Native sources

Use `native_sources` to list C or C++ translation units and `include_dirs` to give generated C and native sources access to their headers. Paths are relative to `Package.z`. A library archives the Zen and native objects. An executable links its objects and the declared library archives. Tests compile their harness as C. Both link with the C++ driver when linking C++ objects.

The `mem` product uses this to supply the aligned allocation and free symbols declared by Zen. Its package test imports the built `mem.zh` and `bytes.zh`, checks the contents of a recovered allocation with an endian reader, and releases the allocation. Run it with `make check-host-buffer`. [Standard library manifest](../std/Package.z) · [Memory test client](../tests/bootstrap/mem_client.z)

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

Separate product names and transitive library dependencies are pending. The typed step API can then expose the graph to `build.z`. Remote dependency resolution can add version selection and a lock that pins content hashes.
