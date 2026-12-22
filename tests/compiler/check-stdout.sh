#!/bin/sh
set -eu

zen=${1:?pass a Zen compiler}
export ZEN_STD="${ZEN_STD:-$PWD/std}"
out=$(mktemp -d build/stdout.XXXXXX)
trap 'rm -rf -- "$out"' EXIT
mkdir "$out/package" "$out/web"
printf 'Hello, Zen!\n' >"$out/expected"

cp dev/examples/stdout/main.z "$out/package/greet.z"
cat >"$out/package/run.z" <<'ZEN'
{greet} = @pkg.local.greet
main* = () u8 {
    greet() ? 0
    1
}
ZEN
printf 'app = Executable(source: "run.z", local: ".")\n' >"$out/package/build.z"

check_native() {
    compiler=$1
    built=$(ZEN_STD="$ZEN_STD" "$compiler" build "$out/package" -o "$out/native")
    "$built/targets/app/app" >"$out/actual"
    cmp "$out/expected" "$out/actual"
}
check_native "$zen"
if [ -n "${2:-}" ]; then check_native "$2"; fi

mkdir "$out/windows"
for module in stdout stdout_stdio; do
    "$zen" --target-os=windows --emit=c --interfaces std "std/$module.z" -o "$out/windows/$module.c"
done
"$zen" --target-os=windows --emit=c --interfaces std dev/examples/stdout/main.z -o "$out/windows/main.c"
printf 'extern _Bool zen_greet(void); int main(void) { return !zen_greet(); }\n' >"$out/windows/entry.c"
"${CC:-cc}" -std=c11 "$out/windows/entry.c" "$out/windows/main.c" \
    "$out/windows/stdout.c" "$out/windows/stdout_stdio.c" -o "$out/windows/run"
"$out/windows/run" >"$out/actual"
cmp "$out/expected" "$out/actual"

emit_web() {
    "$zen" --target-os=web --interfaces "$out/web" --emit="$1" "$2" -o "$out/web/$3.${4:-$1}"
}
emit_web zh std/stdout_web.z stdout_web
emit_web ir std/stdout_web.z stdout_web
grep -Fq '= js.import("console", "log")' "$out/web/stdout_web.ir"
grep -Fxq 'platform_println*: (message: Slice<u8>) bool' "$out/web/stdout_web.zh"
if grep -q 'console' "$out/web/stdout_web.zh"; then
    echo "private JS namespace leaked into a module interface" >&2
    exit 1
fi
emit_web js std/stdout_web.z stdout_web mjs
emit_web js std/stdout.z stdout mjs
emit_web js dev/examples/stdout/main.z main mjs
cat >"$out/hello.z" <<'ZEN'
{println} = @pkg.std.stdout

main* = () usize {
    println("Hello, Zen!");
    6 * 7
}
ZEN
emit_web js "$out/hello.z" hello mjs

# The web provider is unavailable to native and text WebAssembly emitters.
for output in c mac-arm64 mac-object wat; do
    if "$zen" --emit="$output" std/stdout_web.z -o "$out/bad.$output" 2>"$out/error"; then
        echo "accepted js.import for $output" >&2
        exit 1
    fi
    grep -q 'unsupported ffi adapter' "$out/error"
done

# C imports require a compatible prototype, even when argument counts match.
echo 'void output_byte(float value);' >"$out/incompatible.h"
cat >"$out/bad.z" <<'ZEN'
put: (byte: u8) usize = ffi(c.symbol("incompatible.h", "output_byte"))
write* = (byte: u8) usize { put(byte) }
ZEN
"$zen" --emit=c "$out/bad.z" -o "$out/bad.c"
if "${CC:-clang}" -std=c11 -c "$out/bad.c" -o "$out/bad.o" 2>"$out/error"; then
    echo "accepted an incompatible C header" >&2
    exit 1
fi
grep -q 'Zen C import signature mismatch' "$out/error"

