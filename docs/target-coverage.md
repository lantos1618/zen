# Zen backend coverage

Each row checks the same program against an expected result or trap. TextIr and BackendIr share an interpreter. MacArm64 goes through the assembler. On Apple silicon each MacObject probe must pass twice, once linked by the system toolchain and once by Zen's `--link-mac`.

✓ executed and matched · emit checked emission only · n/a outside the target ABI · ✗ unexpected rejection · — no measurement

<!-- coverage:start -->
Measured on `darwin-arm64`.

| Probe | C | TextIr | BackendIr | Wat | MacArm64 | MacObject | Js | Wgsl |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CLI | `--emit=c` | `--emit=ir` | `--emit=backend-ir` | `--emit=wat` | `--emit=mac-arm64` | `--emit=mac-object` | `--emit=js` | `--emit=wgsl` |
| Checked addition | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Addition overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Checked subtraction | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Subtraction underflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Checked multiplication | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Multiplication overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Division | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Division by zero | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Remainder | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Signed comparison and negation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Signed division overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Float operations | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Bit operations | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Shift | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Wide constant and high shift | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Narrow integers | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Byte overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Word shift and widening | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| 32-bit shift and widening | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Signed narrow underflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Direct calls and locals | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Lazy selection | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Short circuit and guard | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Guard block returns | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Guard block skipped | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Guard block effects | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Mutable loop | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Packed record | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Large record return | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Forwarded record return | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Left operand before mutation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Trait method exports | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Variant match | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Optional binding | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Absent optional | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void return | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Record bytes | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Mixed-width record bytes | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Tag-only variant bytes | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Borrow and replace | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Literal and slice | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Distinct literal addresses | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Slice bounds | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Stack arguments | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Live scalars across a mutating call | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Owned storage and host calls | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Guard block consumes payload | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Allocation failure | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Move, copy and borrowed view | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void guards and selection | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Optional void | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void selection with payload | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void temporary lifetime | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void result effects | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void error propagation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void result binding | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Void error recovery | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Result success | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Error propagation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Result selection with payload | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Repeated result extraction | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Optional zero | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Optional full width | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Copy before mutation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Local replacement | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Nested record copy | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Record index bounds | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Full-width result | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Collection literal | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | n/a |
| Float arithmetic | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Float guard and logic | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Float guard fallthrough | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Boolean call and guard block | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Float loop and assignment | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Reordered float fields | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Nested float records | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Passed | 76/76 (100%) | 76/76 (100%) | 76/76 (100%) | 76/76 (100%) | 76/76 (100%) | 76/76 (100%) | 76/76 (100%) | 7/7 executed |
| Outside the target ABI | — | — | — | — | — | — | — | 69 |
| Distinct IR operations in passing probes | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 23/52 |
<!-- coverage:end -->

The seven `f32 → f32` probes use the same source and expected results across all eight targets. Each shader must match its embedded `@meta(probe).emit(Output.Wgsl)` version and contain the expected WGSL expression. With `WGSL_BROWSER` set, the [WebGPU runner](../tests/compiler/check-wgsl-browser.js) wraps each shader in a compute entry point, dispatches it and checks the returned float. The other 69 probes have a `usize → usize` entry point. The harness requires WGSL to reject each one and excludes those rows from its pass count.

The [WGSL tests](../tests/compiler/check-wgsl.sh) check native, JavaScript and WGSL translations of standard math calls and verify that a host can call an ordinary function exported alongside a shader. The [WebGPU example](../zen-playground/examples/webgpu/shader.z) imports ten functions from `@pkg.std.math`. The [playground checks](../zen-playground/check) compare the IR and WGSL for web and Linux targets.

The probes cover implicit and early `void` returns, optional presence, error propagation and side effects in both arms of a result match. The [numeric suite](../tests/compiler/numbers.z) also checks exact boundary values, signed overflow, negation, widening and floating-point rounding. The [ABI tests](../tests/compiler/check-ffi-scalars.sh) compare calls with Clang on Apple silicon.

The final row counts distinct operations in the lowered IR of passing probes against the full compiler inventory. This includes untaken branches. The WGSL probes exercise 23 operations, including `integer` for a boolean literal. This ratio measures which operations appeared in these examples. It cannot establish complete language or ABI coverage.

The [test](../tests/compiler/check-targets.js) discovers outputs with `--list-backends`. It links executables from C, ARM64 assembly and Mach-O objects, and assembles WAT to WebAssembly. An output without a runner cannot earn a pass. A JS pass requires both a whole module from `--emit=js` and the embedded function from `@meta(probe).emit(Output.Js)`. For both Mac paths, the test compares 23 control-flow traces with the interpreter, including side effects, nested loops and evaluation order. It checks that the two linked control-flow programs have identical machine code. Repeating the WAT mutation case 4,096 times checks that exported calls reclaim temporary storage. The `Void temporary lifetime` probe checks that one call can discard a boxed optional and a replaced record in each of 3,200 iterations without exhausting the temporary page.

