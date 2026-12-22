# Zen self-builds

The TinyCC measurements below are historical comparisons of C compilers. The Mac benchmark also measures the Zen linker.

## Zen-linked Mac self-builds

The [Mac benchmark](main.z) runs in Zen. The [launcher](../benchmark-mac)
compiles it in a temporary directory before any timed work. It offers four
native paths. `--package` invokes `zen build . --target macos_arm64`
using the [compiler manifest](../../build.z). `--direct` runs [the direct build](../zen-native)
without Make and keeps generated headers, the registry and objects in
memory. `--native` runs `make zen-native` and stages interfaces on disk.
`--native --files` also writes the objects and launches Zen again to link.
Each path regenerates all interfaces and the registry, links the host
objects and signs the executable. Every timed child must match its parent
byte for byte. The package and direct benchmarks also measure repeated builds from
one installed compiler, keeping that parent in place.

### Native module reuse on Apple silicon, 21 December 2026

On an M2 Pro, the signed compiler now takes 2,088,992 bytes. The package
contains 94 Zen inputs including the registry. For each row below we timed
a new process from launch through publication, then compared the signed
output byte for byte. We alternated the first three cases in forward and
reverse order for 11 rounds after warming each compiler and its host cache.

| Package build | Zen objects built / reused | Median |
| --- | ---: | ---: |
| Previous compiler and tree | 93 / 0 | 218.46 ms |
| Updated compiler and tree, `ZEN_REBUILD=1` | 94 / 0 | 191.96 ms |
| Updated compiler and tree, unchanged inputs | 0 / 94 | 70.72 ms |
| Separate 11-run series alternating a diagnostic in `main.z` | 1 / 93 | 82.20 ms |

The edit changed the compiler binary. Each version matched its own full
rebuild. The paired runs used separate `-o` roots for the two compilers.
Using the default output path in a separate run of the installed compiler
gave 93.20 ms for unchanged inputs and 287.94 ms for forced rebuilds.
Machine load matters. The sub-100 ms result depends on module reuse.

```sh
ZEN_BUILD_STATS=1 build/mac-arm64/zen build . --target macos_arm64
./dev/benchmark-mac --package --runs=7
ZEN_REBUILD=1 ./dev/benchmark-mac --package --runs=7
./dev/benchmark-mac --direct --runs=5 --profile
```

In the seven-run package benchmark, the same warm compiler took 86.41 ms
with reuse and 274.79 ms with forced Zen rebuilds. Replacing the compiler
on each iteration invalidated its module cache. The median was 464.65 ms
after warming each replacement and 758.00 ms with a fresh compiler and
host rebuild. The direct path recompiles all Zen modules. Its five-run
same-parent median was 251.40 ms.

We also instrumented temporary compiler builds with a monotonic clock and
alternated them over the same 93-input tree with `ZEN_JOBS=1`. These are
seven-run medians for the work inside the compiler, summed across 4,927
functions where applicable. They measure serial work and exclude launch,
interface projection and final linking. The paired outputs were identical.

| Single-worker phase | Before | After |
| --- | ---: | ---: |
| Signatures | 226.66 ms | 199.31 ms |
| Output symbol checks | 21.29 ms | 19.80 ms |
| Body sema | 112.77 ms | 111.10 ms |
| Lowering | 67.25 ms | 66.15 ms |
| IR optimization | 35.10 ms | 30.33 ms |
| ARM64 selection | 98.40 ms | 86.03 ms |
| Instruction encoding and object writes | 66.52 ms | 38.44 ms |
| Object finalization | 7.52 ms | 7.05 ms |
| Whole module rendering | 697.63 ms | 615.22 ms |

### Host drivers in Zen on Apple silicon, 21 December 2026

On the M2 Pro the Mac self-build grew from 77 to 93 Zen inputs, including
the generated registry. The [manifest](../../build.z) went from 13 C sources
to six. Excluding the generated parser, those C sources shrank from 4,020
to 839 lines. The signed executable grew from 1,974,320 to 2,105,408 bytes.
Stage0 keeps its own C and C++ sources.

Run both commands from the repository root with the default optimization level.

```sh
./dev/benchmark-mac --package --runs=7
./dev/benchmark-mac --direct --runs=5 --profile
```

| End-to-end median | Before | After |
| --- | ---: | ---: |
| Package, fresh compiler and rebuild host objects | 840.81 ms | 745.90 ms |
| Package, fresh compiler and cached host objects | 656.70 ms | 687.33 ms |
| Package, warm each replacement compiler and cache host objects | 368.54 ms | 460.11 ms |
| Package, reuse one warm compiler and cache host objects | 154.87 ms | 208.66 ms |
| Direct, reuse one warm compiler and cache host objects | 148.55 ms | 182.02 ms |

The pre-port direct profile took 149.96 ms overall. Median phase times
included 28.58 ms projecting interfaces, 8.45 ms building the registry,
6.52 ms discovering imports, 81.96 ms compiling and 11.46 ms linking and
signing. The warm launch took 6.14 ms. The historical sub-100 ms timings
below used smaller compilers.

Machine load varied between series. To control for that, we alternated
package builds in forward and reverse order, using a separate warm cache
per combination and checking the signed output against the expected
compiler. After two warmups, the 11-run medians were 179.32 ms for the
old compiler building the old tree, 190.61 ms for the new compiler building
the old tree and 203.34 ms for the new compiler building the new tree.
The logs showed six reused build modules and zero rebuilt in all three
cases. These paired measurements isolate the change in compiler and the
change in input size within that series.

### Native package on Apple silicon, 18 December 2026

Run from the repository root with the default Zen optimization level and the
Mac bootstrap's Tree-sitter SDK. These are medians of seven process launches
per scenario. Each invocation compiles the Zen modules, links the executable
and signs it. The benchmark prepares Tree-sitter once before timing. It
compares each result with its parent after stopping the timer.

~~~sh
./dev/benchmark-mac --package --runs=7
./dev/benchmark-mac --direct --runs=7
~~~

| Parent and host inputs | Earlier direct build | Updated direct build | Package build |
| --- | ---: | ---: | ---: |
| First launch, compile host sources | 303.43 ms | 331.47 ms | 543.71 ms |
| First launch, cached host objects | 413.45 ms | 334.66 ms | 346.57 ms |
| Warm each new parent, cached host objects | 119.31 ms | 114.76 ms | 116.66 ms |
| Reuse one warm parent, cached host objects | 95.05 ms | 108.92 ms | 103.63 ms |

The package build's fastest sample was 100.03 ms. All seven samples with
one warm parent were 112.70, 104.07, 100.03, 104.67, 103.63, 100.58 and
100.42 ms. Reusing a parent means launching the same executable in a fresh
process. Warming it runs `--list-backends` outside the timed interval.

The direct launcher can start the host compiler processes while macOS starts
Zen. The package path starts those processes after Zen reads the manifest.
Both overlap host compilation with the Zen batch. First-launch time was
variable, especially in the earlier cached series (327–693 ms). These
measurements include that variability.

The package produced a 1,498,144-byte arm64 Mach-O. Two successive
generations matched the direct build byte for byte, and the signature
passed `codesign --verify`.

### NativeLibrary comparison on Apple silicon, 18 December 2026

