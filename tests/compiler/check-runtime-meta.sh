#!/bin/sh
set -eu
zen=${1:?pass a Zen compiler}
shift
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-runtime-meta.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
export ZEN_STD="$PWD/std"
cc=${CC:-cc}

# The emitter must link without any frontend or a parser library.
ar -t "$1" >"$out/modules"
if grep -E 'zen-(ast(_|[-.])|sema[-_]|lower[-_]|ir_optimize-|main-|host-(parse|snapshot)|cst_snapshot-)|tree_sitter|parser[.]o' "$out/modules"; then
    echo "Runtime emitter pulled in a compiler frontend module" >&2
    exit 1
fi

check_retained() {
    LC_ALL=C grep -aq ZenIR2 "$1"
    if LC_ALL=C grep -aEq 'ZEN_RUNTIME_SOURCE_SENTINEL|ZenMeta1' "$1"; then
        echo "Retained source found in $1" >&2
        exit 1
    fi
}

# Exercise every backend twice, once at build time and once in the process.
cat >"$out/entry.c" <<'C'
#include <stdint.h>
extern uint8_t zen_verify(void);
int main(void) { return zen_verify(); }
C
compare=tests/compiler/runtime-meta/compare.z
"$zen" --emit=c --target-os=macos "$compare" -o "$out/compare.c"
"$cc" -std=c11 -c "$out/compare.c" -o "$out/compare-c.o"
check_retained "$out/compare-c.o"
"$cc" -std=c11 "$out/entry.c" "$out/compare-c.o" "$@" -lm -o "$out/compare"
"$out/compare"
if [ "$(uname -sm)" = "Darwin arm64" ]; then
    "$zen" --emit=mac-object "$compare" -o "$out/compare.o"
    check_retained "$out/compare.o"
    "$cc" "$out/entry.c" "$out/compare.o" "$@" -o "$out/native"
    "$out/native"
fi

# Neither plain reflection nor static output should retain the module or link
# against the runtime emitter. Run a package that requests JS at runtime.
echo 'add = (x: usize, y: usize) usize { x + y }
get* = () Slice<u8> { comptime @meta(add).emit(Output.Js) }' >"$out/static.z"
"$zen" --emit=c "$out/static.z" -o "$out/static.c"
if grep -Eq '(emit|render)_retained' "$out/static.c"; then exit 1; fi
"$cc" -std=c11 -c "$out/static.c" -o "$out/static.o"
if LC_ALL=C grep -aq 'ZenIR2' "$out/static.o"; then exit 1; fi
mkdir "$out/package"
cp dev/examples/runtime-meta/*.z "$out/package/"
built=$("$zen" build "$out/package" -o "$out/result" -- -- "$@")
"$built/targets/demo/demo" >"$out/add.mjs"
node --input-type=module - "$out/add.mjs" <<'JS'
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
const {default: add} = await import(pathToFileURL(process.argv[2]));
assert.equal(add(20n, 22n), 42n);
assert.throws(() => add(2n ** 64n - 1n, 1n), RangeError);
JS

reject() {
    if "$zen" --emit=c "$out/bad.z" >"$out/output" 2>"$out/error"; then
        echo "Invalid runtime emission accepted, expected $1" >&2
        exit 1
    fi
    grep -Fq "$1" "$out/error" || { cat "$out/error" >&2; exit 1; }
}

sed '/emit_retained/d' "$out/package/main.z" >"$out/bad.z"
reject 'runtime emission requires'
sed '/module.release()/d' "$out/package/main.z" >"$out/bad.z"
reject 'owned storage must be returned or released'
sed 's/info.emit(Output.Js, system_allocator())/emit_retained(system_allocator(), "invalid")/' "$out/package/main.z" >"$out/bad.z"
reject 'unknown function'
echo '{render_retained} = @pkg.std.meta
entry* = () bool { true }' >"$out/bad.z"
reject 'no exported declaration'
cat >"$out/bad.z" <<'ZEN'
{emit_retained, EmitRequest} = @pkg.std.meta
{SystemAllocator} = @pkg.std.mem
forge* = (a: SystemAllocator) EmitRequest<SystemAllocator> {
    EmitRequest<SystemAllocator>(allocator: a, program: "invalid")
}
ZEN
reject 'expected one named value for every record field'
sed 's/{system_allocator} = @pkg.std.mem/{AllocatorTrait} = @pkg.std.mem/
     /add = /i\
SystemAllocator = { fake: usize }
     s/system_allocator()/SystemAllocator(fake: 0)/' "$out/package/main.z" >"$out/bad.z"
reject 'does not implement the required trait'

cp tests/compiler/runtime-meta/allocators.z "$out/package/main.z"
built=$("$zen" build "$out/package" -o "$out/allocators" -- -- "$@")
"$built/targets/demo/demo"
echo 'Runtime and static emission matched for all registered outputs. Allocator ownership and failure checks passed.'
