# Hello, world! in C and Zen

On an Apple silicon Mac, [bootstrap Zen](../../README.md#run-zen-directly-on-an-apple-silicon-mac) once. From the repository root run

```sh
./dev/bench/hello/run 9
```

For execution alone run `./dev/bench/hello/run --hot 21`. This builds temporary workers at **Zen `-O0`, `-O1` and `-O2`** alongside Clang `-O0`, `-O2` and `-O2` with overflow traps. It reports nanoseconds per complete chain. All three Zen levels retain overflow checks.

The full command uses the compiler default (`-O1`). To measure a specific level, put it before the round count, for example `./dev/bench/hello/run -O2 9`. This selects the same level for Zen executable builds, object builds, warm launches, the linker comparison and repeated execution. The runner and the reference calculation always use the compiler default.

The full command prints its output directory under `build/mac-arm64`. Each case keeps the C and Zen sources and three runnable programs named `clang-o0`, `clang-o2` and `zen`. The hello directory also contains the two object files and the executables produced by swapping linkers. The default is five timed rounds. Set `ZEN` to override the compiler.

## Build only hello

[hello.c](hello.c) and [hello.z](hello.z) write the same 14 bytes and return failure if the write fails. Both link the same prebuilt host object. These commands build them without the benchmark.

```sh
out=$(mktemp -d)
clang -std=c11 -O2 -c src/host/zen_host_file.c -o "$out/host.o"
clang -O0 -Isrc/host dev/bench/hello/hello.c "$out/host.o" -o "$out/hello-c"
./build/mac-arm64/zen-native --build-mac --memory --interfaces dev/bench/hello \
    -o "$out/hello-zen" --objects "$out/host.o" -- dev/bench/hello/hello.z
"$out/hello-c"
"$out/hello-zen"
stat -f '%N %z bytes' "$out/hello-c" "$out/hello-zen"
```

## ARM64 call chains on 14 December 2026

On an M2 Pro, we ran `./dev/bench/hello/run --hot 13` four times in the order
before, after, after, before. Each Zen column gives the median of 26
samples in nanoseconds per complete chain. Each sample executes five
million step calls and checks the result. The Clang columns use the two
after runs. The checked build traps on unsigned overflow.

| Functions | Zen -O2 before | Zen -O2 after | Time change | Clang -O2 checked | Clang -O2 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 106.5 | 108.5 | +1.9% | 114.5 | 102 |
| 1,000 | 1,567.5 | 959.5 | −38.8% | 1,403.5 | 1,036 |
| 5,000 | 12,786 | 7,052 | −44.8% | 10,779.5 | 6,934.5 |

The [ARM64 emitter](../../../src/compiler/emit_mac_arm64.z) keeps each result in
`x0` across adjacent calls. In the step functions, it tests one bit,
selects an operand and performs one checked addition. These changes
benefit the long chains in this workload. The 100-function difference
was within the variation between runs.

| Signed program | Zen -O2 before, bytes | Zen -O2 after, bytes |
| --- | ---: | ---: |
| Hello | 51,136 | 51,136 |
| 100 functions | 51,152 | 51,152 |
| 1,000 functions | 100,400 | 83,984 |
| 5,000 functions | 363,056 | 248,144 |

All four programs produced the same output at every optimization level.
The `-O0` and `-O1` programs matched their earlier executables byte for byte.

## Optimization levels on 14 December 2026

These measurements predate the call-chain changes above.

On an Apple M2 Pro, `./dev/bench/hello/run --hot 21` measured median nanoseconds per complete chain. All six implementations ran the same inputs and checked their results against the same reference. Each timed sample includes five million function calls.

| Functions | Zen -O0 | Zen -O1 | Zen -O2 | Clang -O0 | Clang -O2 | Clang -O2 checked |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 630 | 267 | 97 | 591 | 96 | 106 |
| 1,000 | 6,539 | 2,669 | 1,529 | 5,144 | 949 | 1,387 |
| 5,000 | 32,661 | 15,795 | 12,656 | 31,685 | 6,223 | 10,448 |

Moving from Zen `-O1` to `-O2` reduced elapsed time by 64%, 43% and 20% respectively. The first ARM64 step occupies 31, 30 and 12 instructions at the three levels, including the overflow path. At `-O2` it no longer needs a stack frame and uses checked additions with immediate operands. This improvement applies to this branch-heavy call chain. Other code can have different bottlenecks.

Clang's checked column enables `-fsanitize=unsigned-integer-overflow -fsanitize-trap=unsigned-integer-overflow`. The ordinary Clang builds use wrapping unsigned addition. The [compiler settings](../../../docs/build-design.md#compiler-optimization-levels) keep overflow checks at every Zen level.

Signed executable sizes in bytes for the standalone programs follow. Each used the same host object and Zen linker. All outputs ran successfully. The default `-O1` builds reproduced the four executables from 13 December byte for byte.

| Workload | Zen -O0 | Zen -O1 | Zen -O2 |
| --- | ---: | ---: | ---: |
| Hello | 51,136 | 51,136 | 51,136 |
| 100 functions | 67,568 | 67,568 | 51,152 |
| 1,000 functions | 198,896 | 182,480 | 100,400 |
| 5,000 functions | 806,288 | 724,208 | 363,056 |

## Earlier measurements on 13 December 2026

Apple M2 Pro, Apple Clang 21.0.0. Build and launch times are medians of nine rounds in milliseconds. Sizes are signed executable file lengths in bytes.

### Build time and size

| Workload | C -O0 build | C -O2 build | Zen build | C -O0 bytes | C -O2 bytes | Zen bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Hello | 62.60 | 66.81 | 3.32 | 33,720 | 33,720 | 51,136 |
| 100 functions | 71.03 | 92.37 | 10.04 | 37,176 | 37,176 | 67,568 |
| 1,000 functions | 136.20 | 274.64 | 68.45 | 136,680 | 86,712 | 182,480 |
| 5,000 functions | 474.81 | 1,144.04 | 265.62 | 623,688 | 359,064 | 724,208 |

The [Zen runner](bench.z) also times compilation to object files in separate invocations. This includes compiler startup. A direct executable build can keep objects in memory, so subtracting these timings would not isolate linker cost.

| Source to objects | C -O0 | C -O2 | Zen |
| --- | ---: | ---: | ---: |
| Hello | 24.92 | 25.91 | 2.32 |
| 100 functions | 32.53 | 48.41 | 7.35 |
| 1,000 functions | 92.09 | 226.65 | 48.87 |
| 5,000 functions | 421.04 | 1,106.61 | 245.35 |

The [compiler fixes](../../../docs/reviews/e2e-review.md) left all four standalone Zen executables byte-identical. Before the changes, the same runner measured 3.40, 9.41, 68.35 and 264.13 ms respectively for Zen executable builds. There was no consistent improvement in build time on these scalar workloads.

### Warm launch through exit

| Workload | C -O0 | C -O2 | Zen |
| --- | ---: | ---: | ---: |
| Hello | 1.59 | 1.55 | 1.55 |
| 100 functions | 1.66 | 1.71 | 1.66 |
| 1,000 functions | 1.63 | 1.66 | 1.59 |
| 5,000 functions | 2.07 | 1.93 | 1.94 |

### Execution inside one running process

`./dev/bench/hello/run --hot 21` measured these median **nanoseconds per complete chain**. The checked C build uses `-O2 -fsanitize=unsigned-integer-overflow -fsanitize-trap=unsigned-integer-overflow` to match Zen's overflow behavior for these additions. Default C unsigned addition wraps. All tested inputs stay in range.

| Functions | C -O0 | C -O2 | C -O2 checked | Zen before | Zen after |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 600 | 93 | 108 | 268 | 268 |
| 1,000 | 5,199 | 945 | 1,366 | 2,739 | 2,710 |
| 5,000 | 32,756 | 6,654 | 10,640 | 15,684 | 16,159 |

For 5,000 functions, Zen took about half the time of unoptimized C and 1.52 times the time of optimized C with overflow traps. The compiler fixes show no consistent runtime improvement. The original nine-round run measured 16,611 ns before and 16,356 ns after, reversing the small difference in the longer run.

The first step in the 100-function ARM64 object illustrates a remaining cost. Zen emits 30 instructions including the overflow path. It creates a stack frame and stores and reloads the masked input. Clang emits seven instructions with overflow traps and four with default `-O2`. These are static instruction counts for one function. The timers measure the entire chain.

### Why is hello larger?

| Hello input | Object bytes | Machine code in object | Apple linker | Zen linker |
| --- | ---: | ---: | ---: | ---: |
| Clang -O0 | 768 | 56 | 33,720 | 51,136 |
| Zen | 617 | 96 | 33,704 | 51,136 |

The output size followed the linker. The difference between the two default executables was 17,416 bytes, while the difference in object code was only 40 bytes. The Zen linker reserves space for aligned Mach-O segments and a signature. The Apple linker uses `-Wl,-e,_zen_main` for the Zen input. All four combinations printed the expected bytes.

## Stress workload and controls

- The [generator](stress.z) emits one chain of distinct functions. Every result feeds the next call. Each step tests a bit and adds one of two constants. The program checks the final value and prints `stress OK` only on success. Clang functions are marked `noinline` so the optimized build still exercises the chain.
- The 100 and 1,000 function cases have one source file each. The 5,000 case has five modules plus main in both languages, keeping the Zen files within the [16-bit syntax snapshot limit](../../../src/host/zen_host_parse.c#L69). Zen uses its default single worker. Clang uses its normal driver for the same six sources.
- Each toolchain gets one untimed warm-up per workload and measurement. The runner rotates build order, starts fresh compiler processes and stops the build timer at compiler exit. It runs every executable and checks its exit status and exact stdout separately. Source generation, preparation of the shared host object and runner compilation are outside the measurements.
- The executable column includes the platform linker for Clang and Zen's in-process linker for Zen. The compilers perform different optimizations. These measurements describe this workload and machine.
- Warm launch measures spawning a previously run executable through exit, including output redirection, the write and waiting for the process. The byte comparison runs afterwards. For hello, this is the entire runtime measurement.
- For repeated execution the generator replaces main with a callable chain. Clang links the same separately compiled [Zen timing loop](hot.z) to each implementation. Each result feeds the next chain. Each timed sample runs five million steps, or 50,000, 5,000 and 1,000 chains respectively. The loop and calls are timed. Startup, I/O, the warm-up and comparison against the [counted reference](workload.z) are outside the timer. Each implementation runs its samples together.
