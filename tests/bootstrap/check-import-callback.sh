#!/bin/sh
set -eu

zen=${1:?pass the Zen compiler}
cc=${CC:-cc}
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-import-callback.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/src"
cat > "$work/callback.h" <<'EOF'
#include <stdint.h>
typedef int (*Transform)(int, int);
typedef void (*Notify)(void);
static inline int apply(Transform fn, int x, int y) { return fn(x, y); }
static inline int combine(int x, int (*fn)(int, int), int y) { return fn(x, y); }
static inline int32_t equivalent(int32_t (*fn)(int32_t, int32_t)) { return fn(20, 22); }
static inline void notify(Notify fn) { fn(); }
static inline int difference(int x, int y) { return x - y; }
static inline Transform choose(void) { return difference; }
typedef int (*Variadic)(int, ...);
int unsupported(Variadic fn);
int (*unsupported_result(int))(int);
EOF
"$zen" import-c callback.h C_callback_i32_i32_i32 apply combine equivalent choose notify -o "$work/src/api.z" -- "-I$work"
grep -Fxq 'Transform* = { address: usize }' "$work/src/api.zh"
grep -Fxq 'combine*: (arg0: i32, arg1: C_callback_i32_i32_i32, arg2: i32) i32' "$work/src/api.zh"
"$zen" import-c callback.h Transform -o "$work/selected.z" -- "-I$work"
grep -Fxq 'Transform* = { address: usize }' "$work/selected.zh"
for bad in unsupported unsupported_result C_callback_u64_i32; do
    if "$zen" import-c callback.h "$bad" -o "$work/invalid.z" -- "-I$work" 2>"$work/error"; then
        echo "accepted unsupported callback $bad" >&2
        exit 1
    fi
    grep -Fq "$bad" "$work/error"
done

cat > "$work/src/main.z" <<'EOF'
{apply, combine, choose, notify, Transform, Notify, C_callback_i32_i32_i32} = @pkg.local.api
transform: () Transform
ffi.bind(transform, .Callback, c.symbol("callback.h", "add"))
inline_fn: () C_callback_i32_i32_i32
ffi.bind(inline_fn, .Callback, c.symbol("callback.h", "subtract"))
notification: () Notify
ffi.bind(notification, .Callback, c.symbol("callback.h", "done"))

add = (x: i32, y: i32) i32 { x + y }
subtract = (x: i32, y: i32) i32 { x - y }
done = () () { () }

main* = () u8 {
    notify(notification());
    apply(transform(), 17, 25) != 42 ? 1
    combine(50, inline_fn(), 8) != 42 ? 2
    apply(choose(), 49, 7) != 42 ? 3
    0
}
EOF
echo 'client = Executable(source: "src/main.z", local: "src")' > "$work/build.z"
build=$("$zen" build "$work/build.z" -o "$work/package" -- "-I$work")
"$build/targets/client/client"

# Reject missing Zen targets and attempts to forge a callback from a word.
sed 's/"add"/"missing"/' "$work/src/main.z" > "$work/missing.z"
cat > "$work/forged.z" <<'EOF'
{Transform} = @pkg.local.api
forge* = () Transform { Transform(address: 1) }
EOF
for bad in missing forged; do
    if "$zen" --emit=c --interfaces "$work/src" "$work/$bad.z" > /dev/null 2>"$work/error"; then
        echo "accepted $bad callback" >&2
        exit 1
    fi
    test -s "$work/error"
done

# C checks both kinds of prototype before converting a function to a handle.
for target in add subtract; do
    sed "s/\"$target\"/\"done\"/" "$work/src/main.z" > "$work/mismatch.z"
    "$zen" --emit=c --interfaces "$work/src" "$work/mismatch.z" > "$work/mismatch.c"
    if "$cc" -std=c11 -fsyntax-only "$work/mismatch.c" 2>"$work/error"; then
        echo "accepted incompatible $target callback" >&2
        exit 1
    fi
    grep -Fq 'Zen C import signature mismatch' "$work/error"
done
