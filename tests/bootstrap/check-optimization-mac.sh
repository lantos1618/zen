#!/bin/sh
set -eu
zen=${1:?pass a Zen compiler}
out=$(mktemp -d build/opt-mac.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

cat > "$out/checked.z" <<'ZEN'
delta* = (x: usize, y: usize) usize {
    (x & 1) == 0 ? x + y
    x - y
}
offset* = (x: usize) usize { x != 0 ? x + 4095
    0 }
masked_add* = (flag: usize, x: usize) usize {
    (flag & 0x8000000000000000) != 0 ? x + 0
    x + 1
}
masked_sub* = (flag: usize, x: usize) usize {
    (flag & 8) == 0 ? x - 1
    x - 2
}
choose* = (flag: usize, yes: usize, no: usize) usize {
    flag != 0 ? yes
    no
}
lazy* = (flag: usize, x: usize) usize {
    (flag & 6) != 0 ? x + 1
    x + 10 / x
}
large* = (x: usize) usize { x - 65537 }
ninth* = (a: usize, b: usize, c: usize, d: usize, e: usize, f: usize, g: usize, h: usize,
          x: usize) usize { x + 4096 }
Box = { n: usize }
change = (p: MutPtr<Box>) usize { old = p.replace(Box(n: 9)); old.n }
called_test* = (x: usize, y: usize) usize {
    box ::= Box(n: x);
    (change(box) & 1) != 0 ? y + 1
    y + 2
}
different_bases* = (x: usize, y: usize) usize {
    x == 0 ? x + 1
    y + 1
}
combine = (a: usize, last: Box) usize { a * 10 + last.n }
ordered* = (x: usize) usize {
    p ::= Box(n: x);
    combine(change(p), p)
}
small* = (x: u8, y: u8) u8 { x + y }
chain* = (input: usize) usize {
    x ::= input;
    x = offset(x);
    x = offset(x);
    x = offset(x);
    x
}
inc = (x: usize) usize { x + 1 }
twice = (x: usize) usize { x * 2 }
pack = (x: usize, y: usize) usize { x * 100 + y }
live_calls* = (input: usize) usize {
    x ::= input;
    x = inc(x);
    x = twice(x);
    saved = x;
    y ::= input + 3;
    y = inc(y);
    y = twice(y);
    x = pack(x, inc(y));
    x = twice(inc(x));
    x = inc(x + 2);
    x = inc(x);
    x + pack(saved, y)
}
stack_call* = (input: usize) usize {
    x ::= input;
    x = inc(x);
    pack(twice(input), x)
}
loop_calls* = (input: usize) usize {
    x ::= input;
    i :: usize = 0;
    while(i < 2, {
        i = i + 1;
        x = inc(x);
        x = twice(x);
    });
    x
}
ZEN

cat > "$out/main.c" <<'C'
#include <stdint.h>
#include <stdlib.h>
extern size_t zen_delta(size_t, size_t);
extern size_t zen_offset(size_t);
extern size_t zen_masked_add(size_t, size_t);
extern size_t zen_masked_sub(size_t, size_t);
extern size_t zen_choose(size_t, size_t, size_t);
extern size_t zen_lazy(size_t, size_t);
extern size_t zen_called_test(size_t, size_t);
extern size_t zen_different_bases(size_t, size_t);
extern size_t zen_large(size_t);
extern size_t zen_ninth(size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t);
extern size_t zen_ordered(size_t);
extern uint8_t zen_small(uint8_t, uint8_t);
extern size_t zen_chain(size_t);
extern size_t zen_live_calls(size_t);
extern size_t zen_stack_call(size_t);
extern size_t zen_loop_calls(size_t);

// Distinguish the expected overflow handler from any other process failure.
void abort(void) { _Exit(87); }

int main(int argc, char **argv) {
    if (argc == 1)
        return zen_delta(40, 2) != 42 || zen_delta(43, 1) != 42 ||
            zen_offset(0) != 0 || zen_offset(SIZE_MAX - 4095) != SIZE_MAX ||
            zen_offset((size_t)1 << 32) != ((size_t)1 << 32) + 4095 ||
            zen_masked_add((size_t)1 << 63, SIZE_MAX) != SIZE_MAX || zen_masked_add(1, 40) != 41 ||
            zen_masked_sub(0, 1) != 0 || zen_masked_sub(8, 10) != 8 ||
            zen_choose(0, 3, 4) != 4 || zen_choose((size_t)1 << 32, 3, 4) != 3 ||
            zen_lazy(2, 0) != 1 || zen_lazy(8, 2) != 7 ||
            zen_called_test(1, 40) != 41 || zen_called_test(2, 40) != 42 ||
            zen_different_bases(0, SIZE_MAX) != 1 || zen_different_bases(2, 40) != 41 ||
            zen_ninth(1, 2, 3, 4, 5, 6, 7, 8, 9) != 4105 || zen_ordered(5) != 59 ||
            zen_large(65539) != 2 || zen_small(254, 1) != 255 || zen_chain(1) != 12286 ||
            zen_live_calls(5) != 3662 || zen_stack_call(5) != 1006 || zen_loop_calls(5) != 26;
    switch (argv[1][0]) {
        case 'a': zen_delta(SIZE_MAX - 1, 2); break;
        case 's': zen_delta(1, 2); break;
        case 'i': zen_offset(SIZE_MAX); break;
        case 'l': zen_large(65536); break;
        case 'n': zen_small(255, 1); break;
        case 'c': zen_chain(SIZE_MAX - 4095); break;
        case 'p': zen_masked_add(0, SIZE_MAX); break;
        case 'm': zen_masked_sub(8, 1); break;
    }
    return 1;
}
C

for opt in -O0 -O1 -O2; do
    "$zen" "$opt" --emit=mac-arm64 "$out/checked.z" > "$out/$opt.s"
    "$zen" "$opt" --emit=mac-object "$out/checked.z" > "$out/$opt.o"
    for ext in s o; do
        "${CC:-cc}" "$out/main.c" "$out/$opt.$ext" -o "$out/run"
        "$out/run"
        for fault in add subtract immediate large narrow plus minus chain; do
            status=0
            "$out/run" "$fault" || status=$?
            test "$status" -eq 87
        done
        # The assembler may resolve local branches that Zen leaves to the linker.
        otool -s __TEXT __text "$out/run" > "$out/$ext.words"
    done
    cmp "$out/s.words" "$out/o.words"
done

"$zen" --emit=mac-object "$out/checked.z" > "$out/default.o"
cmp "$out/default.o" "$out/-O1.o"
sed -n '/^_zen_delta:/,/^_zen_offset:/p' "$out/-O2.s" > "$out/delta.s"
grep -Fq 'adds x0, x0, x1' "$out/delta.s"
grep -Fq 'tst x0, #8' "$out/-O2.s"
grep -Fq 'csel x9, x9, x10, eq' "$out/-O2.s"
# The ABI returns each result in the next call's first argument register.
awk '/^_zen_chain:/ { chain = 1; next }
     chain && /^bl _zen_offset$/ { if (++calls == 3) found = 1; next }
     /^_/ { chain = 0 }
     { calls = 0 }
     END { exit !found }' "$out/-O2.s"
if grep -wq sp "$out/delta.s"; then
    echo 'register-only leaf unexpectedly uses a stack frame' >&2
    exit 1
fi
