#!/bin/sh
set -eu
zen=${1:?pass a Zen-built compiler}
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-strings.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
mkdir "$out/api"

# A module of literals needs no functions. Preserve the public spellings in its interface.
cat >"$out/expected.zh" <<'ZEN'
shader* = """
  fn main() {}
"""

escaped* = "a\t\\\"\0z"

ZEN
cp "$out/expected.zh" "$out/text.z"
echo 'hidden = "private"' >>"$out/text.z"
cat >"$out/client.z" <<'ZEN'
{shader, escaped} = @pkg.local.text
empty = ""
Group = { | word = "abc" | count: usize = 3 }
shadow = (plain: Slice<u8>) usize {
    shader = "xy";
    plain.len() + shader.len()
}
source* = () Slice<u8> { shader }
run* = () bool {
    shader.len() == 16 && shader[0] == 10 && shader[3] == 'f' &&
    escaped.len() == 6 && escaped[1] == 9 && escaped[2] == 92 && escaped[3] == 34 &&
    escaped[4] == 0 && escaped[5] == 'z' && empty.len() == 0 && plain[0] == 'Z' &&
    shadow("x") == 3 && Group.word.len() == Group.count
}
plain = "Zen"
ZEN

# A sibling function resolves its private name in its own module.
cat >"$out/support.z" <<'ZEN'
length* = () usize { label.len() }
label = "private"
ZEN
cat >"$out/scope.z" <<'ZEN'
{length} = @pkg.local.support
label = "other"
run* = () bool { label.len() == 5 && length() == 7 }
ZEN
cp "$out/support.z" "$out/duplicate.z"
echo 'label = "twice"' >>"$out/duplicate.z"

check_client() {
    "$compiler" --emit=c "$@" >"$out/client.c"
    printf '\nint main(void) { return !zen_run(); }\n' >>"$out/client.c"
    "${CC:-cc}" -std=c11 "$out/client.c" -o "$out/check"
    "$out/check"
}

reject() {
    printf '%s\n' "$1" >"$out/bad.z"
    status=0
    "$compiler" --emit=c "$out/bad.z" >"$out/bad.c" 2>"$out/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$out/bad.c" ] || ! grep -Eq "$2" "$out/error"; then
        echo "Unexpected result from $compiler for $1" >&2
        cat "$out/error" >&2
        exit 1
    fi
}

for compiler do
    "$compiler" --emit=zh "$out/text.z" >"$out/api/text.zh"
    cmp "$out/expected.zh" "$out/api/text.zh"
    check_client "$out/client.z"
    check_client "$out/client.z" --interfaces "$out/api"
    check_client "$out/scope.z"
    reject '{length} = @pkg.local.duplicate
run* = () usize { length() }' 'duplicate constant|already declared'
    reject '{length} = @pkg.local.support
run* = () usize { label.len() }' 'unknown name'
    reject '{hidden} = @pkg.local.text
run* = () usize { hidden.len() }' 'no exported'
    reject 'bad = "\q"' 'escape'
    reject 'bad ::= "mutable"' 'immutable'
    reject 'name = "first"
name = "second"' 'duplicate constant|already declared'
    reject '{shader} = @pkg.local.text
shader = "other"' 'duplicate|already declared'
done

"$zen" --target-os=web --emit=js "$out/client.z" -o "$out/client.mjs"
cat >"$out/check.mjs" <<'JS'
import assert from "node:assert/strict";
import { run, source } from "./client.mjs";
assert.equal(run(), true);
assert.equal(new TextDecoder().decode(source()), "\n  fn main() {}\n");
JS
node "$out/check.mjs"

