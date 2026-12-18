#!/bin/sh
set -eu
zen=${1:?pass a Zen-built compiler}
seed=${2:?pass the seed compiler}
out=$(mktemp -d build/ffi-scalars.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

cat >"$out/host.h" <<'C'
#include <stdint.h>
#include <stddef.h>
uint16_t start_value(void);
int32_t inspect(int8_t, int16_t, size_t, size_t, size_t, size_t, size_t, const uint8_t *, size_t, size_t);
size_t combine(_Bool, uint8_t, uint16_t, size_t, const uint8_t *, size_t);
C
cat >"$out/host.c" <<'C'
#include "host.h"
uint16_t start_value(void) { return 300; }
size_t combine(_Bool on, uint8_t add, uint16_t value, size_t n, const uint8_t *s, size_t len) {
    return on && len == 1 && s[0] == 'x' ? value + add + n : 0;
}
// The slice splits across x7 and the stack. Darwin also requires the caller
// to sign-extend both narrow arguments before invoking optimized C.
int32_t inspect(int8_t a, int16_t b, size_t c, size_t d, size_t e, size_t f, size_t g,
                const uint8_t *p, size_t n, size_t tail) {
    return c + d + e + f + g == 25 && n == 3 && tail == 77 && p[1] == 'b' ? a + b : 0;
}
extern int32_t zen_probe(int8_t, int16_t);
extern size_t zen_run(void);
int main(void) { return zen_run() != 312 || zen_probe(-1, -300) != -301; }
C
cat >"$out/call.z" <<'ZEN'
inspect_args: (a: i8, b: i16, c: usize, d: usize, e: usize, f: usize, g: usize, p: Slice<u8>, n: usize) i32
ffi.bind(inspect_args, c.symbol("host.h", "inspect"))
probe* = (a: i8, b: i16) i32 { inspect_args(a, b, 3, 4, 5, 6, 7, "abc", 77) }
initial: () u16
combine_values: (on: bool, add: u8, value: u16, n: usize, text: Slice<u8>) usize
ffi.bind(initial, c.symbol("host.h", "start_value"))
ffi.bind(combine_values, c.symbol("host.h", "combine"))
run* = () usize { combine_values(true, 7, initial(), 5, "x") }
ZEN
check() {
    "$1" --emit="$2" "$out/call.z" -o "$out/call.$3"
    "${CC:-cc}" -O2 -std=c11 "$out/host.c" "$out/call.$3" -o "$out/run"
    "$out/run"
}
check "$seed" c c
check "$zen" c c
if [ "$(uname -s)-$(uname -m)" = Darwin-arm64 ]; then
    check "$zen" mac-arm64 s
    check "$zen" mac-object o
fi

# A zero-argument import must check for a prototype with void parameters.
sed 's/start_value(void)/start_value(size_t)/' "$out/host.h" >"$out/wrong.h"
sed 's/host.h/wrong.h/g' "$out/call.z" >"$out/wrong.z"
"$zen" --emit=c "$out/wrong.z" -o "$out/wrong.c"
if "${CC:-cc}" -std=c11 -c "$out/wrong.c" -o "$out/wrong.o" 2>"$out/error"; then
    echo 'accepted a C import with the wrong arity' >&2
    exit 1
fi
grep -q 'Zen C import signature mismatch' "$out/error"

# A record is not a by-value scalar ABI.
cat >"$out/record.z" <<'ZEN'
Pair = { a: usize, b: usize }
foreign: (p: Pair) usize
ffi.bind(foreign, c.symbol("host.h", "foreign"))
ZEN
if "$zen" --emit=c "$out/record.z" -o "$out/record.c" 2>"$out/error"; then
    echo 'accepted an unsupported by-value record import' >&2
    exit 1
fi
grep -q 'unsupported native function signature' "$out/error"
