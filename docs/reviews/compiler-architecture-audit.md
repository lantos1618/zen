# Zen compiler architecture audit

14 December 2026 · Apple silicon · [Host and compiler cleanup](#host-and-compiler-cleanup) · [Previous pass](#implementation-results) · [Baseline audit](#source-budget)

**Remove repeated decisions first.** Keep searchable Zen names, literal diagnostics, explicit types and readable backend switches. A search for `BinaryOp.Add`, `DuplicateRecordField` or `Output.Wat` should still lead to the rule or implementation. Shorter identifiers, packed source strings and moving code into generators get no credit here.

## Host and compiler cleanup

The previous pass ended at 183,036 compiler tokens. This pass removed **578** before changing the host and backend interfaces. The three optimizations added in the previous pass now cost **715** tokens relative to their original baseline, down from 1,159. The remaining 134 tokens came from adjacent cleanup.

| Change | Compiler token delta |
| --- | ---: |
| Reuse record metadata and simplify field lookup and constructor checks | −321 |
| Simplify the lazy JS layout cache | −71 |
| Consolidate optional type lookup and derived type scanning | −52 |
| Share the storage fill loop | −56 |
| Remove checker transfers and simplify lowering | −78 |
| Move grammar spellings into [Zen](../../src/compiler/cst_snapshot.z) | +1,198 |
| Add [target OS selection](../compiler-reference.md#target-os-and-foreign-calls) and checks | +751 |
| Split the Mac backend, declare its interfaces and separate instruction selection | +597 |
| Move [SourceBuffer](../../src/compiler/source_buffer.z) from the host directory | +313 |
| Check C pointer signatures for direct libc calls and simplify SHA-256 ownership | +75 |
| **Total for src/compiler** | **+2,356 (+1.29%)** |

The final 78 compiler files contain **185,392** tokens. The [memory interface](../../std/mem.zh) shrank from 2,235 to 2,188 tokens. Moving the allocator into [Zen](../../std/mem.z) brought the two memory files together from 2,507 to 2,701. The host directory fell from 20,125 to 15,151 source bytes, including the move of `SourceBuffer`. The signed `-O2` compiler grew from 1,268,064 to 1,284,032 bytes.

### Why three signature views remain

The expression checker, checked body and lowered IR body each need read access to the same nine buffers. Each view costs 584 bytes on this Mac. The signature table owns the buffers and outlives the views. The language rejects borrowed pointer fields. Passing a single table through 169 parameter lists added 1,073 tokens in a separate build. The current [body checker](../../src/compiler/sema.z) constructs and consumes its fields locally, eliminating two additional 1,032-byte transfers per checked function in the generated ARM64.

### Verification

On frozen inputs, all 53 Mach-O objects and 56 interfaces matched byte for byte. Of 1,932 comparisons across outputs and optimization levels, six C files changed only in compile-time pointer type assertions for libc. All diagnostics matched. On the current tree, all 48 [target probes](../target-coverage.md) passed on seven paths at each of `-O0`, `-O1` and `-O2`. The JS compiler reproduced 54 modules and the Mac compiler reproduced its signed executable across three generations at each level. Linux checks included the compiler, runtime, package, host, registry and interface tests.

The C Tree-sitter bridge and Zen tag mapping matched the former C++ implementation across 194 inputs and 195,876 snapshot rows. The comparison included error spans and separate checks for null pointers and output capacity.

### Timings after the host changes

Median milliseconds on Apple silicon at `-O2`. Each compiler rebuilt its own source tree with the [direct launcher](../../dev/zen-native). The build timer includes process launch, compilation, linking and signing. Output checks ran after the timer. The emission tests used identical source files for both compilers. The two vector tests measure thread CPU time inside the running program.

| Workload | Runs each | Before | After |
| --- | ---: | ---: | ---: |
| Same warm compiler, cached host objects, individually interleaved | 40 | 73.79 | 74.99 |
| Same warm compiler, cached host objects, batches of ten | 40 | 73.02 | 78.63 |
| Newly built compiler, warmed before timing, cached host objects | 6 | 89.09 | 98.74 |
| Newly built compiler, first launch, cached host objects | 6 | 339.32 | 332.23 |
| Newly built compiler, first launch, rebuild host objects | 6 | 289.75 | 290.57 |
| 1,024 fields, reversed constructor, WAT output | 20 | 12.21 | 11.84 |
| 53 modules to C, six workers | 20 | 104.40 | 103.57 |
| 53 modules to JS, six workers | 20 | 94.53 | 95.35 |
| 250,000 eight-byte vector appends | 20 | 6.22 | 6.61 |
| 250,000 single-byte vector pushes | 20 | 4.85 | 5.01 |

In the individually interleaved series all 40 new builds finished under 100 ms. The new compiler was faster in 14 pairs and the median paired change was +1.41 ms. The wide-record speedup from the previous pass held. The warm self-build and vector operations were slower. A newly built compiler still exceeds the 100 ms goal on first launch.

## Implementation results

The following results describe the previous pass, before the host changes above.

The 74 compiler files went from **183,750 to 183,036 source tokens** (−714, −0.39%) and from 843,118 to 837,512 bytes. Physical lines rose from 17,302 to 17,356. The signed `-O2` compiler stayed at 1,268,064 bytes. The public [Backend](../../src/compiler/backend.zh) contract is unchanged.

| Change measured between source snapshots | Token delta |
| --- | ---: |
| [WAT](../../src/compiler/emit_wat.z) relies on verified assignments and one pass over values | −161 |
| [BinaryOp](../../src/compiler/primitives.zh) carries ordinary operators from AST decoding through sema | −176 |
| [Generic specialization](../../src/compiler/sema_generics.z) reuses aggregate lookup | −76 |
| [Callable signatures](../../src/compiler/signature_entries.z) skip the intermediate row and unused name | −288 |
| [ExpressionChecker](../../src/compiler/sema_expr.z) and [CheckedBody](../../src/compiler/sema_checked_body.z) carry the signature view through checking, ownership and lowering | −1,075 |
| [Mach-O](../../src/compiler/emit_macho_object.z) and source text helper cleanup | −97 |
| **Total simplifications** | **−1,873** |
| [Wide record index](../../src/compiler/signature_records.z) and constructor slot checks | +742 |
| [JS byte layouts](../../src/compiler/emit_js.z) built on first use and released with the backend | +389 |
| [Optional type lookup](../../src/compiler/signature_table.z) stored on the payload slot | +28 |
| **Total additions for lookup and layout reuse** | **+1,159** |

### Work on identical input

The old and new compilers produced identical C, JS and Mach-O outputs for the same 53 modules, including all 56 interfaces. The counters below use those frozen inputs and the [wide record case](#wide-records). The wide case counts every call to `same_name_in` in the compile, including calls outside record handling. The baseline table further down counts three specific loops.

| Operation | Before | After |
| --- | ---: | ---: |
| Name comparisons for 1,024 fields | 1,054,799 | 8,574 |
| Previously supplied slots scanned for that constructor | 523,776 | 0 |
| JS layout tables built for 155 conversions | 155 | 25 |
| JS record layouts visited | 10,688 | 1,877 |
| C calls to `matches_derived_type` | 158,141 | 64,357 |
| Extra calls in C compared with JS | 86,588 | 0 |
| Signature views for 2,764 functions | 2,764 | 8,292 |

The checker, checked body and lowered body each receive a read-only descriptor. They share the nine backing buffers. Each type slot gains one `TypeId`. Each checked field gains two `usize` links, including fields on small records. Records with at least 16 fields use the index and a temporary slot per field for each active constructor. The [collision regression](../../tests/compiler/check-wide-declarations.sh) covers matching by spelling and both kinds of duplicate. Small records keep linear lookup.

### Wall time

Median milliseconds on the same Mac at `-O2`. The [Zen runner](../../dev/bench/main.z) measures the [direct build](../../dev/zen-native) from process launch through signing and checks the executable after timing. Each compiler rebuilt its own sources. The separate emission tests used identical inputs and compared the generated files after each run.

| Workload | Runs each | Before | After |
| --- | ---: | ---: | ---: |
| Same warm compiler, cached host objects, individually interleaved | 40 | 79.21 | 78.96 |
| Same warm compiler, cached host objects, batches of ten | 40 | 80.88 | 79.24 |
| Newly built compiler, warmed before timing, cached host objects | 6 | 86.40 | 86.08 |
| Newly built compiler, first launch, cached host objects | 6 | 307.94 | 283.27 |
| Newly built compiler, first launch, rebuild host objects | 6 | 291.67 | 290.49 |
| 1,024 fields, reversed constructor, WAT output | 20 | 30.77 | 14.21 |
| 53 modules to C, six workers | 20 | 114.51 | 110.72 |
| 53 modules to JS, six workers | 20 | 100.32 | 98.90 |

Individual builds alternated old, new, new, old. The new version won 18 of 40 pairs. Its median paired difference was +0.65 ms and 39 builds finished under 100 ms. Treat normal self-build time as unchanged. The clearest speedup was the wide constructor. The smaller C and JS timing differences need more samples.

### Checks and remaining repetition

- All seven outputs passed 48/48 probes at each of `-O0`, `-O1` and `-O2`. Across 1,932 comparisons, output, diagnostics and exit status matched, including 39 existing unsupported WAT cases.
- Three generations matched within each optimization level and passed strict signature checks. Both bootstraps, Mac linking and Linux package and registry tests passed. Linux generated-C coverage reached 171/171 functions and 1,331/1,340 lines.
- Repeating the 24-token scan below found 50 spans covering 1,517 repeated tokens, down from 58 and 1,753. Cross-file repetition fell from 734 to 623 tokens. The longest remaining match is 73 tokens at the start of [assembly emission](../../src/compiler/emit_mac_arm64.z#L1462) and [object emission](../../src/compiler/emit_mac_arm64.z#L1489). Both check layout allocation and select instructions. The two writers then own different resources. Count the cost of a shared selection helper and its error path before merging them.

## Source budget

The rest of the audit records the pre-change compiler. Names, line numbers, counts and estimates below refer to that snapshot.

The project's Tree-sitter grammar parsed all 74 `.z` and `.zh` files in [src/compiler](../../src/compiler/). The count includes each nonempty leaf except comments. This matches the [previous cleanup](compiler-cleanup.md#follow-up-on-the-five-emitters-and-shared-code). It excludes host code, generated output, tests, docs and the standard library.

| Area | Files | Tokens | Share |
| --- | ---: | ---: | ---: |
| C, ARM64, IR, JavaScript and WAT writers | 5 | 46,602 | 25.36% |
| Signatures and record layouts | 12 | 37,137 | 20.21% |
| Semantic analysis, checked bodies and ownership | 6 | 28,814 | 15.68% |
| Input, AST, imports, generics and header projection | 14 | 25,771 | 14.03% |
| Native layout, instruction encoding, linking and signing | 9 | 19,501 | 10.61% |
| Driver, backend contract, registry, artifacts and output helpers | 14 | 12,150 | 6.61% |
| Operands, IR, lowering, validation and optimization | 7 | 10,766 | 5.86% |
| Primitives, storage, index and diagnostics | 7 | 3,009 | 1.64% |
| **Total** | **74** | **183,750** | **100%** |

The five largest files are [emit_mac_arm64.z](../../src/compiler/emit_mac_arm64.z) at 16,009, [sema_expr.z](../../src/compiler/sema_expr.z) at 14,469, [emit_c.z](../../src/compiler/emit_c.z) at 13,283, [signature_records.z](../../src/compiler/signature_records.z) at 9,397 and [emit_wat.z](../../src/compiler/emit_wat.z) at 7,572. Together they account for 60,730 tokens.

A scan inside function bodies found 58 repeated spans covering 1,753 tokens beyond their first appearances, including 734 across files. The scan kept names and literals exact, excluded signatures and comments, and greedily selected longest matches of at least 24 tokens without counting a copied token twice. At 16 tokens the count rose to 7,469, including many ordinary loop and guard fragments. Many matches would need replacement code. A 20% cut would require 36,750 tokens. The scan gives no basis to promise that reduction.

## Where the previous 1,453 tokens went

The earlier figure was the **net** change outside the five writers. The rest of the compiler added 2,021 tokens across eleven files and removed 568 across six others.

| Files | Change |
| --- | ---: |
| [signature_table.z](../../src/compiler/signature_table.z) | +1,048 |
| [main.z](../../src/compiler/main.z) | +312 |
| [ir.z](../../src/compiler/ir.z) | +245 |
| [emit_macho_object.z](../../src/compiler/emit_macho_object.z) | +106 |
| [storage.zh](../../src/compiler/storage.zh) | +101 |
| `signature_types.zh` and [signature_types.z](../../src/compiler/signature_types.z) | +93 and +29 |
| [apple_abi.z](../../src/compiler/apple_abi.z) and [record_layouts.z](../../src/compiler/record_layouts.z) | +53 and +25 |
| [ir_optimize.z](../../src/compiler/ir_optimize.z) and [ir_optimize.zh](../../src/compiler/ir_optimize.zh) | +6 and +3 |
| `signature_imports.z`, `emit_arm64_code.z`, `signature_records.z` | −204, −134, −97 |
| `compiler_text.z`, `signatures.z`, `signature_imports.zh` | −91, −22, −20 |
| **Net outside the five writers** | **+1,453** |
| Five writers | −1,795 |
| **Net across all compiler files** | **−342** |

### Ownership of the nine signature buffers

```text
load_signatures → SignatureBuilder owns mutable records
  → info() records counts before any detach
  → CompilerEnv.compile holds nine owning vectors
      entries, parameters, constants, buckets, links, nodes, fields, order, flags
  → compile_view borrows initialized slices
      → borrow_table creates typed read-only Rows<T>
      → check_body → resolve_emits → lower_body → optimize_body
      → LoweredBody carries the table view during backend emission
  → compile releases the vectors on success or failure
  → the returned Artifact owns its output
```

| Current code region | Tokens present |
| --- | ---: |
| [CompilerEnv.compile and compile_view](../../src/compiler/compiler.z#L179) · lines 179–211 | 369 |
| [SignatureBuilder.info and nine take methods](../../src/compiler/signature_table.z#L304) · lines 304–318 | 306 |
| [TableInfo, borrow_table, SignatureTable fields and view](../../src/compiler/signature_table.z#L351) · lines 351–377 | 383 |
| [Rows, row and detach](../../src/compiler/storage.zh#L3) · lines 3–7 and 26–29 | 101 |
| **Current size of these regions** | **1,159** |

These are the sizes of today's regions. The file deltas above include changed lookup code and other edits. Deleting all 1,159 tokens would remove the lifetime boundary. [Storage.detach](../../src/compiler/storage.zh#L26) resets the count and replaces the moved vector with empty storage. The old builder can then be released safely. [Borrow checking](../../src/compiler/sema_ownership.z#L261) restricts which slices can escape.

Keep a single owner for each buffer. A future scoped borrowing API should allow one operation to lend typed columns to a consumer and reclaim them on both exits. Reject a design that copies all rows, weakens the borrow checker, introduces a selector over untyped vectors or requires another hand-written list of nine fields. This audit assigns **zero guaranteed savings** to that redesign.

## Which work repeats during a build

I instrumented a temporary copy of the C emitted from the current Zen compiler with Clang function and branch counters (`-fprofile-instr-generate -fprofile-update=atomic`). The driver built the 53 entries in [src/compiler/modules](../../src/compiler/modules) at `-O2` through [dev/zen-native](../../dev/zen-native). The one-worker and ten-worker profiles agreed across 3,002 instrumented functions. Both signed outputs matched the native compiler's reference build byte for byte. Counters describe this workload and do not measure elapsed time.

| Operation | Observed count | Interpretation |
| --- | ---: | --- |
| [load_signatures](../../src/compiler/signatures.z), [borrow_table](../../src/compiler/signature_table.z#L356) | 54 each | 53 compilation jobs plus the registry job. Each of the nine detach methods ran 54 times. |
| [check_body, lower_definition, lower_body, optimize_body](../../src/compiler/compiler.z#L124) and [select_function](../../src/compiler/emit_mac_arm64.z#L1358) | 2,764 each | No evidence of a second full pass through this pipeline. Equal totals do not establish unique function identities. |
| [SignatureTable.view](../../src/compiler/signature_table.z#L373) | 2,764 | Copies descriptors once per lowered body. The buffers remain shared. |
| [ModuleAst.select](../../src/compiler/ast_module.z) and `parent_key` | 762,051 and 1,815,690 | Inspect callers that repeatedly ask for the same child. A frequent small accessor may still be cheap. |
| [ExpressionChecker.stage and finish_arguments](../../src/compiler/sema_expr.z#L157) | 26,483 and 11,362 | Nested arguments are staged, then copied into contiguous ranges. Reserve final slots only if nested calls preserve source order and diagnostic spans. |
| [expression_frame](../../src/compiler/emit_mac_arm64.z#L1328) | 59,647 | ARM64 scans expression requirements before prologue selection. Any replacement must preserve stack argument space, spills and leaf-call decisions. |

### Wide records

The test declares `N` exported `usize` fields, constructs one record with all named arguments in reverse order, then reads the last field once. It emits WAT at `-O2`. Instrumented and native outputs matched for widths 1, 2, 3, 32, 128, 512 and 1,024. Loop counts below exclude the final failed loop condition.

| Fields | Duplicate name comparisons | Field candidates visited | Previously supplied slots checked | Total |
| ---: | ---: | ---: | ---: | ---: |
| 32 | 496 | 560 | 496 | 1,552 |
| 128 | 8,128 | 8,384 | 8,128 | 24,640 |
| 512 | 130,816 | 131,840 | 130,816 | 393,472 |
| 1,024 | 523,776 | 525,824 | 523,776 | 1,573,376 |

[Field declaration checking](../../src/compiler/signature_records.z#L532) and [has_slot](../../src/compiler/sema_expr.z#L160) each scan `N(N−1)/2` prior entries. [visible_field_index](../../src/compiler/sema_expr.z#L561) visits `N(N+1)/2` candidates for construction and another `N` for the read. These are three different operations in semantic analysis. Caching byte offsets in an emitter cannot eliminate them.

**First speed experiment.** For wide records, build a field-name index with declaration-order slots. Verify exact spelling on hash collisions and check visibility at use. Track supplied slots separately for each nested constructor. Keep the short linear path for small records if measurements justify it. Compare named arguments with side effects, private fields, duplicate names, missing fields and errors at the same source spans. Include ordinary self-builds alongside the stress test to expose any extra setup cost.

### Work specific to an output

I also ran C and JS emission over all 53 inputs. These runs did not link a native executable.

| Output | Measurement | Proposed boundary |
| --- | --- | --- |
| JS | [write_byte_layout](../../src/compiler/emit_js.z#L237) built 155 tables in 25 modules, visiting 10,688 record layouts. Individual module output matched the batch byte for byte. | Lazily build [type_layouts](../../src/compiler/apple_abi.z#L114) once per requesting module and release it with that JS backend. The same module counts imply **25 builds and 1,877 visits**. Timing still needs a separate experiment. |
| C | [record_definitions](../../src/compiler/emit_c.z#L444) queried [optional_record_type](../../src/compiler/signature_table.z#L418) 3,072 times. C made 86,588 more `matches_derived_type` calls than either JS or native. | Consider a reverse lookup from nominal ID to optional ID during type interning. Charge the extra memory against the C benefit. Preserve missing optionals and built-ins. |
| ARM64 and Mach-O | Native built 53 layout tables and visited 3,072 record layouts. [Mach-O grouping](../../src/compiler/emit_macho_object.z#L227) visits each symbol once in reverse, then [writes](../../src/compiler/emit_macho_object.z#L290) it once. | Keep the two symbol passes. The three output lists are disjoint. Keep target offsets outside semantic analysis. |
| WAT | [prefix_size](../../src/compiler/emit_wat.z#L77) already computes flat `usize` offsets directly. Nested projections can still sum preceding fields. | Keep compact values, the 64 KiB limit and nested copy sizes distinct from Apple layouts. Measure nested workloads separately. |

## Ranked source simplifications

These original estimates allowed for both the removed code and its replacement. The [implementation results](#implementation-results) give the measured changes.

| Order | Change | Estimated net reduction | Why and what to preserve |
| --- | --- | ---: | --- |
| 1 | [WAT supports_steps and supports_flow](../../src/compiler/emit_wat.z#L549) | 140–161 tokens | The two helpers occupy 152 tokens. [Sema](../../src/compiler/sema.z#L157) rejects unit locals, [IR verification](../../src/compiler/lower_control.z#L94) checks the assigned value's type and WAT already checks every value. Verify that hand-built IR cannot bypass these facts before removing the extra walk. Retain local declarations before instructions. |
| 2 | [Operator decoding](../../src/compiler/ast_body.z#L316) and [read_infix_operator](../../src/compiler/sema_expr.z#L1138) | 100–170 | Ten ordinary operators are named twice. `read_infix_operator` and [check_arithmetic](../../src/compiler/sema_expr.z#L882) occupy 254 tokens. Use one shared typed `BinaryOp` below both layers. Keep short-circuit operators, shifts, invalid spans and operand inference explicit. Avoid a dependency cycle through [operands.z](../../src/compiler/operands.z). |
| 3 | [find_specialized_record](../../src/compiler/sema_generics.z#L19) | 35–55 | Replace a 123-token search with [find_aggregate](../../src/compiler/impls.z#L125) plus specialization handling if first-match, declaration-kind and visibility rules agree. |
| 4 | [SignatureRows](../../src/compiler/signature_entries.z#L11) → [CheckedSignature](../../src/compiler/signature_entries.z#L150) | 90–160 | The row type and the construction and conversion block occupy 308 tokens before FFI handling. Build a checked callable once after resolving the native binding. Retain nested origins, generic arguments, foreign restrictions and error remapping. |
| 5 | Reuse the existing signature view in checking and lowering | 650–950, conditional | 156 helpers pass a checker or checked body alongside `signatures: Ptr<SignatureTable>`. The repeated formal alone costs 1,092 tokens including separators. A scoped view adds field accesses and setup. Try a small slice of [sema_expr.z](../../src/compiler/sema_expr.z#L31) first. Reject extra owners, repeated by-value copies, mutable borrow conflicts and interface cycles. |

The first four estimates sum to **365–546 tokens** before interactions. The larger fifth change needs a prototype. Its 156 candidates comprise 73 expression checks, 26 statement checks, 42 ownership helpers, 7 lowerers and 8 control-flow helpers. Keep the [public Backend contract](../../src/compiler/backend.zh) and the [ownership pass](../../src/compiler/sema_ownership.z) intact.

## Acceptance checks for follow-up changes

- A symbol search still finds the definition and its callers. Keep typed variants, readable runtime helper strings, diagnostic text and explicit output names. Adding a generator or moving code into headers does not count as a reduction.
- Compare artifacts, exit codes, diagnostics and source spans against the same frozen input. Include hash collisions, imports, generics, nested calls, evaluation order, overflow, error paths and allocator failure.
- Run the [backend probes](../../tests/compiler/check-targets.js) at all optimization levels, the [IR boundary check](../../tests/compiler/check-ir-boundary.sh), [wide declarations](../../tests/compiler/check-wide-declarations.sh) and [Mac linking](../../tests/compiler/check-mac-link.sh). Check both bootstrap paths and byte-identical self-builds.
- Count source tokens, signed executable bytes and elapsed build time separately. Interleave old and new builds on the same machine. Report cold starts independently of warm builds. Keep the searchability rules even if shortening a name or packing text would improve a byte count.
