# Zen backend coverage

Each row checks the same program against an expected result or trap. TextIr and BackendIr share an interpreter. MacArm64 goes through the assembler. On Apple silicon each MacObject probe must pass twice, once linked by the system toolchain and once by Zen's `--link-mac`.

✓ passed · ✗ rejected · — no runner on this host

<!-- coverage:start -->
Measured on `darwin-arm64`.

| Probe | C | TextIr | BackendIr | Wat | MacArm64 | MacObject | Js |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CLI | `--emit=c` | `--emit=ir` | `--emit=backend-ir` | `--emit=wat` | `--emit=mac-arm64` | `--emit=mac-object` | `--emit=js` |
| Checked addition | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Addition overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Checked subtraction | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Subtraction underflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Checked multiplication | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Multiplication overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Division | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Division by zero | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Remainder | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Signed comparison and negation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Signed division overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Float operations | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Bit operations | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Shift | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Wide constant and high shift | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Narrow integers | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Byte overflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Word shift and widening | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| 32-bit shift and widening | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Signed narrow underflow | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Direct calls and locals | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Lazy selection | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Short circuit and guard | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Guard block returns | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Guard block skipped | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Guard block effects | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Mutable loop | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Packed record | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Large record return | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Forwarded record return | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Left operand before mutation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Trait method exports | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Variant match | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Optional binding | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Absent optional | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Unit return | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Record bytes | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Mixed-width record bytes | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Tag-only variant bytes | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Borrow and replace | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Literal and slice | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Distinct literal addresses | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Slice bounds | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Stack arguments | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Live scalars across a mutating call | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Owned storage and host calls | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Guard block consumes payload | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Allocation failure | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Move, copy and borrowed view | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Result success | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Error propagation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Repeated result extraction | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Optional zero | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Optional full width | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Copy before mutation | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Local replacement | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Nested record copy | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Record index bounds | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Full-width result | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ |
| Passed | 59/59 (100%) | 59/59 (100%) | 59/59 (100%) | 59/59 (100%) | 59/59 (100%) | 59/59 (100%) | 59/59 (100%) |
| Distinct IR operations in passing probes | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 |
<!-- coverage:end -->

On 18 December 2026 all seven outputs passed 59 probes on Apple silicon at the default optimization level. Linux passed the same 59 probes on each of its five runnable outputs. Four probes cover block return guards, including skipped side effects and an owned payload. The [numeric suite](../tests/bootstrap/numbers.z) also checks exact boundary values, signed overflow, negation, widening and floating-point rounding. The [ABI tests](../tests/bootstrap/check-ffi-scalars.sh) compare calls with Clang on Apple silicon.

The first total counts examples. The second counts distinct operation names in their lowered IR. An operation in an untaken branch still counts toward the second total. Passing the probes does not prove complete language, ABI or instruction coverage.

The [test](../tests/bootstrap/check-targets.js) discovers outputs with `--list-backends`. It links executables from C, ARM64 assembly and Mach-O objects, and assembles WAT to WebAssembly. An output without a runner cannot earn a pass. A JS pass requires both a whole module from `--emit=js` and the embedded function from `@meta(probe).emit(Output.Js)`. For both Mac paths, the test compares 23 control-flow traces with the interpreter, including side effects, nested loops and evaluation order. It checks that the two linked control-flow programs have identical machine code. Repeating the WAT mutation case 4,096 times checks that exported calls reclaim temporary storage.

## Compiler and runtime checks

| Check | JS | C | ARM64 assembly | Mach-O |
| --- | ---: | ---: | ---: | ---: |
| Compiler modules reproduced byte for byte | 59/59 | 59/59 | 59/59 | 59/59 |
| Acceptance programs executed | 19/19 | 19/19 | 19/19 | 19/19 |
| Runtime observations | 118/118 | 118/118 | 118/118 | 118/118 |
| Control-flow traces | 23/23 | 23/23 | 23/23 | 23/23 |

The C harness supplies the reference observations for 18 programs and a separate [Zen control-flow program](../tests/bootstrap/zen_control_flow.z). Its traces include forwarding an indirect record on the stack and capturing a record before a later argument mutates it. JS uses test bindings for allocation, file writes and the seed's mask function. The two Mac backends also produce identical linked compilers.

The [JS self-build](../tests/bootstrap/check-js-compiler.mjs) runs the generated compiler in Node with native file loading, interface discovery and Tree-sitter parsing. It checks every JS module and compares C, assembly and object output for `std/mem.z`.

For the import and argument handling changes on 13 December 2026, both native compilers emitted byte-identical C, JS, TextIr and BackendIr for all 51 original inputs. ARM64 output changed to avoid redundant copies of record arguments. Both Mac paths produced the same linked program. The WAT probes cover individual programs. WAT cannot compile all the compiler modules. In particular, wide variant payloads remain unsupported.

The shared frontend still rejects [local vectors](examples/zen_slice_bytes.z), [an implementation alias](examples/zen_count_file_byte.z) and the [seed's local generic](../tests/bootstrap/modules/masks.z) before emission.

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

Use `--update` with the Node command on Apple silicon to regenerate the table. Every runnable backend must pass every probe. A rejection, incorrect result or unexpected trap fails the check.

```sh
(ulimit -c 0 && node tests/bootstrap/check-targets.js ./build/mac-arm64/zen-object)
./dev/vm shell make check-zen-targets check-zen-js check-zen-self-build
```

For native linking and execution run `make check-zen-mac` in the [Apple silicon build](README.md#run-zen-directly-on-an-apple-silicon-mac). On Linux the harness generates ARM64 assembly and checks the Mach-O header. Both Mac execution columns show —. The independent GCC fixture coverage job, `make check-zen-coverage`, measured 1,409/1,418 generated C lines (99.37%) and 178/178 functions. Those denominator counts concern generated C source in the runtime fixtures.

## Other targets

The compiler emits WAT and uses an external assembler for binary Wasm. Add an execution adapter to the test's `runners` map to measure a newly registered backend. External Node plugins use the [versioned backend interface](../src/backends/module.d.ts) and run outside the compiler's registry.
