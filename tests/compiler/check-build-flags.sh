#!/bin/sh
set -eu
zen=${1:?pass a Zen compiler}
out=$(mktemp -d build/build-flags.XXXXXX)
trap 'rm -rf -- "$out"' EXIT
cat >"$out/probe.z" <<'ZEN'
fold* = (x: usize) usize { x + (2 + 3) }
artifact* = () Slice<u8> { @meta(fold).emit(Output.TextIr) }
ZEN

# One operation must remain dynamic at every level. The literal sum can fold.
for level in -O0 -O1 -O2; do
    "$zen" "$level" --emit=ir "$out/probe.z" >"$out/$level.ir"
    "$zen" --batch --emit=ir "$level" -- "$out/probe.z" "$out/batch$level.ir"
    "$zen" --batch-with-headers "$level" --jobs=2 --emit=ir --interfaces "$out" -- \
        "$out/probe.z" "$out/paired$level.ir" "$out/api$level.zh"
    cmp "$out/$level.ir" "$out/batch$level.ir"
    cmp "$out/$level.ir" "$out/paired$level.ir"
    grep '^const @s' "$out/$level.ir" >"$out/embedded$level"
done
test "$(grep -c '^    v.* = checked_add ' "$out/-O0.ir")" = 2
test "$(grep -c '^    v.* = checked_add ' "$out/-O1.ir")" = 1
cmp "$out/-O1.ir" "$out/-O2.ir"
cmp "$out/api-O0.zh" "$out/api-O2.zh"
if cmp -s "$out/embedded-O0" "$out/embedded-O1"; then
    echo 'Embedded TextIr ignored the optimization level' >&2
    exit 1
fi
"$zen" --emit=ir "$out/probe.z" >"$out/default.ir"
cmp "$out/default.ir" "$out/-O1.ir"
"$zen" -O2 --emit=ir "$out/probe.z" -O0 >"$out/override.ir"
cmp "$out/override.ir" "$out/-O0.ir"

# Preserve the decimal forms accepted by the bootstrap driver.
for jobs in 1 64 +1 ' 1' 002; do
    "$zen" --batch-with-headers "--jobs=$jobs" --interfaces "$out" --emit=ir -- \
        "$out/probe.z" "$out/jobs.ir" -
    cmp "$out/default.ir" "$out/jobs.ir"
    rm "$out/jobs.ir"
done
for jobs in '' 0 65 0x2 1x 99999999999999999999999999; do
    if "$zen" --batch-with-headers "--jobs=$jobs" --interfaces "$out" -- \
        "$out/probe.z" "$out/rejected" - 2>"$out/err"; then exit 1; fi
    grep -q 'usage:' "$out/err"
    test ! -e "$out/rejected"
done

for bad in -O -O3 -O20 --target-os=unknown; do
    if "$zen" "$bad" "$out/probe.z" -o "$out/rejected" 2>"$out/err"; then exit 1; fi
    grep -q 'usage:' "$out/err"
    test ! -e "$out/rejected"
done

# Keep this probe separate from the nested TextIr above. A change in
# embedded bytes alone would otherwise make every target look optimized.
cat >"$out/guard.z" <<'ZEN'
guard* = (flag: usize) usize {
    (flag & 8) != 0 ? 2 + 3
    0xffffffffffffffff + 1
}
ZEN

expect_change() {
    if cmp -s "$out/guard$2.$1" "$out/guard$3.$1"; then
        echo "$1 emitted identical code at $2 and $3" >&2
        exit 1
    fi
}

for target in ir backend-ir c js wat mac-arm64 mac-object; do
    for level in -O0 -O1 -O2; do
        "$zen" "$level" --emit="$target" "$out/guard.z" >"$out/guard$level.$target"
    done
    expect_change "$target" -O0 -O1
    case $target in
        mac-arm64|mac-object) expect_change "$target" -O1 -O2 ;;
        *) cmp "$out/guard-O1.$target" "$out/guard-O2.$target" ;;
    esac
done
grep -Eq ' = 5$' "$out/guard-O1.ir"
test "$(grep -c '^    v.* = checked_add ' "$out/guard-O1.ir")" = 1

# Only the selected arm may trap. Distinguish abort from any other failure.
cat >"$out/main.c" <<'C'
#include <stdlib.h>
size_t zen_guard(size_t);
void abort(void) { _Exit(87); }
int main(int argc, char **argv) {
    return zen_guard(argc == 1 ? 8 : 0) != 5;
}
C
for level in -O0 -O1 -O2; do
    "${CC:-cc}" "$out/main.c" "$out/guard$level.c" -o "$out/run"
    "$out/run"
    status=0
    "$out/run" overflow || status=$?
    test "$status" = 87
