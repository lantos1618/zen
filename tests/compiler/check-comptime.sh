#!/bin/sh
set -eu
zen=${1:?pass a Zen-built compiler}
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-comptime.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT

cat >"$out/support.z" <<'ZEN'
total* = (a: usize, b: usize) usize { a + b }
ZEN
cp "$(dirname "$0")/comptime.z" "$out/positive.z"

# Inspect before the backend optimizer. The evaluation must leave no calls
# in the caller, even when the module still defines the requested functions.
"$zen" --emit=ir "$out/positive.z" >"$out/positive.ir"
sed -n '/^fn .* answer(/,/^$/p' "$out/positive.ir" >"$out/answer.ir"
grep -q 'usize = 165$' "$out/answer.ir"
if grep -q 'call ' "$out/answer.ir"; then cat "$out/answer.ir" >&2; exit 1; fi

"$zen" --emit=c "$out/positive.z" >"$out/test.c"
cat >>"$out/test.c" <<'C'
#include <string.h>
int main(void) {
    struct zen_slice_u8 s = zen_bytes(), a = zen_artifact(), b = zen_plain();
    return zen_answer() != 165 || zen_negative() != -64 || !zen_lazy() || !zen_same_ir() ||
        zen_indexed() != 'e' || s.len != 3 || memcmp(s.bytes, "Z\0n", 3) ||
        zen_records() != 24 || zen_nested() != 24 || !a.len || a.len != b.len ||
        zen_artifact_size() != a.len || memcmp(a.bytes, b.bytes, a.len);
}
C
"${CC:-cc}" -std=c11 "$out/test.c" -o "$out/test"
"$out/test"

reject() {
    printf '%s\n' "$2" >"$out/bad.z"
    if "$zen" --emit=ir "$out/bad.z" >"$out/invalid.ir" 2>"$out/err" || ! grep -Fq "$1" "$out/err"; then
        echo "expected $1 for $2" >&2
        cat "$out/err" >&2
        exit 1
    fi
}

unknown='comptime requires a pure expression'
trap_message='comptime arithmetic or bounds check failed'
limit='comptime evaluation limit exceeded'
reject "$unknown" 'run* = (n: usize) usize { comptime n }'
reject "$unknown" 'run* = () usize { n :: usize = 1; comptime n }'
reject "$unknown" 'log: (s: Slice<u8>) void = ffi(js.import("console", "log"))
run* = () void { comptime log("no host I/O") }'
reject "$trap_message" 'run* = () u8 { comptime 255 + 1 }'
reject "$trap_message" 'run* = () i8 { comptime -128 / -1 }'
reject "$trap_message" 'run* = () usize { comptime 1 / 0 }'
reject "$trap_message" 'run* = () u8 { comptime "Zen"[3] }'
reject "$limit" 'run* = () usize { comptime run() }'
reject "$limit" 'spin = () usize { while(true, { n = 1; }); 0 }
run* = () usize { comptime spin() }'
echo 'comptime evaluation passed'
