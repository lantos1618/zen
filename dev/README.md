# Zen development

## Project layout

| Directory | What lives there |
| --- | --- |
| [`src/bootstrap/`](../src/bootstrap/) | The C++ bootstrap compiler. |
| [`tests/bootstrap/`](../tests/bootstrap/) | The maintained compiler checks and their Zen fixtures. |
| [`dev/examples/`](examples/) | Runnable demonstrations of the current compiler. |
| [`experiments/`](../experiments/) | Research code, language comparisons, and design prototypes with their own commands. |

## Where the VM mounts the project

The Lima instance `zen-v3` shares the **whole project root** with the guest via read-write VirtioFS:

| Mac (this checkout) | Lima guest |
| --- | --- |
| `~/Documents/zen-v3` | `/workspace/zen` |
| `~/Documents/zen-v3/dev` | `/workspace/zen/dev` |
| `~/Documents/zen-v3/docs` | `/workspace/zen/docs` |

These are the same files. Guest edits and deletions affect the Mac checkout too. The mount is visible **inside the guest**, not at `/workspace/zen` on the Mac.

From the project root on the Mac:

```sh
./dev/vm status       # Check whether the instance is running
./dev/vm start        # Start the instance if needed
./dev/vm shell        # Open a guest shell in /workspace/zen
./dev/vm shell findmnt --mountpoint /workspace/zen
```

[`vm`](vm) passes the current project root to [`vm.yaml`](vm.yaml) when creating a new instance. [`provision.sh`](provision.sh) installs the base toolchain in the guest. An existing instance reuses its saved Lima config (`~/.lima/zen-v3/lima.yaml` by default), so moving this directory does not automatically update the source of the mount. If the launcher cannot find Lima, set `ZEN_LIMACTL` to the path of your `limactl` executable.

## Build the bootstrap compiler

From the Mac checkout, build and run the compiler inside the shared LinuxArm64 VM.
The C++ bootstrap lives in [`src/bootstrap/`](../src/bootstrap/). The generated Tree-sitter parser lives in [`src/parser.c`](../src/parser.c).

```sh
./dev/vm shell make
./dev/vm shell ./build/zen --emit=ir dev/examples/zen_tag_flags.z
./dev/vm shell ./build/zen --emit=c dev/examples/zen_tag_flags.z -o build/tag_flags.c
./dev/vm shell cc -std=c11 -c build/tag_flags.c -o build/obj/tag_flags.o
```

The bootstrap supports fixed-width integers, pointer-width integers, and `f32` and `f64`. Numeric literals take their type from context when possible. Integer overflow and out-of-range unsigned shift counts call `abort()` in generated C. Run the numeric boundary tests with `./dev/vm shell make check-numbers`. [Numeric rules](../docs/language-reference.md#expressions-and-matching)

[`zen_count_byte.z`](examples/zen_count_byte.z) counts matching bytes in a slice. A Boolean match selects whether to increment the count.

[`zen_slice_bytes.z`](examples/zen_slice_bytes.z) constructs a local `Vec<u8, 2>`, passes a read-only borrow with `bytes.slice()`, and indexes it with a bounds check. A slice can be returned when it borrows from parameters. Sema rejects a return that may borrow a local vector, including through a binding, match, or call.

Omit `-o` to write to stdout. The C backend prefixes names with `zen_`, so the example exports `zen_tag_flags` with signature `uint8_t zen_tag_flags(uint8_t)`. [`std/bytes.z`](../std/bytes.z) provides checked big- and little-endian `u16` reads.

The Zen-built compiler can print the verified IR it uses for C emission.

```sh
./dev/vm shell make build/zen-compiler
./dev/vm shell ./build/zen-compiler --emit=ir tests/bootstrap/zen_control_flow.z
```

Start at `entry` and follow the `s` labels for control flow. The `values` section defines typed operands with `v` labels. Each step evaluates the operands it uses, so a loop reevaluates its condition at each visit and a match evaluates the selected arm. The C++ bootstrap prints its own IR format.

The [reference interpreter](ir-interpreter.js) runs the scalar and control-flow subset exercised by the control-flow and ordered-call fixtures. Run `./dev/vm shell make check-zen-control-flow check-zen-ir` to compare its return values and traces against the same expectations as generated C.

## Bootstrap primitives

[`src/bootstrap/primitives.cpp`](../src/bootstrap/primitives.cpp) declares the names built into the C++ bootstrap. Its typed tables feed name lookup and scalar C spellings. Add a Zen smoke test and a relevant boundary case when introducing a primitive.

```sh
./dev/vm shell make check-primitives
```

The check compiles [`zen_primitives.z`](../tests/bootstrap/zen_primitives.z) through the normal CLI, links the emitted C with the [smoke-test driver](../tests/bootstrap/check-primitives.c), and runs the result. The [rejection fixtures](../tests/bootstrap/) are Zen files that exercise incorrect receivers, escaping local slices, and integer limits. The [test runner](../tests/bootstrap/check-primitives.sh) checks their diagnostics. A passing smoke test establishes the demonstrated bootstrap behavior. To record a feature as implemented in Zen, exercise its actual Zen definition through a caller.

## Comments

Use comments for constraints a reader or future maintainer needs to preserve. State who owns or frees a value, why an order matters, or which other file shares an ABI or data format. Put the contract beside the declaration and the reason for a workaround beside the workaround.

For a cleanup, use `rg` to inventory comments across the source you are reviewing. Read each match in context. Delete paraphrases of the code and use a clearer name when it can carry the same information. Keep tool directives and any comment that explains a concrete obligation, invariant, or workaround.

## Experiments

- **Completed byte compiler probe.** Zen reads copied Tree-sitter rows, checks byte expressions and local bindings, and emits C with a buffer it owns. The fixture accepts one exported function with one or two byte parameters and up to four bindings or guards. `./dev/vm shell make check-host-writer` checks the emitted code, source diagnostics, and output failure. Keep the fixture runnable while the maintained Zen compiler starts with module-level signatures and checked calls. [Probe](../experiments/ir-to-c/compile_u8_binary.z) · [Writer](../experiments/ir-to-c/u8_binary.z)
- The `zen-v3-archive` folder beside the checkout contains the concurrency report (`concurrency/entropy.md`), its listings and runner, the video render sources, and the tensor graph sketch.
- The [C++ packet mailbox prototype](../experiments/packet-mailbox/cpp_packet_mailbox.cpp) exercises the design described in the [runtime reference](../docs/runtime-design.md).
- The [mutable output experiment](../experiments/mutable-outputs/README.md) compares fresh results, borrowed mutation, and ownership transfer on success and failure.

For Zen syntax and compiler design, start in [the reference docs](../docs/README.md).