sed -e 's/"console"/"output"/' -e 's/^platform_println =/platform_println* =/' std/stdout_web.z >"$out/custom.z"
"$zen" --target-os=web --emit=js "$out/custom.z" -o "$out/custom.mjs"
cat >"$out/scoped.z" <<'ZEN'
first: { log: (value: Slice<u8>) void, warn: (value: Slice<u8>) void } = ffi(js.import("left"))
second: { log: (value: Slice<u8>) void } = ffi(js.import("right"))
log: (value: Slice<u8>) void = ffi(js.import("right", "direct"))
send* = () void { first.log("a"); second.log("b"); first.warn("c"); log("d") }

dom: { mount: (shader: Slice<u8>, group: usize, binding: usize) void } = ffi(js.import("dom"))
label: (id: usize, key: Slice<u8>, text: Slice<u8>) void = ffi(js.import("dom", "label"))
draw: () void = ffi(js.import("dom", "draw"))
render* = (source: Slice<u8>, id: usize) void {
    dom.mount(source, 1, 5);
    label(id, "title", source);
    draw()
}
ZEN
"$zen" --target-os=web --emit=js "$out/scoped.z" -o "$out/scoped.mjs"
reject_namespace() {
    if "$zen" --target-os=web --emit=js "$out/invalid.z" >"$out/bad.js" 2>"$out/error"; then
        echo "unexpected JS namespace success for $1" >&2
        exit 1
    fi
    test -s "$out/error"
}
for change in 's/console.log(message)/log(message)/' 's/console.log(message)/console.warn(message)/' \
              's/console.log(message)/console.log(42)/' 's/message: Slice<u8>/message: OwnedPtr<u8>/' \
              's/log: (message: Slice<u8>) void/&, &/' 's/"console"/"invalid name"/'; do
    sed "$change" std/stdout_web.z >"$out/invalid.z"
    reject_namespace "$change"
done
sed 's/binding: usize/binding: OwnedPtr<u8>/' "$out/scoped.z" >"$out/invalid.z"
reject_namespace 'unsupported trailing parameter'
sed 's/draw: () void/draw: () OwnedPtr<u8>/' "$out/scoped.z" >"$out/invalid.z"
reject_namespace 'unsupported return type'
cat std/stdout_web.z >"$out/invalid.z"
echo 'console: { log: (message: Slice<u8>) void } = ffi(js.import("other"))' >>"$out/invalid.z"
reject_namespace 'duplicate binding'

# A public binding works through source and generated interfaces. A private
# binding with the same spelling stays in the sibling that declared it.
cat >"$out/panel.z" <<'ZEN'
ui*: { log: (text: Slice<u8>) void } = ffi(js.import("left"))
ZEN
cat >"$out/widget.z" <<'ZEN'
ui: { log: (text: Slice<u8>) void } = ffi(js.import("right"))
show* = () void { ui.log("widget") }
ZEN
cat >"$out/client.z" <<'ZEN'
{ui} = @pkg.local.panel
{show} = @pkg.local.widget
main* = () void { ui.log("client"); show(); }
ZEN
"$zen" --target-os=web --emit=js "$out/client.z" -o "$out/client.mjs"
emit_web zh "$out/panel.z" panel
printf '{ui} = @pkg.local.panel\nmain* = () void { ui.log("interface") }\n' >"$out/via-header.z"
emit_web js "$out/via-header.z" panel mjs
sed '/@pkg.local.panel/d' "$out/client.z" >"$out/invalid.z"
reject_namespace 'private namespace escaped a sibling'
sed 's/ui.log("client")/log("client")/' "$out/client.z" >"$out/invalid.z"
reject_namespace 'unqualified namespace method'
cat "$out/client.z" >"$out/invalid.z"
head -n 1 "$out/widget.z" >>"$out/invalid.z"
reject_namespace 'duplicate local and selected namespace'

