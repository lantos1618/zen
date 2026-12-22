# Zen compiler reference

[Language reference](language-reference.md) · [Header and build diagrams](header-build-states.md) · [Tree-sitter grammar](../grammar.js)

The [output table](#output-variants-and-third-party-backends) describes what the compiler emits today. The rest of this reference includes proposed designs. Use the [execution tests](target-coverage.md) to check support for a particular operation. See Appendix D for linking C and C++ through the C ABI.

## Contents

- [Compiler outputs](#compiler-outputs)
- Frontend contract

0. The pipeline
   - 0.1 Reading order and responsibilities
   - 0.2 Stage contracts
   - 0.3 Runtime state and representation invariants
   - 0.4 One function through the stages
   - 0.5 Correctness obligations and evidence
   - 0.6 How to change this reference
1. `Ir`: what the backend receives
2. Target facts: MacArm64
3. `.lower(target)`: one template per instruction
4. `.alloc()`: homes, frame, code
5. `.write(sink)`: text and toolchain
6. Worked examples
- A. Other targets: LinuxArm64, LinuxX64
- B. Exact semantics and interpreter
- C. Source modules, storage, and SEMA
- D. C and browser route
  - [D.1 C and C++ translation units](#d1-c-and-c-translation-units)
  - [D.2 Floating-point C toolchain](#d2-floating-point-c-toolchain)
- E. Coverage, tests, and evidence
  - [E.3 Workspace evidence](#e3-workspace-evidence)
- F. Build order and decisions
- G. Physical instruction inventory
- H. State machines, explicit and implicit

## Compiler outputs

### Current implementation

```text
.z source + .zh interfaces
    → Tree-sitter CST
    → select target.os arms and discover the selected imports
    → module AST + function body AST
    → sema (resolve imports, specialise, type check) → CheckedBody
    → resolve @meta requests
    → lower and verify control flow, operands and ownership → VerifiedBody
    → propagate and fold constants when enabled
    → index binding reads → LoweredBody
        ├─ C, TextIr, BackendIr, Wat, Js, Wgsl
        ├─ retained IR → native runtime emitter → selected output
        └─ ARM64 register homes and instruction selection → ArmCode
            ├─ write_assembly → system assembler
            └─ write_object_code → Mach-O → Zen or system linker → executable
```

[Module AST construction](../src/compiler/ast_module.z) builds two arenas for each compilation. Declarations, type references and call sites are stored in source order, with separate index ranges for the implementation, its header and the imported catalog. The [body arena](../src/compiler/ast_body.z) stores expressions, patterns and statements with their original source spans. A generic body can be checked for multiple type arguments without reading the parser snapshot again.

[Import resolution](../src/compiler/imports.z), [specialisation](../src/compiler/signature_imports.z), trait checks, record layout and header generation use these ASTs. The [host loader](../src/host/zen_host_parse.z) reads import paths before the catalog exists and maps diagnostics back to files after checking. The compiler releases both arenas after emission, including on errors.

[Call lookup](../src/compiler/signature_lookup.z) selects a concrete function before lowering. A method or trait helper already has its receiver and any type argument resolved. Each [call operand](../src/compiler/operands.z) carries a function ID and its linkage (local body, imported Zen function or foreign binding). Ownership checking uses the foreign boundary for slice loans. JS and WAT use the linkage for result checks, and ARM64 uses it for argument placement. A runtime choice such as [file or socket](../std/writer.z) is an ordinary exhaustive match in Zen.

[Lowering](../src/compiler/lower.z) consumes the checked body. Each [IR value](../src/compiler/ir.z) has one operation. A call carries its argument capture plan, and a branch keeps its lazy operand. Argument IDs stay stable. Lowering decodes strings and interns them together with immutable byte arrays and compile-time artifacts in one module pool. It compares the bytes on a hash match. Each `IrNode.Constant` refers to a zero-based `ConstantId`. A nested `@meta` emission has its own pool. Lowering releases the checked expressions, statements and temporary literal data.

For example, `"Hello"` and `[72, 101, 108, 108, 111]` share one five-byte constant. Both text outputs show the declaration once and refer to it from individual values.

```text
const @s0: [5]u8 = "Hello"

fn f0 main() -> Slice<u8> [exported]
  values:
    v1: Slice<u8> = slice @s0 [temporary Slice<u8>]
  entry s1
  s1: return v1
```

Lengths count decoded bytes. A backslash and two hexadecimal digits denote one byte, including `\00` for zero. The slice excludes any terminator added by a target. The versioned backend stream is now `backend-ir 2`.

The [optimiser](../src/compiler/ir_optimize.z) visits operands before their users. One forward pass propagates immutable locals and folds safe scalar expressions. Overflow, division by zero, short-circuit behaviour and evaluation order remain observable. The pass indexes the remaining binding reads even at `-O0`. Backends borrow the resulting body read-only. The [ARM64 allocator](../src/compiler/emit_mac_arm64.z) uses the index to reuse registers after the last read of a top-level binding.

`--emit=zh` takes the [checked public declarations](../src/compiler/emit_header.z) before backend emission. `--link-mac` consumes object files after emission. Neither is an `@meta` output.

### Output variants and third-party backends

A backend consumes a validated lowered module. Lowering makes executable behavior explicit, including evaluation order, temporary values, control flow, calls, and traps. The module also supplies types and declarations. Each backend chooses the target representation, ABI, and output format.

The built-in outputs implement [`BackendTrait*<B>`](../src/compiler/backend.zh). Each implementation binds `B` to its backend record. The [emission loop](../src/compiler/emission.zh) uses the bound `<B: BackendTrait>`. [`SignatureTable`](../src/compiler/signature_table.z) and [`LoweredBody`](../src/compiler/ir.z) are concrete records that the backend borrows through read-only pointers for the duration of a call. The [bootstrap generator](../src/registry/generate.z) evaluates `@meta(BackendTrait).implementations()` in the scope of the [selected imports](../src/registry/imports.z). The native compiler runs the [same trait lookup](../src/compiler/signature_records.z) on the current imports within the build batch. The [shared writer](../src/compiler/registry_writer.z) generates a `CompileOutput` variant, lookup functions for the CLI and `Output.Name`, a printable inventory, and a single exhaustive dispatch. Run `zen-compiler --list-backends` to inspect a particular build. C is the default regardless of registration order.

| CLI | Embedded selector | Implementation | Output |
| --- | --- | --- | --- |
| `--emit=c` | `Output.C` | [C](../src/compiler/emit_c.z) | C translation unit |
| `--emit=ir` | `Output.TextIr` | [IR](../src/compiler/emit_ir.z) | Human-readable IR |
| `--emit=backend-ir` | `Output.BackendIr` | [IR](../src/compiler/emit_ir.z) | Versioned IR for external tools |
| `--emit=wat` | `Output.Wat` | [WAT](../src/compiler/emit_wat.z) | WebAssembly text |
| `--emit=mac-arm64` | `Output.MacArm64` | [Mac ARM64](../src/compiler/emit_mac_arm64.z) | Apple assembly |
| `--emit=mac-object` | `Output.MacObject` | [Mach-O](../src/compiler/emit_macho_object.z) | Relocatable ARM64 object bytes |
| `--emit=js` | `Output.Js` | [JS](../src/compiler/emit_js.z) | ES module |
| `--emit=wgsl` | `Output.Wgsl` | [WGSL](../src/compiler/emit_wgsl.z) | WebGPU shader functions and records |

The generated registry dispatches to the [emission loop](../src/compiler/emission.zh) for the requested output. LLVM IR, BEAM and Lisp remain design ideas. The [checked header path](../src/compiler/emit_header.z) uses the same loop to validate reachable definitions before writing declarations. Batch builds can still project private interfaces early to resolve imports.

During [playground inspection](../src/compiler/inspect.z), TextIr and BackendIr share one formatted stream of function bodies. BackendIr adds the version, link symbols and tag counts to its prelude.

Both Apple targets use the same [register allocator and instruction selector](../src/compiler/emit_arm64_select.z). After assigning register homes, the selector calls the [ARM64 instruction builders](../src/compiler/emit_arm64_code.z). Assembly mode writes text immediately. Object mode batches encoded words and records branch fixups, relocations and source positions for the Mach-O writer. Direct object output skips the assembler. The [Zen linker](../src/compiler/macho_link.z) accepts ARM64 Mach-O objects for macOS. See [native builds](../dev/README.md#native-rebuilds-from-a-previous-zen-compiler) for the supported subset.

Each constructor receives an `EmitScope` and a borrowed signature table. Each backend owns its working storage. `emit` mutates that storage for one definition. `finish` consumes the backend and returns an owned [`Artifact`](../src/compiler/artifact.z) or a diagnostic. If traversal fails, the emission loop calls `release` instead.

The [driver](../src/compiler/compiler.z) loads signatures once per module. The [compiler input provider](../src/compiler/ir_input.z) checks each requested definition, resolves compile-time requests, then lowers and optimizes the body. The [runtime input provider](../src/runtime/ir_input.z) loads a previously lowered body by function ID. The selected backend checks support before writing that body. It borrows a verified `LoweredBody` and a `SignatureTable`. Each call can read `body.constants.span(id)` and the corresponding range of `body.constants.data`. The driver releases the body after the call. Store IDs across calls and read the final pool through `deps.constants()` in `finish`. The backend can delay a prelude until `finish`, when all helper requirements and imports are known. The C and Apple emitters share [link names](../src/compiler/link_name.z). The [Apple ABI module](../src/compiler/apple_abi.z) handles scalar and aggregate layout, including float registers, homogeneous floating-point aggregates and stack spills.

See [adding a Zen backend](../dev/README.md#add-a-zen-backend) for a runnable extension test. Registration happens at compiler build time. The separate [Node driver](../dev/ir/emit.js) can still run external tools using [versioned backend IR](../dev/ir/reader.d.ts). That stream includes resolved link names, tag counts, types, signatures, evaluation plans and control-flow steps.

With `-g`, the Mach-O writer emits DWARF source lines for Zen functions. Direct linking preserves those lines in the executable. LLDB can set a breakpoint by file and line. Local variables, imported generic bodies and foreign debug sections remain outside this support. [Debug checks](../tests/compiler/check-mac-debug.sh)

### Target OS and foreign calls

The [build options](../src/compiler/build.z) describe the program being compiled. `--target-os` sets `target.os` and `--emit` selects a backend. The [builder](../src/compiler/compiler.zh) exposes the same choice through `.target_os(TargetOs.Linux())`, for example.

| Command-line selection | Zen match arm |
| --- | --- |
| Omit the flag for portable outputs | `.Posix` |
| `--target-os=linux` | `.Linux` |
| `--target-os=macos` | `.MacOS` |
| `--target-os=windows` | `.Windows` |
| `--target-os=web` | `.Web` |

For [package builds](build-design.md#building-zen-on-apple-silicon), use `zen build DIRECTORY --target macos_arm64` or the matching Linux host target. Omitting `--target` selects the current host. Zen checks the host architecture and OS before resolving the manifest. Project sources, their dependencies and standard modules share that OS.

Apple assembly, Mach-O and `--build-mac` select macOS and reject conflicting targets. For the [web stdout example](language-reference.md#choosing-a-module-at-compile-time), use both `--target-os=web` and `--emit=js`. Selecting Windows can choose Windows-specific imports for C output. Building a Windows executable still requires a suitable toolchain.

The compiler's [SHA-256 implementation](../src/compiler/sha256.z) chooses its own provider when Zen builds the compiler.

```zen
{target, Module} = @pkg.builtin

crypto_provider = () Module {
    target.os ?
        | .MacOS => @pkg.local.sha256_macos
        | .Linux => @pkg.local.sha256_linux
        | _ => @pkg.local.sha256_posix
}

{platform_digest} = crypto_provider()
```

[Import discovery and AST construction](../src/compiler/ast_target.z) evaluate the same selector. Every arm uses an explicit module path or another selector, including nested matches. Only the chosen module enters the dependency walk. A missing selected interface is an error. `_` matches remaining targets, while `.Posix` matches the portable default only. The compiler rejects unknown or repeated arms, arms after `_`, a missing match for the current target and cycles in the selected calls.

The [module tests](../tests/compiler/check-module-imports.sh) exercise all five selections with just one interface available. The [flag tests](../tests/compiler/check-build-flags.sh) cover malformed or cyclic unused interfaces and compare a target match with a literal in IR at `-O0`. Generated headers carry the selected constant.

Embedded `@meta(f).emit(...)` uses the containing module's resolved imports. Set `--target-os=macos` when a portable outer output needs macOS imports for an embedded object.

An `ffi(...)` initializer can also be the result of a nested `target.os` match. The AST keeps the selected expression and its source range. [Signature collection](../src/compiler/signature_entries.z) checks the selected adapter against the declaration. See [host bindings](language-reference.md#c-and-c-interop) for C, JavaScript and GPU examples.

### Apple silicon output

The allocator uses the lowered body's index of binding reads. In scalar leaf functions it keeps eligible `usize` parameters in their argument registers and assigns up to three locals to x13, x16 and x17. In functions that can call out, including through an implicit copy, bindings with at least three reads can use x19 through x28. The prologue saves each such register and all returns share one restore path. Register assignments last for the whole function. Narrow integers, aggregates and values that do not fit stay on the stack.

The [object writer](../src/compiler/emit_macho_object.z) targets macOS 11 or later from a 64-bit little-endian compiler host. It writes `__text`, `__const`, a symbol table and relocations for calls and literal addresses. The encoder resolves branches within a function and rejects displacements outside the instruction's signed range. It has no long-branch expansion. [Mac build instructions](../dev/README.md#shared-interface-parsing-and-arm64-emission) cover both paths.

### Reflection and emission ownership

```zen
add = (a: usize, b: usize) usize { a + b }
artifact* = () Slice<u8> { @meta(add).emit(Output.Js) }
```

Without a runtime allocator, `@meta(f).emit(...)` runs before lowering. This also applies when you pass a fullscreen layout to the WGSL emitter. Text backends can use [`CompilerTextBuffer`](../src/compiler/compiler_text.z), a growable byte vector with an allocation failure flag. The compiler allocator supplies scratch storage and the dependency list. The [emission helper](../src/compiler/meta_emit.z) copies the finished bytes into a literal and releases the artifact. At runtime `artifact()` returns an immutable `Slice<u8>`. Reading it requires no allocator, compiler or backend library.

Use `@meta(add).emit(Output.MacObject)` for the bytes of a linkable ARM64 object. The slice can contain zero bytes. Its contents are produced during compilation. The call does not link or execute the object.

A request selects one named function with a body. An embedded request cannot itself invoke another emission request. The two IR formats describe the selected body plus module metadata, so calls may point to other functions. For C, both Mac outputs, WAT, WGSL and JS, `include_callees` enables traversal of the selected function's call graph. Each reachable definition is emitted once. `EmitScope.exports` makes the selected root externally callable even when it is private in the source.

#### Native runtime emission

The [runtime example](../dev/examples/runtime-meta/main.z) imports `{emit_retained} = @pkg.std.meta`. The [allocator tests](../tests/compiler/runtime-meta/allocators.z) use the same API with an arena and a custom allocator.

```zen
info = @meta(add);
info.emit(Output.Js, allocator) ? .Some(module) => {
    printed = println(module.slice());
    module.release();
    printed ? 0
    1
}
2
```

| Phase | Work | Owner |
| --- | --- | --- |
| Build | Resolve packages, headers, target and native libraries. | Build driver |
| Compilation | Resolve the metadata handle and selector. Check the named function and lower its reachable definitions to IR. | Compiler |
| Static emission | For `info.emit(Output.Js)`, run the backend and embed the resulting bytes. | Compiler, then immutable program data |
| Runtime emission | For `info.emit(Output.Js, allocator)`, embed [lowered IR](../src/compiler/retained.z) at build time. At the call, [decode the IR](../src/runtime/ir_input.z) and run the selected backend. | Native library for scratch, caller for output |
| Execution of the artifact | Load the JS module in a JS engine, submit WGSL to WebGPU or link a native object. | Application or target host |

An immutable `@meta` binding is a compile-time handle. Both forms fix the target function and output selector at compile time. The allocator form defers code generation until the program calls it. It returns `Res<DynVec<A>>` for an allocator `A` implementing `AllocatorTrait`. Use the bytes while the vector is live and call `release()` when finished. The [bridge](../std/meta.zh) copies the final bytes once from the backend's system-allocated scratch and releases that scratch even if the caller's allocation fails.

The internal `ZenIR2` image stores signature and layout metadata, symbol spellings, decoded constants and lowered bodies indexed by function ID. Each body introduces only the new constants it needs. The runtime loads definitions in discovery order and validates constant references before use. Offsets preserve local identities for text IR and WAT. Names and literal values can still be visible in a binary. The image omits source files, comments and syntax trees. Each request uses the same backend registry as the compiler and skips parsing, semantic analysis, lowering and optimization at runtime. The image is private to a matching compiler and library build. It is separate from the public `Output.BackendIr` inspection format.

From the repo root, build the library with the compiler toolchain and run the example. The application links only the emitter archive. Tree-sitter is a build dependency of the compiler.

```sh
make build/libzen-meta.a
export ZEN_STD="$PWD/std"
out=$(./build/zen-relinked build ./dev/examples/runtime-meta -- -- "$PWD/build/libzen-meta.a")
"$out/targets/demo/demo"
```

With the matching ARM64 compiler and archive in `build/mac-arm64`, the same example runs directly.

```sh
export ZEN_STD="$PWD/std"
tools="$PWD/build/mac-arm64"
out=$("$tools/zen-native" build ./dev/examples/runtime-meta -- -- "$tools/libzen-meta.a")
"$out/targets/demo/demo"
```

Ordinary reflection, static emission and the browser playground require no native emitter library.

Both web targets export starred methods with the record name in snake case followed by the method name. For example, the [receiver example](language-reference.md#traits-and-receivers) exports `counter_read` and `answer`. Two records can implement `read` in the same module. The receiver is the first argument. C and native Mac ARM64 use the same names with a `zen_` prefix.

The [JS emitter](../src/compiler/emit_js.z) writes ES modules. `--emit=js` exposes named exports for public functions and methods. Generic specializations stay local. The module reserves `instantiate` for its factory and rejects an exported `then` because dynamic import would treat the module as a promise. `@meta(function).emit(Output.Js)` produces a default export for the selected function.

Call `instantiate(env)` to supply dependencies as functions on the environment object. Use JS export names for Zen imports and C symbol names for native bindings. If names overlap, use `instantiate(host, imports)` to pass the two sets separately. The factory returns the module's exports or, for an embedded artifact, the selected function. Lookups happen on each call, so modules can share an environment during linking. A missing binding throws a `TypeError` naming the dependency. See the [starter](../zen-starter/README.md) for a two-module example.

For `js.import("output", "log")`, pass `instantiate({ output: sink })`. A plain object must supply its own method. Browser instances can use prototype methods and accessors. The JS emitter defaults `console.log` to the platform console. See the [foreign object declarations and host conversions](language-reference.md#choosing-a-module-at-compile-time). Those conversions apply only at the host boundary.

Use `bigint` for integers, `number` for floating-point values, `boolean` for booleans and `Uint8Array` for bytes. JS rounds each `f32` operation with `Math.fround`. Record fields use zero-based slots in declaration order. An optional is its payload or `null`. For `Res<void>`, `undefined` means present and `null` means absent. Results use `{tag, value}` with 0 for success and 1 for error. A successful `Res<void, E>` is `{tag: 0}`. Integer overflow, integer division by zero and out-of-bounds reads throw `RangeError`.

JS initializes each distinct literal once per generated module. Zen code reads that private array directly. For a literal exposed to JS, each instance caches a host copy. The boundary refreshes its bytes on reuse so host writes cannot change the original. A transferred buffer requires a replacement. Copy a returned view to keep private edits.

Records, variants and their payloads copy by value. Borrowed records and the storage behind byte slices retain their identity. JS uses the [native layout](../src/compiler/apple_abi.z) for byte-copyable records, including little-endian integers, alignment, padding and nested variants. WAT uses the same layout for byte-copyable scalar records, including nested records with mixed field widths. It emits a conversion function only once per type and direction. Flat `usize` records already use this layout. WAT also converts standalone and nested variants with a 32-bit tag and either no payload or a `u8` or `u16` payload. It traps on invalid tags and ignores inactive payload bytes. Wide variant payloads remain unsupported. The checker disallows raw views of compact tags and Boolean fields.

`zen-compiler --emit=wat input.z -o output.wat` emits a module and exports starred functions by name. `@meta(function).emit(Output.Wat)` emits a module for the selected definition and the Zen functions it calls. Both support checked integer arithmetic, floating-point arithmetic, comparisons, locals, direct calls, Boolean guards and selections, short-circuiting and loops. Booleans use Wasm `i32` values 0 and 1. All integer widths use `i64`. JavaScript callers can recover unsigned 64-bit results with `BigInt.asUintN(64, result)`. Floating-point arguments and results use native Wasm `f32` or `f64`. The JS and WAT emitters include runtime helpers only when the module requires them.

WAT modules export a linear memory named `zen.memory`. A borrowed `Slice<u8>` is passed as an `i64` with the byte length in the upper 32 bits and the address in the lower 32 bits. Slice indexing checks the slice length and address before loading a byte.

The CLI and embedded WAT map supported native bindings to imports in the `env` module, named by their declared C symbol. Embedded modules import only the bindings reachable from their selected function. The host supplies the allocation and release imports for owned bytes. A nonzero owned address is an offset into the instance's memory and zero represents an unsuccessful allocation. The host provides storage of the requested size and alignment and reclaims it on release. Zen's ownership checker still checks transfers and consumption before emission. The backend supports byte stores, copies, and views over owned storage.

WAT packs up to four `u8`, `u16`, or `bool` fields into 16-bit slots in an `i64`. Variants support these same payload types and payload-free cases. The tag occupies the low 32 bits and the payload the upper 32. Wider records, including mixtures of narrow fields, integers, floats and owned addresses, use eight bytes per scalar in linear memory. Nested records are stored inline. A packed child occupies one slot. A result can carry an indirect record with its address in the upper 32 bits. Optional `usize` and `u16` values use a separate cell so zero is a valid payload.

Reserve the first 64 KiB of `zen.memory` for host arguments and allocations. The second page holds transient records and boxed optionals. Exported calls reset that storage. Copy transient results before calling another export. Both generic and web WAT place pooled bytes in a data segment starting at 131072. A literal reference is a packed offset and length and consumes no scratch space. Treat this region as immutable. Wasm linear memory itself permits host writes.

A [web executable](build-design.md#building-a-web-executable) requires an exported zero-argument `main*`. Zen lowers each selected body once. As the [WAT backend](../src/compiler/emit_wat.z) emits imports and exports, it passes their checked signatures directly to the [loader generator](../src/compiler/emit_web.z) when the build requests JavaScript bindings. The assembler consumes the same WAT whether or not the build keeps a copy. The loader translates host calls, record layouts, string slices and opaque object handles. Handle zero represents a missing object. Handles live for one synchronous call. The loader copies results and clears its reference table on return or failure. Queue asynchronous work after the export returns. General variants, tagged results and scalar optionals currently expose the underlying WAT representation through this loader.

Assemble WAT to `.wasm` before loading it in a browser. The browser supplies the same host import object as the runtime tests. Use `bigint` for `i64` exports and imports. For an import-free module, instantiate it with:

```js
const response = await fetch("./output.wasm");
const { instance } = await WebAssembly.instantiate(await response.arrayBuffer(), {});
```

Use `WAT2WASM=/path/to/wat2wasm make check-zen-ir` to assemble and run the parity fixtures.

### WebGPU shader functions

`@meta(shade).emit(Output.Wgsl)` embeds WGSL for `shade`, the functions it calls and the records they use. `--emit=wgsl shader.z` writes the whole shader library. The [WebGPU example](../zen-playground/examples/webgpu/main.z) supplies the same immutable layout to the [WGSL backend](../src/compiler/emit_wgsl.z) and to the [browser binding](../zen-playground/examples/webgpu/dom.z).

```zen
layout = Fullscreen(group: 0, binding: 0);
shader = @meta(shade).emit(Output.Wgsl, layout);
canvas.getContext("webgpu") ? .Some(context) => preview.start(canvas, context, shader, layout.group, layout.binding)
```

The backend generates the uniform declaration, fullscreen triangle vertex stage and fragment stage. The root takes two `f32` pixel coordinates followed by a flat uniform record of `f32` fields in groups of four. It returns a three- or four-component float record. The [Zen renderer](../zen-playground/examples/webgpu/gpu.z) uses the same group and binding to create GPU resources.

The emitter supports pure `f32` and Boolean expressions, records passed by value, direct calls, locals, guard returns and loops. The [shader example](../zen-playground/examples/webgpu/shader.z) imports [`@pkg.std.math`](../std/math.zh). WGSL uses builtins, JavaScript uses `Math` with single-precision results, and native packages link the Zen bindings to the C math library. These implementations can differ in rounding and exceptional values. The emitter also checks explicit `gpu.intrinsic` and compatible single-precision `math.h` bindings. Other host calls, pointers and checked integer arithmetic are outside this subset. WebGPU validates the final module and its resource layout when the preview creates the pipeline.


## Frontend contract

Use `grammar.js` for concrete syntax and the language reference for intent. A Tree-sitter recovery tree is useful to an editor, but compilation must reject `ERROR` or missing nodes. Preserve source spans when normalizing the CST into the compiler AST. Do not silently accept design-note spellings for which the grammar has no production.

The C++ seed and the self-hosted Zen compiler share the generated Tree-sitter parser. The seed constructs its AST in C++. The [C bridge](../src/host/zen_host_parse.c) walks the Tree-sitter cursor and writes snapshot rows. [Zen](../src/compiler/cst_snapshot.z) maps grammar names to stable kind and field codes and reads those rows at the frontend boundary. Run `make check-ast-boundary` to verify the wire format and check for parser dependencies in downstream passes. `Slice<u8>` is built into the language. [std/mem.zh](../std/mem.zh) defines allocator and storage traits. Sema checks slice types and borrow rules. The Zen runtime carries out dynamic bounds checks and storage operations. C emission consumes checked IR downstream and does not define the public slice API or its representation.

| Step | Required behavior |
| --- | --- |
| Resolve | Collect declarations before bodies. Resolve imports, exports, type names, and generics. Require `impl` in the module implementation method slot and check conformance to the struct bound; there is no separate trait declaration. |
| Check types and flow | Check initialization, mutability, function tails, and constructor signatures. Reject unknown, duplicate, and missing required named arguments. Resolve binders versus variants and require exhaustive coverage for every full `?` match. Treat bare `\| _` as a unit fallback. For the short guard, check a Boolean condition and a unit action, or an action that terminates control flow. |
| Check results | `Res<T>` is optional; `Res<T, E>` can fail. Lift bare `T` at a compatible expected-type boundary. An optional fallthrough with no value yields `None`; other non-unit results must not silently fall through. `.try()` evaluates its operand once, continues with the payload or returns a compatible absence/error result. Evaluate an error replacement or mapper only on failure. Do not conflate absence with an error or either with a trap. |
| Check foreign declarations | Resolve headers under the configured target and include paths. Verify C ABI function signatures and record layouts before lowering imports. C++ translation units expose the same boundary through C-linkage adapters. |
| Check allocation and authority | Allocating operations require an explicit `Alloc`; I/O authority comes from the `Env` passed to `main` and flows through explicit capabilities. Constructors, conversions, FFI wrappers, and backend helpers must not introduce ambient access. String literals are immutable static byte views; a `Utf8` proof requires established validity. |
| Lower and verify | Make evaluation order, payload projections, result tags and control-flow exits explicit. Snapshot arguments in source order before arranging them into parameter order. Reject unsupported features with a diagnostic. Independently validate the frozen IR. |

Diagnostics should say what failed and why, with a span and a fix when evidence supports it. For example, underline `count_words(text)`, identify the missing second `Alloc` argument, and suggest `count_words(text, arena.alloc())` only when a compatible `arena` is in scope. A canonical formatter should reparse to an equivalent AST, including for generated code; test comment preservation separately.

**Open contracts:** add parser support for the short guard and implement semantic checking and lowering for both `?` forms. Implement foreign header checks and mixed-language driver integration. Specify escape checks for arena-backed views and ensure generation metadata outlives stale handles before claiming stage-3 safety. An actor trap needs an actor-local runtime boundary: handle child shutdown and arena cleanup before supervisor restart. The scalar backend's terminal trap is not that mechanism. Package fetching and lock verification need their own capability, hashing, and diagnostics contract. [Build design](build-design.md)

## 0. The pipeline

~~~text
source.parse()          -> CST          Tree-sitter
CST.normalize()         -> Ast          frontend
Ast.sema()              -> CheckedAst   resolved and typed
CheckedAst.lower()      -> Ir           validated and frozen

Ir.write_c(sink, target) -> Result<Unit, WriteError> or diagnostic

// Separate native path:
Ir.lower(target)        -> Mir          selection and template verification
Mir.alloc()             -> Asm          homes, frames, physical verification
Asm.write(sink)         -> Result<Unit, WriteError>

driver.assemble(file)   -> Object       external tool
driver.link(objects)    -> Artifact     external tool
~~~

Rules of the chain:

- lower and alloc return new stage types; only their checked constructors can create them. write writes to a sink and returns success or an output error. No stage mutates its predecessor.
- Transformations return output or diagnostics. The writer returns output errors. No operation silently repairs its input.
- `IrBuilder.finish()` is the other way to get an `Ir`. It runs the same validation as `.sema()`.
- Other routes leave from Ir: run (reference interpreter), write_c (C/Wasm), and dump. Their direction is preserved in the appendices.

The whole design is four rules:

1. IR registers are mutable variables, not SSA. A register can be assigned on many paths.
2. Every register gets one home for the whole function: a register or a typed spill slot. The home pools and ABI decide which registers need call saves.
3. A template reads its inputs into fixed scratch registers, computes, then writes its outputs to their homes. Scratch never survives a template.
4. Every specified program trap branches to a terminal stub. Invalid low-level memory is not promised a native trap.

What follows from them:

- Mutable registers need no phi elimination. The C route maps registers to locals one to one.
- Spilling uses the template’s reserved work registers: a read loads from the slot, a write stores to it. Allocation runs once. There is no spill loop.
- Home pools exclude the ABI argument registers, so they never overlap. Argument moves are a plain sequence, never a parallel move, and calls preserve live homes that the target ABI may clobber, notably x86-64 floats.
- Homes never move, so there are no copies on CFG edges and no critical-edge splitting.
- The cost is conservative code with extra moves; section 6.1 makes that overhead visible. That is accepted. There is no optimizer here.

Notation: enums are closed, structs have named fields, IDs are distinct integer types. `List`, `Map`, `Set`, `Option` and exact integers are ordinary primitives. Arithmetic is mathematical unless it names a machine width. A **diagnostic** stops compilation, a **trap** is a program result, and they never mix. Interpreter faults are a third, separate outcome.

### 0.1 Reading order and responsibilities

For C-first delivery, read the frontend contract, sections 0–1, and Appendices C–F. For native emission, continue to the worked examples in section 6 and use sections 2–5 for the native algorithms. The diagram below shows the native path only.

The compiler progressively makes decisions concrete. Lowering chooses instruction templates and scratch registers. Allocation chooses permanent homes and frame locations. Expansion connects the templates to those homes. Verification checks each representation before the next stage consumes it. Writing formats the verified physical instructions.

```mermaid
flowchart LR
    IR["Ir<br/>Typed operations and control flow"] -->|"EXPLICIT lower"| MIR["Mir<br/>Selected templates"]
    MIR -->|"EXPLICIT alloc"| ASM["Asm<br/>Physical instructions and frame"]
    ASM -->|"EXPLICIT write"| TEXT["Assembly text"]
```

The diagrams describe different kinds of behavior. Keep these distinctions when reading Appendix H.

| Kind | Question answered | Detailed diagrams |
| --- | --- | --- |
| Compilation stages | Which representation exists, and what can consume it? | H.1 |
| Execution protocols | Which actions are permitted before or after another action? | H.2, H.3, H.6, H.9, H.10 |
| Analysis algorithms | How does the compiler compute facts and choose homes? | H.4, H.5 |
| Frontend lowering and program control flow | Which source path is being lowered, and which runtime block executes next? | H.7, H.8 |
| Acceptance process | Which evidence allows a coverage case to pass? | H.11 |

### 0.2 Stage contracts

For a stage `F`, write its contract as `{P} F(input) {Q}`. `P` is its precondition. `Q` describes a successful result. A reported failure produces no successful next-stage value. A writer failure can leave a prefix of the output in its sink.

| Operation | Required input, P | Successful result, Q | Failure channel | Enforcing check |
| --- | --- | --- | --- | --- |
| `sema` or `IrBuilder.finish` | Candidate declarations or IR records | Frozen `Ir` satisfying the validation rules | Diagnostic | Section 1.2 and definite initialization in 1.4 |
| `Ir.lower(target)` | Validated `Ir` and a supported target/profile | `Mir` with complete selected templates, declared clobbers, and required trap stubs | Diagnostic | Target checks and template verification in 3.2–3.4 |
| `Mir.alloc()` | Verified `Mir` | `Asm` with homes, frames, resolved operands, and verified physical forms | Diagnostic | Liveness, interference, frame planning, and checks in section 4 |
| `Asm.write(sink)` | Verified `Asm` and a writable sink | All items formatted into the sink, returning `Ok(Unit)` | `WriteError` | Checked descriptors and propagated sink results in section 5 |
| Driver assemble/link | Finalized text/object inputs and configured tools | Object file or linked artifact | Toolchain diagnostic | External tool exit status and output in 5.4 |

These contracts distinguish three kinds of assertions.

- **Required behavior** defines accepted inputs, observable semantics, and valid outputs.
- **Implementation choices** include fixed homes, scratch pools, deterministic coloring, and profile limits. Their consequences must satisfy the required behavior.
- **Evidence** records which checks, executions, and comparisons have actually run. [Appendix E.3](#e3-workspace-evidence) records the workspace results.

### 0.3 Runtime state and representation invariants

Use a labeled transition system to describe execution. A machine is `(S, E, transition, initial, terminal)`, where `S` contains states, `E` contains event labels, and `transition` relates a state and event to its next state. Each transition has a guard and an update. A false guard either selects another declared transition or produces the specified failure.

For IR execution, the state contains the current activation, block and instruction position, typed register values, memory, and call stack. The interpreter memory model additionally carries allocation identities, initialization bits, permissions, and pointer shadow metadata. Terminal results are the outcomes in B.2.

For native execution, the relevant state contains the instruction position, physical registers, flags, memory, stack pointer, and frame state. Compiler states such as `Ir` and `Mir` describe representations of a program. Runtime states describe a particular execution of that program.

At a corresponding IR and native boundary, define the representation relation by these conditions.

~~~text
related(ir_state, native_state, homes, frame, boundary):
    control positions correspond at boundary
    for r in live_registers(boundary):
        decode(type(r), read_home(homes[r], native_state)) == ir_state.registers[r]
    observable memory effects correspond under the chosen memory profile
    stack pointer, frame locations, and preserved values satisfy the target ABI
    no template-private work value is required by the next template
~~~

The relation must hold at template boundaries and at function entry/exit after the corresponding parameter/result transfers. Static verifiers check the structural obligations that support it; an execution comparison or proof is needed to establish semantic correspondence. Inside a template, captured inputs and pending results can live in scratch registers. Dead IR values can share homes because later execution does not require their old contents.

| Invariant | Established by | Relied on by | Checked by |
| --- | --- | --- | --- |
| References resolve and operations have legal types | IR construction and validation | Selection and semantic evaluation | Section 1.2 |
| Every executed register use has an initialized value | Parameters and earlier definitions on every incoming path | Reads and expression evaluation | Section 1.4 |
| Inputs are captured before destination writes can overwrite them | Selected template order | Aliased input/output homes | Section 3.4 |
| Live work values and required flags remain available | Scratch assignment and declared clobbers | Machine instructions within a template | Section 3.4 |
| Interfering IR values occupy distinct storage | Coloring and typed spill assignment | Expansion | Sections 4.1–4.2 |
| Every home contains a canonical value when read | Entry normalization and Commit | Arithmetic, comparisons, and conversions | Sections 2.3, 3.4, and 4.5 |
| Frame ranges, call alignment, and saved values satisfy their plans | Frame construction, prologue, calls, and epilogue | Callees and return to caller | Section 4.6 |
| Each physical instruction has a legal target form | Selection and expansion | Text writer and assembler | Sections 4.6 and 5 |

For example, a checked addition has two semantic transitions. Its normal transition requires the mathematical sum to fit the destination type and updates the destination. Its overflow transition produces `Trapped(IntegerOverflow)` and leaves the destination uncommitted. Native lowering implements the same decision with arithmetic flags or an explicit range comparison and a branch to the trap stub.

### 0.4 One function through the stages

Use this function to track the decisions. All values have type `I64`, and the addition is wrapping.

~~~text
source intent:
    a = 40
    b = a + 2
    return b

Ir, entry block b0:
    r0 = Set(I64 40)
    r1 = IntBinary(Add(Wrapping), r0, I64 2)
    Return(r1)
~~~

The IR specifies values, types, order, and the return. Lowering selects these MacArm64 templates.

| IR operation | Selected steps | Decision made |
| --- | --- | --- |
| `Set r0, 40` | `Read 40 -> x9`, `Commit r0 <- x9` | Scratch for integer copy |
| `Add.Wrapping r1, r0, 2` | `Read r0 -> x9`, `Read 2 -> x10`, `add x9, x9, x10`, `Commit r1 <- x9` | Scratch, instruction, and wrapping semantics |
| `Return r1` | `Read r1 -> x0`, `Return` | ABI result register and epilogue step |

Allocation computes the following live sets.

| Template | Live before | Live after |
| --- | --- | --- |
| Copy | Empty | r0 |
| Add | r0 | r1 |
| Return | r1 | Empty |

`r0` and `r1` do not interfere. The add captures `r0` before committing `r1`, so both receive home `x19`. The function saves the caller's `x19` at `sp + 0` and rounds its local frame to 16 bytes. Its frame record occupies a further 16 bytes above the local frame.

Expansion replaces each Read and Commit with concrete moves and materializations. The body becomes the following sequence, enclosed by the prologue and epilogue in section 4.4.

~~~asm
    movz x9, #40
    mov x19, x9
    mov x9, x19
    movz x10, #2
    add x9, x9, x10
    mov x19, x9
    mov x0, x19
~~~

The return value is captured in `x0` before the epilogue restores the caller's `x19`. Writing emits the target syntax for these already-selected instructions. The expected observable result is `Returned(I64 42)`.

Section 6.1 adds addressed storage. Section 6.2 adds a loop and checked arithmetic. Forced-spill and call-preservation executions are acceptance requirements in E.2. A worked example alone supplies neither of those checks.

### 0.5 Correctness obligations and evidence

The preservation claim concerns executions with defined behavior under the advertised target and memory profile. Match returned values, program traps, and observable effects according to Appendix B. Use a correspondence between allocation locations when comparing memory across executions. Layout-dependent numeric addresses and unspecified arithmetic NaN payloads are excluded from equality fixtures as specified in E.2.

For each related pair of states, an IR step must be matched by a finite sequence of native steps that produces the same observable effects and either reaches the next related boundary or produces the corresponding terminal result. Extra native moves and frame operations can leave the IR state unchanged during that sequence. Loops additionally require progress reasoning so that those extra steps cannot introduce an infinite execution for one terminating IR step.

The following are proof obligations for the implementation. Their presence here does not establish that a mechanized proof or complete implementation exists.

| Obligation | Required argument | Executable evidence |
| --- | --- | --- |
| Validation soundness | Accepted IR satisfies each declared structural, typing, and initialization condition | Invalid-input fixtures and initialization cases |
| Template preservation | Every selected operation preserves values, effects, and program traps under its preconditions | Independent oracle comparisons and alias/flag boundary cases |
| Home preservation | Allocation preserves every value required at a later use | Interference, dead-definition, loop, and forced-spill cases |
| ABI preservation | Entry, calls, and return transfer values correctly and restore required caller state | Foreign callers/callees, mixed arguments, stack arguments, and sentinels |
| Physical validity | Expanded instructions and frame accesses satisfy encoding and layout constraints | Physical verification and actual assembly |
| End-to-end preservation | The stage arguments compose for every advertised operation/type/profile case | Interpreter/oracle/generated-code comparisons on each target |
| Coverage completeness | Every legal case required by the release has an implemented and tested path | Exact coverage registry checks in E.1 |

Interpreter faults identify executions outside the ordinary value/trap comparison domain. Native execution need not reproduce those faults. Resource exhaustion is recorded separately. Compilation diagnostics cannot stand in for support of a required legal case.

### 0.6 How to change this reference

For each proposed change, record the affected operation, target, types, and profile. Then perform these steps in order.

1. State the accepted inputs and expected observable behavior.
2. Identify the affected stage contracts and representation invariants.
3. Specify transition guards, updates, and failure outcomes, including destination commit timing.
4. Update the owning semantic rule, validation rule, lowering recipe, and verifier as applicable.
5. Update the worked trace or detailed diagram that explains the changed behavior.
6. Name the affected coverage cases and record actual test results, including target and tool versions.

Keep unresolved contract choices explicit. The external v0.7 contract remains the authority for rules this reference leaves open. `PointerToInteger` has a U64 result across targets. A Wasm32 pointer contributes a 32-bit address representation, zero-extended to that U64 result. Pointer storage size follows the target data layout.

#### Bootstrap contract example — `DynVec.slice()`

- **Public behavior.** Lend a read-only view of exactly the initialized bytes for an immediate `.len()` read or a direct Zen call with a non-slice result. An empty vector lends a zero-length view. [Memory interface](../std/mem.zh)
- **Sema.** The owner must stay live through argument evaluation and the call. The low-level `slice_unchecked(len)` operation requires a `Res<OwnedPtr<u8>>` field reached through a read-only receiver. Its caller supplies a length within the initialized prefix of the live allocation, with zero length for a null address. `DynVec` supplies that length from its private state. [Borrow check](../src/stage0/sema_expr.cpp) · [Ownership check](../src/stage0/sema_ownership.cpp)
- **IR and C.** `make_slice` takes a nullable owned byte address and a `usize` length, and produces a borrowed `Slice<u8>`. IR validation checks the operand and result types. C emission initializes the pointer and length directly. The construction leaves the bytes and ownership intact. [IR validation](../src/stage0/ir_validate.cpp) · [C emitter](../src/stage0/emit_c.cpp)
- **Verification.** `make check-host-buffer` checks the empty view and the initialized prefix with spare capacity after a failed reserve. `make check-primitives` rejects a call that borrows and transfers the same vector in separate arguments. Inspect `zen_dyn_vec_slice` in the compiled object for the pointer-and-length return. [Runtime check](../tests/compiler/mem_client.z) · [Rejected move](../tests/compiler/reject_moved_slice.z)

#### Bootstrap contract example — `DynVec.push()`

- **Public behavior.** A successful push appends one byte and returns the updated vector in `Ok`. On allocation failure, `Err` owns the original vector through `GrowFailure`. [Memory interface](../std/mem.zh)
- **Sema.** `store_byte_unchecked(offset, byte)` consumes a `Res<OwnedPtr<u8>>` and returns the same owner. The offset is `usize` and the byte is `u8`. Its caller must provide a live, non-null allocation and an offset within its capacity. `DynVec` tests the initialized length against capacity before calling its private append helper on either path. [Zen implementation](../std/mem.z) · [Ownership check](../src/stage0/sema_ownership.cpp)
- **IR and C.** The validated `store_byte` operation writes one byte, a memory effect, and yields the original address. C emits an indexed assignment. [IR validation](../src/stage0/ir_validate.cpp) · [C emitter](../src/stage0/emit_c.cpp)
- **Verification.** `make check-host-buffer` checks pushes with and without spare capacity and verifies the bytes through a borrow. Inspect `zen_dyn_vec_push` in the compiled object for the byte store. [Runtime check](../tests/compiler/mem_client.z)

#### Bootstrap contract example — `DynVec.reserve()`

- **Public behavior.** Grow capacity on request and preserve the initialized bytes and length. A request within capacity returns `Ok` with the original vector. On allocation failure, `Err` owns the original vector through `GrowFailure`. [Memory interface](../std/mem.zh)
- **Sema.** The copy helper consumes the new block and borrows the old vector's initialized prefix for the call. Zen releases the old block after the copy returns. The raw operation `copy_from_unchecked(offset, source, begin, count)` requires live, disjoint ranges within both allocations. Growth uses a fresh block and copies the full initialized prefix at offset zero. Append checks the source range and reserves room before copying at the current length. [Growth and append](../std/mem.z) · [Ownership check](../src/stage0/sema_ownership.cpp)
- **IR and C.** `copy_bytes` takes an owned destination, a destination offset, a read-only byte slice, a source offset, and a byte count. It writes exactly that count and yields the destination owner. C emits `memcpy` for a nonzero count and skips pointer arithmetic and memory access for zero. The release remains a separate operation. [IR validation](../src/stage0/ir_validate.cpp) · [C emitter](../src/stage0/emit_c.cpp)
- **Verification.** `make check-host-buffer` checks that growth preserves the bytes, that a failed reserve preserves capacity, and that the resulting vector can be released. [Runtime check](../tests/compiler/mem_client.z)

## 1. `Ir`: what the backend receives

`.sema()` (or `IrBuilder.finish()`) hands over an `Ir`: a frozen `Module` that passed every check in 1.2. The backend relies on validation and does not re-check types.

### 1.1 Records

~~~text
distinct FunctionId, SignatureId, RegisterId, BlockId, InstructionId,
         SymbolId, StackObjectId, GlobalId: U32

enum ScalarType     { Bool, I8, U8, I16, U16, I32, U32, I64, U64, F32, F64,
                      Pointer, FunctionPointer(SignatureId) }
enum Constant       { Bool(Boolean), Integer { type: ScalarType, bits: U64 },
                      F32Bits(U32), F64Bits(U64), NullPointer, NullFunctionPointer(SignatureId) }
enum Value          { Register(RegisterId), Constant(Constant) }

enum Overflow       { Checked, Wrapping }
enum IntOp          { Add(Overflow), Subtract(Overflow), Multiply(Overflow), Divide, Remainder,
                      And, Or, Xor, ShiftLeft, ShiftRightLogical, ShiftRightArithmetic }
enum FloatOp        { Add, Subtract, Multiply, Divide }
enum IntPredicate   { Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual }
enum FloatPredicate { Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual, Unordered }
enum ConvertOp      { IntegerChecked, IntegerWrapping, IntegerToFloat, FloatToIntegerChecked,
                      FloatWidth, BoolToInteger, PointerToInteger, IntegerToPointer, Bitcast }
enum AddressBase    { Register(RegisterId), StackObject(StackObjectId), Symbol(SymbolId) }
enum Callee         { Function(FunctionId), Register(RegisterId) }
enum Access         { Ordinary, Volatile }
struct MemoryAccess { alignment: U32, access: Access }
enum MemoryOrder {Relaxed, Acquire, Release, AcqRel, SeqCst }
enum AtomicRmwOp { Exchange, Add, Subtract, And, Or, Xor }
enum TrapCode       { IntegerOverflow, DivisionByZero, InvalidShift, InvalidConversion,
                      InvalidValue, Explicit(U32) }

enum Instruction {
    Set { dst: RegisterId, value: Value },
    Select { dst: RegisterId, condition: Value, yes: Value, no: Value },
    IntBinary { dst: RegisterId, op: IntOp, lhs: Value, rhs: Value },
    FloatBinary { dst: RegisterId, op: FloatOp, lhs: Value, rhs: Value },
    FloatNegate { dst: RegisterId, value: Value },
    IntCompare { dst: RegisterId, op: IntPredicate, lhs: Value, rhs: Value },
    PointerCompare { dst: RegisterId, op: IntPredicate, lhs: Value, rhs: Value },
    FloatCompare { dst: RegisterId, op: FloatPredicate, lhs: Value, rhs: Value },
    Convert { dst: RegisterId, op: ConvertOp, value: Value },
    Address { dst: RegisterId, base: AddressBase, byte_offset: Value },
    Load { dst: RegisterId, address: Value, memory: MemoryAccess },
    Store { address: Value, value: Value, memory: MemoryAccess },
    Call { dst: Option<RegisterId>, callee: Callee, args: List<Value> },
    AtomicLoad { dst: RegisterId, address: Value, order: MemoryOrder },
    AtomicStore { address: Value, value: Value, order: MemoryOrder },
    AtomicRmw { old: RegisterId, op: AtomicRmwOp,
                address: Value, value: Value, order: MemoryOrder },
    CompareExchange { old: RegisterId, succeeded: RegisterId,
                      address: Value, expected: Value, desired: Value,
                      success: MemoryOrder, failure: MemoryOrder },
    Fence { order: MemoryOrder }
}                                                                 // section 3 rejects them
struct SwitchCase { value: Constant, target: BlockId }
enum Exit {
    Jump { target: BlockId },        Branch { condition, yes: BlockId, no: BlockId },
    Switch { value, cases: List<SwitchCase>, default: BlockId },
    Return { value: Option<Value> }, CallNever { callee: Callee, args: List<Value> },
    Trap { code: TrapCode }
}

enum ReturnContract    { Returns(Option<ScalarType>), Never }
enum Abi               { AppleArm64, Aapcs64Linux, SysVAMD64, EmscriptenWasm32 }
enum Backend { NativeAssembly, C }
enum CallingConvention { PlatformDefault, Exact(Abi) }
struct Signature  { parameters: List<ScalarType>, result: ReturnContract,
                    calling_convention: CallingConvention }
enum SymbolKind   { Function, Data }
enum Linkage      { Internal, ExternalDefinition, ExternalImport }
struct Symbol     { id: SymbolId, kind: SymbolKind, linkage: Linkage,
                    external_name: Option<String> }
enum InitializerPart { Bytes(List<U8>), ZeroBytes(U64),
                       Address { symbol: SymbolId, addend: I64, type: ScalarType } }
struct Export     { symbol: SymbolId, definition: FunctionId | GlobalId }
struct Global     { symbol: SymbolId, size: U64, alignment: U32, mutable: Boolean,
                    initializer: List<InitializerPart> }
struct StackObject { id: StackObjectId, size: U64, alignment: U32 }
struct InstructionRecord { id: InstructionId, instruction: Instruction }
struct Block      { id: BlockId, instructions: List<InstructionRecord>, exit: Exit }
struct Function   { id: FunctionId, symbol: SymbolId, signature: SignatureId,
                    parameters: List<RegisterId>,
                    register_types: Table<RegisterId, ScalarType>,
                    objects: Table<StackObjectId, StackObject>,
                    entry: BlockId, blocks: Table<BlockId, Block> }
struct Import     { function: FunctionId, symbol: SymbolId, signature: SignatureId }
enum Feature      { NativeAddress, AtomicU32U64 }
struct DataLayout { pointer_bytes: U8 }                 // 4 or 8; little-endian
struct Module     { data_layout: DataLayout,
                    signatures: Table<SignatureId, Signature>,
                    symbols: Table<SymbolId, Symbol>,
                    globals: Table<GlobalId, Global>,
                    imports: Table<FunctionId, Import>,
                    functions: Table<FunctionId, Function>,
                    features: Set<Feature>, exports: List<Export>,
                    trap_handler: Option<FunctionId> }   // an Import of type (U32) -> Never
~~~

Ir is a private wrapper around a validated, frozen Module; IrBuilder.finish performs validation before constructing it.

The builder defaults `data_layout.pointer_bytes` to 8 for the native examples and existing native construction paths. A Wasm32 frontend sets it to 4 before laying out storage. Once sizes and offsets are frozen into IR, changing this field cannot relayout them. A backend requires the module's pointer width to match its target before emitting code. Fixed-width integer types, including the U64 result of PointerToInteger, retain their declared widths.

An export binds a defined function/global to an ExternalDefinition symbol; private definitions use generated internal symbols. Atomic variants and their payloads remain in the IR; this native profile rejects them explicitly.

### 1.2 What validation guarantees

| Item | Guarantee |
| --- | --- |
| IDs and references | Unique, bounded, every reference resolves; every block has exactly one exit; successors exist |
| Definitions and signatures | The function and import ID sets are disjoint; each definition/import owns a distinct symbol of matching kind and linkage; parameter register IDs are distinct and their ordered types match the signature; entry resolves to a block in the function |
| Data layout | `pointer_bytes` is 4 or 8; every pointer-sized initializer and source layout uses this width |
| `Set`, `Select` | Source and destination types are equal; the condition is `Bool` |
| `IntBinary` | Non-shifts require equal integer types for `lhs`, `rhs`, and `dst`; shifts require equal integer types for `lhs` and `dst`, and any integer type for `rhs` |
| `IntCompare` | Equal operand types; integers allow all predicates; `Bool` and equal-signature `FunctionPointer` operands allow only `Equal`/`NotEqual`; `dst` is `Bool` |
| `PointerCompare` | Data pointers; `dst` is `Bool` |
| Float operations | Equal float types; compare `dst` is `Bool` |
| `Convert` | Legal pairs only. `IntegerWrapping`, `IntegerChecked`: integer to integer. `IntegerToFloat`: integer to float. `FloatToIntegerChecked`: float to integer. `FloatWidth`: F32 to F64 or back. `BoolToInteger`: Bool to integer. `PointerToInteger`: Pointer to U64. `IntegerToPointer`: U64 to Pointer, and needs `NativeAddress`. `Bitcast`: equal widths, between integer and float only |
| `Address` | Data base gives `Pointer`; a function symbol gives its `FunctionPointer`, offset statically 0; the offset is an integer |
| `Load`, `Store` | Address is `Pointer`; value is a scalar; alignment is a power of two |
| `Call`, `CallNever` | Signature and arity match; an indirect callee is FunctionPointer of that signature; `Never` callees appear only in `CallNever`; a present Call destination matches the return type and a void Call has none |
| `Branch` | The condition has type `Bool` |
| `Switch` | Integer selector; cases unique and of the selector's type |
| `Return` | Matches the signature; absent from `Never` functions |
| Constants | `Integer` bits fit the type's width |
| Symbols | `ExternalDefinition` and `ExternalImport` symbols have an external name; external names are unique and match `[A-Za-z_][A-Za-z0-9_]*` |
| `trap_handler` | If present, an `Import` of type `(U32) -> Never` |
| Globals | Size above 0; symbol kind `Data`, defined here; alignment a power of two; parts add up to exactly `size`; `Address` parts occupy `data_layout.pointer_bytes` bytes and match the referenced symbol kind; function addresses have the matching signature and zero addend |
| Exports | Each export names a defined function/global and its own ExternalDefinition symbol; no definition or symbol is bound twice |
| Stack objects | Size above 0; alignment a power of two |
| Registers | Definitely initialized before every use (1.4) |

Trap codes, as program results: `IntegerOverflow` 1, `DivisionByZero` 2, `InvalidShift` 3, `InvalidConversion` 4 (also failed checked integer casts), `InvalidValue` 5, `Explicit(n)` is `n`, and validation requires `n >= 65536`.

### 1.3 Uses and definitions

One exhaustive visitor is shared by initialization and liveness. Reads retain order and multiplicity; dataflow turns them into sets. Constants, symbols, and block IDs are not register reads.

~~~text
regs(Register(r)) = [r]
regs(Constant(_)) = []
callee_regs(Function(_)) = []
callee_regs(Register(r)) = [r]
base_regs(AddressBase.Register(r)) = [r]
base_regs(StackObject(_) | Symbol(_)) = []

uses(item):
    match item:
        Template(t): return [r for Read(Register(r), _) in t.steps]
        Set(_, value) | FloatNegate(_, value) | Convert(_, _, value):
            return regs(value)
        IntBinary(_, _, a, b) | FloatBinary(_, _, a, b) |
        IntCompare(_, _, a, b) | FloatCompare(_, _, a, b) |
        PointerCompare(_, _, a, b):
            return regs(a) + regs(b)
        Select(_, c, yes, no): return regs(c) + regs(yes) + regs(no)
        Address(_, base, offset): return base_regs(base) + regs(offset)
        Load(_, address, _) | AtomicLoad(_, address, _): return regs(address)
        Store(address, value, _) | AtomicStore(address, value, _):
            return regs(address) + regs(value)
        AtomicRmw(_, _, address, value, _): return regs(address) + regs(value)
        CompareExchange(_, _, address, expected, desired, _, _):
            return regs(address) + regs(expected) + regs(desired)
        Call(_, callee, arguments) | CallNever(callee, arguments):
            return callee_regs(callee) + concatenate(regs(v) for v in arguments)
        Branch(condition, _, _): return regs(condition)
        Switch(value, _, _): return regs(value)
        Return(Some(value)): return regs(value)
        Return(None) | Jump(_) | Trap(_) | Fence(_): return []

defs(item):
    match item:
        Template(t): return [r for Commit(r, _) in t.steps]
        Set(dst, _) | Select(dst, _, _, _) |
        IntBinary(dst, _, _, _) | FloatBinary(dst, _, _, _) |
        FloatNegate(dst, _) | IntCompare(dst, _, _, _) |
        PointerCompare(dst, _, _, _) | FloatCompare(dst, _, _, _) |
        Convert(dst, _, _) | Address(dst, _, _) |
        Load(dst, _, _) | AtomicLoad(dst, _, _):
            return [dst]
        Call(Some(dst), _, _): return [dst]
        AtomicRmw(old, _, _, _, _): return [old]
        CompareExchange(old, succeeded, _, _, _, _, _): return [old, succeeded]
        Store(_, _, _) | AtomicStore(_, _, _) | Fence(_) |
        Call(None, _, _) | Jump(_) | Branch(_, _, _) |
        Switch(_, _, _) | Return(_) | CallNever(_, _) | Trap(_):
            return []
~~~

InstructionRecord is unwrapped before visiting. Atomic payload validation additionally requires the v0.7 width, alignment, and memory-order matrix. That matrix is an external dependency and is not reproduced in this reference. Complete atomic validation therefore requires the authoritative contract even though this native profile rejects atomic lowering.

### 1.4 Definite initialization

~~~text
check_definite_initialization(function):
    blocks = reachable_blocks(function)
    for b in blocks: IN[b] = OUT[b] = all_registers(function)
    repeat until nothing changes:
        for b in blocks:
            incoming = [OUT[p] for p in reachable_predecessors(b)]
            if b == function.entry: incoming.push(set(function.parameters))
            IN[b]  = intersection(incoming)
            OUT[b] = IN[b] | all_defs(b)
    for b in blocks:
        initialized = IN[b]
        for item in instructions_then_exit(b):
            require set(uses(item)) <= initialized else fail UninitializedRegister
            initialized |= set(defs(item))
~~~

The entry block keeps its synthetic predecessor even when a back edge reaches it. A trapping instruction defines its outputs only on the normal path.

Why not SSA: text backends want variables, the native backend needs liveness rather than SSA, and mutable registers need no phi elimination. The cost is this one forward analysis and the frontend's duty to snapshot operands it could later overwrite.

## 2. Target facts: MacArm64

### 2.1 Targets

| Target | Here | Object format | Notes |
| --- | --- | --- | --- |
| MacArm64 | Core, this section | Mach-O | The Apple arm64 ABI |
| LinuxArm64 | Delta, Appendix A.1 | ELF | Same registers and templates |
| LinuxX64 | Delta, Appendix A.2 | ELF | Different ISA, same design |
| BrowserWasm32 | Not a native target | Wasm | C route only |

~~~text
enum Target { MacArm64, LinuxArm64, LinuxX64, BrowserWasm32 }
~~~

Baselines: ARMv8.0-A with no extensions (no LSE); x86-64 with SSE2 and CMOV. A request for anything else is `UnsupportedTarget`.

### 2.2 Registers

| Role | Integer | Float |
| --- | --- | --- |
| Homes (callee-saved) | x19-x28 | d8-d15 |
| Template scratch | x9-x12 | d16, d17 |
| Expansion temporary (float constants) | x16 | |
| Arguments and results | x0-x7, result x0 | d0-d7, result d0 |
| Reserved | sp, x29 (frame record), x30 (link), x18 (platform), xzr | |
| Unused | x8, x13-x15, x17 | d18-d31 |

Integer registers are written as `w` for types of 32 bits or fewer and `x` for 64-bit types. Float registers are written as `s` for F32 and `d` for F64.

### 2.3 Canonical form

Every value in a home is canonical, and so is every argument and result this backend passes:

- `Bool`: 0 or 1.
- `I8`, `I16`, `I32`: sign-extended to 32 bits. `U8`, `U16`, `U32`: zero-extended to 32 bits. For all six, bits 63:32 are zero.
- `I64`, `U64`, `Pointer`, `FunctionPointer`: all 64 bits. `F32`, `F64`: IEEE bits.

Writes establish it and reads assume it. `I8(-1)` is `0x00000000_FFFFFFFF`.

Why: every write to a `w` register clears bits 63:32, and 32-bit compare, divide and convert are exact on canonical narrow values. What it costs, each handled by one rule:

- A narrow result can leave canonical form, so every Commit of `Bool`, 8-bit or 16-bit type re-extends first (4.5).
- Right shifts of narrow values re-extend by the shift's kind, not the type's. `I8(-1)` shifted right logically by 1 is 127, but `lsr` on `0xFFFFFFFF` followed by re-extension gives -1.
- Widening a signed value of 32 bits or fewer to 64 bits needs `sxtw`.

### 2.4 Calling convention

| | MacArm64 | LinuxArm64 |
| --- | --- | --- |
| Integer arguments | x0-x7 | x0-x7 |
| Float arguments | d0-d7, counted separately from integers | Same |
| Results | x0 or d0 | Same |
| Narrow arguments | Caller extends to 32 bits | Bits above the type are unspecified |
| Stack arguments | Natural size and alignment, packed | One 8-byte slot each |
| Preserved by the callee | x19-x28, x29, sp, low 64 bits of v8-v15 | Same |
| Stack pointer | 16-byte aligned at all times | Same |
| x29 | Must always address a valid frame record | Always set here anyway |
| Variadic calls | All variadic arguments on the stack | Different rules: not supported here |

~~~text
enum ArgLocation { Reg(PhysReg), Stack { offset: U32, size: U32 } }
struct CallPlan  { params: List<ArgLocation>, result: Option<PhysReg>, stack_bytes: U32 }

int_args(MacArm64 | LinuxArm64)   = [x0..x7]     int_args(LinuxX64)   = [rdi, rsi, rdx, rcx, r8, r9]
float_args(MacArm64 | LinuxArm64) = [d0..d7]     float_args(LinuxX64) = [xmm0..xmm7]
int_result(MacArm64 | LinuxArm64) = x0          int_result(LinuxX64) = rax
float_result(MacArm64 | LinuxArm64) = d0       float_result(LinuxX64) = xmm0
slot(MacArm64, type) = size_of(type)             slot(LinuxArm64 | LinuxX64, type) = 8

classify(signature, target) -> CallPlan:
    require signature.calling_convention is PlatformDefault or Exact(abi of target)
        else fail UnsupportedFeature
    ints = int_args(target); floats = float_args(target)
    next_int = 0; next_float = 0; stack = 0; params = []
    for type in signature.parameters:
        if is_float(type) and next_float < length(floats):
            params.push(Reg(floats[next_float])); next_float += 1
        else if not is_float(type) and next_int < length(ints):
            params.push(Reg(ints[next_int])); next_int += 1
        else:
            size = slot(target, type)
            stack = checked_align_up(stack, size)
            params.push(Stack { offset: stack, size: size })
            stack = checked_add(stack, size)
    require stack <= 4064 else fail ResourceLimit     // keeps [x29, #16 + offset] encodable
    match signature.result:
        Never | Returns(None): result = none
        Returns(Some(type)):
            if is_float(type): result = float_result(target)
            else: result = int_result(target)
    return CallPlan { params, result, stack_bytes: checked_align_up(stack, 16) }
~~~

pointer_bytes(MacArm64 | LinuxArm64 | LinuxX64) = 8; pointer_bytes(BrowserWasm32) = 4. Use this lookup for layout and pointer conversions.

~~~text
check_data_layout(ir, target):
    require ir.data_layout.pointer_bytes == pointer_bytes(target)
        else fail UnsupportedFeature("module layout does not match target")
~~~

Source layout uses the builder's DataLayout. Both native lowering and the C route check compatibility with the selected target. Rebuilding source layout is required to move a module between 32-bit and 64-bit pointer targets.

The abi of a target is `AppleArm64`, `Aapcs64Linux`, `SysVAMD64`, or `EmscriptenWasm32`, respectively.

All signatures in this profile have fixed arity. A variadic foreign function requires a fixed-arity adapter; its variadic calling sequence cannot be represented by the current Signature record. The ABI table's variadic row describes the platform difference.

One behaviour satisfies both ABIs: pass canonical values (that is Apple's caller-extension rule), and re-normalize every incoming parameter and every call result; validate the low byte of Bool as 0 or 1 (Linux promises nothing above the type's width). Commit does the second (4.5).

## 3. `.lower(target)`: one template per instruction

### 3.1 Records

~~~text
enum PhysReg {
    X(0..30), D(0..31), Sp, Zero,
    RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15,
    XMM(0..15)
}    // bounded ranges abbreviate closed enums
enum View      { B8, B16, W, X, S, D }                // 32-bit, 64-bit integer; F32, F64
enum Condition { Eq, Ne, Cs, Cc, Mi, Pl, Vs, Vc, Hi, Ls, Ge, Lt, Gt, Le }   // Hs = Cs, Lo = Cc
enum LabelId   { Block(BlockId), Trap(TrapCode), Local(U32) }   // Local: numbered per function
enum Operand {
    Reg(PhysReg, View), Imm(I64), ShiftedImm { value: U16, shift: U8 },
    Mem { base: PhysReg, offset: I64 }, MemPre { base: PhysReg, offset: I64 },
    MemPost { base: PhysReg, offset: I64 }, Cond(Condition), Label(LabelId),
    FrameObject(StackObjectId), TrapStub(TrapCode),             // resolved by .alloc()
    Page(SymbolId), PageOffset(SymbolId), GotPage(SymbolId),
    GotMem { base: PhysReg, symbol: SymbolId },                 // [base, GOT page offset of s]
    CallTarget(FunctionId)
}
enum Opcode { A64(A64Opcode), X64(X64Opcode) }
struct MachineInstruction {
    opcode: Opcode, operands: List<Operand>,
    width: Option<Width>, condition: Option<X64Condition>
}
enum Step {
    Read   { value: Value, into: PhysReg },      // view taken from the value's type
    Emit   (MachineInstruction),                 // every operand carries its own view
    Label  (LabelId),
    Commit  { dst: RegisterId, from: PhysReg },   // view taken from dst's type
    Return                                       // expands to the epilogue and ret
}
struct Template {
    steps: List<Step>, scratch: Set<PhysReg>,
    clobbers: RegisterUnitSet, private_slots: List<StackSlot>
}     // every Read comes before every Commit
struct MirBlock    { id: BlockId, templates: List<Template>, successors: List<BlockId> }
struct MirFunction { ir: Function, param_locations: List<ArgLocation>, blocks: List<MirBlock>,
                     outgoing_bytes: U32, traps: Set<TrapCode> }
struct Mir         { target: Target, module: Ir, functions: List<MirFunction> }
~~~

The complete closed opcode enums are in Appendix G. Width and condition fields are explicit; descriptors reject missing or inapplicable fields.
- Operands follow each ISA writer’s declared order: ARM native order and x86 AT&T order. Each opcode descriptor owns mixed-width, fixed-operand, and unary forms; there is no global reversal.
- Explicit views represent mixed forms such as sxtw x9, w9 and fcvtzs w9, d16.

### 3.2 The selector

~~~text
lower(ir, target) -> Mir:
    require target in {MacArm64, LinuxArm64, LinuxX64} else fail UnsupportedTarget
    check_data_layout(ir, target)
    check_names(ir, target)                                  // A.1: register-like names
    functions = []
    for f in ir.functions:
        m = MirFunction {
            ir:f, param_locations:classify(signature(f), target).params,
            blocks:[], outgoing_bytes:0, traps:{}
        }
        for b in f.blocks, entry first, then by ascending id:
            templates = [select(i, f, m) for i in b.instructions] + [select_exit(b.exit, f, m)]
            m.blocks.push(MirBlock(b.id, templates, successors(b.exit)))
        derive_expansion_requirements(m)  // includes Bool guards and float-constant scratch
        verify_template_plans(m, target)
        functions.push(m)
    if any(m.traps is not empty for m in functions) and ir.trap_handler is none:
        fail UnsupportedFeature("module can trap but declares no trap handler")
    if any(m.traps is not empty for m in functions):
        classify(signature(ir.trap_handler), target)  // validate handler ABI too
    return Mir(target, ir, functions)

select(instruction, f, m) -> Template:
    match instruction:                       // exhaustive, no default arm
        each non-atomic variant: select its exact type/mode row in 3.3
        AtomicLoad, AtomicStore, AtomicRmw, CompareExchange, Fence:
            fail UnsupportedFeature
~~~

Template rules:

- Every IR input goes through a Read, constants included. Templates never turn an IR value into an immediate.
- Templates touch only declared scratch, SP, and their own ABI argument/result registers. Constant expansion additionally declares x16. Derive these clobbers before liveness; no new helper call or scratch use may appear later.
- `trap(c)` in a template is the operand `TrapStub(c)`, and it adds `c` to `m.traps`.
- `L(ok)` is a fresh `Local` label; `.lower` numbers them per function, so they are unique.
- Shorthand: `R9` is `w9` for types of 32 bits or fewer and `x9` for 64-bit types (same for `R10`, `R11`). `F16` is `s16` for F32 and `d16` for F64 (same for `F17`).

### 3.3 Templates

Unless a row says otherwise: integer inputs are read `lhs -> x9`, `rhs -> x10`; float inputs `lhs -> d16`, `rhs -> d17`; the result is written from x9 or d16. The type in a row is the operation's type.

**Copy**

| IR | ARM64 |
| --- | --- |
| `Set d, v` | Read `v -> x9` (floats: `d16`); write. No instruction in between |

**Integer arithmetic**

| IR | ARM64 |
| --- | --- |
| `Add`, `Subtract`, `Multiply` Wrapping; `And`, `Or`, `Xor` | `add`, `sub`, `mul`, `and`, `orr` or `eor` `R9, R9, R10` |
| `Add`/`Subtract` Checked, I32/I64 | `adds`/`subs R9, R9, R10`; `b.vs trap(1)` |
| `Add` Checked, U32/U64 | `adds R9, R9, R10`; `b.cs trap(1)` |
| `Subtract` Checked, U32/U64 | `subs R9, R9, R10`; `b.cc trap(1)`. On ARM64, carry clear means borrow |
| `Add`/`Subtract`/`Multiply` Checked, 8/16-bit | `add`/`sub`/`mul w9, w9, w10` (exact in 32 bits); `ext w11, w9`; `cmp w11, w9`; `b.ne trap(1)`. `ext` is `sxtb`, `sxth`, `uxtb` or `uxth` by type |
| `Multiply` Checked, I64 | `mul x11, x9, x10`; `smulh x12, x9, x10`; `asr x9, x11, #63`; `cmp x12, x9`; `b.ne trap(1)`; write from x11 |
| `Multiply` Checked, U64 | `mul x11, x9, x10`; `umulh x12, x9, x10`; `cbnz x12, trap(1)`; write from x11 |
| `Multiply` Checked, I32 | `sxtw x9, w9`; `sxtw x10, w10`; `mul x9, x9, x10`; `sxtw x10, w9`; `cmp x10, x9`; `b.ne trap(1)` |
| `Multiply` Checked, U32 | `mul x9, x9, x10`; `lsr x10, x9, #32`; `cbnz x10, trap(1)` |
| `Divide`, unsigned | `cbz R10, trap(2)`; `udiv R9, R9, R10` |
| `Divide`, signed | `cbz R10, trap(2)`; read MIN(type) -> x11; read -1 -> R12; `cmp R10, R12`; `b.ne L(ok)`; `cmp R9, R11`; `b.eq trap(1)`; `L(ok):` `sdiv R9, R9, R10` |
| `Remainder` | `cbz R10, trap(2)`; `sdiv` or `udiv R11, R9, R10`; `msub R9, R11, R10, R9`. No MIN/-1 case: SDIV returns MIN there and `msub` then gives the required 0 |
| Shifts | `cmp x10, #width`; `b.hs trap(3)`. Then `ShiftRightLogical` on I8/I16: `uxtb`/`uxth w9, w9`; `ShiftRightArithmetic` on U8/U16: `sxtb`/`sxth w9, w9`. Then `lsl`, `lsr` or `asr R9, R9, R10` |

The shift check reads the count's `x` view. A canonical negative count of any type is at least 2^31 there, so one unsigned compare rejects negative and oversized counts alike.

**Compare and select**

| IR | ARM64 |
| --- | --- |
| `IntCompare` | `cmp R9, R10`; `cset w9, c`. Signed: `eq ne lt le gt ge`. Unsigned, `Bool`, `FunctionPointer`: `eq ne lo ls hi hs` |
| `PointerCompare` | As unsigned `IntCompare` on x registers |
| `Select` | Read `condition -> x9`, `yes -> x10`, `no -> x11`; `cmp w9, #0`; `b.ne L(chosen)`; `mov R10, R11`; `L(chosen):`; write from x10. Floats: `yes -> d16`, `no -> d17`; `b.ne L(chosen)`; `fmov F16, F17`; `L(chosen):` |

**Floats**

| IR | ARM64 |
| --- | --- |
| `FloatBinary` | `fadd`, `fsub`, `fmul` or `fdiv F16, F16, F17` |
| `FloatNegate` | `fneg F16, F16` |
| `FloatCompare` | `fcmp F16, F17`; `cset w9, c` with Equal `eq`, NotEqual `ne`, Less `mi`, LessEqual `ls`, Greater `gt`, GreaterEqual `ge`, Unordered `vs`. Using `lt` or `le` would be true for NaN |

**Conversions** (`S` source type, `T` destination type)

| IR | ARM64 |
| --- | --- |
| `IntegerWrapping` | Read `-> x9`; `sxtw x9, w9` if S is signed and 32 bits or fewer; write (Commit truncates and normalizes) |
| `IntegerChecked` | As wrapping, plus the range check below before the write |
| `BoolToInteger`, `PointerToInteger`, `IntegerToPointer` | Copy |
| `IntegerToFloat` | `scvtf` (signed S) or `ucvtf F16, R9` |
| `FloatToIntegerChecked` | The bounds check below, then `fcvtzs` (signed T) or `fcvtzu R9, F16` |
| `FloatWidth` | `fcvt d16, s16` or `fcvt s16, d16` |
| `Bitcast` | Integer to float `fmov F16, R9`; float to integer `fmov R9, F16`; integer-to-integer uses IntegerWrapping, not Bitcast |

- Integer range check. Let `v` be the source widened to 64 bits, `lo = max(min S, min T)` and `hi = min(max S, max T)`. Bounds are read into x10 as 64-bit constants, then `cmp x9, x10`. Signed S: if `lo > min S`, `b.lt trap(4)`; if `hi < max S`, `b.gt trap(4)`. Unsigned S: if `hi < max S`, `b.hi trap(4)`. A check that cannot fail is omitted.
- Float bounds check. The conversion is valid exactly when `lo < x < hi`, with `lo = min T - 1` and `hi = max T + 1`. `hi` is a power of two, so it is exact in F32 and F64. If `lo` is not exactly representable in S, test `min T <= x` instead: no value of S lies between. Each test reads the bound into d17, does `fcmp F16, F17`, and traps with code 4 on `b.le` (strict `lo`), `b.lt` (`min T`) or `b.pl` (`hi`). All three branches are taken for NaN. After them, `fcvtzs`/`fcvtzu` cannot overflow.

**Memory and addresses**

| IR | ARM64 |
| --- | --- |
| `Load` | Read `address -> x9`; load into `R10`/`F16` from `[x9]` with `ldrsb` (I8), `ldrb` (U8, Bool), `ldrsh` (I16), `ldrh` (U16), `ldr w` (32-bit), `ldr x` (64-bit, pointers), `ldr s`/`d` (floats). Bool: `cmp w10, #1`; `b.hi trap(5)`. Commit from x10 or d16 |
| `Store` | Read `address -> x9`, `value -> x10` or `d16`; `strb`, `strh`, `str w`, `str x`, `str s` or `str d` to `[x9]` |
| `Address`, `StackObject(o)` | Read offset `-> x10`, widened; `add x9, sp, #frame(o)`; `add x9, x9, x10` |
| `Address`, `Register(p)` | Read `p -> x9`, offset `-> x10`, widened; `add x9, x9, x10` |
| `Address`, `Symbol(s)` | Defined: `adrp x9, Page(s)`; `add x9, x9, PageOffset(s)`. Imported: `adrp x9, GotPage(s)`; `ldr x9, GotMem(x9, s)`. Data symbols then add the offset as above; function symbols have offset 0 |

**Offset check:** U64 offsets above INT64_MAX branch to trap(4) before addition. Then "widened" means `sxtw x10, w10` when the offset type is signed and 32 bits or fewer, and nothing otherwise. `Volatile` uses the same single load or store; nothing here merges or removes accesses. Ordinary alignment-1 accesses are supported. Volatile is restricted to naturally aligned supported integer/pointer types. A violated declared alignment is invalid execution, not a promised program trap.

**Calls**

~~~text
call template (Call or CallNever):
    plan = classify(signature(callee), target)
    m.outgoing_bytes = max(m.outgoing_bytes, plan.stack_bytes)
    for each (arg, Stack { offset, size }):  integer: read arg -> x9; strb/strh/str w9/str x9 by size
                                             float:   read arg -> d16; str s16 or str d16
                                             both to [sp, #offset]
    for each (arg, Reg(r)):                  read arg -> r
    callee Function(f): bl CallTarget(f)
    callee Register(p): read p -> x9; blr x9
    Call with dst:  write dst from x0 or d0          // Commit normalizes the result
    CallNever:      brk #0
~~~

Order matters: stack arguments first (they use x9 and d16), then register arguments, then an indirect callee into x9, which is not an argument register. Every source is a home or a constant, never an argument register, so plain sequential moves are correct.

**Exits**

| Exit | ARM64 |
| --- | --- |
| `Jump b` | `b L(b)` |
| `Branch c, yes, no` | Read `c -> x9`; `cbnz w9, L(yes)`; `b L(no)` |
| `Switch v, cases, default` | Read `v -> x9`; per case: read `k -> x10`, `cmp R9, R10`, `b.eq L(target)`; then `b L(default)` |
| `Return v` | Read `v -> x0` or `d0`; Return step |
| `CallNever` | The call template |
| `Trap c` | `b trap(c)` |

### 3.4 Template verification

Each fixed PhysReg in a Step specializes a WorkValue constraint from the contract. Descriptors supply its register-unit aliases, fixed/tied operands, read/write timing, flags, and legal views.

~~~text
verify_template_plans(function, target):
    for template in function.templates:
        require all scratch and call clobbers are declared
        require every input is captured before any destination commit
        walk every local path:
            require instruction forms match target descriptors
            require overlapping live work values never share register units
            require flags reach consumers without an intervening clobber
            require no work/flags survive a template boundary
            require normal paths commit declared outputs
            require trap paths commit no output
            require every potentially trapping output check precedes the first destination write
~~~

A commit may trap during Bool boundary validation; declare that dependency during selection. Call arguments, indirect targets, Select inputs, and all CAS inputs must be captured before any aliased destination is committed. A multi-output template validates all results before writing its first destination. Never borrow a home as scratch.

## 4. `.alloc()`: homes, frame, code

~~~text
Mir.alloc():
    items = []; plans = []
    for m in self.functions:
        live = solve_liveness(m)
        graph = build_graph(m, live)
        homes = color_each_class(graph, target_home_pools(self.target))
        frame = plan_frame(m, homes, live)
        physical = expand(m, homes, frame)
        verify_frame_calls_and_physical_forms(physical, frame)
        items.extend(physical)
        plans.push(frame.proof_record)
    items.extend(emit_globals(self.module))
    items.push(ModuleEnd)
    return Asm(self.target, self.module, items, plans)  // private constructor

~~~

### 4.1 Liveness

Over templates, using the template's own uses and definitions:

~~~text
uses(t) = [r for each Read(Register(r), _) in t.steps]
defs(t) = [d for each Commit(d, _) in t.steps]

solve_liveness(m):
    for b in m.blocks:
        use[b] = {}; def[b] = {}
        for t in b.templates:
            use[b] |= set(uses(t)) - def[b]
            def[b] |= set(defs(t))
        live_in[b] = live_out[b] = {}
    repeat until nothing changes:
        for b in reverse(m.blocks):
            live_out[b] = union(live_in[s] for s in b.successors)
            live_in[b]  = use[b] | (live_out[b] - def[b])
    for b in m.blocks:
        live = live_out[b]
        for t in reverse(b.templates):
            after[t]  = live
            live      = set(uses(t)) | (live - set(defs(t)))
            before[t] = live
~~~

Every Read comes before every Commit, so `before = uses + (after - defs)` holds for a whole template.

### 4.2 Interference and homes

~~~text
build_graph(m, live):
    nodes = every register in a Read or a Commit, plus every parameter
    for t in all templates:
        clique(live.before[t]); clique(live.after[t]); clique(defs(t))
        for d in defs(t): for v in live.after[t]: if d != v: edge(d, v)
    clique(m.ir.parameters)                   // all written at entry
    // edges only join registers of the same class: integer or float

color(graph, pool):                           // once per class, deterministic
    remaining = copy(graph); stack = []
    while remaining is not empty:
        small = vertices of remaining with degree < size(pool)
        if small: v = min(small, by (degree, id))
        else:     v = min(remaining, by (cost(v) / (degree(v) + 1), id))   // exact fractions
        stack.push(v); remaining.remove(v)
    while stack is not empty:
        v = stack.pop()
        free = registers of pool not used by an already colored neighbor
        home[v] = Register(free[0]) if free else Spill(v)
~~~

- Pools: x19-x28 and d8-d15, in that order. `cost(v)` is the number of Reads and Commits of v, plus 1 for a parameter.
- A dead definition still interferes with everything live after it, so writing it cannot clobber a live value.
- A dying input may share a home with the output: every Read happens before every Commit.
- A spilled register gets a slot and nothing is retried. Reads and Commits reach the slot through scratch, so spilling never needs another allocated home.
- No live-range splitting, no coalescing, no edge copies. Changing that needs new algorithms and tests, not a tweak here.

### 4.3 Frame

~~~text
plan_frame(m, homes, live):
    cursor = m.outgoing_bytes                       // [sp, sp + outgoing): stack arguments
    for o in m.ir.objects by id:
        require o.alignment <= 16 else fail UnsupportedFeature
        cursor = checked_align_up(cursor, o.alignment)
        offset[o] = cursor; cursor = checked_add(cursor, o.size)
    for each spilled v by id:
        cursor = checked_align_up(cursor, alignment_of(type(v)))
        offset[v] = cursor; cursor = checked_add(cursor, size_of(type(v)))
    for each template-private slot by stable ID:
        reserve using checked alignment/addition
    for each register home live across a call that the target may clobber:
        reserve a typed CallSave slot using checked alignment/addition
    for each used callee-preserved home in target register order:
        cursor = checked_align_up(cursor, 8); save[h] = cursor; cursor = checked_add(cursor, 8)
    size = checked_align_up(cursor, 16)
    require size <= 4080 else fail ResourceLimit
    return frame containing size, offsets, saves, call saves and proof record
~~~

~~~text
x29 + 16 ...   incoming stack arguments
x29 + 8        saved x30
x29            saved x29: the frame record, x29 always points here
sp + size - 1  .. down to sp + outgoing: saved homes, spill slots, stack objects
sp             outgoing stack arguments
~~~

Why 4080 bytes: `sub sp, sp, #size` takes a 12-bit immediate, sp stays 16-aligned, and every slot offset then fits the scaled 12-bit offset of `ldr`/`str`. Larger frames need a separately specified expansion and stack-probing policy. That is a later step, not a silent truncation.

### 4.4 Prologue, entry, epilogue

~~~text
prologue:                                  epilogue (expands each Return step):
    stp x29, x30, [sp, #-16]!                  ldr h, [sp, #save[h]]   for each saved home
    mov x29, sp                                mov sp, x29
    sub sp, sp, #size       if size > 0        ldp x29, x30, [sp], #16
    str h, [sp, #save[h]]   for each           ret
~~~

- Entry: after the prologue, each parameter moves into its home. A register location is a Commit from that register. A stack location loads from `[x29, #16 + offset]` with the type's extending load into x9 or d16, then Commits.
- Return reads its value into x0 or d0 before the epilogue restores the homes. The order matters: the value may live in a home that is about to be restored.

### 4.5 Expansion

~~~text
expand(m, homes, frame) -> List<AsmItem>:
    items = [Section(Text), Align(4), Begin(symbol(m))] + prologue(frame) + entry moves
    for b in m.blocks:
        items += Label(block_label(m, b))
        for t in b.templates, for step in t.steps:
            Read(v, r)   -> read(v, r)
            Emit(i)      -> i, with FrameObject(o) -> Imm(offset[o]) and TrapStub(c) -> trap_label(m, c)
            Label(l)     -> Label(l)
            Commit(d, r)  -> commit_home(d, r)
            Return       -> epilogue(frame)
    for c in sorted(m.traps):
        items += Label(trap_label(m, c)) + materialize(code(c), w0)
        items += [bl CallTarget(trap_handler), brk #1]
    items += End(symbol(m))

read(value, r):
    Constant c        -> materialize(canonical bits of c, r)
    home Register(h)  -> mov r, h         (fmov for floats; view by type)
    home Spill(v)     -> typed_load r, [sp, #offset[v]]; normalize by type(v)

commit_home(dst, r):
    Bool: uxtb; cmp with 1; b.hi trap(InvalidValue)
    U8: uxtb; I8: sxtb; U16: uxth; I16: sxth      (in place, on r's w view)
    home Register(h)  -> mov h, r         (fmov for floats)
    home Spill(v)     -> typed_store r, [sp, #offset[v]] at logical width

materialize(bits, r):
    integer: movz r, #bits[15:0], then movk r, #chunk, lsl #16k for each other nonzero chunk
             (two chunks in the w view, four in the x view)
    float:   materialize the bits into x16 (w16 for F32), then fmov r, x16
~~~

typed_load selects LDRB/LDRH/LDR W/LDR X or scalar float LDR; signed byte/halfword reloads use LDRSB/LDRSH to W. typed_store selects STRB/STRH/STR W/STR X or scalar float STR. On x86 the equivalent MOVSX/MOVZX and width-specific MOVs apply.

- Spill slots use the logical value size and natural alignment. Store only those bytes; reload with the proper sign/zero extension to reconstruct the canonical container. A spill never becomes an addressable user object.
- The trap stub runs inside the function's frame, so sp is aligned and x29 is valid when it calls the handler. The `brk` is defensive: the handler never returns.

### 4.6 Check

Before an `Asm` exists, every instruction is checked against its encoding: register classes and views, immediates (`add`/`sub` 0-4095, `movz`/`movk` 16 bits, shifts below the width, `brk` 16 bits), scaled load and store offsets, `stp`/`ldp` offsets in -512..504, and labels defined exactly once and only referenced if defined. An invalid selected physical form is InvalidInstructionForm; a configured size/feature limit is an explicit resource or unsupported-feature diagnostic.

Two limits are resource limits, not bugs, and fail with `ResourceLimit` before anything is written:

- A function's code is at most 1 MiB. `b.cond`, `cbz` and `cbnz` reach only +/-1 MiB, and trap stubs sit after the last block. Count emitted instruction bytes, then check each actual branch displacement, including its exact endpoint.
- Stack arguments are at most 4064 bytes (`classify`), so every `[x29, #16 + offset]` and `[sp, #offset]` is encodable.

Retain each frame's slot ranges, preserved-register saves, call alignment/argument layout, and prologue/return item ranges. Verify actual instructions against these obligations. The platform assembler is an additional check, not a substitute for frame/template verification.

## 5. `.write(sink)`: text and toolchain

### 5.1 Items

~~~text
enum AsmSection { Text, ReadOnlyData, Data }
enum AsmItem {
    Section(AsmSection), Align { bytes: U32 }, Begin(SymbolId), End(SymbolId), Label(LabelId),
    Instruction(MachineInstruction), Bytes(List<U8>), Zero(U64),
    Address64 { symbol: SymbolId, addend: I64 },
    Comment(String),                  // annotation mode only
    ModuleEnd                         // appended once, after the last global
}
enum SlotPurpose { UserObject, Spill, CallSave, TemplateTemporary, SavedRegister }
struct StackSlot {
    id: StackSlotId, size: U64, alignment: U32, offset: I64,
    type: Option<ScalarType>, purpose: SlotPurpose
}
distinct StackSlotId, RecipeId, TestId: U32
struct ItemRange { begin: U32, end_exclusive: U32 }
struct CallSitePlan {
    item: U32, signature: SignatureId, locations: CallPlan,
    live_saved_homes: List<StackSlotId>
}
struct FramePlan {
    function: FunctionId, frame_bytes: U64, slots: List<StackSlot>,
    calls: List<CallSitePlan>, prologue: ItemRange, returns: List<ItemRange>
}
struct Asm {
    target: Target, module: Ir, items: List<AsmItem>, plans: List<FramePlan>
}   // built only by .alloc()
~~~

`.alloc()` emits every function (4.5), then every global, then one `ModuleEnd`. In annotation mode a `Comment` with the template's IR precedes each template. Each global becomes `Section`, `Align(its alignment in bytes)`, `Begin`, its parts in order (`Bytes`, `Zero`, `Address64`), `End`. An immutable global with no `Address` part goes to `ReadOnlyData`; everything else goes to `Data`, because a pointer in read-only data needs a relocation the loader would have to write.

### 5.2 The sink operation

~~~text
enum WriteError { IoFailure, CapacityExceeded }
interface TextSink {
    write_text(text: String) -> Result<Unit, WriteError>
}

Asm.write(sink):
    for item in self.items:
        match item:
            Section(kind): write_section(kind, self.target, sink)?
            Align(bytes): write_alignment(log2(bytes), sink)?
            Begin(symbol): write_symbol_begin(symbol, self.target, sink)?
            End(symbol): write_symbol_end(symbol, self.target, sink)?
            Label(label): write_label(label, self.target, sink)?
            Instruction(instruction):
                descriptor_for(self.target, instruction).write(instruction, sink)?
            Bytes(bytes): write_bytes(bytes, sink)?
            Zero(size): write_zero_bytes(size, sink)?
            Address64(symbol, addend): write_address(symbol, addend, sink)?
            Comment(text): write_escaped_single_line_comment(text, sink)?
            ModuleEnd: write_module_footer(self.target, sink)?
    return Ok(Unit)

buffer = StringSink()
asm.write(buffer)?
assembly_text = buffer.contents()

file = FileSink("module.s")
asm.write(file)?
file.close()?  // the caller owns and closes the sink
driver.assemble("module.s", tools)
~~~

write supports a string buffer, file, or bounded sink. Errors propagate immediately. It neither closes nor flushes caller-owned sinks; finalization errors belong to the caller. Partial output is possible on failure. For replacement-safe files, write a temporary file and rename only after successful close.

Only verified physical records reach this method. It performs no selection, register allocation, spill insertion, or instruction repair. Each descriptor formats its own operands; x86 records already use AT&T order.

### 5.3 Text per format


| Item | Mach-O (MacArm64) | ELF (LinuxArm64) |
| --- | --- | --- |
| `Section(Text)` | `.section __TEXT,__text,regular,pure_instructions` | `.text` |
| `Section(ReadOnlyData)` | `.section __TEXT,__const` | `.section .rodata` |
| `Section(Data)` | `.section __DATA,__data` | `.data` |
| `Align(n)` | `.p2align log2(n)` | `.p2align log2(n)` |
| `Begin(s)` | `.globl _name` if exported, then `_name:` | `.globl name` if exported, `.type name, %function` (or `%object`), `name:` |
| `End(s)` | Nothing | `.size name, .-name` |
| `Label(l)` | `Lname:` | `.Lname:` |
| `Bytes`, `Zero`, `Address64` | `.byte 1, 2`, `.space n`, `.quad _sym+8` | `.byte 1, 2`, `.space n`, `.quad sym+8` |
| `Page(s)`, `PageOffset(s)` | `_s@PAGE`, `_s@PAGEOFF` | `s`, `:lo12:s` |
| `GotPage(s)`, `GotMem(x9, s)` | `_s@GOTPAGE`, `[x9, _s@GOTPAGEOFF]` | `:got:s`, `[x9, :got_lo12:s]` |
| `ShiftedImm`, `MemPre`, `MemPost` | `#v, lsl #s`, `[sp, #-16]!`, `[sp], #16` | Same |
| `Comment(t)` | `// t` | `// t` |
| `ModuleEnd` | `.subsections_via_symbols` | `.section .note.GNU-stack,"",@progbits` |

Names:

- External names print as given. Mach-O adds one leading underscore, exactly once.
- Internal functions print as `fn.<function id>` and internal data as `sym.<symbol id>`. A dot cannot appear in a validated external name, so they never collide. They are real local symbols, which keeps `.subsections_via_symbols` safe.
- Labels: blocks `f<function>.b<block>`, trap stubs `f<function>.trap<code>`, template-local labels `f<function>.l<n>`, each behind the private prefix (`L` or `.L`).
- AArch64 instructions use native operand order. Comments are `//` on both formats.

### 5.4 Assemble and link

The driver runs tools with argument arrays, never a shell string built from names, and declares every input file.

- MacArm64: `clang -c -arch arm64 module.s -o module.o`; link with `clang` and the macOS SDK.
- LinuxArm64: `clang --target=aarch64-linux-gnu -c module.s -o module.o` (or the target's `as`); link with the target's `gcc` or `clang` and its sysroot.
- When a build includes C++ objects or libraries, use the configured target C++ link driver and the same target ABI as the Zen output. [Mixed-language build contract](#d1-c-and-c-translation-units)
- The trap handler and any helper are ordinary imports. The link must be given the object or library that defines them.
- A nonzero exit is `ExternalToolFailure`, carrying the tool's output.
- v1 builds executables. Defined symbols are addressed directly (`adrp`/`add`); a shared library would need GOT access for definitions that can be preempted.

## 6. Worked examples

Both examples use construction shorthand, not a second dump grammar. Canonical dumps keep the contract’s S-expression spelling, ordered IDs, and fixed-width bit patterns. Both examples start at Ir; frontend storage and SEMA are in Appendix C. The following listings trace one concrete lowering and allocation. The `//` comments come from the writer's annotation mode: one line per template, showing its IR.

### 6.1 `answer()`: a stack object through every step

Source intent: `x = 40; p = &x; *p = *p + 2 (wrapping); return x`.

**`Ir`.** The frontend chose a stack object for `x` because its address is taken.

~~~text
function f0 "answer" () -> I64, exported
object o0 { size: 8, alignment: 8 }
registers r0: Pointer, r1: I64, r2: I64, r3: I64
b0:
    r0 = Address(StackObject(o0), I64 0)
    Store([r0], I64 40)
    r1 = Load(I64, [r0])
    r2 = IntBinary(Add(Wrapping), r1, I64 2)
    Store([r0], r2)
    r3 = Load(I64, [r0])
    Return(r3)
~~~

**`.lower(MacArm64)`.** One template per instruction:

~~~text
t0  read 0 -> x10; add x9, sp, #frame(o0); add x9, x9, x10; write r0 <- x9
t1  read r0 -> x9; read 40 -> x10; str x10, [x9]
t2  read r0 -> x9; ldr x10, [x9]; write r1 <- x10
t3  read r1 -> x9; read 2 -> x10; add x9, x9, x10; write r2 <- x9
t4  read r0 -> x9; read r2 -> x10; str x10, [x9]
t5  read r0 -> x9; ldr x10, [x9]; write r3 <- x10
t6  read r3 -> x0; return
~~~

**`.alloc()`.**

| Template | Live before | Live after |
| --- | --- | --- |
| t0 | | r0 |
| t1 | r0 | r0 |
| t2 | r0 | r0, r1 |
| t3 | r0, r1 | r0, r2 |
| t4 | r0, r2 | r0 |
| t5 | r0 | r3 |
| t6 | r3 | |

- Edges: r0-r1 (t2) and r0-r2 (t3). r3 does not interfere with r0: r0 is read by t5 before r3 is written.
- Simplify order by (degree, id): r3, r1, r0, r2. Select pops r2 -> x19, r0 -> x20, r1 -> x19, r3 -> x19.
- Frame: o0 at sp+0, x19 saved at sp+8, x20 saved at sp+16, size 32. The object is not a spill slot.

**`.write(sink)`**, Mach-O. 31 instructions.

~~~asm
.section __TEXT,__text,regular,pure_instructions
.p2align 2
.globl _answer
_answer:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    sub sp, sp, #32
    str x19, [sp, #8]
    str x20, [sp, #16]
Lf0.b0:
    // r0 = address o0 + 0
    movz x10, #0
    add x9, sp, #0
    add x9, x9, x10
    mov x20, x9
    // store [r0], 40
    mov x9, x20
    movz x10, #40
    str x10, [x9]
    // r1 = load [r0]
    mov x9, x20
    ldr x10, [x9]
    mov x19, x10
    // r2 = add.wrap r1, 2
    mov x9, x19
    movz x10, #2
    add x9, x9, x10
    mov x19, x9
    // store [r0], r2
    mov x9, x20
    mov x10, x19
    str x10, [x9]
    // r3 = load [r0]
    mov x9, x20
    ldr x10, [x9]
    mov x19, x10
    // return r3
    mov x0, x19
    ldr x19, [sp, #8]
    ldr x20, [sp, #16]
    mov sp, x29
    ldp x29, x30, [sp], #16
    ret
.subsections_via_symbols
~~~

For LinuxArm64 only the directives and names change: `.text`, `.globl answer`, `.type answer, %function`, `answer:`, `.Lf0.b0:`, `.size answer, .-answer`, and the `.note.GNU-stack` footer.

### 6.2 `sum_to(n)`: a loop, checked arithmetic and a trap stub

Source intent is to initialize mutable `s` and `i` to zero, run `while(i < n, { i = i + 1; s = s + i; });` with checked adds, then return `s`.

~~~text
import f100 "eir_trap" (U32) -> Never;  module.trap_handler = f100
function f1 "sum_to" (r0: I32) -> I32, exported
registers r1: I32, r2: I32, r3: Bool
b0: r1 = Set(I32 0);  r2 = Set(I32 0);  Jump(b1)
b1: r3 = IntCompare(Less, r2, r0);  Branch(r3, b2, b3)
b2: r2 = IntBinary(Add(Checked), r2, I32 1)
    r1 = IntBinary(Add(Checked), r1, r2);  Jump(b1)
b3: Return(r1)
~~~

- r1 and r2 are assigned in b0 and again in b2. They are mutable registers with one home each, so the back edge needs no copies.
- All four registers are live together at the compare, so they get four homes: r0 -> x22, r1 -> x21, r2 -> x20, r3 -> x19.
- Both checked adds branch to the code-1 stub; the uniform Bool commit declares the code-5 stub.

~~~asm
.section __TEXT,__text,regular,pure_instructions
.p2align 2
.globl _sum_to
_sum_to:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    sub sp, sp, #32
    str x19, [sp]
    str x20, [sp, #8]
    str x21, [sp, #16]
    str x22, [sp, #24]
    // parameter r0
    mov w22, w0
Lf1.b0:
    // r1 = 0
    movz w9, #0
    mov w21, w9
    // r2 = 0
    movz w9, #0
    mov w20, w9
    // jump b1
    b Lf1.b1
Lf1.b1:
    // r3 = icmp.lt r2, r0
    mov w9, w20
    mov w10, w22
    cmp w9, w10
    cset w9, lt
    uxtb w9, w9
    cmp w9, #1
    b.hi Lf1.trap5
    mov w19, w9
    // branch r3, b2, b3
    mov w9, w19
    cbnz w9, Lf1.b2
    b Lf1.b3
Lf1.b2:
    // r2 = add.checked r2, 1
    mov w9, w20
    movz w10, #1
    adds w9, w9, w10
    b.vs Lf1.trap1
    mov w20, w9
    // r1 = add.checked r1, r2
    mov w9, w21
    mov w10, w20
    adds w9, w9, w10
    b.vs Lf1.trap1
    mov w21, w9
    // jump b1
    b Lf1.b1
Lf1.b3:
    // return r1
    mov w0, w21
    ldr x19, [sp]
    ldr x20, [sp, #8]
    ldr x21, [sp, #16]
    ldr x22, [sp, #24]
    mov sp, x29
    ldp x29, x30, [sp], #16
    ret
Lf1.trap1:
    movz w0, #1
    bl _eir_trap
    brk #1
Lf1.trap5:
    movz w0, #5
    bl _eir_trap
    brk #1
.subsections_via_symbols
~~~

The extension and validation after CSET use the uniform Bool commit rule. They are redundant for CSET but keep the initial implementation uniform.

These ARM listings are illustrative. Run them through the platform assembler and on the target before advertising support. Verified project evidence is listed in Appendix E.

## Appendix A. Other targets

### A.1 LinuxArm64

Same registers, canonical form, templates, allocator and frame as MacArm64. Only these change:

- Writing: the ELF column of 5.3.
- `classify`: every stack argument takes one 8-byte slot.
- Callers do not extend narrow arguments. The entry Commit already normalizes them.
- x18 is an ordinary temporary on Linux. It stays unused, so both targets share one register table.
- Names print without a prefix, so `check_names` rejects external names that clang's assembler reads as registers: `x`, `w`, `v`, `b`, `h`, `s`, `d` or `q` followed by digits, and `sp`, `wsp`, `xzr`, `wzr`, `lr`, `fp`, `nzcv`. That is `InvalidSymbol`. GNU `as` accepts them; clang does not. Mach-O's underscore avoids the problem, so `check_names` passes everything on MacArm64.
- Link with the target sysroot (5.4).

### A.2 LinuxX64

System V AMD64, AT&T syntax, same IR, same four rules, same allocator. The canonical form is identical: every 32-bit write on x86-64 also clears bits 63:32.

| Topic | LinuxX64 |
| --- | --- |
| Registers | `PhysReg` adds rax-r15 and xmm0-xmm15; integer views are 8, 16, 32 and 64 bits (`%al`, `%ax`, `%eax`, `%rax`) |
| Homes | rbx, r12-r15 (integer); xmm8-xmm13 (float). System V has no callee-saved XMM register, so float homes are caller-saved |
| Scratch | rax, rcx, rdx (integer); xmm14, xmm15 (float); r10 holds an indirect callee; r11 is the expansion temporary for float constants |
| Arguments | rdi, rsi, rdx, rcx, r8, r9; xmm0-xmm7; then one 8-byte stack slot each. Results in rax or xmm0 |
| Frame | `pushq %rbp; movq %rsp, %rbp; subq $size, %rsp`. Same layout as 4.3 (outgoing, objects, spills, call-save slots, saved integer homes), addressed from rsp. Incoming stack arguments at `16(%rbp)`. Epilogue: restore, `leave`, `ret` |
| Float homes and calls | Each float IR register that is live across some call and has a register home gets one 8-byte call-save slot, placed after the spill slots. Before each call, every such register live after it (other than the call's result) is stored to its slot; after the call it is reloaded |
| Reads and writes | Constants: `movl $imm` (32-bit view) or `movabsq` (64-bit); floats through r11 then `movd`/`movq`. Commit normalizes with `movzbl`, `movsbl`, `movzwl`, `movswl` |
| Checked add, subtract | 32/64-bit: `jo` for signed, `jc` for unsigned, after both `add` and `sub` (x86 CF is the borrow, no inversion). 8/16-bit: the ARM64 rule (32-bit op, re-extend, compare), because flags from a 32-bit op miss 8- and 16-bit overflow |
| Checked multiply | I64, I32: two-operand `imul`, then `jo`. U64, U32: one-operand `mul` (rdx:rax = rax x rcx), then `jc`. 8/16-bit: the ARM64 rule (32-bit op, re-extend, compare) |
| Divide, remainder | Dividend rax, divisor rcx; zero test, then `cqto`/`cltd` and `idiv`, or `xorl %edx, %edx` and `div`. Quotient in rax, remainder in rdx. Signed MIN/-1 is guarded for both, because `idiv` faults there: divide traps with code 1, remainder returns 0 |
| Shifts | Count in rcx: `cmpq $width, %rcx; jae trap(3)`; the same pre-extension rule; `shl`, `shr` or `sar` by `%cl` |
| Compare | `cmp`, `setcc %al`, `movzbl %al, %eax`. Signed `l le g ge`, unsigned `b be a ae` |
| Select | `testl` and conditional branches around width-matched MOV. Floats branch around `movss`/`movsd` |
| Float compare | `ucomiss`/`ucomisd`. Equal: `sete` and `setnp`. NotEqual: `setne` or `setp`. Greater `seta`, GreaterEqual `setae`. Less and LessEqual swap the operands, then `seta`/`setae`. Unordered `setp` |
| FloatNegate | `xorps`/`xorpd` with the sign bit, read as a constant into xmm15 |
| IntegerToFloat | Signed: `cvtsi2ss`/`cvtsi2sd` from the 32- or 64-bit view. U8-U32: from the zero-extended 64-bit view. U64 with the top bit set: halve keeping the low bit (`shrq $1`, `andl $1`, `orq`), convert, then add the result to itself |
| FloatToIntegerChecked | The ARM64 bounds with `ucomis*`: `jbe` (strict lower bound), `jb` (`min T`), and `jbe` with swapped operands (upper bound) all trap on NaN. Then `cvttss2si`/`cvttsd2si`. U8-U32 use the 64-bit conversion. U64 at or above 2^63: subtract 2^63, convert, flip bit 63 |
| FloatWidth, Bitcast | `cvtss2sd`/`cvtsd2ss`; `movd`/`movq` |
| Addresses | `leaq off(%rsp)` for objects; `leaq sym(%rip)` for definitions; `movq sym@GOTPCREL(%rip)` for imports |
| Data `Address` offset | Before adding a `U64` offset, test bit 63 and trap with code 4 if set. Use the exact signed 64-bit offset from B.2 for the addition. |
| Calls | `call sym`, or `call sym@PLT` for imports; indirect `call *%r10`; `ud2` after a `CallNever` |
| Trap stub | `movl $code, %edi; call handler@PLT; ud2` |
| Printing | Records use AT&T operand order; descriptors add register/immediate syntax and width suffixes without globally reversing operands. `.p2align 4` for functions, `.type name, @function`, `#` comments, `.zero` for `Zero` |


## Appendix B. Exact semantics and interpreter

### B.1 Values and arithmetic

~~~text
mask(type) = 2^width(type) - 1

mathematical(type, bits):
    n = bits & mask(type)
    if signed(type) and n >= 2^(width(type)-1): n -= 2^width(type)
    return n

encode(type, value) = value modulo 2^width(type)

finish(type, value, mode):
    if mode == Checked and value not_in range(type): trap IntegerOverflow
    return encode(type, value)

signed_divide_or_remainder(type, a, b, operation):
    if b == 0: trap DivisionByZero
    if a == MIN(type) and b == -1:
        if operation == Remainder: return 0
        trap IntegerOverflow
    quotient = floor(abs(a) / abs(b))
    if (a < 0) != (b < 0): quotient = -quotient
    return encode(type, quotient if operation == Divide else a - quotient*b)

checked_float_to_integer(type, value):
    if is_nan(value) or is_infinite(value): trap InvalidConversion
    n = truncate_toward_zero_exactly(value)
    if n not_in range(type): trap InvalidConversion
    return encode(type, n)
~~~

Checked add/subtract/multiply compute mathematically, then use finish. Wrapping operations reduce modulo the logical width. Shift counts retain their own integer type and must lie in [0, width). Left shift drops high bits; logical right shift fills zero; arithmetic right shift fills the logical sign bit, including for unsigned types.

IntegerChecked interprets the source mathematically and checks the destination range; failure is InvalidConversion. IntegerWrapping reduces the source mathematical value modulo destination width. BoolToInteger produces exactly 0 or 1. Bitcast only preserves equal-width integer↔float bits.

Floating arithmetic rounds at each declared width using nearest-even, gradual underflow, and masked exceptions. Entry adapters establish nearest-even rounding, gradual underflow, and masked floating exceptions; foreign callers establish the same environment and imports preserve it. A host unable to comply cannot advertise float support. No implicit contraction or reassociation. NaN makes ordered comparisons false and NotEqual/Unordered true. Negation flips only the sign bit. Arithmetic NaN payloads are unspecified; non-arithmetic copies preserve bits.

The float conversion rule admits -0.5 as unsigned zero, rejects -1.0 for unsigned, and rejects 2^63 for I64. Do not compare with a rounded floating MAX_I64.

### B.2 Pointers and memory

~~~text
enum MemoryProfile { ObjectMemory, NativeAddress }
distinct AllocationId: U64
struct PointerValue { bits: U64, allocation: Option<AllocationId> }
struct Allocation {
    id: AllocationId, base: U64, size: U64, alignment: U32,
    bytes: ByteArray, initialized: BitSet, permissions: Set<Permission>, live: Boolean
}
enum Permission { Read, Write }
enum InterpreterFault {
    DeadAllocation, OutOfBounds, Misaligned, PermissionDenied,
    UninitializedMemory, InvalidPointer, ImportContractViolation
}
enum RuntimeValue {
    Integer { type: ScalarType, bits: U64 }, Bool(Boolean),
    F32Bits(U32), F64Bits(U64), Pointer(PointerValue),
    FunctionPointer { signature: SignatureId, callable: FunctionId | HostCallbackId | Null }
}
distinct HostCallbackId: U32
enum Outcome {
    Returned(Option<RuntimeValue>), Trapped(TrapCode),
    Fault(InterpreterFault), ResourceLimit
}
~~~

For a data `Address`, interpret the offset at its declared integer width as in B.1. A `U64` above `INT64_MAX` traps with `InvalidConversion` (code 4) before address addition or object bounds checks. Every other integer offset converts exactly to `I64`. This applies to stack, register, and data symbol bases. A function symbol has a statically zero offset.

ObjectMemory pointers retain allocation identity. After offset validation, `Address` stays within a live object, including its non-dereferenceable one-past position. An out-of-bounds result under ObjectMemory is an interpreter fault. Access checks lifetime, range, permission, declared alignment, and initialized bytes for loads. Stack objects get fresh identities per activation and die on all exits.

PointerToInteger returns U64, matching the IR validation rule in 1.2. Native targets use all 64 address bits. Wasm32 zero-extends its 32-bit unsigned address representation to U64. Equality compares address bits; portable ordering requires the same live allocation. Numeric addresses, pointer bytes, and cross-object boundary equality are not ordinary cross-backend equality fixtures.

NativeAddress is opt-in, direct-native-only in this design. IntegerToPointer accepts exact U64; raw addition wraps modulo 2^64 after signed-offset validation. Mapped memory and permissions remain caller obligations.

~~~text
store_pointer(address, pointer_value):
    range = checked_access(address, pointer_bytes, Write)
    invalidate_pointer_shadow_overlapping(range)
    write_bytes_and_mark_initialized(range, pointer_value.bits)
    install_pointer_shadow(range, pointer_value)

execute(instruction):
    inputs = snapshot_all_inputs(instruction)
    result = evaluate(instruction, inputs)
    commit_named_destinations(result)  // only after successful evaluation
~~~

Typed pointer loads restore matching shadow metadata. Zero-filled pointer storage can represent null. Other overlapping writes invalidate metadata; arbitrary byte reconstruction is outside ObjectMemory. NativeAddress permits raw data-pointer reconstruction. Function pointers retain callable identity and exact signature; they are not data addresses.

Select reads condition and both values. Calls capture arguments before execution and commit only on normal return. Returning from a Never import is ImportContractViolation. Release activation storage on return, trap, fault, and resource exhaustion.

## Appendix C. Source modules, storage, and SEMA

Source modules are namespaces; IR modules are compilation containers. The source layer is frontend-owned. `sema(project, data_layout)` below names the frontend driver, combining semantic checking and lowering while keeping their contracts separate.

The [runtime design](runtime-design.md) traces checked byte operations, borrowed ranges, explicit allocator calls, and actor handoff. The C++ example exercises those contracts independently of Zen lowering.

~~~text
distinct ModuleId, DefId, LocalId, NameId, TypeId, ScopeId: U32
enum Visibility { Private, Public }
enum Binding { Local(LocalId), Definition(DefId) }
struct Scope { parent: Option<ScopeId>, bindings: Map<NameId, Binding> }
struct Definition {
    id: DefId, module: ModuleId, name: NameId,
    visibility: Visibility, kind: Function | Global | Type | Extern,
    payload: FrontendDeclaration
}
enum LocalStorage {
    Virtual(RegisterId),
    Addressed { object: StackObjectId, type: ScalarType }
}
struct LocalBinding { type: TypeId, mutable: Boolean, storage: LocalStorage }

sema(project, data_layout):
    configure_builder_layout(data_layout)
    collect_declarations_and_assign_definition_ids(project)
    resolve_named_imports_and_lexical_names()
    resolve_types_and_signatures()
    for function:
        body = check_source_types_calls_returns_and_initialization(function)
        decide_address_taken_storage(body)
        lower_to_scalar_ir(body)
    return IrBuilder.finish()  // independently validates all emitted IR
~~~

Collect declarations before bodies to permit mutual recursion. Reject duplicate same-scope names, private/missing imports, invalid recursive value types, and incompatible calls. Nested scopes may shadow. Globals have constant initializers; modules do not execute hidden constructors.

Determine address-taken locals before lowering. Ordinary scalars get virtual registers; addressed locals own objects. Aggregate source values use object layouts and field/element operations.

~~~text
read_local(binding):
    match binding.storage:
        Virtual(r): return Register(r)
        Addressed(object, type):
            pointer = emit Address(object, zero_offset)
            return emit Load(type, pointer)

assign_local(binding, value):
    require binding.mutable and source_type(value) == binding.type
    value = snapshot(value)
    match binding.storage:
        Virtual(r): emit Set(r, value)
        Addressed(object, type): emit Store(emit Address(object, zero_offset), value)

snapshot(value):
    r = fresh_register(type_of(value))
    emit Set(r, value)
    return Register(r)

lower_and_snapshot(expression):
    value = lower_expression(expression)
    if path_terminated: return Terminated
    require value != NoValue else fail TypeMismatch
    return snapshot(value)

resolve_direct_function_or_snapshot_indirect_target(expression):
    if expression names a resolved function: return Callee.Function(function_id(expression))
    value = lower_and_snapshot(expression)
    if path_terminated: return Terminated
    return Callee.Register(value.register_id)

lower_call(callee_expression, argument_expressions):
    callee = resolve_direct_function_or_snapshot_indirect_target(callee_expression)
    if path_terminated: return Terminated
    args = []
    for expression in argument_expressions:
        value = lower_and_snapshot(expression)
        if path_terminated: return Terminated
        args.push(value)
    match signature(callee).result:
        Never:
            end_block(CallNever(callee, args))
            return Terminated
        Returns(None):
            emit Call(None, callee, args)
            return NoValue
        Returns(Some(type)):
            result = fresh_register(type)
            emit Call(Some(result), callee, args)
            return Register(result)
~~~

For left-to-right source evaluation, capture a binary expression's left value before evaluating the right. Source calls must similarly retain x in f(x, expression_that_changes_x()). NoValue and Terminated are frontend outcomes, not scalar values.

These CFG helpers are used by source constructs such as `?`. A checked full match evaluates its subject once, dispatches in arm order, and reads a variant payload only after checking its tag. The checker requires exhaustive coverage before lowering. Bare `| _` reaches the join with unit and emits no user code. Join only continuing arms. For a value-producing match, each continuing path assigns the result before the join. A `.try()` failure emits an ordinary typed early return, not a trap.

The short `condition ? action` evaluates its condition once and lowers to a branch. The false edge goes directly to the join. Lower the action on the true edge only and join it if it continues. This construct yields `NoValue` on continuing paths. `Select` operates on already evaluated values and cannot implement the short guard's conditional evaluation.

~~~text
lower_if(condition, yes_body, no_body):
    value = lower_and_snapshot(condition)
    if path_terminated: return
    yes = new_block(); no = new_block(); join = reserve_block_id()
    end_block(Branch(value, yes, no))
    lower_at(yes, yes_body)
    if path_open: end_block(Jump(join))
    lower_at(no, no_body)
    if path_open: end_block(Jump(join))
    if join_has_predecessors: create_and_continue_at(join)
    else: mark_path_terminated()

lower_loop(condition, body):
    header = new_block()
    end_block(Jump(header))
    continue_at(header)
    value = lower_and_snapshot(condition)
    if path_terminated: return
    body_block = new_block(); done = new_block()
    end_block(Branch(value, body_block, done))
    push_loop_targets(continue=header, break=done)
    lower_at(body_block, body)
    if path_open: end_block(Jump(header))
    pop_loop_targets()
    continue_at(done)
~~~

An addressed local is loaded on every read; pointer writes and calls can change it. A spill is never addressable source storage. Returning a local address does not extend its lifetime. Heap allocation is an explicit runtime/import operation.

Scalar layout is little-endian: Bool 1 byte, integer width/8, F32 4, F64 8, pointers pointer_bytes(target). Natural alignment equals size. Lay out record fields in declaration order with checked align/add and tail padding; arrays use checked size multiplication. Reject zero-sized addressable objects in this baseline.

## Appendix D. C and browser route

The C backend leaves from validated `Ir` and bypasses native selection/allocation. This is the first delivery path. The scalar emitter below does not specify source-level sum or slice layout or a C-facing ABI for them. Use validated layout/storage operations or explicit boundary adapters; do not inherit C enum widths, padding, or argument evaluation order by accident.

~~~text
Ir.write_c(sink, target):
    check_data_layout(self, target)
    check used signatures are PlatformDefault or Exact(abi of target)
        else fail UnsupportedFeature before writing
    emit exact-width declarations, prototypes, and required semantic helpers
    for function:
        declare one local per IR register and storage per object
        emit goto entry_label
        for block:
            emit block_label
            for instruction:
                snapshot inputs into typed temporaries
                emit defined_C_operation(instruction)
                assign destinations after successful checks
            emit explicit branch/goto/switch/return/terminal call
~~~

| IR behavior | Required C lowering |
| --- | --- |
| Wrapping arithmetic | Unsigned operations, explicit width normalization |
| Checked arithmetic | Verified overflow builtins or exact helpers |
| Narrow unsigned multiply | Widen before C integer promotions can overflow |
| Divide | A zero divisor traps with `DivisionByZero`. Signed `MIN(type) / -1` traps with `IntegerOverflow` before evaluating C `/`. |
| Remainder | A zero divisor traps with `DivisionByZero`. Signed `MIN(type) % -1` yields zero without evaluating C `%`. |
| Shift/conversion | Exact defined helpers; validate counts and ranges |
| Data `Address` | Snapshot the offset. For `U64`, compare with `(uint64_t)INT64_MAX` before conversion or pointer addition and trap with `InvalidConversion` if greater. Convert the validated offset exactly to `int64_t`, then add it to a byte pointer in the original object. |
| Unaligned/aliasing memory | Exact-width byte-copy helpers |
| Volatile | Matching-width supported volatile access; no memcpy substitute |
| Float arithmetic | Materialize each IR operation at its declared `float` or `double` width under the toolchain and environment contract in D.2. |
| Float negate/bitcast | Exact bit operations/copy, no arithmetic conversion |
| Calls | Prototypes and captured arguments; no reliance on C evaluation order |
| Trap/Never | Nonreturning adapter and no continuation |

Test each boundary independently. Use parse fixtures with no recovery nodes, AST/formatter round trips, semantic negatives with spans, independently constructed IR cases, and compiled C execution. Include immutable writes, uninitialized reads, missing allocator/capability arguments, named arguments with side effects, optional fallthrough, lifting, and failure-only error mapping. Reject missing cases even in statement matches. Test complete Boolean choices, unit fallbacks, and the rejection of a bare fallback in a value-producing match. Verify that the subject or condition is evaluated once and that a false short guard skips the action. Include a guard that terminates on its true path. Add stale-view and supervised-trap cases with the corresponding runtime contracts.

For C pointer addition the base and result must be in the same object or at its one-past position. Preserve the full signed byte offset through the addition, including on Wasm32. The `U64` range check is required even when no following load or store uses the result. Division and remainder guards use the declared IR width, including when C would promote the operands. [C draft, sections 6.5.5 and 6.5.6](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf)

Run C tests at both `-O0` and `-O2`. Record compiler versions and required builtins. The Emscripten route yields Wasm plus JS adapters; use BigInt or explicit split words for i64/u64 crossing JS boundaries. Wasm32 pointers occupy four bytes of linear-memory address representation. Function table references are not data pointers.

Reject NativeAddress, privileged/device operations, and unsupported pointer/call forms for this route. Direct Wasm emission is separate work because arbitrary CFGs require structuring.

### D.1 C and C++ translation units

The compiler implementation may use `.cpp` and `.hpp` files. In a program build, compile generated C and user C translation units in C mode. Compile user `.cpp` translation units in C++ mode, with the project's language standard, include paths, and defines. C++ headers are included by C++ translation units. Link the resulting objects with the target C++ driver when the build uses C++, so the configured C++ runtime is included. Use one target, sysroot, and compatible ABI across the build. [GCC C++ compile and link modes](https://gcc.gnu.org/onlinedocs/gcc/Invoking-G_002b_002b.html)

At the Zen boundary, the compiler lowers imports to fixed-arity C ABI symbols. Check the claimed type against the real shared header with the target toolchain, and validate any record size, alignment, and field offsets. By-value aggregates are limited to layouts and calling conventions the backend supports. Class layout, template instantiation, overload resolution, and C++ name mangling stay with the C++ translation unit. Pair allocations with the corresponding C++ destroy function. Wrappers catch exceptions before control returns to Zen and translate recoverable errors to explicit status values. [C++ language linkage](https://eel.is/c++draft/dcl.link)

**`clamp.hpp`**

```cpp
#pragma once

namespace demo {
template<class T>
constexpr T clamp_max(T value, T ceiling) noexcept {
    return value > ceiling ? ceiling : value;
}
}
```

**`clamp_abi.h`**

```c
#ifndef ZEN_CLAMP_ABI_H
#define ZEN_CLAMP_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t zen_clamp_u32(uint32_t value, uint32_t ceiling);

#ifdef __cplusplus
}
#endif

#endif
```

**`clamp.cpp`**

```cpp
#include "clamp_abi.h"
#include "clamp.hpp"

extern "C" uint32_t zen_clamp_u32(uint32_t value, uint32_t ceiling) {
    return demo::clamp_max(value, ceiling);
}
```

**`caller.c`**

```c
#include "clamp_abi.h"
#include <assert.h>

int main(void) {
    assert(zen_clamp_u32(9, 4) == 4);
    assert(zen_clamp_u32(3, 4) == 3);
    assert(zen_clamp_u32(UINT32_MAX, 4) == 4);
    return 0;
}
```

A generated C caller would include the same `clamp_abi.h`. To run the standalone example, compile the caller and adapter separately and link their objects.

```sh
cc -std=c11 -c caller.c -o caller.o
c++ -std=c++17 -c clamp.cpp -o clamp.o
c++ caller.o clamp.o -o clamp_demo
./clamp_demo
```

### D.2 Floating-point C toolchain

The initial C profile for F32 and F64 uses GCC 14.2 on LinuxArm64. Compile generated C with `-std=c11 -fno-fast-math -ffp-contract=off -fexcess-precision=standard -fno-lto` at both optimization levels. The driver owns the flags and rejects options that enable reassociation, contraction, or fast-math startup mode. Check that the target uses IEEE binary32 and binary64 for `float` and `double` with `FLT_EVAL_METHOD == 0`. Other toolchain and target pairs, including Emscripten, need their own validated float profile before the driver accepts float IR. [GCC 14.2 optimization options](https://gcc.gnu.org/onlinedocs/gcc-14.2.0/gcc/Optimize-Options.html)

Compile the native entry adapter separately from the generated arithmetic. On each thread entering Zen through the adapter, save the caller's environment with `fegetenv`, then install `FE_DFL_ENV` with `fesetenv`. On LinuxArm64, require `fegetround() == FE_TONEAREST` and inspect FPCR. Check rounding bits 22–23, flush-to-zero bit 24, trap-enable bits 8–12 and 15, and AH/FIZ bits 0–1 where implemented. These controls must be zero for nearest-even, masked exceptions, and gradual F32/F64 underflow. If setup or verification fails, restore any saved environment and report a host setup error before executing Zen arithmetic. Restore the saved environment on normal return and check restoration status. A foreign caller entering without the adapter must establish the same controls, and imports must preserve them. [C draft, section 7.6](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf) · [Arm FPCR reference](https://developer.arm.com/documentation/101800/latest/AArch64-registers/Generic-system-control-register-summary/FPCR--Floating-point-Control-Register)

Each IR float operation writes a width-matched result before the next operation can use it. Generated arithmetic runs in the fixed environment from B.1. Compiler flags govern expression transformations, and the entry adapter establishes the thread's machine state.

## Appendix E. Coverage, tests, and evidence

### E.1 Coverage and diagnostics

~~~text
struct CoverageKey {
    backend: Backend, target: Target, operation: OperationCase,
    operand_types: List<ScalarType>, result_types: List<ScalarType>,
    semantic_mode: SemanticMode, memory_mode: MemoryMode
}
enum CoverageEntry {
    Implemented { recipe: RecipeId, tests: List<TestId> },
    Unsupported(DiagnosticCode)
}

check_coverage(contract, registry, results):
    expected = derive_legal_cases_from_contract(contract)
    require expected not_empty
    require registry.keys == expected
    for key in expected:
        match registry[key]:
            Implemented(recipe, tests):
                require recipe_exists(recipe) and tests not_empty
                require tests exercise key and passed for key.target
            Unsupported(code):
                require compile(key) rejects_with(code)
                require key not_required_by_current_release
~~~

OperationCase and mode keys are derived from the IR enum/type rules. The matrix covers lowering rules; boundary values, arbitrary signatures/arity, and actual constant encodings need separate tests. Exhaustive opcode matches alone do not cover type/width/ABI combinations. An empty registry cannot pass.

~~~text
enum DiagnosticCode {
    UnknownName, DuplicateName, PrivateImport, InvalidRecursiveType,
    InvalidId, DuplicateId, TypeMismatch, ArityMismatch,
    MissingExit, InvalidSuccessor, DuplicateSwitchCase, UninitializedRegister,
    InvalidConstant, InvalidAlignment, InvalidLayout, InvalidSymbol,
    InvalidInstructionForm, InvalidMemoryOrder, InvalidReturnContract,
    UnsupportedTarget, UnsupportedFeature, MissingLowering,
    ResourceLimit, ExternalToolFailure
}
enum DiagnosticStage { Source, IR, Target, Selection, Allocation, Assembly, Toolchain }
struct Diagnostic {
    code: DiagnosticCode, stage: DiagnosticStage,
    function: Option<FunctionId>, block: Option<BlockId>,
    instruction: Option<InstructionId>, source_span: Option<SourceSpan>, message: String
}
~~~

### E.2 Acceptance

| Boundary | Required checks |
| --- | --- |
| IR | Bad IDs/types/constants/signatures/exits; uninitialized branches and first loop iteration |
| Integers | Every width, MIN/MAX, checked/wrapping overflow, signed divide/remainder, invalid shift counts |
| Containers | Poisoned high bits, narrow widening, Bool 2 rejection, spill/reload normalization |
| Templates | Every legal destination/input alias, preserved flags, two spilled inputs, spilled Store |
| Allocation/frame | Dead definitions, loops, pressure, dying-input reuse, real registers and spills |
| ABI | C callers/callees, mixed banks, stack arguments, callee-save sentinels, live values across calls |
| Float | NaN/±0/subnormals, unsigned conversions, truncation/range boundaries, 2^63 rejection |
| Memory | Exact access width, alignment 1, pointers/shadow/lifetimes, globals and relocations |
| Output | Every legal instruction form assembled; missing labels/invalid encodings rejected |
| C/browser | Optimized C and actual browser execution, values beyond 2^53 |
| Optional atomic | Legal/illegal orders, contention, retries, concurrent model and hardware litmus tests |

Compare an independent mathematical oracle, interpreter, and generated-code execution. Compare defined values/effects/traps; faults and two timeouts are not matching successes. Exclude layout-dependent address equality and unspecified arithmetic NaN payloads.

Run each arithmetic and address case below in the interpreter and in generated C at `-O0` and `-O2`. Require the same results from the native backend on the targets that advertise the operation. Run the entry-adapter case at both C optimization levels.

| Case | Required result |
| --- | --- |
| Data `Address` with a `U64` offset of `0x8000000000000000` (`INT64_MAX + 1`), from a valid object base | `InvalidConversion` (4), even with no memory access after the instruction. Also check positive, negative signed, and one-past offsets in a small object. |
| Signed division with `MIN(type)` and `-1` | `IntegerOverflow` (1). Repeat for each signed width. |
| Signed remainder with `MIN(type)` and `-1` | Returns zero. Repeat for each signed width. |
| Division and remainder, divisor zero | Each traps with `DivisionByZero` (2). |
| Separate F32 multiplication and addition of `(1 + 2^-23) * (1 - 2^-23) + (-1)` | F32 positive zero. A fused operation would yield `-2^-46`. Repeat for F64 with `2^-52` and fused result `-2^-104`. |
| Gradual underflow and subnormal inputs | Minimum positive normal multiplied by 0.5 gives F32 bits `0x00400000` and F64 bits `0x0008000000000000`. Minimum positive subnormal multiplied by 2 gives bits `2` at either width. |
| Native C entry adapter under a nondefault caller environment | Zen arithmetic uses nearest-even with gradual underflow and masked exceptions. Verify the caller's environment is restored on normal return. |

Mutation tests remove overflow checks, invert conditions, corrupt frame offsets, swap arguments, and widen memory accesses. Preserve/minimize failing seeds. Run generated native programs in isolated processes with resource limits.

The assembly listings are worked examples. Backend acceptance requires running generated code on each target as described in E.2.

### E.3 Workspace evidence

| Check that ran | Command and target | Result |
| --- | --- | --- |
| Parser generation and C compile | `tree-sitter generate grammar.js` with Tree-sitter 0.27.2, then compile `src/parser.c` with `cc -std=c11 -Wall -Wextra -Werror -Isrc -c` in LinuxArm64 Lima | The parser compiled and linked into a C++ smoke test that parsed `tag_flags`. |
| Standard-memory examples | `tree-sitter parse types.zen str.zen wire.zen` on three temporary fixtures extracted from the references in LinuxArm64 Lima | All three examples importing `Slice` from `std.mem` parsed without recovery nodes. |
| Parser → AST → Sema | Compiled `ast.cpp` and `sema.cpp` with `c++ -std=c++17 -Wall -Wextra -Werror -pedantic` and linked a temporary smoke driver to the generated parser and Tree-sitter runtime in LinuxArm64 Lima | Four valid byte masks and six diagnostics passed. The diagnostic spans selected the bad literal, name, or type. |
| Bootstrap CLI and generated C | Built `build/zen` with `make` in LinuxArm64 Lima. Ran `--emit=ir` and `--emit=c` on `dev/examples/zen_tag_flags.z`, then linked the generated C to a temporary caller with GCC 14.2.0 at `-O0` and `-O2`. | IR dumps to stdout and to a file matched byte for byte. Generated C returned `tag & 31` for all 256 inputs at both optimization levels. An invalid `0x100` mask reported its span and preserved the existing output file. |
| Big-endian byte join and integer shifts | Emitted IR and C for the original `dev/examples/zen_join_be.zen`, whose byte join is now in [`std/bytes.z`](../std/bytes.z). Compiled the generated C with GCC 14.2.0 on LinuxArm64 at `-O0` and `-O2` with `-fsanitize=undefined`. | All 65,536 input pairs produced the expected `u16` at both levels. A separate generated shift function passed valid byte shifts. Constant and dynamic out-of-range counts aborted in the bootstrap C backend. |
| Direct calls in one source file | Emitted C for a forward-call endian wrapper and a nested-call fixture, then linked and ran both with GCC 14.2.0 on LinuxArm64 at `-O0` and `-O2` with `-fsanitize=undefined`. | Both passed all 65,536 input pairs. Contextual literals and zero-argument calls passed. Invalid calls produced source spans and preserved existing output. The earlier single-function examples produced identical IR and C. |
| Boolean equality and value matches | Emitted C for a byte-selection fixture and a nested-match fixture, then linked and ran both with GCC 14.2.0 on LinuxArm64 at `-O0` and `-O2` with `-fsanitize=undefined`. | All 65,536 byte selections passed at both levels. Selected arms with invalid shifts aborted, and unselected arms with those shifts or calls returned the other arm's value. Ten invalid expressions reported source spans. The existing byte and function-call examples kept identical IR and C. |
| Fixed byte vectors | Emitted C for a fixed byte-vector example and temporary fixtures. Linked and ran with GCC 14.2.0 on LinuxArm64 at `-O0` and `-O2` with `-fsanitize=undefined`. | Both levels passed direct and branch-selected loads, all 256 indexes into a 256-element vector, and five bounds traps. Twelve invalid source cases reported source spans. |
| Borrowed byte slices | Built the C++ sources from `src/stage0/`. Emitted C for `dev/examples/zen_slice_bytes.z` and temporary fixtures, then ran it with GCC 14.2.0 on LinuxArm64 at `-O0` and `-O2` with `-fsanitize=undefined`. | Passing slices, returning slices borrowed from parameters, and bounds traps passed at both levels. Sema rejected local escapes through direct returns, aliases, calls, and matches. |
| Handwritten C recipe probes | Compiled temporary `recipes.c` and `probe.c` with GCC 14.2.0 (`aarch64-linux-gnu`), using `-std=c11 -Wall -Wextra -Werror -pedantic -fno-fast-math -ffp-contract=off -fexcess-precision=standard -fno-lto` and linking with `-lm`. Ran the executable at `-O0` and `-O2`. | Both builds passed the U64 offset trap, signed I64 division and remainder cases, F32/F64 non-contraction, subnormal input and result cases, and floating-point environment setup and restoration. |

The probes exercise candidate C recipes. Interpreter, generated-C, and native-backend equivalence remains pending under E.2.

## Appendix F. Build order and decisions

| Step | Build | Done when |
| --- | --- | --- |
| 1 | CST normalization, source checks, IR builder and validator | Parse and semantic fixtures pass; invalid IR is independently rejected |
| 2 | C emission for scalar functions, calls and traps | Unoptimized and optimized C agree with independent expected results |
| 3 | Product/sum layout, `Res` propagation, byte views and explicit capabilities | Source fixtures preserve layout, side effects and exits through C emission |
| Frontend control flow | Full `?` matching and short Boolean guards | Coverage errors have source spans and false guards leave the action unevaluated |
| Mixed-language build | C ABI declarations and C++ adapters | A generated C caller links and calls a `.cpp` adapter, and mismatched declarations fail before linking |
| Later language/runtime | Actors, stage-3 memory safety, build tooling | Each has specified syntax or APIs and targeted compiler/runtime tests |
| Separate native path | MacArm64, then Linux targets | Worked examples and supported coverage pass on each advertised target |
| Separate output | Browser C/Wasm | Real browser tests preserve 64-bit and memory semantics |
| Optional | NativeAddress expansion and atomics | Separate feature tests and coverage pass |

Public names are lower, alloc, write. The native example starts with MacArm64 and treats other native targets as deltas. Keep typed spills, explicit normalization, bounded scratch, coverage, and verification.

The 4080-byte frame and 1-MiB function policies are implementation-profile limits, not universal architecture facts. Larger forms need tested expansion or explicit rejection; unsupported required cases remain incomplete baseline coverage. No custom object encoder or optimizer framework is required.

Atomics remain disabled in this native profile. The full IR retains their payloads; enabling them requires the v0.7 order matrix, naturally aligned U32/U64 memory, tested retry loops, and concurrent model/hardware evidence. Sequential interpreter agreement is insufficient.

Each change names a coverage row, supplies semantics/validation, lowers it, and passes its tests before support is advertised.

## Appendix G. Physical instruction inventory

The main MachineInstruction and Asm records remain the only machine/output schemas. Every opcode has descriptors for operand forms, implicit registers/flags, encoding limits, and writing.

~~~text
enum Width { B8, B16, B32, B64 }
enum X64Condition { O, No, B, Ae, E, Ne, Be, A, S, Ns, P, Np, L, Ge, Le, G }
enum A64Opcode {
    Mov, MovZ, MovN, MovK, FMov,
    Add, Adds, Sub, Subs, Mul, SMulH, UMulH, MSub, SDiv, UDiv,
    And, Orr, Eor, Mvn, Lsl, Lsr, Asr, Cmp, CSet,
    SxtB, SxtH, SxtW, UxtB, UxtH, Adr, Adrp,
    Ldr, LdrB, LdrH, LdrSB, LdrSH, LdrSW,
    Ldur, LdurB, LdurH, LdurSB, LdurSH, LdurSW,
    Str, StrB, StrH, Stur, SturB, SturH, Ldp, Stp,
    FAdd, FSub, FMul, FDiv, FNeg, FCmp, FCvt,
    SCvtF, UCvtF, FCvtZS, FCvtZU,
    B, BCond, Cbz, Cbnz, Bl, Blr, Ret, Br, Brk,
    Atomic(A64AtomicOpcode)
}
enum A64AtomicOpcode { Ldar, Stlr, Ldaxr, Stlxr, Clrex, DmbIsh }
enum X64Opcode {
    Mov, MovAbs, MovSignExtend, MovZeroExtend, Lea,
    Add, Sub, IMul, Mul, IDiv, Div, Cdq, Cqo,
    And, Or, Xor, Not, Shl, Shr, Sar, Cmp, Test, SetCondition,
    MovSS, MovSD, MovD, MovQ,
    AddSS, AddSD, SubSS, SubSD, MulSS, MulSD, DivSS, DivSD,
    XorPS, XorPD, UcomiSS, UcomiSD,
    CvtSS2SD, CvtSD2SS, CvtSI2SS, CvtSI2SD, CvttSS2SI, CvttSD2SI,
    Jmp, JumpCondition, Call, Ret, Push, Pop, Leave, Ud2,
    Atomic(X64AtomicOpcode)
}
enum X64AtomicOpcode { LockCmpxchg, Mfence }
~~~

PhysReg includes the sixteen x86 GPR identities and XMM0–XMM15. Views distinguish low 8/16/32/64-bit GPRs and scalar floats; AH/BH/CH/DH are excluded. X86 RSP cannot be an index; AArch64 SP and the zero register are distinct. Register-unit tables encode aliases and 32-bit-write zeroing.

Descriptor lookup unwraps Opcode.A64 or Opcode.X64, rejects the wrong target, and checks that width/condition fields and operand views match the selected form. The writer consumes the checked form without global operand reversal.

## Appendix H. State machines, explicit and implicit

**Explicit** marks a stage, outcome, operation, or transition named in the reference. **Implicit** marks lifecycle state or control flow inferred from its pseudocode and invariants. Each diagram declares its classification, and each transition carries its own label. Descriptive states in implicit machines are diagram notation. Section references identify the source rules.

These labels describe where the diagram's behavior is specified. Formal transition guards and representation obligations are defined in sections 0.2–0.5. Diagram categories and reading order are listed in 0.1.

### H.1 Compilation stages — explicit

Sections 0, 3.2, 4, and 5 define the stage boundaries. The interpreter and C routes also start from validated IR. Diagnostics terminate the current compilation attempt. Write errors can leave partial output.

```mermaid
stateDiagram-v2
    state "Source" as Source
    state "Tokens" as Tokens
    state "Ast" as Ast
    state "Validated Ir" as Ir
    state "Selected and verified Mir" as Mir
    state "Verified Asm" as Asm
    state "Assembly text" as Text
    state "Object" as Object
    state "Artifact" as Artifact
    state "Diagnostic" as Diagnostic
    state "WriteError" as WriteError
    state "Interpreter outcome" as Outcome
    state "C text" as CText
    Source --> Tokens: EXPLICIT - lex
    Tokens --> Ast: EXPLICIT - parse
    Ast --> Ir: EXPLICIT - sema and validation succeed
    Ast --> Diagnostic: EXPLICIT - semantic or IR validation fails
    Ir --> Mir: EXPLICIT - lower succeeds
    Ir --> Diagnostic: EXPLICIT - selection rejects input or target
    Mir --> Asm: EXPLICIT - alloc and physical verification succeed
    Mir --> Diagnostic: EXPLICIT - allocation or verification fails
    Asm --> Text: EXPLICIT - write succeeds
    Asm --> WriteError: EXPLICIT - sink write fails
    Text --> Object: EXPLICIT - assemble succeeds
    Text --> Diagnostic: EXPLICIT - assembler fails
    Object --> Artifact: EXPLICIT - link succeeds
    Object --> Diagnostic: EXPLICIT - linker fails
    Ir --> Outcome: EXPLICIT - run
    Ir --> CText: EXPLICIT - write_c succeeds
```

`IrBuilder.finish()` is an additional explicit entry into `Ir`, after validation. This diagram follows the source entry point. A successful write still requires caller-owned sink finalization before the driver consumes a file.

### H.2 Template execution — implicit protocol

Sections 3.1–3.4 and 4.5 impose a capture-before-commit protocol. Reads and machine instructions may interleave while capturing inputs. After the first Commit, no Read is allowed. Store and void-call templates can complete with zero destination commits. Memory effects can occur during evaluation.

```mermaid
stateDiagram-v2
    state "Capturing inputs and executing steps" as Capture
    state "All inputs captured" as Captured
    state "Checking and committing destinations" as Commit
    state "Normal template boundary" as Boundary
    state "Terminal trap path" as Trap
    state "Control leaves function" as Exit
    [*] --> Capture: IMPLICIT - enter template
    Capture --> Capture: EXPLICIT - Read, Emit, or local Label
    Capture --> Captured: IMPLICIT - final input captured, or no inputs
    Captured --> Captured: EXPLICIT - Emit or local Label
    Captured --> Commit: EXPLICIT - Commit destination
    Commit --> Commit: EXPLICIT - next Commit or intervening Emit
    Captured --> Boundary: IMPLICIT - normal completion with no outputs
    Commit --> Boundary: IMPLICIT - normal completion with outputs
    Capture --> Trap: EXPLICIT - program guard fails
    Captured --> Trap: EXPLICIT - program guard fails
    Commit --> Trap: EXPLICIT - Bool boundary validation fails
    Captured --> Exit: EXPLICIT - Return, Trap exit, or CallNever
    Boundary --> [*]: IMPLICIT - discard work values and flags
```

Section 3.4 requires trap paths to commit no output. For a future multi-output native template, a guard that can fail must precede every destination write to satisfy that rule. The current native profile rejects CompareExchange, which is the IR's two-output instruction.

### H.3 Flags and scratch ownership — implicit

Sections 3.2 and 3.4 require declared clobbers, non-overlapping live work values, and valid flags at each consumer. This diagram isolates flags. The analogous scratch rule releases each work value after its last use and all work values at the template boundary.

```mermaid
stateDiagram-v2
    state "No usable flags" as Empty
    state "Flags from a known producer" as Live
    state "Template boundary" as Boundary
    state "Verification failure" as Invalid
    [*] --> Empty: IMPLICIT - begin template
    Empty --> Live: EXPLICIT - flag-producing instruction
    Live --> Live: IMPLICIT - instruction preserves flags
    Live --> Live: EXPLICIT - consumer reads valid flags
    Live --> Empty: EXPLICIT - intervening clobber invalidates producer
    Empty --> Invalid: EXPLICIT - consumer requires unavailable flags
    Live --> Boundary: IMPLICIT - all required consumers satisfied
    Empty --> Boundary: IMPLICIT - no pending flag dependency
    Boundary --> [*]: EXPLICIT - flags cannot survive template boundary
```

### H.4 Fixed-point analyses — implicit

Sections 1.4 and 4.1 specify two iterative analyses. Their common control flow is shown here. Definite initialization begins with all registers and uses predecessor intersection, including the synthetic parameter predecessor at entry. Liveness begins empty and uses successor union. The diagram does not equate their transfer functions.

```mermaid
stateDiagram-v2
    state "Initialize analysis facts" as Init
    state "Sweep reachable blocks for initialization, or MIR blocks for liveness" as Sweep
    state "Compare facts with previous sweep" as Compare
    state "Fixed point" as Fixed
    state "Check ordered uses against initialized registers" as CheckUses
    state "Compute per-template before and after sets" as TemplateSets
    state "UninitializedRegister diagnostic" as Invalid
    [*] --> Init: EXPLICIT - start analysis
    Init --> Sweep: EXPLICIT - initialize sets
    Sweep --> Compare: IMPLICIT - finish one sweep
    Compare --> Sweep: EXPLICIT - some fact changed
    Compare --> Fixed: EXPLICIT - nothing changed
    Fixed --> CheckUses: EXPLICIT - definite initialization
    Fixed --> TemplateSets: EXPLICIT - liveness
    CheckUses --> Invalid: EXPLICIT - a use is not initialized
    CheckUses --> [*]: EXPLICIT - every use initialized
    TemplateSets --> [*]: EXPLICIT - backward template walk complete
```

### H.5 Register allocation and home assignment — implicit

Sections 4–4.3 define deterministic coloring, one permanent home per register, and typed spills. The simplify and select phases run once for each register class.

```mermaid
stateDiagram-v2
    state "Solve liveness and build interference graph" as Graph
    state "Remove selected vertex and push onto stack" as Simplify
    state "Pop vertex and inspect colored neighbors" as Select
    state "Assign available physical register" as Register
    state "Assign typed spill home" as Spill
    state "Plan frame" as Frame
    state "Expand templates" as Expand
    state "Verify frame, calls, and physical forms" as Verify
    state "Verified function assembly" as Done
    state "Diagnostic" as Invalid
    [*] --> Graph: EXPLICIT - alloc starts function
    Graph --> Simplify: EXPLICIT - begin class coloring
    Simplify --> Simplify: EXPLICIT - graph still has vertices
    Simplify --> Select: EXPLICIT - graph empty and stack nonempty
    Select --> Register: EXPLICIT - a pool register is free
    Select --> Spill: EXPLICIT - no pool register is free
    Register --> Select: EXPLICIT - stack still nonempty
    Spill --> Select: EXPLICIT - stack still nonempty
    Register --> Frame: IMPLICIT - all classes finished
    Spill --> Frame: IMPLICIT - all classes finished
    Graph --> Frame: IMPLICIT - no registers require coloring
    Frame --> Expand: EXPLICIT - frame fits profile limits
    Frame --> Invalid: EXPLICIT - unsupported alignment or resource limit
    Expand --> Verify: EXPLICIT - expansion complete
    Verify --> Done: EXPLICIT - obligations satisfied
    Verify --> Invalid: EXPLICIT - physical verification fails
```

The class loop is condensed at the transition to Frame. A Spill assignment proceeds through expansion using reserved scratch. It does not restart coloring.

### H.6 Calls, activation lifetime, and outcomes — explicit outcomes with implicit lifecycle

Sections 3.3, 4.4, and B.2 define argument capture, return handling, and activation cleanup. `Returned`, `Trapped`, `Fault`, and `ResourceLimit` are explicit interpreter outcomes. Native trap stubs call the handler inside the current frame and then execute a defensive breakpoint if it returns.

```mermaid
stateDiagram-v2
    state "Activation live" as Active
    state "Arguments and indirect target captured" as Captured
    state "Callee executing" as Callee
    state "Commit normal call result" as Commit
    state "Returned" as Returned
    state "Trapped" as Trapped
    state "Fault" as Fault
    state "ResourceLimit" as Limited
    state "Release activation storage" as Release
    [*] --> Active: IMPLICIT - function entry creates activation
    Active --> Captured: EXPLICIT - capture call inputs
    Captured --> Callee: EXPLICIT - invoke callee
    Callee --> Commit: EXPLICIT - ordinary call returns normally
    Commit --> Active: EXPLICIT - continue caller
    Callee --> Fault: EXPLICIT - Never import returns in interpreter
    Callee --> Trapped: IMPLICIT - callee trap propagates
    Callee --> Fault: IMPLICIT - callee fault propagates
    Callee --> Limited: IMPLICIT - resource exhaustion propagates
    Active --> Returned: EXPLICIT - Return exit
    Active --> Trapped: EXPLICIT - Trap exit or program guard
    Active --> Fault: EXPLICIT - interpreter memory or import fault
    Active --> Limited: EXPLICIT - resource exhaustion
    Returned --> Release: EXPLICIT - release activation storage
    Trapped --> Release: EXPLICIT - release activation storage
    Fault --> Release: EXPLICIT - release activation storage
    Limited --> Release: EXPLICIT - release activation storage
    Release --> [*]: IMPLICIT - propagate recorded outcome
```

The Release state describes interpreter lifetime semantics. A native nonreturning trap path has no normal epilogue continuation.

### H.7 Source lowering path — implicit, with explicit frontend outcomes

Appendix C uses `path_open`, `Terminated`, and `NoValue` to distinguish control flow from expression values. For an if statement, only branches that remain open jump to the join. While lowering uses separate header, body, and done blocks, with continue targeting the header and break targeting done.

```mermaid
stateDiagram-v2
    state "Current block open" as Open
    state "Evaluate and snapshot expression" as Evaluate
    state "Scalar value available" as Value
    state "NoValue" as NoValue
    state "Terminated" as Terminated
    state "TypeMismatch diagnostic" as Diagnostic
    state "Lower branch bodies" as Branches
    state "Join with at least one predecessor" as Join
    Open --> Evaluate: EXPLICIT - lower_and_snapshot or lower_call
    Evaluate --> Value: EXPLICIT - scalar expression or value-returning call
    Evaluate --> NoValue: EXPLICIT - void call in statement context
    Evaluate --> Terminated: EXPLICIT - Never call terminates path
    Value --> Open: IMPLICIT - consume value and continue
    NoValue --> Open: IMPLICIT - continue statement lowering
    NoValue --> Diagnostic: EXPLICIT - value-required use rejects NoValue
    Open --> Branches: EXPLICIT - lower_if emits Branch
    Branches --> Join: EXPLICIT - at least one branch remains open
    Branches --> Terminated: EXPLICIT - neither branch reaches join
    Join --> Open: EXPLICIT - create_and_continue_at join
```

`NoValue` in a value-required context produces a diagnostic. It does not generate a runtime terminal path. The next diagram shows the runtime loop separately.

### H.8 Worked loop control flow — explicit exits, implicit guard expansion

Section 6.2's `sum_to` has explicit IR block exits. Overflow and Bool-validation edges are inserted by templates and Commit expansion. The code-5 edge is unreachable for the shown CSET result, but appears in the uniform emitted implementation.

```mermaid
stateDiagram-v2
    state "b0 - s = 0, i = 0" as Entry
    state "b1 - compare i with n" as Header
    state "Validate comparison Bool" as BoolGuard
    state "b2 - checked i + 1" as Increment
    state "b2 - checked s + i" as Accumulate
    state "b3 - return s" as Return
    state "IntegerOverflow stub, code 1" as Overflow
    state "InvalidValue stub, code 5" as InvalidBool
    state "Call nonreturning trap handler" as Handler
    [*] --> Entry: IMPLICIT - prologue and parameter setup complete
    Entry --> Header: EXPLICIT - Jump b1
    Header --> BoolGuard: IMPLICIT - expand Bool Commit
    BoolGuard --> InvalidBool: IMPLICIT - low byte exceeds 1
    BoolGuard --> Increment: EXPLICIT - Branch true
    BoolGuard --> Return: EXPLICIT - Branch false
    Increment --> Overflow: IMPLICIT - checked add overflow
    Increment --> Accumulate: IMPLICIT - commit new i and continue block
    Accumulate --> Overflow: IMPLICIT - checked add overflow
    Accumulate --> Header: EXPLICIT - commit new s, Jump b1
    Overflow --> Handler: EXPLICIT - pass code 1
    InvalidBool --> Handler: EXPLICIT - pass code 5
    Return --> [*]: EXPLICIT - epilogue and ret
```

### H.9 Allocation and pointer-shadow lifetimes — implicit

Appendix B.2 defines independent allocation-liveness and pointer-shadow properties. A live allocation may contain both initialized and uninitialized ranges. Shadow state applies to a particular pointer-sized memory range.

```mermaid
stateDiagram-v2
    state "Object memory state" as Memory {
        state "Live allocation" as Live
        state "Dead allocation" as Dead
        [*] --> Live: EXPLICIT - fresh allocation identity
        Live --> Dead: EXPLICIT - activation exits for stack object
        --
        state "No matching pointer metadata" as Missing
        state "Matching pointer metadata installed" as Present
        [*] --> Missing: IMPLICIT - initial shadow status for ordinary bytes
        Missing --> Present: EXPLICIT - store_pointer installs shadow
        Present --> Present: EXPLICIT - typed pointer store replaces shadow
        Present --> Missing: EXPLICIT - overlapping non-pointer write
    }
    [*] --> Memory: IMPLICIT - track lifetime and shadow concurrently
```

A pointer store invalidates overlapping shadow before installing its new entry. Every access checks allocation lifetime, range, permission, and declared alignment. Loads also check byte initialization. A typed pointer load restores matching metadata. Zero-filled pointer storage can represent null. NativeAddress permits raw data-pointer reconstruction. A dead allocation never becomes live again under the same identity.

### H.10 Writer and sink ownership — implicit

Section 5.2 defines immediate error propagation and caller-owned finalization. A successful write is one completed traversal of immutable Asm items. The caller can invoke write again with a fresh sink.

```mermaid
stateDiagram-v2
    state "Verified Asm available" as Ready
    state "Emit next item" as Emit
    state "Ok Unit" as Written
    state "WriteError with possible partial output" as Failed
    state "Caller finalizes sink" as Finalize
    state "Complete output file" as File
    state "Caller finalization error" as CloseError
    Ready --> Emit: EXPLICIT - write with caller-owned sink
    Emit --> Emit: EXPLICIT - item succeeds and more remain
    Emit --> Written: EXPLICIT - all items succeed
    Emit --> Failed: EXPLICIT - IoFailure or CapacityExceeded
    Written --> Finalize: EXPLICIT - caller flushes or closes as needed
    Finalize --> File: EXPLICIT - finalization succeeds
    Finalize --> CloseError: EXPLICIT - finalization fails
    Failed --> Ready: IMPLICIT - retain Asm for a fresh-sink retry
    CloseError --> Ready: IMPLICIT - retain Asm for a fresh-sink retry
```

Retrying from the beginning on the same partially written sink can duplicate output. The reference's replacement-safe file path uses a temporary file and renames it after successful close.

### H.11 Coverage acceptance — explicit variants with implicit gate states

Appendix E.1 explicitly declares `Implemented` and `Unsupported` coverage entries. Acceptance additionally requires an exact registry-key match, executable recipes, relevant passing tests, or verified rejection for cases outside current release requirements.

```mermaid
stateDiagram-v2
    state "Derive legal cases from contract" as Expected
    state "Check nonempty expected set and exact registry keys" as Keys
    state "Implemented entry" as Implemented
    state "Unsupported entry" as Unsupported
    state "Check recipe and relevant target tests" as Test
    state "Check rejection code and release requirements" as Reject
    state "Coverage row accepted" as Accepted
    state "Coverage check fails" as Failed
    [*] --> Expected: EXPLICIT - check_coverage
    Expected --> Keys: EXPLICIT - derive expected cases
    Keys --> Failed: EXPLICIT - empty expected set or key mismatch
    Keys --> Implemented: EXPLICIT - inspect Implemented variant
    Keys --> Unsupported: EXPLICIT - inspect Unsupported variant
    Implemented --> Test: EXPLICIT - verify recipe and tests
    Unsupported --> Reject: EXPLICIT - compile must reject as declared
    Test --> Accepted: EXPLICIT - recipe exists and relevant target tests pass
    Test --> Failed: EXPLICIT - missing recipe, missing tests, or failed tests
    Reject --> Accepted: EXPLICIT - correct rejection and case outside release requirements
    Reject --> Failed: EXPLICIT - wrong rejection or required case unsupported
    Accepted --> [*]: IMPLICIT - row complete, continue remaining cases
```
