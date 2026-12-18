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
one=$(build)
two=$(build)
cmp "$one/demo" "$two/demo"
"$two/demo"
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
echo 'Native package, cache hits, flags, header changes and error recovery passed.'