# Getters, setters and methods are checked calls, including across interfaces.
cat >"$out/browser.z" <<'ZEN'
Context*: { draw: (size: u32) void } = ffi(.Object, js.import("GPUCanvasContext"))
Canvas*: {
    width:: u32, clientWidth: u32,
    getContext: (kind: Slice<u8>) Res<Context>
} = ffi(.Object, js.import("HTMLCanvasElement"))
document*: {
    title:: Slice<u8>, canvas: Canvas, createElement: (tag: Slice<u8>) Canvas
} = ffi(js.import("document"))
ZEN
cat >"$out/page.z" <<'ZEN'
{document} = @pkg.local.browser
render* = (title: Slice<u8>) u32 {
    document.title = title;
    document.createElement(document.title).width = document.canvas.clientWidth;
    canvas = document.canvas;
    canvas.getContext("webgpu") ? .Some(ctx) => {
        ctx.draw(canvas.width);
        canvas.width
    }
    0
}
ZEN
"$zen" --target-os=web --emit=js "$out/page.z" -o "$out/page.mjs"
emit_web zh "$out/browser.z" browser
emit_web js "$out/page.z" page mjs
cat >"$out/handles.z" <<'ZEN'
{Canvas} = @pkg.local.browser
Surface = { width: u32, canvas: Canvas }
Panel = { surface: Surface }
resize* = (panel: Panel) Panel {
    panel.surface.canvas.width = panel.surface.width;
    panel
}
optional* = (canvas: Res<Canvas>) Res<Canvas> { canvas }
ZEN
emit_web js "$out/handles.z" handles mjs
echo 'then* = () usize { 1 }' >"$out/invalid.z"
if emit_web wat "$out/invalid.z" invalid 2>"$out/error"; then
    echo 'web exports must not turn the loader result into a thenable' >&2
    exit 1
fi
grep -Fq '0-4: export name is reserved by the selected output' "$out/error"
echo 'source* = () Slice<u8> { @meta(then).emit(Output.Wat) }' >>"$out/invalid.z"
if emit_web ir "$out/invalid.z" invalid 2>"$out/error"; then
    echo 'embedded web WAT accepted a reserved export' >&2
    exit 1
fi
grep -Fq '48-76: export name is reserved by the selected output' "$out/error"

# A rejected function using a JS object still reports its adapter error first.
cat >"$out/invalid.z" <<'ZEN'
Canvas*: { width: u32 } = ffi(.Object, js.import("HTMLCanvasElement"))
then* = (canvas: Canvas) Canvas { canvas }
ZEN
for output in js wat; do
    if emit_web "$output" "$out/invalid.z" invalid 2>"$out/error"; then
        echo "unexpected export of then for $output" >&2
        exit 1
    fi
    grep -Fq '71-75: unsupported ffi adapter' "$out/error"
done
for body in 'Canvas();' 'document.canvas.clientWidth = 1;' 'document.canvas.width = "wrong";' \
            'document.canvas.width(2);' 'document.title = 1;' 'document.canvas = document.canvas;' \
            'document.canvas.getContext("webgpu").draw(1);' 'document.canvas.draw(1);' \
            'getContext(document.canvas, "webgpu");' 'x = record_at<Canvas>("", 0);'; do
    printf '{document, Canvas, Context} = @pkg.local.browser\nbad* = () void { %s }\n' "$body" >"$out/invalid.z"
    reject_namespace "$body"
done

cat >"$out/web/check.mjs" <<'JS'
import assert from "node:assert/strict";
import { instantiate as main } from "./main.mjs";
import { instantiate as hello } from "./hello.mjs";
import { instantiate as stdout } from "./stdout.mjs";
import { instantiate as web } from "./stdout_web.mjs";
import { instantiate as custom } from "../custom.mjs";
import { instantiate as scoped } from "../scoped.mjs";
import { instantiate as client } from "../client.mjs";
import { instantiate as panel } from "./panel.mjs";
import { instantiate as page } from "../page.mjs";
import { instantiate as viaHeader } from "./page.mjs";
import { optional, resize } from "./handles.mjs";