# Named, escaped, raw and array forms use one decoded entry. "Aa" and
# "BB" have the same spelling hash and must remain separate.
cat >"$out/pool.z" <<'ZEN'
text = "Zen\0\né"
named* = () Slice<u8> { text }
inline_text* = () Slice<u8> { "Zen\0\né" }
as_bytes* = () Slice<u8> { [90, 101, 110, 0, 10, 195, 169] }
first* = () Slice<u8> { "Aa" }
second* = () Slice<u8> { "BB" }
empty* = () Slice<u8> { "" }
empty_list* = () Slice<u8> { [] }
ZEN
"$zen" --emit=c "$out/pool.z" >"$out/pool.c"
test "$(grep -c '^static const uint8_t zlit_' "$out/pool.c")" = 4
cat >>"$out/pool.c" <<'C'
#include <string.h>
int main(void) {
    struct zen_slice_u8 text = zen_named();
    if (text.len != 7 || memcmp(text.bytes, "Zen\0\n\303\251", 7)) return 1;
    if (zen_as_bytes().bytes != text.bytes || zen_inline_text().bytes != text.bytes) return 2;
    if (zen_first().bytes[0] != 'A' || zen_second().bytes[0] != 'B') return 3;
    return zen_empty().len || zen_empty().bytes != zen_empty_list().bytes;
}
C
"${CC:-cc}" -std=c11 "$out/pool.c" -o "$out/check"
"$out/check"
for target in ir backend-ir; do
    "$zen" --emit="$target" "$out/pool.z" > "$out/pool.ir"
    test "$(grep -c '^const @s' "$out/pool.ir")" = 4
    grep -Fq 'const @s0: [7]u8 = "Zen\00\0a\c3\a9"' "$out/pool.ir"
    test "$(grep -c '= slice @s0 ' "$out/pool.ir")" = 3
    node - "$out/pool.ir" <<'JS'
const assert = require("node:assert/strict");
const { interpretIR } = require("./dev/ir/interpreter");
const run = interpretIR(require("node:fs").readFileSync(process.argv[2], "utf8"));
assert.equal(run("named"), run("as_bytes"));
assert.deepEqual(Buffer.from(run("inline_text")), Buffer.from("Zen\0\né"));
assert.notEqual(run("first"), run("second"));
assert.equal(run("empty"), run("empty_list"));
JS
done

# Exercise out-of-order tags and shared constants. The subject must run
# once, and a computed arm still needs the ordinary switch.
cat >"$out/labels.z" <<'ZEN'
Key* = | First | Second | Third | Fourth | Fifth
Message = {
    | start = "start"
    | empty = ""
    | embedded = "a\0b"
    | end = "end"
}
Counter* = { calls*: usize }
next = (counter: MutPtr<Counter>, key: Key) Key {
    counter.replace(Counter(calls: counter.calls + 1));
    key
}
label* = (counter: MutPtr<Counter>, key: Key) Slice<u8> {
    next(counter, key) ?
        | .Third => Message.embedded
        | .Second => Message.empty
        | .Fifth => [97, 0, 98]
        | .First => Message.start
        | .Fourth => Message.end
}
mixed* = (key: Key, value: Slice<u8>) Slice<u8> {
    key ?
        | .First => Message.start
        | .Second => Message.empty
        | .Third => Message.embedded
        | .Fourth => value
        | .Fifth => Message.end
}
ZEN
"$zen" --emit=c "$out/labels.z" >"$out/labels.c"
test "$(grep -c 'static const struct zen_slice_u8 ' "$out/labels.c")" = 1
cat >"$out/test-labels.c" <<'C'
#include <stdlib.h>
#include <string.h>
static int expect_abort;
#define abort() _Exit(expect_abort ? 0 : 7)
#include "labels.c"
int main(void) {
    struct zen_record_Counter counter = {0};
    struct zen_slice_u8 values[5];
    for (uint32_t i = 0; i < 5; ++i)
        values[i] = zen_label(&counter, (struct zen_variant_Key){i});
    if (counter.field_calls != 5 || values[0].len != 5 || memcmp(values[0].bytes, "start", 5)) return 1;
    if (values[1].len || values[2].len != 3 || memcmp(values[2].bytes, "a\0b", 3)) return 2;
    if (values[3].len != 3 || memcmp(values[3].bytes, "end", 3)) return 3;
    if (values[4].bytes != values[2].bytes || values[4].len != 3) return 4;
    if (zen_mixed((struct zen_variant_Key){3}, values[0]).bytes != values[0].bytes) return 5;
    expect_abort = 1;
    zen_label(&counter, (struct zen_variant_Key){5});
    return 6;
}
C
for level in -O0 -O2; do
    "${CC:-cc}" -std=c11 "$level" "$out/test-labels.c" -o "$out/check"
    "$out/check"
done
