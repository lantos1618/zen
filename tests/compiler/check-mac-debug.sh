#!/bin/sh
# Require genuine line lookups in a second compilation unit after relocation.
set -eu
zen=${1:?pass a Zen compiler}
out=$(mktemp -d "$PWD/build/debug-mac.XXXXXX")
trap 'rm -rf -- "$out"' EXIT

cat >"$out/math.z" <<'ZEN'
increment* = (x: usize) usize {
    result = x + 1;
    result
}
ZEN
echo 'increment*: (x: usize) usize' >"$out/math.zh"
cat >"$out/entry.z" <<'ZEN'
{increment} = @pkg.local.math
main* = () usize {
    count = increment(2);
    (count == 3) ? 0
    1
}
ZEN

"$zen" --batch -g --emit=mac-object -O0 --interfaces "$out" -- \
    "$out/entry.z" "$out/entry.o" "$out/math.z" "$out/math.o"
"$zen" --link-mac -o "$out/linked" "$out/entry.o" "$out/math.o"
"$zen" --build-mac --memory -O0 -g --interfaces "$out" -o "$out/direct" -- "$out/entry.z" "$out/math.z"
cmp "$out/linked" "$out/direct"
codesign --verify --strict "$out/direct"
"$out/direct"
for binary in entry.o math.o direct; do
    dwarfdump --verify "$out/$binary" >/dev/null
done
lldb -b -o 'image lookup -n increment' -o 'breakpoint set -f math.z -l 2' "$out/direct" >"$out/lookup"
grep -Eq 'increment at math.z:1' "$out/lookup"
grep -Eq 'where = .*increment .*at math.z:2' "$out/lookup"

# Normal output contains neither debug sections nor the host's source path.
"$zen" --emit=mac-object "$out/math.z" -o "$out/plain.o"
if otool -l "$out/plain.o" | grep -q '__DWARF' || grep -Fq "$out" "$out/plain.o"; then
    echo 'debug data leaked into a normal object' >&2
    exit 1
fi