The [SDL2 example](../examples/sdl2/README.md) uses a prebuilt SDK. Zen's own
manifest still builds the compiler directly and needs no SDL2 installation.
The compiler remained 1,498,144 bytes.

| Package self-build, median | Builds per version | Before | With NativeLibrary |
| --- | ---: | ---: | ---: |
| Fresh compiler, rebuild host objects | 7 | 588.32 ms | 556.86 ms |
| Fresh compiler, cached host objects | 7 | 392.23 ms | 407.68 ms |
| Same warm compiler, cached host objects | 21 | 105.27 ms | 103.81 ms |

For this comparison, a temporary Zen runner alternated two source trees,
reversing which ran first each pair. It timed the package command through
process exit and checked every child against its own parent byte for byte.
Both trees used the same prebuilt Tree-sitter object. Fresh runs launched
the previous build's executable. Warm runs launched the same executable
each time. The fastest new warm build took 96.85 ms. Timing varied enough
that the 1.46 ms change in warm medians is inconclusive.

### C pointer and record imports on Apple silicon, 18 December 2026

The [Afterglow](../examples/sdl2/README.md) importer added 49,232 bytes to
the native compiler, bringing it to 1,547,376 bytes. The following pairs
use the same alternating procedure as the NativeLibrary comparison. Each
build ran the equivalent of `zen build . --target macos_arm64` in its
own source tree. The compiler does not build SDL2 as part of this test.

| Median end-to-end build | Pairs | Before | After |
| --- | ---: | ---: | ---: |
| Fresh compiler, rebuild host objects | 7 | 575.91 ms | 564.98 ms |
| Fresh compiler, cached host objects | 7 | 346.05 ms | 346.50 ms |
| Same warm compiler, cached host objects | 21 | 123.44 ms | 129.58 ms |

The warm median increased by 6.14 ms (5.0%). The fastest warm builds took
112.89 ms before and 114.60 ms after. A separate run of
`./dev/benchmark-mac --package --runs=7` on the updated tree reported
620.82 ms with host rebuilds, 347.73 ms on first launch with cached host
objects, 143.55 ms warming each new compiler and 145.87 ms reusing one
warm compiler. The latter ranged from 119.18 to 295.22 ms. Each compiler
reproduced its own binary byte for byte. The resulting Mac executables
passed signature verification.

### C unions, callbacks, guard blocks and JS namespaces on 18 December 2026

The final compiler was 1,596,656 bytes, up 49,280 bytes (3.18%). The
[Afterglow demo](../examples/sdl2/README.md) exercises union payloads,
nested records and output pointers. The package benchmark times Zen
building the compiler itself. It excludes SDL2 and the playground.

| End-to-end package build, median | Pairs | Before | After | Change |
| --- | ---: | ---: | ---: | ---: |
| Fresh compiler, rebuild host objects | 7 | 625.57 ms | 627.72 ms | +2.15 ms |
| Fresh compiler, cached host objects | 7 | 341.50 ms | 367.88 ms | +26.38 ms |
| Same warm compiler, cached host objects | 21 | 114.41 ms | 115.84 ms | +1.43 ms |

The two source trees alternated first place in each pair. The fastest
warm times were 106.71 ms and 112.35 ms. All 70 timed builds matched
their own parent byte for byte. Both final executables passed
`codesign --verify`. First-launch results varied between runs. A separate
round before the diagnostic location fix measured 395.65 ms and 331.69 ms
on fresh compilers with cached host objects.

### Verified IR and separate ARM64 writers on 14 December 2026

