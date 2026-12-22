#!/bin/sh
set -eu

seed=${1:?pass the bootstrap compiler}
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT

cat > "$out/api.zh" <<'ZEN'
FormatterTrait*<Value> = { format: (item: MutPtr<Value>) usize }
UnusedTrait*<T> = { other: (item: T) usize }
ZEN
cat > "$out/formats.z" <<'ZEN'
{FormatterTrait} = @pkg.local.api
Text* = { n: usize }
Debug* = { n: usize }
Hidden* = { n: usize }
Debug.impl(FormatterTrait, { format* = (d: MutPtr<Debug>) usize { d.n } })
Text.impl(FormatterTrait, { format* = (self: MutPtr<Text>) usize { self.n } })
Hidden.impl(FormatterTrait, { format* = (self: MutPtr<Hidden>) usize { self.n } })
ZEN
"$seed" --emit=zh "$out/formats.z" --interfaces "$out" -o "$out/formats.zh"
cat > "$out/names.z" <<'ZEN'
{FormatterTrait, UnusedTrait} = @pkg.local.api
{Debug, Text} = @pkg.local.formats
Local = { n: usize }
show = (self: MutPtr<Local>) usize { self.n }
Local.impl(FormatterTrait, { format = show })
apply = <T: FormatterTrait>(value: MutPtr<T>) usize { value.format() }
local_value* = () usize {
    value ::= Local(n: 42);
    apply<Local>(value)
}
formats* = () Slice<u8> { @meta(FormatterTrait).implementations() }
empty* = () Slice<u8> { @meta(UnusedTrait).implementations() }
ZEN
"$seed" --emit=c "$out/names.z" --interfaces "$out" > "$out/check.c"
cat >> "$out/check.c" <<'C'
#include <string.h>
int main(void) {
    const char expected[] = "Text\nDebug\nLocal\n";
    struct zen_slice_u8 names = zen_formats();
    return names.len != sizeof(expected) - 1 || memcmp(names.bytes, expected, names.len)
        || zen_empty().len != 0 || zen_local_value() != 42;
}
C
"${CC:-cc}" -std=c11 "$out/check.c" -o "$out/check"
"$out/check"

cat > "$out/scalar_bound.zh" <<'ZEN'
{AsciiTrait} = @pkg.std.ascii
ascii_bound* = <T: AsciiTrait>(byte: T) bool { byte.is_ascii_digit() }
ZEN
cat > "$out/scalar_bound_client.z" <<'ZEN'
{ascii_bound} = @pkg.local.scalar_bound
main* = () bool { '5'.ascii_bound() && !'x'.ascii_bound() }
ZEN
ZEN_STD="$PWD/std" "$seed" --emit=c --interfaces "$out" "$out/scalar_bound_client.z" -o "$out/scalar_bound_client.c"
ZEN_STD="$PWD/std" "$seed" --emit=c --interfaces std std/ascii.z -o "$out/ascii.c"
cat > "$out/scalar_entry.c" <<'C'
#include <stdbool.h>
extern bool zen_main(void);
int main(void) { return !zen_main(); }
C
"${CC:-cc}" -std=c11 "$out/scalar_bound_client.c" "$out/ascii.c" "$out/scalar_entry.c" -o "$out/scalar_bound_client"
"$out/scalar_bound_client"

cat > "$out/scalar_box.z" <<'ZEN'
{AsciiTrait} = @pkg.std.ascii
Box<T: AsciiTrait> = { value: T }
main* = () bool { Box<u8>(value: '5').value.is_ascii_digit() }
ZEN
ZEN_STD="$PWD/std" "$seed" --emit=c --interfaces "$out" "$out/scalar_box.z" -o "$out/scalar_box.c"
"${CC:-cc}" -std=c11 "$out/scalar_box.c" "$out/ascii.c" "$out/scalar_entry.c" -o "$out/scalar_box"
"$out/scalar_box"

reject() {
    printf '%s\n' "$1" > "$out/reject.z"
    if "$seed" --emit=c "$out/reject.z" --interfaces "$out" > "$out/generated" 2> "$out/error"; then
        echo "expected rejection of $1" >&2
        exit 1
    fi
    test ! -s "$out/generated"
    grep -Fq "$2" "$out/error" || { cat "$out/error" >&2; exit 1; }
}

reject '{Text} = @pkg.local.formats
query* = () Slice<u8> { @meta(FormatterTrait).implementations() }' 'unknown trait'
reject '{FormatterTrait} = @pkg.local.api
query* = () Slice<u8> { @meta(FormatterTrait).implementations(1) }' 'argument count'
reject '{FormatterTrait} = @pkg.local.api
query* = (FormatterTrait: usize) Slice<u8> { @meta(FormatterTrait).implementations() }' 'unknown trait'
reject '{FormatterTrait} = @pkg.local.api
Bad* = { n: usize }
Bad.impl(FormatterTrait, { format* = (self: MutPtr<Bad>) bool { true } })' 'trait method'
reject '{FormatterTrait} = @pkg.local.api
Private = { n: usize }
Private.impl(FormatterTrait, { format* = (self: MutPtr<Private>) usize { self.n } })' 'exports'

reject 'ScalarTrait*<T> = { step: (value: T) usize }
u8.impl(ScalarTrait, { step* = (value: u16) usize { value.as_usize() } })' 'does not match the trait method'
reject 'ScalarTrait*<T> = { step: (value: T) usize }
first = (value: u8) usize { value.as_usize() }
second = (value: u8) usize { value.as_usize() }
u8.impl(ScalarTrait, { step = first })
u8.impl(ScalarTrait, { step = second })' 'already declared or implemented'
cat > "$out/scalar_api.zh" <<'ZEN'
ScalarTrait*<T> = { step: (value: T) usize }
ZEN
reject '{ScalarTrait} = @pkg.local.scalar_api
u8.impl(ScalarTrait, { step* = (value: u8) usize { value.as_usize() } })' 'primitive implementation requires a trait declared in this module'
