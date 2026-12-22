# Zen self-build review · Apple silicon · 13 December 2026

## Results after the three fixes

A warm installed compiler rebuilt Zen in **81.43 ms** at the median. The signed compiler shrank from 1,465,056 to 1,268,064 bytes, saving 196,992 bytes (13.4%). The [C and Zen workloads](../../dev/bench/hello/README.md) measure the execution speed of generated programs separately.

| Direct self-build | Before | After | Change in time | Under 100 ms after |
| --- | ---: | ---: | ---: | ---: |
| Same warm parent, cached host | 90.51 ms | 81.43 ms | −10.0% | 10/12 |
| New warm parent, cached host | 106.97 ms | 103.14 ms | −3.6% | 2/12 |
| First launch, cached host | 340.47 ms | 337.30 ms | −0.9% | 0/12 |
| First launch, rebuild host | 304.63 ms | 308.91 ms | +1.4% | 0/12 |

On an M2 Pro, each source tree built its own 51 Zen inputs. We ran `./dev/benchmark-mac --direct --runs=6 --profile` in four blocks, before, after, after, before. The cells give medians of the 12 reported samples. The [Zen runner](../../dev/bench/main.z) timed the launcher through publication of a signed executable and process exit. All 96 timed children matched their parents byte for byte. Comparisons and any `--list-backends` warm-up ran outside the timer. Every build reused the Tree-sitter library object. Cached builds disabled the C and C++ compilers.

The same warm parent took 78.31–106.64 ms. A run that promotes each new executable to parent still misses 100 ms at the median. In ten separate launch probes, the median time to reach `main` on a fresh executable was 223.79 ms, falling to 2.05 ms on its second launch. The host rebuild can overlap compiler work. Run-to-run variation is larger than the small differences in first-launch medians.

## Correctness and size

1. **Imported layouts.** A dependency selected `Token` from two modules. Two callers in one batch could read `Box.token.code` at offsets 0 and 8 depending on their import order. The [import resolver](../../src/compiler/imports.z) checks duplicate selections, repeated modules and missing exports in the dependency's own scope. The first job to introduce a shared header checks it. Other jobs can run concurrently, and a failed batch publishes no outputs. The [regression](../../tests/compiler/check-interface-discovery.sh) checks both input orders, aliases and colliding hashes.

2. **Apple ARM64 stack arguments.** After eight integer arguments, Clang passes a three-byte record, byte, three-byte record and byte at stack offsets 0, 8, 16 and 24. Zen used 0, 3, 4 and 7. [One placement rule](../../src/compiler/apple_abi.z) now drives frame sizing, callers and callees. Narrow scalars retain natural alignment and stack records occupy whole words. The [Clang interoperability test](../../tests/compiler/modules/mac_abi/host.c) now gets 8643 through both native emitters, up from 3. The reverse call checks small, wide and indirect records.

3. **Imported generics.** An unused `Right<T>.read_boxed` could break a valid `Left<T>.pass` call. [Private method discovery](../../src/compiler/signature_imports.z) now respects module boundaries. Sema can use candidate signatures for resolution. The [worklist](../../src/compiler/backend.z) starts with ordinary declarations and follows exact function IDs in lowered calls. It checks the selected method's trait bound and processes each concrete body once. Header checking follows the same calls. The [test](../../tests/compiler/check-ast-sema.sh) exercises two type arguments, repeated calls and a private helper, then deliberately selects the invalid alternatives.

| Compiler output | Before | After |
| --- | ---: | ---: |
| Generic definitions across 51 generated C modules | 2,149 | 778 |
| Definitions with only a prototype and definition in their module | 1,244 | 0 |
| Local specialization symbols in the unstripped native build | 2,149 | 778 |

The reduction exceeds 1,244 because some helpers were called only by other discarded specializations. All seven targets passed the 48 [backend probes](../../tests/compiler/check-targets.js) on the Mac. The separate Linux run passed all 48 cases on each of the five applicable targets.

## What one direct build does

Ten additional profiled builds per version used a newly warmed parent and cached host objects. Each stage has its own median. These runs include instrumentation and are separate from the totals above.

| Stage | Work | Before | After |
| --- | --- | ---: | ---: |
| Launch and inputs | [The launcher](../../dev/zen-native) checks the host cache and starts the compiler with the [source list](../../src/compiler/modules). | 5.54 + 0.27 ms | 5.62 + 0.27 ms |
| Parse and project | [Workers](../../src/compiler/batch_driver.c) parse sources, project missing interfaces and retain local ASTs. | 22.01 ms | 20.68 ms |
| Registry | [Zen](../../src/compiler/compiler.z) discovers backend implementations and generates output variants and dispatch. | 6.82 ms | 7.21 ms |
| Discover imports | The driver builds ordered dependency lists and shares interface trees and name indexes. | 4.53 ms | 4.60 ms |
| Compile | Ten workers [resolve signatures and layouts](../../src/compiler/signatures.z), [check bodies and meta requests](../../src/compiler/compiler.z), [lower and verify IR](../../src/compiler/lower.z), optimize and emit ARM64 Mach-O objects. | 50.84 ms | 45.13 ms |
| Gather objects | Collect in-memory Zen objects and cached host objects. | 0.74 ms | 0.76 ms |
| Link and sign | [Zen's linker](../../src/compiler/macho_link.z) resolves symbols, lays out the executable and creates its ad hoc signature. | 6.94 ms | 6.45 ms |
| Publish and exit | Publish the image, release shared state and return to the launcher. | 1.56 + 2.54 ms | 1.40 + 2.37 ms |
| Profiled total | Launcher through exit | 103.40 ms | 94.45 ms |
