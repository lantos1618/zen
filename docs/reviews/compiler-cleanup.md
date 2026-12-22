# Compiler cleanup checklist

## 17 December 2026 · ARM64 selection and signature management

The handwritten `.z` and `.zh` files in `src/compiler` went from **209,744 to 207,449 tokens** (−2,295, or 1.09%) and from 20,248 to 20,035 lines. This counts nonempty Tree-sitter leaves excluding comments. The compiler remains 11,691 tokens (+5.97%) above the 195,758 baseline.

| Source | Before | After | Change |
| --- | ---: | ---: | ---: |
| Signatures and imports | 37,464 | 35,222 | −2,242 |
| ARM64 selector, code, Mac outputs and Apple ABI | 27,219 | 26,397 | −822 |
| AST type syntax | 947 | 820 | −127 |
| Shared syntax and literal handling | 1,013 | 1,486 | +473 |
| SHA-256 and platform providers | 812 | 1,281 | +469 |
| Remaining compiler modules | 142,289 | 142,243 | −46 |

Generating eight interfaces from exported declarations saved 1,559 tokens of the total. Their imports now live in the source files, including [ast_types.z](../../src/compiler/ast_types.z). The [selector](../../src/compiler/emit_arm64_select.z) shares floating-point instruction selection and simplifies argument staging. [Signature collection](../../src/compiler/signatures.z) shares declaration checks. [TypeId](../../src/compiler/primitives.zh) owns scalar queries and [syntax.z](../../src/compiler/syntax.z) owns literal parsing.

The [Linux SHA-256 provider](../../src/compiler/sha256_linux.z) now manages the socket lifetime and allocation in Zen. The C adapter and its header grew from 59 to 69 lines, outside the Zen count. The self-hosted FFI checker now accepts the bootstrap's ownership transfer for the receive buffer. Nineteen Linux digest checks covered valid inputs, invalid ranges, failed allocation, socket failures, short transfers and cleanup.

The old and new compilers matched on all 3,793 invocations over the previous sources and fixtures, including 1,932 rejections. All 59 updated compiler modules produced identical ARM64 assembly and object bytes with the two compilers at `-O0`, `-O1` and `-O2`. Linked executables matched at each level. Debug objects and the debug executable matched at `-O0`. All seven [outputs](../target-coverage.md) passed all 55 probes at all three levels, covering 52 IR operations. Linux generated C coverage reached 178/178 functions and 1,409/1,418 lines.

With cached host objects, the median warm direct self-build was 110.95 ms before and 110.75 ms after across 24 interleaved runs per version. Each child matched its parent byte for byte. Both native binaries measured 1,399,120 bytes.

## 17 December 2026 · Emitter and signature cleanup

The same 85 Zen files in `src/compiler` went from **214,742 to 209,744 tokens** (−4,998, or 2.33%) and from 20,655 to 20,248 lines. Count nonempty Tree-sitter leaves in `.z` and `.zh` files, excluding comments. The rows below include the cost of the shared code.

| Source | Before | After | Change |
| --- | ---: | ---: | ---: |
| Emitters (`emit_*`) | 70,831 | 66,572 | −4,259 |
| Signatures and imports (`signature*` and `imports.*`) | 38,452 | 37,464 | −988 |
| Mach-O utilities (`macho_*`) | 12,422 | 12,421 | −1 |
| Shared formatting and symbols (`compiler_text.z`, `link_name.z`) | 2,398 | 2,648 | +250 |

The text emitters now share formatting and helper selection. ARM64 assembly and object emission use the same instruction descriptions. Signature collection shares declaration traversal while keeping the order of record, constant and template processing. This recovers 26.3% of the 18,984 tokens added in the earlier feature work.

The old and new native compilers agreed on exit status, output bytes and diagnostics for 3,793 invocations on the pre-cleanup sources and fixtures (1,861 successes and 1,932 rejections). For the updated compiler's 59 modules, assembly, objects and linked executables matched at `-O0`, `-O1` and `-O2`. Debug objects and the debug executable also matched at `-O0`.