## Compiler and runtime checks

The [void regression suite](../tests/compiler/check-void.sh) links providers and callers compiled by different compiler generations. It checks the order of side effects and rejects old unit spellings, invalid initializers and incompatible error types.

The following table records the earlier 59-module run.

| Check | JS | C | ARM64 assembly | Mach-O |
| --- | ---: | ---: | ---: | ---: |
| Compiler modules reproduced byte for byte | 59/59 | 59/59 | 59/59 | 59/59 |
| Acceptance programs executed | 19/19 | 19/19 | 19/19 | 19/19 |
| Runtime observations | 118/118 | 118/118 | 118/118 | 118/118 |
| Control-flow traces | 23/23 | 23/23 | 23/23 | 23/23 |

The C harness supplies the reference observations for 18 programs and a separate [Zen control-flow program](../tests/compiler/zen_control_flow.z). Its traces include forwarding an indirect record on the stack and capturing a record before a later argument mutates it. JS uses test bindings for allocation, file writes and the seed's mask function. The two Mac backends also produce identical linked compilers.

The [JS self-build](../tests/compiler/check-js-compiler.mjs) runs the generated compiler in Node with native file loading, interface discovery and Tree-sitter parsing. It checks every JS module and compares C, assembly and object output for `std/mem.z`.

For the import and argument handling changes on 13 December 2026, both native compilers emitted byte-identical C, JS, TextIr and BackendIr for all 51 original inputs. ARM64 output changed to avoid redundant copies of record arguments. Both Mac paths produced the same linked program. The WAT probes cover individual programs. WAT cannot compile all the compiler modules. In particular, wide variant payloads remain unsupported.

The shared frontend still rejects [local vectors](../dev/examples/zen_slice_bytes.z), [an implementation alias](../dev/examples/zen_count_file_byte.z) and the [seed's local generic](../tests/compiler/modules/masks.z) before emission.

The earlier 42-module Clang coverage run on Apple silicon measured execution of the generated compiler C. It included the module and target tests, all acceptance inputs, and all compiler inputs emitted through each of the four paths.

| Emitter source | Lines reached | Functions reached |
| --- | ---: | ---: |
| [JS](../src/compiler/emit_js.z) | 889/965 (92.12%) | 55/55 |
| [C](../src/compiler/emit_c.z) | 2,237/2,721 (82.21%) | 162/212 |
| [Mac ARM64](../src/compiler/emit_mac_arm64.z) | 2,316/3,839 (60.33%) | 165/359 |
| [Shared ARM64 instructions](../src/compiler/emit_arm64_code.z) | 971/2,430 (39.96%) | 81/265 |
| [Mach-O writer](../src/compiler/emit_macho_object.z) | 1,138/1,239 (91.85%) | 83/88 |

Of the 433 functions that did not run, 423 were generic specializations with the `zeninst_` prefix. These counts include generated helpers in each translation unit. They do not measure the percentage of ARM64 instructions supported.

## Reproduce

Run from the root with Node, a C compiler and `wat2wasm` available. Set `WAT2WASM` to the path of an alternative assembler executable. The test requires a working assembler so missing tools cannot silently turn into passes.

Set `WGSL_BROWSER` to a Chromium executable with WebGPU for the readback checks. The harness runs it headlessly in a disposable profile. Omit that variable for emission-only WGSL checks. If requested, a missing adapter, invalid shader, timeout or incorrect result fails the suite. Add `--update` to the Node command on Apple silicon to regenerate the table.

```sh
export WGSL_BROWSER="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
(ulimit -c 0 && node tests/compiler/check-targets.js ./build/mac-arm64/zen-native)
unset WGSL_BROWSER
./dev/vm shell make check-zen-targets check-zen-js check-zen-self-build
```

For native linking and execution run `make check-zen-mac` in the [Apple silicon build](../dev/README.md#run-zen-directly-on-an-apple-silicon-mac). On Linux the harness generates ARM64 assembly and checks the Mach-O header. Both Mac execution columns show —. The separate runtime fixtures reached 1,622/1,631 generated C lines (99.45%) and 190/190 functions on Apple silicon with LLVM coverage. These counts apply only to the generated fixture C. The grammar checks exercised 25/25 expression forms and 7/7 statement forms.

## Other targets

The compiler emits WAT and uses an external assembler for binary Wasm. Add an execution adapter to the test's `runners` map to measure a newly registered backend. External Node plugins use the [versioned backend interface](../dev/ir/reader.d.ts) and run outside the compiler's registry.
