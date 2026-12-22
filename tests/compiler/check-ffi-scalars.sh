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
cat >"$out/call-host.c" <<'C'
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
inspect_args: (a: i8, b: i16, c: usize, d: usize, e: usize, f: usize, g: usize, p: Slice<u8>, n: usize) i32 = ffi(c.symbol("host.h", "inspect"))
probe* = (a: i8, b: i16) i32 { inspect_args(a, b, 3, 4, 5, 6, 7, "abc", 77) }
initial: () u16 = ffi(c.symbol("host.h", "start_value"))
combine_values: (on: bool, add: u8, value: u16, n: usize, text: Slice<u8>) usize = ffi(c.symbol("host.h", "combine"))
run* = () usize { combine_values(true, 7, initial(), 5, "x") }
ZEN
cat >"$out/headerless.z" <<'ZEN'
{target} = @pkg.builtin
initial: () u16 = target.os ?
    | .Web => ffi(c.symbol("missing.h", "missing"))
    | _ => (target.os ?
        | .MacOS => ffi(c.symbol("start_value"))
        | _ => ffi(c.symbol("missing_native")))
offset: (value: f32) f32 = ffi(c.symbol("offset_value"))
verify* = () bool { initial() == 300 && offset(1.5) == 3.0 }
ZEN
cat >"$out/headerless-host.c" <<'C'
#include <stdint.h>
uint16_t start_value(void) { return 300; }
float offset_value(float value) { return value * 2.0f; }
extern _Bool zen_verify(void);
int main(void) { return !zen_verify(); }
C
# A paired interface supplies the complete prototype and exports the binding.
echo 'twice*: (value: f32) f32' >"$out/paired.zh"
echo 'twice = ffi(c.symbol("two_times"))' >"$out/paired.z"
echo 'twice*: (value: f32) f32 = ffi(c.symbol("unexpected"))' >"$out/invalid.zh"
echo 'twice<T> = ffi(c.symbol("two_times"))' >"$out/generic.z"
echo 'twice*<T>: (value: f32) f32' >"$out/generic.zh"
echo 'twice*: (x: f32, x: f32) f32' >"$out/duplicate.zh"
echo 'twice*: (value: f32) f32' >"$out/unused.zh"
echo 'other*: (value: f32) f32 = ffi(c.symbol("unexpected"))' >>"$out/unused.zh"
cat >"$out/import.z" <<'ZEN'
{twice} = @pkg.local.invalid
call* = (x: f32) f32 { twice(x) }
ZEN
sed 's/local.invalid/local.unused/' "$out/import.z" >"$out/unused-import.z"
cat >"$out/paired-host.c" <<'C'
float two_times(float value) { return 2.0f * value; }
extern float zen_twice(float);
int main(void) { return zen_twice(21.0f) != 42.0f; }
C
cat >"$out/unsupported.z" <<'ZEN'
raw: (text: Slice<u8>) void = ffi(c.symbol("unsafe_slice"))
entry* = () void { raw("x") }
ZEN
check() {
    for source in call headerless paired; do
        "$1" --target-os=macos --emit="$2" "$out/$source.z" -o "$out/$source.$3"
        "${CC:-cc}" -O2 -std=c11 -Werror=implicit-function-declaration "$out/$source-host.c" "$out/$source.$3" -o "$out/run"
        "$out/run"
    done
}
# The unavailable header must never be included, even in the bootstrap compiler.
for compiler in "$seed" "$zen"; do
    check "$compiler" c c
    if grep -q 'missing' "$out/headerless.c"; then exit 1; fi
    if "$compiler" --emit=c --header "$out/invalid.zh" "$out/paired.z" >"$out/rejected" 2>"$out/error"; then
        echo "accepted a foreign definition in a header" >&2
        exit 1
    fi
    grep -Fq 'invalid.zh:' "$out/error"
    if "$compiler" --emit=c --interfaces "$out" "$out/unused-import.z" >"$out/rejected" 2>"$out/error"; then
        echo "accepted an unused binding in an imported header" >&2
        exit 1
    fi
    grep -Fq 'unused.zh:' "$out/error"
    for header in generic duplicate; do
        if "$compiler" --emit=c --header "$out/$header.zh" "$out/paired.z" >"$out/rejected" 2>"$out/error"; then
            echo "accepted $header parameters on a paired FFI function" >&2
            exit 1
        fi
        grep -Fq "$header.zh:" "$out/error"
    done
    if "$compiler" --emit=c --header "$out/paired.zh" "$out/generic.z" >"$out/rejected" 2>"$out/error"; then
        echo "ignored type parameters on a foreign definition" >&2
        exit 1
    fi
    if "$compiler" --emit=c --interfaces "$out" "$out/import.z" >"$out/rejected" 2>"$out/error"; then
        echo "accepted a foreign definition in an imported header" >&2
        exit 1
    fi
    grep -Fq 'invalid.zh:' "$out/error"
    if "$compiler" --emit=c "$out/unsupported.z" >"$out/rejected" 2>"$out/error"; then
        echo "accepted headerless slice ABI" >&2
        exit 1
    fi
    grep -q 'unsupported native function signature' "$out/error"
done
if [ "$(uname -s)-$(uname -m)" = Darwin-arm64 ]; then
    check "$zen" mac-arm64 s
    check "$zen" mac-object o
fi

# Private bindings can share a Zen name across modules. The unguarded header
# also checks that includes are deduplicated across the three source files.
cat >"$out/values.h" <<'C'
static size_t first(void) { return 1; }
static size_t second(void) { return 2; }
static size_t third(void) { return 3; }
C
cat >"$out/left.z" <<'ZEN'
raw: () usize = ffi(c.symbol("values.h", "first"))
read_left* = () usize { raw() }
ZEN
cat >"$out/right.z" <<'ZEN'
raw: () usize = ffi(c.symbol("values.h", "second"))
read_right* = () usize { raw() }
ZEN
cat >"$out/both.z" <<'ZEN'
{read_left} = @pkg.local.left
{read_right} = @pkg.local.right
raw: () usize = ffi(c.symbol("values.h", "third"))
run* = () usize { 100 * read_left() + 10 * read_right() + raw() }
ZEN
"$zen" --emit=c "$out/both.z" -o "$out/both.c"
printf '\nint main(void) { return zen_run() != 123; }\n' >>"$out/both.c"
"${CC:-cc}" -std=c11 "$out/both.c" -o "$out/both"
"$out/both"

reject_sibling() {
    if "$zen" --emit=c "$out/both.z" >"$out/rejected" 2>"$out/error"; then
        echo "accepted an invalid sibling binding, expected $1" >&2
        exit 1
    fi
    grep -q "left\.z:.*$1" "$out/error"
}
cp "$out/left.z" "$out/original"
for duplicate in 'raw = () usize { 9 }' 'raw: () usize = ffi(c.symbol("values.h", "second"))'; do
    { cat "$out/original"; echo "$duplicate"; } >"$out/left.z"
    reject_sibling 'duplicate function'
done
# Neither right.z nor the importing file can supply this missing prototype.
cat >"$out/left.z" <<'ZEN'
raw = ffi(c.symbol("values.h", "first"))
read_left* = () usize { 1 }
ZEN
reject_sibling 'ffi requires an inline or header signature'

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
foreign: (p: Pair) usize = ffi(c.symbol("host.h", "foreign"))
ZEN
if "$zen" --emit=c "$out/record.z" -o "$out/record.c" 2>"$out/error"; then
    echo 'accepted an unsupported by-value record import' >&2
    exit 1
fi
grep -q 'unsupported native function signature' "$out/error"