All seven outputs passed the [55 runtime probes](../target-coverage.md) at each optimization level. The Apple silicon native compiler shrank from 1,415,536 to 1,399,120 bytes. Separate benchmark batches gave mixed timings. In an interleaved check, the median warm direct self-build with cached host objects went from 108.50 ms to 104.70 ms. Each version rebuilt its own tree 24 times, alternating in groups of old, new, new, old. Each child matched its parent byte for byte.

## 17 December 2026 · Earlier feature work

These counts compare the workspace immediately before and after the cleanup and feature work. A token is a nonempty Tree-sitter leaf other than a comment. The Zen compiler row counts all `.z` and `.zh` files under `src/compiler`. The next rows show subsets of that total.

| Source | Before | After | Change |
| --- | ---: | ---: | ---: |
| Zen compiler tokens | 195,758 | 214,742 | +18,984 (+9.70%) |
| Signatures and imports | 39,417 | 38,452 | −965 |
| Emitters (`emit_*`) | 63,791 | 70,831 | +7,040 |
| Mach-O utilities, linker and debug info (`macho_*`) | 8,115 | 12,422 | +4,307 |
| Zen package planner | 0 | 5,241 | +5,241 |

The signature passes share declaration collection, callable validation and imported types. The emitters share the [compiler buffer](../../src/compiler/compiler_text.z), [scalar descriptions](../../src/compiler/primitives.z), [range checks](../../src/compiler/ir.z) and [byte layout](../../src/compiler/apple_abi.z). Adding numeric widths, float registers, mixed records and variant byte conversion increased emitter source. Only helpers used by a module are emitted. For `add* = (x: usize, y: usize) usize { x + y }`, JS shrank from 3,158 to 518 bytes and WAT from 4,651 to 566 bytes.

Handwritten code in `src` and `std` grew from 31,605 to 33,640 lines (+2,035), excluding the module list and generated Tree-sitter files. Three unused generator outputs accounted for 5,157 deleted lines. The parser, grammar metadata and parser header remain for clean builds. Removed the unused staging target and two AST helpers. Existing C bindings still accept the older explicit `.Posix` spelling.

[Backend results](../target-coverage.md) and the [bootstrap checklist](../bootstrap-review.md) record the verified cases and remaining limits. On Apple silicon the previous compiler and updated compiler each rebuilt their own source tree with `./dev/benchmark-mac --direct --runs=7 --profile`. The table reports medians in milliseconds at the default optimization level.

| Direct self-build | Before | After |
| --- | ---: | ---: |
| Same warm compiler, cached host | 83.38 | 81.94 |
| Successive warm compilers, cached host | 99.06 | 103.93 |
| Fresh compiler, cached host | 316.46 | 330.83 |
| Fresh compiler, rebuilt host | 283.41 | 290.07 |

The profiled full build spent a median 208.76 ms reaching `main` across five additional samples. The direct launcher and Make produced the same signed executable. The executable grew from 1,316,864 to 1,415,536 bytes.

## 14 December 2026

Reviewed on 14 December 2026. All 79 files under [src/compiler](../../src/compiler/) are accounted for. We changed 34 and kept 45. A tick means the review is complete. Each link records whether the file changed during these three rounds.

| Scope | Before | After | Reduction |
| --- | ---: | ---: | ---: |
| Lines in the 74 Zen source and interface files | 17,282 | 17,240 | 42 |
| Lexical tokens in those files | 184,721 | 184,092 | 629 |

Counts start after the previous cleanup. Lines include whitespace and comments. Tokens count nonempty Tree-sitter leaves excluding comments. Generated output, tests, benchmarks and host code are outside these counts.

## 1. Parsing, names and interface generation