done

# A target match in a function must be gone before optimization and lowering.
cat >"$out/code.z" <<'ZEN'
{target} = @pkg.builtin
code* = () usize { target.os ? | .MacOS => 2 | .Linux => 1 | _ => 0 }
ZEN
check_code() {
    echo "code* = () usize { $1 }" >"$out/literal.z"
    shift
    "$zen" -O0 --emit=ir "$out/literal.z" >"$out/literal.ir"
    "$zen" -O0 --emit=ir "$@" "$out/code.z" >"$out/code.ir"
    cmp "$out/literal.ir" "$out/code.ir"
}
check_code 0
check_code 1 --target-os=linux
check_code 2 --target-os=macos

# A generated interface must stand alone after the compiler removes the builtin import.
cat >"$out/pages.z" <<'ZEN'
{target} = @pkg.builtin
Page* = { | count: usize = 3 | size: usize = target.os ? | .Linux => 4096 | _ => 16384 }
size* = () usize { Page.size }
ZEN
for pair in linux:4096 macos:16384; do
    "$zen" --target-os="${pair%:*}" --emit=zh "$out/pages.z" >"$out/page-api.zh"
    printf 'Page* = { | count: usize = 3 | size: usize = %s }\n\nsize*: () usize\n' "${pair#*:}" >"$out/expected.zh"
    cmp "$out/expected.zh" "$out/page-api.zh"
done

# The selected module is the only dependency. No builtin.zh or platform
# headers for other targets need to be installed.
cat >"$out/platform.z" <<'ZEN'
{target} = @pkg.builtin
{write} = target.os ?
    | .MacOS => @pkg.local.io_macos
    | .Linux => @pkg.local.io_linux
    | _ => @pkg.local.io_posix
probe* = (x: usize) bool { write(x + (1 + 3), "a") }
ZEN
reject() {
    input=$1
    shift
    status=0
    "$zen" --interfaces "$out" --emit=ir "$@" "$out/$input.z" >"$out/rejected.ir" 2>"$out/error" || status=$?
    if [ "$status" != 1 ] || [ -s "$out/rejected.ir" ] || [ ! -s "$out/error" ]; then
        echo "Expected a compile error for $input.z $* (exit $status)" >&2
        exit 1
    fi
}

echo 'write*: (fd: usize, bytes: Slice<u8>) bool' >"$out/io_posix.zh"
"$zen" --interfaces "$out" --emit=ir "$out/platform.z" | grep -q 'extern fn .* write('
# An exact arm cannot fall back when its module is missing.
reject platform --target-os=linux
grep -Fq 'io_linux.zh' "$out/error"

mv "$out/io_posix.zh" "$out/io_macos.zh"
"$zen" --interfaces "$out" --target-os=macos --emit=c "$out/platform.z" | grep -q 'return zen_write('
"$zen" --interfaces "$out" --emit=mac-arm64 "$out/platform.z" | grep -q 'bl _zen_write'
"$zen" --interfaces "$out" --emit=mac-object "$out/platform.z" >"$out/platform.o"
grep -aq '_zen_write' "$out/platform.o"

# Even malformed and cyclic interfaces are harmless when not selected.
mv "$out/io_macos.zh" "$out/io_linux.zh"
echo '@' >"$out/io_macos.zh"
echo '{write} = @pkg.local.io_cycle' >"$out/io_posix.zh"
echo '{write} = @pkg.local.io_posix' >"$out/io_cycle.zh"
"$zen" --interfaces "$out" --emit=ir --target-os=linux -O0 "$out/platform.z" >"$out/linux.ir"
"$zen" --interfaces "$out" --emit=ir -O0 --target-os=linux "$out/platform.z" >"$out/linux2.ir"
cmp "$out/linux.ir" "$out/linux2.ir"
test "$(grep -c '^    v.* = checked_add ' "$out/linux.ir")" = 2
"$zen" --batch -O0 --emit=ir --target-os=linux --interfaces "$out" -- "$out/platform.z" "$out/plain.ir"
cmp "$out/linux.ir" "$out/plain.ir"
"$zen" --batch-with-headers --target-os=linux -O0 --emit=ir --interfaces "$out" -- \
    "$out/platform.z" "$out/batch.ir" "$out/platform-api.zh"
cmp "$out/linux.ir" "$out/batch.ir"
echo 'probe*: (x: usize) bool' >"$out/expected.zh"
cmp "$out/expected.zh" "$out/platform-api.zh"

