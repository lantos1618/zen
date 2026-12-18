#!/bin/sh
set -eu

zen=${1:?pass the self-hosted Zen compiler}
case "$zen" in /*) ;; */*) zen=$PWD/$zen ;; esac
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-native-library.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
lib="$work/My Library"
project="$work/client"
mkdir -p "$lib/include" "$lib/lib" "$lib/shared" "$project/src"
export PKG_CONFIG=/bin/false

# The unsupported prototype must only matter when explicitly imported.
cat > "$lib/include/foo.h" <<'EOF'
int foo_add(int, int);
int foo_pointer(int *);
typedef struct Pair { int left, right; } Pair;
int foo_total(const Pair *);
int foo_indirect(int ***);
EOF
echo 'int foo_offset(void);' > "$lib/include/extra.h"
cat > "$lib/foo.c" <<'EOF'
#include "foo.h"
#include "extra.h"
int foo_add(int a, int b) { return a + b; }
int foo_pointer(int *p) { return ++*p; }
int foo_total(const Pair *p) { return p->left + p->right; }
int foo_indirect(int ***p) { return ***p; }
int foo_offset(void) { return 25; }
EOF
cc=${CC:-cc}
"$cc" -std=c11 -fPIC -I"$lib/include" -c "$lib/foo.c" -o "$lib/foo.o"
"${AR:-ar}" rcs "$lib/lib/libfoo.a" "$lib/foo.o"

cat > "$work/direct.z" <<'EOF'
foo = NativeLibrary(root: "../My Library", include_dirs: ["include"], library_dirs: ["lib"],
                    libraries: ["foo"], headers: ["foo.h", "extra.h"])
app = Executable(source: "src/main.z", dependencies: [foo])
EOF
cat > "$project/src/main.z" <<'EOF'
{C_i32, foo_pointer, Pair, foo_total, foo_add, foo_offset} = @pkg.local.foo
main* = () u8 {
    number ::= C_i32(value: 16);
    (foo_pointer(number) != 17 || number.value != 17) ? 2
    pair = Pair(left: number.value, right: foo_offset());
    foo_total(pair) == 42 && foo_add(pair.left, pair.right) == 42 ? 0
    1
}
EOF
cp "$work/direct.z" "$project/build.z"
(
    cd "$project"
    built=$("$zen" build .)
    "$built/targets/app/app"
)

# app needs foo transitively. shared selects a second symbol directly.
sed '/^app =/d' "$work/direct.z" > "$project/build.z"
cat >> "$project/build.z" <<'EOF'
math = StaticLibrary(source: "src/math.z", dependencies: [foo])
app = Executable(source: "src/indirect.z", dependencies: [math])
shared = Executable(source: "src/shared.z", dependencies: [math, foo], native_sources: ["src/client.c"])
EOF
cat > "$project/src/math.z" <<'EOF'
{foo_add} = @pkg.local.foo
answer* = (offset: i32) i32 { foo_add(17, offset) }
EOF
cat > "$project/src/indirect.z" <<'EOF'
{answer} = @pkg.local.math
main* = () u8 {
    answer(25) == 42 ? 0
    1
}
EOF
cat > "$project/src/shared.z" <<'EOF'
{answer} = @pkg.local.math
{foo_offset} = @pkg.local.foo
main* = () u8 {
    answer(foo_offset()) == 42 ? 0
    1
}
EOF
cat > "$project/src/client.c" <<'EOF'
#include <foo.h>
int client(int *value) { return foo_pointer(value); }
EOF
built=$("$zen" build "$project")
"$built/targets/app/app"
"$built/targets/shared/shared"

# A single SDK header should be bound directly. Clang reads the probe from
# stdin, so a quoted include would incorrectly pick up this local file.
echo '#error wrong foo.h' > "$project/foo.h"
sed -e 's/, "extra.h"//' -e 's|src/main.z|src/one.z|' "$work/direct.z" > "$project/build.z"
sed -e 's/, foo_offset}/}/' -e 's/foo_offset()/25/' "$project/src/main.z" > "$project/src/one.z"
(
    cd "$project"
    built=$("$zen" build .)
    grep -Fq 'c.symbol("foo.h", "foo_add")' "$built/targets/foo/foo.z"
    "$built/targets/app/app"
)

# A bare install name forces the executable to supply a runtime search path.
case $(uname -s) in
    Darwin) "$cc" -dynamiclib -Wl,-install_name,@rpath/libfoo.dylib "$lib/foo.o" -o "$lib/shared/libfoo.dylib" ;;
    Linux) "$cc" -shared -Wl,-soname,libfoo.so "$lib/foo.o" -o "$lib/shared/libfoo.so" ;;
esac
if [ -f "$lib/shared/libfoo.dylib" ] || [ -f "$lib/shared/libfoo.so" ]; then
    sed 's/"lib"/"shared"/' "$work/direct.z" > "$project/build.z"
    built=$("$zen" build "$project")
    "$built/targets/app/app"
fi

reject() {
    sed "$1" "$work/direct.z" > "$project/build.z"
    status=0
    "$zen" build "$project" > "$work/out" 2> "$work/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$work/out" ] || [ ! -s "$work/error" ]; then
        echo "expected native library rejection for $1 (exit $status)" >&2
        cat "$work/error" >&2
        exit 1
    fi
}

# libfoo satisfies all the symbols. A fallback to the system's -lm would
# silently accept the absent sibling library.
reject 's/"foo"/"foo", "m"/'
reject 's/"extra.h"/"missing.h"/'
reject 's/headers:/unknown_field:/'
reject 's|root: "../My Library", ||'
reject 's/My Library/Missing Library/'
for field in include_dirs library_dirs libraries headers; do
    reject "s/$field: \[[^]]*\]/$field: []/"
done
for symbol in foo_indirect foo_missing; do
    sed "s/foo_offset}/foo_offset, $symbol}/" "$project/src/main.z" > "$project/src/reject.z"
    reject 's|src/main.z|src/reject.z|'
done