- [x] [cst_snapshot.z](../../src/compiler/cst_snapshot.z) (changed) — Bound child lookup to its parent subtree and cap the end at the buffer length. The C acceptance harness still reads CST rows.
- [x] [ast_body.z](../../src/compiler/ast_body.z) (changed) — Record the block tail during the child walk and decode the operator once.
- [x] [ast_module.z](../../src/compiler/ast_module.z) (changed) — Share empty input handling and the decoding of relative parent offsets. Use the index insertion API for import names.
- [x] [ast.z](../../src/compiler/ast.z) (changed) — Reuse the field kind and mutability marker while reading record fields.
- [x] [ast_types.z](../../src/compiler/ast_types.z) (changed) · `ast_types.zh` (kept) — Share the decoder for applications with one named type argument. Both AST node and key callers remain.
- [x] [syntax.z](../../src/compiler/syntax.z) (kept) — String escapes and chunked symbol hashing have distinct bounds and consumers.
- [x] [imports.z](../../src/compiler/imports.z) (changed) · `imports.zh` (kept) — Share duplicate and visibility checks. Match the module and spelling even when hashes collide.
- [x] [impls.z](../../src/compiler/impls.z) (changed) — Use one receiver and trait comparison for implementation lookup and reuse the target spans.
- [x] [emit_header.z](../../src/compiler/emit_header.z) (changed) · `emit_header.zh` (generated) — Validate reachable bodies through the shared emission loop. Classify declarations in one walk, preserve source order within each section and check for leaks among private records and variants.

## 2. Sema, ownership and lowering

- [x] [primitives.z](../../src/compiler/primitives.z) (changed) · [primitives.zh](../../src/compiler/primitives.zh) (changed) — Define integer bounds once for literals, constant declarations and IR folding.
- [x] [diagnostic.z](../../src/compiler/diagnostic.z) (kept) · [diagnostic.zh](../../src/compiler/diagnostic.zh) (kept) — The diagnostic names and source tags cross the C boundary.
- [x] [sema_generics.z](../../src/compiler/sema_generics.z) (changed) · [sema_generics.zh](../../src/compiler/sema_generics.zh) (kept) — Validate the first specialization request as soon as the search finds it.
- [x] [signatures.z](../../src/compiler/signatures.z) (changed) · `signatures.zh` (kept) — Remove an unused AST import. Keep cleanup of resolved imports on collection failure.
- [x] [signature_imports.z](../../src/compiler/signature_imports.z) (kept) · `signature_imports.zh` (kept) — Reuse resolved imports across type and callable collection.
- [x] [signature_entries.z](../../src/compiler/signature_entries.z) (changed) — Use the shared integer limit when reading constant declarations.
- [x] [signature_records.z](../../src/compiler/signature_records.z) (changed) · `signature_records.zh` (kept) — Share the variant test and simplify selection of imported nominal types.
- [x] [signature_table.z](../../src/compiler/signature_table.z) (kept) — Optional slots precede nominal records and need a different range check.
- [x] [signature_types.z](../../src/compiler/signature_types.z) (changed) · `signature_types.zh` (kept) — Check parameter mutability and types at binding time. Keep separate source and header diagnostics.
- [x] [record_layouts.z](../../src/compiler/record_layouts.z) (kept) · [record_layouts.zh](../../src/compiler/record_layouts.zh) (kept) — The unresolved marker detects recursion while retaining stable nominal indices.
- [x] [sema.z](../../src/compiler/sema.z) (changed) · [sema.zh](../../src/compiler/sema.zh) (kept) — Carry the statement node through checking and remove intermediate match arm indices.
- [x] [sema_expr.z](../../src/compiler/sema_expr.z) (changed) — Drop an unused local lookup argument, reuse integer bounds and remember the first embedded emission request.
- [x] [sema_checked_body.z](../../src/compiler/sema_checked_body.z) (changed) — Share operand cleanup, carry the first request and access statements directly during bounded iteration.
- [x] [sema_ownership.z](../../src/compiler/sema_ownership.z) (changed) · [sema_ownership.zh](../../src/compiler/sema_ownership.zh) (kept) — Apply the same payload and return checks to guards and match arms.
- [x] [operands.z](../../src/compiler/operands.z) (kept) — Shared expression IDs and binding keys keep the checked and lowered representations consistent.
- [x] [lower.z](../../src/compiler/lower.z) (kept) · [lower.zh](../../src/compiler/lower.zh) (kept) — Keep call argument and capture validation ahead of lowering so every backend sees the same decisions.
- [x] [lower_control.z](../../src/compiler/lower_control.z) (changed) — Remove the repeated range check in the counted statement loop. Still verify control flow edges and ownership of steps.
- [x] [ir.z](../../src/compiler/ir.z) (kept) — Preserve separate verified and lowered views. Ownership checks consume the verified view before optimization.
- [x] [ir_optimize.z](../../src/compiler/ir_optimize.z) (changed) · [ir_optimize.zh](../../src/compiler/ir_optimize.zh) (kept) — Use the same bounds as sema without folding trapping arithmetic. Record binding uses through the common index API.
- [x] [build.z](../../src/compiler/build.z) (kept) · [build.zh](../../src/compiler/build.zh) (kept) — Keep shared IR passes and ARM64 options separate for each optimization level.
- [x] [index.z](../../src/compiler/index.z) (changed) — Construct entries in Index.add. The index still sorts equal keys by descending value.
- [x] [storage.z](../../src/compiler/storage.z) (kept) · [storage.zh](../../src/compiler/storage.zh) (changed) — Trim imports from the generic header. Keep the count update after a successful write.

