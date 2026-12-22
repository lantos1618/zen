#!/bin/sh
set -eu
compiler=${1:?pass a Zen compiler}
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-ascii.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export ZEN_STD="${ZEN_STD:-$PWD/std}"
cp tests/compiler/ascii_client.z "$work/"
echo 'ascii = Executable(source: "ascii_client.z")' > "$work/build.z"
built=$("$compiler" build "$work" -o "$work")
"$built/targets/ascii/ascii"

cat > "$work/bound.zh" <<'ZEN'
{AsciiTrait} = @pkg.std.ascii
ascii_bound* = <T: AsciiTrait>(byte: T) bool { byte.is_ascii_digit() }
ZEN
cat > "$work/bound_client.z" <<'ZEN'
{ascii_bound} = @pkg.local.bound
main* = () u8 {
    digit :: u8 = '5';
    letter :: u8 = 'x';
    ascii_bound<u8>(digit) && !ascii_bound<u8>(letter) &&
        digit.ascii_bound() && !letter.ascii_bound() ? 0
    1
}
ZEN
"$compiler" --emit=c --interfaces "$work" "$work/bound_client.z" -o "$work/bound.c"
"$compiler" --emit=c --interfaces "$ZEN_STD" "$ZEN_STD/ascii.z" -o "$work/ascii.c"
cat > "$work/entry.c" <<'C'
#include <stdint.h>
extern uint8_t zen_main(void);
int main(void) { return zen_main(); }
C
"${CC:-cc}" -std=c11 "$work/bound.c" "$work/ascii.c" "$work/entry.c" -o "$work/bound"
"$work/bound"
