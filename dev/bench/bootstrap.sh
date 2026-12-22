#!/bin/sh
set -eu

project=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
jobs=${1:-2}
case "$jobs" in
    ''|*[!0-9]*|0*) printf 'Usage: %s [positive job count]\n' "$0" >&2; exit 2 ;;
esac

scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$project"
cp Makefile grammar.js "$scratch"
cp -R src std tests zen-starter "$scratch/"
mkdir "$scratch/dev" "$scratch/zen-playground"
cp -R dev/examples dev/ir "$scratch/dev/"
cp -R zen-playground/examples "$scratch/zen-playground/"
cd "$scratch"

measure() {
    label=$1
    shift
    start=$(date +%s%N)
    if ! make -j"$jobs" "$@" > benchmark.log 2>&1; then
        tail -60 benchmark.log >&2
        return 1
    fi
    elapsed=$(( $(date +%s%N) - start ))
    printf '%-38s %6d ms\n' "$label" "$((elapsed / 1000000))"
    awk '/^Generated C | missed lines |^_(expression|statement) /' benchmark.log
}

printf 'Zen build benchmark · %s · make -j%s · %s\n' "$(uname -sm)" "$jobs" "$(cc --version | head -1)"
if [ -z "${WAT2WASM:-}" ] && ! command -v wat2wasm >/dev/null; then
    echo 'wat2wasm unavailable, skipping Wasm execution in IR checks'
fi
measure 'Clean bootstrap and Zen compiler' build/zen-compiler
seed_ms=$(( ($(date -r build/zen +%s%N) - start) / 1000000 ))
printf '  C++ bootstrap ready after %d ms\n' "$seed_ms"
measure 'No-op compiler rebuild' build/zen-compiler
touch src/compiler/emit_c.z
measure 'Rebuild after touching emit_c.z' build/zen-compiler
awk '$1 == "build/zen" {
        for (i = 2; i < NF; i++) if ($i == "--emit=c") {n++; source=$(i+1)}
    }
    END {
        print "Compiler modules regenerated:", n+0
        if (n != 1 || source != "src/compiler/emit_c.z") exit 1
    }' benchmark.log
measure 'No-op after implementation edit' build/zen-compiler
if grep -q '^build/zen .*--emit=' benchmark.log; then
    echo 'Unexpected regeneration after a completed rebuild' >&2
    exit 1
fi
set -- check-zen-self-build check-zen-compiler check-zen-ir check-interface-discovery
measure 'Zen emits its own C' zen-self-c
measure 'Compile and link self-generated C' build/zen-relinked
measure 'Native compiler fixed point' check-zen-self-build
measure 'First compiler checks' "$@"
measure 'Repeat compiler checks' "$@"
measure 'Generated C fixture coverage' check-zen-coverage

# Instrument only the relinked emitter after all timed builds have finished.
touch build/zen-emit_c-self.c
measure 'Instrument and exercise C emitter' \
    --eval='build/obj/zen-emit_c-self.o: private CFLAGS += -O0 --coverage' \
    --eval='build/zen-relinked check-zen-registry: private LDFLAGS += --coverage' "$@"
LC_ALL=C gcov -bc build/obj/zen-emit_c-self.gcno > /dev/null
awk '
    function report(label, hits, total) {
        if (!hits) { print "Missing emitter coverage for", label; exit 1 }
        printf "C emitter %s %d / %d %.2f%%\n", label, hits, total, 100 * hits / total
    }
    /^ *[0-9#=]+[*]?:/ { lines++; if ($1 + 0) covered++ }
    /^function / { functions++; if ($4) called++; else print "Uncalled", $2 }
    /^branch / { branches++; if ($3 == "taken" && $4) taken++ }
    END {
        report("lines", covered, lines)
        report("functions", called, functions)
        report("branches taken", taken, branches)
    }
' zen-emit_c-self.c.gcov