## 3. Drivers, emitters and linking

- [x] [main.z](../../src/compiler/compiler.z) (changed) — Skip the expression scan for functions with no embedded emission requests and begin at the first request otherwise.
- [x] [main.zh](../../src/compiler/compiler.zh) (kept) — Keep the builder signatures and ownership contract for source buffers and completed artifacts.
- [x] [main.z](../../src/compiler/main.z) and [driver.c](../../src/compiler/driver.c) (changed) — Share usage errors and command selection. An empty argument list still compiles standard input.
- [x] [main.h](../../src/compiler/main.h) (renamed) — The host ABI includes allocator, diagnostic, argument and prepared module layouts.
- [x] [driver.h](../../src/compiler/driver.h) (added) — Share file, snapshot and catalog declarations across the C drivers.
- [x] [batch_driver.z](../../src/compiler/batch_driver.z) · [batch_driver.zh](../../src/compiler/batch_driver.zh) (split) — The pass boundaries keep generated interfaces available to all workers before body emission.
- [x] [modules](../../src/compiler/modules) (kept) — The manifest feeds both Make and the direct build. The registry entry is generated.
- [x] [artifact.z](../../src/compiler/artifact.z) (kept) — Writing and embedding consume the same owned bytes through different exits.
- [x] [compiler_text.z](../../src/compiler/compiler_text.z) (kept) — Literal decoding and byte array formatting have different input encodings.
- [x] [link_name.z](../../src/compiler/link_name.z) (changed) · [link_name.zh](../../src/compiler/link_name.zh) (kept) — Insert symbol hashes directly. Continue checking the original spelling on collisions.
- [x] [backend.z](../../src/compiler/backend.z) (kept) · [backend.zh](../../src/compiler/backend.zh) (kept) — Keep the direct signature walk for whole modules and a worklist for embedded outputs and specializations.
- [x] [emission.zh](../../src/compiler/emission.zh) (changed) — Remove an unused import. Every exit still releases both backend and dependency state.
- [x] [registry.zh](../../src/compiler/registry.zh) (kept) — The public contract separates CLI flags from compile-time output selectors.
- [x] [registry_template.zh](../../src/compiler/registry_template.zh) (kept) — The bootstrap and the self-hosted compiler share this generator. Keep the concrete constructors that generic dispatch needs.
- [x] [registry_writer.z](../../src/compiler/registry_writer.z) (kept) — The compiler retains registry bytes in memory while the bootstrap streams them.
- [x] [emit_c.z](../../src/compiler/emit_c.z) (kept) — The emitter follows IR capture and evaluation plans. Keep C-specific temporaries for calls, replacements and matches.
- [x] [emit_ir.z](../../src/compiler/emit_ir.z) (changed) — Put punctuation and single-use prefixes beside the values they format. Keep shared branch and byte spellings.
- [x] [emit_js.z](../../src/compiler/emit_js.z) (kept) — Keep record snapshots, host conversions and JavaScript export checks local to this backend.
- [x] [emit_wat.z](../../src/compiler/emit_wat.z) (kept) — Keep packed layout and import checks. Unsupported inputs must still fail before output.
- [x] [apple_abi.z](../../src/compiler/apple_abi.z) (kept) — Layout storage must outlive the borrowed views used by both ARM64 writers.
- [x] [emit_arm64_code.z](../../src/compiler/emit_arm64_code.z) (kept) — Assembly and object emission already share the instruction definitions.
- [x] [emit_mac_arm64.z](../../src/compiler/emit_mac_arm64.z) (kept) — Effectful arguments need staging. Immutable operands can use the direct path.
- [x] [mac_link_driver.z](../../src/compiler/mac_link_driver.z) · [mac_link_driver.zh](../../src/compiler/mac_link_driver.zh) (split) — Use the existing source buffer and byte storage when packing linker inputs.
- [x] [emit_macho_object.z](../../src/compiler/emit_macho_object.z) (changed) — Share Mach-O header, version and relocation definitions with the linker.
- [x] [macho_link.z](../../src/compiler/macho_link.z) (changed) · [macho_link.zh](../../src/compiler/macho_link.zh) (kept) — Check symbol bounds in one place and choose the entry during symbol collection. A host main wins in either object order.
- [x] [macho_sign.z](../../src/compiler/macho_sign.z) (changed) · [macho_sign.zh](../../src/compiler/macho_sign.zh) (kept) — Use the shared alignment helper and digest length. Finalize segment sizes before hashing.
- [x] [sha256.z](../../src/compiler/sha256.z) (changed) · [sha256.zh](../../src/compiler/sha256.zh) (changed) — Expose one digest length to the hashing and signing code.

