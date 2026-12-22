#!/bin/sh
set -eu
zen=${1:?pass a Zen-built compiler}
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-reflection.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
mkdir "$out/api"

cat >"$out/library.z" <<'ZEN'
Panel* = { title*: Slice<u8>, secret: i32, live*: bool }
show* = (message: Slice<u8>, panel: Ptr<Panel>) void {}
ZEN
cat >"$out/client.z" <<'ZEN'
{Panel, show} = @pkg.local.library

Sky = { width: f32, height: f32, glow: u8 }
Cursor = { index: usize }

same = (a: Slice<u8>, b: Slice<u8>) bool {
    a.len() != b.len() ? false
    i :: usize = 0;
    while(i < a.len(), {
        a[i] != b[i] ? false
        i = i + 1;
    });
    true
}

advance = (c: MutPtr<Cursor>) usize {
    old = c.replace(Cursor(index: c.index + 1));
    old.index
}

shade = (light: f32) f32 { light }
shader* = () Slice<u8> {
    info = @meta(shade);
    shade = 1;
    info.emit(Output.Wgsl)
}

field* = (index: usize) Slice<u8> { info = @meta(Sky); info.field_name(index) }
parameter* = (index: usize) Slice<u8> { @meta(show).parameter_type(index) }
check* = (index: usize) bool {
    c ::= Cursor(index: index);
    name = @meta(Sky).field_name(advance(c));
    c.index == index + 1 && same(name, field(index)) &&
        same(@meta(Panel).field_name(index), "live") && same(@meta(show).parameter_name(index), "panel")
}

run* = () bool {
    panel_info = @meta(Panel);
    info = @meta(show);
    @meta(Sky).field_count == 3 && panel_info.field_count == 2 && info.parameter_count == 2 &&
    same(@meta(Sky).name, "Sky") && same(info.name, "show") && same(panel_info.name, "Panel") &&
    same(panel_info.fields(), "title: Slice<u8>\nlive: bool\n") &&
    same(@meta(show).parameters(), "message: Slice<u8>\npanel: Ptr<Panel>\n") &&
    same(info.return_type, "void") && same(@meta(check).return_type, "bool") &&
    same(@meta(Sky).field_type(0), "f32") && same(@meta(Sky).field_name(2), "glow") &&
    same(@meta(show).parameter_name(0), "message") && same(@meta(show).parameter_type(1), "Ptr<Panel>") &&
    same(field(0), "width") && same(field(2), "glow") && same(field(3), "") &&
    same(parameter(1), "Ptr<Panel>") && same(parameter(2), "") && check(1)
}
ZEN

cat >"$out/trait.zh" <<'ZEN'
SizeTrait*<T> = { size: (self: T) usize }
Item* = { n: usize }
Item.impl(SizeTrait, { size*: (self: Item) usize })
trait_name*: () Slice<u8>
names*: () Slice<u8>
ZEN
cat >"$out/trait.z" <<'ZEN'
Item.impl(SizeTrait, { size = (self: Item) usize { self.n } })
trait_name = () Slice<u8> { info = @meta(SizeTrait); info.name }
names = () Slice<u8> { info = @meta(SizeTrait); info.implementations() }
ZEN

cat >"$out/main.c" <<'C'
extern _Bool zen_run(void);
int main(void) { return !zen_run(); }
C

reject() {
    printf '{Panel, show} = @pkg.local.library\nbad* = () Slice<u8> { %s }\n' "$1" >"$out/bad.z"
    if "$compiler" --emit=c "$out/bad.z" >"$out/bad.c" 2>"$out/error" ||
            [ -s "$out/bad.c" ] || ! grep -Fq "$2" "$out/error"; then
        echo "Unexpected result from $compiler for $1" >&2
        cat "$out/error" >&2
        exit 1
    fi
}

for compiler do
    "$compiler" --emit=zh "$out/library.z" -o "$out/api/library.zh"
    "$compiler" --emit=c "$out/client.z" --interfaces "$out/api" -o "$out/client.c"
    "${CC:-cc}" -std=c11 "$out/client.c" "$out/main.c" -o "$out/check"
    "$out/check"

    reject 'info ::= @meta(show); info.name' 'immutable binding'
    reject 'info = @meta(show); info = 1; info.name' 'immutable binding'
    reject 'info = @meta(show); info' 'metadata handles cannot be used as runtime values'
    reject 'info: usize = @meta(show); info.name' 'omit the type annotation on a metadata binding'
    reject '@meta(show).missing()' 'unknown metadata query'
    reject 'info = @meta(missing); "unused"' 'unknown function'
    reject 'show = 1; info = @meta(show); info.emit(Output.Js)' 'unknown function'
    reject '@meta(show).fields()' 'expected this record type'
    reject '@meta(Panel).parameters()' 'unknown function'
    reject '@meta(missing).name' 'unknown function'
    reject '@meta(show).parameters(1)' 'wrong number of arguments'
    reject '@meta(Panel).field_name()' 'wrong number of arguments'
    reject '@meta(Panel).field_type(true)' 'expected usize'
    reject 'show = 1; @meta(show).parameters()' 'unknown function'
done

"$zen" --emit=js "$out/trait.z" --header "$out/trait.zh" -o "$out/trait.mjs"
"$zen" --emit=js "$out/client.z" -o "$out/client.mjs"
"$zen" --emit=ir "$out/client.z" -o "$out/client.ir"
node - "$out" <<'JS'
const assert = require("node:assert/strict");
const fs = require("node:fs");
const { interpretIR } = require("./dev/ir/interpreter");
const dir = process.argv[2];
const text = fs.readFileSync(dir + "/client.ir", "utf8");
assert.doesNotMatch(text, /\binfo@/);
const ir = interpretIR(text);
import(dir + "/trait.mjs").then(api => {
    assert.equal(Buffer.from(api.trait_name()).toString(), "SizeTrait");
    assert.equal(Buffer.from(api.names()).toString(), "Item\n");
});
assert.equal(ir("run"), true);
import(dir + "/client.mjs").then(api => {
    assert.equal(api.run(), true);
    assert.match(Buffer.from(api.shader()).toString(), /fn zen_shade/);
    for (const [i, expected] of ["width", "height", "glow", ""].entries()) {
        assert.equal(Buffer.from(api.field(BigInt(i))).toString(), expected);
        assert.equal(Buffer.from(ir("field", BigInt(i))).toString(), expected);
    }
});
JS

"$zen" --emit=wat "$out/client.z" -o "$out/client.wat"
if [ -n "${WAT2WASM:-}" ] || command -v wat2wasm >/dev/null; then
    "${WAT2WASM:-wat2wasm}" "$out/client.wat" -o "$out/client.wasm"
    node - "$out/client.wasm" <<'JS'
const bytes = require("node:fs").readFileSync(process.argv[2]);
const wasm = new WebAssembly.Instance(new WebAssembly.Module(bytes));
require("node:assert/strict").equal(wasm.exports.run(), 1);
JS
fi

if [ "$(uname -sm)" = 'Darwin arm64' ]; then
    "$zen" --emit=mac-object "$out/client.z" -o "$out/client.o"
    "${CC:-cc}" "$out/main.c" "$out/client.o" -o "$out/native"
    "$out/native"
fi
