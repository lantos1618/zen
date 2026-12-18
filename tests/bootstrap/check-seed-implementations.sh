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