With the [new pipeline](../../docs/compiler-reference.md#current-implementation),
the compiler builds 54 Zen inputs, up from 52. On the M2 Pro we ran
`ZEN_OPT=-O2 ./dev/benchmark-mac --direct --runs=7` in four blocks,
before, after, after, before. Each version rebuilt its own sources.
All 112 timed children matched their respective signed parent byte for byte.

| Self-build | Before median | After median | After under 100 ms |
| --- | ---: | ---: | ---: |
| Same warm compiler, cached host | 86.41 ms | 80.92 ms | 13/14 |
| Newly built compiler, warmed, cached host | 95.57 ms | 100.43 ms | 5/14 |
| First launch, cached host | 391.52 ms | 331.00 ms | 0/14 |
| First launch, rebuild host | 309.28 ms | 364.54 ms | 0/14 |

To check the first row, we also ran the same-compiler scenario in four
pairs of ten builds, reversing the order each pair. Across 40 runs per
version, the median moved from 87.22 to 83.54 ms. The new version finished
38 of 40 under 100 ms. The signed compiler grew from 1,268,064 to
1,284,480 bytes. Timings varied between blocks. In five separate profiled
builds per version, the median compile phase went from 44.37 to 44.86 ms.
The measurements show no consistent speedup across launch scenarios.

### Shared interfaces and ARM64 call chains on 14 December 2026

We ran `ZEN_OPT=-O2 ./dev/benchmark-mac --direct --runs=7` on the M2 Pro
in four blocks, before, after, after, before. Each version rebuilt its
own 52 inputs. All 112 timed children matched their signed parent byte
for byte. The table shows 14 samples per version in each scenario.

| Self-build | Before median | After median | After under 100 ms |
| --- | ---: | ---: | ---: |
| Same warm compiler, cached host | 92.21 ms | 75.77 ms | 14/14 |
| Newly built compiler, warmed, cached host | 100.97 ms | 99.55 ms | 7/14 |
| First launch, cached host | 351.19 ms | 316.31 ms | 0/14 |
| First launch, rebuild host | 287.75 ms | 287.28 ms | 0/14 |

The two baseline blocks for the same compiler had medians of 99.44
and 79.74 ms. A separate check alternated the order of four pairs of
ten runs, warming each compiler before timing and checking each output
against that compiler. Across those 40 samples per version the median
went from **78.29 to 77.07 ms**. The new compiler finished 39 of 40 in
under 100 ms. This smaller difference gives a better indication of
the repeatable gain. The signed compiler grew from 1,251,648 to
1,268,064 bytes.

[Interface selection](../../src/compiler/ast_module.z) now copies each
header's declarations as a contiguous range into a preallocated buffer.
Relative parent links and subtree lengths let each importer choose its
own ordering. In five separate `--profile` samples per version with a
new warm compiler, the median compile phase fell from 47.62 to 41.00 ms.
Projection, registry generation and discovery together took longer.
First launch remained expensive, with 211.60 ms spent reaching `main`
on the new compiler's first inventory query.

The [execution benchmark](hello/README.md#arm64-call-chains-on-14-december-2026)
measures what changed in generated programs. The default stays at `-O1`.

### Zen optimization levels on 14 December 2026

On the M2 Pro, `ZEN_OPT=-O1 ./dev/benchmark-mac --direct --runs=9`
and the same command with `ZEN_OPT=-O2` rebuilt all 52 Zen inputs.
The [compiler settings](../../src/compiler/build.z) apply the chosen level
to each generation. All 72 timed children matched their parent at the
same level. A separate three-generation check also matched at `-O0`.

| Direct self-build | Zen -O1 | Zen -O2 |
| --- | ---: | ---: |
| Signed compiler size | 1,268,064 bytes | 1,251,648 bytes |
| Same warm parent, cached host | 81.20 ms | 76.11 ms |
| New warm parent, cached host | 106.60 ms | 104.22 ms |
| First launch, cached host | 328.41 ms | 422.79 ms |
| First launch, rebuild host | 395.79 ms | 364.71 ms |

Times are medians of nine samples per cell. Every same-parent `-O2`
run finished under 100 ms. The fastest took 75.23 ms. Each level ran in
its own block. First launches varied widely, with the cached-host
`-O2` samples ranging from 320.72 to 803.13 ms. The [execution
benchmark](hello/README.md#optimization-levels-on-14-december-2026)
measures the generated programs separately.

### After the import, ARM64 and generic fixes on 13 December 2026

The [paired source-tree comparison](../../docs/reviews/e2e-review.md) measured **81.43 ms**
for a repeated warm parent, down from 90.51 ms. Replacing the parent with
each newly built compiler took 103.14 ms after warming it and 337.30 ms
on first launch, both with host objects cached. The signed compiler shrank
by 196,992 bytes (13.4%). The [program benchmarks](hello/README.md)
measure build time, size and execution separately.

### Zen benchmark runner on 13 December 2026

On the M2 Pro, `./dev/benchmark-mac --direct --runs=12 --profile` ran
with only the system tool directories on `PATH`. All 48 timed builds
reproduced their signed parent byte for byte. The same compiler sources
were used for the earlier paired measurements below. System load and
the benchmark harness differ between runs.

| Direct self-build | Median | Best | Under 100 ms |
| --- | ---: | ---: | ---: |
| Same warm parent, cached host | 89.64 ms | 82.36 ms | 11/12 |
| New warm parent, cached host | 97.55 ms | 92.30 ms | 8/12 |
| New parent, first launch, cached host | 349.79 ms | 314.02 ms | 0/12 |
| New parent, first launch, rebuild host | 324.91 ms | 294.23 ms | 0/12 |

Five additional profiled builds with a new warm parent measured median
compile time of 48.77 ms and linking plus signing of 6.99 ms. The first
`--list-backends` launch reached `main` in 231.72 ms and the second in
2.04 ms, both medians.

### Import checking and ARM64 argument passing on 13 December 2026

On the M2 Pro, 27 of 30 builds from one warm installed compiler finished
in under 100 ms, up from 6 of 30.
The fastest took 85.0 ms. Promoting each signed child to become the next
compiler was still slower, even with an untimed launch before each build.

| End-to-end median | Pairs | Before | After | Time saved |
| --- | ---: | ---: | ---: | ---: |
| Same warm parent, cached host | 30 | 103.12 ms | 90.92 ms | 11.8% |
| New warm parent, cached host | 20 | 120.49 ms | 108.63 ms | 9.8% |
| New parent, first launch, cached host | 20 | 367.46 ms | 343.03 ms | 6.6% |
| New parent, first launch, rebuild host | 20 | 379.42 ms | 339.46 ms | 10.5% |

Each pair alternated which version ran first. Both versions built their own
51 Zen inputs with ten workers and the same prebuilt Tree-sitter object.
Every sample started a new process. Timing ran from launching `dev/zen-native`
through header and registry generation, compilation, linking, signing,
publication and exit. All 180 signed children matched their parents. The
comparison ran outside the timer. Cached builds disabled the host compilers.
No Zen compilation results carried over between runs.

In a separate seven-run [direct benchmark](../README.md#native-rebuilds-from-a-previous-zen-compiler),
the same-parent median was 98.63 ms and the new warm parent took 120.93 ms.
Five launch probes measured a median 242.21 ms to reach `main` on the first
launch and 2.62 ms on the second. First-launch timings varied substantially.

#### Inside the parallel compile phase

The earlier 65.66 ms measurement covered several passes. A fresh paired
profile measured **59.57 ms before and 49.11 ms after**, a 17.6% reduction.
Temporary per-worker timers tracked phase transitions in
[the compiler](../../src/compiler/compiler.z) and [signature collection](../../src/compiler/signatures.z)
for 20 pairs. Each row estimates a share of wall time using the median
fraction of summed worker time multiplied by the median compile time.
The passes overlap across modules, and independent medians need not add
up exactly. The uninstrumented builds above determine end-to-end speed.

| Work | Before | After |
| --- | ---: | ---: |
| AST setup and cleanup | 1.63 ms | 1.46 ms |
| Assemble and index the caller's catalog | 4.25 ms | 3.47 ms |
| Check imports, signatures, types, layouts and symbols | 20.27 ms | 14.67 ms |
| Check bodies and resolve emit requests | 10.39 ms | 9.34 ms |
| Lower, verify and optimize IR | 8.61 ms | 7.72 ms |
| Emit ARM64 and finish object files | 14.48 ms | 12.35 ms |

Within signature checking, direct import resolution took about 0.39 ms
before and 0.37 ms after. Template discovery fell from 8.50 to 4.82 ms.
Zen now [indexes each imported header's selected names once](../../docs/header-build-states.md)
and reuses them alongside the AST (51 built, 536 reuses). Template discovery
revisits candidates when new calls appear. Visibility, concrete types and
diagnostics stay local to each caller.

The [ARM64 emitter](../../src/compiler/emit_mac_arm64.z) loads immutable small
arguments directly. For indirect arguments the callee keeps the address
of the caller's private copy. Mutable arguments still capture their value
before later expressions can change it. The signed compiler shrank from
1,530,720 to 1,465,056 bytes.

### Shared imported ASTs and ad hoc signing on 13 December 2026

On an M2 Pro, each [direct build](../zen-native) constructed 51 imported
interface ASTs and reused them 531 times, including during registry
generation. That avoided 91.2% of the conversions from parsed header
snapshots to ASTs. Callers still select declarations in dependency order
and check their own imports and generic instantiations. The
[Zen linker](../../src/compiler/macho_link.z) signs the image in memory using a
host SHA-256 primitive. There is no signing subprocess.

The table shows medians over 24 builds per cell. Two rounds of 12 pairs
alternated which compiler ran first. Each version rebuilt its own source
tree, with 49 Zen inputs before and 51 after adding the signer and SHA-256
adapter. Both used ten workers and the same prebuilt Tree-sitter library
object. Timing included the launcher, fresh interface and registry generation,
compilation, linking, signing, publication and process exit. All 144 signed
children matched their respective parents byte for byte.

| Parent and host configuration | Previous | Shared ASTs and Zen signing | Time saved |
| --- | ---: | ---: | ---: |
| Fresh parent, rebuild host | 362.8 ms | 354.5 ms | 2.3% |
| Fresh parent, cached host | 305.3 ms | 292.9 ms | 4.1% |
| Warm parent, cached host | 152.3 ms | 128.5 ms | 15.7% |

The cached cases disabled C and C++ compilation. Only the warm case ran
`--list-backends` on the new parent before starting the timer. Warm builds
ranged from 105.0 to 240.9 ms after the change. The fresh host rebuild was
particularly noisy, with a range from 270.5 to 1,031.2 ms. The 100 ms
end-to-end goal remains open.

For a repeatable measurement of the installed build, use
`./dev/benchmark-mac --direct --runs=12 --profile`
with [the Tree-sitter path set](../README.md#shared-interface-parsing-and-arm64-emission).
That separate run measured a 122.94 ms warm median. In five additional
instrumented builds, compilation took a median 65.66 ms, source parsing
and header projection 21.27 ms, registry generation 6.05 ms, discovery
3.62 ms and linking with signing 7.64 ms. The launch probe took 158.87 ms
to reach `main` on first use and 2.45 ms on second use. Each phase has its
own median.

A separate scheduling check reused one installed warm parent, rotated
the worker counts and verified each signed child against that parent.
Across 12 builds each, 8, 10, 12 and 14 workers took medians of 128.38,
110.05, 116.31 and 115.85 ms respectively. The launcher keeps its default
of ten workers.

### Direct launcher and in-memory interfaces on 13 December 2026

Each cell is the median of 20 end-to-end builds on the same M2 Pro,
in two rounds of eight and twelve runs, alternating which path ran first.
Both paths used ten Zen workers, the same compiler, a prebuilt Tree-sitter
library object and all 49 Zen sources. The clock ran from launching Make
or the direct script until the signed child was on disk and the command
exited. The warm case ran `--list-backends` before the timer. The cached
cases used `CC=false CXX=false`. Every one of the 120 children matched
its parent.

| Parent and host configuration | Make with staged headers | Direct with in-memory headers | Reduction |
| --- | ---: | ---: | ---: |
| Fresh parent, rebuild host | 404.4 ms | 366.4 ms | 9.4% |
| Fresh parent, cached host | 365.4 ms | 315.3 ms | 13.7% |
| Warm parent, cached host | 212.4 ms | 152.7 ms | 28.1% |

Warm direct runs ranged from 130.6 to 387.9 ms. The 100 ms goal remains
open. In five separate profiled runs, the median warm time to enter
`main` was 49.9 ms through Make and 9.9 ms through the launcher.
Compilation took 89.8 ms and linking took 9.1 ms on the direct path.
Signing overlapped cleanup and took 23.9 ms. An independent launch
probe reached `main` in 204.4 ms on first use and 3.1 ms on second use.
Machine load varied, so compare paths within each experiment.

#### Direct objects versus assembly text

Before the launcher change, six alternating runs per path used fixed
interfaces, a warm compiler and cached host objects. Both wrote 49
module files, launched Zen separately for linking and produced the same
signed executable. The clock included emission, assembly where needed,
linking and signing. It excluded interface generation and Make.

| Path | Emit | Assemble | Zen link and sign | Total |
| --- | ---: | ---: | ---: | ---: |
| `--emit=mac-arm64` then Clang | 115.7 ms | 603.9 ms | 24.5 ms | 759.8 ms |
| `--emit=mac-object` | 100.0 ms | — | 26.1 ms | 125.5 ms |

Both emission and Clang assembly used up to ten workers. Each column
reports its own median. Direct machine code in Mach-O objects saved 83.5%
of the time, mostly by avoiding 49 assembler invocations.

### One Zen process on 13 December 2026

The two paths used the same compiler, sources and prebuilt Tree-sitter
object on an M2 Pro. Each row reports medians from eight runs per path,
alternating which path ran first. The clock ran from invoking Make
through signing, installation and cleanup. Six Make jobs and ten Zen
workers rebuilt all 49 Zen modules, interfaces and registry every time.

| Parent and host configuration | Two processes with object files | One process with objects in memory |
| --- | ---: | ---: |
| Fresh parent, rebuild host | 335.6 ms | 337.4 ms |
| Fresh parent, cached host | 331.5 ms | 325.1 ms |
| Warm parent, cached host | 181.4 ms | 169.9 ms |

The warm rebuild saved 6.3%. Full rebuild times overlapped considerably.
In a separate five-run profile the warm build spent a median 62.0 ms
compiling modules, 0.8 ms collecting objects, 6.6 ms linking and 14.2 ms
signing. Launching a freshly signed compiler with `--list-backends` took
154.7 ms to reach `main` on first use and 2.0 ms on second use. The
first launch alone exceeded the 100 ms end-to-end goal.

### Where the time went on 13 December 2026

These measurements used the file-based path, before `--build-mac`.

The import index cut calls to `read_import` from 82,638 to 389 on the same
49 inputs. Parsing still ran, the index had to be built and searched, and
all the bodies still needed checking and code generation. On a fixed input
set, the median CPU time for the single-worker batch stayed around 694 ms
across that change. A call count alone gives no estimate of wall time saved.

The next changes overlapped host preparation with Zen, parsed generated
headers in the projection workers, reused snapshots after checking file
identity, simplified name lookup and reduced copying in the Mach-O writer.
The [build diagrams](../../docs/header-build-states.md) show the dependency
ordering. The hash calculation uses the 64-bit compiler host's available
range to process eight bytes per reduction.

Eight alternating runs per version and configuration used six Make jobs
and ten compiler workers on the same Apple silicon Mac. Each timed build
started at Make invocation and ended after linking, signing and cleanup.
Every child matched its parent byte for byte and became the next seed.
The full build starts with a compiler and the Tree-sitter library object.
The other configurations also reuse the host objects. Every configuration
regenerates the interfaces, registry and all 49 Zen objects.

| Self-build configuration | Before | After | Median reduction |
| --- | ---: | ---: | ---: |
| Fresh parent, rebuild host | 582.8 ms | 518.7 ms | 11.0% |
| Fresh parent, cached host | 516.4 ms | 481.3 ms | 6.8% |
| Warm parent, cached host | 268.9 ms | 234.3 ms | 12.9% |

The full runs varied considerably, from 472 to 778 ms after the change.
A separate seven-run comparison using identical sources and warm binaries
measured the batch alone at 154.7 ms before and 132.4 ms after, including
interface generation and publication. The object bytes matched.

Five [profiled builds](../benchmark-mac) with a warm parent measured a
median 224.9 ms overall, including 84.2 ms for parallel module compilation.
The median time outside that phase was **136.8 ms**, calculated within
each run before taking the median. Make, process launches and cleanup took
64.6 ms, input and header preparation 38.1 ms, publication 8.6 ms, and
object loading, linking and signing 26.9 ms. These medians need not sum.
The launch probe reached `main` in 232.8 ms on first use and 2.8 ms on
second use. The 100 ms end-to-end goal remains open.

### Launch time and the rest of the build

On 12 December 2026, seven alternating runs per version on a 12-core Apple silicon Mac measured **362 ms** for the full signed rebuild. Make ran with six jobs. The compiler moved from six workers to ten and scheduled larger modules first. Each child became the next seed. All 28 timed children matched their parents byte for byte.

| Host preparation | Previous wall | Current wall | Reduction | Previous CPU | Current CPU |
| --- | ---: | ---: | ---: | ---: | ---: |
| Rebuild host objects | 438 ms | **362 ms** | 17.4% | 1,302 ms | 1,374 ms |
| Reuse host objects | 462 ms | **389 ms** | 15.8% | 840 ms | 936 ms |

The full runs started with the previous compiler and the Tree-sitter library object. The clock covered Make, fresh interfaces, backend discovery, all 49 Zen inputs, host compilation, linking and signing. Cleanup before Make and the byte comparison after it were outside the clock. Host compilation overlaps the compiler launch. The cached runs used `CC=false CXX=false`. More workers used more aggregate CPU time. The seven current full runs took 370, 346, 345, 358, 366, 362 and 399 ms.

#### Before main

The [native profile](../benchmark-mac) timestamps the first statement of `main`. Across five freshly linked compilers, `--list-backends` took a median **170.74 ms** to reach that statement, 0.04 ms to produce the inventory and 0.36 ms to exit. The second launch reached `main` in 1.67 ms. The earlier 216 ms measurement below timed the entire command.

A separate control experiment launched fresh executables with `posix_spawn` and timed the first byte written to a pipe at entry to `main`. The tiny C program wrote that byte and exited. The Zen program also printed its backend inventory. Each row gives medians over five freshly linked files and their immediate second launches.

| Program | Linker | First launch to marker | Second launch to marker |
| --- | --- | ---: | ---: |
| Zen compiler | Zen | 175.7 ms | 1.8 ms |
| Zen compiler | Apple via Clang | 156.0 ms | 2.0 ms |
| Tiny C | Zen | 147.0 ms | 1.5 ms |
| Tiny C | Apple via Clang | 138.2 ms | 1.6 ms |

The delay occurs on this Mac's launch path before compiler work starts. The control reproduced it with no Zen code and Apple's linker. The experiment does not identify the system component responsible. First launch alone exceeded the 100 ms target.

#### Wall time by phase

Seven separate instrumented full builds per version timed the boundaries of the driver, with Make's command output marking the start of the batch invocation. These are independent medians in milliseconds. The rows need not sum to the median of whole builds.

| Phase | Previous | Current |
| --- | ---: | ---: |
| Make setup through batch invocation | 39.1 | 41.2 |
| Batch invocation to main | 161.3 | 167.4 |
| Inputs and adjacent headers | 4.9 | 5.0 |
| Parsing and interface projection | 18.8 | 13.7 |
| Backend registry | 11.0 | 10.7 |
| Import discovery and catalog preparation | 20.5 | 9.9 |
| Parallel module compilation | 98.6 | 68.5 |
| Publication and release | 25.4 | 7.2 |
| Batch end to linker main | 8.8 | 7.8 |
| Read objects | 2.0 | 1.6 |
| Resolve symbols, relocate and write Mach-O | 12.7 | 8.3 |
| Sign | 11.7 | 12.1 |
| Final publication, cleanup and Make exit | 11.8 | 11.5 |
| **All work excluding batch launch to main** | **266.5** | **199.0** |

The [batch driver](../../src/compiler/batch_driver.z) preserves argument order for diagnostics and publication. Workers rebase cached interface rows into private catalogs during compilation. On macOS the [driver](../../src/compiler/driver.c) uses an exclusive rename for new outputs, retaining the hard-link fallback. The [linker](../../src/compiler/macho_link.z) resolves each symbol once and reuses its target across relocations.

Run [the benchmark](../README.md#shared-interface-parsing-and-arm64-emission) with `--native --files --profile` to measure the file-based path and a separate instrumented build. It groups Make setup and launch together, measures first and second launches separately, and reports a warm-parent rebuild with cached host objects. The latter took 222 ms in this run. The warm measurement includes all Zen sources, linking and signing.

### Earlier move to one batch for the whole compiler

On 12 December 2026, the native build moved [registry generation](../../src/compiler/registry_writer.z) into the compiler. It reads the current backend imports after workers project the interfaces. This removes a helper link, its two launches and the second compilation batch. The driver parsed 49 interfaces and reused 524 snapshots per generation, down from 75 parses across two batches. The new build has 49 Zen inputs including the registry writer, plus the imports list. The previous build had 48 plus a standalone generator.

[Generic lookup](../../src/compiler/signature_imports.z) visits candidates in the requested name bucket and checks their declaration spans. Lowering reuses checked operands. The Mac backends [compute type layouts](../../src/compiler/apple_abi.z) in dependency order and the [object writer](../../src/compiler/emit_macho_object.z) reuses symbols and fixed instruction encodings.

Five alternating runs per version on Apple silicon gave these medians. Both used six jobs, a previous native compiler and a precompiled Tree-sitter library object. Full runs rebuilt all other host objects. Cached runs used `CC=false CXX=false`. Every run regenerated interfaces, reflected the backend list, compiled all Zen sources, linked and signed a new compiler. Timing started at Make invocation and stopped at exit. Cleanup and byte comparison were outside the clock. All 20 children matched their parents byte for byte and became the next seed.

| Host preparation | Previous wall | Current wall | Reduction | Previous CPU | Current CPU |
| --- | ---: | ---: | ---: | ---: | ---: |
| Rebuild host objects | 1,012 ms | **538 ms** | 46.8% | 1,779 ms | 1,474 ms |
| Reuse host objects | 1,042 ms | **537 ms** | 48.5% | 1,133 ms | 886 ms |

| Build | Five elapsed times in ms |
| --- | --- |
| Previous, full | 1,012 · 939 · 1,045 · 1,002 · 1,102 |
| Current, full | 620 · 518 · 511 · 574 · 538 |
| Previous, host cached | 982 · 1,069 · 1,042 · 1,070 · 925 |
| Current, host cached | 535 · 537 · 529 · 601 · 587 |

Host compilation overlaps Zen compilation. CPU time sums user and system time across child processes. The [standard benchmark](../benchmark-mac) measured 512 ms full and 561 ms cached in a separate three-run sample. With `--native --profile` another run measured 588 ms and 548 ms. These differences illustrate the variation between runs.

Five additional cached builds traced through Make output spent a median 52 ms before the batch command, 451 ms from that command to the link command, and 52 ms from there through exit. These intervals include process startup. With `--native --profile`, five freshly linked compilers took a median 216 ms to print `--list-backends` on their first launch and 3 ms on their second. An independent sample measured 275 ms and 6 ms. This measures startup and inventory printing together. It does not identify the operating system work responsible for the delay. The first launch alone exceeded the 100 ms end-to-end goal on this machine.

All 294 outputs for the same 49 inputs across six formats matched the previous compiler. A separate comparison of 145 source files matched output, diagnostics and exit status in 387 cases. See [backend coverage](../../docs/target-coverage.md) and [how to reproduce the self-build](../README.md#native-rebuilds-from-a-previous-zen-compiler).

### Earlier shared interface generation and semantic analysis

The previous native build used two batches. The first compiled 46 compiler inputs plus the registry generator. The second compiled the generated registry and the driver after the new backend definitions existed. Each batch shared parsed interfaces by file identity. Some interfaces appeared in both batches.

[Zen](../../src/compiler/compiler.z) derives public declarations from the module AST before resolving imports. The [host driver](../../src/compiler/batch_driver.z) keeps them in temporary files while it builds the import catalogs. Workers reuse the source AST for semantic checks, lowering and emission. Standalone `--emit=zh` still validates definitions. The [signature builder](../../src/compiler/signature_table.z) indexes candidates by name hash, then compares the spelling in declaration order. Constants, types and functions reuse [one list of resolved imports](../../src/compiler/signature_imports.z).

A separate instrumented build compared the old and new build plans on identical updated sources with the same compiler. The counts include the reflection tool. The plans produced the same 48 compiler objects, 50 interface files, registry source, generator object and linked compiler byte for byte.

| Work per native generation | Separate extraction | Shared batches | Reduction |
| --- | ---: | ---: | ---: |
| Source parses | 75 | 49 | 34.7% |
| Interface parses | 354 | 75 | 78.8% |
| Signature table builds | 75 | 49 | 34.7% |
| Function body checks | 6,217 | 3,800 | 38.9% |

On 12 December 2026, five alternating builds of each version cut the median full self-build by **55.2%** on Apple silicon. Both versions used six Make jobs, an existing native Zen compiler and a precompiled Tree-sitter library object. The updated compiler used six workers per batch. Each timed generation produced the next seed. All 20 executables matched their respective parents byte for byte.

| Host preparation | Previous wall time | Updated wall time | Reduction | Previous CPU time | Updated CPU time |
| --- | ---: | ---: | ---: | ---: | ---: |
| Rebuild CLI, parser, host shims and registry entry | 3,357 ms | **1,503 ms** | 55.2% | 3,556 ms | 2,199 ms |
| Reuse those objects with `CC=false CXX=false` | 3,664 ms | **1,466 ms** | 60.0% | 3,019 ms | 1,450 ms |

These are medians. CPU time sums user and system time across build processes and threads. The clock includes Make, fresh interfaces, reflection tool, registry, all 48 Zen inputs, linking and ad hoc signing. Cleanup before a run and the executable comparison afterward are outside the clock. For the full runs only the library dependency and prior compiler were already built.

| Build | Five wall times in ms |
| --- | --- |
| Previous, full | 3,094 · 5,460 · 3,357 · 3,103 · 4,501 |
| Updated, full | 1,218 · 1,260 · 1,503 · 1,780 · 1,729 |
| Previous, host cached | 3,751 · 3,853 · 3,568 · 3,664 · 3,048 |
| Updated, host cached | 1,866 · 1,241 · 1,323 · 1,466 · 1,591 |

System load varied substantially. A separate [three-run benchmark](../benchmark-mac) taken in sequence returned 3,259 ms and 3,092 ms full medians, then 3,840 ms and 2,832 ms host-cached medians for the previous and updated compilers respectively. The five-run comparison alternated the order of the two versions each round to reduce the effect of changing load. The 100 ms goal remains open.

### After the module AST migration

After moving semantic analysis to the [module AST](../../src/compiler/ast_module.z) on 12 December 2026, the installed compiler rebuilt all 48 inputs on Apple silicon. Each of the six runs rebuilt the interfaces and registry, emitted objects, linked and signed the executable, and reproduced its parent byte for byte. The benchmark starts with Tree-sitter compiled. It checks the output after timing.

| Host preparation | Three runs (ms) | Median |
| --- | --- | ---: |
| Recompile host shims, CLI, registry entry and parser | 2795, 2732, 3054 | **2.795 s** |
| Reuse those objects with `CC=false CXX=false` | 2494, 2503, 2472 | **2.494 s** |

The source inventory changed between measurements. The timings below provide context only.

### Before the module AST

On 12 December 2026, the [native benchmark](../benchmark-mac) used a previous Zen-linked compiler to rebuild all 46 inputs on Apple silicon. Every timed build reproduced its parent executable byte for byte. The clock covers Make invocation, header extraction, registry generator compilation and execution, object emission, linking and ad hoc signing. Comparison runs outside the clock.

| Host preparation | First three runs (ms) | Final installed compiler (ms) | Final median |
| --- | --- | --- | ---: |
| Recompile host shims, CLI, registry entry and parser | 2445, 2707, 2415 | 2928, 2651, 2917 | **2.917 s** |
| Reuse those objects with `CC=false CXX=false` | 2281, 2192, 2117 | 2590, 2767, 3081 | **2.767 s** |

The first run preceded the addition of `strtoull` to the linker's imports for the execution harness. Its medians were 2.445 s and 2.192 s. These runs measure elapsed time on a shared machine. They do not isolate the cost of the source change.

Both paths start with a compiled Tree-sitter library object. Zen generates fresh interfaces, builds its reflection tool, emits ARM64 objects and links the executable. macOS provides signing and the system runtime. The older cached measurement below reused the generated interfaces and registry and covered 42 inputs. The differences in work prevent a direct speed comparison. See [how to reproduce the measurement](../README.md#native-rebuilds-from-a-previous-zen-compiler).

## Direct Mach-O self-builds

On 12 December 2026 the [Apple silicon benchmark](../benchmark-mac) rebuilt all 42 inputs using three compiler binaries. Each binary built its own successor. The benchmark rotated the order of the three paths each round. Every generated file matched the reference for its path and every linked executable matched its parent byte for byte. The separate `make check-zen-mac` check also found identical linked compilers from the assembler and direct object paths.

| Path | Full runs (ms) | Full median | Cached runs (ms) | Cached median |
| --- | --- | ---: | --- | ---: |
| C via Clang `-O2` | 2916, 2690, 2549 | 2.690 s | 1514, 2025, 2379 | 2.025 s |
| ARM64 via Clang assembler | 3521, 3388, 3316 | 3.388 s | 2317, 2693, 2253 | 2.317 s |
| Direct ARM64 Mach-O | 2506, 2259, 2209 | **2.259 s** | 1336, 1585, 1266 | **1.336 s** |

Full runs include interface extraction, registry generation, parser, driver and host objects. They start with the previous compiler, C++ bootstrap and Tree-sitter library available. Cached runs reuse the preparation work. Both regenerate all Zen modules and link the compiler. C and assembly use six workers. Direct object builds send the Zen-generated objects straight to the linker. Verification happens after timing. See [how to run the benchmark](../README.md#shared-interface-parsing-and-arm64-emission).

The median full object run spent 953 ms preparing inputs, 1,237 ms compiling Zen and 69 ms linking. The median cached run spent 1,263 ms compiling Zen and 73 ms linking. Skipping the assembler reduced total time by 33.3% full and 42.3% cached on these sources. Both native paths use the same register allocator. In an earlier run grouped by path, the object medians were 2.179 s and 1.296 s. These wall-clock timings vary with system load.

For a separate small-file measurement the object-built compiler took a median **4.50 ms** over 20 launches after one warmup to compile the [13 arithmetic functions](../../tests/compiler/zen_usize_arithmetic.z) to a new object file. That includes process startup and writing the object, and excludes linking.

### Native code checks

The previous compiler and the new compiler both emitted assembly for the same 42 updated inputs. Single-register loads and stores fell from 101,154 to 93,198 (−7.9%). Total instruction lines fell from 231,170 to 229,290 (−0.8%). These static counts include changes to register allocation, temporary values and trap placement.

An independent comparison assembled each module with Clang and checked Zen's objects after resolving local branch relocations. The 229,290 instructions, 19,936 literal bytes, 9,297 external or data relocation references and 455 exports matched. The [coverage suite](../../docs/target-coverage.md) includes a linked machine-code comparison and a test with twelve live scalars across a mutating call.

## Mac self-builds with 40 inputs

On 12 December 2026 the [Mac benchmark](../benchmark-mac) ran twice on Apple silicon. Both copies had the same six backends. The second added the [ARM64 code generation changes](../../src/compiler/emit_mac_arm64.z) and [indexed local call lookup](../../src/compiler/signature_imports.z). Each row measures three successive generations with six compiler or assembler workers. Every generation regenerated all 40 inputs, linked a compiler, matched the reference files and produced a byte-identical copy of its parent.

| Self-build | Before (ms) | After (ms) | Median before → after | Change in time |
| --- | --- | --- | --- | ---: |
| Direct ARM64, full | 4421, 4671, 4763 | 3296, 3290, 3423 | 4.671 → 3.296 s | −29.4% |
| Direct ARM64, cached | 3135, 3335, 3166 | 2246, 2121, 2097 | 3.166 → 2.121 s | −33.0% |
| C via Clang `-O2`, full | 2952, 2725, 2923 | 3210, 2953, 3367 | 2.923 → 3.210 s | +9.8% |
| C via Clang `-O2`, cached | 2075, 2242, 1864 | 1818, 2024, 1863 | 2.075 → 1.863 s | −10.2% |

Full builds include interface and registry generation, the parser, driver and host objects. Cached builds reuse this preparation. Both start with the bootstrap executable and Tree-sitter library ready. Verification runs outside the timer. In the median full ARM64 build, preparation took 1,165 ms, Zen took 1,322 ms and assembly plus linking took 810 ms. The full C result was slower. In the two median C runs, Zen emission fell from 474 to 452 ms while compilation and linking rose from 1,410 to 1,737 ms. These are sequential wall-clock samples on a shared machine.

### Comparing the compiler binaries

The optional `--profile` runs each compiler on the same batch, verifies identical output within each revision and reports emission time separately. Each entry is a median of three runs including startup, parsing, checking, lowering and writing the files. Native compilation and linking are excluded.

| Compiler running | Output | Before | After |
| --- | --- | ---: | ---: |
| C via Clang | C | 252 ms | 217 ms |
| Direct ARM64 | C | 1,653 ms | 1,124 ms |
| C via Clang | ARM64 assembly | 257 ms | 232 ms |
| Direct ARM64 | ARM64 assembly | 1,741 ms | 1,006 ms |

For a separate comparison, both emitters compiled the same 40 updated sources and interfaces. The assembly went from 268,413 to 210,663 instruction lines (−21.5%) and from 7,974 to 2,024 calls to `_memcpy` (−74.6%). These are static counts. The emitter now uses paired loads and stores for small copies, passes immutable scalars directly and forwards return registers or the caller's result buffer. It still stages arguments with side effects in source order.

## Earlier Linux ARM64 builds with 33 inputs

On 12 December 2026, the two-core Linux ARM64 VM ran GCC 14.2 at `-O2` and [TinyCC 0.9.28rc](https://github.com/TinyCC/tinycc/tree/79ba990875c3c316f8cd06672896063e38f40887). The [benchmark](self.sh) timed a single `make -j2` invocation from sources through the linked compiler. After each run it compared all 33 generated C files to the reference. Each same-toolchain executable matched its parent byte for byte and became the compiler for the next run.

| Zen executable running | C compiler for Zen modules | Inputs | Original median | After catalog indexing | Final runs (ms) | Final median |
| --- | --- | --- | ---: | ---: | --- | ---: |
| GCC-built | GCC | Full | 3.709 s | 3.581 s | 3339, 3282, 3225 | 3.282 s |
| GCC-built | GCC | Cached | 3.556 s | 3.254 s | 2824, 3051, 3280 | 3.051 s |
| TinyCC-built | TinyCC | Full | 6.591 s | 2.018 s | 1121, 1120, 1099 | 1.120 s |
| TinyCC-built | TinyCC | Cached | 6.390 s | 1.898 s | 826, 826, 828 | 0.826 s |
| GCC-built | TinyCC | Cached | 0.591 s | 0.341 s | 255, 252, 257 | 0.255 s |

Full builds start with existing executables for Zen and the C++ bootstrap. The latter generates the interfaces. Cached builds reuse those interfaces and the parser, entry point and host objects. All rows regenerate the Zen modules and link with the system C++ driver. The last row starts from the same optimized compiler each time. Its output is much slower at compiling the next generation. The earlier roughly 11-second TinyCC measurement used a separate serial fixed-point check. That check now uses shared parsing.

## How TinyCC rebuilds itself

On the same VM, a TinyCC-built TinyCC compiled and linked its own compiler in 61, 76, 52, 52 and 56 ms. The median was **56 ms**. Each new executable matched the preceding one byte for byte. This was the single-translation-unit compiler in a configured source tree with headers and runtime library ready. It excludes configuration, rebuilding the runtime and running the test suite.

To reproduce from that configured source tree with the installed TinyCC on PATH, build the first generation with `tcc -I. -DONE_SOURCE=1 -o tcc1 tcc.c -ldl -lpthread -lm`. Time `./tcc1 -I. -DONE_SOURCE=1 -o tcc2 tcc.c -ldl -lpthread -lm`, run `cmp tcc1 tcc2`, then use the child as the next compiler.

| Stage | TinyCC | Zen |
| --- | --- | --- |
| Inputs | [tcc.c](https://github.com/TinyCC/tinycc/blob/79ba990875c3c316f8cd06672896063e38f40887/tcc.c#L21-L29) includes [libtcc.c](https://github.com/TinyCC/tinycc/blob/79ba990875c3c316f8cd06672896063e38f40887/libtcc.c#L21-L65) and the target implementation in one compilation. | [Make](../../Makefile) launches Zen separately for each compiler module and `std/mem.z`. Baseline profiling counted 298 parses over 81 distinct path strings. The compiler parsed `syntax.zh` 28 times. |
| Name lookup | [tok_alloc](https://github.com/TinyCC/tinycc/blob/79ba990875c3c316f8cd06672896063e38f40887/tccpp.c#L498-L520) interns identifiers. [sym_find](https://github.com/TinyCC/tinycc/blob/79ba990875c3c316f8cd06672896063e38f40887/tccgen.c#L710-L716) uses a token ID to find its current binding. | [catalog_module_of](../../src/compiler/imports.z#L69) searches indexed module boundaries. [next_child](../../src/compiler/syntax.z) skips descendants using the size stored in each row. |
| Code generation | [gen_function](https://github.com/TinyCC/tinycc/blob/79ba990875c3c316f8cd06672896063e38f40887/tccgen.c#L8700) handles a function while parsing. The [ARM64 emitter](https://github.com/TinyCC/tinycc/blob/79ba990875c3c316f8cd06672896063e38f40887/arm64-gen.c#L115-L124) writes instruction words to a section buffer. | [CompilerEnv](../../src/compiler/compiler.z) checks and lowers each body to shared IR. C emission writes source that a separate C compiler parses and compiles. |
| Linking | [TinyCC's ELF writer](https://github.com/TinyCC/tinycc/blob/79ba990875c3c316f8cd06672896063e38f40887/tccelf.c#L3227-L3240) finishes the executable in the same process. | The system linker combines the generated objects, C entry point, parser and C++ host bindings. |

## Profile before indexing

A separate diagnostic run timed calls in the generated compiler using the process CPU clock. It summed **serial CPU time for emitting C** across all 33 inputs, excluding native compilation and linking. Instrumentation and rounding affect these values.

| Work | GCC-built Zen | TinyCC-built Zen |
| --- | ---: | ---: |
| Read inputs, parse and assemble interfaces | 117 ms | 100 ms |
| Load signatures | **671 ms** | **9,911 ms** |
| Check function bodies | 60 ms | 636 ms |
| Lower bodies | 8 ms | 116 ms |
| Write C bodies | 12 ms | 84 ms |
| Total including other work | 868 ms | 10,894 ms |

Counting calls separately found 20,216,959 calls to `next_child` and 412,835,333 row visits. Of those visits, 198,499,216 came through `catalog_module_of` and 142,050,293 through sibling advancement.

A temporary experiment built a side table of the offset after each subtree, once per immutable syntax snapshot. Traversal jumped past descendants when looking for siblings. That reduced visits to 31,571,779 (92.4% fewer) with identical C for every module. With counters enabled in both versions, serial generation CPU time fell from 1.05 s to 0.47 s for GCC-built Zen and from 11.38 s to 4.32 s for TinyCC-built Zen. This experiment modified temporary C only. It did not measure linked self-builds or validate a production implementation.

## What changed in Zen

The [compiler](../../src/compiler/compiler.z) builds two catalog indexes per compilation. Source positions identify the owning interface module. Name hashes narrow the search for exported declarations. [Type lookup](../../src/compiler/signature_records.z) compares the full spelling, respects visibility and preserves source order when keys collide. The compiler releases both buffers after compilation, including on error.

[Imported template discovery](../../src/compiler/signature_imports.z) iterates until no new signatures appear. This avoids retaining a stack frame per declaration on every pass. The old and indexed compilers produced identical C and IR for all 33 original inputs. This first step reduced full TinyCC self-build time by 69%.

The next step records helper calls as imported templates are instantiated. Lookup checks the spelling, call form and module visibility before selecting a helper. The compiler frees the call list when discovery finishes. The [parser snapshot](../../src/host/zen_host_parse.h) also stores a 16-bit descendant count per node. This increases the internal row size from 12 to 14 bytes and lets [sibling traversal](../../src/compiler/syntax.z) skip entire subtrees. The host and compiler must agree on the row layout. Both versions produced identical C and IR for all 33 inputs from the indexed baseline.

Together these changes reduced full TinyCC self-build time a further 44.5%, or 83.0% from the original baseline. A separate [incremental build](bootstrap.sh) test touched `emit_c.z`. The [Makefile](../../Makefile) tracks when an interface was extracted separately from when its contents changed. Only one compiler module regenerated. The three rebuilds took 1133, 1128 and 1098 ms, down from a 3280 ms median for all 32. Adding a public function still regenerated all 32.

## Shared parsing and direct Mac self-builds

On 12 December 2026 the [Mac benchmark](../benchmark-mac) rebuilt the compiler from 39 Zen inputs on Apple silicon, including the shared backend code and generated registry. A batch parsed 57 interfaces and reused 314 snapshots. The C-built seed generated identical C in 421, 424 and 449 ms with individual processes and 219, 210 and 213 ms with one batch. The median emission time fell 49.8%. These measurements include process startup and file I/O.

| Mac compiler and generation path | Inputs | Prior 37-input median | Three generations (ms) | 39-input median |
| --- | --- | ---: | --- | ---: |
| Clang `-O2` via C | Full | 2.130 s | 2450, 2660, 2559 | **2.559 s** |
| Clang `-O2` via C | Cached | 1.506 s | 1739, 1397, 1442 | **1.442 s** |
| Direct ARM64 assembly | Full | 3.323 s | 3934, 3998, 3787 | **3.934 s** |
| Direct ARM64 assembly | Cached | 2.611 s | 2682, 2613, 2643 | **2.643 s** |

Each timed run uses the previous generation to regenerate every Zen input, invokes six compiler or assembler workers and links a Mach-O executable. Full runs rebuild interfaces, the Zen registry generator and its outputs, the grammar parser, the C driver and the C++ host objects. Cached runs reuse those inputs. Both start with a built C++ bootstrap and Tree-sitter library. Setup, seed generation and verification are outside the timer. Every source or assembly output matched the seed output for that path and every child executable matched its parent byte for byte.

The [native emitter](../../src/compiler/emit_mac_arm64.z) reads typed IR inside Zen. The [Makefile](../../Makefile) also provides `check-zen-mac-arm64` for an assembly self-build. Clang supplies the assembler and linker.

In the median full ARM64 run, preparation took 997 ms, Zen took 2,072 ms, and assembly plus linking took 864 ms. The corresponding C run took 1,036, 475 and 1,048 ms. Preparation increased from 569 ms for ARM64 and 547 ms for C in the previous run. The builds differ in module count, interfaces, registry generation and compiler code, so this comparison cannot isolate the registry cost.

### Linux ARM64 with the registry

The 39-input [VM benchmark](self.sh) using GCC 14.2 with two jobs took 4,967, 4,743 and 4,870 ms for full builds (median **4.870 s**) and 4,036, 3,874 and 3,919 ms with cached inputs (median **3.919 s**). This run preceded the move of symbol checks into `link_name.z`. TinyCC timings below are from the earlier compiler.

### Earlier Linux ARM64 comparison with shared parsing

The [VM benchmark](self.sh) ran with two jobs and the same TinyCC revision as above. The batch variant runs two compiler workers, each with its own cache, then invokes Make to finish the build. The standard build overlaps C generation with native compilation. Times include those scheduling differences.

| TinyCC-built Zen → TinyCC | Three generations (ms) | Median |
| --- | --- | ---: |
| Full, individual | 1169, 1287, 1288 | 1.287 s |
| Full, batched | 1165, 1044, 1139 | **1.139 s** |
| Cached, individual | 873, 858, 836 | 858 ms |
| Cached, batched | 826, 824, 852 | **826 ms** |

In the same run GCC → GCC took 3.471 s full and 3.137 s cached. GCC → TinyCC took 271 ms cached. The latter is a mixed-toolchain build. The earlier Linux numbers above come from a different run. Compare paired rows within one run.


## ARM64 on macOS

The [Mac build](../README.md#run-zen-directly-on-an-apple-silicon-mac) produced a Mach-O executable through Clang. Both `-O0` and `-O2` builds regenerated the same 33 C files byte for byte. The Linux timings above apply only to the VM.

In the `-O0` build directory, Apple Clang 21 produced 48 distinct mnemonic spellings across 124,302 disassembly lines for the 33 Zen-generated objects. The 20 most frequent covered 97.3% of those lines. This counts aliases, conditional branch spellings and any data decoded as instructions. It excludes the driver, host runtime, parser and linker. Rare instructions can still be essential. The [backend design](../../docs/compiler-reference.md#appendix-g-physical-instruction-inventory) lists 71 opcode names and six optional atomic operations.

```sh
otool -tv build/obj/zen-*-self.o build/obj/zen-std-mem.o |
    awk '/^[0-9a-f]+[[:space:]]/ { count[$2]++ } END { for (op in count) print count[op], op }' |
    sort -nr
```

A hand-written leaf for the [checked `usize` add](../../tests/compiler/zen_usize_arithmetic.z) used four instructions. It matched the generated C on all ordered pairs drawn from zero, one, two, the two values around the high bit, and the largest two values. Thirty returned the same sum and nineteen aborted on overflow. This example shows a minimal implementation. The standalone backend emits a general stack frame and checks the same carry flag.

```asm
.text
.p2align 2
.globl _checked_add
_checked_add:
    adds x0, x0, x1
    b.cs Loverflow
    ret
Loverflow:
    b _abort
```
