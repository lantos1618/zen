#!/bin/sh
set -eu
compiler=${1:?pass a Zen compiler}
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-primitive-impl.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

cat > "$work/standalone.z" <<'ZEN'
AsciiTrait*<T> = { is_ascii_digit: (byte: T) bool }
u8.impl(AsciiTrait, {
    is_ascii_digit* = (byte: u8) bool { ! (byte < '0') && ! ('9' < byte) }
})
names* = () Slice<u8> { @meta(AsciiTrait).implementations() }
main* = () bool { '5'.is_ascii_digit() && !'/'.is_ascii_digit() }
ZEN
"$compiler" --emit=ir "$work/standalone.z" -o "$work/standalone.ir"
# Both compilers must reflect exactly "u8\n". The bootstrap prints inline bytes.
if grep -q '^fn names()' "$work/standalone.ir"; then
    grep -Fq 'Slice<u8> = bytes(117, 56, 10)' "$work/standalone.ir"
else
    grep -Fq '[3]u8 = "u8\0a"' "$work/standalone.ir"
fi
"$compiler" --emit=c "$work/standalone.z" -o "$work/standalone.c"
cat > "$work/entry.c" <<'C'
#include <stdbool.h>
extern bool zen_main(void);
int main(void) { return !zen_main(); }
C
"${CC:-cc}" -std=c11 "$work/standalone.c" "$work/entry.c" -o "$work/standalone"
"$work/standalone"

cat > "$work/api.zh" <<'ZEN'
ByteTrait*<T> = { is_digit: (byte: T) bool }
u8.impl(ByteTrait, { is_digit*: (byte: u8) bool })
marker*: () bool
ZEN
cat > "$work/api.z" <<'ZEN'
u8.impl(ByteTrait, { is_digit = (byte: u8) bool { ! (byte < '0') && ! ('9' < byte) } })
marker = () bool { true }
ZEN
cat > "$work/imported.z" <<'ZEN'
{ByteTrait} = @pkg.local.api
main* = () bool { '5'.is_digit() }
ZEN
"$compiler" --emit=c --interfaces "$work" "$work/api.z" -o "$work/api.c"
"$compiler" --emit=c --interfaces "$work" "$work/imported.z" -o "$work/imported.c"
"${CC:-cc}" -std=c11 "$work/api.c" "$work/imported.c" "$work/entry.c" -o "$work/imported"
"$work/imported"

cat > "$work/hidden.z" <<'ZEN'
{marker} = @pkg.local.api
main* = () bool { marker() && '5'.is_digit() }
ZEN
if "$compiler" --emit=ir --interfaces "$work" "$work/hidden.z" > "$work/hidden.ir" 2> "$work/error"; then
    echo 'hidden primitive method became visible' >&2
    exit 1
fi
grep -Eq 'unknown method' "$work/error"

cat > "$work/foreign.z" <<'ZEN'
u8.impl(ForeignTrait, { check = (byte: u8) bool { true } })
ZEN
cat > "$work/contract.zh" <<'ZEN'
ForeignTrait*<T> = { check: (byte: T) bool }
ZEN
cat > "$work/foreign.zh" <<'ZEN'
{ForeignTrait} = @pkg.local.contract
u8.impl(ForeignTrait, { check*: (byte: u8) bool })
ZEN
if "$compiler" --emit=ir --interfaces "$work" "$work/foreign.z" > "$work/foreign.ir" 2> "$work/error"; then
    echo 'accepted a primitive impl outside its trait module' >&2
    exit 1
fi
grep -Fq 'primitive implementation requires a trait declared in this module' "$work/error"

echo 'Primitive methods, reflection, import visibility and trait-module coherence passed.'