const lines = [];
const sink = { log(text) { lines.push(text); } };
const imports = { console: sink };
Object.assign(imports, web(imports));
Object.assign(imports, stdout(imports, imports));
assert.equal(main(imports, imports).greet(), true);
assert.equal(hello(imports, imports).main(), 42n);
assert.deepEqual(lines, ["Hello, Zen!", "Hello, Zen!"]);

const message = "Zén 🌱";
const bytes = new TextEncoder().encode(message);
assert.equal(web({ console: sink }).platform_println(bytes), true);
assert.equal(custom({ output: sink }).platform_println(bytes), true);
assert.deepEqual(lines.slice(2), [message, message]);
assert.throws(() => custom(Object.create({ output: sink })).platform_println(bytes), /Missing Zen module/);
assert.throws(() => custom({ output: Object.create(sink) }).platform_println(bytes), /Missing Zen binding/);
const record = function(value) { this.lines.push(value); };
const left = { lines: [], log: record, warn(value) { this.lines.push("warn " + value); } };
const right = { lines: [], log: record, direct: record };
assert.equal(scoped({ left, right }).send(), undefined);
assert.deepEqual(left.lines, ["a", "warn c"]);
assert.deepEqual(right.lines, ["b", "d"]);
client({ left, right }).main();
panel({ left, right }).main();
assert.deepEqual(left.lines.slice(2), ["client", "interface"]);
assert.deepEqual(right.lines.slice(2), ["widget"]);

const calls = [];
const capture = (...args) => calls.push(args);
const app = scoped({ dom: { mount: capture, label: capture, draw: capture } });
const id = (1n << 64n) - 1n;
assert.equal(app.render(bytes, id), undefined);
assert.deepEqual(calls, [[message, 1n, 5n], [id, "title", message], []]);

// The first reference can arrive inside a record supplied by the host.
const target = { width: 0 };
const original = { 0: { 0: 320n, 1: target } };
const copy = resize(original);
assert.notEqual(copy, original);
assert.notEqual(copy[0], original[0]);
assert.equal(copy[0][1], target);
assert.equal(target.width, 320);
assert.throws(() => resize({ 0: { 0: 320n, 1: null } }), TypeError);
assert.equal(optional(target), target);
assert.equal(optional(undefined), null);

// Prototype methods must see the original receiver. The assignment evaluates
// its target before the right-hand side, with each getter invoked exactly once.
for (const instantiate of [page, viaHeader]) {
  const events = [];
  const context = { draw(size) { assert.equal(this, context); events.push(["draw", size]); } };
  class Canvas {
    get clientWidth() { events.push("clientWidth"); return 640; }
    set width(size) { events.push(["width", size]); this.size = size; }
    get width() { return this.size; }
    getContext(kind) { assert.equal(this, canvas); events.push(kind); return this.context; }
  }
  class Document {
    set title(text) { events.push(["title", text]); this.text = text; }
    get title() { events.push("title"); return this.text; }
    get canvas() { events.push("canvas"); return canvas; }
    createElement(tag) { assert.equal(this, document); events.push(["create", tag]); return canvas; }
  }
  const canvas = new Canvas(), document = new Document();
  const { render } = instantiate({ document });
  canvas.context = context;
  assert.equal(render(bytes), 640n);
  assert.deepEqual(events, [["title", message], "title", ["create", message], "canvas",
    "clientWidth", ["width", 640], "canvas", "webgpu", ["draw", 640]]);
  canvas.context = null;
  assert.equal(render(bytes), 0n);
  canvas.context = 7;
  assert.throws(() => render(bytes), TypeError);
}
JS
node "$out/web/check.mjs"
echo "Native and web std.stdout, JS namespaces, foreign objects and host signatures passed."