# Check the same bad interfaces when selected, then isolate match errors
# from interface errors by supplying valid modules for every branch.
reject platform --target-os=macos
grep -Fq 'io_macos.zh' "$out/error"
reject platform
grep -Fq 'cyclic interface import' "$out/error"
cp "$out/io_linux.zh" "$out/io_posix.zh"
cp "$out/io_linux.zh" "$out/io_macos.zh"
sed '/\.MacOS/p' "$out/platform.z" >"$out/duplicate.z"
reject duplicate --target-os=linux
sed 's/\.MacOS/.Unknown/' "$out/platform.z" >"$out/unknown.z"
reject unknown --target-os=linux
sed '/= @pkg\.builtin/d' "$out/platform.z" >"$out/unbound.z"
reject unbound --target-os=linux
sed 's/@pkg\.builtin/builtin/' "$out/platform.z" >"$out/bare-builtin.z"
reject bare-builtin --target-os=linux
sed 's/@pkg\.local\.io_linux/io_linux/' "$out/platform.z" >"$out/bare-selection.z"
reject bare-selection --target-os=linux

# The compiler selects the FFI expression before validating imports or emitting
# code. The fallback header is deliberately absent on both tested targets.
cat >"$out/foreign.z" <<'ZEN'
{target} = @pkg.builtin
write: (text: Slice<u8>) void = target.os ?
    | .Web => ffi(js.import("console", "log"))
    | .Linux => ffi(c.symbol("writer.h", "write_bytes"))
    | _ => ffi(c.symbol("absent.h", "other_write"))
probe* = () void { write("a") }
ZEN
echo 'void write_bytes(const uint8_t *, size_t);' >"$out/writer.h"
"$zen" -O0 --target-os=linux --emit=c "$out/foreign.z" -o "$out/foreign.c"
if grep -Eq 'console|absent.h|other_write' "$out/foreign.c"; then exit 1; fi
cat >"$out/native.c" <<'C'
#include <stdint.h>
#include <stddef.h>
static int calls;
void write_bytes(const uint8_t *text, size_t length) {
    if (length == 1 && *text == 'a') ++calls;
}
void zen_probe(void);
int main(void) { zen_probe(); return calls != 1; }
C
"${CC:-cc}" -std=c11 -Werror=implicit-function-declaration "$out/foreign.c" "$out/native.c" -o "$out/native"
"$out/native"
"$zen" -O0 --target-os=web --emit=js "$out/foreign.z" -o "$out/foreign.mjs"
if grep -Eq 'write_bytes|writer.h|absent.h|other_write' "$out/foreign.mjs"; then exit 1; fi
node --input-type=module - "$out/foreign.mjs" <<'JS'
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
const {instantiate} = await import(pathToFileURL(process.argv[2]));
const lines = [];
instantiate({console: {log: message => lines.push(message)}}).probe();
assert.deepEqual(lines, ['a']);
JS
"$zen" --target-os=macos --emit=ir "$out/foreign.z" | grep -Fq 'c.symbol("absent.h", "other_write")'
sed 's/ffi(c.symbol("absent/ffi(.MacOS, c.symbol("absent/' "$out/foreign.z" >"$out/obsolete.z"
reject obsolete --target-os=macos
sed '/\.Web/p' "$out/foreign.z" >"$out/duplicate.z"
reject duplicate --target-os=linux
sed '/@pkg\.builtin/d' "$out/foreign.z" >"$out/unbound.z"
reject unbound --target-os=linux
sed '/| _ =>/d' "$out/foreign.z" >"$out/incomplete.z"
reject incomplete --target-os=macos
cp "$(dirname "$0")/reject_duplicate_ffi.z" "$out/duplicate.z"
reject duplicate
grep -q 'duplicate function' "$out/error"

for mode in mac-arm64 mac-object; do
    if "$zen" --target-os=linux --emit="$mode" --interfaces "$out" "$out/platform.z" > /dev/null 2>"$out/error"; then exit 1; fi
    grep -q 'Mac output requires macOS' "$out/error"
done
mkdir "$out/headers"
for storage in files memory; do
    set -- --interfaces "$out/headers" -o "$out/executable" -- "$out/platform.z"
    case "$storage" in
        files) set -- "$@" "$out/headers/platform.zh" ;;
        memory) set -- --memory "$@" ;;
    esac
    if "$zen" --build-mac --target-os=linux "$@" 2>"$out/error"; then exit 1; fi
    grep -q 'Mac output requires macOS' "$out/error"
    test ! -e "$out/executable"
    test ! -e "$out/headers/platform.zh"
done
