# Zen bootstrap review

**Implementation next** Extend verified IR from linear functions and Boolean return guards to loops, matches, and other branches.

**Review queue** [Packages and separate compilation](#packages-and-separate-compilation).

Review one file at a time. **Discussed** records an earlier review conversation. **Reviewed** records your confirmation for the current file. Use **Revisit** when a later change needs another look. Add any decision or follow-up beside the file so it can be picked up in the next session.

## Compiler file table

`make check-zen-self-build` rebuilds and relinks all 26 Zen compiler modules and `std/mem` from Zen-generated C. The initial compiler still comes from the C++ seed. The final link uses those self-built objects together with five native objects for the C entry point, memory, file, and parse shims, and Tree-sitter parser. The VM linker plan contains zero seed-generated compiler and memory-library objects. The relinked compiler reproduces the generated C byte for byte for all 26 modules, `std/mem`, and the FFI fixture. [Build and checks](../Makefile)

File counts, sizes, and token counts below are historical measurements from the previous inventory. The counterpart and gap columns track current responsibilities.

| Compiler sources | Files | LOC | Tokens |
| --- | ---: | ---: | ---: |
| C++ bootstrap (.cpp and .hpp) | 31 | 9,405 | 100,630 |
| Zen (.z and .zh) | 46 | 8,951 | 111,429 |
| Zen compiler C entry and header | 2 | 253 | 2,515 |
| Zen compiler total | 48 | 9,204 | 113,944 |

LOC counts physical source lines, including comments and blanks. Tokens use `o200k_base` on each file. Counts exclude generated C, Tree-sitter, the stdlib, and tests. Shared Zen modules can appear on several rows. The totals count each file once.

| C++ bootstrap files | LOC / tokens | Zen counterpart | LOC / tokens | Port gap |
| --- | ---: | --- | ---: | --- |
| [`ast.cpp`](../src/bootstrap/ast.cpp), [`ast.hpp`](../src/bootstrap/ast.hpp) | 1,443 / 15,688 | [ast](../src/compiler/ast.zh), [type_syntax](../src/compiler/type_syntax.zh), [typed CST access](../src/compiler/syntax.zh) | 455 / 4,815 | Typed annotations and record declarations self-build through C. Function bodies use one CST checker. |
| [`diagnostic.cpp`](../src/bootstrap/diagnostic.cpp), [`diagnostic.hpp`](../src/bootstrap/diagnostic.hpp) | 572 / 6,173 | [diagnostic](../src/compiler/diagnostic.zh) | 220 / 2,327 | Zen-built. Extend source and driver diagnostics as the remaining paths are ported. |
| [`driver.cpp`](../src/bootstrap/driver.cpp), [`driver.hpp`](../src/bootstrap/driver.hpp) | 451 / 4,174 | [C entry point](../src/compiler/main.c), [main](../src/compiler/main.zh), [imports](../src/compiler/imports.zh) | 668 / 7,802 | Adjacent `.zh` and recursive `--interfaces` lookup work. Record and imported template errors carry their file and range. Port sibling implementation discovery. |
| [`emit_c.cpp`](../src/bootstrap/emit_c.cpp), [`emit_c.hpp`](../src/bootstrap/emit_c.hpp) | 1,083 / 12,038 | [emit_c](../src/compiler/emit_c.zh) | 1,735 / 21,829 | The writer consumes validated checked bodies and lowered evaluation regions. |
| [`emit_header.cpp`](../src/bootstrap/emit_header.cpp), [`emit_header.hpp`](../src/bootstrap/emit_header.hpp) | 283 / 3,041 | Missing | — | Generate `.zh` from a complete checked export inventory and share body checks with other outputs. |
| [`ir.cpp`](../src/bootstrap/ir.cpp), [`ir.hpp`](../src/bootstrap/ir.hpp) | 533 / 5,769 | [ir](../src/compiler/ir.zh) | — | Linear bodies and Boolean return guards have a typed value stream. Extend it to general control flow. |
| [`ir_validate.cpp`](../src/bootstrap/ir_validate.cpp) | 413 / 4,371 | [ir_validate](../src/compiler/ir_validate.zh) | 88 / 992 | Verification checks operand order, definitions, types, and exit paths for supported bodies. Other bodies still rely on `CheckedBody`. |
| [`ir_write.cpp`](../src/bootstrap/ir_write.cpp), [`ir_write.hpp`](../src/bootstrap/ir_write.hpp) | 552 / 6,032 | [ir_write](../src/compiler/ir_write.zh), [text_writer](../src/compiler/text_writer.zh) | — | Text IR matches the bootstrap for linear functions and supported return guards. Extend the verified and printed forms together. |
| [`main.cpp`](../src/bootstrap/main.cpp) | 98 / 1,116 | [C entry point](../src/compiler/main.c), [main](../src/compiler/main.zh) | 354 / 3,869 | C and supported IR output go to stdout or a regular file with `-o`. Port `--emit=zh` and package commands. |
| [`overloaded.hpp`](../src/bootstrap/overloaded.hpp) | 13 / 51 | Zen variant matching | — | Native language feature. |
| [`package.cpp`](../src/bootstrap/package.cpp), [`package.hpp`](../src/bootstrap/package.hpp) | 347 / 3,306 | Missing | — | `Package.z` builds, links, and tests through the C++ driver. Port after the standalone compiler path. |
| [`primitives.cpp`](../src/bootstrap/primitives.cpp), [`primitives.hpp`](../src/bootstrap/primitives.hpp) | 193 / 2,119 | [primitives](../src/compiler/primitives.zh) | 40 / 408 | Self-build verified. Shares type IDs, source spellings, and C names for the current scalar subset. Port remaining scalar and built-in metadata. |
| [`sema.cpp`](../src/bootstrap/sema.cpp), [`sema.hpp`](../src/bootstrap/sema.hpp) | 1,289 / 12,979 | [signatures](../src/compiler/signatures.zh), [entries](../src/compiler/signature_entries.zh), [records](../src/compiler/signature_records.zh), [imports](../src/compiler/signature_imports.zh), [signature table](../src/compiler/signature_table.zh) | 2,499 / 31,337 | Convert declaration checking to typed AST input. Signature entries self-build and relink. The [signature table](../src/compiler/signature_table.zh) and [record layouts](../src/compiler/record_layouts.zh) also self-build. |
| [`sema_body.cpp`](../src/bootstrap/sema_body.cpp), [`sema_body.hpp`](../src/bootstrap/sema_body.hpp) | 307 / 3,199 | [sema](../src/compiler/sema.z), [checked body](../src/compiler/checked_body.zh) | 621 / 7,915 | Move statement and scope checks to typed AST input. |
| [`sema_expr.cpp`](../src/bootstrap/sema_expr.cpp) | 845 / 10,047 | [sema_expr](../src/compiler/sema_expr.z) | 1,083 / 14,135 | Move expression checking to typed AST input. Extend checked expressions toward bootstrap parity. |
| [`sema_generics.cpp`](../src/bootstrap/sema_generics.cpp), [`sema_generics.hpp`](../src/bootstrap/sema_generics.hpp) | 243 / 2,494 | [generics](../src/compiler/generics.zh), [signature imports](../src/compiler/signature_imports.zh), [impls](../src/compiler/impls.zh) | 1,200 / 15,359 | Selection and impl checks have Zen-built modules. Extend specialization beyond the supported constructor and method paths. |
| [`sema_ownership.cpp`](../src/bootstrap/sema_ownership.cpp) | 380 / 3,911 | [ownership](../src/compiler/ownership.zh) | 566 / 6,584 | Checks owned blocks, scoped borrows, and result branches. Verify move and borrow parity on the remaining forms. |
| [`sema_types.cpp`](../src/bootstrap/sema_types.cpp), [`sema_types.hpp`](../src/bootstrap/sema_types.hpp) | 360 / 4,122 | [signature types](../src/compiler/signature_types.zh) | 544 / 7,698 | Resolve from typed AST annotations and broaden the supported value and ABI types. |

Port the remaining function and record declarations alongside ordered control flow. Use the existing VM fixtures to check each port as it lands.

## Compiler boundary checklist

A row passes when both compilers meet its stated condition through the normal entry point. Narrow rows describe the exercised forms. Broader rows track the remaining work separately.

| Boundary | Pass condition | Pass? |
| --- | --- | --- |
| Source to interface graph | With `--interfaces DIR`, both find an adjacent authored `.zh`, resolve imports reachable from it, and produce C that passes the same transitive-record ABI test. | ✅ · [Discovery check](../tests/bootstrap/check-interface-discovery.sh) |
| Invalid interface graph | A missing transitive dependency, a qualified module name, and an alias cycle all fail with exit 1 and empty C output. The cycle points to the import that closes it. | ✅ · [Discovery check](../tests/bootstrap/check-interface-discovery.sh) |
| Zen interface discovery | Positional input and stdin with `--header` produce identical C for the graph fixture using `--interfaces DIR`. | ✅ · [Discovery check](../tests/bootstrap/check-interface-discovery.sh) |
| Sibling implementations | A plain positional build resolves sibling `.z` modules in both compilers. | ❌ · The C++ driver supports this mode. |
| Parse diagnostics | Malformed source and headers report their owning file and byte range. Both preserve zero-width missing-token ranges. Zen reports CST capacity separately. | ✅ · [Discovery check](../tests/bootstrap/check-interface-discovery.sh) |
| Function bodies to sema | Calls, literals, and locals reach the shared checked-body representation with their source spans. | ✅ · [Body checker](../src/compiler/sema.z) · [FFI fixture](../tests/bootstrap/zen_ffi_write.z) |
| Typed record declarations to registration and layout | Names, visibility, specialization metadata, and typed fields pass through `RecordDeclarationAst` to record registration and layout checking. | ✅ · [Record AST](../src/compiler/ast.zh#L43) · [Record registration](../src/compiler/signature_records.z#L53) |
| AST to sema for all supported forms | Declaration, expression, and statement checking takes typed AST values at every entry. | ❌ · The Zen checker reads CST rows for function bodies and some declarations. |
| Sema to layout and type checks | Both check forward record references, layout cycles, and typed arguments and results for the same supported fixtures. | ✅ · [Record and layout checks](../tests/bootstrap/check-zen-compiler.c) |
| Ownership across calls | Both check that byte views stay within their call, reject a conflicting owner move, and report escaping views at the origin. | ❌ · Scoped byte-view parity is under review. |
| Owner reassignment | Both accept reassignment after consuming the previous value, including repeated loop updates. Overwriting a live owner and moving one on only a loop backedge both fail. | ✅ · [Owned-block fixture](../tests/bootstrap/zen_owned_block.z) · [Overwrite rejection](../tests/bootstrap/reject_live_owner_overwrite.z) · [Loop rejection](../tests/bootstrap/reject_loop_owner_move.z) |
| Checked linear body to verified IR | Both lower calls and returns in evaluation order, establish operand types and definitions before emission, and emit the correct FFI output. | ✅ · [Verifier](../src/compiler/ir_validate.zh) · [FFI fixture](../tests/bootstrap/zen_ffi_write.z) |
| Boolean return guards to verified IR | Supported payload-free Boolean guards branch on one condition evaluation and run ordered calls only along the selected exit path. The generated C passes the FFI trace test and the text IR matches C++ byte for byte. | ✅ · [Ordered calls fixture](../tests/bootstrap/zen_ir_ordered_calls.z) |
| Full checked body to verified IR | All supported branches, loops, and exits reach C emission through verified IR. | ❌ · The general Zen path lowers only evaluation regions. |
| C emission | Both C emitters consume only verified IR for each supported body form. | ❌ · The Zen writer receives the checked body alongside IR regions. |
| Transitive record diagnostics | An invalid record field type in a transitive `.zh` names that file with its local byte range. | ✅ · [Bad-type check](../tests/bootstrap/check-interface-discovery.sh) |
| Imported generic body diagnostics | An invalid generic body reports the defining `.zh` and its local byte range in explicit and discovered Zen imports. | ✅ · [Discovery check](../tests/bootstrap/check-interface-discovery.sh) |
| General imported diagnostics | Interface and instantiation errors consistently report the original file and byte range. | ❌ · Broader provenance coverage remains pending. |
| Generated public interface | Both emit an importable `.zh` from checked exports. | ❌ · Zen needs a complete checked export inventory and shared body checks before emission. |
| Linear IR text | Both print the same verified IR for immutable locals and linear calls. Zen rejects unsupported general bodies with empty stdout. | ✅ · `make check-zen-ir` |
| Full IR text | The IR writer accepts every body and type supported by the Zen C backend. | ❌ · Zen IR output supports a subset of linear and guarded functions with scalar and byte-slice types. |
| Standalone file output | `-o` writes C or supported IR to a regular file. Rejected compiles preserve prior output, and destinations that alias a source or dependency are rejected. | ✅ · [C and alias checks](../tests/bootstrap/check-interface-discovery.sh) |
| Standalone CLI and packages | Both support the standalone output modes and `Package.z` build/test. | ❌ · Zen still needs `--emit=zh` and package commands. |
| Self-build | Zen builds all 26 compiler modules and `std/mem`. The final link uses the Zen-built objects and native support. | ✅ · [Link recipe](../Makefile) |
| Generated-C fixed point | The relinked Zen compiler reproduces the generated C for all 26 compiler modules, `std/mem`, and the ordered FFI fixture byte for byte. | ✅ · `make check-zen-self-build` |
| Rebuilt compiler acceptance | Both Zen builds pass the same C acceptance suite, paired-header check, and exact rejection checks. | ✅ · `make check-zen-compiler` |

Run `./dev/vm shell make check-interface-discovery` for the three-compiler comparison. Each generated C program returns the transitive field value `42`. The rejection checks cover output aliases, syntax errors in transitive headers, and semantic error ranges in imported records and generic bodies.

`make check-zen-compiler` runs harnesses in `build/` and `build/relinked/`. Each harness uses C inputs emitted by its own compiler. They share the C test driver, native host shims, and the C++-built `masks` module and header used to check interop. Discovery and IR checks also run against both Zen builds. [Build and checks](../Makefile)

## Packages and separate compilation

- [ ] [`build-design.md`](build-design.md) and [`Package.z`](../tests/bootstrap/Package.z) — Review the local manifest and what the planned `build.z` adds.
- [ ] [`package.hpp`](../src/bootstrap/package.hpp) and [`package.cpp`](../src/bootstrap/package.cpp) — Follow dependency resolution, separate compilation, and the test command.
- [ ] [`spans.z`](../tests/bootstrap/modules/spans.z), [`spans.expected.zh`](../tests/bootstrap/modules/spans.expected.zh), and [`span_caller.z`](../tests/bootstrap/modules/span_caller.z) — Follow the library implementation, its expected public interface, and the caller that reads `make_span(...).begin`.
- [ ] [`Makefile`](../Makefile#L54) and [`check-package-link.c`](../tests/bootstrap/check-package-link.c) — Check the separate object builds, the unresolved call in the caller object, and the result after linking the archive.
- [ ] [`driver.cpp`](../src/bootstrap/driver.cpp#L132) and [`ast.cpp`](../src/bootstrap/ast.cpp#L519) — Follow `.zh` resolution and how an exported signature becomes an AST function with an absent body.
- [ ] [`sema_types.cpp`](../src/bootstrap/sema_types.cpp#L163), [`ir.cpp`](../src/bootstrap/ir.cpp#L11), and [`emit_c.cpp`](../src/bootstrap/emit_c.cpp#L222) — Follow signature checking through lowering to the C declaration.

## Hand-written compiler

| File | Status | Review focus |
| --- | --- | --- |
| [`diagnostic.hpp`](../src/bootstrap/diagnostic.hpp) | Revisit | Source diagnostics were reviewed. Check the new driver and I/O codes. |
| [`diagnostic.cpp`](../src/bootstrap/diagnostic.cpp) | Open | Central source and driver messages, source excerpts, and `fail_internal()`. Check the width naming in the `u8` and `u16` range messages. |
| [`primitives.hpp`](../src/bootstrap/primitives.hpp) | Reviewed | Primitive IDs, scalar metadata, and the width-safe range check. |
| [`primitives.cpp`](../src/bootstrap/primitives.cpp) | Revisit | Review the new compile-time enum coverage and checked lookup by ID. Name uniqueness still applies per primitive kind. |
| [`grammar.js`](../grammar.js) | Discussed | Seen earlier. The current grammar accepts a numeric argument in `Vec<u8, N>`. |
| [`ast.hpp`](../src/bootstrap/ast.hpp) | Revisit | Tagged declarations, qualified constructor calls, and case-pattern spans. |
| [`ast.cpp`](../src/bootstrap/ast.cpp) | Revisit | Declaration collection and the scope of the destructured payload. |
| [`sema.hpp`](../src/bootstrap/sema.hpp) | Revisit | Checked variant types and their definition table. |
| [`sema.cpp`](../src/bootstrap/sema.cpp#L494) | Revisit | Follow the module passes from imports and signatures through body and ownership checks. |
| [`sema_types.hpp`](../src/bootstrap/sema_types.hpp), [`sema_types.cpp`](../src/bootstrap/sema_types.cpp) | Open | Resolve declared types, function signatures, and native ABI types. |
| [`sema_generics.hpp`](../src/bootstrap/sema_generics.hpp), [`sema_generics.cpp`](../src/bootstrap/sema_generics.cpp) | Open | Bind generic arguments, reuse concrete functions, and schedule their bodies for checking. |
| [`sema_body.hpp`](../src/bootstrap/sema_body.hpp) | Revisit | Scope stack, local binding mutability, and tagged pattern checks. |
| [`sema_body.cpp`](../src/bootstrap/sema_body.cpp) | Revisit | Look up names from inner to outer, and check the loop condition before pushing the body scope. |
| [`sema_expr.cpp`](../src/bootstrap/sema_expr.cpp) | Revisit | Verify constructor arguments, pattern tags, and payload scope. |
| [`overloaded.hpp`](../src/bootstrap/overloaded.hpp) | Reviewed | The shared helper for visiting variants. |
| [`ir.hpp`](../src/bootstrap/ir.hpp) | Revisit | IR types, lower and write entry points, and private access for the writers. |
| [`ir.cpp`](../src/bootstrap/ir.cpp) | Revisit | This file now handles lowering and calls validation after lowering the module. |
| [`ir_validate.cpp`](../src/bootstrap/ir_validate.cpp) | Up next | Tagged operands and the payload register defined only in the matching arm. |
| [`ir_write.hpp`](../src/bootstrap/ir_write.hpp) | Open | Text IR writer interface and the syntax and operand formatting shared by both writers. |
| [`ir_write.cpp`](../src/bootstrap/ir_write.cpp) | Revisit | Text IR, batched indentation, output dispatch, and unsigned C literals above `INT64_MAX`. |
| [`emit_c.hpp`](../src/bootstrap/emit_c.hpp) | Open | C emitter interface and private helpers for the prelude, functions, and instructions. |
| [`emit_c.cpp`](../src/bootstrap/emit_c.cpp) | Open | C declarations and instruction visitor. Check slice bounds, shift width, and the single prelude scan for required types and headers. |
| [`main.cpp`](../src/bootstrap/main.cpp) | Revisit | The smaller argument parser, help, and exception reporting. |
| [`driver.hpp`](../src/bootstrap/driver.hpp) | Open | Typed arguments passed from the CLI to the compiler driver. |
| [`driver.cpp`](../src/bootstrap/driver.cpp) | Open | Parse → check → lower → write, and file I/O. |
| [`Makefile`](../Makefile) | Open | How the generated parser, C++ compiler, and maintained tests are built. |

Review generated Tree-sitter output by checking regeneration from [`grammar.js`](../grammar.js) and parsing representative Zen files. [`src/parser.c`](../src/parser.c), [`src/grammar.json`](../src/grammar.json), and [`src/node-types.json`](../src/node-types.json) are generator outputs.

### Error model notes

- The bootstrap reports invalid source as a `Diagnostic` with a code and span. `InternalErrorCode` identifies compiler invariant failures.
- The [planned Zen result types](language-reference.md#results-traps-and-bytes) give running programs `Res<T, E>` for recoverable errors and `Res<T>` for an optional value. Operations such as out-of-bounds indexing trap.

## Maintained checks

Keep a case when it catches a failure that the other checks would miss. Use the runnable examples to cover ordinary language behavior and prune standalone probes when those examples cover them. Reuse the separate-link check for the first package build.

| File | Status | Review focus |
| --- | --- | --- |
| [`zen_primitives.z`](../tests/bootstrap/zen_primitives.z) | Open | What each positive probe actually exercises. |
| [`check-primitives.c`](../tests/bootstrap/check-primitives.c) | Discussed | How the smoke test links and runs emitted functions. |
| [`check-primitives.sh`](../tests/bootstrap/check-primitives.sh) | Discussed | Exit status, diagnostic matching, and output checks. |
| [`reject_slice_receiver.z`](../tests/bootstrap/reject_slice_receiver.z) | Open | A scalar cannot be borrowed with `.slice()`. |
| [`reject_slice_escape.z`](../tests/bootstrap/reject_slice_escape.z) | Open | Reject returning a local borrow through a forwarding call. |
| [`reject_integer_width.z`](../tests/bootstrap/reject_integer_width.z) | Open | A parsed literal can still exceed its expected type. |
| [`reject_integer_overflow.z`](../tests/bootstrap/reject_integer_overflow.z) | Open | A literal beyond 64 bits is rejected. |
| [`reject_optional_scope.z`](../tests/bootstrap/reject_optional_scope.z) | Open | A `.Some` payload name is unavailable in the `.None` arm. |
| [`reject_variant_missing_arm.z`](../tests/bootstrap/reject_variant_missing_arm.z) | Open | An expression match must cover both variant cases in the bootstrap. |
| [`reject_immutable_rebind.z`](../tests/bootstrap/reject_immutable_rebind.z) | Open | An immutable local rejects assignment. |
| [`reject_assignment_type.z`](../tests/bootstrap/reject_assignment_type.z) | Open | Assigning a Boolean to an inferred `usize` requires an explicit conversion. |
| [`reject_loop_scope.z`](../tests/bootstrap/reject_loop_scope.z) | Open | A declaration inside a loop body goes out of scope at its closing brace. |
| [`reject_native_argument.z`](../tests/bootstrap/reject_native_argument.z) | Open | Sema rejects a call whose argument does not match its C binding declaration. |
| [`reject_immutable_native_buffer.z`](../tests/bootstrap/reject_immutable_native_buffer.z) | Open | A C write buffer requires a named mutable byte vector. |

Run the maintained checks from the project root.

```sh
./dev/vm shell make check-primitives
./dev/vm shell make check-host-file
./dev/vm shell make check-host-parse
./dev/vm shell make check-host-buffer
./dev/vm shell make check-host-writer
./dev/vm shell make check-package-link
```

## Runnable examples

| File | Status | Behavior to check |
| --- | --- | --- |
| [`zen_tag_flags.z`](../dev/examples/zen_tag_flags.z) | Discussed | Mask the low five bits of a byte. |
| [`bytes.zh`](../std/bytes.zh), [`bytes.z`](../std/bytes.z) | Revisit | Review the public signatures first. Both implementations share a bounds check, and the smoke test imports the authored interface. |
| [`zen_slice_bytes.z`](../dev/examples/zen_slice_bytes.z) | Open | Construct inline bytes, pass a read-only borrow, and index it with a bounds check. |
| [`zen_expr_len.z`](../dev/examples/zen_expr_len.z) | Open | Construct a payload and an empty case, then match both. |
| [`zen_byte_check.z`](../dev/examples/zen_byte_check.z) | Open | Report unexpected EOF with a zero-width span at the end of the input. |
| [`zen_count_byte.z`](../dev/examples/zen_count_byte.z) | Open | Count matching bytes while carrying the cursor and count across iterations. |
| [`zen_count_file_byte.zh`](../dev/examples/zen_count_file_byte.zh), [`zen_count_file_byte.z`](../dev/examples/zen_count_file_byte.z) | Open | Check `ByteCounter` and `FileReader.impl`, then follow the direct call to a C binding that fills a Zen-owned vector. |

The [Zen compiler probe](../experiments/ir-to-c/compile_u8_binary.z) builds and checks a function from source. The [Zen C writer](../experiments/ir-to-c/u8_binary.z) accepts a checked `U8Function` with a typed instruction list and a tail expression. It writes C using [`std.mem`](../std/mem.zh).

## Next compiler work

The LinuxArm64 bootstrap now runs `offset < bytes.len()` and accepts `usize` indexes through the existing checked indexing path.

Steps 1–8 are working in the bootstrap. The [Zen compiler entry point](../src/compiler/main.zh) collects a typed [signature table](../src/compiler/signature_table.zh) before checking bodies. The [build](../Makefile) compiles each Zen phase separately and links the resulting objects. `make check-zen-compiler` runs the emitted C and checks rejection spans.

The Zen compiler accepts inline signatures in a standalone `.z` and public signatures from its adjacent `.zh` or an explicit `--header`. Both compilers follow transitive `.zh` imports with `--interfaces DIR`. See the [boundary checklist](#compiler-boundary-checklist) for other CLI modes.

The byte-expression experiment exercises typed locals and early returns. Its VM check covers all 65,536 byte pairs. [Guard fixture](../tests/bootstrap/zen_guarded_byte_equals.z) · [Writer VM target](../Makefile)

The Zen compiler reaches a generated-C fixed point through the C backend on the LinuxArm64 VM.

| Step | Milestone | Done when |
| --- | --- | --- |
| 1 | Checked `usize` arithmetic | The bootstrap emits checked `+` and `-`. VM cases cover normal results, overflow, and underflow. |
| 2 | Optional values and branches | A Zen function returns `Res<u16>` on both the value and absent paths. A caller can match either case and bind the payload. |
| 3 | Checked endian reads in Zen | `std/bytes.z` guards the length before subtraction and checks that two bytes remain at the offset. VM cases cover both byte orders, unaligned reads, short slices, and large offsets. |
| 4 | Records and tagged variants | Zen can express a span, an AST node, and a diagnostic, and can match a variant payload. |
| 5 | Mutable locals and iteration | A Zen loop walks a slice with a `usize` cursor. Sema checks assignments and the generated C handles empty input and termination. |
| 6 | Minimal host bindings | Zen can use a thin C ABI for Tree-sitter, allocation, and file I/O. A probe reads input, parses it, and releases its resources. |
| 7 | Allocator-backed byte buffer and writer | Zen appends bytes and writes an IR or C function through a writer. Tests cover growth, allocation failure, and the lifetime of borrowed views. |
| 8 | Multi-file compilation | The writer compiles against `std/mem.zh` and links the separate memory object. The `spans` fixture tests the same library boundary through the package builder. The package and step APIs are tracked in the [build design](build-design.md). |
| 9 | Compiler pipeline in Zen | Port CST-to-AST, Sema, IR lowering and validation, then the C writer in separate reviewable slices. The Zen compiler passes the bootstrap fixtures. |
| 10 | Rebuild the compiler with itself | The C++ bootstrap builds the Zen compiler. That compiler rebuilds itself through C, and the rebuilt compiler passes the same acceptance suite. |

## Roadmap mind map

### Implementation order

1. **Lower control flow before writing C.** The first typed regions sequence fallible calls and operands, short-circuit Boolean branches, and error returns. The C writer reads the regions alongside the checked body. Continue lowering the rest of the body so backends can consume the IR directly. [IR](../src/compiler/ir.zh) · [VM fixture](../tests/bootstrap/zen_ffi_write.z)
2. **Close the module gaps for self-hosting.** Extend the typed AST and finish the missing signature and body paths. The [compiler file table](#compiler-file-table) tracks the modules covered by the build and the remaining gaps.
3. **Exercise the rebuilt compiler across the full suite.** The module and runtime C outputs are at a fixed point. Add coverage of accepted and rejected source programs through the rebuilt executable.
4. **Give `@meta` a working compiler path.** Start with read-only access to checked type information. Then generate one typed declaration, run it through normal sema, and report errors at the originating source span. [Language reference](language-reference.md)
5. **Build out the runtime.** The host mailbox supports bounded sends, one-message-at-a-time handling, graceful drain, and typed completion messages in the worker fixture. Next, give Zen actors an explicit context and schedule messages across workers. [Runtime design](runtime-design.md)

🟢 Working · ⚪ Pending · 🔴 Failing

### Compile Zen with Zen

- 🟢 **Completed experiment** · The byte probe compiles typed locals and comparison guards to C. Keep it as a runnable reference for the Zen compiler.
- 🟢 **Module signatures and calls** · The Zen compiler checks signatures first, resolves forward calls, and emits prototypes and bodies through C. Signatures and calls keep growable lists of checked parameters and arguments. [Signature collection](../src/compiler/signatures.z)
- 🟢 **Checked byte expressions** · The Zen compiler accepts `u8 & u8` in local initializers and returns. The VM check runs all 256 inputs. [Low nibble fixture](../tests/bootstrap/modules/low_nibble.z)
- 🟢 **Byte equality** · The Zen compiler checks `u8 == u8` and supports `bool` returns. [Scalar fixture](../tests/bootstrap/zen_usize_arithmetic.z)
- 🟢 **Expression evaluation** · Arguments and eager operands execute in source order. Typed IR stages fallible calls, evaluates short-circuit branches lazily, and returns the original `.try()` error. [IR lowering](../src/compiler/ir.z) · [FFI check](../tests/bootstrap/zen_ffi_write.z)
- 🟢 **Verified text IR** · Immutable locals, literals, and simple calls pass through the shared body checker and the text IR verifier. The C writer emits initializer calls in source order even when their results are unused. [Body checker](../src/compiler/sema.z) · [Verifier](../src/compiler/ir_validate.zh) · [Linear fixture](../tests/bootstrap/zen_linear.z)
- 🟢 **Match-valued locals** · Boolean and optional matches share one selection IR path for non-owning results. The subject runs once, and only the selected arm runs. [Checked selection](../src/compiler/checked_body.zh) · [FFI check](../tests/bootstrap/zen_ffi_write.z)
- 🟢 **Return guards and endian assembly** · The Zen compiler checks a Boolean guard and its return type. It compiles the original `std.bytes.join_be` function with two byte parameters, widening, and nested bit operations. [Guard fixture](../tests/bootstrap/zen_guarded_byte_equals.z) · [Byte module](../std/bytes.z)
- 🟢 **Scalar loops and assignments** · The Zen compiler checks Boolean loop conditions, mutable scalar assignments, and lexical scope. [Loop example](../tests/bootstrap/zen_byte_loop.z)
- 🟢 **Record arguments for generic functions** · The C++ bootstrap specializes generic functions for named records and checks their ownership. [Specialization](../src/bootstrap/sema_generics.cpp)
- 🟢 **Checked function bodies** · `CheckedBody` owns separate typed vectors for expressions and statements. The C emitter matches on the stored variants. Each loop statement links to its checked body. [Checked body](../src/compiler/checked_body.zh) · [C emitter](../src/compiler/emit_c.z)
- 🟢 **Typed signatures and Span** · Callers borrow a `SignatureTable` and use `.at()` and `.len()`. The table and record layout pass build as separate objects. [Signature table](../src/compiler/signature_table.zh) · [Record layouts](../src/compiler/record_layouts.zh) · [Span fixture](../tests/bootstrap/zen_span_record.z)
- 🟢 **Header discovery** · Both compilers load an adjacent authored `.zh` and follow transitive imports in `--interfaces` mode. The maintained check links emitted C and rejects missing dependencies, qualified import names, and aliases that close cycles. [Discovery check](../tests/bootstrap/check-interface-discovery.sh)
- 🟢 **Records in module headers** · The Zen compiler reads public record layouts from the module’s own `.zh` and uses them in parameter types, return types, constructors, and field reads. [Span header](../tests/bootstrap/zen_span_record.zh)
- 🟢 **POSIX write binding** · Compile `write_slice: (usize, Slice<u8>) bool` through a checked C adapter. [VM fixture](../tests/bootstrap/zen_ffi_write.z)
- 🟢 **Private typed vector storage** · Signatures, sema, and the C emitter use the compiler's `Vector<T>` across modules. It owns its private byte buffer and count. [Storage interface](../src/compiler/storage.zh)
- 🟢 **One bounded constructor** · The Zen compiler checks the `Allocator` impl and emits a concrete `DynVec<LimitedAllocator>` from a small paired header. The VM ran the generated C and checked the empty block and stored allocator. [Bound checker](../src/compiler/impls.z) · [Specialization](../src/compiler/generics.z)
- 🟢 **Import the memory constructor** · The Zen-built compiler reads `std/mem.zh`, selects one `dyn_vec` specialization from the direct allocator-constructor argument, and checks the allocator impl across the two headers. The generated C returns an empty vector with its allocator state intact. [VM fixture](../tests/bootstrap/zen_imported_allocator.z)
- 🟢 **Read-only generic methods** · The Zen-built compiler specializes `vec.capacity()` from `Ptr<DynVec<LimitedAllocator>>` and emits a direct call with a shared pointer. The VM checks both an empty vector and a 128-byte allocation. [VM fixture](../tests/bootstrap/zen_imported_allocator.z)
- 🟢 **Typed record fields and forward layouts** · The Zen compiler resolves field types after collecting record names. It emits by-value dependencies first and rejects cycles. [Layout fixture](../tests/bootstrap/zen_record_layout.zh)
- ⚪ **Standard-library typed vectors** · Move the compiler's vector into the library and add support for owned elements.
- 🟢 **Tail matches and error propagation** · Single-expression Boolean, result, and tagged variant arms run only when selected. Both compilers propagate the original error from a selected arm. [Match rules](language-reference.md)
- ⚪ **Bigger programs** · Extend expression-valued matches and type, layout, and ownership parity. Port direct sibling implementation imports.
- 🟢 **Self-build through C** · All 26 Zen compiler modules and `std/mem` rebuild from Zen. The relinked compiler reproduces the module, runtime, and FFI C outputs byte for byte and passes the same C acceptance suite as the initial Zen compiler.

### Work we can start now

- 🟢 **Inline allocator body** · The C++ bootstrap pairs `SystemAllocator.impl` in `mem.z` with its method signature in `mem.zh`. [Allocator body](../std/mem.z)
- 🟢 **Stored allocator in DynVec** · The C++ bootstrap specializes the methods from `mem.zh`. VM checks show push and append using the stored allocator and preserving the bytes when growth fails. [DynVec bodies](../std/mem.zh) · [Memory test](../tests/bootstrap/mem_client.z)
- 🟢 **Memory trait headers** · The Zen compiler distinguishes traits from records and checks the method declarations used by `std.mem`. [Trait check](../src/compiler/signature_records.z)
- 🟢 **Build `std.bytes` with the Zen compiler** · `make check-zen-compiler` builds the whole module from its `.z` and `.zh` and exercises all three exports.
- 🟢 **Owned Block layout** · The Zen compiler emits a nullable byte pointer for `Res<OwnedPtr<u8>>` fields and checks whole-record moves and read-only call borrows. [Ownership checker](../src/compiler/ownership.z)
- 🟢 **Paired impl bodies** · The Zen compiler matches impl methods across `.zh` and `.z`, checks trait signatures, and emits calls using the receiver and method name. [Impl pairing](../src/compiler/impls.z)
- 🟢 **Optional record results** · The Zen compiler emits a presence flag for `Res<Block>`, distinguishes an absent result from a present empty block, and tracks a moved owner through the result. [Block fixture](../tests/bootstrap/zen_owned_block.z)
- 🟢 **Owned two-case results** · The Zen compiler checks `Res<T, E>` for named record payloads and exhaustively matches both cases at a function's tail. The VM checks that both cases preserve the allocation and that dropping either payload is rejected. [Result fixture](../tests/bootstrap/zen_owned_block.z)
- 🟢 **Borrowed byte fields** · A record can hold a slice supplied by the caller. Scoped heap views require immediate use, and pointer replacement rejects records that contain borrowed byte fields, including through nested records. [Cst escape fixture](../tests/bootstrap/reject_cst_escape.z)
- 🟢 **Zen-built syntax module** · Sema validates typed integer constant groups and resolves their members before C emission. The acceptance tests link the real syntax module emitted by Zen and exercise row validation, child lookup, and span decoding. [Syntax checks](../tests/bootstrap/check-zen-compiler.c)
- 🟢 **String constant groups** · The Zen compiler validates literals, preserves their source across interfaces, and emits their decoded byte lengths. The FFI check writes an embedded zero from a named constant. [FFI fixture](../tests/bootstrap/zen_ffi_write.z)
- 🟢 **Zen-built diagnostics module** · Sema checks exhaustive matches on payload-free variants. The generated module preserves the bootstrap tag layout, diagnostic bytes, and source spans. [Diagnostics](../src/compiler/diagnostic.z)
- 🟢 **Zen-built storage module** · The concrete growth functions specialize the imported allocator and keep the bootstrap C ABI. The relinked compiler reproduces the storage C. [Storage](../src/compiler/storage.z)
- 🟢 **Zen-built impl checker** · The compiler resolves concrete declarations from both sibling interfaces and constructs payload-free diagnostic variants. The relinked compiler reproduces the impl checker C and rejects a missing method body. [Impl checker](../src/compiler/impls.z)
- 🟢 **Zen-built specialization selector** · The relinked compiler reproduces the generics and allocator C and rejects a missing `Allocator` bound. [Generics](../src/compiler/generics.z)
- 🟢 **Zen-built import resolver** · The relinked compiler reproduces the imports and allocator C. Missing modules, unknown exports, and duplicate imports report the requesting header's path. [Imports](../src/compiler/imports.z)
- 🟢 **Build `std.mem` with the Zen compiler** · The standalone library registers bounded declarations and emits its concrete allocator and release functions. The VM checks aligned allocation, empty blocks, invalid layouts, and release through the real host shim. [Memory check](../tests/bootstrap/check-zen-compiler.c)
- 🟢 **Reserve with the Zen-built compiler** · The compiler specializes `std.mem` for `LimitedAllocator`. The VM checks that growth preserves the bytes and a refused allocation returns the original vector. [Reserve test](../tests/bootstrap/check-zen-compiler.c)
- 🟢 **Push and append with the Zen-built compiler** · The VM checks that push returns the original vector after failed growth and that mutable append restores it through the receiver. [Growth checks](../tests/bootstrap/check-zen-compiler.c)
- 🟢 **Byte writer experiment** · One Zen entry point writes to memory or a file descriptor and reports progress on failure. `make check-byte-writer` covers a nonblocking short write and retry. [Writer](../experiments/byte-writer/writer.z)
- 🟢 **Airlock experiment** · `make check-airlock` searches the finite state model and replays the shortest failure. Checked IR execution remains pending. [Checker](../experiments/airlock/airlock.cpp)

### What you can use today

- 🟢 **C++ bootstrap** · Tree-sitter, AST, type and ownership checks, validated IR, C output, and `.zh` interfaces. The C path builds native executables in the Linux VM.
- 🟢 **Builds** · `Package.z` builds and tests executables and static libraries. One executable can link several local libraries and include C or C++ sources.
- 🟢 **Memory, bytes, and FFI** · Aligned allocation, owned blocks, `DynVec` with failure recovery, scoped byte slices, endian reads, UTF-8 validation, and C bindings for chunked file I/O and Tree-sitter.
- 🟢 **Mutable append** · A named mutable `DynVec` keeps ownership across `append`. The call returns an optional error, and Sema rejects a source slice borrowed from the same vector. [Memory interface](../std/mem.zh)
- 🟢 **Checks** · Exhaustive byte tests and rejection tests for invalid programs.

### What’s still open

- ⚪ **Builds and stdlib** · Transitive library dependencies, separate products, incremental `build.z` steps and pinned packages. Generic vectors, writable views, arenas, a validated text type, string builders, and file APIs.
- ⚪ **Runtime and apps beyond the first milestone** · Capability-based I/O, portable FFI, UI, and numerical and tensor libraries.
- ⚪ **Laws** · Typed laws, a finite-state checker, and checked IR rewrites and iterator fusion.

**Targets are parked.** The self-hosting rebuild uses the C backend.