## Build and regression checks

- [x] [Makefile](../../Makefile) (changed) — Wait for the index interface before extracting the module AST interface. Checked the prerequisites of all 28 generated modules and repeated a parallel build with a stale index header.
- [x] [Interface discovery](../../tests/compiler/check-interface-discovery.sh) (changed) — Assert section order, source order, private type rejection without partial output and default compilation from standard input.
- [x] [Benchmark samples](../../dev/bench/samples.z) and [hot loop](../../dev/bench/hello/hot.z) (changed) — Use the same key and value insertion API as the compiler.
- [x] [Backend imports](../../src/registry/imports.z), [bootstrap generator](../../src/registry/generate.z) and [entry point](../../src/registry/entry.c) (kept) — Retain the bootstrap path that discovers backend implementations and writes the registry.

## Verification

- [x] Run the [target probes](../../tests/compiler/check-targets.js) at each optimization level. All seven backends passed all 48 probes. This measures the probe set. WAT still rejects some programs outside it.
- [x] Compare the old and new compilers on the same pre-cleanup source. All 56 interfaces and 53 ARM64 objects were byte-identical.
- [x] Compare exit status, output and diagnostics across seven output modes and three optimization levels. All 1,932 comparisons matched, including expected rejections.
- [x] Rebuild three generations at each of `-O0`, `-O1` and `-O2`. Binaries matched within each level and passed strict signature verification.
- [x] Run the Mac and Linux self-build, compiler, interface, registry and IR checks. Also run Mac linker and JavaScript checks, Linux package linking and the 100, 1,000 and 5,000 function workloads.

## Timing on Apple silicon

Both compilers were built at `-O2`. These figures are local medians.

| Workload | Before | After |
| --- | ---: | ---: |
| Generate one header for 3,000 exported functions, 10 runs each | 241.6 ms | 57.6 ms |
| Rebuild Zen with the same warm compiler and cached host objects, 40 runs each | 134.5 ms | 135.2 ms |

The header input repeated `probe_N* = (x: usize) usize { x + N }` for N from 0 through 2,999. Both compilers produced exactly 88,890 bytes. The reduction applies to this workload.

For self-builds, timing included launching `dev/zen-native` and producing a signed executable. The Zen runner compared each binary with its parent outside the timed interval. An initial run in batches of ten measured 119.6 ms before and 137.3 ms after. Interleaving individual builds in old, new, new, old order gave the medians above. The variation was too large to infer a self-build speedup.

