# Zen bootstrap review

**A previous Zen compiler can rebuild Zen, including its public interfaces and backend registry. Both compilers build and test local packages.**

Start with [packages and separate compilation](#packages-and-separate-compilation). The [starter](../zen-starter/) is the smallest shared example. Both compilers can turn its two modules into a working program. The [package test](../tests/compiler/check-package.sh) runs the manifest through both drivers. The [starter test](../tests/compiler/check-starter.sh) also checks explicit compilation and linking through each native path.

## Compiler file table

| Follow one program | C++ seed | Zen |
| --- | --- | --- |
| Load files and imports | [Driver](../src/stage0/driver.cpp) | [Entry](../src/compiler/main.z) · [File driver](../src/compiler/file_driver.z) · [Catalog](../src/compiler/catalog_driver.z) · [Batch driver](../src/compiler/batch_driver.z) · [Imports](../src/compiler/imports.z) · [Compilation](../src/compiler/compiler.z) |
| Read declarations and bodies | [AST](../src/stage0/ast.cpp) | [Module AST](../src/compiler/ast_module.z) · [Declaration readers](../src/compiler/ast.z) · [Bodies](../src/compiler/ast_body.z) |
| Resolve names and types | [Declarations](../src/stage0/sema.cpp) | [Signatures](../src/compiler/signatures.z) · [Layouts](../src/compiler/record_layouts.z) |
| Check the body and who owns its bytes | [Expressions](../src/stage0/sema_expr.cpp) · [Ownership](../src/stage0/sema_ownership.cpp) | [Expressions](../src/compiler/sema_expr.z) · [Ownership](../src/compiler/sema_ownership.z) |
| Order and verify operations | [Lowering](../src/stage0/ir.cpp) · [Checks](../src/stage0/ir_validate.cpp) | [Lowering](../src/compiler/lower.z) · [Control flow](../src/compiler/lower_control.z) · [Verified values](../src/compiler/ir.z) |
| Write the result | [C](../src/stage0/emit_c.cpp) · [Headers](../src/stage0/emit_header.cpp) | [Headers](../src/compiler/emit_header.z) · [Emission](../src/compiler/emission.zh) · [Tested outputs](target-coverage.md) |
| Build the package | [Package driver](../src/stage0/package.cpp) | [Package command](../src/compiler/package_command.z) · [Build program](../src/compiler/package_builder.z) · [Manifest and build plan](../src/compiler/package.z) · [Native batch](../src/compiler/native_driver.z) |

`make check-zen-self-build` compares two generations of C. `make check-zen-mac` does the same for assembly and direct Mach-O objects on Apple silicon, then compares the two linked compilers byte for byte. It also runs `make check-zen-mac-link`, which regenerates the interfaces, registry, objects and executable twice with Zen. Matching generations can reproduce the same bug. Use `make check-zen-targets` to check results and traps against expected answers.

## Compiler boundary checklist

A row passes when both compilers meet its stated condition through the normal entry point. Narrow rows describe the exercised forms. Broader rows track the remaining work separately.

| Boundary | Pass condition | Pass? |
| --- | --- | --- |
| Source to interface graph | With `--interfaces DIR`, both find an adjacent authored `.zh`, resolve imports reachable from it, and produce C that passes the same transitive-record ABI test. | ✅ · [Discovery check](../tests/compiler/check-interface-discovery.sh) |
| Invalid interface graph | A missing transitive dependency, a qualified module name, and an alias cycle all fail with exit 1 and empty C output. The cycle points to the import that closes it. | ✅ · [Discovery check](../tests/compiler/check-interface-discovery.sh) |
| Zen interface discovery | Positional input and stdin with `--header` produce identical C for the graph fixture using `--interfaces DIR`. | ✅ · [Discovery check](../tests/compiler/check-interface-discovery.sh) |
| Sibling implementations | A positional input resolves a direct, standalone sibling `.z` and its private helpers. Explicit `--interfaces` keeps separate linkage. | ✅ · [Module checks](../tests/compiler/check-module-imports.sh) |
| Parse diagnostics | Malformed source and headers report their owning file and byte range. Both preserve zero-width missing-token ranges. Zen reports CST capacity separately. | ✅ · [Discovery check](../tests/compiler/check-interface-discovery.sh) |
| Function bodies to sema | Calls, literals, and locals reach the shared checked-body representation with their source spans. | ✅ · [Body checker](../src/compiler/sema.z) · [FFI fixture](../tests/compiler/zen_ffi_write.z) |
| Typed record declarations to registration and layout | Names, visibility, specialization metadata, and typed fields pass through `RecordDeclarationAst` to record registration and layout checking. | ✅ · [Record AST](../src/compiler/ast.z) · [Record registration](../src/compiler/signature_records.z#L53) |
| AST to sema | Check functions, methods, parameters, expressions, patterns and statements using typed syntax nodes. | ✅ · [Body AST](../src/compiler/ast_body.z) · [Callable AST](../src/compiler/ast.z) |
| AST-only semantic analysis | Import resolution, generic specialisation, trait checks, FFI binding, layout and header generation consume AST nodes and source spans. | ✅ · `make check-ast-boundary` · [Import and generic tests](../tests/compiler/check-ast-sema.sh) |
| Sema to layout and type checks | Both check forward record references, layout cycles, and typed arguments and results for the same supported fixtures. | ✅ · [Record and layout checks](../tests/compiler/check-zen-compiler.c) |
| Ownership across calls | Both check that byte views stay within their call, reject a conflicting owner move, and report escaping views at the origin. | ✅ · [Shared view tests](../tests/compiler/check-scoped-borrows.sh) |
| Owner reassignment | Both accept reassignment after consuming the previous value, including repeated loop updates. Overwriting a live owner and moving one on only a loop backedge both fail. | ✅ · [Owned-block fixture](../tests/compiler/zen_owned_block.z) · [Overwrite rejection](../tests/compiler/reject_live_owner_overwrite.z) · [Loop rejection](../tests/compiler/reject_loop_owner_move.z) |
| Checked linear body to verified IR | Both lower calls and returns in evaluation order, establish operand types and definitions before emission, and emit the correct FFI output. | ✅ · [IR lowering](../src/compiler/lower.z) · [FFI fixture](../tests/compiler/zen_ffi_write.z) |
| Boolean return guards to verified IR | Supported payload-free Boolean guards branch on one condition evaluation and run ordered calls only along the selected exit path. The generated C passes the FFI trace test, and the text IR prints the guard and ordered call operands. | ✅ · [Ordered calls fixture](../tests/compiler/zen_ir_ordered_calls.z) |
| Checked control flow to verified IR | All supported branches, loops, and exits reach the Zen C emitter through verified control flow. | ✅ · [Control-flow IR](../src/compiler/lower_control.z) · `make check-zen-control-flow` |
| C emission | Both emitters consume IR for control flow and expression evaluation. | ✅ · The Zen emitter uses checked expressions as value operands. |
| Transitive record diagnostics | An invalid record field type in a transitive `.zh` names that file with its local byte range. | ✅ · [Bad-type check](../tests/compiler/check-interface-discovery.sh) |
| Imported generic body diagnostics | An invalid generic body reports the defining `.zh` and its local byte range in explicit and discovered Zen imports. | ✅ · [Discovery check](../tests/compiler/check-interface-discovery.sh) |
| General imported diagnostics | Interface and instantiation errors name the defining file and local byte range for declarations, methods, trait bounds and generic helpers, including shared batch catalogs. | ✅ · [Imported types, methods, traits and specializations](../tests/compiler/check-ast-sema.sh) |
| Generated public interface | Both emit an importable `.zh` from checked exports. | ✅ · [Header generation](../src/compiler/emit_header.z) · [Separate caller test](../tests/compiler/check-zen-interfaces.sh) |
| Full IR text | The Zen text and C writers consume the same lowered body. The dump shows loop backedges, match arms, and error propagation. | ✅ · `make check-zen-ir` |
| Standalone file output | `-o` writes C or IR to a regular file. Rejected compiles preserve prior output, and destinations that alias a source or dependency are rejected. | ✅ · [IR checks](../tests/compiler/check-zen-ir.js) · [C and alias checks](../tests/compiler/check-interface-discovery.sh) |
| Public interfaces | A Zen-built compiler reproduces every compiler interface. | ✅ · [Checks](../tests/compiler/check-zen-interfaces.sh) |
| Packages | Both drivers read `build.z` or `Package.z` and resolve explicit package imports. | ✅ · `make check-package-link check-host-buffer` |
| Self-build | Zen builds all compiler modules and `std/mem`. The final link uses the Zen-built objects and native support. | ✅ · [Link recipe](../Makefile) |
| Native fixed point | A previous Zen binary rebuilds every compiler input, assembles the registry and links a reproducible Mac executable. | ✅ · `make check-zen-mac-link` · [Tests](../tests/compiler/check-mac-link.sh) |
| Generated-C fixed point | The relinked Zen compiler reproduces the generated C for all compiler modules, `std/mem`, and the ordered FFI fixture byte for byte. | ✅ · `make check-zen-self-build` |
| Rebuilt compiler acceptance | Both Zen builds pass the same C acceptance suite, paired-header check, and exact rejection checks. | ✅ · `make check-zen-compiler` |

### Remaining differences

| Area | Current boundary |
| --- | --- |
| 🟡 Sibling imports | Direct, standalone `.z` modules work. With an authored sibling `.zh`, use `--interfaces` and link the implementation separately. Both compilers reject nested sibling imports. |
| 🟡 Imported diagnostics | Supported imported signatures, methods and specialization failures carry the defining location. An unsupported unbounded generic import can still produce “unknown function” at the call. |
| 🟡 Scoped views | The ownership checks use shared record and byte-view examples. The self-hosted compiler stops at the local `Vec` declaration in [the slice escape case](../tests/compiler/reject_slice_escape.z) before checking its lifetime. |
| 🟡 Generic and trait syntax | Private implementation aliases and [local scalar generics](../tests/compiler/modules/masks.z) still require the seed. |

Run `./dev/vm shell make check-interface-discovery` for the three-compiler comparison. Each generated C program returns the transitive field value `42`. The rejection checks cover output aliases, syntax errors in transitive headers, and semantic error ranges in imported records and generic bodies.

`make check-zen-compiler` runs harnesses in `build/` and `build/relinked/`. Each harness uses C inputs emitted by its own compiler. They share the C test driver, native host shims, and the C++-built `masks` module and header used to check interop. Discovery and IR checks also run against both Zen builds. [Build and checks](../Makefile)

## Packages and separate compilation

- [ ] [`build-design.md`](build-design.md) and [`Package.z`](../tests/compiler/Package.z) — Review target dependencies and [project imports](build-design.md#project-imports).
- [ ] [`package.hpp`](../src/stage0/package.hpp) and [`package.cpp`](../src/stage0/package.cpp) — Follow dependency resolution, separate compilation, and the test command.
- [ ] [`spans.z`](../tests/compiler/modules/spans.z), [`spans.expected.zh`](../tests/compiler/modules/spans.expected.zh), and [`span_caller.z`](../tests/compiler/modules/span_caller.z) — Follow the library implementation, its expected public interface, and the caller that reads `make_span(...).begin`.
- [ ] [`Makefile`](../Makefile) and [`check-package-link.c`](../tests/compiler/check-package-link.c) — Check the separate object builds, the unresolved call in the caller object, and the result after linking the archive.
- [ ] [`driver.cpp`](../src/stage0/driver.cpp#L132) and [`ast.cpp`](../src/stage0/ast.cpp#L519) — Follow `.zh` resolution and how an exported signature becomes an AST function with an absent body.
- [ ] [`sema_types.cpp`](../src/stage0/sema_types.cpp#L163), [`ir.cpp`](../src/stage0/ir.cpp#L11), and [`emit_c.cpp`](../src/stage0/emit_c.cpp#L222) — Follow signature checking through lowering to the C declaration.

## Hand-written compiler

| File | Status | Review focus |
| --- | --- | --- |
| [`diagnostic.hpp`](../src/stage0/diagnostic.hpp) | Revisit | Source diagnostics were reviewed. Check the new driver and I/O codes. |
| [`diagnostic.cpp`](../src/stage0/diagnostic.cpp) | Open | Central source and driver messages, source excerpts, and `fail_internal()`. Check the width naming in the `u8` and `u16` range messages. |
| [`primitives.hpp`](../src/stage0/primitives.hpp) | Reviewed | Primitive IDs, scalar metadata, and the width-safe range check. |
| [`primitives.cpp`](../src/stage0/primitives.cpp) | Revisit | Review the new compile-time enum coverage and checked lookup by ID. Name uniqueness still applies per primitive kind. |
| [`grammar.js`](../grammar.js) | Discussed | Seen earlier. The current grammar accepts a numeric argument in `Vec<u8, N>`. |
| [`ast.hpp`](../src/stage0/ast.hpp) | Revisit | Tagged declarations, qualified constructor calls, and case-pattern spans. |
| [`ast.cpp`](../src/stage0/ast.cpp) | Revisit | Declaration collection and the scope of the destructured payload. |
| [`sema.hpp`](../src/stage0/sema.hpp) | Revisit | Checked variant types and their definition table. |
| [`sema.cpp`](../src/stage0/sema.cpp#L494) | Revisit | Follow the module passes from imports and signatures through body and ownership checks. |
| [`sema_types.hpp`](../src/stage0/sema_types.hpp), [`sema_types.cpp`](../src/stage0/sema_types.cpp) | Open | Resolve declared types, function signatures, and native ABI types. |
| [`sema_generics.hpp`](../src/stage0/sema_generics.hpp), [`sema_generics.cpp`](../src/stage0/sema_generics.cpp) | Open | Bind generic arguments, reuse concrete functions, and schedule their bodies for checking. |
| [`sema_body.hpp`](../src/stage0/sema_body.hpp) | Revisit | Scope stack, local binding mutability, and tagged pattern checks. |
| [`sema_body.cpp`](../src/stage0/sema_body.cpp) | Revisit | Look up names from inner to outer, and check the loop condition before pushing the body scope. |
| [`sema_expr.cpp`](../src/stage0/sema_expr.cpp) | Revisit | Verify constructor arguments, pattern tags, and payload scope. |
| [`overloaded.hpp`](../src/stage0/overloaded.hpp) | Reviewed | The shared helper for visiting variants. |
| [`ir.hpp`](../src/stage0/ir.hpp) | Revisit | IR types, lower and write entry points, and private access for the writers. |
| [`ir.cpp`](../src/stage0/ir.cpp) | Revisit | This file now handles lowering and calls validation after lowering the module. |
| [`ir_validate.cpp`](../src/stage0/ir_validate.cpp) | Up next | Tagged operands and the payload register defined only in the matching arm. |
| [`ir_write.hpp`](../src/stage0/ir_write.hpp) | Open | Text IR writer interface and the syntax and operand formatting shared by both writers. |
| [`ir_write.cpp`](../src/stage0/ir_write.cpp) | Revisit | Text IR, batched indentation, output dispatch, and unsigned C literals above `INT64_MAX`. |
| [`emit_c.hpp`](../src/stage0/emit_c.hpp) | Open | C emitter interface and private helpers for the prelude, functions, and instructions. |
| [`emit_c.cpp`](../src/stage0/emit_c.cpp) | Open | C declarations and instruction visitor. Check slice bounds, shift width, and the single prelude scan for required types and headers. |
| [`main.cpp`](../src/stage0/main.cpp) | Revisit | The smaller argument parser, help, and exception reporting. |
| [`driver.hpp`](../src/stage0/driver.hpp) | Open | Typed arguments passed from the CLI to the compiler driver. |
| [`driver.cpp`](../src/stage0/driver.cpp) | Open | Parse → check → lower → write, and file I/O. |
| [`Makefile`](../Makefile) | Open | How the generated parser, C++ compiler, and maintained tests are built. |

Review generated Tree-sitter output by checking regeneration from [`grammar.js`](../grammar.js) and parsing representative Zen files. [`src/parser.c`](../src/parser.c), [`src/grammar.json`](../src/grammar.json), and `src/node-types.json` (generated on demand) are generator outputs.

### Error model notes

- The bootstrap reports invalid source as a `Diagnostic` with a code and span. `InternalErrorCode` identifies compiler invariant failures.
- The [planned Zen result types](language-reference.md#results-traps-and-bytes) give running programs `Res<T, E>` for recoverable errors and `Res<T>` for an optional value. Operations such as out-of-bounds indexing trap.

## Maintained checks

Keep a case when it catches a failure that the other checks would miss. Use the runnable examples to cover ordinary language behavior and prune standalone probes when those examples cover them. Reuse the separate-link check for the first package build.

| File | Status | Review focus |
| --- | --- | --- |
| [`zen_primitives.z`](../tests/compiler/zen_primitives.z) | Open | What each positive probe actually exercises. |
| [`check-primitives.c`](../tests/compiler/check-primitives.c) | Discussed | How the smoke test links and runs emitted functions. |
| [`check-primitives.sh`](../tests/compiler/check-primitives.sh) | Discussed | Exit status, diagnostic matching, and output checks. |
| [`reject_slice_receiver.z`](../tests/compiler/reject_slice_receiver.z) | Open | A scalar cannot be borrowed with `.slice()`. |
| [`reject_slice_escape.z`](../tests/compiler/reject_slice_escape.z) | Open | Reject returning a local borrow through a forwarding call. |
| [`reject_integer_width.z`](../tests/compiler/reject_integer_width.z) | Open | A parsed literal can still exceed its expected type. |
| [`reject_integer_overflow.z`](../tests/compiler/reject_integer_overflow.z) | Open | A literal beyond 64 bits is rejected. |
| [`reject_optional_scope.z`](../tests/compiler/reject_optional_scope.z) | Open | A `.Some` payload name is unavailable in the `.None` arm. |
| [`reject_variant_missing_arm.z`](../tests/compiler/reject_variant_missing_arm.z) | Open | An expression match must cover both variant cases in the bootstrap. |
| [`reject_immutable_rebind.z`](../tests/compiler/reject_immutable_rebind.z) | Open | An immutable local rejects assignment. |
| [`reject_assignment_type.z`](../tests/compiler/reject_assignment_type.z) | Open | Assigning a Boolean to an inferred `usize` requires an explicit conversion. |
| [`reject_loop_scope.z`](../tests/compiler/reject_loop_scope.z) | Open | A declaration inside a loop body goes out of scope at its closing brace. |
| [`reject_native_argument.z`](../tests/compiler/reject_native_argument.z) | Open | Sema rejects a call whose argument does not match its C binding declaration. |
| [`reject_immutable_native_buffer.z`](../tests/compiler/reject_immutable_native_buffer.z) | Open | A C write buffer requires a named mutable byte vector. |

Run the maintained checks from the project root.

```sh
./dev/vm shell make check-primitives
./dev/vm shell make check-host-file
./dev/vm shell make check-host-parse
./dev/vm shell make check-host-buffer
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

## Next compiler work

1. Compare diagnostics as well as exit codes. In [the escaping slice case](../tests/compiler/reject_slice_escape.z), Zen stops at `Vec` with “unknown function” before it can diagnose the lifetime error.
2. Test the [runtime design](runtime-design.md) with a bounded mailbox. Show which side owns the bytes after delivery, refusal and close.

Review one file at a time. **Discussed** marks an earlier conversation. **Reviewed** requires confirmation for the current file. **Revisit** flags a later change.
