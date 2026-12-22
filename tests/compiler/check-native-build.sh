#!/bin/sh
set -eu
zen=$1
work=$(mktemp -d "build/native package.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
cat > "$work/build.z" <<'ZEN'
demo = NativeExecutable(root: ".", modules: "modules", interfaces: ".",
                        native_sources: ["main.c"])
ZEN
echo 'add.z' > "$work/modules"
echo 'add* = (a: i32, b: i32) i32 { a + b }' > "$work/add.z"
echo '#define OFFSET 2' > "$work/input.h"
cat > "$work/main.c" <<'C'
#include "input.h"
extern int zen_add(int, int);
int main(void) { return zen_add(40, OFFSET) != 42; }
C
cat > "$work/compiler" <<'SHIM'
#!/bin/sh
echo cc >> "$LOG"
exec "$REAL_CC" "$@"
SHIM
chmod +x "$work/compiler"
export REAL_CC="${CC:-cc}" LOG="$work/log" CC="$work/compiler"
build() { "$zen" build "$work" --target macos_arm64 "$@"; }
# Reuse only validated entries. Source edits must be visible even if the
# file size and timestamps are unchanged. Keep cache checks independent of CI.
unset ZEN_BUILD_CACHE ZEN_REBUILD
export ZEN_BUILD_STATS=1
check_objects() {
    expected=$1
    shift
    result=$(build "$@" 2>"$work/stats") || { cat "$work/stats" >&2; exit 1; }
    grep -Fxq "Zen objects: $expected" "$work/stats" || { cat "$work/stats" >&2; exit 1; }
}
check_objects '1 built, 0 reused'
one=$result
case "$one" in */build/packages/zen-package.*) ;; *) echo "unexpected package location $one" >&2; exit 1 ;; esac
check_objects '0 built, 1 reused'
two=$result
cmp "$one/demo" "$two/demo"
"$two/demo"
cache="$work/build/cache/objects"
for file in "$cache"/parse-* "$cache"/module-*; do
    printf 'broken' | dd of="$file" bs=1 seek=64 conv=notrunc 2>/dev/null
done
check_objects '1 built, 0 reused'
cmp "$one/demo" "$result/demo"
check_objects '0 built, 1 reused'
ZEN_REBUILD=1 check_objects '1 built, 0 reused'
unset ZEN_REBUILD
cmp "$one/demo" "$result/demo"
chmod g+w "$cache"
check_objects '1 built, 0 reused'
chmod g-w "$cache"
cp -p "$work/add.z" "$work/original"
echo 'add* = (a: i32, b: i32) i32 { a - b }' > "$work/add.z"
touch -r "$work/original" "$work/add.z"
check_objects '1 built, 0 reused'
if "$result/demo"; then echo 'stale Zen source' >&2; exit 1; fi
cp "$work/original" "$work/add.z"
check_objects '1 built, 0 reused'
check_objects '1 built, 0 reused' -O0
check_objects '0 built, 1 reused' -O0
check_objects '1 built, 0 reused'
test "$(wc -l < "$LOG")" -eq 1
echo '#define OFFSET 3' > "$work/input.h"
changed=$(build)
test "$(wc -l < "$LOG")" -eq 2
if "$changed/demo"; then echo 'stale header' >&2; exit 1; fi
echo '#error incomplete' > "$work/input.h"
if build > "$work/out" 2> "$work/err"; then echo 'used stale object after compiler error' >&2; exit 1; fi
echo '#define OFFSET 2' > "$work/input.h"
fixed=$(build)
cmp "$one/demo" "$fixed/demo"
flags=$(build -- -DSOME_FLAG)
"$flags/demo"
test "$(wc -l < "$LOG")" -eq 5

# Private implementation edits rebuild one module. A changed public
# interface must also invalidate its consumer, including failed builds.
printf 'add.z\nhelper.z\n' > "$work/modules"
echo 'helper* = (a: i32) i32 { a + 1 }' > "$work/helper.z"
cat > "$work/add.z" <<'ZEN'
{helper} = @pkg.local.helper
add* = (a: i32, b: i32) i32 { helper(a) + b - 1 }
ZEN
check_objects '2 built, 0 reused'
check_objects '0 built, 2 reused'
"$result/demo"
echo 'helper* = (a: i32) i32 { a + 2 }' > "$work/helper.z"
check_objects '1 built, 1 reused'
if "$result/demo"; then echo 'stale callee' >&2; exit 1; fi
echo 'helper* = (a: bool) bool { a }' > "$work/helper.z"
if build > "$work/out" 2> "$work/err"; then echo 'stale imported type' >&2; exit 1; fi
echo 'add.z' > "$work/modules"
cp "$work/original" "$work/add.z"

# Cross the 16-child limit with the entry point in the second group.
: > "$LOG"
{
    printf 'demo = NativeExecutable(root: ".", modules: "modules", interfaces: ".", native_sources: ['
    i=0
    while test "$i" -lt 17; do
        echo "int extra$i(void) { return $i; }" > "$work/extra$i.c"
        printf '"extra%d.c", ' "$i"
        i=$((i + 1))
    done
    echo '"main.c"])'
} > "$work/build.z"
first=$(build -o "$work/group")
second=$(build -o "$work/group")
cmp "$first/demo" "$second/demo"
"$second/demo"
test "$(wc -l < "$LOG")" -eq 18
echo '#error incomplete' > "$work/extra3.c"
if build -o "$work/group" > "$work/out" 2> "$work/err"; then exit 1; fi
grep -Fq 'incomplete' "$work/err"
test -z "$(find "$work/group" -name 'host.*' -print)"
echo 'Native package, cache hits, flags, header changes and error recovery passed.'