## Follow-up on the five emitters and shared code

This pass starts at the 184,092-token result above. Counts use the same Tree-sitter method.

| Zen source | Before | After | Change |
| --- | ---: | ---: | ---: |
| Tokens in the C, ARM64, IR, JS and WAT writers | 48,397 | 46,602 | −1,795 (−3.71%) |
| Tokens in all 74 compiler source and interface files | 184,092 | 183,750 | −342 (−0.19%) |
| Physical lines across those 74 files | 17,240 | 17,302 | +62 |

- [x] [Emitter inputs](../../src/compiler/ir.z) — Removed 172 adjacent signature-table and body parameter pairs. Helpers read the frozen table through the body. The [driver](../../src/compiler/main.z) keeps the backing buffers alive until emission finishes, including error paths. The public backend trait is unchanged.
- [x] [Field offsets](../../src/compiler/apple_abi.z) — ARM64 caches offsets per module. JS shares those layout rules within each byte descriptor. [WAT](../../src/compiler/emit_wat.z) computes flat word offsets directly and plans nested constructor offsets in declaration order while evaluating arguments in source order. Nested field reads still sum preceding widths.
- [x] [Mach-O symbols](../../src/compiler/emit_macho_object.z) — After interning, reuse hash links to group symbols in a single reverse pass. Write the groups in order and resolve relocations from group counts and ranks. Each symbol is visited twice across grouping and writing.
- [x] [Literal bytes](../../src/compiler/ir.z) — Decode escaped source bytes and read array bytes through a shared reader, retaining the original source file and encoded widths.
- [x] [Signature collection](../../src/compiler/signature_types.z) — Share the spelling, type argument and visibility checks for records across the builder and frozen table. Keep the type and function import phases ordered.
- [x] [Boolean tests](../../src/compiler/ir.z) — Use the IR test kind in the optimizer and emitters. Optional and address tests retain their payload handling.

Outside the five writers, the compiler gained 1,453 tokens, including the ownership and lookup code for the frozen table. The [symbol-order test](../../tests/compiler/check-mac-link.sh) checks the object and runs the linked program. The [wide-record test](../../tests/compiler/check-wide-declarations.sh) checks the final word of a 64 KiB WAT record and rejects one extra word.

### Verification and timing for this pass

All seven backends passed 48/48 probes at each of `-O0`, `-O1` and `-O2`. The Linux coverage run exercised 171/171 functions and 1,331/1,340 lines in generated C fixtures. The probe set covers 48 IR operations. WAT still rejects some inputs outside this set.

The old and new compilers produced identical output, exit status and diagnostics in 1,932 comparisons. Another 105 cases checked wide and nested records, mixed alignment, escaped bytes and embedded emission. Compiling the same frozen compiler source produced 56 identical interfaces and 53 identical ARM64 objects. Three generations matched within each optimization level and passed strict signature verification.

Median wall time on this Mac, with `-O2` compilers rebuilding their own sources via [dev/zen-native](../../dev/zen-native) at `-O2`. The timer includes launching the command, generating interfaces, compiling all Zen modules, linking and signing. The [Zen benchmark](../../dev/bench/main.z) checks the output against its parent outside the timer.

| Parent compiler and host objects | Samples per version | Before | After |
| --- | ---: | ---: | ---: |
| Same warm parent, cached host objects | 40 | 72.15 ms | 71.11 ms |
| Newly built parent, warmed before timing, cached host objects | 6 | 94.56 ms | 90.91 ms |
| Newly built parent, first launch, cached host objects | 6 | 308.06 ms | 308.83 ms |
| Newly built parent, first launch, rebuild host objects | 6 | 268.48 ms | 270.09 ms |

The 40-sample run interleaved individual builds in old, new, new, old order. A separate 40-sample run in batches of ten measured 72.71 ms and 71.12 ms. The small warm-build difference is within normal run-to-run variation. The signed `-O2` compiler grew from 1,251,648 to 1,268,064 bytes.
