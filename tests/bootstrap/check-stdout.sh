#!/bin/sh
set -eu

zen=${1:?pass a Zen compiler}
src=dev/examples/stdout
out=$(mktemp -d build/stdout.XXXXXX)
trap 'rm -rf -- "$out"' EXIT
printf 'Hello, Zen!\n' >"$out/expected"

emit() {
    "$zen" --target-os="$os" --interfaces "$out/$os" --emit="$1" "$src/$2.z" -o "$out/$os/$2.${3:-$1}"
}

cat >"$out/run.c" <<'C'
extern _Bool zen_greet(void);
int main(void) { return !zen_greet(); }
C
check_native() {
    emit "$1" stdout_stdio "$2"
    emit "$1" main "$2"
    "${CC:-clang}" -std=c11 "$out/run.c" "$out/$os/main.$2" "$out/$os/stdout_stdio.$2" -o "$out/run"
    "$out/run" >"$out/actual"
    cmp "$out/expected" "$out/actual"
}

for os in linux macos windows; do
    mkdir "$out/$os"
    echo '@' >"$out/$os/stdout_web.zh"
    emit zh stdout_stdio
    check_native c c
done

if [ "$(uname -s)-$(uname -m)" = Darwin-arm64 ]; then
    os=macos
    check_native mac-arm64 s
    check_native mac-object o
fi

if [ -n "${2:-}" ]; then
    (zen=$2; os=linux; check_native c c)
fi

# A similar argument count is not a substitute for checking the C prototype.
echo 'void output_byte(float value);' >"$out/incompatible.h"
sed 's/"stdio.h", "putchar"/"incompatible.h", "output_byte"/' "$src/stdout_stdio.z" >"$out/bad.z"
"$zen" --emit=c "$out/bad.z" -o "$out/bad.c"
if "${CC:-clang}" -std=c11 -c "$out/bad.c" -o "$out/bad.o" 2>"$out/error"; then
    echo "accepted an incompatible C header" >&2
    exit 1
fi
grep -q 'Zen C import signature mismatch' "$out/error"

os=web
mkdir "$out/web"
echo '@' >"$out/web/stdout_stdio.zh"
emit zh stdout_web
emit ir stdout_web
grep -Fq '= js.import("console", "log")' "$out/web/stdout_web.ir"
grep -Fxq 'println*: (message: Slice<u8>) bool' "$out/web/stdout_web.zh"
if grep -q 'console' "$out/web/stdout_web.zh"; then
    echo "private JS namespace leaked into a module interface" >&2
    exit 1
fi
for output in c mac-arm64 mac-object wat; do
    if "$zen" --emit="$output" "$src/stdout_web.z" -o "$out/bad.$output" 2>"$out/error"; then
        echo "accepted js.import for $output" >&2
        exit 1
    fi
    grep -q 'unsupported ffi.bind adapter' "$out/error"
done
emit js stdout_web mjs
emit js main mjs
sed 's/"console"/"output"/' "$src/stdout_web.z" >"$out/custom.z"
"$zen" --target-os=web --emit=js "$out/custom.z" -o "$out/custom.mjs"

# Each namespace can use the same member name as a direct import.
cat >"$out/scoped.z" <<'EOF'
first = { log: (value: Slice<u8>) (), warn: (value: Slice<u8>) () }
second = { log: (value: Slice<u8>) () }
ffi.bind(first, js.import("left"))
ffi.bind(second, js.import("right"))
log: (value: Slice<u8>) ()
ffi.bind(log, js.import("right", "direct"))
send* = () () { first.log("a"); second.log("b"); first.warn("c"); log("d") }
EOF
"$zen" --target-os=web --emit=js "$out/scoped.z" -o "$out/scoped.mjs"
reject_namespace() {
    if "$zen" --target-os=web --emit=js "$out/invalid.z" > "$out/bad.js" 2>"$out/error"; then
        echo "unexpected JS namespace success for $1" >&2
        exit 1
    fi
    test -s "$out/error"
}
for change in 's/console.log(message)/log(message)/' 's/console.log(message)/console.warn(message)/' \
              's/console.log(message)/console.log(42)/' 's/message: Slice<u8>/message: i32/' \
              's/log: (message: Slice<u8>) ()/&, &/' 's/"console"/"invalid name"/'; do
    sed "$change" "$src/stdout_web.z" > "$out/invalid.z"
    reject_namespace "$change"
done
cat "$src/stdout_web.z" > "$out/invalid.z"
echo 'ffi.bind(console, js.import("other"))' >> "$out/invalid.z"
reject_namespace 'duplicate binding'

cat >"$out/run.mjs" <<'JS'
import assert from "node:assert/strict";
import { instantiate } from "./web/main.mjs";
import * as web from "./web/stdout_web.mjs";
import * as custom from "./custom.mjs";
import * as scoped from "./scoped.mjs";

assert.equal(instantiate({}, web).greet(), true);
const sink = { lines: [], log(text) { this.lines.push(text); } };
const message = "Zén 🌱";
const bytes = new TextEncoder().encode(message);
assert.equal(web.instantiate({ console: sink }).println(bytes), true);
assert.equal(custom.instantiate({ output: sink }).println(bytes), true);
assert.deepEqual(sink.lines, [message, message]);
assert.throws(() => custom.instantiate(Object.create({ output: sink })).println(bytes), /Missing Zen module/);
assert.throws(() => custom.instantiate({ output: Object.create(sink) }).println(bytes), /Missing Zen binding/);
const left = { lines: [], log: sink.log, warn(value) { this.lines.push("warn " + value); } };
const right = { lines: [], log: sink.log, direct: sink.log };
scoped.instantiate({ left, right }).send();
assert.deepEqual(left.lines, ["a", "warn c"]);
assert.deepEqual(right.lines, ["b", "d"]);
JS
node "$out/run.mjs" >"$out/actual"
cmp "$out/expected" "$out/actual"
